#include <baizhi/session.hpp>
#include "adaptive.hpp"
#include "modes.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace baizhi;
namespace fs=std::filesystem;

void check(bool ok,const char* label) {
    if (!ok) throw std::runtime_error(label);
}
struct Scratch {
    fs::path dir=fs::temp_directory_path()/(L"BaiZhi-Adaptive-"+std::to_wstring(GetCurrentProcessId())+
                                            L"-"+std::to_wstring(GetTickCount64()));
    std::wstring path=(dir/L"test").wstring();
    Scratch() {check(fs::create_directory(dir),"create isolated profile");}
    ~Scratch() {
        std::error_code ec;
        for (auto suffix:{L"",L".habits",L".links",L".intelligence",L".adaptive",L".modes"}) fs::remove(path+suffix,ec);
        fs::remove(dir,ec);
    }
    std::string weights() const {
        std::ifstream f(fs::path(path+L".adaptive"),std::ios::binary);
        std::string data(65536,0);
        check(f.read(data.data(),data.size()) && f.peek()==EOF,"fixed 64 KiB weights");
        return data;
    }
};
void type(Session& s,std::string_view keys) {
    for (auto ch:keys) s.key(ch=='\''?VK_OEM_7:ch-'a'+'A',false);
}
bool first(Session& s,std::wstring_view text) {
    const auto& items=s.view().items;
    return !items.empty() && items.front()==text;
}
void commit(Session& s,std::string_view keys,std::wstring_view word) {
    type(s,keys);
    for (;;) {
        const auto& v=s.view();
        auto it=std::find(v.items.begin(),v.items.end(),word);
        if (it!=v.items.end()) {
            check(s.click(int(it-v.items.begin()))==word && !s.composing(),"commit only selected word");
            check(s.view().items.empty() && !s.wants(VK_TAB,false),"no post-commit prompt");
            return;
        }
        check(v.hasNext,"missing expected candidate");
        s.click(-2);
    }
}
void contextual(const std::wstring& path) {
    Session s;
    check(s.open(path,L":disabled:"),"readonly session");
    struct Example {const char* keys;const wchar_t* head;const char* raw;const wchar_t* tail;};
    for (auto e:std::initializer_list<Example>{
            {"yi",L"意","wai",L"外"},{"yi",L"意","wa",L"外"},{"yi",L"意","w",L"外"},
            {"yi",L"意","shi",L"识"},{"shi",L"世","jie",L"界"},
            {"you",L"邮","xiang",L"箱"},{"zhao",L"照","xiang",L"相"},{"xue",L"学","xiao",L"校"},
            {"ji",L"计","suanji",L"算机"},{"ji",L"计","sj",L"算机"},{"bing",L"冰","qilin",L"淇淋"},
            {"zhonghua",L"中华","rmghg",L"人民共和国"}}) {
        s.reset();commit(s,e.keys,e.head);type(s,e.raw);
        check(first(s,e.tail) && s.key(VK_SPACE,false)==e.tail,e.raw);
    }
    s.reset();commit(s,"yi",L"意");type(s,"wsi");
    check(first(s,L"外") && s.view().reading==L"wai" && s.view().strikeLength==1 &&
          s.view().insertLength==1 && s.view().preedit==L"wsi","short context-only correction");
    check(s.key(VK_RETURN,false)==L"wsi","literal correction preserved");
    type(s,"wsi");check(!first(s,L"外"),"short correction needs context");
    s.reset();commit(s,"you",L"邮");type(s,"xiamg");
    check(first(s,L"箱") && s.view().reading==L"xiang" && s.view().strikeLength==1,"recover deeper homophone");
    s.key(VK_BACK,false);check(s.view().preedit==L"xiam","backspace edits actual letters");
    s.reset();commit(s,"shi",L"世");s.passed(VK_LEFT);type(s,"jie");
    check(first(s,L"接"),"cursor movement breaks context");
    s.reset();commit(s,"shi",L"世");s.key(VK_OEM_PERIOD,false);type(s,"jie");
    check(first(s,L"接"),"punctuation breaks context");
    s.reset();commit(s,"yi",L"意");type(s,"xi'an");
    check(first(s,L"西安") && s.view().reading==L"xi'an","explicit boundaries win");
}
void profile(const std::wstring& path) {
    Scratch tmp;
    Modes panel;
    panel.open(tmp.path);
    {
        Session s;
        check(s.open(path,tmp.path),"new profile");
        auto blank=tmp.weights();
        type(s,"yi");s.key(VK_NEXT,false);s.key(VK_ESCAPE,false);
        type(s,"shouduao");s.key(VK_RETURN,false);
        type(s,"nihoa");check(s.key(VK_SPACE,false)==L"你好","automatic typo recovery");
        check(tmp.weights()==blank,"automatic correction cannot train itself");
        s.reset();
        type(s,"sj");s.click(1);
        check(tmp.weights()==blank,"no training on browse, Esc, literal or clock");
        s.reset();type(s,"hf");check(first(s,L"回复"),"initial abbreviation");
        s.reset();commit(s,"huifu",L"恢复");
        s.reset();type(s,"hf");check(first(s,L"恢复"),"cross-spelling reordering");
        panel.set(Modes::Known,Modes::NoAdaptive);
        s.reset();type(s,"hf");check(first(s,L"回复"),"cross-spelling ranking needs model");
        panel.set(Modes::Known,0);
        s.reset();commit(s,"wai",L"歪");
        check(tmp.weights()!=blank,"deliberate correction writes model");
    }
    Session s;
    check(s.open(path,tmp.path),"reload profile");
    type(s,"wai");check(first(s,L"歪"),"learned default survives restart");
    s.reset();commit(s,"yi",L"意");type(s,"wai");
    check(first(s,L"外"),"compound overrides unrelated personal first");
    auto before=tmp.weights();
    panel.set(Modes::NoLearning,Modes::NoLearning);
    s.key(VK_SPACE,false);
    s.reset();type(s,"wai");check(first(s,L"外"),"pause all personal ranking");
    s.click(1);
    check(tmp.weights()==before,"no writes when paused mid-composition");
    panel.set(Modes::Known,Modes::NoAdaptive);s.reset();type(s,"wai");
    check(first(s,L"歪"),"old habits still active");
    s.key(VK_SPACE,false);check(tmp.weights()==before,"model can pause independently");
    panel.set(Modes::Known,Modes::NoContext);s.reset();commit(s,"yi",L"意");type(s,"wai");
    check(first(s,L"歪"),"context off retains global personal first");
    panel.set(Modes::Known,Modes::NoCorrection);s.reset();commit(s,"yi",L"意");type(s,"wsi");
    check(!first(s,L"外"),"context respects typo switch");
    panel.set(Modes::Known,0);s.reset();type(s,"nihao");
    s.click(Session::schemeCommand-1);
    check(s.view().scheme==0 && s.view().preferredScheme==1 && s.key(VK_SPACE,false)==L"你好",
          "menu preserves in-flight composition");
    commit(s,"ui",L"世");type(s,"jp");
    check(first(s,L"界"),"double pinyin context");
    panel.set(Modes::Known,0);
    check(fs::file_size(tmp.path)+fs::file_size(tmp.path+L".habits")+fs::file_size(tmp.path+L".links")+
          fs::file_size(tmp.path+L".adaptive")==108*1024,"combined learning file budget");

    using namespace std::chrono;
    std::vector<double> times;
    for (int i=0;i<=200;++i) {
        s.reset();commit(s,"yi",L"意");
        for (auto key:std::string_view("wai")) {
            auto start=steady_clock::now();
            s.key(key-'a'+'A',false);
            if (i) times.push_back(duration<double,std::micro>(steady_clock::now()-start).count());
        }
        check(first(s,L"外"),"stable repeated ranking");
    }
    std::sort(times.begin(),times.end());
    std::cout<<"context + personal weights: "<<times.size()<<" keys, us p50="<<times[times.size()/2]
             <<" p95="<<times[times.size()*95/100]<<'\n';
}
void protection(const std::wstring& path) {
    Scratch tmp;
    Modes panel;
    panel.open(tmp.path);
    panel.set(Modes::Known,Modes::Eager);
    // Simulate an old profile with a strong habit for a completion, a
    // neighbour and the dropped initial, both globally and after 今天.
    Preferences prefs;
    Habits habits;
    prefs.open(tmp.path);habits.open(tmp.path);
    for (auto word:{L"奥迪",L"高低",L"好点"}) for(int i=0;i<20;++i) {
        prefs.learn("haodi",word,true);
        habits.selected("haodi",word,L"今天",true);
    }
    Session s;
    check(s.open(path,tmp.path),"open biased profile");
    for (auto flags:{unsigned(Modes::Eager),0u,unsigned(Modes::NoCorrection),unsigned(Modes::NoFuzzy),
                     unsigned(Modes::NoContext),unsigned(Modes::NoLearning)}) {
        panel.set(Modes::Known,flags);s.reset();
        commit(s,"jintian",L"今天");type(s,"haodi");
        check(first(s,L"好滴") && s.view().reading==L"hao'di" && s.view().markedReading.empty(),
              "exact word withstands learned edits and context");
        check(s.key(VK_SPACE,false)==L"好滴","exact word commit");
    }
    panel.set(Modes::Known,0);s.reset();
    commit(s,"haodi",L"好低");
    s.reset();type(s,"haodi");
    check(first(s,L"好低") && s.view().reading==L"hao'di","learn a true homophone");
    s.key(VK_SPACE,false);
    auto before=tmp.weights();
    s.passed(VK_BACK);s.passed(VK_BACK);
    check(before==tmp.weights(),"erasure without confirmation never trains");
    commit(s,"haodi",L"好滴");
    s.reset();type(s,"haodi");
    check(first(s,L"好滴"),"confirmed multi-character replacement");
}
void contrast(const std::wstring& path) {
    Scratch tmp;
    struct Case {const char* code;const wchar_t* topic;const wchar_t* choice;};
    constexpr Case examples[]={{"xitong",L"系统",L"恢复"},{"xiaoxi",L"消息",L"回复"}};
    auto prepare=[](Session& s,const Case& item) {
        s.reset();
        commit(s,item.code,item.topic);
        commit(s,"xuyao",L"需要");
    };
    {
        Session s;check(s.open(path,tmp.path),"train personal context");
        for (auto& item:examples) {
            prepare(s,item);
            commit(s,"huifu",item.choice);
        }
    }
    Session s;check(s.open(path,tmp.path),"reopen personal context");
    for (auto& item:examples) for (auto code:{"hf","huifu"}) {
        prepare(s,item);type(s,code);
        check(first(s,item.choice),"longer context beats recent two-character preference");
    }
}
void model(const std::wstring& path) {
    Scratch tmp;
    Lexicon lex;
    AdaptiveRanker rank,peer;
    check(lex.open(path) && rank.open(tmp.path) && peer.open(tmp.path),"shared model");
    Candidate a{L"世界",6,0},b{L"师姐",6,0};
    const unsigned day=4088;
    auto score=[&](std::wstring_view previous,const Candidate& c,unsigned days=0) {
        return peer.score(lex,0,previous,"shijie",c,(day+days)&4095);
    };
    rank.learn(lex,0,L"我的大学","shijie",b,a,day);
    auto gain=score(L"我的大学",b);
    check(gain>score(L"你的大学",b) && score(L"你的大学",b)>score({},b),"long and short context backoff");
    check(score(L"我的大学",a)<0 && gain>0,"pairwise positive and negative learning");
    Candidate shortB{b.text,2,0};
    check(peer.score(lex,0,L"我的大学","sj",shortB,day)==gain,"transfer between full and abbreviated");
    check(!peer.score(lex,1,L"我的大学","sj",shortB,day),"scheme isolation");
    check(score(L"我的大学",b,16)==gain/2 && score(L"我的大学",b,80)==0,"clock wrap, decay and expiry");
    for (int n=0;n<100;++n) rank.learn(lex,0,L"我的大学","shijie",b,a,day);
    check(score(L"我的大学",b)<=15.11f && score(L"我的大学",a)>=-15.11f,"bounded influence");
    rank.clear();check(score(L"我的大学",b)==0,"shared reset");
    auto nihao=decode(lex,Preferences{},Habits{},"nihao",{}).at(0);
    auto shoudao=decode(lex,Preferences{},Habits{},"shoudao",{}).at(0);
    nihao.corrected=shoudao.corrected=true;
    rank.learn(lex,0,{},"nihoa",nihao,nihao,day);
    check(peer.score(lex,0,{},"shoudoa",shoudao,day)>0 &&
          !peer.score(lex,0,{},"shouduo",shoudao,day),"same transposition transfers across words");
    for (unsigned i=0;i<50000;++i) {
        b.text=std::to_wstring(i);
        rank.learn(lex,0,L"测试","shijie",b,a,day);
    }
    check(tmp.weights().size()==65536,"no growth under eviction");
}
}
int wmain(int argc,wchar_t** argv) try {
    if (argc!=2) return 2;
    contextual(argv[1]);profile(argv[1]);protection(argv[1]);contrast(argv[1]);model(argv[1]);
    std::cout<<"PASS cross-commit words, typos, controls, ranking, decay and legacy 108 KiB budget\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr<<"FAIL adaptive: "<<error.what()<<'\n';
    return 1;
}
