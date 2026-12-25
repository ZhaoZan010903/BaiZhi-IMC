#include <baizhi/session.hpp>
#include "fixture.hpp"
#include "format.hpp"
#include "modes.hpp"
#include <algorithm>
#include <iostream>
#include <random>
#include <utility>

namespace {
using namespace baizhi;
void check(bool ok,const char* what) {
    if(!ok) throw std::runtime_error(what);
}
std::wstring wide(std::string_view code) {
    return {code.begin(),code.end()};
}
unsigned comparisons{};
void compare(Session& warm,Session& cold,std::string_view code) {
    cold.reset();
    check(cold.replaceSpelling(code),"fresh replacement");
    const auto& a=warm.view();
    const auto& b=cold.view();
    check(a.preedit==wide(code) && a.preedit==b.preedit,"raw input changed");
    check(a.reading==b.reading && a.markedReading==b.markedReading,"cached reading changed");
    check(a.items==b.items && warm.candidateCount()==cold.candidateCount(),"cached candidate list changed");
    for(unsigned i=0;i<warm.candidateCount();++i)
        check(warm.candidateText(i)==cold.candidateText(i),"cached later candidate changed");
    ++comparisons;
}

void replay(Session& warm,Session& cold,const std::string& code) {
    warm.reset();
    std::string prefix;
    for(char key:code) {
        prefix+=key;
        auto result=warm.key(key=='\''?VK_OEM_7:key-'a'+'A',false);
        check(result.empty() && warm.view().preedit==wide(prefix),"unexpected commit during composition");
        if(prefix.size()%11==0) compare(warm,cold,prefix);
    }
    compare(warm,cold,code);
    const auto& v=warm.view();
    check(!v.items.empty() && v.items.front().size()>24,"sentence collapsed to a prefix");
    auto display=v.reading,typed=v.preedit;
    std::erase(display,L'\'');
    std::erase(typed,L'\'');
    check(display==typed && v.markedReading.empty(),"reading no longer covers spelling");
    check(std::count(v.reading.begin(),v.reading.end(),L'\'')+1==int(v.items.front().size()),
          "sentence boundaries disagree with selected reading");
    const auto selected=v.items.front();
    check(warm.key(VK_SPACE,false)==selected && !warm.composing(),"partial commit of the first sentence");
}
}

