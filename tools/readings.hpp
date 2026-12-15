#pragma once
#include "corpus.hpp"
#include <map>
#include <set>

namespace corpus {
using Checks=std::map<wchar_t,std::set<std::string,std::less<>>>;
inline Checks readings(const char* path) {
    // Share the permitted single-character readings, independently of word frequencies.
    Checks keys;
    lines(path,[&](Code s) {
        auto spelling=take(s,'\t');
        if(spelling.find(' ')!=Code::npos) return;
        auto text=take(s,'\t');
        if(text.size()!=3) return;
        wchar_t unit{};
        if(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),3,&unit,1)==1)
            keys[unit].emplace(spelling);
    });
    return keys;
}

} // namespace corpus
