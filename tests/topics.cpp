#include <baizhi/session.hpp>
#include "intelligence.hpp"
#include "fixture.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace baizhi;
namespace fs=std::filesystem;
void check(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
using fixture::type;
int position(const Session& s,std::wstring_view text) {
    for(unsigned n=0;n<s.candidateCount();++n) if(s.candidateText(n)==text) return int(n);
    return -1;
}
void pick(Session& s,std::string_view code,std::wstring_view text) {
    type(s,code);
    int pos=position(s,text);
    if(pos<0) std::cerr<<"Unresolved context: "<<code<<'\n';
    check(pos>=0 && s.highlight(unsigned(pos)) && s.click(pos%5)==text,"commit context");
}

void spellings() {
    using namespace phonetic;
    check(match("xi'an","xi'an")==Full && match("xi'an","xian")==None,"explicit syllables");
    check(match("xian","xi'an")==Full && match("jia","ji'a")==Full,"ambiguous joint spelling");
    check(match("xianr","xi'an'ren")==Mixed && match("xar","xi'an'ren")==Mixed,"mixed reading");
    check(match("xianre","xi'an'ren")==Prefix && !match("xianq","xi'an'ren"),"completion");
    check(match("ni'h","ni'hao")==Mixed && !match("n'ihao","ni'hao"),"boundary checks");
    check(!match("abc","") && !match(std::string(97,'a'),std::string(97,'a')),"length bounds");
    unsigned variants=0;
    for(auto& entry:topics::words) {
        auto parts=topics::spelling(entry);
        std::string full,abbr,mixed;
        bool start=true;
        for(auto c:parts) {
            if(c=='\'') {start=true;continue;}
            full+=c;
            if(start) abbr+=c;
            if(start || abbr.size()%2) mixed+=c;
            start=false;
        }
        check(abbr.size()==topics::text(entry).size(),"aligned units");
        check(match(full,parts)==Full && match(parts,parts)==Full,"all exact readings");
        check(match(abbr,parts)>=Mixed && match(mixed,parts)>=Mixed,"all mixed readings");
        variants+=4;
    }
    std::cout<<"PASS "<<variants<<" local spellings, apostrophes, mixed initials and invalid boundaries\n";
}
void trace() {
    topics::Trace t;
    t.append(L"加油站");
    auto car=t.label();
    check(car && topics::lookup("youxiang",&t).word()==L"油箱","automotive sense");
    t.close();
    for(unsigned n=1;n<topics::turns;++n) {
        t.append(L"嗯");t.close();
        auto hit=topics::lookup("youxiang",&t);
        check(hit && hit.word()==L"油箱","six-turn score lifetime");
    }
    t.append(L"嗯");t.close();
    check(!topics::lookup("youxiang",&t),"old score evicted");
    t.append(L"发送邮");t.append(L"件");
    check(t.label() && t.label()!=car && topics::lookup("youxiang",&t).word()==L"邮箱","cross-commit features");
    t={};t.append(L"好");
    check(!t.label() && !topics::lookup("youxiang",&t),"unigram alone is insufficient");
}
void context(const wchar_t* lex) {
    fixture::Profile t;
    Session s;
    Modes flags;flags.open(t.stem);
    check(s.open(lex,t.stem),"open");
    auto probe=[&](unsigned mask) {
        flags.set(Modes::Known,mask|Modes::NoLearning);
        s.reset();pick(s,"qiche",L"汽车");s.boundary();type(s,"youxiang");
        check(s.view().preedit==L"youxiang","context changed literal");
        return s.candidateText(0);
    };
    check(probe(0)==L"油箱","contextual homophone");
    for(auto mask:{Modes::NoContext,Modes::NoAdaptive,Modes::NoTopics,Modes::NoNeural,Modes::NoDialogue,Modes::Cautious})
        check(probe(mask)==L"邮箱","disabled or cautious mode");
    check(probe(0)==L"油箱" && s.key(VK_RETURN,false)==L"youxiang","literal remains available");
    s.reset();pick(s,"qiche",L"汽车");s.passed(VK_LEFT);type(s,"youxiang");
    check(s.candidateText(0)==L"邮箱","caret reset");
    s.reset();pick(s,"qiche",L"汽车");s.boundary();
    flags.set(Modes::NoTopics,Modes::NoTopics);s.refreshModes();
    flags.set(Modes::NoTopics,0);s.refreshModes();type(s,"youxiang");
    check(s.candidateText(0)==L"邮箱","turning off topics erases state");
    for(unsigned age:{1u,3u,6u,7u}) {
        s.reset();pick(s,"kaihui",L"开会");s.boundary();
        for(unsigned n=1;n<age;++n) {pick(s,"hao",L"好");s.boundary();}
        type(s,"ji'de'zhuns");
        check((position(s,L"记得准时参加")>=0)==(age<=6),"cross-turn reply range");
    }
    s.reset();pick(s,"qiche",L"汽车");type(s,"haodi");
    check(s.candidateText(0)==L"好滴" && s.view().reading==L"hao'di","valid spelling unaffected");
    s.reset();type(s,"chaxunjieguo");
    check(position(s,L"查询结果")>=0 && s.view().reading==L"cha'xun'jie'guo","exact phrase display");
    flags.set(Modes::Known,0);
    s.reset();type(s,"youxiang");
    check(s.candidateText(0)==L"邮箱","default");
    s.click(Session::pinCommand);
    s.reset();pick(s,"qiche",L"汽车");s.boundary();type(s,"youxiang");
    check(s.candidateText(0)==L"邮箱","manual pin is stronger than context");
    s.clearLearning(true);
}
void midComposition(const wchar_t* path) {
    fixture::Profile dir;
    Session user,other;
    Modes switches;
    switches.open(dir.stem);
    check(user.open(path,dir.stem) && other.open(path,dir.stem),"shared options");
    switches.set(Modes::Known,Modes::NoLearning);
    auto test=[&](auto change) {
        user.reset();
        pick(user,"qiche",L"汽车");
        user.boundary();
        type(user,"you");
        change();
        type(user,"xiang");
        check(user.view().preedit==L"youxiang" && user.candidateText(0)==L"邮箱","mid-composition context reset");
    };
    test([&] {other.clearLearning(true);});
    test([&] {switches.set(Modes::NoContext,Modes::NoContext);});
    switches.set(Modes::Known,Modes::Continuous);
    user.reset();pick(user,"kaihui",L"开会");user.boundary();
    check(user.view().continuation,"live continuation");
    other.clearLearning(true);
    user.refreshModes();
    check(!user.view().continuation && !user.candidateCount(),"erased context popup dismissed");
    switches.set(Modes::Known,0);
    user.reset();type(user,"you");
    switches.set(Modes::NoLearning,Modes::NoLearning);
    type(user,"xia");
    switches.set(Modes::NoLearning,0);
    type(user,"ng");
    auto pos=position(user,L"油箱");
    check(pos>=0 && user.highlight(unsigned(pos)) && user.click(pos%5)==L"油箱","private selection");
    Preferences prefs;prefs.open(dir.stem);
    check(prefs.bonus("youxiang",L"油箱")==0,"privacy sticks for the composition");
    user.reset();pick(user,"youxiang",L"油箱");
    check(prefs.bonus("youxiang",L"油箱")>0,"next composition obeys new settings");
}
void transfer(const wchar_t* lex) {
    fixture::Profile t;
    Session s;
    check(s.open(lex,t.stem),"learning");
    auto prompt=[&](bool first) {
        s.reset();
        if(first) pick(s,"beijing",L"北京"); else pick(s,"shanghai",L"上海");
        s.boundary();pick(s,"hao",L"好");s.boundary();
    };
    for(unsigned n=0;n<3;++n) {
        prompt(true);pick(s,"mingtian",L"明天");pick(s,"chufa",L"出发");
        prompt(false);pick(s,"mingtian",L"明天");pick(s,"jianmian",L"见面");
    }
    prompt(true);type(s,"mt");
    check(position(s,L"明天出发")==1,"first two-turn choice");
    prompt(false);type(s,"mt");
    check(position(s,L"明天见面")==1,"second two-turn choice");
    s.clearLearning(true);
    // The new lattice already resolves 明天出发 without training. Use
    // a rarer reading of the same initials to test actual transfer.
    auto novel=[&]() {
        s.reset();pick(s,"jiayouzhan",L"加油站");s.boundary();type(s,"mingtcf");
        return position(s,L"明天采访");
    };
    const auto baseline=novel();
    check(baseline<0 || baseline>2,"cold prompt has no top-three answer");
    for(unsigned n=0;n<3;++n) {
        s.reset();pick(s,"qiche",L"汽车");s.boundary();
        pick(s,"mingtian",L"明天");pick(s,"caifang",L"采访");
    }
    check(novel()==1,"personal reply transfers to related prompt");
    Modes flags;
    flags.open(t.stem);
    flags.set(Modes::NoLearning,Modes::NoLearning);
    check(novel()==baseline,"private mode isolates topic transfers");
    flags.set(Modes::Known,0);
    Session peer;check(peer.open(lex,t.stem),"peer");
    peer.clearLearning(true);
    check(novel()==baseline,"cross-process reset");
    Lexicon dict;check(dict.open(lex),"lexicon");
    Intelligence ai;
    ai.reset();
    Candidate meeting{L"开会",6,18},sensitive{L"123456",6,0};
    ai.learn(dict,0,0,"kaihui",meeting,meeting,false,false);
    ai.boundary(0);
    ai.learn(dict,0,0,"",sensitive,sensitive,false,false);
    std::vector<Candidate> list;
    ai.rank(dict,0,0,"jd",list);
    check(list.empty(),"sensitive commit breaks history");
}
}
int wmain(int argc,wchar_t** argv) try {
    if(argc!=2) return 2;
    spellings();
    trace();
    context(argv[1]);
    midComposition(argv[1]);
    transfer(argv[1]);
    std::cout<<"PASS topic and reply expiry, protected spellings, manual rules, transfer, privacy and reset\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"Topic test: "<<e.what()<<'\n';
    return 1;
}
