// The trial and both TSF builds call the same Session code. Keep all preference
// writes in a private temporary profile and never access a live user's history.
#include "trends.hpp"
#include "terms.hpp"
#include "modes.hpp"
#include "custom.hpp"
#include <baizhi/session.hpp>
#include <filesystem>
#include <iostream>

namespace {
using namespace baizhi;
namespace fs=std::filesystem;
int failures=0;
void check(bool ok,std::string_view label) {
    if (!ok) {std::cerr<<"FAIL offline phrases: "<<label<<'\n';++failures;}
}
void type(Session& s,std::string_view code) {
    s.reset();
    for(char ch:code)s.key(ch=='\'' ? VK_OEM_7 : ch-'a'+'A',false);
}
int rank(const Session& s,std::wstring_view word) {
    auto& items=s.view().items;
    auto it=std::find(items.begin(),items.end(),word);
    return it==items.end() ? -1 : int(it-items.begin());
}

void test(Session& s) {
    unsigned forms=0;
    for(const auto& term:terms) {
        if(!term.direct) continue;
        for(auto key : {term.code,term.initials}) {
            if(key.empty()) continue;
            type(s,key);
            int item=rank(s,term.word);
            check(item>=0,key);
            if(item>=0) check(s.click(item)==term.word && !s.composing(),key);
            ++forms;
        }
    }
    std::cout<<"Project terms: "<<std::size(terms)<<" rows, "<<forms<<" direct spellings\n";
    using namespace trend_data;
    static_assert(sizeof(Entry)==6);
    std::string_view last;
    for(const auto& item:trend_data::index) {
        auto code=key(item);
        auto word=text(item);
        check(!code.empty() && code>=last && !word.empty(),"sorted nonempty table");
        last=code;
        type(s,code);
        int pos=rank(s,word);
        check(pos>=0,code);
        auto& items=s.view().items;
        check(std::count(items.begin(),items.end(),word)==1,"no duplicate on first page");
        if(pos>=0) check(s.click(pos)==word && !s.composing() && s.view().items.empty(),"consume all input");
    }
    struct Case {std::string_view code;std::wstring_view word;};
    for(auto [code,word]:std::initializer_list<Case>{
            {"hangbaole",L"夯爆了"},{"xingfuzhetuirang",L"幸福者退让"},
            {"hbl",L"回报率"},{"clhcdslhs",L"穿了和穿搭是两回事"},
            {"lyzzpdz",L"蓝牙正在配对中"},{"bgjdgfd",L"不赶景点赶饭点"},
            {"jrmsda",L"家人们谁懂啊"},
            {"xianyanbao",L"显眼包"},{"zundujiadu",L"尊嘟假嘟"},{"shuidonga",L"谁懂啊"},
            {"jiarenmenshuidonga",L"家人们谁懂啊"},{"zheshenmexiaozhongwenzi",L"这什么小众文字"},
            {"xyb",L"下一步"},{"xswl",L"销售网络"},{"yyds",L"永远都是"},
            {"nihao",L"你好"},{"shouduao",L"收到"},{"sj",L"时间"},{"rq",L"日期"}}) {
        type(s,code);
        check(rank(s,word)==0,code);
    }
    for(auto [code,word]:std::initializer_list<Case>{
            {"xyb",L"显眼包"},{"xianyanb",L"显眼包"},
            {"awsl",L"啊我死了"},{"yyds",L"永远的神"},{"xswl",L"笑死我了"},
            {"bigexin",L"比个心🫶"},{"geinidianzan",L"给你点赞👍"}}) {
        type(s,code);
        int pos=rank(s,word);
        check(pos>0 && s.click(pos)==word && !s.composing(),code);
        check(!s.wants(VK_TAB,false) && !s.wants(VK_TAB,true),"Tab passthrough");
    }
    for(auto [code,word]:std::initializer_list<Case>{
            {"hbl",L"夯爆了"},{"anlj",L"爱你老己"},{"chiguachimengle",L"吃瓜吃懵了"},
            {"lanyazhengzaipeiduizhong",L"蓝牙正在配对中"},
            {"chuanlehechuandashilianghuishi",L"穿了和穿搭是两回事"},
            {"zhongshidnajuexing",L"中式DNA觉醒"},{"zsdnajx",L"中式DNA觉醒"},
            {"shoucuoppt",L"手搓PPT"},{"scppt",L"手搓PPT"}}) {
        type(s,code);
        int pos=rank(s,word);
        check(pos>=0 && s.click(pos)==word && !s.composing(),code);
    }
    type(s,"zhongshidnajuexing");
    check(s.view().reading==L"zhong'shi'dna'jue'xing" && s.view().markedReading.empty(),"DNA literal boundaries");
    check(s.key(VK_RETURN,false)==L"zhongshidnajuexing","mixed Enter leaves keys intact");
    type(s,"anlj");
    const auto original=s.view().reading;
    int pos=rank(s,L"爱你老己");
    for(int i=0;i<pos;++i) s.key(VK_RIGHT,false);
    check(s.view().reading==L"a'n'l'j" && s.view().markedReading.empty(),"initials replace corrected reading");
    for(int i=0;i<pos;++i) s.key(VK_LEFT,false);
    check(s.view().reading==original,"reading restored on previous choice");
    type(s,"scppt");
    for(int i=0;i<rank(s,L"手搓PPT");++i) s.key(VK_RIGHT,false);
    check(s.view().reading==L"s'c'ppt","short spelling keeps acronym together");
    type(s,"xyb");
    check(s.key(VK_RETURN,false)==L"xyb","Enter keeps literal");
    type(s,"geinidianzan");
    check(s.view().reading==L"gei'ni'dian'zan" && s.view().markedReading.empty(),
          "supplement replacing a correction owns the visible spelling");
    type(s,"xian");check(rank(s,L"显眼包")==-1,"no single-syllable completion");
    type(s,"x'yanbao");check(rank(s,L"显眼包")==-1,"manual separator respected");
}
void persistence(const std::wstring& path) {
    auto temp=fs::temp_directory_path()/(L"BaiZhi-trends-"+std::to_wstring(GetCurrentProcessId())+
               L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(temp)){check(false,"private directory");return;}
    auto profile=(temp/L"test").wstring();
    {
        Session s;
        check(s.open(path,profile),"temporary profile");
        type(s,"xyb");
        int pos=rank(s,L"显眼包");
        check(pos>0 && s.click(pos)==L"显眼包","choose short code");
        type(s,"hbl");
        pos=rank(s,L"夯爆了");
        check(pos>0 && s.click(pos)==L"夯爆了","choose hot phrase over a common homophone");
    }
    {
        Session s;
        check(s.open(path,profile),"reopen preferences");
        type(s,"xyb");check(rank(s,L"显眼包")==0,"promote deliberate short code across sessions");
        type(s,"hbl");check(rank(s,L"夯爆了")==0,"remember hot phrase preference across sessions");
        Modes settings;
        settings.open(profile);
        settings.set(Modes::NoLearning,Modes::NoLearning);
        type(s,"xyb");check(rank(s,L"下一步")==0,"pause learning");
        settings.set(Modes::Known,0);
        type(s,"gndz");
        int decorated=rank(s,L"给你点赞👍");
        check(decorated>=0 && s.click(decorated)==L"给你点赞👍","choose emoji phrase");
        settings.set(Modes::Known,Modes::NoEmoji);
        for(auto code:{"geinidianzan","gndz"}) {
            type(s,code);
            check(rank(s,L"给你点赞")>=0 && rank(s,L"给你点赞👍")==-1,"hide only emoji variant");
        }
        for(const auto& row:trend_data::index) if(row.hasEmoji) {
            type(s,trend_data::key(row));
            check(rank(s,trend_data::text(row))==-1,"hide decorated phrases on all codes");
        }
        settings.set(Modes::Known,0);
        type(s,"gndz");check(rank(s,L"给你点赞👍")==0,"restore learned emoji phrase");
        settings.set(Modes::Known,Modes::NoTrends);
        type(s,"xianyanbao");check(rank(s,L"显眼包")==-1,"pause phrase list");
        settings.set(Modes::Known,0);
        type(s,"xyb");check(rank(s,L"显眼包")==0,"toggle preserves history");
        std::wstring error;
        check(UserLexicon::save(profile,L"xyb 新样本",error),"new manual phrase");
    }
    {
        Session s;
        check(s.open(path,profile),"reopen manual phrase");
        type(s,"xyb");check(rank(s,L"新样本")==0,"manual phrases retain priority");
    }
    for(auto suffix:{L"",L".words",L".habits",L".links",L".intelligence",L".adaptive",L".modes"})fs::remove(profile+suffix);
    check(fs::remove(temp),"temporary files cleaned up");
}
}
int wmain(int argc,wchar_t** argv) {
    if(argc!=2)return 2;
    Session s;
    if(!s.open(argv[1],L":disabled:"))return 3;
    test(s);
    persistence(argv[1]);
    std::cout<<(failures?"FAIL":"PASS")<<" offline phrases, "<<std::size(baizhi::trend_data::index)
             <<" indexed forms, full/short/prefix, habits, manual priority and controls\n";
    return failures?1:0;
}
