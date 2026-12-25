
// Deterministic perturbations of complete utterances. This test uses only
// the supplied lexicon and never opens a user profile.
#include "lexicon.hpp"
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
using namespace baizhi;
using Code=std::string_view;
using Text=std::wstring_view;
struct Sample {Code spelling;Text text;};
constexpr Sample phrases[]{
    {"wo men ming tian yi qi kai hui",L"我们明天一起开会"},
    {"qing ba hui yi ji yao fa gei wo",L"请把会议纪要发给我"},
    {"zhe ge wen ti wo yi jing jie jue le",L"这个问题我已经解决了"},
    {"wo xian zai bu yong le",L"我现在不用了"},
    {"xia ban zhi hou yi qi chi fan",L"下班之后一起吃饭"},
    {"ni jin tian wan shang you shi jian ma",L"你今天晚上有时间吗"},
    {"zhe ge xiang mu jin du zen me yang",L"这个项目进度怎么样"},
    {"wo yi jing dao gong si le",L"我已经到公司了"},
    {"ni ming tian ji dian shang ban",L"你明天几点上班"},
    {"wo men xia wu jian mian ba",L"我们下午见面吧"},
    {"wo deng yi xia gei ni da dian hua",L"我等一下给你打电话"},
    {"ma fan ni zai que ren yi xia",L"麻烦你再确认一下"},
    {"ji de dai shang shou ji",L"记得带上手机"},
    {"wo ma shang jiu dao le",L"我马上就到了"},
    {"zhe ge ruan jian zen me shi yong",L"这个软件怎么使用"},
    {"qing ba wen jian fa gei wo",L"请把文件发给我"},
    {"wo yao qu bei jing gong zuo",L"我要去北京工作"},
    {"deng wo hui jia zai shuo",L"等我回家再说"},
    {"wo xian zai zheng zai kai hui",L"我现在正在开会"},
    {"ni zui jin zen me yang",L"你最近怎么样"},
    {"wo men jin tian xia wu kai hui",L"我们今天下午开会"},
    {"wo zheng zai shi yong shu ru fa",L"我正在使用输入法"},
    {"ni ke yi bang wo kan yi xia ma",L"你可以帮我看一下吗"},
    {"ming tian zao shang qi dian chu fa",L"明天早上七点出发"}
};
void require(bool ok,Code what) {
    if(!ok)throw std::runtime_error(std::string(what));
}
struct Check {
    const Lexicon& lex;
    Preferences prefs;
    Habits habits;
    unsigned verified=0;
    auto choices(Code key,bool edits=true) const {
        DecodeOptions options;
        options.typoCorrections=options.fuzzy=edits;
        return decode(lex,prefs,habits,key,L"",nullptr,options);
    }
    unsigned rank(Code key,Text expected,bool plain=false) {
        auto pool=choices(key);
        if(plain)require(!pool.empty() && !pool.front().corrected,key);
        for(unsigned i=0;i<pool.size() && i<5;++i) {
            auto& item=pool[i];
            if(item.used!=key.size() || item.text!=expected)continue;
            if(item.corrected && item.path && verified<12) {
                auto reading=candidateReading(lex,item,key);
                require(!reading.empty() && !item.exact && !item.record,"invalid repair metadata");
                std::array<uint32_t,8> ids{};
                require(!item.records(lex,ids),"repair became a learned phrase");
                for(auto& hit:choices(key,false))require(!hit.corrected,"correction switch ignored");
                ++verified;
            }
            return i+1;
        }
        return 0;
    }
};
}

int wmain(int argc,wchar_t** argv) try {
    if(argc!=2)return 2;
    Lexicon lex;require(lex.open(argv[1]),"open lexicon");
    Check check{lex,{},{}};
    for(auto sample:{Sample{"haodi",L"好滴"}, Sample{"woxianzbuyong",L"我现在不用"},
                     Sample{"xi'an",L"西安"},Sample{"xzhongguo",L"新中国"}})
        require(check.rank(sample.spelling,sample.text,true)==1,sample.spelling);
    constexpr Code neighbour="snvfrghjoklknmpowtdyibecux";
    constexpr Code tags[]{"full","initial","double","adjacent","missing","extra","swap"};
    unsigned top[7]{},page[7]{};
    for(auto& sample:phrases) {
        std::istringstream in{std::string(sample.spelling)};
        std::vector<std::string> sounds;
        std::string full;
        for(std::string part;in>>part;) {sounds.push_back(part);full+=part;}
        require(sounds.size()==sample.text.size(),"sample spelling");
        auto index=sounds.size()/2;
        std::string mixed;
        for(size_t i=0;i<sounds.size();++i)mixed+=i==index?sounds[i].substr(0,1):sounds[i];
        auto at=full.size()/2;
        while(at+1<full.size() && full[at]==full[at+1])++at;
        require(at+1<full.size(),"sample needs two different keys");
        const char adjacent=neighbour[full[at]-'a'];
        auto turn=full;
        std::swap(turn[at],turn[at+1]);
        const std::string keys[]{full,mixed,std::string(full).insert(at,1,full[at]),
            std::string(full).replace(at,1,1,adjacent),std::string(full).erase(at,1),
            std::string(full).insert(at,1,adjacent),turn};
        for(unsigned i=0;i<std::size(keys);++i) {
            auto n=check.rank(keys[i],sample.text,i==0);
            top[i]+=n==1;
            page[i]+=n!=0;
        }
    }
    for(unsigned i=0;i<std::size(tags);++i)
        std::cout<<tags[i]<<" top1="<<top[i]<<" top5="<<page[i]<<"/"<<std::size(phrases)<<"\n";
    // Retain meaningful coverage across both supported model generations.
    constexpr unsigned minimumTop[]{21,18,17,9,8,11,18};
    constexpr unsigned minimumPage[]{23,22,21,14,10,14,20};
    for(unsigned i=0;i<std::size(tags);++i)
        require(top[i]>=minimumTop[i] && page[i]>=minimumPage[i],tags[i]);
    require(check.verified>=8,"no verified repair paths");
    std::string edge;
    while(edge.size()<format::maxComposition)edge+="xiangmu";
    edge.resize(format::maxComposition);
    edge[edge.size()/2]='x';
    for(auto& hit:check.choices(edge))require(hit.used<=edge.size(),"invalid edge consumption");
    require(check.choices(edge+"a").empty(),"overlong input accepted");
    std::cout<<"PASS spelling, initial preservation, repair metadata and composition boundary\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"Spell failure "<<e.what()<<"\n";return 1;
}
