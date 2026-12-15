// Run with a read-only baizhi.lex. Do not use the current user's learned words.
#include "lexicon.hpp"
#include <chrono>
#include <iostream>
#include <psapi.h>

namespace {
struct Example { std::string_view typed; std::wstring_view expected; };
constexpr Example swapped[]{
    {"nihoa",L"你好"}, {"zhognguo",L"中国"}, {"biejing",L"北京"},
    {"shurfua",L"输入法"}, {"xieixe",L"谢谢"}, {"pinyni",L"拼音"},
};
constexpr Example extra[]{
    {"nihaoo",L"你好"}, {"nihxao",L"你好"}, {"nihaop",L"你好"},
    {"zhongxguo",L"中国"}, {"xienxie",L"谢谢"}, {"shurugfa",L"输入法"},
    {"beijjing",L"北京"}, {"bxeijing",L"北京"}, {"pinuyin",L"拼音"},
    {"zhongguoi",L"中国"}, {"nihaoxshijie",L"你好世界"},
};
constexpr Example neighbor[]{
    {"nihso",L"你好"}, {"nihap",L"你好"}, {"njhao",L"你好"},
    {"shurufq",L"输入法"}, {"sjurufa",L"输入法"}, {"beijimg",L"北京"},
    {"beojing",L"北京"}, {"xhongguo",L"中国"}, {"xiexje",L"谢谢"},
    {"pinyon",L"拼音"}, {"nihaoshijje",L"你好世界"},
};
constexpr Example missing[]{
    {"niho",L"你好"}, {"ihao",L"你好"}, {"nhao",L"你好"},
    {"beijng",L"北京"}, {"bejing",L"北京"}, {"zhonguo",L"中国"},
    {"zhngguo",L"中国"}, {"zhonggo",L"中国"}, {"shurfa",L"输入法"},
    {"shurua",L"输入法"}, {"nihaoshjie",L"你好世界"},
};
constexpr Example preserve[]{
    {"nihao",L"你好"}, {"nihai",L"你还"}, {"niao",L"鸟"}, {"bijing",L"毕竟"},
    {"zhongguo",L"中国"}, {"xian",L"先"}, {"xi'an",L"西安"}, {"yin'yue",L"音乐"},
    {"xiexie",L"谢谢"}, {"shijie",L"世界"}, {"shurufa",L"输入法"},
    {"niha",L"你好"}, {"zhongg",L"中国"}, {"shuruf",L"输入法"},
    {"nh",L"你好"}, {"bjdx",L"北京大学"}, {"zg",L"中国"}, {"zgr",L"中国人"},
    {"srf",L"输入法"}, {"jttqzmy",L"今天天气怎么样"},
    {"woshizgr",L"我是中国人"}, {"woxiangqbj",L"我想去北京"},
    {"wozhengzaishiyongshurufa",L"我正在使用输入法"},
};
constexpr Example everyday[]{
    {"haodi",L"好滴"},{"hao'di",L"好滴"},{"aodi",L"奥迪"},{"haod",L"好的"},
    {"haola",L"好啦"},{"haobai",L"好白"},{"haochao",L"好吵"},{"bieshui",L"别睡"},
    {"biexin",L"别信"},{"fakun",L"发困"},{"chicuo",L"吃错"},{"keyiya",L"可以呀"},
    {"keyila",L"可以啦"},{"keyi'ya",L"可以呀"},{"jintianhaodi",L"今天好滴"},
    {"nihaobieshui",L"你好别睡"},{"jintia",L"今天"},{"mingtia",L"明天"},
    {"jintan",L"金坛"},{"piyin",L"脾阴"},{"dianmao",L"店貌"}
};

struct Runner {
    baizhi::Lexicon lex;
    baizhi::Preferences prefs;
    baizhi::Habits habits;
    auto lookup(std::string_view s) const { return baizhi::decode(lex,prefs,habits,s,{}); }

    int rank(const Example& e, bool print) const {
        auto hits=lookup(e.typed);
        int index=0;
        for (auto& h : hits) {
            ++index;
            if (e.typed.size()==h.used && h.text==e.expected) return index;
        }
        if (print) std::cerr << "missing full conversion: " << e.typed << '\n';
        return 999;
    }

