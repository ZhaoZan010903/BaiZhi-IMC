// Literal keys through the public Session interface. No dictionary mutations
// or training examples are loaded from the evaluation cases.
#include <baizhi/session.hpp>
#include "fixture.hpp"
#include "modes.hpp"
#include <iostream>
#include <sstream>
#include <vector>

namespace {
using namespace baizhi;
using fixture::type;
using Text=std::wstring_view;
void require(bool ok,const char* why) {if(!ok) throw std::runtime_error(why);}
int rank(const Session& s,Text target) {
    for(unsigned i=0;i<s.candidateCount();++i) if(s.candidateText(i)==target) return int(i)+1;
    return 0;
}
void pick(Session& s,std::string_view key,Text target) {
    type(s,key);
    int r=rank(s,target);
    require(r && s.highlight(r-1) && s.click((r-1)%5)==target,"pick");
}
struct Phrase {const char* reading;const wchar_t* word;};
constexpr Phrase examples[]={
    {"wo xian zai bu yong",L"我现在不用"},{"xiang mu chan pin",L"项目产品"},
    {"xiang mu jin du",L"项目进度"},{"chan pin xu qiu",L"产品需求"},
    {"hui yi ji yao",L"会议纪要"},{"bie wang le guan chuang hu",L"别忘了关窗户"},
    {"bai zhi shu ru fa",L"白纸输入法"},{"ni zai gan ma",L"你在干嘛"},
    {"wo ma shang jiu dao",L"我马上就到"},{"xia ban le ma",L"下班了吗"},
    {"fei shu wen dang",L"飞书文档"},{"ce shi ban ben",L"测试版本"},
    {"wo xian zai you kong",L"我现在有空"},{"wo xian zai mei kong",L"我现在没空"},
    {"wo xian zai bu qu",L"我现在不去"},{"wo xian zai ke yi",L"我现在可以"},
    {"deng yi xia zai shuo",L"等一下再说"},{"hui yi ji lu",L"会议记录"},
    {"chan pin jing li",L"产品经理"},{"xiang mu jing li",L"项目经理"}
};
void combinations(Session& s) {
    unsigned cases=0,first=0,page=0,any=0;
    for(auto [pronunciation,word]:examples) {
        std::istringstream in(pronunciation);
        std::vector<std::string> parts;
        for(std::string sound;in>>sound;) parts.push_back(sound);
        require(parts.size()==Text(word).size(),"fixture reading");
        unsigned wins=0;
        for(unsigned mask=0;mask<(1u<<parts.size());++mask) {
            std::string raw;
            for(size_t i=0;i<parts.size();++i) raw+=parts[i].substr(0,(mask>>i)&1u?1:std::string::npos);
            s.reset();
            type(s,raw);
            int n=rank(s,word);
            ++cases;wins+=n==1;first+=n==1;page+=n>0 && n<=5;any+=n>0;
            require(s.key(VK_RETURN,false)==std::wstring(raw.begin(),raw.end()),"literal Enter");
        }
        if(Text(word)==L"我现在不用") require(wins==32,"mixed spelling confidence");
    }
    std::cout<<"Mixed paths: "<<cases<<" variants, top1="<<first<<" top5="<<page<<" recalled="<<any<<"\n";
    require(cases==496 && first>=450 && page>=480 && any>=488,"variant regression");
}
void behavior(Session& s) {
    s.reset();type(s,"woxianzbuyon");
    require(rank(s,L"我现在不用")==1,"unfinished last syllable");
    type(s,"g");
    require(rank(s,L"我现在不用")==1 && rank(s,L"我先不用")==2 &&
            s.view().reading==L"wo'xian'z'bu'yong" && s.view().markedReading.empty(),"preserve a middle initial");
    s.key(VK_BACK,false);
    require(rank(s,L"我现在不用")==1,"no last-key reversal");
    for(auto [code,word]:{Phrase{"xmcp",L"项目产品"},Phrase{"xmjd",L"项目进度"},
        Phrase{"cpgn",L"产品功能"},Phrase{"cpxq",L"产品需求"},Phrase{"wxzby",L"我现在不用"},
        Phrase{"woxianbuyong",L"我先不用"},Phrase{"haodi",L"好滴"}}) {
        s.reset();type(s,code);require(rank(s,word)==1,code);
    }
    s.reset();pick(s,"huiyi",L"会议");
    for(char c:std::string_view("jiyao")) {
        s.key(c-'a'+'A',false);
        auto n=rank(s,L"纪要");
        require(n>0 && n<=2,"continuation disappeared while typing");
    }
    s.reset();pick(s,"huiyi",L"会议");type(s,"jy");
    require(rank(s,L"纪要")==1,"commit boundary");
    for(auto [key,word]:{Phrase{"chenyiming",L"陈一鸣"},Phrase{"zhaozihan",L"赵子涵"},
                       Phrase{"xusiyuan",L"徐思远"},Phrase{"zhouyuchen",L"周雨辰"}}) {
        s.reset();type(s,key);s.click(Session::nameCommand);
        auto n=rank(s,word);require(n>0 && n<=5,key);
    }
    s.reset();type(s,"biewangleguaanchuanghu");
    require(rank(s,L"别忘了关窗户")>0,"local duplicate correction");
}
void transfer(const wchar_t* dict) {
    fixture::Profile profile;
    Modes flags;flags.open(profile.stem);
    Session s;require(s.open(dict,profile.stem),"learning profile");
    // Both phrases must really be composed. Neither example is a shortcut.
    s.reset();type(s,"fswd");int before=rank(s,L"飞书文档");
    require(before!=1,"test needs an ambiguous abbreviation");
    for(int n=0;n<3;++n) {
        s.reset();pick(s,"feishuwendang",L"飞书文档");
    }
    Session peer;require(peer.open(dict,profile.stem),"second session");
    for(auto code:{"fswd","fshuwd","fswendang"}) {
        peer.reset();type(peer,code);auto n=rank(peer,L"飞书文档");
        require(n>0 && n<=2,"assembled word transfer");
    }
    flags.set(Modes::Known,Modes::NoLearning);
    peer.reset();type(peer,"fswd");require(rank(peer,L"飞书文档")==before,"private profile isolation");
    flags.set(Modes::Known,0);s.clearLearning(true);
    peer.reset();type(peer,"fswd");require(rank(peer,L"飞书文档")==before,"clear cross-spelling learning");
}
}
int wmain(int argc,wchar_t** argv) try {
    if(argc!=2) return 2;
    fixture::Profile f;
    Modes flags;flags.open(f.stem);flags.set(Modes::Known,Modes::NoLearning);
    Session s;require(s.open(argv[1],f.stem),"open");
    combinations(s);behavior(s);
    flags.set(Modes::Known,Modes::NoLearning|Modes::NoCorrection);
    s.reset();type(s,"woxianzbuyong");
    require(rank(s,L"我现在不用")==1 && !rank(s,L"我先不用"),"correction switch");
    // Exercise the normal interactive path with both learning and
    // correction enabled, without inheriting the previous test's flags.
    {
        fixture::Profile clean;
        Session ordinary;require(ordinary.open(argv[1],clean.stem),"default settings");
        behavior(ordinary);
    }
    transfer(argv[1]);
    std::cout<<"PASS composition, repairs, names, context, learning transfer and reset\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"Composition: "<<e.what()<<'\n';return 1;
}
