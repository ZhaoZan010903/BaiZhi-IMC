// Matched homophone replays for Windows. Point this at the 4-column TSVs
// from tests/semantic-corpus.js and/or tests/examples/senses.tsv. Use only
// public or synthetic fixtures. No app text, live settings or network access.
// context-bench dictionary [--rounds N] [--split-comma] [--ranks] files...
// For natural replays, pair each target with the same keys after a reset.
// For timing, select the first 32 full histories and keep keys fixed across
// window sizes. One pass counts hits. All rounds contribute to latency.
#include <baizhi/session.hpp>
#include "custom.hpp"
#include "fixture.hpp"
#include "modes.hpp"
#include <psapi.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace baizhi;
using Text=std::wstring_view;
using Clock=std::chrono::steady_clock;
constexpr unsigned windows[]={0,10,50,100,250,500};
constexpr unsigned samples=32;

void require(bool ok,const char* error) {
    if(!ok) throw std::runtime_error(error);
}
struct Footprint {
    size_t peakWorking{},peakPrivate{};
    void sample(const char* phase=nullptr) {
        PROCESS_MEMORY_COUNTERS_EX p{};
        require(K32GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&p),
                                        sizeof(p))!=0,"could not read process counters");
        peakWorking=std::max(peakWorking,size_t(p.WorkingSetSize));
        peakPrivate=std::max(peakPrivate,size_t(p.PrivateUsage));
        if(!phase) return;
        // Both peaks cover the whole CLI lifetime, including fixture preparation.
        std::cout<<"memory phase="<<phase<<" working_KiB="<<p.WorkingSetSize/1024
                 <<" private_KiB="<<p.PrivateUsage/1024<<" peak_working_KiB="<<p.PeakWorkingSetSize/1024
                 <<" peak_private_KiB="<<p.PeakPagefileUsage/1024<<'\n';
    }
};
std::wstring wide(std::string_view input) {
    if(input.empty()) return {};
    std::wstring result(input.size(),0);
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,input.data(),int(input.size()),
                              result.data(),int(result.size()));
    require(n>0,"invalid UTF-8");
    result.resize(n);
    return result;
}
struct Times {
    std::vector<double> us;
    void add(Clock::time_point a,Clock::time_point b) {
        us.push_back(std::chrono::duration<double,std::micro>(b-a).count());
    }
    void report(std::string_view name) {
        if(us.empty()) return;
        std::sort(us.begin(),us.end());
        auto p=[&](size_t n){return us[(us.size()*n-1)/100];};
        std::cout<<' '<<name<<"_n="<<us.size()<<' '<<name<<"_us="<<p(50)<<'/'<<p(95)<<'/'<<p(99);
    }
};
struct Result {
    unsigned n{},one{},three{},five{},gained{},lost{};
    Times keys;
    void count(unsigned rank) {
        ++n;
        one+=rank==1;
        three+=rank && rank<=3;
        five+=rank && rank<=5;
    }
    void include(const Result& group) {
        n+=group.n;one+=group.one;three+=group.three;five+=group.five;
        gained+=group.gained;lost+=group.lost;
        keys.us.insert(keys.us.end(),group.keys.us.begin(),group.keys.us.end());
    }
    void report() {
        std::cout<<" n="<<n<<" top1="<<one<<" top3="<<three<<" top5="<<five;
        keys.report("key");
    }
};
struct Pair {
    Result empty,context;
    void report(const std::string& group) {
        std::cout<<"natural group="<<group<<" history=empty";
        empty.report();
        std::cout<<"\nnatural group="<<group<<" history=provided";
        context.report();
        std::cout<<" gained="<<context.gained<<" lost="<<context.lost<<'\n';
    }
};

struct Chunk {unsigned id; wchar_t mark{};};
struct Case {
    std::string group,keys;
    std::wstring target;
    std::vector<Chunk> prompt;
};
struct Window {
    std::vector<Chunk> history;
    unsigned last{};
};
struct Matched {
    size_t index{};
    std::array<Window,std::size(windows)> windowsBySize;
};
struct Corpus {
    struct Cue {std::string code;std::wstring word;};
    std::vector<Cue> cues;
    std::map<std::wstring,unsigned,std::less<>> index;
    std::vector<Case> cases;
    std::vector<Matched> matched;

