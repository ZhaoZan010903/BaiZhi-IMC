#pragma once
#include "corpus.hpp"
#include "forecast_table.hpp"

namespace baizhi::forecast {
inline void import(const char* path,Table& table) {
    using corpus::require;
    std::ifstream in(path,std::ios::binary);
    auto read=[&](auto& value) {
        require(bool(in.read(reinterpret_cast<char*>(&value),sizeof value)),"truncated forecast data");
    };
    read(table.info);
    require(table.info.valid(),"incompatible forecast parameters");
    uint32_t count=0;
    for(unsigned i=1;i<=table.info.terms;++i) {
        auto& term=table.terms[i];
        read(term.tag);read(term.size);read(term.length);read(term.salience);read(term.edges);
        require(term.size>=2 && term.size<=width && term.length>=3 && term.length<=letters &&
                term.count()<=fanout,"bad forecast entry");
        in.read(reinterpret_cast<char*>(term.value),2*term.size);
        in.read(term.reading,term.length);
        require(in && token(term.text())==term.tag && table.insert(Id(i)),"invalid forecast index");
        for(auto c:term.text()) require(c>=0x3400 && c<=0x9fff,"bad forecast character");
        const auto code=term.code();
        require(code.front()!='\'' && code.back()!='\'' && code.find("''")==code.npos &&
                code.find_first_not_of("abcdefghijklmnopqrstuvwxyz'")==code.npos &&
                std::count(code.begin(),code.end(),'\'')+1==term.size,"bad forecast syllables");
        for(unsigned j=0;j<term.count();++j) {
            auto& e=table.links[i][j];
            read(e);
            require(e.target && e.target<=table.info.terms && e.target!=i && (e.nearScore || e.turnScore),
                    "bad forecast edge");
            ++count;
        }
    }
    require(count==table.info.edges && in.peek()==EOF && !in.bad(),"forecast size mismatch");
}
}
