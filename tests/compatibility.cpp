// Build this file twice against the public APIs of both releases. The
// command line must identify a newly created, isolated directory.
#include <baizhi/session.hpp>
#include "custom.hpp"
#include "modes.hpp"
#include "fixture.hpp"
#include <iostream>

namespace {
using namespace baizhi;
namespace fs=std::filesystem;
using fixture::type;
void check(bool ok,const char* what) {if(!ok) throw std::runtime_error(what);}
int find(const Session& s,std::wstring_view text) {
    for(int i=0;i<int(s.view().items.size());++i) if(s.view().items[i]==text) return i;
    return -1;
}
void pick(Session& s,std::string_view code,std::wstring_view text) {
    type(s,code);
    int slot=find(s,text);
    if(slot<0) std::cerr<<"missing choice for "<<code<<'\n';
    check(slot>=0 && s.click(slot)==text,"commit");
}
void prompt(Session& s) {
    s.reset();pick(s,"pingguo",L"苹果");s.boundary();
}
}
int wmain(int argc,wchar_t** argv) try {
    if(argc!=4) return 2;
    auto root=fs::canonical(argv[2]);
    bool seed=std::wstring_view(argv[3])==L"--seed";
    check(seed || std::wstring_view(argv[3])==L"--verify","test mode");
    check(root.filename().wstring().starts_with(L"baizhi-compat-") &&
          (seed?fs::is_empty(root):!fs::exists(root/L"BaiZhi-IMC")),"expected a fresh test fixture");
    check(SetEnvironmentVariableW(L"LOCALAPPDATA",root.c_str())!=0,"test root");
    Modes m;
    m.open({});
    const auto words=L"qing he ce shi\t晴禾测试词\n";
    if(seed) {
        m.set(Modes::Known,Modes::HideBar);
        std::wstring error;
        check(UserLexicon::save({},words,error),"save v1 custom dictionary");
    }
    Session s;
    check(s.open(argv[1]),"dictionary and profile");
    if(seed) {
        type(s,"youxiang");
        auto slot=find(s,L"油箱");
        check(slot>=0,"manual rule");
        s.click(Session::pinCommand-slot);
        s.reset();pick(s,"l",L"了");
        for(unsigned i=0;i<3;++i) {
            prompt(s);pick(s,"mingtian",L"明天");pick(s,"chufa",L"出发");
        }
    }
    UserLexicon dictionary;
    dictionary.open();
    check(dictionary.source()==words && !s.statusBarVisible(),"custom source and settings");
    s.reset();type(s,"qhcs");check(s.candidateText(0)==L"晴禾测试词","custom initials");
    s.reset();type(s,"l");check(s.candidateText(0)==L"了","shortcut");
    s.reset();type(s,"youxiang");check(s.candidateText(0)==L"油箱","pinned candidate");
    prompt(s);type(s,"mt");
    check(find(s,L"明天出发")==1,"personal link and dictionary offsets");
    if(!seed) {
        s.clearLearning(true);
        prompt(s);type(s,"mt");
        check(find(s,L"明天出发")==-1,"cleared migrated memory");
    }
    std::cout<<(seed?"PASS baseline fixture":"PASS profile transfer")
             <<" (settings, old user dictionary, shortcuts, pinning and cross-sentence memory)\n";
    return 0;
} catch(const std::exception& ex) {
    std::cerr<<"Profile comparison: "<<ex.what()<<'\n';return 1;
}