    unsigned cue(Text word) {
        auto [it,inserted]=index.try_emplace(std::wstring(word),unsigned(cues.size()));
        if(inserted) {
            auto n=it->second;
            // Artificial, fixed-length input for context only. No target
            // reading or target label is passed to the decoder here.
            std::string key="zzv";
            for(unsigned j=0;j<4;++j) {key+=char('a'+n%26);n/=26;}
            cues.push_back({std::move(key),it->first});
        }
        return it->second;
    }
    void load(const wchar_t* path,bool splitComma) {
        std::ifstream input{std::filesystem::path(path),std::ios::binary};
        require(input.is_open(),"missing TSV");
        for(std::string line;std::getline(input,line);) {
            if(line.starts_with("\xef\xbb\xbf")) line.erase(0,3);
            if(!line.empty() && line.back()=='\r') line.pop_back();
            if(line.empty() || line.front()=='#') continue;
            std::string_view row=line;
            auto field=[&]{
                auto end=row.find('\t');
                require(end!=row.npos,"expected group, context, keys, target");
                std::string value(row.substr(0,end));row.remove_prefix(end+1);
                return value;
            };
            Case c;
            c.group=field();
            auto prompt=wide(field());
            c.keys=field();
            require(!row.empty() && row.find('\t')==row.npos && !c.keys.empty() &&
                    c.keys.find_first_not_of("abcdefghijklmnopqrstuvwxyz'")==c.keys.npos,"invalid target row");
            c.target=wide(row);
            std::wstring han;
            size_t start=0;
            for(size_t at=0;at<=prompt.size();++at) {
                auto ch=at==prompt.size()?L'|':prompt[at];
                // Match test-quality: only bars separate supplied commits,
                // and an ASCII period closes a turn. A comma remains part
                // of that committed string unless playing keyboard events.
                if(ch>=0x3400 && ch<=0x9fff) han+=ch;
                if(ch!=L'|' && ch!=L'.' && !(splitComma && ch==L'，')) continue;
                if(ch==L'.') require(at+1==prompt.size() || prompt[at+1]==L'|',"period must end a turn");
                if(at>start) c.prompt.push_back({cue(Text(prompt).substr(start,at-start))});
                if(ch!=L'|') {
                    require(!c.prompt.empty(),"missing text before punctuation");
                    c.prompt.back().mark=ch;
                }
                start=at+1;
            }
            require(han.size()<=500,"prompt exceeds 500 Han characters");
            // Control the prediction cost separately. Use the SAME targets
            // at every depth, align 32-character blocks from the end, and
            // time an identical 10-character commit and one sentence break.
            if(han.size()==500 && matched.size()<samples) {
                Matched item;
                item.index=cases.size();
                for(size_t k=1;k<std::size(windows);++k) {
                    auto& window=item.windowsBySize[k];
                    auto body=Text(han).substr(500-windows[k],windows[k]-10);
                    while(!body.empty()) {
                        size_t len=(body.size()-1)%32+1;
                        window.history.push_back({cue(body.substr(0,len)),L'.'});
                        body.remove_prefix(len);
                    }
                    window.last=cue(Text(han).substr(490));
                }
                matched.push_back(std::move(item));
            }
            cases.push_back(std::move(c));
        }
        require(!input.bad(),"failed reading TSV");
    }
    void prepare(const std::wstring& profile) {
        index.clear();
        std::wstring dictionary,error;
        for(auto& c:cues) dictionary+=wide(c.code)+L"\t"+c.word+L"\n";
        require(UserLexicon::save(profile,dictionary,error),"could not prepare temporary cues");
    }
    void prime(Session& s,const std::vector<Chunk>& history) const {
        s.reset();
        for(auto part:history) {
            const auto& item=cues[part.id];
            require(s.replaceSpelling(item.code) && s.click(0)==item.word,"context commit mismatch");
            if(part.mark==L'，') require(s.key(VK_OEM_COMMA,false)==L"，","comma mismatch");
            else if(part.mark) s.boundary();
        }
    }
};

