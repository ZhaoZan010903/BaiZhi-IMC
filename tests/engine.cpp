#include <baizhi/session.hpp>
#include "custom.hpp"
#include "quick.hpp"
#include "modes.hpp"
#include <windows.h>
#include <psapi.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <filesystem>
#include <random>
#include <string>
#include <vector>
using namespace std::chrono;
using baizhi::Session;

std::string utf8(std::wstring_view w) {
    std::string r(w.size()*4,0);
    r.resize(WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),r.data(),int(r.size()),nullptr,nullptr));
    return r;
}
void type(Session& s, std::string_view letters) {
    for (char c : letters) s.key(c=='\'' ? VK_OEM_7 : c-'a'+'A', false);
}
void inspect(Session& s, std::string_view input) {
    s.reset(); type(s,input);
    std::cout << input << " [" << utf8(s.view().reading) << "] ";
    for (auto& word : s.view().items) std::cout << utf8(word) << " ";
    std::cout << '\n';
}
int failures;
void check(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAIL " << what << '\n'; ++failures; }
}
void test(Session& s, const std::wstring& lex) {
    auto first = [&](std::string_view code, std::wstring_view expected) {
        s.reset(); type(s,code);
        if (s.view().items.empty() || s.view().items.front() != expected) {
            inspect(s,code);
            check(false,utf8(expected).c_str());
        }
    };
    first("nihao", L"你好"); first("nh", L"你好"); first("niha",L"你好");
    first("haodi",L"好滴");
    check(s.view().preedit==L"haodi" && s.view().reading==L"hao'di" &&
          s.view().markedReading.empty() && s.view().items.at(1)==L"好低","full spelling before edits");
    s.key(VK_BACK,false);
    check(s.view().preedit==L"haod" && s.view().items.at(0)==L"好的","backspace to completion");
    s.key('I',false);
    check(s.key(VK_SPACE,false)==L"好滴" && !s.composing(),"space preserves complete spelling");
    s.click(-13);
    first("haodi",L"好滴");
    check(s.view().inlinePreedit==L"haodi" && s.key(VK_RETURN,false)==L"haodi","no inline edits");
    first("hao'di",L"好滴");
    check(s.view().inlinePreedit==L"hao'di" && s.key(VK_SPACE,false)==L"好滴","manual boundary");
    s.click(-13);
    type(s,"nihxoshijie");s.click(Session::caretCommand-3);
    check(s.view().editCaret==3 && s.wants(VK_DELETE,false),"point into raw spelling");
    const auto frozen=s.candidateRevision();
    s.key(VK_HOME,false);s.key(VK_BACK,false);s.key(VK_OEM_7,false);s.key(VK_LEFT,false);
    check(s.view().editCaret==0 && frozen==s.candidateRevision(),"clamped cursor no decoding");
    s.key(VK_END,false);s.key(VK_RIGHT,false);s.key(VK_DELETE,false);
    check(s.view().editCaret==11 && frozen==s.candidateRevision(),"right edge preserves suffix");
    s.click(Session::caretCommand-3);
    s.key(VK_DELETE,false);s.key('A',false);
    check(s.view().preedit==L"nihaoshijie" && s.view().editCaret==4 &&
          s.key(VK_SPACE,false)==L"你好世界" && s.view().editCaret<0,"middle edit retains suffix");
    s.reset();type(s,"xi'an");s.click(Session::editCommand);
    s.key(VK_HOME,false);s.key(VK_RIGHT,false);s.key(VK_RIGHT,false);
    s.key(VK_OEM_7,false);s.key(VK_DELETE,false);s.key(VK_OEM_7,false);
    check(s.view().preedit==L"xi'an" && s.view().editCaret==3,"explicit separator edit");
    s.click(Session::editCommand);
    check(!s.wants(VK_DELETE,false) && s.view().editCaret<0 && s.key(VK_RETURN,false)==L"xi'an","exit editor literal");
    type(s,"nihoa");s.click(-13);s.click(Session::editCommand);
    check(s.view().inlinePreedit==L"nihoa" && s.view().markedReading.empty(),"raw editing hides correction");
    s.click(Session::editCommand);
    check(s.view().inlinePreedit==L"nihao" && !s.view().markedReading.empty(),"restore correction hint");
    s.click(-13);s.reset();
    type(s,"ve");s.click(Session::editCommand);
    check(s.emoji() && s.view().editCaret<0,"picker isolated from spelling cursor");
    first("duolaameng",L"哆啦A梦");first("duolameng",L"哆啦A梦");
    first("duola",L"哆啦");
    check(s.wants('A',true) && s.key('A',true)==L"哆啦A" && s.chinese() && !s.composing(),"shift letter mixed commit");
    type(s,"meng");check(s.key(VK_SPACE,false)==L"梦","resume Chinese after Latin letter");
    first("duola",L"哆啦");
    check(s.click(-3)==L"哆啦" && !s.chinese() && !s.wants('A',true),"switch language within service");
    s.click(-3);
    first("jintianshouduao",L"今天收到");
    check(s.view().markedReading==L"jin'tian'shou'duao" && s.view().strikeLength==1,"correct unmatched sentence tail");
    first("shengri",L"生日");
    check(s.key(VK_SPACE,false)==L"生日" && s.view().items.empty() && !s.wants(VK_TAB,false),"no passive predictions");
    type(s,"k");check(std::count(s.view().items.begin(),s.view().items.end(),L"快乐")==1,"prefix context");
    first("github",L"GitHub"); check(s.view().reading==L"github","unsegmented English");
    first("quanbanjiao",L"全半角");
    first("nihap",L"你好"); first("beijng",L"北京");
    auto cleanMark = [&](std::wstring_view wrong,std::wstring_view added) {
        const auto& v=s.view();
        auto strikethrough=v.markedReading;
        if(!added.empty()) check(v.insertStart>=0 && v.markedReading.substr(v.insertStart,v.insertLength)==added,"inserted correction span");
        else check(!v.insertLength,"no extra highlight");
        if(!wrong.empty()) {
            check(v.strikeStart>=0 && v.markedReading.substr(v.strikeStart,v.strikeLength)==wrong,"struck incorrect letters");
            if(v.strikeStart>=0) strikethrough.erase(v.strikeStart,v.strikeLength);
        } else check(!v.strikeLength,"nothing to strike on missing key");
        check(strikethrough==v.reading,"removing strikes yields corrected segmented reading");
    };
    first("shouduao",L"收到");
    check(!s.inlineMode() && s.view().inlinePreedit.empty() && s.view().preedit==L"shouduao","default popup holds raw spelling");
    check(s.view().reading==L"shou'dao" && s.view().markedReading==L"shou'duao","corrected syllables");
    cleanMark(L"u",L"");
    s.click(-13);
    check(s.inlineMode() && s.view().inlinePreedit==L"shoudao","switch mode during correction");
    s.key(VK_RIGHT,false);
    check(s.view().inlinePreedit==L"shouduao" && s.view().markedReading.empty(),"uncorrected alternate");
    s.key(VK_LEFT,false);
    check(s.view().inlinePreedit==L"shoudao","return to corrected candidate");
    cleanMark(L"u",L"");
    s.click(-6);
    check(s.view().inlinePreedit.empty() && s.view().markedReading.empty(),"emoji hides correction");
    s.click(-8);
    check(s.key(VK_RETURN,false)==L"shouduao","Enter preserves typed letters after mode and emoji switch");
    first("shouduao",L"收到"); s.key(VK_BACK,false);
    check(s.view().preedit==L"shoudua","backspace edits the original spelling");
    s.click(-13);
    first("shouduao",L"收到");check(s.key(VK_SPACE,false)==L"收到" && s.view().markedReading.empty(),"commit clears markup");
    first("nihap",L"你好");cleanMark(L"p",L"o");
    first("beijng",L"北京");cleanMark(L"",L"i");
    first("nihoa",L"你好");cleanMark(L"oa",L"ao");
    first("leisizhey",L"类似这样");
    check(s.view().reading==L"lei'si'zhe'y" && s.view().markedReading.empty(),"mixed spelling separators");
    first("xingan",L"心肝");
    check(s.view().reading==L"xin'gan","split follows the chosen word");
    first("shengao",L"身高");
    check(s.view().reading==L"shen'gao","word beats a longer first syllable");
    first("fangan",L"方案");
    check(s.view().reading==L"fang'an","first homophone");
    s.key(VK_RIGHT,false);
    check(s.view().items.at(s.view().selected)==L"反感" && s.view().reading==L"fan'gan" &&
          s.view().markedReading.empty(),"selection updates split without correction");
    s.key(VK_LEFT,false);
    check(s.view().reading==L"fang'an","restore original split");
    first("shoudao'",L"收到");
    check(s.view().reading==L"shou'dao'" && s.view().markedReading.empty(),"preserve trailing separator");
    first("shou'duao",L"收到");
    check(s.view().reading==L"shou'dao" && s.view().markedReading==L"shou'duao","honor explicit split when correcting");
    cleanMark(L"u",L"");
    s.click(-13);
    check(s.view().inlinePreedit==L"shou'dao","preserve typed separator in inline correction");
    check(s.key(VK_RETURN,false)==L"shou'duao","literal explicit split and typo");
    s.click(-13);
    first("zhon'guo",L"中国"); cleanMark(L"",L"g");
    check(s.view().insertStart==4,"insert before manual split");
    first("zhong'uo",L"中国"); cleanMark(L"",L"g");
    check(s.view().insertStart==6,"insert after manual split");
    first("zhon'guoren",L"中国人"); cleanMark(L"",L"g");
    check(s.view().insertStart==4 && s.view().reading==L"zhong'guo'ren","mixed manual and automatic splits");
    first("shoux'dao",L"收到"); cleanMark(L"x",L"");
    check(s.view().markedReading==L"shoux'dao","strike before manual split");
    first("shou'xdao",L"收到"); cleanMark(L"x",L"");
    check(s.view().markedReading==L"shou'xdao","strike after manual split");
    first("shoudao",L"收到");check(s.key(VK_OEM_4,false)==L"收" && !s.composing(),"first character of selected word");
    first("shoudao",L"收到");check(s.key(VK_OEM_6,false)==L"到" && !s.composing(),"last character of selected word");
    check(baizhi::quick::character(L"𰻝面",false)==L"𰻝" && baizhi::quick::character(L"词𰻝",true)==L"𰻝","surrogate pair extraction");
    check(baizhi::quick::character(L"GitHub",true).empty() && baizhi::quick::character(L"👍",false).empty(),"protect other text");
    check(s.key(VK_OEM_4,false)==L"【" && s.key(VK_OEM_6,false)==L"】","ordinary punctuation preserved");
    first("sj",L"时间");
    auto now=s.view().items.at(1);
    check(now.size()==5 && now[2]==L':' && s.view().items.at(4).starts_with(now+L":"),"local clock formats");
    check(s.key('2',false)==now && !s.composing() && s.view().items.empty(),"exact time shown commits");
    first("rq",L"日期");
    check(s.view().items.at(1).size()==10 && s.view().items.at(1)[4]==L'-' && s.view().items.at(4).ends_with(L"日"),"date formats");
    first("xq",L"需求");check(s.view().items.at(1).starts_with(L"星期"),"week");
    {
        using namespace baizhi::quick;
        CivilTime leap{2024,2,28,3,9,5,7};
        std::vector<baizhi::Candidate> result{{L"明天",8,10}};
        addAt(Kind::tomorrow,leap,8,result);
        check(result[1].transient && result[1].text==L"2月29日 周四","leap year relative date");
        CivilTime jan{2026,1,1,4,0,0,3};
        result.clear();addAt(Kind::yesterday,jan,7,result);
        check(result[0].text==L"12月31日 周三","year rollover");
        result.clear();addAt(Kind::dateTime,jan,2,result);
        check(result[0].text==L"2026-01-01 00:00:03","zero-padded midnight");
        result.clear();addAt(Kind::unixTime,jan,2,result,1767225603);
        check(result[0].text==L"1767225603","unix seconds");
    }
    first("dianzan",L"点赞");
    check(s.view().items.at(2)==L"👍","inline emoji");
    check(s.key('3',false)==L"👍" && s.view().items.empty(),"emoji commit and close");
    s.click(-6);
    check(s.emoji() && s.view().items.at(0)==L"👍","recent emoji");
    check(!s.wants(VK_TAB,false) && !s.wants(VK_TAB,true),"Tab and Shift+Tab in emoji picker");
    s.click(-7);
    check(s.emoji() && s.view().hasNext,"emoji categories");
    type(s,"xiaoku");
    check(s.key(VK_SPACE,false)==L"😂" && !s.emoji(),"emoji by pinyin");
    s.click(-6);type(s,"heart");check(s.key('1',false)==L"❤️","emoji by English");
    first("nihao",L"你好");s.click(-6);s.key(VK_ESCAPE,false);
    check(!s.emoji() && s.view().preedit==L"nihao","restore spelling");
    s.reset();s.passed('3');check(!s.wants(VK_OEM_PERIOD,false),"decimal");
    s.passed('8');check(!s.wants(VK_OEM_1,true),"time separator");
    s.reset(); s.click(-4);check(!s.chinesePunctuation() && !s.wants(VK_OEM_PERIOD,false),"ASCII marks");
    type(s,"nihao");check(s.key(VK_OEM_PERIOD,false)==L"你好.","ASCII commit");
    s.click(-5); check(s.fullWidth() && s.key('9',false)==L"９","full-width digit");
    s.click(-3);check(s.key('A',false)==L"ａ" && s.key('A',true)==L"Ａ" && s.key(VK_SPACE,false)==L"　","full-width letters");
    s.click(-5);s.click(-3);s.click(-4);
    s.click(-3);
    check(!s.chinesePunctuation() && !s.wants(VK_TAB,false),"English defaults");
    s.click(-4);
    check(s.chinesePunctuation() && s.key(VK_OEM_PERIOD,false)==L"。","English with Chinese marks");
    s.click(-3); s.click(-4); s.click(-3);
    check(s.chinesePunctuation(),"punctuation is independent per language");
    s.click(-4); s.click(-3); s.click(-4);
    first("zhongguo", L"中国"); first("zhongg", L"中国"); first("zg",L"中国");
    first("beijingdaxue", L"北京大学"); first("bjdx", L"北京大学");
    first("shurufa",L"输入法"); first("shuruf",L"输入法"); first("xi'an", L"西安");
    first("xian", L"先");
    first("baizhishurufa",L"白纸输入法");
    check(s.view().reading==L"bai'zhi'shu'ru'fa" && s.key(VK_SPACE,false)==L"白纸输入法",
          "full brand spelling and commit");
    first("bzsrf",L"标注输入法");
    check(std::count(s.view().items.begin(),s.view().items.end(),L"白纸输入法")==1 &&
          s.key('2',false)==L"白纸输入法" && !s.composing(),
          "brand initials preserve the existing first match and commit the second");
    first("zhonguo",L"中国"); first("zhognguo",L"中国"); first("nihoa",L"你好");
    first("jttqzmy",L"今天天气怎么样"); first("woshizgr",L"我是中国人");
    first("woxiangqbj",L"我想去北京");
    first("wozhengzaishiyongshurufa", L"我正在使用输入法");
    first("jintianwanshangyiqichifan", L"今天晚上一起吃饭");
    first("nihaoshijie", L"你好世界");
    check(s.click(1)==L"你好" && s.view().preedit==L"shijie" &&
          s.key(VK_SPACE,false)==L"世界", "partial commit and continue");
    first("nv",L"女"); first("biang", L"𰻝"); first("nihao",L"你好");
    check(!s.wants(VK_TAB,false), "Tab while composing");
    check(s.key(VK_SPACE,false)==L"你好" && s.view().items.empty() && !s.composing(), "commit and hide");
    check(!s.wants('1',false) && !s.wants(VK_SPACE,false), "pass numbers and space after commit");
    check(!s.wants(VK_TAB,false) && s.key(VK_TAB,false).empty(), "Tab untouched");
    first("nihao", L"你好");
    check(s.key(VK_OEM_PERIOD,false)==L"你好。", "punctuation");
    check(s.key(VK_OEM_7,true)==L"“" && s.key(VK_OEM_7,true)==L"”", "quotes");
    first("nihao",L"你好");
    s.key(VK_BACK,false);
    check(s.view().preedit == L"niha","delete");
    check(s.key(VK_RETURN,false) == L"niha","literal spelling");
    first("ni",L"你");
    s.key(VK_OEM_PLUS,false);
    check(s.view().page==1 && !s.view().items.empty(),"next page");
    s.click(-1);
    check(s.view().page==0,"previous page");
    auto choices=s.view().items;
    s.key(VK_RIGHT,false);
    check(s.key(VK_SPACE,false)==choices.at(1),"arrow select");
    first("nihao",L"你好");
    s.key(VK_ESCAPE,false);
    check(!s.composing() && s.view().items.empty() && !s.wants('1',false),"clear");
    s.toggle(); check(!s.wants('A',false), "English mode"); s.toggle();
    auto path = std::filesystem::temp_directory_path() / ("baizhi-test-" + std::to_string(GetCurrentProcessId())+".bin");
    std::wstring learned;
    {
        Session u;
        check(u.open(lex,path.wstring()), "preferences");
        type(u,"shi");
        learned = u.view().items.at(1);
        check(u.key('2',false) == learned, "number selection");
    }
    {
        Session u; u.open(lex,path.wstring()); type(u,"shi");
        check(u.view().items.at(0)==learned, "learn across sessions");
    }
    auto choose=[](Session& u, std::wstring_view word) {
        for (;;) {
            auto& v=u.view();
            for (int i=0; i<int(v.items.size()); ++i) if (v.items[i]==word) return u.click(i)==word;
            if (!v.hasNext) return false;
            u.click(-2);
        }
    };
    {
        Session u; u.open(lex,path.wstring());
        type(u,"songzhuli");
        check(choose(u,L"松竹") && u.view().preedit==L"li" && choose(u,L"里"), "learn segmented name");
        u.reset(); type(u,"wode"); check(choose(u,L"我的"), "context first word");
        type(u,"shijie"); check(choose(u,L"师姐"), "context corrected homophone");
        u.reset(); type(u,"shijie");
        check(u.view().items.at(0)==L"师姐","recent choice");
        check(choose(u,L"世界"), "change recent choice");
    }
    {
        Session u; u.open(lex,path.wstring()); type(u,"songzhuli");
        check(u.view().items.at(0)==L"松竹里","remember segmented name across sessions");
        u.reset(); type(u,"shijie"); check(u.view().items.at(0)==L"世界","most recent correction");
        u.reset(); type(u,"wode"); check(choose(u,L"我的"), "restart with context");
        type(u,"shijie"); check(u.view().items.at(0)==L"师姐","context after restart");
        u.reset(); type(u,"wode"); check(choose(u,L"我的"),"repeat context");
        type(u,"s"); check(u.view().items.at(0)==L"师姐","typed initial recalls context across sessions");
        type(u,"j"); check(u.view().items.at(0)==L"师姐","abbreviation recalls pair");
        type(u,"z"); check(std::count(u.view().items.begin(),u.view().items.end(),L"师姐")==0,"unrelated suffix does not match");
    }
    {
        Session u; u.open(lex,path.wstring());
        type(u,"nihaoshouduao");
        check(choose(u,L"你好") && choose(u,L"收到"),"learn phrase with additional key");
        u.reset();type(u,"nihaobeijng");
        check(choose(u,L"你好") && choose(u,L"北京"),"learn phrase with missing key");
    }
    {
        Session u; u.open(lex,path.wstring());
        type(u,"nihaoshouduao");
        check(u.view().items.at(0)==L"你好收到" && u.view().reading==L"ni'hao'shou'dao" &&
              u.view().markedReading==L"ni'hao'shou'duao" && u.view().strikeStart==13 &&
              u.view().strikeLength==1 && !u.view().insertLength,"learned phrase retains strike");
        u.click(-13);
        check(u.view().inlinePreedit==L"nihaoshoudao" && u.key(VK_RETURN,false)==L"nihaoshouduao",
              "corrected phrase keeps original literal");
        type(u,"nihaobeijng");
        check(u.view().items.at(0)==L"你好北京" && u.view().reading==L"ni'hao'bei'jing" &&
              u.view().insertStart==12 && u.view().insertLength==1 && !u.view().strikeLength &&
              u.view().inlinePreedit==L"nihaobeijing","learned phrase retains missing key");
        u.click(-13);
    }
    {
        std::wstring error;
        check(baizhi::UserLexicon::save(path.wstring(),L"bz 白纸\nbz 白纸\nlong cheng\t龙城\n晨曦\tchen xi\t65\n"
                                        L"qing he gong zuo shi\t晴禾工作室\nhan ao di\t汉奥迪\n"
                                        L"qing'he'gong'zuo'shi\t晴禾工作室\n",error), "import");
        check(!baizhi::UserLexicon::save(path.wstring(),L"missing",error), "reject invalid vocabulary");
        Session u; u.open(lex,path.wstring());
        type(u,"bz");check(u.view().items.at(0)==L"白纸","deduplicate custom word");
        u.reset(); type(u,"lc");check(u.view().items.at(0)==L"龙城","custom initials");
        u.reset(); type(u,"chenxi");check(u.view().items.at(0)==L"晨曦","import TSV");
        for(auto key:{"qinghgzshi","qhgongzuos","qing'he'gz's","qing'he'gong'zuo'shi"}) {
            u.reset();type(u,key);
            check(std::count(u.view().items.begin(),u.view().items.end(),L"晴禾工作室")==1 &&
                  choose(u,L"晴禾工作室"),"mixed user phrase and deduplication");
        }
        u.reset();type(u,"qinghgo");
        check(std::find(u.view().items.begin(),u.view().items.end(),L"晴禾工作室")==u.view().items.end(),
              "private phrases do not complete unrelated prefixes");
        u.reset();type(u,"haodi");
        check(u.candidateText(0)==L"好滴" && u.candidateText(1)==L"汉奥迪","mixed alias preserves exact spelling");
        u.reset(); type(u,"dianzan");
        check(choose(u,L"👍") && !u.wants(VK_TAB,false),"emoji passes Tab after commit");
        check(u.statusBarVisible(), "floating toolbar on by default");
        u.toggleStatusBar();
        check(!u.statusBarVisible() && !u.view().statusBarVisible, "hide floating toolbar");
        u.click(-13);
        u.click(-5);u.click(-4);
    }
    {
        Session u;u.open(lex,path.wstring());
        check(u.fullWidth() && !u.chinesePunctuation(),"remember punctuation and width");
        check(!u.statusBarVisible(),"remember floating toolbar visibility");
        check(u.inlineMode(),"remember spelling display across sessions");
        u.click(-13);
        u.toggleStatusBar();
        check(u.statusBarVisible() && u.fullWidth() && !u.chinesePunctuation(),
              "restoring floating toolbar preserves other flags");
        check(!u.wants(VK_TAB,false) && !u.wants(VK_TAB,true),"full width passes Tab");
        u.click(-6);
        check(u.view().items.at(0)==L"👍","recent emoji survive restart");
    }
    {
        using M=baizhi::Modes;
        M panel;
        panel.open(path.wstring());
        panel.set(M::Known,0);
        Session u;u.open(lex,path.wstring());
        auto enter=[&](std::string_view raw) {u.reset(); u.refreshModes(); type(u,raw);};
        auto has=[&](std::wstring_view word){return std::count(u.view().items.begin(),u.view().items.end(),word)>0;};
        enter("nihao");
        panel.set(M::Scheme,1u<<5); u.refreshModes();
        check(u.view().scheme==0 && u.key(VK_SPACE,false)==L"你好","in-flight composition keeps active scheme");
        enter("nihc");
        check(u.view().scheme==1 && u.view().reading==L"ni'hao" && u.key(VK_SPACE,false)==L"你好","flypy session");
        panel.set(M::Scheme,2u<<5);enter("nihk");
        check(u.view().scheme==2 && u.key(VK_SPACE,false)==L"你好","ziranma session");
        panel.set(M::Scheme,3u<<5);enter("wqvbkhlg");
        check(u.view().scheme==3 && u.key(VK_SPACE,false)==L"你好" && u.view().preedit==L"khlg" &&
              u.key(VK_SPACE,false)==L"中国","Wubi continuous");
        enter("wqvb"); check(choose(u,L"您好"),"deliberate Wubi alternate");
        enter("wqvb");check(u.view().items.at(0)==L"您好","Wubi preferences");
        panel.set(M::Known,M::Traditional);
        enter("zhongguo"); check(has(L"中國") && u.key(VK_SPACE,false)==L"中國","traditional preview and commit");
        panel.set(M::Known,M::NoCorrection|M::NoFuzzy|M::NoLearning|M::NoContext|M::NoQuick|M::NoEmoji|M::NoShift);
        enter("shouduao");check(u.view().markedReading.empty() && !has(L"收到"),"correction disabled");
        enter("sj");check(u.view().items.at(1).find(L':')==std::wstring::npos,"quick disabled");
        enter("dianzan");check(!has(L"👍") && !u.shiftEnabled(),"inline emoji and shift disabled");
        enter("shengri");u.key(VK_SPACE,false);type(u,"k"); check(!has(L"快乐"),"context disabled");
        enter("shi");check(u.view().items.front()!=learned,"personal ranking paused");
        check(u.key('3',false)!=L"","pick without storing");
        panel.set(M::Known,M::NoCorrection);
        enter("shi");check(u.view().items.front()==learned,"history preserved without writes");
        enter("fuilai");check(has(L"回来"),"f/h association independent of typo correction");
        panel.set(M::Known,M::NoFuzzy);
        enter("fuilai");check(!has(L"回来"),"fuzzy independently disabled");
        enter("shouduao");check(has(L"收到"),"typo independent of fuzzy");
        panel.set(M::Known,M::StartEnglish);u.reset();u.refreshModes();
        check(!u.chinese(),"initial English in active service");
        u.toggle();u.refreshModes();check(u.chinese(),"manual switch survives focus");
        Session other;other.open(lex,path.wstring());check(!other.chinese(),"new session default");
        panel.set(M::Known,0);enter("nihao");
        check(u.view().items.front()==L"你好","other schemes do not affect ordinary Pinyin");
    }
    std::filesystem::remove(path);
    std::filesystem::remove(path.wstring()+L".words");
    std::filesystem::remove(path.wstring()+L".modes");
    std::filesystem::remove(path.wstring()+L".habits");
    std::filesystem::remove(path.wstring()+L".links");
    std::filesystem::remove(path.wstring()+L".adaptive");
    std::filesystem::remove(path.wstring()+L".intelligence");
    std::mt19937 rng(482);
    for (int i=0; i<6000; ++i) {
        if (i%23==0) s.reset();
        if (rng()%19 == 0) s.key(VK_OEM_7,false);
        else s.key('A'+rng()%26,false);
        check(s.view().items.size()<=(s.emoji()?baizhi::View::emojiSlots:baizhi::View::columns) &&
              s.view().preedit.size()<=baizhi::format::maxComposition, "view bounds");
        const auto& v=s.view();
        check(v.inlinePreedit.empty(),"no duplicate inline text by default");
        if (!v.markedReading.empty()) {
            auto actual=v.markedReading;
            if(v.strikeLength) actual.erase(v.strikeStart,v.strikeLength);
            check(actual==v.reading,"random strike bounds");
        }
    }
    constexpr auto maxKeys=baizhi::format::maxComposition;
    for (char ch : {'a','w','z'}) {
        s.reset();
        for(unsigned i=0;i<maxKeys;++i)
            check(s.key('A'+ch-'a',false).empty() && s.view().preedit.size()==i+1,"composition grew literally");
        check(s.key('X',false)==std::wstring(maxKeys,wchar_t(ch)) && s.view().preedit==L"x",
              "overflow preserves all raw keys");
    }
    s.reset();
    const std::string extended=std::string(102,'w')+"nihaoshijie";
    check(s.replaceSpelling(extended),"extended spelling");
    s.click(Session::caretCommand-105);
    check(s.view().editCaret==105,"edit beyond original capacity");
    s.key(VK_DELETE,false);
    s.key('A',false);
    check(s.view().preedit==std::wstring(extended.begin(),extended.end()),"long edit preserves the suffix");
    check(!s.replaceSpelling(std::string(maxKeys+1,'q')) &&
          s.key(VK_RETURN,false)==std::wstring(extended.begin(),extended.end()),"overlong replacement is atomic");
    check(!s.open(L"does-not-exist.lex",L":disabled:"), "missing resource");
    std::cout << (failures ? "FAIL" : "PASS") << " engine, " << failures << " failures\n";
}
void memory(const char* label) {
    PROCESS_MEMORY_COUNTERS_EX p{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&p),sizeof(p));
    std::cout << label << " private=" << p.PrivateUsage/1024 << " KiB, working-set=" << p.WorkingSetSize/1024 << " KiB\n";
}
int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    if (argc < 2) return 2;
    std::wstring path=argv[1];
    bool bench=argc>=3 && std::wstring_view(argv[2])==L"--bench";
    if (bench) memory("startup");
    Session s;
    auto begin = steady_clock::now();
    if (!s.open(path,L":disabled:")) return 3;
    auto end = steady_clock::now();
    if (bench) {
        std::cout << "map + initialize us=" << duration<double,std::micro>(end-begin).count() << '\n';
        memory("loaded");
        std::vector<double> time;
        time.reserve(30000);
        for (int j=0; j<101; ++j) for (auto input : {"nihao","zhongguo","nihaoshijie","zhonghuarenmingongheguo",
              "jintiantianqizenmeyang","xingqiwuwanshangyiqichifan","woaini","shurufa","beij","bjdx",
              "mingtianwoyaoguochumen","woyaoqushanghaigongzuo","xi'an","nhi","shi","womenyiqukan","xiexie"}) {
            s.reset();
            for (char c : std::string_view(input)) {
                auto a=steady_clock::now();
                s.key(c=='\'' ? VK_OEM_7 : c-'a'+'A',false);
                auto b=steady_clock::now();
                if (j) time.push_back(duration<double,std::micro>(b-a).count());
            }
        }
        std::sort(time.begin(),time.end());
        std::cout << "warm keystrokes=" << time.size() << " us p50=" << time[time.size()/2]
                  << " p95=" << time[time.size()*95/100] << " p99=" << time[time.size()*99/100]
                  << " max=" << time.back() << '\n';
        memory("after");
    } else if (argc>2) for (int i=2;i<argc;++i) inspect(s,utf8(argv[i]));
    else test(s,path);
    return failures ? 1 : 0;
}
