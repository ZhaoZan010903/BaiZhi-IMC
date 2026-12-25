// Offline trainer. Run from repository root. Only trusted training partitions
// and the public pinyin lexicon enter this program, never replay labels.
#include "lexlinks_io.hpp"
#include "writing_data.hpp"
#include <array>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <vector>
#include <psapi.h>
using namespace baizhi;
using namespace baizhi::lexlinks;
using namespace writing_data;
namespace {
constexpr unsigned shards=64, buffer=8192;
struct Word {uint32_t tag{},lex{},docs{},last{};unsigned length{};};
struct Piece {uint32_t id,begin,end;};
struct Bucket {
    std::vector<uint64_t> records;
    std::ofstream file;
    std::string name;
    void open(const std::string& prefix,unsigned i) {
        name=prefix+".run."+std::to_string(i);
        require(!fs::exists(name),"stale run file, choose a different output path");
        file.open(name,std::ios::binary);
        require(bool(file),"cannot open run");
        records.reserve(buffer);
    }
    void flush() {
        if(records.empty())return;
        require(bool(file.write(reinterpret_cast<const char*>(records.data()),records.size()*8)),"run write failed");
        records.clear();
    }
    void push(uint64_t code) {
        records.push_back(code);
        if(records.size()>=buffer)flush();
    }
    void close(){flush();file.close();require(bool(file),"run close failed");}
    void load(std::vector<uint64_t>& data) {
        auto size=fs::file_size(name);
        require(size%8==0 && size<=112u*1024*1024,"run capacity exceeded");
        data.resize(size/8);
        std::ifstream in(name,std::ios::binary);
        if(size) require(bool(in.read(reinterpret_cast<char*>(data.data()),size)),"short run");
        in.close();
        fs::remove(name);
    }
};
void usage(){
    PROCESS_MEMORY_COUNTERS m{};
    if(GetProcessMemoryInfo(GetCurrentProcess(),&m,sizeof(m)))
        std::cout<<"peak resident bytes "<<m.PeakWorkingSetSize<<std::endl;
}
struct Choice {uint32_t source; Edge edge; uint32_t priority;};
bool better(const Choice& a,const Choice& b) {
    if(a.priority!=b.priority)return a.priority>b.priority;
    if(a.source!=b.source)return a.source<b.source;
    return a.edge.target<b.edge.target;
}
struct Trainer {
    std::unordered_map<uint64_t,unsigned> dict;
    std::vector<Word> words{1};
    std::array<Bucket,shards> files;
    std::vector<Source> sources;
    std::vector<Choice> keep;
    uint32_t ordinal{};
    uint64_t total{},observed{},pairs{};
    void dictionary(const char* fn) {
        dict.reserve(620000); words.reserve(620000);
        lines(fn,[&](Code line){
            auto code=take(line,'\t'),text=take(line,'\t');
            if(text.size()<6 || text.size()>12 || code.find_first_not_of("abcdefghijklmnopqrstuvwxyz ")!=code.npos)return;
            auto n=number(line); auto word=utf16(text);
            if(word.size()<2 || word.size()>4 || size_t(std::count(code.begin(),code.end(),' '))+1!=word.size())return;
            uint64_t key=0;
            for(auto c:word){if(c<0x3400 || c>0x9fff)return;key=(key<<16)|uint16_t(c);}
            auto [it,inserted]=dict.try_emplace(key,unsigned(words.size()));
            if(inserted)words.push_back({forecast::token(word),n,0,0,unsigned(word.size())});
            else words[it->second].lex=std::max(n,words[it->second].lex);
        });
        require(words.size()>1000 && words.size()<(1u<<22),"lexicon capacity");
        std::unordered_map<uint32_t,uint32_t> seen;
        unsigned collisions=0;
        for(unsigned i=1;i<words.size();++i) {
            auto& w=words[i];
            const auto [it,ok]=seen.try_emplace(w.tag,i);
            if(!ok){words[it->second].tag=0;w.tag=0;++collisions;}
        }
        std::cout<<words.size()-1<<" dictionary terms, "<<collisions<<" hash collisions skipped"<<std::endl;
    }
    void collect(const char* root,const char* destination) {
        for(unsigned i=0;i<shards;++i)files[i].open(destination,i);
        std::vector<Piece> parts;
        std::vector<uint64_t> local;
        for(unsigned source=0;source<sources.size();++source) {
            auto& src=sources[source];
            sentences(root,src,[&](Text line) {
                ++ordinal;
                total+=line.size()*src.weight;
                bool repeated=false;
                parts.clear();
                for(unsigned i=0;i+1<line.size();++i) {
                    uint64_t key=uint16_t(line[i]);
                    for(unsigned j=i+1;j<line.size()&&j<i+4;++j) {
                        key=(key<<16)|uint16_t(line[j]);
                        auto it=dict.find(key);
                        if(it==dict.end())continue;
                        auto& w=words[it->second];
                        if(!w.tag)continue;
                        if(w.last==ordinal)repeated=true;
                        else {w.docs+=src.weight;w.last=ordinal;}
                        parts.push_back({it->second,i,j+1});
                    }
                }
                local.clear();
                for(unsigned i=0;i<parts.size();++i) {
                    auto x=parts[i];
                    if(x.end-x.begin>3)continue;
                    for(unsigned j=i+1;j<parts.size();++j) {
                        auto y=parts[j];
                        if(y.begin<x.end || y.id==x.id)continue;
                        unsigned gap=y.begin-x.end;
                        if(gap>14)break;
                        local.push_back((uint64_t(x.id)<<32)|(uint64_t(y.id)<<10)|(source<<4)|gap);
                    }
                }
                // One directed observation per distinct source-target pair
                // per cleaned sentence, preferring the closest occurrence.
                if(repeated) {
                    std::sort(local.begin(),local.end());
                    local.erase(std::unique(local.begin(),local.end(),[](auto x,auto y){return (x>>4)==(y>>4);}),local.end());
                }
                observed+=local.size();
                for(auto code:local)files[(code>>32)%shards].push(code);
            });
        }
        for(auto& f:files)f.close();
        decltype(dict){}.swap(dict);
        std::cout<<ordinal<<" sentences, "<<observed<<" directed events"<<std::endl;
        usage();
    }
    void count(){
        std::vector<uint64_t> events;
        std::vector<Choice> row;
        keep.reserve(maxLinks*2+1024);
        auto trim=[&](){
            if(keep.size()<=maxLinks)return;
            std::nth_element(keep.begin(),keep.begin()+maxLinks,keep.end(),better);
            keep.resize(maxLinks);
        };
        for(auto& f:files){
            f.load(events);
            std::sort(events.begin(),events.end());
            size_t pos=0;
            while(pos<events.size()) {
                auto x=unsigned(events[pos]>>32);
                const auto& cue=words[x];
                row.clear();
                while(pos<events.size() && (events[pos]>>32)==x) {
                    auto key=events[pos]>>10;
                    unsigned y=unsigned(key)&((1u<<22)-1);
                    const auto& dst=words[y];
                    uint32_t counts[3]{};
                    uint64_t kinds=0;
                    auto first=pos;
                    do {
                        unsigned code=unsigned(events[pos++])&1023;
                        unsigned source=code>>4, gap=code&15;
                        counts[gap==0?0:gap<=5?1:2]+=sources[source].weight;
                        kinds|=uint64_t(1)<<source;
                    }while(pos<events.size() && (events[pos]>>10)==key);
                    auto raw=pos-first;
                    if(raw<2)continue;
                    ++pairs;
                    const double a=counts[0]/4.,b=counts[1]/4.,c=counts[2]/4.;
                    const double expected=(cue.docs/4.)*double(dst.docs)/double(total);
                    const double diversity=(kinds&(kinds-1))?1.:.90;
                    auto evidence=[&](double obs,double span) {
                        if(obs<.7)return uint8_t(0);
                        const double lift=std::max(0.,std::log((obs+.35)/(expected*span+.35))-.12);
                        const double certainty=std::sqrt(obs/(obs+2.7));
                        const double fraction=std::min(1.,std::sqrt(obs/(cue.docs*.003+2.)));
                        const double strength=std::min(1.,lift/3.8)*certainty*(.67+.33*fraction)*diversity;
                        return uint8_t(255*strength+.5);
                    };
                    const auto adjacent=evidence(a+.14*b+.04*c,2.06);
                    const auto nearby=evidence(b+.22*a+.36*c,8.46);
                    const auto distant=evidence(c+.40*b+.09*a,11.09);
                    unsigned best=std::max({unsigned(adjacent),unsigned(nearby),unsigned(distant)});
                    if(best<36)continue;
                    Edge edge{dst.tag,adjacent,nearby,distant,uint8_t(std::min<size_t>(raw,255))};
                    auto priority=best*100+unsigned(adjacent)*13+unsigned(nearby)*8+unsigned(distant)*4+
                                  unsigned(std::log2(1.+raw)*150.);
                    row.push_back({cue.tag,edge,priority});
                }
                if(row.size()>64) {
                    std::nth_element(row.begin(),row.begin()+64,row.end(),better);row.resize(64);
                }
                keep.insert(keep.end(),row.begin(),row.end());
                if(keep.size()>=2*maxLinks)trim();
            }
        }
        trim();
        std::cout<<pairs<<" distinct pairs with two or more observations; "<<keep.size()<<" passed"<<std::endl;
        usage();
    }
    void write(const char* output) {
        std::sort(keep.begin(),keep.end(),[](auto& a,auto& b) {
            return a.source==b.source?a.edge.target<b.edge.target:a.source<b.source;
        });
        struct Group {uint32_t start,count,priority;};
        std::vector<Group> groups;
        for(unsigned i=0;i<keep.size();) {
            unsigned j=i,p=0;
            do {p=std::max(p,keep[j++].priority);}while(j<keep.size()&&keep[j].source==keep[i].source);
            groups.push_back({i,j-i,p});
            i=j;
        }
        std::sort(groups.begin(),groups.end(),[](auto& a,auto& b){
            return a.priority!=b.priority?a.priority>b.priority:a.start<b.start;
        });
        if(groups.size()>maxRows)groups.resize(maxRows);
        auto m=std::make_unique<Table>();
        m->info.magic=signature;m->info.version=1;
        for(auto g:groups) {
            auto& r=m->terms[++m->info.rows];
            r={keep[g.start].source,m->info.links,uint16_t(g.count),0};
            for(unsigned k=0;k<g.count;++k)m->edges[m->info.links++]=keep[g.start+k].edge;
        }
        require(m->info.valid(),"bad output table");
        std::ofstream out(output,std::ios::binary);
        auto put=[&](auto* p,unsigned n){out.write(reinterpret_cast<const char*>(p),sizeof(*p)*n);};
        put(&m->info,1);put(m->terms+1,m->info.rows);put(m->edges,m->info.links);
        out.close();require(bool(out),"table write failed");
        lexlinks::import(output,*m);
        std::cout<<m->info.rows<<" active cues, "<<m->info.links<<" retained pairs, "
                 <<fs::file_size(output)<<" bytes on disk, "<<sizeof(Table)<<" mapped"<<std::endl;
        usage();
    }
};
}
int main(int argc,char** argv)try {
    require(argc==5,"expected prepared-directory dictionary.tsv profile.tsv model.bzl");
    Trainer t;
    t.sources=writing_data::sources(argv[3]);
    require(t.sources.size()<=63,"too many sources");
    t.dictionary(argv[2]);
    t.collect(argv[1],argv[4]);
    t.count();
    t.write(argv[4]);
} catch(const std::exception& e) {
    std::cerr<<e.what()<<std::endl;return 1;
}
