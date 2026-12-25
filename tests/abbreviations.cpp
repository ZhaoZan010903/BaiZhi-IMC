// Focused regression cases. Report general accuracy separately with the
// untouched sentences and spelling variants from Measure-Writing.ps1.
#include <baizhi/session.hpp>
#include "fixture.hpp"
#include "modes.hpp"
#include <iostream>
#include <string>

namespace {
using namespace baizhi;
using Text=std::wstring_view;
using Code=std::string_view;
void require(bool ok,const char* why) {
    if(!ok) throw std::runtime_error(why);
}
unsigned rank(const Session& session,Text expected) {
    for(unsigned i=0;i<session.candidateCount();++i)
        if(session.candidateText(i)==expected) return i+1;
    return 0;
}
unsigned comparisons{};
void compare(Session& warm,Session& cold,Code code) {
    cold.reset();
    require(cold.replaceSpelling(code),"replacement rejected");
    const auto& a=warm.view();
    const auto& b=cold.view();
    require(a.preedit==std::wstring(code.begin(),code.end()) && a.preedit==b.preedit,"changed raw spelling");
    require(a.reading==b.reading && a.markedReading==b.markedReading,"stale reading");
    require(a.items==b.items && warm.candidateCount()==cold.candidateCount(),"stale first page");
    for(unsigned i=0;i<warm.candidateCount();++i)
        require(warm.candidateText(i)==cold.candidateText(i),"stale later page");
    ++comparisons;
}
void replay(Session& warm,Session& cold,Code code) {
    warm.reset();
    for(size_t n=1;n<=code.size();++n) {
        fixture::type(warm,code.substr(n-1,1));
        compare(warm,cold,code.substr(0,n));
    }
}
void checkSpelling(Session& warm,Session& cold,Modes& flags) {
    // Alternate between confirmed syllables and initials. Finish or undo a
    // vowel, insert a separator and cross the short-phrase boundary repeatedly.
    for(Code code:{"woxianzbuyong","sdxxqjkhf","wzbtbdndsy","wzbt'bdndsy",
                   "zhegdiflinjiahyoudyuan","qingsruzquedyonghminghmim",
                   "woggangdjiacfaxshoujchon","wmkygjshjqktzhjh"}) {
        replay(warm,cold,code);
        for(size_t i=code.size();i>3;--i) {
            warm.key(VK_BACK,false);
            compare(warm,cold,code.substr(0,i-1));
        }
        fixture::type(warm,code.substr(3));
        compare(warm,cold,code);
        require(warm.key(VK_RETURN,false)==std::wstring(code.begin(),code.end()),"literal Enter");
    }
    const std::string code="wmkygjsjqktzjh";
    for(unsigned off:{Modes::NoContext,Modes::NoNeural,Modes::NoAdaptive}) {
        warm.reset();
        require(warm.replaceSpelling(code),"initial setup");
        flags.set(off,off);
        warm.key(VK_BACK,false);
        compare(warm,cold,Code(code).substr(0,code.size()-1));
        fixture::type(warm,Code(code).substr(code.size()-1));
        compare(warm,cold,code);
        // Disabled prediction stays latched until the composition ends.
        flags.set(off,0);
        replay(warm,cold,code);
    }
    flags.set(Modes::Placement,Modes::Cautious);
    replay(warm,cold,code);
    flags.set(Modes::Placement,0);
}
void checkRecall(Session& session) {
    struct Example {Code spelling;Text expected;};
    constexpr Example cases[]={
        {"wzbtbdndsy",L"我这边听不到你的声音"},
        {"sdxxqjkhf",L"收到消息请尽快回复"},
        {"ysmtxywmjbql",L"要是明天下雨我们就不去了"},
        {"wyjbdxfznzzsl",L"我已经把东西放在你桌子上了"},
        {"wmkygjsjqktzjh",L"我们可以根据实际情况调整计划"},
        {"qdjzxbzqwcjtdrw",L"请大家在下班之前完成今天的任务"},
        {"zhegdiflinjiahyoudyuan",L"这个地方离你家还有多远"},
        {"wozmenkdengndaoljiaowyis",L"我在门口等你到了叫我一声"},
        {"qingsruzquedyonghminghmim",L"请输入正确的用户名和密码"}
    };
    unsigned first=0,page=0;
    for(auto [code,expected]:cases) {
        session.reset();
        fixture::type(session,code);
        auto pos=rank(session,expected);
        first+=pos==1;
        page+=pos>0 && pos<=5;
    }
    std::cout<<"Abbreviation regression cases "<<std::size(cases)<<", first="<<first<<", page="<<page<<"\n";
    require(first>=5 && page>=7,"missing sentence candidates");
    // A local spelling error can produce several adjacent initials. Keep
    // correction available when there is no second abbreviated region.
    for(auto [code,expected]:{Example{"tingshuonabiandefemgjingtebiehao",L"听说那边的风景特别好"},
                             Example{"woyijinggentonngshishuoguole",L"我已经跟同事说过了"}}) {
        session.reset();
        fixture::type(session,code);
        require(rank(session,expected)==1,"abbreviated path displaced a repair");
    }
}
void checkPreference(const wchar_t* dictionary) {
    fixture::Profile profile;
    Modes flags;
    flags.open(profile.stem);
    Session s;
    require(s.open(dictionary,profile.stem),"learning session");
    constexpr Code code="mtswwmyqqrxmjd";
    fixture::type(s,code);
    require(s.candidateCount()>=2,"ambiguous sentence");
    const auto original=s.candidateText(0),other=s.candidateText(1);
    require(original!=other && other.size()==code.size(),"second complete candidate");
    require(s.click(1)==other && !s.composing(),"manual selection");
    s.reset();
    fixture::type(s,code);
    require(s.candidateText(0)==other,"manual selection lost to generic prior");
    flags.set(Modes::NoLearning,Modes::NoLearning);
    s.reset();
    fixture::type(s,code);
    require(s.candidateText(0)==original,"learned selection leaked into private mode");
}
}
int wmain(int argc,wchar_t** argv) try {
    if(argc!=2) throw std::runtime_error("usage: test-abbreviations dictionary");
    fixture::Profile profile;
    Modes flags;
    flags.open(profile.stem);
    flags.set(Modes::Known,Modes::NoLearning);
    Session warm,cold;
    require(warm.open(argv[1],profile.stem) && cold.open(argv[1],profile.stem),"test dictionary");
    checkSpelling(warm,cold,flags);
    checkRecall(warm);
    checkPreference(argv[1]);
    std::cout<<"PASS abbreviation search, "<<comparisons<<" cached versus fresh comparisons, preferences\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"FAIL abbreviations: "<<e.what()<<"\n";
    return 1;
}
