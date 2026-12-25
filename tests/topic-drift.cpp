// Exercise the candidate pool and the actual opt-in, click-only replies
// separately, in chronological order. Pass the compiled lexicon, dev/test,
// and one or more public held-out dialogue TSVs. No profile is opened.
#include <baizhi/session.hpp>
#include "lexicon.hpp"
#include "modes.hpp"
#include "intelligence.hpp"
#include "../tools/writing_data.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#include <set>

namespace {
using namespace baizhi;
using namespace baizhi::forecast;
using namespace writing_data;
std::wstring message(Code line) {
    require(!line.empty() && line.size()<=1024*1024,"invalid turn size");
    std::wstring text(line.size(),0);
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,line.data(),int(line.size()),text.data(),int(text.size()));
    require(n>0,"invalid UTF-8");
    text.resize(n);
    return text;
}

void drift() {
    // Synthetic context graph. It has a topic switch, an unrelated reply,
    // and more than 128 distractors, without relying on any corpus answers.
    auto table=std::make_unique<Table>();
    auto add=[&](Text word,Code parts,bool reply=false) {
        const Id id=Id(++table->info.terms);
        auto& t=table->terms[id];
        require(word.size()<=width && parts.size()<=letters,"fixture size");
        t.tag=token(word);
        t.size=uint8_t(word.size());t.length=uint8_t(parts.size());
        std::copy(word.begin(),word.end(),t.value);
        std::copy(parts.begin(),parts.end(),t.reading);
        t.salience=255;t.edges=reply?128:0;
        require(table->insert(id),"cannot index fixture");
        return id;
    };
    auto edge=[&](Id src,Id dst,uint8_t weight) {
        auto& count=table->terms[src].edges;
        table->links[src][count++]={dst,0,weight};
        ++table->info.edges;
    };
    const auto rain=add(L"降雨","jiang'yu");
    const auto umbrella=add(L"雨伞","yu'san");
    const auto rainReply=add(L"记得带伞","ji'de'dai'san",true);
    const auto invoice=add(L"发票","fa'piao");
    const auto refund=add(L"报销","bao'xiao");
    const auto financeReply=add(L"请再核对","qing'zai'he'dui",true);
    const auto calendar=add(L"日程","ri'cheng");
    const auto timeWord=add(L"时间","shi'jian");
    const auto exercise=add(L"练习","lian'xi");
    const auto practice=add(L"实践","shi'jian");
    // A strongly related noun is eligible only when spelled. It must
    // not displace a separately approved, sufficiently supported reply.
    edge(rain,umbrella,230);edge(rain,rainReply,150);
    edge(invoice,refund,230);edge(invoice,financeReply,212);
    edge(calendar,timeWord,230);edge(exercise,practice,230);
    Projection p;
    Trace trace;
    auto show=[&](Code input,Id wanted) {
        bool found=false;
        p.suggest(input,[&](Text w,float) {
            auto id=table->lookup(w);
            require(id,"only terms from the graph may appear");
            if(input.empty()) require(table->terms[id].reply(),"unapproved automatic suggestion");
            else require(phonetic::match(input,table->terms[id].code())!=phonetic::None,"spelling mismatch");
            found|=id==wanted;
        });
        return found;
    };
    auto close=[&](Text text) {
        trace.append(text);trace.pause(true);p.project(table.get(),trace);
    };
    close(L"降雨");
    float old=p.affinity(L"雨伞"),weight=p.boost(L"雨伞");
    require(old>0 && weight>0 && show({},rainReply),"direct reply not retrieved");
    trace.append(L"发票");p.project(table.get(),trace);
    require(!show({},rainReply) && !show({},financeReply),"reply shown before the new turn ended");
    trace.pause(true);p.project(table.get(),trace);
    require(p.affinity(L"雨伞")<old && p.boost(L"雨伞")<weight &&
            p.boost(L"报销")>p.boost(L"雨伞"),"stale topic dominated the new subject");
    require(show({},financeReply) && !show({},rainReply),"old turn opened a popup");
    require(!show("yus",umbrella),"unconfirmed prefix revived an indirect cue");
    close(L"请再核对");close(L"发票");
    require(!show({},financeReply),"repeated approved reply");
    trace={};trace.append(L"降");trace.pause(false);close(L"雨");
    require(!p.active(),"cross-punctuation association");

    // Repeated older cues must not outweigh a clear change of subject.
    // Cross the 16-bit turn counter boundary as well.
    auto winner=[&](Code raw) {
        Id id=0;
        p.each(raw,[&](Suggestion item,const forecast::Term&) {id=item.id;return false;});
        return id;
    };
    trace={};trace.clause=trace.turn=65532;
    for(unsigned i=0;i<4;++i) close(L"日程");
    require(winner("sj")==timeWord && winner("shi'jian")==timeWord,"initial subject was lost");
    close(L"练习");
    require(winner("sj")==practice && winner("shi'jian")==practice &&
            p.affinity(L"实践")>p.affinity(L"时间"),"old subject biased a homophone");

    // A direct mention can be recalled with a complete set of initials
    // until its first character falls out of the ring.
    trace={};trace.append(L"降雨");trace.pause(true);
    std::wstring distractors;
    for(unsigned i=0;i<180;i++) {
        std::wstring pair{wchar_t(0x5900+i),wchar_t(0x6100+i)};
        add(pair,"ba'ji");
        distractors+=pair;
    }
    close(distractors);
    close(std::wstring(138,L'龘'));
    require(trace.count==capacity && show("jy",rain) && show("jiang'yu",rain),
            "a complete spelling was pruned by unrelated words");
    close(L"龘");
    require(!show("jy",rain) && !p.affinity(L"降雨"),"an evicted word survived");
    p.clear();p.reweight(trace);
    require(!p.active() && !p.boost(L"降雨") && !show({},rainReply),"reset resurrected history");
    std::cout<<"PASS topic switches, reply gates, typed recall and 500-character eviction\n";
}

