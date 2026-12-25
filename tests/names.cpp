
// Synthetic names and requests. All learning happens in a disposable fixture.
#include <baizhi/session.hpp>
#include "fixture.hpp"
#include "modes.hpp"
#include "vocabulary.hpp"
#include "name_match.hpp"
#include <iostream>

namespace {
using namespace baizhi;
using Code=std::string_view;
using Text=std::wstring_view;
struct Pair {Code key;Text target;};
void require(bool ok,Code message) {
    if(!ok)throw std::runtime_error(std::string(message));
}
int rank(const Session& session,Text word) {
    const auto& page=session.view().items;
    auto it=std::find(page.begin(),page.end(),word);
    return it==page.end()?0:int(it-page.begin())+1;
}
void input(Session& session,Code code) {
    session.reset();
    require(session.replaceSpelling(code),code);
}
void tableReadings(const Lexicon& lex) {
    unsigned checked=0;
    auto check=[&](Code sound,wchar_t ch) {
        bool found=false;
        lex.visit(format::Full,sound,[&](Hit hit){
            found=hit.count==1 && hit.text.size()==1 && hit.text.front()==ch;
            return !found;
        });
        require(found,sound);
        ++checked;
    };
    for(auto& f:vocabulary::families) {
        require(!f.code.empty() && !f.abbr.empty() && f.code.front()==f.abbr.front(),"surname initial");
        if(f.cut) {
            require(f.cut<f.code.size() && f.forms.size()==2 && f.abbr.size()==2 &&
                    f.code[f.cut]==f.abbr[1],"compound surname split");
            check(f.code.substr(0,f.cut),f.forms.front());
            check(f.code.substr(f.cut),f.forms.back());
        } else for(auto ch:f.forms)check(f.code,ch);
    }
    for(auto& row:vocabulary::naming::readings)
        for(auto ch:row.forms)check(row.code,ch);
    std::cout<<"Verified character readings "<<checked<<"\n";
}
// A fixed set of synthetic combinations, separate from the interactive
// examples below. The decoder and model builders never read test data.
constexpr Pair sampleNames[]{
    {"songjianing",L"宋佳宁"},{"luxue",L"路雪"},{"yangxinyu",L"杨心语"},{"sunqiuyue",L"孙秋月"},
    {"fushuhan",L"傅书涵"},{"lizeyu",L"李泽宇"},{"xieyuqing",L"谢雨晴"},{"linyue",L"林悦"},
    {"luhaitao",L"卢海涛"},{"yujincheng",L"余锦程"},{"jiahao",L"贾浩"},{"shenmingyuan",L"沈明远"},
    {"huxiaofei",L"胡晓飞"},{"sunbowen",L"孙博文"},{"hexinran",L"贺欣然"},{"taoyutong",L"陶雨桐"},
    {"zhouhui",L"周慧"},{"hanpengfei",L"韩鹏飞"},{"shenyanan",L"沈亚楠"},{"xuchenguang",L"徐晨光"},
    {"feixiaoyu",L"费晓宇"},{"chenxue",L"陈雪"},{"lvjiayin",L"吕佳音"},{"anruolan",L"安若兰"},
    {"pengsiyuan",L"彭思源"},{"tanyong",L"谭勇"},{"luoyun",L"罗云"},{"fengjunjie",L"冯俊杰"},
    {"tangyuxiang",L"唐宇翔"},{"gusiqi",L"顾思齐"},{"wangzimo",L"王子墨"},{"majunfeng",L"马俊峰"},
    {"jiaxinyi",L"贾欣怡"},{"liuyajing",L"刘雅静"},{"zhangyutong",L"张雨桐"},{"xiaozhanyu",L"肖战宇"},
    {"zhaozelin",L"赵泽林"},{"shaosiyu",L"邵思雨"},{"zoujiayi",L"邹嘉怡"},{"weihaoran",L"魏浩然"},
    {"fangxingchen",L"方星辰"},{"qiuwenjing",L"邱文静"},{"yeyuxuan",L"叶宇轩"},{"liangjunhao",L"梁俊豪"},
    {"gongxuemei",L"龚雪梅"},{"qiaoanna",L"乔安娜"},{"shizeming",L"石泽明"},{"sujiale",L"苏佳乐"},
    {"pengyuxin",L"彭雨欣"},{"jiangsiqi",L"蒋思琪"},{"wudan",L"吴丹"},{"jiangxiaolin",L"江晓琳"},
    {"niexinran",L"聂欣然"},{"lvchunlan",L"吕春兰"},{"baixuefeng",L"白雪峰"},{"ranhong",L"冉红"},
    {"duanjiahui",L"段佳慧"},{"xuqingfeng",L"许清风"},{"qianmingzhe",L"钱明哲"},{"ouyangxue",L"欧阳雪"},
    {"caowenjing",L"曹文静"},{"ranzirui",L"冉子睿"},{"dongxiaojun",L"董小军"},{"cuiwenhua",L"崔文华"},
};
void coverage(const Lexicon& lex) {
    unsigned first=0,page=0,any=0;
    for(auto& sample:sampleNames) {
        auto list=vocabulary::names(lex,sample.key,true);
        for(size_t i=0;i<list.size();++i)if(list[i].word==sample.target) {
            first+=i==0;
            page+=i<5;
            ++any;
            break;
        }
    }
    std::cout<<"Synthetic names n="<<std::size(sampleNames)<<" top1="<<first
             <<" top5="<<page<<" recalled="<<any<<"\n";
    require(first>=35 && page>=54 && any>=60,"synthetic name coverage");
}
constexpr Pair examples[]{
    {"zhangwei",L"张伟"},{"zhang'wei",L"张薇"},{"shanwei",L"单伟"},
    {"ou'yang'ming",L"欧阳明"},{"ouyangym",L"欧阳一鸣"},{"oyym",L"欧阳一鸣"},
    {"zhangxm",L"张小明"},{"zhangxiaom",L"张小明"},{"wxm",L"王小明"},
    {"zhangsan",L"张三"},{"chenyiming",L"陈一鸣"},{"wangyang",L"王阳"},
    {"zhaozihan",L"赵梓涵"},{"zhouyuchen",L"周雨辰"},{"xusiyuan",L"徐思远"},
    {"lvxian",L"吕贤"},{"dengyue",L"邓悦"},{"sunhaoyu",L"孙浩宇"}
};
void explicitNames(const Lexicon& lex,Session& session) {
    vocabulary::naming::Repair tie;
    tie.consider(lex,"zhagnwei","zhangwei",L"张薇");
    tie.consider(lex,"zhagnwei","zhangwei",L"张伟");
    require(tie.ambiguous,"ambiguous personal spelling");
    for(auto& sample:examples) {
        auto names=vocabulary::names(lex,sample.key,true);
        require(!names.empty() && names.size()<=64,sample.key);
        for(size_t i=0;i<names.size();++i) {
            auto& item=names[i];
            require(!item.full.empty() && item.abbr.size()==item.word.size(),"bad name reading");
            for(size_t j=0;j<i;++j)require(names[j].word!=item.word,"duplicate name");
        }
        input(session,sample.key);session.click(Session::nameCommand);
        require(session.view().names && rank(session,sample.target)>0,sample.key);
    }
    for(Code bad:{"'zhangwei","zhangwei'","zhang''wei","zhang1","zhangwei123",
                  "shangguanxi'ang'ming'wen","z","zzzzzzzzzzzzzzzzzzzzzzzzz"})
        require(vocabulary::names(lex,bad,true).empty(),"invalid name key");
    for(auto& item:vocabulary::names(lex,"zha'ngwei",true))
        require(item.word!=L"张伟","crossed explicit boundary");
    std::cout<<"Explicit names on page one "<<std::size(examples)<<"\n";
}
constexpr Pair requests[]{
    {"qinglianxiwangxiaoming",L"请联系王小明"},
    {"qingjiaochenyiminglaoshi",L"请教陈一鸣老师"},
    {"xiangmufuzerenshizhangwei",L"项目负责人是张伟"},
    {"zhangweihewangfang",L"张伟和王芳"},
    {"wangxiaominghelixiaohong",L"王小明和李小红"},
    {"qinglianxiwangxiaominghelixiaohong",L"请联系王小明和李小红"},
    {"qingtongzhizhangweihelimingcanjiahuiyi",L"请通知张伟和李明参加会议"},
    {"qinglianxiwangxm",L"请联系王小明"},
    {"tongzhiwangxmhelixh",L"通知王小明和李小红"},
    {"qinglianxiouyangm",L"请联系欧阳明"},
    {"wangxmhelixh",L"王小明和李小红"},
    {"qinglianxizhangweiheliuy",L"请联系张伟和刘洋"},
    {"zhangweihewangfangyijichenyiming",L"张伟和王芳以及陈一鸣"},
    {"qingtongzhiwangxmhelixhhaiyouzhangw",L"请通知王小明和李小红还有张伟"},
    {"qinglianxiwangxiaominghelixiaohongyijizhangweihewangfang",L"请联系王小明和李小红以及张伟和王芳"}
};
void automatic(Session& session,Modes& flags) {
    auto set=[&](Code code,bool enabled) {
        flags.set(Modes::Known,Modes::NoLearning|(enabled?0u:Modes::NoNames));
        input(session,code);
        return session.view().items;
    };
    unsigned found=0,baseline=0;
    for(auto& p:requests) {
        auto enabled=set(p.key,true);
        found+=rank(session,p.target)>0;
        auto disabled=set(p.key,false);
        baseline+=rank(session,p.target)>0;
        require(!enabled.empty() && !disabled.empty() &&
            enabled.front()==disabled.front(),"automatic name replaced first");
    }
    std::cout<<"Requests on page one "<<found<<"/"<<std::size(requests)<<" (names off "<<baseline<<")\n";
    require(found>=12 && found>=baseline,"request recall");
    require(vocabulary::naming::previousRole(L"请联系王小明和") &&
            !vocabulary::naming::previousRole(L"工作和"),"names across commits");
    for(Code key:{"qingzhunbei","qingwenmingtian","qingzhuyi","qinglianxikefu","fageiwo",
                  "qinglianxiwomen","woxianzbuyong","gongzuoheshenghuo","shenqing","jintian","quanshijie","zs"}) {
        auto enabled=set(key,true);
        require(enabled==set(key,false),key);
    }
    auto following=[&](Code code,bool enabled) {
        set("lianxi",enabled);
        require(session.key(VK_SPACE,false)==L"联系","contact cue");
        require(session.replaceSpelling(code),code);
        return session.view().items;
    };
    for(Code key:{"pingmi","shuiping","kongzi","linmu","dacheng","milan"}) {
        auto enabled=following(key,true);
        require(enabled==following(key,false),key);
    }
}
void selected(const std::wstring& path) {
    fixture::Profile profile;
    Modes flags;flags.open(profile.stem);
    Session s;require(s.open(path,profile.stem),"open profile");
    fixture::type(s,"zhang'wei");s.click(Session::nameCommand);
    int choice=rank(s,L"张薇");require(choice>0,"name variant");
    require(s.click(choice-1)==L"张薇" && !s.view().names,"one-shot selection");
    for(Code key:{"zw","zhangwei"}) {
        input(s,key);
        require(rank(s,L"张薇")==2,"confirmed full reading and initials");
    }
    input(s,"qinglianxizw");
    require(rank(s,L"请联系张薇")>0,"confirmed name inside a request");
    input(s,"zhagnwei");s.click(Session::nameCommand);
    require(rank(s,L"张薇")==1 && s.view().preedit==L"zhagnwei" &&
            s.view().reading.ends_with(L"zhagnwei → zhang'wei"),"confirmed name transpose");
    require(s.click(0)==L"张薇","pick name repair");
    flags.set(Modes::Known,Modes::NoTypos);
    input(s,"zhagnwei");s.click(Session::nameCommand);
    require(!rank(s,L"张薇"),"typo learned as permanent name");
    flags.set(Modes::Known,Modes::NoLearning);
    input(s,"zw");require(!rank(s,L"张薇"),"private name recall");
    input(s,"qinglianxizw");require(!rank(s,L"请联系张薇"),"private request recall");
    input(s,"zhagnwei");s.click(Session::nameCommand);
    require(!rank(s,L"张薇"),"private name repair");
    {
        Session other;require(other.open(path,profile.stem),"private session");
        input(other,"zw");require(!rank(other,L"张薇"),"new private input");
        input(other,"zhagnwei");other.click(Session::nameCommand);
        require(!rank(other,L"张薇"),"new private correction");
    }
    flags.set(Modes::Known,Modes::NoNames);
    input(s,"zw");require(!rank(s,L"张薇"),"disabled name recall");
    flags.set(Modes::Known,0);
    s.clearLearning(true);
    input(s,"zw");require(!rank(s,L"张薇"),"name reset");
}
}

int wmain(int argc,wchar_t** argv) try {
    if(argc!=2)return 2;
    Lexicon lex;require(lex.open(argv[1]),"open lexicon");
    tableReadings(lex);
    coverage(lex);
    {
        fixture::Profile f;
        Modes flags;flags.open(f.stem);flags.set(Modes::Known,Modes::NoLearning);
        Session session;
        require(session.open(argv[1],f.stem),"open sessions");
        explicitNames(lex,session);
        automatic(session,flags);
    }
    selected(argv[1]);
    std::cout<<"PASS names, role cues, ordinary words and private memory\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"Name failure "<<e.what()<<"\n";return 1;
}