    template<size_t N> int check(const char* label,const Example (&items)[N],bool first=false) const {
        int top=0,page=0;
        for (const auto& e : items) {
            int i=rank(e,true);
            top += i==1;
            page += i<=5;
            if (i!=1 && i!=999) std::cout << "  " << e.typed << " #" << i << '\n';
        }
        std::cout << label << " top1=" << top << '/' << N << " top5=" << page << '/' << N << '\n';
        return int(N)-(first ? top : page);
    }

    int readings() const {
        int checks=0,failures=0;
        auto check=[&](bool ok, std::string_view label) {
            ++checks;
            if (!ok) { ++failures; std::cerr << "reading failed: " << label << '\n'; }
        };
        struct Reading { const char* raw; const wchar_t* shown; bool corrected; };
        for (auto e : std::initializer_list<Reading>{
                {"shouduao",L"shou'dao",true}, {"shoudao",L"shou'dao",false},
                {"leisizhey",L"lei'si'zhe'y",false}, {"nihoa",L"ni'hao",true},
                {"nihap",L"ni'hao",true}, {"niho",L"ni'hao",true},
                {"beijng",L"bei'jing",true}, {"nihaoshijje",L"ni'hao'shi'jie",true},
                {"zhonguo",L"zhong'guo",true}, {"zhon",L"zhon",false},
                {"shoud",L"shou'd",false}, {"nh",L"n'h",false},
                {"nhao",L"n'hao",false}, {"niha",L"ni'ha",false},
                {"bjdx",L"b'j'd'x",false}, {"xian",L"xian",false},
                {"xi'an",L"xi'an",false}, {"xi'",L"xi'",false},
                {"xingan",L"xin'gan",false}, {"xing'an",L"xing'an",false},
                {"shengao",L"shen'gao",false}, {"xiexien",L"xie'xie'n",false},
                {"xie'xien",L"xie'xie'n",false}, {"xiexien'",L"xie'xie'n'",false},
                {"n'h",L"n'h",false}, {"n'hao",L"n'hao",false},
                {"shou'duao",L"shou'dao",true}, {"ni'hoa",L"ni'hao",true},
                {"bei'jng",L"bei'jing",true}, {"zhong'uo",L"zhong'guo",true},
                {"zhon'guo",L"zhong'guo",true}, {"ni'hao'shi'jje",L"ni'hao'shi'jie",true}}) {
            std::string source=e.raw;
            std::wstring shown=L"stale";
            auto hits=baizhi::decode(lex,prefs,habits,source,{},&shown);
            check(source==e.raw && shown==e.shown && !hits.empty() &&
                  hits[0].corrected==e.corrected && !hits[0].transient &&
                  hits[0].used==source.size() &&
                  baizhi::correctedReading(lex,hits[0])==(e.corrected ? e.shown : L""),source);
        }
        check(baizhi::spaced(lex,"shouduao")==L"shou'du'ao","original split");
        for (auto e:everyday) {
            std::wstring shown;
            auto hits=baizhi::decode(lex,prefs,habits,e.typed,{},&shown);
            std::erase(shown,L'\'');
            std::string raw(e.typed);
            std::erase(raw,'\'');
            check(!hits.empty() && !hits.front().corrected &&
                  shown==std::wstring(raw.begin(),raw.end()),e.typed);
        }
        for (auto e:preserve) {
            std::wstring shown;
            auto hits=baizhi::decode(lex,prefs,habits,e.typed,{},&shown);
            check(!hits.empty() && !hits[0].corrected && shown==baizhi::spaced(lex,e.typed),e.typed);
        }
        auto hasReading=[&](std::string_view key,std::wstring_view word,std::wstring_view reading) {
            auto hits=lookup(key);
            auto it=std::find_if(hits.begin(),hits.end(),[&](auto& h){return h.text==word;});
            return it!=hits.end() && baizhi::candidateReading(lex,*it,key)==reading;
        };
        check(hasReading("fangan",L"方案",L"fang'an") && hasReading("fangan",L"反感",L"fan'gan"),
              "candidate-specific split");
        check(hasReading("xian",L"先",L"xian") && hasReading("xian",L"西安",L"xi'an"),
              "one or two syllables");
        check(hasReading("nh",L"你好",L"") && hasReading("bjdx",L"北京大学",L""),
              "never expand initials");
        check(hasReading("xiexien",L"谢谢你",L"xie'xie'n"),"completion follows actual syllables");
        for (auto raw:{"nh'iao","shoud'uao","shou'duao'","ni'hoa'","n'hao","xing'an"}) {
            auto hits=lookup(raw);
            check(std::none_of(hits.begin(),hits.end(),[](auto& h){return h.corrected;}),raw);
        }
        auto tail=lookup("shouduao");
        if (!tail.empty()) {
            for (std::string_view code:{"nihaoshouduao","nihao'shouduao"}) {
                baizhi::Candidate learned{L"你好收到",unsigned(code.size()),18.5f,tail[0].record,true,false,8};
                check(baizhi::candidateReading(lex,learned,code)==L"ni'hao'shou'dao","learned correction");
            }
        } else check(false,"missing tail");
        // A different selected candidate may need a different reading.
        auto hits=lookup("shijje");
        auto alt=std::find_if(hits.begin(),hits.end(),[](auto& h){return h.text==L"视觉";});
        check(alt!=hits.end() && baizhi::correctedReading(lex,*alt)==L"shi'jue","alternate reading");
        auto normal=lookup("zhonggo");
        auto choice=std::find_if(normal.begin(),normal.end(),[](auto& h){return h.text==L"中国";});
        check(!normal.empty() && !normal.front().corrected && choice!=normal.end() &&
              baizhi::correctedReading(lex,*choice)==L"zhong'guo","alternate after completion");
        check(baizhi::correctedReading(lex,{L"错",1,1,0xffffffffu,true}).empty(),"bad offset");
        if (!hits.empty()) {
            hits[0].text=L"变更";
            check(baizhi::correctedReading(lex,hits[0]).empty(),"record mismatch");
        }
        std::wstring shown=L"stale";
        check(baizhi::decode(lex,prefs,habits,"",{},&shown).empty() && shown.empty(),"reset");
        for (auto code:{"shi","yi","cheng","xian","m","shijje","nihaoshijie"}) {
            auto result=lookup(code);
            bool unique=result.size()<=180;
            for (size_t i=0;i<result.size();++i)
                for (size_t j=0;j<i;++j) unique &= result[i].text!=result[j].text;
            check(unique,code);
        }
        std::cout << "readings and dedup=" << checks-failures << '/' << checks << '\n';
        return failures;
    }

