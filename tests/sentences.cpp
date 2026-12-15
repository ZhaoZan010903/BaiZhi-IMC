#include <baizhi/session.hpp>
#include "modes.hpp"
#include "lexicon.hpp"
#include <filesystem>
#include <iostream>
#include <random>

namespace {
using namespace baizhi;
int failures{};
void check(bool ok,std::string_view label) {
    if (!ok) {++failures; std::cerr<<"FAIL sentence: "<<label<<"\n";}
}
void type(Session& s,std::string_view letters) {
    for (char ch:letters) s.key(ch=='\'' ? VK_OEM_7 : ch-'a'+'A',false);
}
bool first(Session& s,std::wstring_view word) {
    return !s.view().items.empty() && s.view().items.front()==word;
}
struct Example {std::string_view code;std::wstring_view expected;};
constexpr Example examples[]{
    {"jtwswmyqqcfb",L"今天晚上我们一起去吃饭吧"},
    {"dengwoxiabanlewomenyiqiqucfb",L"等我下班了我们一起去吃饭吧"},
    {"dengwoxiabanlewomenyiqiquchifanb",L"等我下班了我们一起去吃饭吧"},
    {"woxiangzhidaomingtianbeijingdetqzmy",L"我想知道明天北京的天气怎么样"},
    {"woxiangzhidaomingtianbeijingdetianqizenmey",L"我想知道明天北京的天气怎么样"},
    {"woxiangzhidaomingtianbeijingdetianqiz",L"我想知道明天北京的天气怎么样"},
    {"woxiangzhidaojintiandewendushiduoshao",L"我想知道今天的温度是多少"},
    {"mingtianxiawusandianwomenyiqikaih",L"明天下午三点我们一起开会"},
    {"ruguomingtianxiayuwomenjiugaichengxianshangkh",L"如果明天下雨我们就改成线上开会"},
    {"ruguomingtianxiayuwomenjiugaichengxianshangkaih",L"如果明天下雨我们就改成线上开会"},
    {"ruguomingtianxiayuwmjbql",L"如果明天下雨我们就不去了"},
    {"ruguomingtianxiayuwomenjiubuchumenl",L"如果明天下雨我们就不出门了"},
    {"woxiangchibql",L"我想吃冰淇淋"},
    {"woxiangquyinhangkh",L"我想去银行开户"},
    {"qingbajintianxiawudehuiyijiyaofgw",L"请把今天下午的会议纪要发给我"},
    {"qingbajintianxiawudehuiyijiyaofg",L"请把今天下午的会议纪要发给我"},
    {"qingtongzhidajiamingtianxiawusandiankh",L"请通知大家明天下午三点开会"},
    {"xiexienidebz",L"谢谢你的帮助"},
    {"woxiangqubeijingdanshimeiyousj",L"我想去北京但是没有时间"},
    {"jintianwanshangwomenyiqikandianyingba",L"今天晚上我们一起看电影吧"},
    {"ruguomingtianmeiyouxiayuwomenjiuyiqiqugongyuansanbuba",L"如果明天没有下雨我们就一起去公园散步吧"},
    {"ruguoniyoushijiandehuakeyibangwoyixiama",L"如果你有时间的话可以帮我一下吗"},
    {"ni'hao'shi'jje",L"你好世界"},
};
void test(Session& s) {
    for (auto& [key,word]:examples) {
        s.reset();
        type(s,key);
        check(first(s,word) && s.key(VK_SPACE,false)==word && !s.composing(),key);
        check(!s.wants(VK_TAB,false) && !s.wants(VK_TAB,true),"Tab passthrough");
    }
    for (auto e: {Example{"xianshang",L"开会"},Example{"yinhang",L"开户"}}) {
        s.reset();
        type(s,e.code);
        s.key(VK_SPACE,false);
        check(s.view().items.empty() && !s.composing(),"nothing after commit");
        type(s,"kh");
        check(first(s,e.expected),e.code);
    }
    s.reset();type(s,"kh");check(first(s,L"客户"),"no stale context");
    s.reset();type(s,examples[1].code);
    s.key(VK_BACK,false);
    check(s.view().preedit==L"dengwoxiabanlewomenyiqiqucf","backspace edits raw text");
    check(s.key(VK_RETURN,false)==L"dengwoxiabanlewomenyiqiqucf","Enter retains raw text");
    // Check both sides of the short-word and sentence limits. Explicit
    // separators must not produce an empty token or overrun the ring buffer.
    std::mt19937 rnd{3917};
    for (unsigned n:{11u,12u,13u,23u,24u,25u,47u,48u,49u,95u,96u}) {
        for (unsigned round=0;round<10;++round) {
            std::string key;
            for (unsigned i=0;i<n;++i) {
                if (i && i%7==0 && round%2) key+='\'';
                else key+=round<2?'z':char('a'+rnd()%26);
            }
            s.reset();type(s,key);
            check(s.view().items.size()<=(s.emoji()?View::emojiSlots:View::columns) &&
                  s.view().preedit.size()==n,"bounds");
            check(s.key(VK_RETURN,false)==std::wstring(key.begin(),key.end()),"literal long input");
        }
    }
}
}
int wmain(int argc,wchar_t** argv) {
    namespace fs=std::filesystem;
    if (argc!=2) return 2;
    Session s;
    if (!s.open(argv[1],L":disabled:")) return 3;
    test(s);
    auto scratch=fs::temp_directory_path()/(L"BaiZhi-Sentence-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(scratch)) return 4;
    auto path=(scratch/L"isolated").wstring();
    {
        Modes panel;
        panel.open(path);
        Session local;
        check(local.open(argv[1],path),"temporary user profile");
        panel.set(Modes::NoLongSentences,Modes::NoLongSentences);
        type(local,examples[3].code);
        check(!first(local,examples[3].expected),"long suggestions off");
        local.reset();
        panel.set(Modes::NoLongSentences,0);
        type(local,examples[3].code);
        check(first(local,examples[3].expected),"long suggestions restored");
        local.reset();
        panel.set(Modes::NoContext,Modes::NoContext);
        type(local,"xianshang");local.key(VK_SPACE,false);type(local,"kh");
        check(first(local,L"客户"),"previous-commit context off");
    }
    for (auto ending:{L"",L".modes",L".habits",L".links",L".intelligence",L".adaptive"}) fs::remove(path+ending);
    fs::remove(scratch);
    if (failures) return 1;
    std::cout<<"PASS "<<std::size(examples)<<" sentence cases, disambiguation, toggles, literal editing and limits\n";
    return 0;
}
