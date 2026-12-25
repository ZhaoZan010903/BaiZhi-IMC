// Simulate a settings panel and two live editors on a synthetic profile.
// No desktop windows, Android editor contents or existing profiles are used.
#include <baizhi/session.hpp>
#include "fixture.hpp"
#include "custom.hpp"
#include "personal.hpp"
#include <iostream>

namespace {
using namespace baizhi;
using Text=std::wstring_view;
constexpr auto code="lfmy";
constexpr Text privateWord=L"蓝枫秘语";

void check(bool ok,const char* why) {if(!ok) throw std::runtime_error(why);}
unsigned rank(Session& s,Text word) {
    for(unsigned i=0;i<s.candidateCount();++i)
        if(s.candidateText(i)==word) return i+1;
    return 0;
}
void start(Session& s,std::string_view keys=code) {
    s.reset();
    check(s.replaceSpelling(keys) && !s.view().items.empty(),"composition");
}
void active(Session& s,Session& panel,Modes& flags,Personal& memory) {
    start(s);
    check(!rank(s,privateWord),"cold candidate");
    auto pin=[&] {
        flags.set(Modes::Known,0);
        check(memory.set(0,code,privateWord,Personal::Pin),"pin");
        start(s);
        check(rank(s,privateWord)==1,"visible pin");
    };
    auto refreshed=[&] {
        check(s.composing() && s.view().preedit==L"lfmy" && !s.view().items.empty() &&
              !rank(s,privateWord),"remove old result, preserve spelling");
    };
    pin();
    unsigned rev=s.candidateRevision();
    flags.set(Modes::Known,Modes::NoLearning);
    s.refreshModes();
    refreshed();
    check(s.candidateRevision()!=rev,"tell host to repaint");
    check(s.click(0).empty(),"old pointer event");
    refreshed();
    auto next=s.view().items[0];
    check(s.click(0)==next,"new pointer event");
    start(s);
    refreshed();
    flags.set(Modes::Known,0);
    start(s);
    check(rank(s,privateWord)==1,"pausing does not delete rules");

    for(unsigned key:{unsigned(VK_SPACE),unsigned('1'),unsigned(VK_OEM_PERIOD),unsigned(VK_OEM_4)}) {
        pin();
        panel.clearLearning(true);
        check(s.key(key,false).empty(),"old confirmation after clear");
        refreshed();
        check(s.key(VK_RETURN,false)==L"lfmy","literal input still works");
    }
    pin();
    check(memory.set(0,code,privateWord,0),"delete from another editor");
    check(!s.highlight(0),"old absolute selection");
    refreshed();
    pin();
    panel.clearLearning(true);
    s.click(Session::pinCommand);
    refreshed();
    bool unexpected=false;
    memory.visit(0,code,[&](const auto&){unexpected=true;});
    check(!unexpected,"old menu cannot pin a replacement");
    pin();
    start(panel);
    panel.click(Session::forgetCommand);
    check(s.click(0).empty(),"forgotten elsewhere");
    refreshed();
    pin();
    flags.set(Modes::Known,Modes::NoLearning);
    check(s.key('A',false).empty() && s.view().preedit==L"lfmya","keep typing during change");
    flags.set(Modes::Known,0);
    s.key(VK_BACK,false);
    refreshed();
    panel.clearLearning(true);
}
void fields(Session& s,Modes& flags,Personal& memory) {
    auto meal=[&] {
        start(s,"zzmeal");
        check(s.click(0)==L"今天晚上一起去吃火锅","meal");
        s.boundary();
    };
    start(s,"hg");
    auto cold=rank(s,L"火锅");
    for(unsigned bit:{Modes::NoContext,Modes::NoDialogue,Modes::NoNeural,Modes::NoAdaptive,Modes::NoTopics}) {
        meal();
        fixture::type(s,"hg");
        auto warm=rank(s,L"火锅");
        check(warm && (!cold || warm<cold),"active topic");
        flags.set(Modes::Known,bit);
        s.refreshModes();
        check(rank(s,L"火锅")==cold,"remove active topic on disable");
        flags.set(Modes::Known,0);
    }
    meal();
    check(s.pauseField(0),"park context");
    auto epoch=memory.epoch();
    // The desktop panel can toggle twice without a key in the parked host.
    for(int i=0;i<2;++i) if(flags.flip(Modes::NoContext)) memory.invalidate();
    check(!flags.flags() && memory.epoch()==epoch+1 && !s.resumeField(0),"off then on while hidden");
    meal();
    check(s.pauseField(1),"park again");
    fixture::Profile other;
    Personal separate;
    check(separate.open(other.stem),"independent profile");
    separate.invalidate();
    check(s.resumeField(1),"another profile cannot invalidate this one");
    fixture::type(s,"hg");
    check(rank(s,L"火锅")!=cold,"restore same editor");
    meal();
    s.passed(VK_LEFT);
    fixture::type(s,"hg");
    check(rank(s,L"火锅")==cold,"cursor reset");

    flags.set(Modes::Known,Modes::Continuous);
    start(s,"kaihui");
    check(s.click(0)==L"开会","meeting");
    s.boundary();
    check(s.view().continuation && s.candidateCount(),"reply visible");
    flags.set(Modes::Known,Modes::NoContext|Modes::Continuous);
    check(s.click(0).empty() && !s.view().continuation && !s.candidateCount(),"dismiss old reply");
}
}

int wmain(int argc,wchar_t** argv) try {
    if(argc!=2) return 2;
    static_assert(sizeof(Modes::Storage)==64 && Personal::bytes==27263040);
    fixture::Profile profile;
    Modes flags;flags.open(profile.stem);
    Personal memory;
    check(memory.open(profile.stem),"profile");
    std::wstring error;
    check(UserLexicon::save(profile.stem,L"zzmeal\t今天晚上一起去吃火锅\nzzcustom\t指定的短语\n",error),
          "custom phrases");
    {
        Session s,panel;
        check(s.open(argv[1],profile.stem) && panel.open(argv[1],profile.stem),"shared editors");
        active(s,panel,flags,memory);
        fields(s,flags,memory);
        start(s,"zzcustom");
        flags.set(Modes::Known,Modes::NoLearning|Modes::NoContext);
        check(s.click(0)==L"指定的短语","unchanged manual phrase remains selectable");
        s.reset();
        check(!s.composing() && !s.candidateCount(),"reset");
    }
    flags.set(Modes::Known,0);
    Session restarted;
    check(restarted.open(argv[1],profile.stem),"restart");
    start(restarted);
    check(!rank(restarted,privateWord),"cleared rule stayed deleted");
    std::cout<<"PASS active privacy, old clicks and keys, shared profile, editor slots and restart\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"FAIL refresh: "<<e.what()<<'\n';
    return 1;
}