    // Generate the same four kinds of one-edit errors at every letter position.
    // Count a collision with a strong exact spelling separately (e.g. niao = 鸟).
    int sweep() const {
        constexpr Example words[]{
            {"nihao",L"你好"}, {"xiexie",L"谢谢"}, {"jintian",L"今天"}, {"zaijian",L"再见"},
            {"mingtian",L"明天"}, {"shijie",L"世界"}, {"zhongguo",L"中国"}, {"beijing",L"北京"},
            {"shurufa",L"输入法"}, {"pinyin",L"拼音"}, {"qingwen",L"请问"}, {"shouji",L"手机"},
            {"gongzuo",L"工作"}, {"diannao",L"电脑"}, {"wenti",L"问题"}, {"meiguanxi",L"没关系"},
            {"pengyou",L"朋友"}, {"jiayou",L"加油"}, {"chifan",L"吃饭"}, {"shijian",L"时间"},
            {"tianqi",L"天气"}, {"shengrikuaile",L"生日快乐"}, {"yinhang",L"银行"}, {"yinyue",L"音乐"},
        };
        int top=0,page=0,total=0,collisions=0,rare=0,overrides=0;
        for (const auto& e : words) {
            auto measure=[&](std::string error) {
                // Retain the 0.8.1 benchmark population for comparison. The
                // production decoder no longer uses this score to protect words.
                bool strong=false,exact=false;
                lex.visit(baizhi::format::Full,error,[&](baizhi::Hit h) {
                    exact=true;
                    strong=h.count==1 || h.weight>=11.5f;
                    return false;
                });
                if (strong) { ++collisions; return; }
                auto i=rank({error,e.expected},false);
                if (exact) {
                    ++rare;
                    auto hits=lookup(error);
                    if (hits.empty() || !hits.front().exact) ++overrides;
                }
                ++total;
                top += i==1;
                page += i<=5;
            };
            for (size_t i=0;i<e.typed.size();++i) {
                auto code=std::string(e.typed);
                // Adjacent key on the right (left at the end of a row), indexed by a..z.
                constexpr auto neighbor="snvfrghjoklknmpowtdyibecux";
                char adjacent=neighbor[code[i]-'a'];
                measure(std::string(code).insert(i,1,adjacent));
                measure(std::string(code).erase(i,1));
                measure(std::string(code).replace(i,1,1,adjacent));
                if (i+1<code.size() && code[i]!=code[i+1]) {
                    std::swap(code[i],code[i+1]);
                    measure(code);
                }
            }
        }
        std::cout << "one-edit sweep top1=" << top << '/' << total << " top5=" << page
                  << '/' << total << " strong collisions=" << collisions
                  << " rare exact overrides=" << overrides << '/' << rare << '\n';
        return overrides + total-page;
    }