int wmain(int argc,wchar_t** argv) try {
    if(argc!=2) throw std::runtime_error("usage: test-longtext dictionary");
    fixture::Profile profile;
    Modes modes;
    modes.open(profile.stem);
    constexpr unsigned flags=Modes::NoLearning|Modes::NoCorrection|Modes::NoFuzzy;
    modes.set(Modes::Known,flags);
    Session warm,cold;
    check(warm.open(argv[1],profile.stem) && cold.open(argv[1],profile.stem),"test dictionary");
    constexpr std::string_view syllables[]={
        "jin","tian","xia","wu","wo","men","yi","qi","qu","gong","yuan","san","bu",
        "ran","hou","zai","qu","chao","shi","mai","xie","dong","xi","dai","hui","jia",
        "ru","guo","shi","jian","lai","de","ji","jiu","ming","tian","zai","qu","yin","hang"
    };
    std::string full,initials,mixed,separated;
    for(size_t i=0;i<std::size(syllables);++i) {
        auto sound=syllables[i];
        full+=sound;
        initials+=sound[0];
        mixed+=sound.substr(0,i%4==1?1:sound.size());
        if(i) separated+='\'';
        separated+=sound;
    }
    check(full.size()>format::maxInput && separated.size()<=format::maxComposition,"test coverage");
    for(const auto* code:{&full,&mixed,&initials,&separated}) replay(warm,cold,*code);

    // The old endpoint carries a sentence-final score. Extending, shortening
    // or re-segmenting that path must be identical to a new composition.
    warm.reset();
    check(warm.replaceSpelling(mixed),"mixed replacement");
    for(unsigned i=1;i<=7;++i) {
        warm.key(VK_BACK,false);
        compare(warm,cold,std::string_view(mixed).substr(0,mixed.size()-i));
    }
    fixture::type(warm,std::string_view(mixed).substr(mixed.size()-7));
    compare(warm,cold,mixed);
    std::mt19937 rng(2408);
    for(unsigned i=0;i<30;++i) {
        auto edited=mixed;
        auto at=rng()%edited.size();
        if(i%3==0) edited[at]=char('a'+rng()%26);
        else if(i%3==1) edited.erase(at,1);
        else edited.insert(std::max<size_t>(at,1),1,'\'');
        check(warm.replaceSpelling(edited),"mid-sentence replacement");
        compare(warm,cold,edited);
        check(warm.replaceSpelling(mixed),"undo replacement");
        compare(warm,cold,mixed);
    }

    check(warm.replaceSpelling(full),"full replacement");
    for(int at:{1,31,65,99}) {
        warm.click(Session::caretCommand-at);
        warm.key(VK_DELETE,false);
        warm.key(full[at]-'a'+'A',false);
        warm.click(Session::editCommand);
        compare(warm,cold,full);
    }
    check(warm.key(VK_RETURN,false)==wide(full),"Enter changed unconverted input");

    // A literal two-letter syllable must survive the optional reading of
    // a/e/o as initials. Conversely a genuine vowel initial can start a word.
    for(auto [spelling,expected]:{
            // A complete zhou must survive a tempting z + hou split. A
            // well-supported abbreviated zhi or shi should still be usable.
            std::pair{"xiazhouwoyaoqushanghaichuchai",L"下周我要去上海出差"},
            std::pair{"yonghukeyizaishezhiliguanbizidonggengxin",L"用户可以在设置里关闭自动更新"},
            std::pair{"diannaochongqizhoujiuhaole",L"电脑重启之后就好了"},
            std::pair{"nichumendeshoudaibasan",L"你出门的时候带把伞"},
            std::pair{"baxiugaihoudwenjianfawo",L"把修改后的文件发我"},
            std::pair{"xiangmfuzrenxyaotqianapairyuan",L"项目负责人需要提前安排人员"}}) {
        warm.reset();
        fixture::type(warm,spelling);
        compare(warm,cold,spelling);
        check(!warm.view().items.empty() && warm.view().items.front()==expected,"ambiguous initial or literal syllable");
    }

    // An option switched off mid-composition must also affect the cached
    // prefix. Verify all candidates, including later pages, after the edit.
    for(auto mode:{Modes::NoNeural,Modes::NoAdaptive,Modes::NoContext}) {
        warm.reset();
        modes.set(Modes::Known,flags);
        check(warm.replaceSpelling(mixed),"mixed input before prediction change");
        modes.set(mode,mode);
        warm.key(VK_BACK,false);
        compare(warm,cold,std::string_view(mixed).substr(0,mixed.size()-1));
        warm.key(mixed.back()-'a'+'A',false);
        compare(warm,cold,mixed);
    }
    warm.reset();
    modes.set(Modes::Known,flags);
    const std::string many(format::maxComposition,'w');
    check(warm.replaceSpelling(many),"initials at the input limit");
    check(!warm.canBufferLetter(),"write access required at the long input limit");
    check(!warm.view().items.empty() && warm.view().items.front().size()==many.size(),
          "initials lost at the input limit");
    check(warm.replaceSpelling(std::string_view(many).substr(0,97)),"shrink after max");
    check(warm.canBufferLetter(),"host requested write access for a buffered long input");
    compare(warm,cold,std::string_view(many).substr(0,97));
    warm.reset();
    modes.set(Modes::NoLongSentences,Modes::NoLongSentences);
    check(!warm.replaceSpelling(full) && warm.view().preedit.empty(),"disabled long input exceeded the old limit");
    check(warm.replaceSpelling(std::string(format::maxInput,'w')),"disabled long input rejected old limit");
    check(!warm.canBufferLetter(),"disabled long input needs write access at old limit");
    std::cout<<"PASS long text, full and mixed composition, "<<comparisons<<" incremental comparisons\n";
    return 0;
} catch(const std::exception& ex) {
    std::cerr<<"FAIL long text: "<<ex.what()<<'\n';
    return 1;
}
