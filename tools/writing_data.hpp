#pragma once
// Only the offline tools read source text. Normal builds consume compact
// aggregate parameters and never download new training material.
#include "corpus.hpp"
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <vector>
#include <limits>
#include <cstdint>
namespace writing_data {
using namespace corpus;
namespace fs=std::filesystem;
using Text=std::wstring_view;
struct Source {
    std::string stem;
    unsigned weight,rate;
};
inline unsigned number(Code s) {
    unsigned result=0;
    auto [p,e]=std::from_chars(s.data(),s.data()+s.size(),result);
    require(e==std::errc{} && p==s.data()+s.size(),"expected unsigned integer");
    return result;
}
inline std::vector<Source> sources(const char* conf) {
    std::vector<Source> result;
    lines(conf,[&](Code line) {
        auto name=take(line,'\t');
        unsigned weight=number(take(line,'\t')),rate=number(line);
        require(name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_")==name.npos &&
                weight && weight<=64 && rate<=100,"bad source weight");
        result.push_back({std::string(name),weight,rate});
    });
    require(!result.empty(),"missing sources");
    return result;
}
template<class F>
void sentences(const fs::path& root,const Source& src,F consume,bool heldout=false) {
    auto path=root/(heldout?"heldout":"train")/(src.stem+".txt");
    // Keep the additional snapshots separate from the frozen base corpus.
    // Do not use the new 500-sentence test for diagnostics while fitting.
    if(src.stem=="extension" || src.stem=="chat" || src.stem=="commerce" || src.stem=="instruct") {
        if(heldout) return;
        path=root/src.stem/"train.txt";
    }
    if(heldout && !fs::exists(path)) return;
    size_t n=0,chars=0;
    const auto file=path.string();
    lines(file.c_str(),[&](Code line){
        require(line.size()<=65536,"excessive line length");
        std::wstring text(line.size(),0);
        int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,line.data(),int(line.size()),
                                       text.data(),int(text.size()));
        require(length>0,"invalid source text");
        text.resize(length);
        text.erase(std::remove(text.begin(),text.end(),L' '),text.end());
        for(auto c:text) require(c>=0x3400 && c<=0x9fff,"unfiltered source text");
        if(text.size()>=2) {consume(Text(text));++n;chars+=text.size();}
    });
    if(!heldout) {
        require(chars>0,"empty source");
        std::cout<<src.stem<<" rows="<<n<<" characters="<<chars<<std::endl;
    }
}
template<class F>
void words(const fs::path& root,F consume) {
    auto file=(root/"dictionaries"/"words.tsv").string();
    lines(file.c_str(),[&](Code line){
        auto word=han(take(line,'\t'));
        unsigned frequency=number(take(line,'\t'));
        require(frequency && !line.empty(),"missing dictionary frequency or source");
        consume(Text(word),frequency,line);
    });
}
struct Generator {
    uint32_t state=0x4c616e67u;
    uint32_t operator()() {
        state^=state<<13;state^=state>>17;state^=state<<5;return state;
    }
    unsigned pick(unsigned n) {return unsigned((uint64_t((*this)())*n)>>32);}
    template<class T> void shuffle(std::vector<T>& v) {
        for(size_t i=v.size();i>1;--i) std::swap(v[i-1],v[pick(unsigned(i))]);
    }
};
}
