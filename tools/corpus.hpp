#pragma once
#include "format.hpp"
#include <windows.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

// Shared validation for the vocabulary compiler and text models.
namespace corpus {
using Code=std::string_view;
inline void require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
inline std::wstring utf16(Code s) {
    std::wstring out(s.size(),0);
    auto n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),out.data(),int(out.size()));
    require(n>0 && n<=int(baizhi::format::maxWord),"invalid UTF-8 or text length");
    out.resize(n);
    return out;
}
inline std::wstring han(Code s) {
    auto out=utf16(s);
    for(auto c:out) require(c>=0x3400 && c<=0x9fff,"expected Chinese text");
    return out;
}
template<class F> void lines(const char* path,F f) {
    std::ifstream input(path);
    require(bool(input),"cannot open input");
    unsigned row=0;
    try {
        for(std::string line;std::getline(input,line);) {
            ++row;
            if(!line.empty() && (line[0]!='#' || line.starts_with("#@"))) f(Code(line));
        }
    } catch(...) { std::cerr<<path<<" line "<<row<<": "; throw; }
    require(!input.bad(),"incomplete input");
}
inline Code take(Code& s,char sep) {
    auto p=s.find(sep);
    auto part=s.substr(0,p);
    s=p==Code::npos ? Code{} : s.substr(p+1);
    require(!part.empty(),"empty field");
    return part;
}
} // namespace corpus
