#include <baizhi/session.hpp>
#include "intelligence.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <numeric>

namespace {
using namespace baizhi;
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;
void check(bool value,const char* what) {
    if(!value) throw std::runtime_error(what);
}
struct Profile {
    fs::path dir=fs::temp_directory_path()/(L"BaiZhi-AI-"+std::to_wstring(GetCurrentProcessId())+L"-"+
                                            std::to_wstring(GetTickCount64()));
    std::wstring file=(dir/L"probe").wstring();
    Modes panel;
    Profile() {check(fs::create_directory(dir),"create isolated folder");panel.open(file);}
};
struct Cleanup {
    fs::path dir;
    ~Cleanup() {
        if(dir.empty()) return;
        std::error_code ec;
        for(auto suffix:{L"",L".links",L".adaptive",L".habits",L".modes",L".intelligence"})
            fs::remove((dir/L"probe").wstring()+suffix,ec);
        fs::remove(dir,ec);
    }
};
void type(Session& s,std::string_view code) {
    for(char c:code) s.key(c-'a'+'A',false);
}
int at(Session& s,std::wstring_view word) {
    auto& v=s.view();
    auto it=std::find(v.items.begin(),v.items.end(),word);
    return it==v.items.end()?-1:int(it-v.items.begin());
}
void pick(Session& s,std::string_view code,std::wstring_view word) {
    type(s,code);
    for(;;) {
        int i=at(s,word);
        if(i>=0) {check(s.click(i)==word,"chosen word");return;}
        if(!s.view().hasNext) {std::cerr<<"Missing "<<code<<'\n';throw std::runtime_error("missing candidate");}
        s.click(-2);
    }
}
void period(Session& s) {check(s.key(VK_OEM_PERIOD,false)==L"。","sentence boundary");}

void mathCheck() {
    BzGru g{};
    for(int k=0;k<3;++k) for(int i=0;i<BZ_D;++i) for(int j=0;j<BZ_W;++j)
        g.w[k][i][j]=bz_value(language::gates[k][i][j]);
    // Compare the exact deployed embeddings and recurrent steps with the
    // reference training kernel, including punctuation and changing states.
    float ref[BZ_D]{},fast[BZ_D]{};
    constexpr std::wstring_view sequence=L"明天开会。请提前准备材料。收到了，谢谢。白纸输入法";
    auto baseline=[&](wchar_t c) {
        float input[BZ_D];
        auto& embedding=language::inputs[bz_symbol(c)];
        for(int i=0;i<BZ_D;++i) input[i]=bz_value(embedding[i]);
        BzFrame frame;
        bz_forward(&g,input,ref,&frame);
        std::copy_n(frame.h,BZ_D,ref);
    };
    for (auto c:sequence) {
        baseline(c);
        language::advance(fast,c);
        for(int i=0;i<BZ_D;++i) check(std::abs(ref[i]-fast[i])<1.e-5f,"inference matches training");
    }
    auto time=[&](auto step) {
        auto start=Clock::now();
        for(int n=0;n<400;++n) for(auto c:sequence) step(c);
        return std::chrono::duration<double,std::nano>(Clock::now()-start).count()/(400*sequence.size());
    };
    auto original=time(baseline);
    auto optimized=time([&](wchar_t c){language::advance(fast,c);});
    for (int i=0;i<BZ_D;++i) check(std::abs(ref[i]-fast[i])<1.e-4f,"long recurrent state parity");
    std::cout<<"GRU ns/symbol reference="<<original<<" inference="<<optimized<<"\n";
    BzFrame f{};
    float prev[BZ_D],x[BZ_D],derivative[BZ_D]={};
    for(int i=0;i<BZ_D;i++) {prev[i]=.01f*i;x[i]=.03f*(i-10);}
    derivative[4]=1;
    bz_forward(&g,x,prev,&f);
    bz_backward(&g,&f,x,derivative,0);
    for(int i:{0,4,8,27}) {
        auto saved=prev[i];prev[i]=saved+.001f;
        bz_forward(&g,x,prev,&f);float plus=f.h[4];
        prev[i]=saved-.001f;
        bz_forward(&g,x,prev,&f);prev[i]=saved;
        check(std::abs((plus-f.h[4])/.002f-derivative[i])<.0002f,"finite difference through all GRU gates");
    }
    check(bz_quant(999)==127 && bz_quant(-999)==-127,"saturation");
    int16_t learned[BZ_D]={};
    bz_adapt(learned,prev,.8f);
    check(bz_personal(learned,prev)>.1f,"positive output gradient");
    bz_adapt(learned,prev,-.8f);
    check(std::abs(bz_personal(learned,prev))<.001f,"negative feedback");
}
void shortCode(const std::wstring& lex,Profile& p) {
    Session s;
    check(s.open(lex,p.file),"short code profile");
    type(s,"l");check(at(s,L"来")==0 && at(s,L"了")==1,"cold l, useful second candidate");
    check(s.click(1)==L"了","explicit l");
    s.reset();type(s,"l");check(at(s,L"了")==0,"l habit");
    s.reset();type(s,"lai");check(at(s,L"来")==0,"full lai not hijacked");
    s.reset();pick(s,"chu",L"出");type(s,"l");check(at(s,L"了")==0,"protect explicit habit after chu");
    s.reset();type(s,"l");int slot=at(s,L"来");check(slot>=0,"alternative");
    s.click(Session::pinCommand-slot);check(at(s,L"来")==0,"pin");
    s.reset();type(s,"l");check(at(s,L"来")==0,"durable pin");
    s.click(Session::unpinCommand);check(at(s,L"了")==0,"unpin restores learning");
    s.click(Session::suppressCommand);check(at(s,L"了")==-1,"hidden");
    s.clearLearning(true);
    type(s,"l");check(at(s,L"来")==0 && at(s,L"了")==1,"full reset");
    s.click(1);
    Session other;check(other.open(lex,p.file),"reopen");
    type(other,"l");check(at(other,L"了")==0,"cross-session personal l");
    p.panel.set(Modes::Known,Modes::NoLearning);
    other.reset();type(other,"l");check(at(other,L"来")==0,"no personal data");
    p.panel.set(Modes::Known,0);
    other.clearLearning(true);
    for(int i=0;i<90;++i) {other.reset();pick(other,"l",L"来");}
    other.passed(VK_BACK);
    pick(other,"l",L"了");
    for(int i=0;i<3;++i) {other.reset();pick(other,"l",L"了");}
    other.reset();type(other,"l");check(at(other,L"了")==0,"recent corrections displace a long running default");
    other.clearLearning(true);
}
void languages(const std::wstring& lex,Profile& p) {
    Session s;check(s.open(lex,p.file),"languages");
    type(s,"gith");check(at(s,L"GitHub")==1 && s.key(VK_RETURN,false)==L"gith","English prefix and literal");
    type(s,"gith");s.click(Session::pinCommand-1);check(at(s,L"GitHub")==0,"pin partial English");
    s.click(Session::unpinCommand);s.reset();
    pick(s,"github",L"GitHub");s.reset();
    pick(s,"githubcangku",L"GitHub 仓库");s.reset();
    type(s,"git");check(at(s,L"GitHub")==1 && at(s,L"GitLab")==2,"overlapping Latin keys");
    s.reset();type(s,"w");check(at(s,L"Windows")==-1,"single key not polluted");
    s.reset();type(s,"zhangwei");s.click(Session::nameCommand);
    check(s.view().names && at(s,L"张伟")==0 && at(s,L"张薇")>=0,"surname variations");
    check(s.click(at(s,L"张薇"))==L"张薇" && !s.view().names,"one shot name");
    s.reset();type(s,"zw");check(at(s,L"张薇")==1,"personal name initials");
    s.reset();type(s,"ouyangming");s.click(Session::nameCommand);
    check(at(s,L"欧阳明")==0,"compound surname");
    s.reset();type(s,"shanwei");s.click(Session::nameCommand);
    check(at(s,L"单伟")==0,"surname-specific reading");
    s.reset();type(s,"zs");check(at(s,L"只是")==0,"avoid ambiguous name");
    p.panel.set(Modes::Known,Modes::NoNames|Modes::NoEnglish);
    s.reset();type(s,"gith");check(at(s,L"GitHub")==-1,"no English");
    s.reset();type(s,"zw");check(at(s,L"张薇")==-1,"no automatic name");
    p.panel.set(Modes::Known,Modes::AutoSpace);
    s.reset();pick(s,"wo",L"我");type(s,"github");
    check(s.click(at(s,L"GitHub"))==L" GitHub","optional mixed spaces");
    p.panel.set(Modes::Known,0);
    s.clearLearning(true);
}
void conversation(const std::wstring& lex,Profile& p) {
    Session s;check(s.open(lex,p.file),"dialogue");
    auto meeting=[&] {s.reset();pick(s,"kaihui",L"开会");period(s);};
    type(s,"jd");auto first=s.view().items[0];s.reset();
    meeting();check(s.view().items.empty(),"no spontaneous popup");
    type(s,"jd");check(s.view().items[0]==first && at(s,L"记得准时参加")==1,"protected position");
    check(s.click(1)==L"记得准时参加","whole sentence acceptance");
    p.panel.set(Modes::Known,Modes::Cautious);
    meeting();type(s,"jd");check(at(s,L"记得准时参加")==2,"conservative slot");
    p.panel.set(Modes::Known,Modes::Eager);
    meeting();type(s,"jd");check(at(s,L"记得准时参加")==0,"aggressive slot");
    for (auto prefix:{"jidezs","jdzhunshi","jidezhunscj"}) {
        meeting();type(s,prefix);
        check(at(s,L"记得准时参加")>=0,"mixed initial and full reply");
    }
    meeting();type(s,"jidezx");
    check(at(s,L"记得准时参加")==-1,"incompatible mixed prefix");
    s.reset();pick(s,"haodi",L"好滴");period(s);type(s,"shoudl");
    check(at(s,L"收到啦")>=0,"new colloquial reply");
    meeting();type(s,"jide");
    check(at(s,L"记得")==0 && at(s,L"记得准时参加")>0,"full pinyin protects first even in eager mode");
    p.panel.set(Modes::Known,Modes::Continuous);
    meeting();check(s.view().continuation && !s.view().items.empty() && !s.wants(VK_SPACE,false) &&
                    !s.wants(VK_TAB,false),"optional continuation does not consume space or tab");
    check(!s.click(0).empty(),"click continuation");
    p.panel.set(Modes::Known,Modes::NoDialogue);
    meeting();type(s,"jd");check(at(s,L"记得准时参加")==-1,"dialogue off");
    p.panel.set(Modes::Known,0);
    meeting();s.passed(VK_LEFT);type(s,"jd");check(at(s,L"记得准时参加")==-1,"caret breaks topic");
    meeting();type(s,"xyz");check(at(s,L"记得准时参加")==-1,"irrelevant prefix");
    for (int i=0;i<3;++i) {
        s.reset();pick(s,"pingguo",L"苹果");period(s);
        pick(s,"mingtian",L"明天");pick(s,"chufa",L"出发");
    }
    Session peer;check(peer.open(lex,p.file),"reopen cross sentence");
    pick(peer,"pingguo",L"苹果");period(peer);type(peer,"mt");
    check(at(peer,L"明天出发")==1,"novel learned phrase from two independent commits");
    peer.reset();type(peer,"mtcf");check(at(peer,L"明天出发")>=0,"personal abbreviation");
    peer.reset();pick(peer,"pingguo",L"苹果");period(peer);type(peer,"mingtcf");check(at(peer,L"明天出发")>=0,"mixed personal reply");
    peer.clearLearning(true);
    peer.reset();pick(peer,"pingguo",L"苹果");period(peer);type(peer,"mt");
    check(at(peer,L"明天出发")==-1,"forget learned dialogue");
    for (int i=0;i<3;++i) {
        peer.reset();pick(peer,"pingguo",L"苹果");period(peer);
        pick(peer,"mingtian",L"明天");type(peer,"nihoa");
        check(peer.key(VK_SPACE,false)==L"你好","implicit typo acceptance");
        pick(peer,"chufa",L"出发");
    }
    peer.reset();pick(peer,"pingguo",L"苹果");period(peer);type(peer,"mt");
    check(at(peer,L"明天出发")==-1,"cannot learn across a skipped correction");
}
void heldOut(const std::wstring& path,Profile& p) {
    struct Word {const char* code;const wchar_t* text;};
    struct Pair {Word a,b,c,d;};
    constexpr Pair cases[]{
        {{"pingguo",L"苹果"},{"diannao",L"电脑"},{"zhunbei",L"准备"},{"ceshi",L"测试"}},
        {{"xitong",L"系统"},{"gengxin",L"更新"},{"mingtian",L"明天"},{"fabu",L"发布"}},
        {{"shanghai",L"上海"},{"gongsi",L"公司"},{"kaishi",L"开始"},{"kaifa",L"开发"}},
        {{"beijing",L"北京"},{"daxue",L"大学"},{"mingtian",L"明天"},{"kaixue",L"开学"}},
        {{"gongzuo",L"工作"},{"anpai",L"安排"},{"zhunbei",L"准备"},{"kaihui",L"开会"}},
        {{"ruanjian",L"软件"},{"kaifa",L"开发"},{"kaishi",L"开始"},{"ceshi",L"测试"}}
    };
    Session s;check(s.open(path,p.file),"holdout");
    auto commit=[&](Word w){pick(s,w.code,w.text);};
    auto prompt=[&](const Pair& q,bool test) {
        s.reset();
        if(test) pick(s,"guanyu",L"关于");else pick(s,"kan",L"看");
        commit(q.a);commit(q.b);period(s);
    };
    std::vector<std::wstring> baseline;
    auto evaluate=[&](bool cold) {
        size_t hits=0,i=0;
        for(auto& q:cases) {
            prompt(q,true);
            type(s,std::string_view(q.c.code,1));
            auto answer=std::wstring(q.c.text)+q.d.text;
            int position=at(s,answer);
            if(position>=0 && position<=2) ++hits;
            auto top=s.view().items.at(0);
            if(cold) baseline.push_back(top);else check(top==baseline[i],"first position on held-out prompts");
            ++i;
        }
        return hits;
    };
    auto cold=evaluate(true);
    for(int epoch=0;epoch<3;++epoch) for(auto& q:cases) {
        prompt(q,false);commit(q.c);commit(q.d);
    }
    auto warm=evaluate(false);
    std::cout<<"Synthetic held-out prefix, same last four characters: cold top3="<<cold<<"/6, personalized top3="<<warm<<"/6\n";
    check(warm==std::size(cases) && warm>cold,"repeated continuations transfer to related prompts");
    std::vector<double> times;
    for(int i=0;i<80;i++) for(auto& q:cases) {
        prompt(q,true);
        for(char key:std::string_view(q.c.code)) {
            auto start=Clock::now();
            s.key(key-'a'+'A',false);
            times.push_back(std::chrono::duration<double,std::micro>(Clock::now()-start).count());
        }
    }
    std::sort(times.begin(),times.end());
    std::cout<<"GRU + personal history, "<<times.size()<<" warm keys, us p50="<<times[times.size()/2]
             <<" p95="<<times[times.size()*95/100]<<" p99="<<times[times.size()*99/100]<<"\n";
    s.clearLearning(true);
}
void adapter(const std::wstring& path,Profile& p) {
    Lexicon lex;check(lex.open(path),"open for neural tests");
    Intelligence ai;check(ai.memory.open(p.file),"memory");
    ai.reset();
    Candidate today{L"今天",7,18},week{L"下周",1,18},fallback{L"下",1,17},noon{L"下午",1,16};
    ai.learn(lex,Modes::NoLearning,0,"jintian",today,today,false,false);
    for (int i=0;i<3;++i) {
        std::vector<Candidate> tied{week,fallback,noon};
        ai.rank(lex,Modes::NoLearning,0,"x",tied);
        check(tied[0].text==week.text && tied[1].text==noon.text && tied[1].suggested,
              "second character breaks tie without advancing committed state");
    }
    std::vector<Candidate> disabled{week,fallback,noon};
    ai.rank(lex,Modes::NoNeural,0,"x",disabled);
    check(disabled[1].text==fallback.text,"disable second-character lookahead");
    Candidate topic{L"设计方案",4,18},first{L"想",5,20},other{L"像",5,19},target{L"项",5,18};
    auto prepare=[&] {ai.reset();ai.learn(lex,0,0,"sjfa",topic,topic,false,false);ai.boundary(0);};
    for(int i=0;i<5;i++) {
        prepare();ai.learn(lex,0,0,"xiang",target,first,true,false);
    }
    prepare();std::vector<Candidate> v{first,other,target};
    ai.rank(lex,0,0,"xiang",v);
    check(v[0].text==first.text && v[1].text==target.text && v[1].suggested,"learned neural output only");
    v={first,other,target};ai.rank(lex,Modes::NoNeural,0,"xiang",v);
    check(v[1].text==other.text,"neural ablation");
    check(ai.expire(Clock::now()+std::chrono::seconds(91)),"timeout");
    v={first,other,target};ai.rank(lex,0,0,"xiang",v);check(!v[1].suggested,"expired context");
    check(language::sensitive(L"123456") && language::sensitive(L"mail@example.org"),"sensitive exclusions");
    float h[BZ_D]{};h[0]=1.f;
    for(unsigned i=0;i<1000000;i++) ai.memory.train(0x80000000u+i,h,.05f);
    auto bytes=fs::file_size(p.file+L".intelligence");
    auto total=bytes+108*1024+sizeof(language::gates)+sizeof(language::inputs)+sizeof(language::targets);
    check(bytes==Personal::bytes && total<128000000,"bounded after 1M updates");
    auto bad=p.file+L".broken";
    {
        std::ofstream f(fs::path(bad+L".intelligence"),std::ios::binary);f<<"wrong format";
    }
    {
        Personal corrupted;
        check(!corrupted.open(bad),"reject malformed personal file");
        check(fs::file_size(bad+L".intelligence")==12,"never expand a broken file in place");
    }
    fs::remove(bad+L".intelligence");
    std::cout<<"1M adapter updates, fixed file "<<bytes<<" B, tensors + learning "<<total<<" B\n";
}
}
int wmain(int argc,wchar_t** argv) try {
    if(argc!=2) return 2;
    mathCheck();
    Cleanup cleanup;
    Profile p;cleanup.dir=p.dir;
    shortCode(argv[1],p);
    languages(argv[1],p);
    conversation(argv[1],p);
    heldOut(argv[1],p);
    adapter(argv[1],p);
    std::cout<<"PASS neural gradients, l, pinning, names, English, protected slots, personal cross-sentence predictions and resets\n";
    return 0;
} catch(const std::exception& ex) {
    std::cerr<<"FAIL intelligence: "<<ex.what()<<'\n';return 1;
}