    void bench() const {
        using namespace std::chrono;
        std::vector<double> us;
        us.reserve(25000);
        PROCESS_MEMORY_COUNTERS initial{},after{};
        GetProcessMemoryInfo(GetCurrentProcess(),&initial,sizeof(initial));
        for (int pass=0;pass<=100;++pass) {
            for (std::string_view code : {"nihao","beijing","shurufa","zhongguo","jttqzmy","woshizgr",
                    "nihaoshijie","woxiangqbj","xianggang","wozhengzaishiyongshurufa",
                    "nihoa","nihaop","zhongxguo","shurufq","beijng","nihso","xiexje","nihaoshijje"}) {
                for (size_t len=1;len<=code.size();++len) {
                    auto start=steady_clock::now();
                    auto hits=lookup(code.substr(0,len));
                    auto stop=steady_clock::now();
                    if (pass) us.push_back(duration<double,std::micro>(stop-start).count());
                }
            }
            if (!pass) GetProcessMemoryInfo(GetCurrentProcess(),&after,sizeof(after));
        }
        std::sort(us.begin(),us.end());
        std::cout << "first pass page faults=" << after.PageFaultCount-initial.PageFaultCount
                  << " working set delta KiB=" << (int64_t(after.WorkingSetSize)-initial.WorkingSetSize)/1024
                  << "\nwarm decode n=" << us.size() << " us p50=" << us[us.size()/2]
                  << " p95=" << us[us.size()*95/100] << " p99=" << us[us.size()*99/100] << '\n';

        // Stress large groups of homophones, including display segmentation.
        std::wstring shown;
        us.clear();
        for (int pass=0;pass<=300;++pass) {
            for (auto code:{"shi","xi","zi","yi","xian","an","zhi","cheng","he","qi",
                            "bian","fang","wang","wu","ji","xiang","yuan","li","yu","shu",
                            "ta","tian","ying","shi","ci","mei","jie","ye","liu","jian"}) {
                auto start=steady_clock::now();
                auto hits=baizhi::decode(lex,prefs,habits,code,{},&shown);
                auto stop=steady_clock::now();
                if (pass) us.push_back(duration<double,std::micro>(stop-start).count());
            }
        }
        std::sort(us.begin(),us.end());
        std::cout << "large groups with reading n=" << us.size() << " us p50=" << us[us.size()/2]
                  << " p95=" << us[us.size()*95/100] << " p99=" << us[us.size()*99/100] << '\n';
    }
};
}

int wmain(int argc,wchar_t** argv) {
    Runner r;
    if (argc<2 || !r.lex.open(argv[1])) return 2;
    if (argc>2 && std::wstring_view(argv[2])==L"--bench") r.bench();
    int failures=r.check("swapped",swapped);
    failures+=r.check("extra",extra);
    failures+=r.check("neighbor",neighbor);
    failures+=r.check("missing",missing);
    failures+=r.check("preserve",preserve,true);
    failures+=r.check("everyday",everyday,true);
    failures+=r.readings();
    failures+=r.sweep();
    return failures ? 1 : 0;
}
