// Replay previously unseen dialogues in chronological order. The predictor
// sees a turn only AFTER its rankings for that turn have been collected.
// Optional TSV output can be replayed by tests/quality.cpp on any engine.
#include "forecast.hpp"
#include "forecast_io.hpp"
#include "writing_data.hpp"
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <vector>

namespace {
using namespace baizhi::forecast;
using namespace writing_data;
std::string encode(Text t) {
    std::string s(4*t.size(),0);
    int n=WideCharToMultiByte(CP_UTF8,0,t.data(),int(t.size()),s.data(),int(s.size()),nullptr,nullptr);
    require(n>0,"invalid text");s.resize(n);return s;
}
std::wstring message(Code line) {
    require(!line.empty() && line.size()<=1024*1024,"invalid turn size");
    std::wstring text(line.size(),0);
    auto n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,line.data(),int(line.size()),
                               text.data(),int(text.size()));
    require(n>0,"invalid turn encoding");text.resize(n);return text;
}
std::string cue(const std::vector<std::wstring>& messages,size_t end,unsigned limit) {
    std::vector<Text> back;
    while(end && limit) {
        Text part=messages[--end];
        unsigned n=std::min<unsigned>(unsigned(part.size()),limit);
        back.push_back(part.substr(part.size()-n));
        limit-=n;
    }
    std::string out;
    for(auto it=back.rbegin();it!=back.rend();++it) {
        auto part=*it;
        while(!part.empty()) {
            if(!out.empty()) out+='|';
            out+=encode(part.substr(0,32));
            part.remove_prefix(std::min<size_t>(part.size(),32));
        }
        out+='.';
    }
    return out;
}
struct Score {
    unsigned n{},one{},three{},ten{},fresh{},freshTen{};
    void measure(const Projection& p,const std::set<Id>& next,const std::set<Id>& known) {
        ++n;
        std::set<Id> novel;
        for(auto id:next) if(!known.count(id)) novel.insert(id);
        unsigned k=0,unseen=0,hit=0,newHit=0;
        p.each({},[&](Suggestion s,const Term&){
            ++k;
            if(!hit && next.count(s.id)) hit=k;
            if(!known.count(s.id)) {
                ++unseen;
                if(!newHit && novel.count(s.id)) newHit=unseen;
            }
            return unseen<10;
        });
        one+=hit==1;three+=hit && hit<=3;ten+=hit && hit<=10;
        fresh+=!novel.empty();freshTen+=newHit && newHit<=10;
    }
};
struct Probe {unsigned order;std::string text;};
}
int main(int argc,char** argv) try {
    require(argc==6,"usage: forecast-eval model.bzf heldout.tsv dev|test count export.tsv");
    auto table=std::make_unique<Table>();
    baizhi::forecast::import(argv[1],*table);
    const bool development=Code(argv[3])=="dev";
    require(development || Code(argv[3])=="test","unknown partition");
    const unsigned limit=number(argv[4]);
    std::map<std::string,Score> results;
    Generator rng;
    std::vector<Probe> selection;
    unsigned dialogues=0,turns=0,full=0;
    lines(argv[2],[&](Code line) {
        auto source=take(line,'\t');
        // Split entire conversations, never the individual turns.
        if((rng.pick(4)==0)!=development) return;
        ++dialogues;
        std::vector<std::wstring> messages;
        while(!line.empty()) messages.push_back(message(take(line,'\t')));
        Trace trace,shorter;
        Projection projection,last;
        for(size_t i=0;i<messages.size();++i) {
            const auto& current=messages[i];
            if(i) {
                ++turns;
                full+=trace.count==capacity;
                projection.project(table.get(),trace);
                last.project(table.get(),shorter);
                std::set<Id> next,known;
                Id first=0;
                table->scan(unsigned(current.size()),[&](unsigned p){return symbol(current[p]);},
                            [&](Id id,unsigned begin,unsigned end) {
                    const auto& term=table->terms[id];
                    if(term.text()!=Text(current).substr(begin,end-begin)) return;
                    next.insert(id);
                    if(!first) first=id;
                });
                table->scan(trace.count,[&](unsigned p){return trace.at(p).feature;},
                            [&](Id id,unsigned begin,unsigned end) {
                    if(trace.at(begin).clause==trace.at(end-1).clause) known.insert(id);
                });
                auto name=std::string(source);
                results[name+"-last"].measure(last,next,known);
                results[name+"-long"].measure(projection,next,known);
                if(trace.count>160) {
                    results[name+"-160-last"].measure(last,next,known);
                    results[name+"-160-long"].measure(projection,next,known);
                }
                if(first && limit) {
                    auto& row=table->terms[first];
                    std::string abbr;
                    bool start=true;
                    for(auto ch:row.code()) {
                        if(start) abbr+=ch;
                        start=ch=='\'';
                    }
                    // Stable sample priorities do not depend on rank or
                    // which model will later run the exported trial.
                    const unsigned order=token(current)^uint32_t(i*0x9e3779b9u);
                    std::ostringstream text;
                    text<<name<<(known.count(first)?"Again":"New")<<'\t'<<cue(messages,i,capacity)
                        <<'\t'<<abbr<<'\t'<<encode(row.text())<<'\n';
                    selection.push_back({order,text.str()});
                }
            }
            trace.append(current);trace.pause(true);
            shorter={};shorter.append(current);shorter.pause(true);
        }
    });
    std::cout<<argv[3]<<" dialogs="<<dialogues<<" next turns="<<turns<<" full windows="<<full<<"\n";
    for(auto& [name,s]:results) {
        std::cout<<name<<" n="<<s.n<<" hit@1/3/10="<<s.one<<"/"<<s.three<<"/"<<s.ten
                 <<" new@10="<<s.freshTen<<"/"<<s.fresh<<"\n";
    }
    std::sort(selection.begin(),selection.end(),[](auto& a,auto& b){
        return a.order!=b.order?a.order<b.order:a.text<b.text;
    });
    if(limit) {
        std::ofstream out(argv[5]);
        for(unsigned i=0;i<std::min<size_t>(limit,selection.size());++i) out<<selection[i].text;
        out.close();
        require(bool(out),"write trial data");
    }
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"forecast evaluation: "<<e.what()<<"\n";
    return 1;
}
