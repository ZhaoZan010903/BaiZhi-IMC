// Exercise actual Session commits with an isolated profile. The phrases
// below are synthetic, and are never added to a release dictionary.
#include <baizhi/session.hpp>
#include "fixture.hpp"
#include "personal.hpp"
#include "custom.hpp"
#include "lexicon.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace baizhi;
using Text=std::wstring_view;
using Code=std::string_view;
using fixture::type;
void check(bool ok,const char* what) {if(!ok) throw std::runtime_error(what);}
int rank(Session& s,Text word) {
    for(unsigned i=0;i<s.candidateCount();++i) if(s.candidateText(i)==word) return int(i)+1;
    return 0;
}
void pick(Session& s,Code keys,Text word) {
    type(s,keys);
    int n=rank(s,word);
    if(!n) {std::cerr<<"Missing input "<<keys<<'\n';throw std::runtime_error("missing choice");}
    s.highlight(n-1);
    check(s.click(s.view().selected)==word && !s.composing(),"unexpected commit boundary");
}
void expect(Session& s,Code keys,Text word) {
    type(s,keys);
    if(rank(s,word)!=1) {
        std::cerr<<"Unexpected first choice for "<<keys<<" (position "<<rank(s,word)<<")\n";
        throw std::runtime_error("contextual default");
    }
    s.reset();
}
void request(Session& s,bool send=false) {
    s.reset();pick(s,"qing",L"请");
    if(send) pick(s,"tongzhi",L"通知"); else pick(s,"lianxi",L"联系");
}
void shortCodes(Session& s,Modes& flags) {
    for(int i=0;i<30;++i) {s.reset();pick(s,"l",L"了");}
    s.reset();pick(s,"huanying",L"欢迎");pick(s,"l",L"来");
    s.reset();pick(s,"huanying",L"欢迎");expect(s,"l",L"了");
    for(int i=0;i<5;++i) {
        s.reset();pick(s,"huanying",L"欢迎");pick(s,"l",L"来");
        s.reset();pick(s,"chifan",L"吃饭");pick(s,"l",L"了");
        s.reset();pick(s,"bangongshi",L"办公室");pick(s,"l",L"里");
    }
    s.reset();expect(s,"l",L"了");expect(s,"lai",L"来");
    pick(s,"huanying",L"欢迎");expect(s,"l",L"来");
    pick(s,"chifan",L"吃饭");expect(s,"l",L"了");
    pick(s,"bangongshi",L"办公室");expect(s,"l",L"里");
    pick(s,"dajia",L"大家");pick(s,"huanying",L"欢迎");expect(s,"l",L"来");
    pick(s,"huanying",L"欢迎");
    check(s.pauseField(0),"park learning context");
    check(!s.resumeField(1),"do not cross editor slots");
    expect(s,"l",L"了");
    flags.set(Modes::Known,Modes::NoLearning);
    check(!s.resumeField(0),"private mode rejects a saved context");
    expect(s,"l",L"来");
    flags.set(Modes::Known,Modes::NoContext);
    s.reset();pick(s,"huanying",L"欢迎");expect(s,"l",L"了");
    flags.set(Modes::Known,0);
    // The corrected selection is meaningful only in the old prompt. The
    // raw spelling remains local, and backspace alone is never a rejection.
    s.reset();pick(s,"huanying",L"欢迎");pick(s,"l",L"来");s.passed(VK_BACK);
    s.reset();pick(s,"huanying",L"欢迎");expect(s,"l",L"来");
    pick(s,"huanying",L"欢迎");pick(s,"l",L"来");s.passed(VK_BACK);
    pick(s,"l",L"里");
    s.reset();pick(s,"huanying",L"欢迎");expect(s,"l",L"里");
    expect(s,"l",L"了");
    pick(s,"huanying",L"欢迎");type(s,"l");
    int slot=rank(s,L"来")-1;
    check(slot>=0 && slot<View::columns,"pin alternative");
    s.click(Session::pinCommand-slot);check(rank(s,L"来")==1,"pin above learned local choice");
    s.click(Session::unpinCommand);check(rank(s,L"里")==1,"unpin restores context");
    s.clearLearning(true);
    std::cout<<"PASS short code defaults, local exceptions, edit feedback and pinning\n";
}
void prompt(Session& s,bool car,bool turn) {
    s.reset();
    if(car)pick(s,"qiche",L"汽车");else pick(s,"gongzuo",L"工作");
    if(turn) {s.boundary();return;}
    // The last nine characters coincide, including every legacy suffix.
    pick(s,"qing",L"请");pick(s,"gaosu",L"告诉");pick(s,"wo",L"我");
    pick(s,"xianzai",L"现在");pick(s,"shiyong",L"使用");pick(s,"de",L"的");
}
void contexts(Session& s,Session& other) {
    for(bool turn:{false,true}) {
        for(unsigned epoch=0;epoch<4;++epoch) for(bool car:{true,false}) {
            prompt(s,car,turn);pick(s,"youxiang",car?L"油箱":L"邮箱");
        }
        for(auto code:{"youxiang","yx","youx"}) for(bool car:{true,false}) {
            prompt(other,car,turn);expect(other,code,car?L"油箱":L"邮箱");
        }
        s.clearLearning(true);
    }
    std::cout<<"PASS current and previous sentence preferences across 12 full, mixed and abbreviated inputs\n";
}
void train(Session& s) {
    request(s);pick(s,"zhang",L"张");pick(s,"wei",L"薇");
    request(s,true);pick(s,"zhao",L"赵");pick(s,"zi",L"梓");pick(s,"xuan",L"轩");
    s.reset();pick(s,"jintian",L"今天");pick(s,"taolun",L"讨论");
    pick(s,"xinghe",L"星河");pick(s,"xiangmu",L"项目");
    s.reset();pick(s,"jintian",L"今天");s.key(VK_OEM_COMMA,false);
    pick(s,"baizhi",L"白纸");pick(s,"chanpin",L"产品");
    s.reset();
}
uint64_t signature(const std::wstring& stem) {
    uint64_t value=1469598103934665603ull;
    std::array<unsigned char,4096> bytes{};
    for(auto suffix:{L"",L".intelligence",L".adaptive",L".links",L".habits"}) {
        std::ifstream stream(std::filesystem::path(stem+suffix),std::ios::binary);
        check(bool(stream),"isolated profile");
        while(stream.read(reinterpret_cast<char*>(bytes.data()),bytes.size()) || stream.gcount())
            for(std::streamsize i=0;i<stream.gcount();++i) value=(value^bytes[i])*1099511628211ull;
        check(stream.eof(),"isolated profile read");
    }
    return value;
}
void pieces(Session& s,Session& other,Modes& flags,const std::wstring& stem) {
    struct Group {Text word;std::array<Code,5> keys;};
    constexpr Group examples[]{
        {L"张薇",{"zw","zhangw","zwei","zhangwei","zhang'wei"}},
        {L"赵梓轩",{"zzx","zhaozx","zzixuan","zhaozixuan","zhao'zi'xuan"}},
        {L"星河项目",{"xhxm","xinghxm","xhexm","xinghexiangmu","xing'he'xiang'mu"}},
        {L"白纸产品",{"bzcp","baizcp","bzhicp","baizhichanpin","bai'zhi'chan'pin"}}
    };
    auto absent=[&](Session& session,Code key,Text word) {
        session.reset();type(session,key);check(!rank(session,word),"personal phrase leaked");session.reset();
    };
    train(s);
    absent(other,"zw",L"张薇");absent(other,"zzx",L"赵梓轩");absent(other,"xhxm",L"星河项目");
    train(s);train(s);
    for(auto& group:examples) for(auto key:group.keys) {
        other.reset();type(other,key);
        auto n=rank(other,group.word);
        if(n!=1 && n!=2) {std::cerr<<"Missing learned form "<<key<<": "<<n<<'\n';throw std::runtime_error("learned spelling");}
        if(group.word.size()<4)check(n==2,"inferred names cannot displace first");
    }
    absent(other,"zhangwu",L"张薇");
    absent(other,"zhang",L"张薇");
    absent(other,"zz",L"赵梓轩");
    absent(other,"jtbzcp",L"今天白纸产品");
    for(unsigned mask:{Modes::NoLearning,Modes::NoAdaptive,Modes::NoNames,Modes::NoShortcuts,Modes::NoContext}) {
        flags.set(Modes::Known,mask);
        absent(other,"zw",L"张薇");absent(other,"zzx",L"赵梓轩");
        if(mask!=Modes::NoNames)absent(other,"xhxm",L"星河项目");
    }
    flags.set(Modes::Known,Modes::NoLearning);
    check(Personal::bytes==27263040 && std::filesystem::file_size(stem+L".intelligence")==Personal::bytes,
          "unchanged v1 learning layout");
    auto baseline=signature(stem);
    train(s);
    pick(s,"l",L"了");s.passed(VK_BACK);pick(s,"l",L"来");s.reset();
    check(signature(stem)==baseline,"learning paused must preserve all personal files");
    flags.set(Modes::Known,0);
    s.reset();type(s,"z");flags.set(Modes::NoLearning,Modes::NoLearning);s.refreshModes();
    flags.set(Modes::NoLearning,0);type(s,"w");check(!rank(s,L"张薇"),"privacy sticks through active composition");
    s.reset();type(s,"zw");check(rank(s,L"张薇")==2,"resume private profile");
    s.click(Session::forgetCommand-1);
    for(auto code:examples[0].keys) absent(other,code,L"张薇");
    absent(other,"lianxizw",L"联系张薇");
    s.reset();type(s,"zzx");check(rank(s,L"赵梓轩")==2,"forget only selected phrase");
    s.reset();type(s,"bzcp");check(rank(s,L"白纸产品")==2,"learned term");
    s.click(Session::forgetCommand-1);
    absent(other,"bzcp",L"白纸产品");
    s.clearLearning(false);
    absent(other,"zzx",L"赵梓轩");absent(other,"xhxm",L"星河项目");
    std::cout<<"PASS 20 split phrase spellings, cue boundaries, isolated profiles, privacy, forgetting and reset\n";
}

