// Offline, unsupervised distributional context model. Training examples are
// filtered public sentences. A Jieba entry is a word boundary hint, never
// a target label or frequency prior. The runtime receives only aggregates.
#include "distribution_table.hpp"
#include "writing_data.hpp"
#include <cmath>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace {
using namespace writing_data;
using namespace baizhi::distribution;
using Key=uint64_t; // Up to four BMP characters, lossless until serialization.
constexpr unsigned vocabulary=59500,fanout=72;
constexpr size_t maxEvents=24u*1024*1024; // At most 96 MiB of pair observations.
static_assert(vocabulary<=limit && vocabulary*fanout<=capacity);

struct Counts {unsigned raw{},weighted{};bool lexical{};};
struct Feature {Key key;unsigned freq,rank;uint8_t length,weight;};
struct Part {unsigned start,end;Id id;};
struct Neighbour {float value;Id id;uint8_t direct;};
using Graph=std::vector<std::vector<Neighbour>>;

bool stronger(const Neighbour& a,const Neighbour& b) {
    return a.value>b.value || (a.value==b.value && a.id<b.id);
}
unsigned sourceWeight(unsigned weight) {
    // Compress the common source profile to seven levels. Keep the large
    // meeting collection as background, without letting a few conversational
    // examples count as dozens of independent observations for PMI.
    return weight<2?1:weight<6?3:weight<12?4:weight<15?5:weight<32?6:7;
}
Key encode(Text text) {
    Key k=0;
    for(wchar_t c:text) k=(k<<16)|uint16_t(c);
    return k;
}
uint32_t tag(Key key,unsigned length) {
    uint32_t h=baizhi::forecast::seed;
    for(unsigned j=length;j>0;--j) {
        wchar_t c=wchar_t((key>>((j-1)*16))&65535);
        h=baizhi::forecast::extend(h,baizhi::forecast::symbol(c));
    }
    return h;
}

struct Trainer {
    fs::path root;
    std::vector<Source> profile;
    std::unordered_map<Key,Id> ids;
    std::vector<Term> terms;
    std::vector<Edge> links;

    Trainer(const char* folder,const char* config):root(folder),profile(sources(config)),terms(1) {}

    template<class F> void eachSentence(F consume) const {
        for(auto& src:profile) {
            const unsigned weight=sourceWeight(src.weight);
            sentences(root,src,[&](Text s) {consume(s,weight);});
        }
    }
    void vocabularyPass() {
        std::unordered_map<Key,Counts> count;
        count.reserve(1300000);
        auto file=(root/"raw"/"jieba-dict.txt").string();
        lines(file.c_str(),[&](Code line) {
            auto head=take(line,' ');
            if(head.size()<6 || head.size()>12) return;
            auto word=utf16(head);
            if(word.size()>=2 && word.size()<=4 &&
               std::all_of(word.begin(),word.end(),[](auto c){return c>=0x3400 && c<=0x9fff;}))
                count[encode(word)].lexical=true;
        });
        require(!count.empty(),"empty Jieba word mask");

        uint64_t total=0;
        eachSentence([&](Text s,unsigned weight) {
            total+=s.size()*weight;
            for(unsigned i=0;i<s.size();++i) {
                Key k=0;
                for(unsigned j=i;j<s.size() && j<i+4;++j) {
                    k=k<<16|uint16_t(s[j]);
                    // Count all unigrams and bigrams, but require a lexical
                    // boundary for longer forms to keep memory bounded.
                    auto it=j<=i+1?count.try_emplace(k).first:count.find(k);
                    if(it!=count.end()) {
                        ++it->second.raw;
                        it->second.weighted+=weight;
                    }
                }
            }
        });
        std::vector<Feature> candidates;
        for(auto [k,c]:count) {
            if(c.raw<3) continue;
            const unsigned n=(k>>48)?4:(k>>32)?3:(k>>16)?2:1;
            if(n==1 && c.weighted>total*.0037) continue;
            if(n>=2 && c.weighted>total*.0015) continue;
            if(n==2 && !c.lexical) {
                if(c.raw<6) continue;
                const double lift=double(c.weighted)*total/
                    (double(count.at(k>>16).weighted)*count.at(k&65535).weighted);
                if(lift<70) continue;
            }
            const float rarity=std::clamp(float(std::log(double(total)/(c.weighted+30.))-.5)/10.f,.29f,1.f);
            const float salience=rarity*(n==1?.65f:c.lexical?1.f:.74f);
            const unsigned rank=c.weighted*(n==1?12:c.lexical?6:2);
            candidates.push_back({k,c.weighted,rank,uint8_t(n),uint8_t(255*salience+.5f)});
        }
        std::sort(candidates.begin(),candidates.end(),[](const Feature& a,const Feature& b) {
            return a.rank>b.rank || (a.rank==b.rank && a.key<b.key);
        });
        ids.reserve(vocabulary*2);
        std::unordered_set<uint64_t> hashes;
        unsigned collisions=0;
        for(auto f:candidates) {
            if(terms.size()>=vocabulary) break;
            auto hash=tag(f.key,f.length);
            if(!hashes.insert((uint64_t(hash)<<8)|f.length).second) {++collisions;continue;}
            ids[f.key]=Id(terms.size());
            terms.push_back({hash,0,f.freq,0,f.length,f.weight});
        }
        std::cout<<terms.size()-1<<" selected terms, "<<collisions<<" hash collisions skipped\n";
    }

