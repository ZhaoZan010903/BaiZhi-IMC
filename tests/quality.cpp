// Same public Session API for the baseline and the new release. Use an isolated
// custom phrase for each context fragment, so misspelling the prompt itself
// cannot affect the measured target. No expected output is added to the profile.
#include <baizhi/session.hpp>
#include "custom.hpp"
#include "modes.hpp"
#include "fixture.hpp"
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <sstream>

namespace {
using namespace baizhi;
namespace fs=std::filesystem;
using Text=std::wstring_view;
void require(bool test,const char* message) {if(!test) throw std::runtime_error(message);}
struct Case {
    std::string group,keys;
    std::vector<std::string> cues;
    std::wstring expected;
};
struct Score {int one{},three{},five{},n{},partial{};};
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
using fixture::type;
}
int wmain(int argc,wchar_t** argv) try {
    if(argc<3) return 2;
    fixture::Profile f;
    std::ifstream input(fs::path{argv[2]});
    std::wstring dictionary;
    std::vector<Case> cases;
    std::map<std::string,std::wstring> cues;
    std::map<std::string,Score> results,minimum;
    const auto mode=argc>3?std::wstring_view(argv[3]):std::wstring_view{};
    require(mode.empty() || mode==L"--verbose" || mode==L"--replay" || mode==L"--verify","unknown mode");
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
        if(s.starts_with("# min ")) {
            std::istringstream in(s.substr(6));
            std::string group;
            Score r;
            require(bool(in>>group>>r.n>>r.one>>r.three>>r.five) && r.n>=r.five && r.five>=r.three &&
                    r.three>=r.one && r.one>0 && minimum.emplace(group,r).second,"invalid score thresholds");
        }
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
    for(const auto& c:cases) require(!cues.contains(c.keys),"target aliases a context cue");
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
            // Replaying a long conversation can require many setup words.
            // Commit each setup code at once, while still typing the target
            // through the same key-by-key Session API as all other modes.
            if(mode==L"--replay") require(s.replaceSpelling(key),"setup input");
            else type(s,key);
            require(s.click(0)==cues.at(key),"cue did not commit");
            if(close) s.boundary();
        }
        type(s,c.keys);
        // Keep the original page for the report even after a click below.
        const auto items=s.view().items;
        auto it=std::find(items.begin(),items.end(),c.expected);
        auto rank=it==items.end()?0:1+int(it-items.begin());
        auto& score=results[c.group];
        if(mode==L"--replay" && rank) {
            // A short candidate may consume only a prefix. A display match
            // alone is insufficient for the one-selection measurement.
            if(s.click(rank-1)!=c.expected || s.composing()) {
                ++score.partial;
                rank=0;
            }
        }
        ++score.n;
        score.one+=rank==1;
        score.three+=rank>0 && rank<=3;
        score.five+=rank>0 && rank<=5;
        if(mode==L"--verbose" || mode==L"--replay") {
            std::cout<<c.group<<'\t'<<c.keys<<'\t'<<utf8(c.expected)<<'\t'<<rank;
            for(auto& item:items) std::cout<<'\t'<<utf8(item);
            std::cout<<'\n';
        }
    }
    for(auto& [group,r]:results) {
        std::cout<<group<<" n="<<r.n<<" top1="<<r.one<<" top3="<<r.three<<" top5="<<r.five;
        if(mode==L"--replay") std::cout<<" partial="<<r.partial;
        std::cout<<'\n';
    }
    if(mode==L"--verify") {
        require(results.size()==minimum.size(),"every group needs a regression threshold");
        for(auto& [group,m]:minimum) {
            auto r=results[group];
            if(r.n!=m.n || r.one<m.one || r.three<m.three || r.five<m.five)
                throw std::runtime_error("coverage regression in "+group);
        }
    }
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"Conversion report: "<<e.what()<<"\n";
    return 1;
}