// Evaluation only. Replay deliberately confirmed choices, then transfer to
// previously untyped initials and mixed codes. These are not blind scores.
void replay(const std::wstring& path,const std::wstring& cases) {
    struct Example {
        std::array<std::string,3> spelling;
        std::string code;
        std::wstring cue,word;
    };
    auto wide=[](Code text) {
        std::wstring value(text.size(),0);
        auto n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),value.data(),int(value.size()));
        check(n>0,"UTF-8 input");value.resize(n);return value;
    };
    fixture::Profile scope;
    Lexicon lex;check(lex.open(path),"replay dictionary");
    std::ifstream input{std::filesystem::path(cases)};
    std::wstring list;
    std::vector<Example> examples;
    for(std::string line;std::getline(input,line);) {
        if(line.empty() || line.front()=='#')continue;
        Code rest=line;
        auto read=[&] {
            auto pos=rest.find('\t');check(pos!=Code::npos,"four columns required");
            auto part=rest.substr(0,pos);rest.remove_prefix(pos+1);return part;
        };
        read();
        Example x;
        auto cue=wide(read());
        if(cue.back()==L'.')cue.pop_back();
        if(cue.size()>18)cue.erase(0,cue.size()-18);
        std::erase_if(cue,[](wchar_t ch) {return ch<0x3400 || ch>0x9fff;});
        x.cue=cue+L"我想确认一下这里说的是";
        unsigned serial=unsigned(examples.size());
        x.code="zzks";
        for(int i=0;i<3;++i) {x.code+=char('a'+serial%26);serial/=26;}
        check(!serial,"too many examples");
        x.spelling[0]=read();x.word=wide(rest);
        lex.visit(format::Full,x.spelling[0],[&](Hit hit) {
            if(hit.text!=x.word) return true;
            for(int i=0;i<hit.count;++i) {
                auto syllable=lex.syllable(hit.ids[i]);
                x.spelling[1]+=syllable[0];
                if(i) x.spelling[2]+=syllable[0];else x.spelling[2]+=syllable;
            }
            return false;
        });
        check(!x.spelling[1].empty(),"missing dictionary pronunciation");
        list+=wide(x.code)+L"\t"+x.cue+L"\n";
        examples.push_back(std::move(x));
    }
    check(!examples.empty() && !input.bad(),"replay samples");
    std::wstring error;
    check(UserLexicon::save(scope.stem,list,error),"private test cues");
    Session s;check(s.open(path,scope.stem),"replay profile");
    auto begin=[&](const Example& x) {
        s.reset();type(s,x.code);check(s.click(0)==x.cue,"cue commit");
    };
    auto evaluate=[&](Code label) {
        std::array<unsigned,6> hits{};
        for(unsigned i=0;i<3;++i) for(auto& x:examples) {
            begin(x);type(s,x.spelling[i]);
            int r=rank(s,x.word);
            hits[i]+=r==1;
            hits[i+3]+=r>0 && r<=3;
        }
        std::cout<<label<<" n="<<examples.size()<<" full/initial/mixed top1="
                 <<hits[0]<<"/"<<hits[1]<<"/"<<hits[2]<<" top3="
                 <<hits[3]<<"/"<<hits[4]<<"/"<<hits[5]<<'\n';
        return hits;
    };
    auto cold=evaluate("cold");
    for(unsigned n=0;n<3;++n) for(auto& x:examples) {
        begin(x);pick(s,x.spelling[0],x.word);
    }
    auto warm=evaluate("three confirmations");
    for(unsigned i=0;i<3;++i)
        check(warm[i]>cold[i] && warm[i+3]>=cold[i+3],"learned spelling transfer");
    s.clearLearning(true);
    check(evaluate("reset")==cold,"cold start restored");
}
}

int wmain(int argc,wchar_t** argv) try {
    if(argc<2 || argc>3) return 2;
    fixture::Profile sandbox;
    Session session,peer;
    Modes flags;flags.open(sandbox.stem);flags.set(Modes::Known,0);
    check(session.open(argv[1],sandbox.stem) && peer.open(argv[1],sandbox.stem),"isolated sessions");
    shortCodes(session,flags);
    contexts(session,peer);
    pieces(session,peer,flags,sandbox.stem);
    if(argc==3)replay(argv[1],argv[2]);
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"Personalization: "<<e.what()<<'\n';
    return 1;
}
