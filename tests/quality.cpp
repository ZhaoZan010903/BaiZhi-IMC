// Same public Session API for the baseline and the new release. Use an isolated
// custom phrase for each context fragment, so misspelling the prompt itself
// cannot affect the measured target. No expected output is added to the profile.
#include <baizhi/session.hpp>
#include "custom.hpp"
#include "modes.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

namespace {
using namespace baizhi;
namespace fs=std::filesystem;
using Text=std::wstring_view;
void require(bool test,const char* message) {if(!test) throw std::runtime_error(message);}
struct Fixture {
    fs::path path=fs::temp_directory_path()/(L"baizhi-eval-"+std::to_wstring(GetCurrentProcessId())+
                                             L"-"+std::to_wstring(GetTickCount64()));
    std::wstring stem=(path/L"sample").wstring();
    Fixture() {require(fs::create_directory(path),"isolated profile");}
    ~Fixture() {
        std::error_code ec;
        for(auto& f:fs::directory_iterator(path,ec)) if(f.path().stem()==L"sample") fs::remove(f.path(),ec);
        fs::remove(path,ec);
    }
};
struct Case {
    std::string group,keys;
    std::vector<std::string> cues;
    std::wstring expected;
};
struct Score {int one{},three{},five{},n{};};
std::string utf8(Text text) {
    std::string output(text.size()*4,0);
    if(text.empty()) return {};
    int n=WideCharToMultiByte(CP_UTF8,0,text.data(),int(text.size()),output.data(),int(output.size()),nullptr,nullptr);
    require(n>0,"UTF-16 conversion");output.resize(n);
    return output;
}
std::wstring wide(std::string_view text) {
    std::wstring output(text.size(),0);
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),output.data(),int(output.size()));
    require(n>0,"UTF-8 conversion");output.resize(n);
    return output;
}
std::string take(std::string_view& line,char separator) {
    auto p=line.find(separator);
    std::string part(line.substr(0,p));
    line=p==line.npos?std::string_view{}:line.substr(p+1);
    return part;
}
void type(Session& session,std::string_view code) {
    for(auto ch:code) session.key(ch=='\''?VK_OEM_7:ch-'a'+'A',false);
}
}
int wmain(int argc,wchar_t** argv) try {
    if(argc<3) return 2;
    Fixture f;
    std::ifstream input(fs::path{argv[2]});
    std::wstring dictionary;
    std::vector<Case> cases;
    std::map<std::string,std::wstring> cues;
    std::map<std::string,Score> results;
    auto cue=[&](std::string word) {
        unsigned i=unsigned(cues.size());
        std::string key="zzctx";
        for(int j=0;j<3;++j) {key+=char('a'+i%26);i/=26;}
        require(!i,"too many cues");
        auto value=wide(word);
        cues.emplace(key,value);
        dictionary+=wide(key)+L"\t"+value+L"\n";
        return key;
    };
    for(std::string s;std::getline(input,s);) {
        if(s.empty() || s[0]=='#') continue;
        std::string_view line=s;
        Case c;
        c.group=take(line,'\t');
        std::string context=take(line,'\t');
        c.keys=take(line,'\t');c.expected=wide(line);
        require(!c.keys.empty() && c.keys.find_first_not_of("abcdefghijklmnopqrstuvwxyz'")==c.keys.npos &&
                c.expected.find(L'\t')==c.expected.npos,"invalid row");
        std::string_view rest=context;
        while(!rest.empty()) {
            auto part=take(rest,'|');
            const bool close=part.ends_with('.');
            if(close) part.pop_back();
            c.cues.push_back(cue(part)+(close?".":""));
        }
        cases.push_back(std::move(c));
    }
    require(!input.bad() && !cases.empty(),"missing evaluation input");
    std::wstring error;
    require(UserLexicon::save(f.stem,dictionary,error),"custom cue preparation");
    Modes flags;
    flags.open(f.stem);
    flags.set(Modes::Known,Modes::NoLearning);
    Session s;
    require(s.open(argv[1],f.stem),"dictionary");
    for(auto& c:cases) {
        s.reset();
        for(auto key:c.cues) {
            const bool close=key.ends_with('.');
            if(close) key.pop_back();
            type(s,key);
            require(s.click(0)==cues.at(key),"cue did not commit");
            if(close) s.boundary();
        }
        type(s,c.keys);
        const auto& items=s.view().items;
        auto it=std::find(items.begin(),items.end(),c.expected);
        auto rank=it==items.end()?0:1+int(it-items.begin());
        auto& score=results[c.group];
        ++score.n;
        score.one+=rank==1;
        score.three+=rank>0 && rank<=3;
        score.five+=rank>0 && rank<=5;
        if(argc>3) {
            std::cout<<c.group<<'\t'<<c.keys<<'\t'<<utf8(c.expected)<<'\t'<<rank;
            for(auto& item:items) std::cout<<'\t'<<utf8(item);
            std::cout<<'\n';
        }
    }
    for(auto& [group,r]:results)
        std::cout<<group<<" n="<<r.n<<" top1="<<r.one<<" top3="<<r.three<<" top5="<<r.five<<'\n';
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"Conversion report: "<<e.what()<<"\n";
    return 1;
}
