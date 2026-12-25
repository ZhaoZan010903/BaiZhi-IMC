// A directional, multi-horizon statistical predictor. This is a host-only
// training program. The client never opens a corpus or stores transcripts.
#include "forecast_table.hpp"
#include "writing_data.hpp"
#include <cmath>
#include <memory>
#include <unordered_map>
#include <utility>

namespace {
using namespace writing_data;
using namespace baizhi::forecast;
struct Unit {
    std::wstring word;
    std::string spelling;
    uint32_t count{},frequency{};
    bool local{},reply{};
};
struct Lex {
    std::unordered_map<uint32_t,Unit> dict;
    void add(Code pronunciation,Code value,unsigned frequency,bool local=false,bool reply=false) {
        auto text=utf16(value);
        if(text.size()<2 || text.size()>width || pronunciation.size()>letters ||
           pronunciation.find_first_not_of("abcdefghijklmnopqrstuvwxyz ")!=Code::npos ||
           size_t(std::count(pronunciation.begin(),pronunciation.end(),' '))+1!=text.size()) return;
        for(auto c:text) if(c<0x3400 || c>0x9fff) return;
        auto& item=dict[token(text)];
        if(!item.word.empty() && item.word!=text) return; // A hash collision never creates a second entry.
        if(!item.word.empty() && item.frequency>=frequency && !local) return;
        item.word=text;
        item.spelling=pronunciation;
        std::replace(item.spelling.begin(),item.spelling.end(),' ','\'');
        item.frequency=frequency;
        item.local=local;
        item.reply=reply;
    }
    void open() {
        lines("data/lexicon.tsv",[&](Code line) {
            auto spelling=take(line,'\t'),value=take(line,'\t');
            add(spelling,value,number(line));
        });
        lines("data/topics.tsv",[&](Code line) {
            if(line.front()=='#') return;
            auto spelling=take(line,'\t');
            add(spelling,line,12000,true);
        });
        lines("data/terms.tsv",[&](Code line) {
            if(take(line,'\t')!="phrase") return;
            auto spelling=take(line,'\t');
            add(spelling,line,5000,true);
        });
        lines("data/dialogues.tsv",[&](Code line) {
            take(line,'\t');
            auto response=take(line,'\t');
            add(line,response,8000,true,true);
        });
        lines("data/writing/replies.tsv",[&](Code line) {
            auto spelling=take(line,'\t');
            add(spelling,line,8000,true,true);
            auto w=han(line);
            require(dict.count(token(w)) && dict.at(token(w)).reply,"invalid response spelling");
        });
    }
    void count(Text row) {
        for(size_t i=0;i+1<row.size();++i) {
            auto tag=extend(seed,symbol(row[i]));
            for(size_t j=i+1;j<row.size() && j<i+width;++j) {
                tag=extend(tag,symbol(row[j]));
                auto it=dict.find(tag);
                if(it!=dict.end() && it->second.word==row.substr(i,j-i+1)) ++it->second.count;
            }
        }
    }
    uint64_t load(Table& out) {
        uint64_t events=0;
        struct Item {double priority;Unit* unit;};
        std::vector<Item> top;
        for(auto& [k,row]:dict) {
            if(row.count<2 && !row.local) continue;
            auto prior=std::log2(2.+row.frequency);
            double strength=(row.local?500.:0.)+std::log2(1.+row.count)*4.+prior;
            top.push_back({strength,&row});
        }
        std::sort(top.begin(),top.end(),[](auto& a,auto& b) {
            return a.priority!=b.priority ? a.priority>b.priority : a.unit->word<b.unit->word;
        });
        out.info.magic=Header::signature;
        for(auto& [score,entry]:top) {
            if(out.info.terms+1==vocabularySize) break;
            auto& v=out.terms[++out.info.terms];
            auto& x=*entry;
            events+=x.count;
            v.tag=token(x.word);
            v.size=uint8_t(x.word.size());
            v.length=uint8_t(x.spelling.size());
            if(x.reply) v.edges=128u;
            std::copy(x.word.begin(),x.word.end(),v.value);
            std::copy(x.spelling.begin(),x.spelling.end(),v.reading);
            require(out.insert(Id(out.info.terms)),"term collisions or index overload");
        }
        dict.clear();
        std::cout<<top.size()<<" observed terms, "<<out.info.terms<<" output terms\n";
        return events;
    }
};

std::wstring message(Code line) {
    require(!line.empty() && line.size()<=1024*1024,"invalid turn size");
    std::wstring text(line.size(),0);
    auto len=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,line.data(),int(line.size()),
                                 text.data(),int(text.size()));
    require(len>0,"invalid turn text");
    text.resize(len);
    for(auto c:text) require(c>=0x3400 && c<=0x9fff,"unfiltered turn");
    return text;
}
struct Prepared {
    fs::path folder;
    std::vector<Source> files;
    std::vector<std::string> dialogueFiles;
    template<class Visit>
    void read(Visit visit) const {
        for(auto& src:files) {
            // Coupled dialogues are read once, in their original order.
            if(src.stem=="kdconv" || src.stem=="crosswoz" || src.stem=="meetings") continue;
            sentences(folder,src,[&](Text line){visit(line,false,false,src.weight);});
        }
        for(auto& path:dialogueFiles) {
            lines(path.c_str(),[&](Code line) {
                auto origin=take(line,'\t');
                bool first=true;
                unsigned weight=origin=="crosswoz"?6:origin=="kdconv"?13:origin=="original"?96:5;
                while(!line.empty()) {
                    auto text=message(take(line,'\t'));
                    visit(text,true,first,weight);
                    first=false;
                }
            });
        }
    }
};
struct Event {uint32_t end,turn,after; Id id; uint8_t source;};
struct Evidence {float local{},later{};};
struct Trainer {
    Table table{};
    std::vector<Event> stream;
    std::array<std::vector<unsigned>,vocabularySize> locations;
    uint32_t offset{};
    uint32_t turn{};
    void observe(Text text,bool conversation,bool first,unsigned weight) {
        require(uint64_t(offset)+capacity+1+text.size()<UINT32_MAX,"too much training text");
        if(first || !conversation) offset+=capacity+1;
        if(conversation) {
            table.info.dialogs+=first;
            table.info.turns++;
        }
        ++table.info.lines;
        ++turn;
        const auto beginTurn=stream.size();
        table.scan(unsigned(text.size()),[&](unsigned i){return symbol(text[i]);},
                   [&](Id id,unsigned begin,unsigned end) {
            if(table.terms[id].text()!=text.substr(begin,end-begin)) return;
            locations[id].push_back(unsigned(stream.size()));
            stream.push_back({offset+end,turn,0,id,uint8_t(weight)});
        });
        require(stream.size()<UINT32_MAX,"too many training events");
        for(size_t i=beginTurn;i<stream.size();++i) stream[i].after=uint32_t(stream.size());
        offset+=uint32_t(text.size());
    }
    void fit() {
        struct Ranked {Link edge;float priority;};
        std::vector<Evidence> votes(vocabularySize);
        std::vector<Id> touched;
        std::vector<Ranked> output;
        unsigned across=0,local=0;
        std::cout<<stream.size()<<" occurrences, "<<table.info.dialogs<<" dialogs, "
                 <<table.info.turns<<" turns\n";
        for(unsigned src=1;src<=table.info.terms;++src) {
            const auto& found=locations[src];
            auto& term=table.terms[src];
            auto rate=(found.size()+3.)/(stream.size()+3.*vocabularySize);
            term.salience=uint8_t(std::clamp(std::lround((std::log2(1/rate)-6.)*30.),12l,255l));
            if(found.empty()) continue;
            float examples=0.f;
            for(auto i:found) {
                auto& head=stream[i];
                const float source=head.source/12.f;
                examples+=source;
                // Budget each horizon independently. A long statement in
                // a meeting must not consume the later speakers' samples.
                constexpr unsigned limits[]={24,18,10,7,5};
                unsigned seen[std::size(limits)]{};
                for(unsigned j=i+1;j<stream.size();++j) {
                    auto& next=stream[j];
                    auto id=next.id;
                    int64_t gap=int64_t(next.end)-table.terms[id].size-head.end;
                    if(gap<0) continue;
                    auto n=next.turn-head.turn;
                    if(gap>=capacity || n>=std::size(limits)) break;
                    if((!n && gap>40) || seen[n]>=limits[n]) {j=next.after-1;continue;}
                    if(id==src) continue;
                    ++seen[n];
                    auto& v=votes[id];
                    if(!v.local && !v.later) touched.push_back(id);
                    if(!n) v.local+=source*(gap==0?1.45f:8.f/(10+gap));
                    else v.later+=source*(n==1?1.f:n==2?.66f:n==3?.46f:.32f)*(125.f/(125+gap));
                }
            }
            for(auto id:touched) {
                auto v=std::exchange(votes[id],Evidence{});
                // Positive conditional lift with support shrinkage. A rare
                // word pair needs more than a single accidental occurrence.
                const double prior=(locations[id].size()+4.)/(stream.size()+4.*vocabularySize);
                auto confidence=[&](double count,double window) -> uint8_t {
                    if(count<.86) return 0;
                    double probability=count/(examples+5.);
                    double gain=std::log2(1.+probability/(prior*window+.0003));
                    double shrink=count/(count+4.);
                    double score=shrink*(gain*20.+68.*std::min(1.,std::sqrt(probability*5.)));
                    return uint8_t(std::clamp(std::lround(score),0l,255l));
                };
                auto a=confidence(v.local,3.),b=confidence(v.later,9.);
                if(a>=15 || b>=15) output.push_back({{id,a,b},float(std::max(a,b))+.3f*std::min(a,b)});
            }
            touched.clear();
            const auto n=std::min<size_t>(output.size(),fanout);
            std::partial_sort(output.begin(),output.begin()+n,output.end(),[](auto& a,auto& b) {
                return a.priority!=b.priority?a.priority>b.priority:a.edge.target<b.edge.target;
            });
            for(size_t i=0;i<n;++i) {
                auto e=output[i].edge;
                table.links[src][i]=e;
                across+=e.turnScore>=15;local+=e.nearScore>=15;
            }
            term.edges|=uint8_t(n);
            table.info.edges+=unsigned(n);
            output.clear();
        }
        std::cout<<table.info.edges<<" associations ("<<local<<" within and "<<across<<" across turns)\n";
    }
    void write(const char* path) const {
        require(table.info.valid(),"invalid forecast metadata");
        std::ofstream out(path,std::ios::binary);
        auto put=[&](const auto& value){out.write(reinterpret_cast<const char*>(&value),sizeof value);};
        put(table.info);
        for(unsigned i=1;i<=table.info.terms;++i) {
            auto& term=table.terms[i];
            put(term.tag);put(term.size);put(term.length);put(term.salience);put(term.edges);
            out.write(reinterpret_cast<const char*>(term.value),2*term.size);
            out.write(term.reading,term.length);
            for(unsigned j=0;j<term.count();++j) put(table.links[i][j]);
        }
        auto bytes=out.tellp();out.close();
        require(bool(out),"cannot write predictor");
        std::cout<<bytes<<" compressed bytes, "<<sizeof(Table)<<" bytes mapped\n";
    }
};
}
int main(int argc,char** argv) try {
    require(argc>=5,"usage: forecast prepared_dir sources.tsv model.bzf dialogue_train.tsv ...");
    Prepared inputs{fs::path(argv[1]),sources(argv[2]),{}};
    for(int i=4;i<argc;++i) inputs.dialogueFiles.emplace_back(argv[i]);
    auto trainer=std::make_unique<Trainer>();
    Lex lex;
    lex.open();
    inputs.read([&](Text line,bool,bool,unsigned){lex.count(line);});
    // The vocabulary pass already counted every overlapping occurrence.
    // Allocate exactly once, avoiding a temporary copy of the full stream.
    const auto events=lex.load(trainer->table);
    require(events<UINT32_MAX,"too many training events");
    trainer->stream.reserve(size_t(events));
    inputs.read([&](Text line,bool conversation,bool first,unsigned weight){
        trainer->observe(line,conversation,first,weight);
    });
    require(trainer->stream.size()==events,"forecast corpus changed between passes");
    trainer->fit();
    trainer->write(argv[3]);
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"forecast: "<<e.what()<<'\n';
    return 1;
}
