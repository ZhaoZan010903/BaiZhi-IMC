#include <baizhi/session.hpp>
#include "intelligence.hpp"
#include "custom.hpp"
#include "fixture.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace baizhi;
using namespace baizhi::forecast;
void check(bool ok,const char* msg) {if(!ok) throw std::runtime_error(msg);}
int rank(Session& s,Text text) {
    const auto& v=s.view().items;
    auto it=std::find(v.begin(),v.end(),text);
    return it==v.end() ? 0 : int(it-v.begin()+1);
}
void relationships(const distribution::Model& model) {
    const auto& header=model.header;
    check(header.valid() && header.terms>40000 && header.links>1500000,"distribution coverage");
    unsigned links=0,direct=0;
    for(unsigned i=1;i<header.terms;++i) {
        const auto& t=model.terms[i];
        check(t.start==links && t.degree<=72 && t.degree<=header.links-links &&
              model.find(t.key,t.length)==i,"distribution index");
        for(unsigned j=0;j<t.degree;++j) {
            const auto& edge=model.links[links++];
            check(edge.to && edge.to<header.terms && edge.to!=i && edge.confidence,"distribution edge");
            direct+=edge.direct>0;
        }
    }
    check(links==header.links && direct>0 && direct<links,"direct and indirect coverage");
    distribution::Predictor p;
    Trace t;t.append(L"今天的会议讨论了项目进度");
    p.read(&model,t);check(p.active(),"live distribution state");
    p.clear();p.reweight(t);
    check(!p.active() && !p.score(L"项目"),"empty after reset");
    std::cout<<"PASS "<<header.terms-1<<" semantic features, "<<direct<<" direct, "
             <<links-direct<<" indirect links\n";
}
void graph(const Table& model) {
    check(model.info.valid() && model.info.terms>15000 && model.info.dialogs>8000 &&
          model.info.turns>100000,"training coverage");
    unsigned links=0,replies=0,across=0;
    for(unsigned i=1;i<=model.info.terms;++i) {
        const auto& row=model.terms[i];
        check(model.lookup(row.text())==i && row.size>=2 && row.size<=width && row.length<=letters,
              "term text and bounded probe");
        check(std::count(row.code().begin(),row.code().end(),'\'')+1==row.size,"word syllables");
        replies+=row.reply();
        check(row.count()<=fanout,"fanout bounds");
        for(unsigned j=0;j<row.count();++j) {
            const auto& e=model.links[i][j];
            check(e.target>0 && e.target<=model.info.terms && e.target!=i && (e.nearScore || e.turnScore),
                  "invalid link");
            ++links;across+=e.turnScore>=15;
        }
    }
    check(links==model.info.edges && across>50000 && replies>60,"link accounting");
    std::cout<<"PASS forecast "<<model.info.terms<<" terms, "<<links<<" directed links, "
             <<across<<" across turns, "<<replies<<" approved replies\n";
}
void window(const Table& model) {
    Trace t;
    Projection projection;
    t.append(L"火锅");t.pause(true);
    auto first=t.at(0).feature;
    for(int n=0;n<8;++n) {t.append(std::wstring(60,L'龘'));t.pause(true);}
    t.append(std::wstring(18,L'龘'));
    check(t.count==500 && t.at(0).feature==first && t.turn==9,"500-character window across short turns");
    projection.project(&model,t);
    check(projection.affinity(L"火锅")>30.f,"old term at the window edge");
    bool ready=false;
    projection.suggest("hg",[&](Text w,float){ready|=w==L"火锅";});
    check(ready,"typed retrieval after nine turns");
    t.append(L"龘");projection.project(&model,t);
    check(t.count==500 && t.at(0).feature!=first && projection.affinity(L"火锅")==0,"501st input evicts oldest");
    t={};t.append(L"火");t.pause(false);t.append(L"锅");t.pause(true);
    projection.project(&model,t);
    check(!projection.active(),"a word cannot straddle punctuation");
    t={};t.append(L"这家酒店旁边有餐馆");t.pause(true);
    projection.project(&model,t);
    unsigned predictions=0;
    projection.each({},[&](Suggestion row,const forecast::Term&){
        check(row.value>=22.f && row.id,"prediction score");++predictions;return true;
    });
    check(predictions>=3,"next-turn retrieval");
    for(auto spelling:{"j","jiu","cang","f'j","fj","jd","jiudian","xyzz"}) {
        projection.suggest(spelling,[&](Text text,float) {
            auto id=model.lookup(text);
            check(id && phonetic::match(spelling,model.terms[id].code())!=phonetic::None,"wrong reading suggested");
        });
    }
    projection.suggest({},[&](Text text,float){
        auto id=model.lookup(text);
        check(id && model.terms[id].reply(),"untyped suggestion outside approved set");
    });
}
void lifetime(const Lexicon& lex) {
    fixture::Profile f;
    Intelligence brain;
    brain.memory.open(f.stem);brain.reset();
    Intelligence::SavedField keep;
    auto text=std::wstring(40,L'我')+L"会议";
    Candidate spoken{text,80,17};
    check(language::sensitive(text) && language::contextOnly(spoken),"long Han is transient only");
    brain.learn(lex,0,0,"test",spoken,spoken,false,false);
    check(brain.save(keep,0) && keep.trace.count==text.size(),"preserve long context");
    auto old=keep;
    old.last-=std::chrono::seconds(91);
    brain.reset();
    check(!brain.restore(old,lex,0),"expiry");
    check(brain.restore(keep,lex,0),"current epoch");
    brain.memory.reset(true);
    check(!brain.restore(keep,lex,0),"forget invalidates snapshots");
    brain.reset();
    Candidate sensitive{L"someone@example.org",9,18};
    brain.learn(lex,0,0,"test",spoken,spoken,false,false);
    brain.learn(lex,0,0,"test",sensitive,sensitive,false,false);
    check(!brain.save(keep,0) && !keep.trace.count,"sensitive reset");
    for(unsigned mode:{Modes::NoLearning,Modes::NoNeural,Modes::NoTopics,Modes::NoDialogue,Modes::NoContext,
                       Modes::NoAdaptive}) {
        brain.reset();brain.learn(lex,mode,0,"test",spoken,spoken,false,false);
        check(!brain.save(keep,mode),"disabled snapshot");
    }
    brain.reset();
    Candidate repaired{L"火锅",3,12};repaired.corrected=true;
    brain.learn(lex,0,0,"abc",repaired,repaired,false,false);
    check(!brain.save(keep,0),"unconfirmed correction cannot seed a field");
    std::cout<<"PASS forecast exact 500/501 boundary, clause splits, TTL, privacy and epoch reset\n";
}
void punctuation(const wchar_t* path) {
    fixture::Profile f;
    Modes panel;panel.open(f.stem);
    Session s;check(s.open(path,f.stem),"punctuation session");
    auto prompt=[&] {
        s.reset();fixture::type(s,"kaihui");
        const auto pos=rank(s,L"开会");
        check(pos>0 && s.click(pos-1)==L"开会","punctuation prompt");
    };
    struct Mark {unsigned key;bool shift;Text text;};
    constexpr Mark pauses[]{
        {VK_OEM_COMMA,false,L"，"},{VK_OEM_5,false,L"、"},{VK_OEM_1,true,L"："},
        {VK_OEM_COMMA,true,L"《"},{VK_OEM_PERIOD,true,L"》"},
        {'9',true,L"（"},{'0',true,L"）"},{VK_OEM_4,false,L"【"},{VK_OEM_6,false,L"】"},
        {VK_OEM_4,true,L"｛"},{VK_OEM_6,true,L"｝"},{VK_OEM_7,false,L"‘"},{VK_OEM_7,true,L"“"}
    };
    panel.set(Modes::Known,Modes::Continuous);
    for(const auto& mark:pauses) {
        prompt();
        check(s.key(mark.key,mark.shift)==mark.text,"inline mark");
        if(mark.key==VK_OEM_7)
            check(s.key(mark.key,mark.shift)==(mark.shift?L"”":L"’"),"closing quote");
        check(!s.view().continuation && !s.candidateCount(),"no replies at an inline pause");
        check(s.pauseField(0),"inline marks keep committed context");s.forgetField(0);
    }
    constexpr Mark endings[]{
        {VK_OEM_PERIOD,false,L"。"},{VK_OEM_2,true,L"？"},{'1',true,L"！"},{VK_OEM_1,false,L"；"}
    };
    for(const auto& mark:endings) {
        panel.set(Modes::Known,Modes::Continuous);prompt();
        check(s.key(mark.key,mark.shift)==mark.text && s.view().continuation && s.candidateCount(),
              "sentence end offers replies when enabled");
        panel.set(Modes::Continuous,0);s.refreshModes();
        check(!s.view().continuation && !s.candidateCount() && s.click(0).empty(),"switch dismisses old replies");
        prompt();check(s.key(mark.key,mark.shift)==mark.text && !s.view().continuation,"opt-in only");
    }
    for(unsigned blocked:{Modes::NoDialogue,Modes::NoContext}) {
        panel.set(Modes::Known,Modes::Continuous|blocked);prompt();
        check(s.key(VK_OEM_2,true)==L"？" && !s.view().continuation && !s.pauseField(0),
              "privacy takes priority over continuous replies");
    }
    std::cout<<"PASS punctuation boundaries, title and quote pairs, live switches and privacy\n";
}
void senses(const wchar_t* path) {
    using namespace baizhi::semantics;
    check(domains>=70 && std::size(weights)>20000,"semantic coverage");
    for(unsigned i=0;i<4096;++i) {
        check(offsets[i]<=offsets[i+1],"topic index order");
        for(auto j=offsets[i];j<offsets[i+1];++j) {
            auto& w=weights[j];
            check(w.domain<domains && (w.key>>20)==i && (w.cue||w.target) &&
                  w.length>=2 && w.length<=6,"invalid semantic weight");
        }
    }
    // No target word appears in the cues. Repeating a previous word would
    // not solve any of these spelling decisions.
    Context meaning;
    Trace t;
    t.append(L"火锅");t.pause(true);
    t.append(std::wstring(498,L'龘'));
    meaning.read(t);
    check(meaning.score(L"出发")>meaning.score(L"处罚")+.12f,"meal at 500 affects a different word");
    t.append(L"龘");meaning.read(t);
    check(!meaning.score(L"出发"),"501 drops the source of semantic evidence");
    fixture::Profile f;
    Modes panel;panel.open(f.stem);
    Session s;check(s.open(path,f.stem),"sense session");
    auto submit=[&](std::string_view key,Text text) {
        fixture::type(s,key);
        auto pos=rank(s,text);
        check(pos>0 && s.click(pos-1)==text,"cue must be confirmed through the keyboard");
        s.boundary();
    };
    auto expect=[&](Text text) {
        fixture::type(s,"chufa");
        check(rank(s,text)==1 && s.view().preedit==L"chufa","semantic homophone");
        check(s.key(VK_RETURN,false)==L"chufa","homophone never replaces raw keys");
    };
    panel.set(Modes::Known,Modes::NoLearning);
    s.reset();expect(L"出发");
    // One short topic, the same initials. Keep a visible, real dictionary
    // entry without forcing it ahead of the user's more common reading.
    auto hint=[&](const char* code,Text cue,Text target) {
        s.reset();submit(code,cue);
        fixture::type(s,"cf");
        const auto index=rank(s,target);
        check(index>0 && index<=3,"initials should retain a verified topic candidate");
        check(s.click(index-1)==target && !s.composing(),"short topic must consume both keys");
    };
    hint("huoguo",L"火锅",L"出发");
    hint("chengxu",L"程序",L"触发");
    hint("chengfa",L"乘法",L"除法");
    hint("weigui",L"违规",L"处罚");
    s.reset();submit("huoguo",L"火锅");expect(L"出发");
    s.reset();submit("chengxu",L"程序");expect(L"触发");
    s.reset();submit("weigui",L"违规");expect(L"处罚");
    s.reset();submit("chengfa",L"乘法");expect(L"除法");
    s.reset();submit("huoguo",L"火锅");submit("huidiao",L"回调");expect(L"触发");
    s.reset();submit("huidiao",L"回调");submit("huoguo",L"火锅");expect(L"出发");
    for(auto mode:{Modes::NoContext,Modes::NoDialogue,Modes::NoTopics,Modes::NoNeural,
                   Modes::NoAdaptive,Modes::Cautious}) {
        s.reset();panel.set(Modes::Known,mode|Modes::NoLearning);
        submit("chengfa",L"乘法");expect(L"出发");
    }
    s.reset();panel.set(Modes::Known,0);
    fixture::type(s,"chufa");
    int slot=rank(s,L"处罚")-1;
    check(slot>=0,"manual preference available");
    s.click(Session::pinCommand-slot);
    s.reset();submit("chengfa",L"乘法");expect(L"处罚");
    std::cout<<"PASS meanings for identical keys, new target at 500, switches, topic changes and manual pins\n";
}
void sparseModel(const Lexicon& lex,const wchar_t* path) {
    const auto* table=lex.conditionalModel();
    check(table && table->info.valid() && table->info.groups>10000 && table->info.rows>1500000,
          "sparse feature coverage");
    unsigned rows=0,classes=0,topic=0;
    for(unsigned i=0;i<table->info.groups;++i) {
        const auto& g=table->groups[i];
        check(table->lookup(g.key)==&g && g.first==rows && g.base==classes && g.count,
              "sparse index ranges");
        for(unsigned j=0;j<g.count;++j) {
            auto& r=table->rows[rows++];
            check((!j || table->rows[rows-2].key<r.key) && r.share>=128 && r.support>=4 &&
                  r.winner<g.words,"sorted evidence for one spelling");
            topic+=r.key&1;
        }
        classes+=g.words;
    }
    check(rows==table->info.rows && classes==table->info.terms && topic && topic<rows,
          "sparse table extent");
    Trace t;
    check(!sparse::Decision(table,"chufa",2,t).activeClasses(),"empty trace is free");
    t.append(L"火锅");t.pause(true);
    sparse::Decision decision(table,"chufa",2,t);
    check(decision.activeClasses()==4 && decision.lookups()==1 && decision.score(L"城市")==0,
          "one matched reading, one previous pair");
    check(!sparse::Decision(table,"chuf",2,t).activeClasses() &&
          !sparse::Decision(table,"chu'fa",1,t).activeClasses(),"no expert for unrelated code");
    t.append(std::wstring(498,L'龘'));
    sparse::Decision distant(table,"chu'fa",2,t);
    check(distant.activeClasses()==4 && distant.lookups()<=capacity-1+sparse::span,"bounded sparse lookups");
    fixture::Profile f;
    Modes panel;panel.open(f.stem);panel.set(Modes::Known,Modes::NoLearning);
    std::wstring why;
    check(UserLexicon::save(f.stem,L"zzcity\t这是我第一次来这个\nzzthat\t那\nzzalso\t还有\n",why),
          "sparse regression setup");
    Session s;check(s.open(path,f.stem),"sparse session");
    auto query=[&](std::string_view key,Text prefix,std::string_view raw,Text target) {
        s.reset();fixture::type(s,key);check(s.click(0)==prefix,"sparse cue acceptance");
        fixture::type(s,raw);check(rank(s,target)==1,"whole word must outweigh weak seam");
    };
    query("zzcity",L"这是我第一次来这个","chengshi",L"城市");
    query("zzthat",L"那","yijing",L"已经");
    query("zzalso",L"还有","yiliao",L"医疗");
    std::cout<<"PASS "<<table->info.groups<<" sparse readings, "<<rows<<" conditional weights, "
             <<topic<<" topical, chufa classes="<<decision.activeClasses()<<"\n";
}
void fields(const wchar_t* path) {
    fixture::Profile f;
    Modes panel;panel.open(f.stem);
    std::wstring why;
    check(UserLexicon::save(f.stem,L"zzmeal\t今天晚上一起去吃火锅\nzzmovie\t我想换一部电影\n",why),
          "context fixtures");
    Session s;check(s.open(path,f.stem),"session");
    auto commit=[&](std::string_view key,Text target){
        check(s.replaceSpelling(key) && s.click(0)==target,"fixture commit");
    };
    auto meal=[&]{commit("zzmeal",L"今天晚上一起去吃火锅");s.boundary();};
    check(!s.resumeField(0) && !s.pauseField(Session::fieldSlots),"unbound slots");
    s.reset();fixture::type(s,"hg");
    int cold=rank(s,L"火锅");
    s.reset();meal();
    check(s.pauseField(0) && !s.composing() && !s.candidateCount(),"park only confirmed text");
    fixture::type(s,"hg");
    check(rank(s,L"火锅")==cold,"no carry into another editor");
    s.reset();commit("zzmovie",L"我想换一部电影");s.boundary();
    check(s.pauseField(1) && s.resumeField(0),"independent fields");
    fixture::type(s,"hg");
    int warm=rank(s,L"火锅");
    check(warm>0 && warm<=3 && (cold==0 || warm<cold),"recover previous editor's phrase");
    check(s.key(VK_RETURN,false)==L"hg","restored context never edits raw text");
    check(!s.resumeField(0) && s.resumeField(1),"one-shot slot");
    s.reset();meal();check(s.pauseField(2),"store before clear");s.clearLearning(true);
    check(!s.resumeField(2),"clear all fields");
    meal();check(s.pauseField(0),"store before privacy change");
    panel.set(Modes::Known,Modes::NoContext);s.refreshModes();
    panel.set(Modes::Known,0);s.refreshModes();
    check(!s.resumeField(0),"context switch erases suspended fields");
    meal();fixture::type(s,"h");
    check(!s.pauseField(0) && !s.resumeField(0),"unconfirmed input is not parked");
    s.reset();commit("zzmeal",L"今天晚上一起去吃火锅");
    check(s.key(VK_OEM_COMMA,false)==L"，","comma");
    check(s.pauseField(0),"keep confirmed context across comma");
    s.forgetField(0);check(!s.resumeField(0),"destroyed editor");
    meal();s.passed(VK_LEFT);check(!s.pauseField(0),"cursor movement");
    std::cout<<"PASS isolated editors, same-field resume, raw spelling, snapshots and privacy switches\n";
}
}
int wmain(int argc,wchar_t** argv) try {
    if(argc!=2) return 2;
    Lexicon lex;check(lex.open(argv[1]) && lex.forecastModel() && lex.wordRelations(),"forecast dictionary");
    relationships(*lex.wordRelations());
    graph(*lex.forecastModel());window(*lex.forecastModel());lifetime(lex);fields(argv[1]);punctuation(argv[1]);
    senses(argv[1]);sparseModel(lex,argv[1]);
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"Forecast: "<<e.what()<<'\n';
    return 1;
}