unsigned query(Session& s,const Case& c,Times& times) {
    for(char key:c.keys) {
        const auto vk=key=='\''?VK_OEM_7:key-'a'+'A';
        auto start=Clock::now();
        auto commit=s.key(vk,false);
        auto stop=Clock::now();
        times.add(start,stop);
        require(commit.empty(),"unexpected automatic commit");
    }
    const auto& v=s.view();
    require(v.preedit==std::wstring(c.keys.begin(),c.keys.end()),"target reading changed");
    const auto& items=v.items;
    auto it=std::find(items.begin(),items.end(),c.target);
    return it==items.end()?0:unsigned(it-items.begin()+1);
}
void natural(Session& s,const Corpus& data,Footprint& memory,bool ranks) {
    std::map<std::string,Pair> scores;
    Pair total;
    size_t row=0;
    for(const auto& c:data.cases) {
        auto& pair=scores[c.group];
        auto cold=[&]{s.reset();return query(s,c,pair.empty.keys);};
        auto warm=[&]{data.prime(s,c.prompt);return query(s,c,pair.context.keys);};
        unsigned a,b;
        if(row++%2) {a=cold();b=warm();}
        else {b=warm();a=cold();}
        pair.empty.count(a);pair.context.count(b);
        pair.context.gained+=a!=1 && b==1;
        pair.context.lost+=a==1 && b!=1;
        if(ranks) std::cout<<"row\t"<<row<<'\t'<<c.group<<'\t'<<a<<'\t'<<b<<'\n';
        memory.sample();
    }
    for(auto& [group,pair]:scores) {
        total.empty.include(pair.empty);
        total.context.include(pair.context);
        pair.report(group);
    }
    total.report("all");
}
void sweep(Session& s,const Corpus& data,unsigned rounds,Footprint& memory) {
    if(data.matched.empty()) {
        std::cout<<"sweep skipped: no 500-character histories\n";
        return;
    }
    struct Stats {Result result;Times commit,close,both;};
    std::array<Stats,std::size(windows)> stats;
    for(unsigned pass=0;pass<rounds;++pass) for(auto& item:data.matched) {
        const auto& c=data.cases[item.index];
        for(size_t offset=0;offset<stats.size();++offset) {
            const auto k=(pass+item.index+offset)%stats.size();
            const auto& window=item.windowsBySize[k];
            auto& score=stats[k];
            data.prime(s,window.history);
            if(windows[k]) {
                const auto& last=data.cues[window.last];
                require(s.replaceSpelling(last.code),"final cue missing");
                const auto t0=Clock::now();
                auto text=s.click(0);
                const auto t1=Clock::now();
                s.boundary();
                const auto t2=Clock::now();
                require(text==last.word,"final cue mismatch");
                score.commit.add(t0,t1);score.close.add(t1,t2);score.both.add(t0,t2);
            }
            auto rank=query(s,c,score.result.keys);
            if(!pass) score.result.count(rank);
            if(windows[k]==500) memory.sample();
        }
    }
    for(size_t k=0;k<stats.size();++k) {
        auto& stat=stats[k];
        std::cout<<"sweep han="<<windows[k]<<" rounds="<<rounds;
        stat.result.report();
        stat.commit.report("commit10");stat.close.report("boundary");stat.both.report("combined");
        std::cout<<'\n';
    }
}
}

int wmain(int argc,wchar_t** argv) try {
    if(argc<3) throw std::runtime_error("usage: context-bench dictionary [--rounds N] [--split-comma] [--ranks] cases.tsv ...");
    Footprint setup,run;
    setup.sample("start");
    unsigned rounds=4;
    bool splitComma=false,ranks=false;
    Corpus data;
    int i=2;
    for(;i<argc;++i) {
        if(Text(argv[i])==L"--rounds") {
            require(++i<argc,"missing round count");
            rounds=unsigned(std::stoul(argv[i]));
            require(rounds && rounds<=50,"invalid round count");
        } else if(Text(argv[i])==L"--split-comma") splitComma=true;
        else if(Text(argv[i])==L"--ranks") ranks=true;
        else break;
    }
    for(;i<argc;++i) data.load(argv[i],splitComma);
    require(!data.cases.empty(),"missing evaluation rows");
    fixture::Profile profile;
    data.prepare(profile.stem);
    Modes flags;flags.open(profile.stem);
    flags.set(Modes::Known,Modes::NoLearning);
    std::cout<<"cases="<<data.cases.size()<<" cues="<<data.cues.size()<<" matched="<<data.matched.size()
             <<" dictionary_bytes="<<std::filesystem::file_size(argv[1])
             <<" percentiles=p50/p95/p99 learning=off protocol="<<(splitComma?"split-comma":"test-quality")
             <<'\n'<<std::fixed<<std::setprecision(2);
    setup.sample("fixtures");
    Session s;
    require(s.open(argv[1],profile.stem),"dictionary open failed");
    run.sample("open");
    natural(s,data,run,ranks);
    run.sample("natural");
    sweep(s,data,rounds,run);
    run.sample("end");
    std::cout<<"sampled post_open_working_KiB="<<run.peakWorking/1024
             <<" post_open_private_KiB="<<run.peakPrivate/1024<<'\n';
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"context-bench: "<<e.what()<<'\n';
    return 1;
}