    void segment(Text s,std::vector<Part>& parts) const {
        parts.clear();
        for(unsigned i=0;i<s.size();++i) {
            Key key=0;
            Id match=0;
            unsigned end=i;
            for(unsigned j=i;j<s.size() && j<i+4;++j) {
                key=(key<<16)|uint16_t(s[j]);
                auto it=ids.find(key);
                if(it!=ids.end()) {match=it->second;end=j;}
            }
            if(!match) continue;
            if(end==i && !parts.empty() && parts.back().end>=i) continue;
            parts.push_back({i,end,match});
        }
    }

    template<class F> void eachPair(F consume) const {
        std::vector<Part> parts;
        eachSentence([&](Text s,unsigned weight) {
            segment(s,parts);
            for(unsigned a=0;a<parts.size();++a) {
                const auto& x=parts[a];
                for(unsigned b=a+1;b<parts.size();++b) {
                    const auto& y=parts[b];
                    if(y.start<=x.end || x.id==y.id) continue;
                    auto gap=y.start-x.end-1;
                    if(gap>12) break;
                    if(x.start==x.end && y.start==y.end && gap>4) continue;
                    const unsigned w=weight*(gap<3?3:gap<8?2:1);
                    consume(std::min(x.id,y.id),std::max(x.id,y.id),w);
                }
            }
        });
    }
    Graph associations() const {
        // Count globally before splitting by the smaller term ID. Thus each
        // pair belongs to exactly one block and its PMI still uses the entire
        // corpus. A bounded, 32-bit event buffer replaces an unbounded sort.
        const size_t n=terms.size();
        std::vector<uint64_t> degree(n);
        std::vector<size_t> offset(n+1);
        uint64_t total=0;
        eachPair([&](Id x,Id y,unsigned w) {
            ++offset[x+1];
            degree[x]+=w;degree[y]+=w;total+=2*w;
        });
        for(size_t i=1;i<offset.size();++i) offset[i]+=offset[i-1];
        Graph graph(n);
        size_t kept=0;
        std::vector<uint32_t> events,weight(n),count(n);
        std::vector<Id> touched;
        events.reserve(std::min(maxEvents,offset.back()));
        for(size_t begin=1,end;begin<n;begin=end) {
            end=begin;
            while(end<n && offset[end+1]-offset[begin]<=maxEvents) ++end;
            require(end>begin,"one distribution term exceeds the event budget");
            events.resize(offset[end]-offset[begin]);
            auto cursor=offset;
            eachPair([&](Id x,Id y,unsigned w) {
                if(x<begin || x>=end) return;
                require(cursor[x]<offset[x+1],"distribution corpus changed between passes");
                events[cursor[x]++-offset[begin]]=(uint32_t(y)<<8)|w;
            });
            for(size_t x=begin;x<end;++x) {
                require(cursor[x]==offset[x+1],"distribution corpus changed between passes");
                for(size_t i=offset[x];i<offset[x+1];++i) {
                    auto e=events[i-offset[begin]];
                    auto y=Id(e>>8);
                    if(!count[y]++) touched.push_back(y);
                    weight[y]+=e&255u;
                }
                for(auto y:touched) {
                    const unsigned c=count[y],w=weight[y];
                    count[y]=weight[y]=0;
                    if(c<2) continue;
                    // Shifted positive PMI, shrunk by both raw and effective counts.
                    const double ratio=(double(total)*w)/((degree[x]+110.)*(degree[y]+110.));
                    if(ratio<=2.8) continue;
                    const float confidence=float(std::min(1.,std::log(ratio/2.)/6.8)*
                        std::sqrt((c/(c+2.5))*(w/(w+19.))));
                    if(confidence<.115f) continue;
                    graph[x].push_back({confidence,y,1});
                    graph[y].push_back({confidence,Id(x),1});
                    ++kept;
                }
                touched.clear();
            }
        }
        std::cout<<offset.back()<<" co-occurrences, "<<kept<<" undirected associations\n";
        return graph;
    }

