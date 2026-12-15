// Host regressions for the same compact digit index and C++ Session used by JNI.
#include "t9.hpp"
#include <baizhi/session.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>

namespace {
namespace fs=std::filesystem;
using namespace baizhi;
int failures{};
void check(bool ok,std::string_view label) {
    if (!ok) {++failures; std::cerr<<"FAIL nine-key: "<<label<<"\n";}
}
std::string digits(std::string_view letters) {
    constexpr char keys[]="22233344455566677778889999";
    std::string result;
    for (char c:letters) {
        if (c<'a' || c>'z') return {};
        result+=keys[c-'a'];
    }
    return result;
}
bool first(const T9& t,std::string_view code,std::string_view expected,bool learned=true,bool trends=true) {
    auto r=t.spellings(code,learned,trends);
    return !r.empty() && r.front()==expected;
}
struct Example {std::string_view spelling; std::wstring_view word;};
constexpr Example examples[]{
    {"ni",L"你"},{"wo",L"我"},{"hao",L"好"},{"nihao",L"你好"},{"nihaoma",L"你好吗"},
    {"zhongguo",L"中国"},{"shoudao",L"收到"},{"baizhishurufa",L"白纸输入法"},
    {"duolaameng",L"哆啦A梦"},{"zundujiadu",L"尊嘟假嘟"},{"nihaoshijie",L"你好世界"},
    {"xianshangkh",L"线上开会"},{"yinhangkh",L"银行开户"},{"woxiangchibql",L"我想吃冰淇淋"},
    {"jtwswmyqqcfb",L"今天晚上我们一起去吃饭吧"},
    {"qingbajintianxiawudehuiyijiyaofgw",L"请把今天下午的会议纪要发给我"},
    {"woxiangzhidaomingtianbeijingdetqzmy",L"我想知道明天北京的天气怎么样"}
};
void conversions(const T9& t,Session& s) {
    check(first(t,"64426","nihao") && first(t,"94664486","zhongguo"),"numeric codes");
    auto variants=t.spellings("94664");
    check(std::find(variants.begin(),variants.end(),"xiong")!=variants.end(),"alternative pronunciation");
    check(first(t,"75","sj"),"clock shortcut");
    check(first(t,"9863854238","zundujiadu") && !first(t,"9863854238","zundujiadu",true,false),
          "trend toggle");
    for (auto [letters,word]:examples) {
        auto rows=t.spellings(digits(letters));
        if (rows.empty() || rows[0]!=letters) {check(false,letters);continue;}
        s.reset();
        for (char c:rows[0]) s.key(c-'a'+'A',false);
        check(!s.view().items.empty() && s.view().items.front()==word &&
              s.click(0)==word && !s.composing() && !s.wants(VK_TAB,false),letters);
    }
}
unsigned coverage(const T9& t,const wchar_t* lexicon) {
    std::ifstream file(fs::path(lexicon),std::ios::binary);
    format::Header header{};
    file.read(reinterpret_cast<char*>(&header),sizeof header);
    if (!file || !header.syllables || header.syllables>format::nSyl) {check(false,"lexicon header");return 0;}
    for (unsigned i=0;i<header.syllables;++i) {
        std::string syllable=header.syllable[i];
        auto r=t.spellings(digits(syllable));
        check(std::find(r.begin(),r.end(),syllable)!=r.end(),syllable);
    }
    return header.syllables;
}
void boundaries(const T9& t) {
    for (auto bad:{"","1","20","2'3","234A"," 6","64426 "})
        check(t.spellings(bad).empty(),"invalid digits");
    check(t.spellings(std::string(format::maxInput+1,'5')).empty(),"max length");
    std::mt19937 rnd{9341};
    for (unsigned n=1;n<=format::maxInput;++n) {
        for (int round=0;round<6;++round) {
            std::string code(n,'2');
            for (auto& c:code) c=round ? char('2'+rnd()%8) : '9';
            auto r=t.spellings(code,false,round%2);
            check(!r.empty() && r.size()<=12,"bounded rows");
            for (auto& letters:r) check(digits(letters)==code,"digit round trip");
            std::sort(r.begin(),r.end());
            check(std::adjacent_find(r.begin(),r.end())==r.end(),"duplicate spellings");
        }
    }
}
void learning(const wchar_t* index) {
    auto dir=fs::temp_directory_path()/(L"BaiZhi-Nine-"+std::to_wstring(GetCurrentProcessId())+
                                      L"-"+std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(dir)) {check(false,"scratch directory");return;}
    auto file=(dir/L"index.t9").wstring();
    {
        T9 t;
        check(t.open(index,file),"local profile");
        t.learn("64426","nigan");
        check(first(t,"64426","nigan") && first(t,"64426","nihao",false),"private mode");
    }
    {
        T9 t;
        check(t.open(index,file) && first(t,"64426","nigan"),"persistent learning");
        check(t.open(index,L":disabled:") && first(t,"64426","nihao"),"learning disabled");
        check(!t.open(file) && t.spellings("64426").empty(),"reject malformed index");
    }
    fs::remove(file);
    fs::remove(dir);
}
void bench(const T9& t) {
    using namespace std::chrono;
    for (auto code:{"64426","94664486","96942649443266464842623454643387969"}) {
        std::vector<long long> ns;
        for (int i=0;i<500;++i) {
            auto start=steady_clock::now();
            auto result=t.spellings(code);
            ns.push_back(duration_cast<nanoseconds>(steady_clock::now()-start).count());
            check(!result.empty(),"benchmark");
        }
        std::sort(ns.begin(),ns.end());
        std::cout<<std::strlen(code)<<" digits, p50 "<<ns[250]/1e3<<" us, p95 "<<ns[475]/1e3<<" us\n";
    }
}
}
int wmain(int argc,wchar_t** argv) {
    if (argc!=3) {std::cerr<<"usage: t9check t9.lex baizhi.lex\n";return 2;}
    baizhi::T9 t;
    baizhi::Session s;
    if (!t.open(argv[1]) || !s.open(argv[2],L":disabled:")) return 3;
    conversions(t,s);
    auto syllables=coverage(t,argv[2]);
    boundaries(t);
    learning(argv[1]);
    if (failures) return 1;
    std::cout<<"PASS "<<std::size(examples)<<" conversions, "<<syllables
             <<" syllables, ambiguous readings, settings, learning and bounds\n";
    bench(t);
    return failures ? 1 : 0;
}