struct Metric {
    unsigned turns{},full{},one{},three{},ten{},freshTen{},repeatedOne{},eligible{};
    unsigned visible{},first{},matches{},prefix{},count{},active{},accepted{},duplicate{};
    void report(std::string_view label) const {
        std::cout<<label<<" n="<<turns<<" full="<<full<<" pool@1/3/10="<<one<<"/"<<three<<"/"<<ten
            <<" new@10="<<freshTen<<" repeat@1="<<repeatedOne<<" eligible="<<eligible
            <<" offers="<<active<<" offerHit="<<accepted
            <<" visible="<<visible<<" items="<<count<<" exact@1/3="<<first<<"/"<<matches
            <<" opening@3="<<prefix<<" already_mentioned="<<duplicate<<"\n";
    }
};

constexpr unsigned options=Modes::NoLearning|Modes::Continuous;
struct Replay {
    const Lexicon& lex;
    const Table& table;
    Intelligence brain;
    Trace trace;
    Projection pool;
    void reset() {
        brain.reset();
        trace={};
        pool.clear();
    }
    void commit(Text turn) {
        for(unsigned i=0;i<turn.size();i+=32) {
            Candidate item{std::wstring(turn.substr(i,32)),8,16.f};
            brain.learn(lex,options,0,"zzpublic",item,item,false,false);
        }
        brain.boundary(options);
        trace.append(turn);trace.pause(true);
    }
    void measure(Text turn,Metric& group,Metric& total) {
        pool.project(&table,trace);
        std::set<Id> wanted,previous;
        bool eligible=false;
        table.scan(unsigned(turn.size()),[&](unsigned i){return symbol(turn[i]);},
            [&](Id id,unsigned i,unsigned end) {
                if(table.terms[id].text()!=turn.substr(i,end-i)) return;
                wanted.insert(id);
                eligible|=table.terms[id].reply();
            });
        table.scan(trace.count,[&](unsigned i){return trace.at(i).feature;},
            [&](Id id,unsigned i,unsigned end) {
                if(trace.at(i).clause==trace.at(end-1).clause) previous.insert(id);
            });
        unsigned rank=0,k=0,fresh=0,newRank=0;
        bool echo=false;
        pool.each({},[&](Suggestion s,const forecast::Term&) {
            if(++k==1) echo=s.repeated;
            if(!rank && wanted.count(s.id)) rank=k;
            if(!previous.count(s.id)) {
                ++fresh;
                if(!newRank && wanted.count(s.id)) newRank=fresh;
            }
            return fresh<10;
        });
        bool offered=false,accepted=false;
        pool.suggest({},[&](Text text,float) {
            auto id=table.lookup(text);
            require(id && table.terms[id].reply() && !previous.count(id),"automatic reply not allowed");
            offered=true;
            accepted|=wanted.count(id)!=0;
        });
        std::vector<Candidate> replies;
        brain.rank(lex,options,0,{},replies);
        require(replies.size()<=3,"too many replies");
        bool first=false,any=false,opening=false,repeated=false;
        for(const auto& reply:replies) {
            auto id=table.lookup(reply.text);
            require(reply.suggested && id && table.terms[id].reply(),"unapproved visible reply");
            const bool match=turn.find(reply.text)!=Text::npos;
            first|=(&reply==replies.data() && match);
            any|=match;
            repeated|=previous.count(id)!=0;
            opening|=turn.starts_with(reply.text);
        }
        for(auto* result:{&group,&total}) {
            ++result->turns;
            result->full+=trace.count==capacity;
            result->one+=rank==1;
            result->three+=rank && rank<=3;
            result->ten+=rank && rank<=10;
            result->freshTen+=newRank && newRank<=10;
            result->repeatedOne+=echo && rank==1;
            result->eligible+=eligible;
            result->visible+=!replies.empty();
            result->count+=unsigned(replies.size());
            result->first+=first;
            result->matches+=any;
            result->prefix+=opening;
            result->active+=offered;
            result->accepted+=accepted;
            result->duplicate+=repeated;
        }
    }
};
}
int wmain(int argc,wchar_t** argv) try {
    drift();
    if(argc<=2) return 0;
    require(argc>=4,"usage: topic-drift dictionary dev|test heldout.tsv ...");
    const bool dev=Text(argv[2])==L"dev";
    require(dev || Text(argv[2])==L"test","unknown partition");
    Lexicon lex;
    require(lex.open(argv[1]) && lex.forecastModel(),"cannot load dictionary");
    Replay replay{lex,*lex.forecastModel(),{},{},{}};
    Metric all;
    std::map<std::string,Metric> groups;
    for(int f=3;f<argc;f++) {
        Generator rng;
        auto path=fs::path(argv[f]).string();
        lines(path.c_str(),[&](Code line) {
            auto source=std::string(take(line,'\t'));
            if((rng.pick(4)==0)!=dev) return;
            replay.reset();
            while(!line.empty()) {
                auto next=message(take(line,'\t'));
                if(replay.trace.count)replay.measure(next,groups[source],all);
                replay.commit(next);
            }
        });
    }
    for(auto& [group,score]:groups)score.report(group);
    all.report(dev?"dev":"test");
    return 0;
} catch(std::exception& e) {
    std::cerr<<"topic-drift "<<e.what()<<"\n";
    return 1;
}