    void compress(Graph graph) {
        for(auto& row:graph) {
            std::sort(row.begin(),row.end(),stronger);
            if(row.size()>92) row.resize(92);
        }
        std::vector<float> direct(terms.size()),shared(terms.size());
        std::vector<Id> touched;
        std::vector<Neighbour> top;
        size_t directCount=0;
        for(unsigned i=1;i<terms.size();++i) {
            const auto& row=graph[i];
            auto& term=terms[i];
            term.start=uint32_t(links.size());
            if(row.empty()) continue;
            touched.clear();top.clear();
            for(auto a:row) {
                touched.push_back(a.id);
                direct[a.id]=a.value;
            }
            // The second hop is evaluated only offline. Saturation prevents
            // a highly connected context from overwhelming a direct link.
            for(unsigned j=0;j<std::min<size_t>(row.size(),28);++j) {
                auto mid=row[j];
                const auto& second=graph[mid.id];
                float bridge=mid.value*(terms[mid.id].weight/255.f);
                for(unsigned k=0;k<std::min<size_t>(second.size(),38);++k) {
                    auto tail=second[k];
                    if(tail.id==i) continue;
                    if(!direct[tail.id] && !shared[tail.id]) touched.push_back(tail.id);
                    shared[tail.id]+=bridge*tail.value;
                }
            }
            for(auto id:touched) {
                float s=shared[id];
                float sim=.48f*s/(.5f+s);
                float joint=std::max(direct[id],sim)+.22f*std::min(direct[id],sim);
                if(joint>.105f) top.push_back({std::min(joint,1.f),id,uint8_t(direct[id]*255.f+.5f)});
                direct[id]=shared[id]=0;
            }
            const size_t n=std::min<size_t>(top.size(),fanout);
            std::partial_sort(top.begin(),top.begin()+n,top.end(),stronger);
            for(size_t k=0;k<n;++k) {
                auto a=top[k];
                links.push_back({a.id,uint8_t(a.value*255+.5f),a.direct});
                directCount+=a.direct!=0;
            }
            term.degree=uint16_t(n);
        }
        std::cout<<links.size()<<" stored edges, "<<directCount<<" with direct support\n";
    }

    void write(const char* output) const {
        Header header{magic,uint32_t(terms.size()),uint32_t(links.size())};
        require(header.valid(),"empty or oversize distribution model");
        // Verify that the runtime's bounded lookup can index every term.
        auto model=std::make_unique<Model>();
        model->header=header;
        for(unsigned i=1;i<terms.size();++i) {
            model->terms[i]=terms[i];
            require(model->insert(Id(i)),"duplicate hash or full lookup bucket");
        }
        std::ofstream out(output,std::ios::binary);
        out.write(reinterpret_cast<const char*>(&header),sizeof(header));
        out.write(reinterpret_cast<const char*>(terms.data()),terms.size()*sizeof(Term));
        out.write(reinterpret_cast<const char*>(links.data()),links.size()*sizeof(Edge));
        out.close();
        require(bool(out),"cannot write distribution file");
    }
};
}

int main(int argc,char** argv) try {
    require(argc==4,"usage: distribution-train prepared_dir sources.tsv output.bzd");
    Trainer trainer(argv[1],argv[2]);
    trainer.vocabularyPass();
    trainer.compress(trainer.associations());
    trainer.write(argv[3]);
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"distribution-train: "<<e.what()<<"\n";
    return 1;
}
