#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

namespace baizhi::forecast {
using Text=std::wstring_view;
using Id=uint16_t;
constexpr unsigned capacity=500;
constexpr unsigned vocabularySize=32768,fanout=40,slots=vocabularySize*4,probes=24;
constexpr unsigned width=8,letters=width*7;
constexpr uint32_t seed=0x82e943bdu;
constexpr uint32_t symbol(wchar_t c) {
    uint32_t x=uint16_t(c)*0x9e3779b9u;
    return (x^(x>>16))*0x85ebca6bu;
}
constexpr uint32_t extend(uint32_t x,uint32_t y) {return (x^y)*16777619u;}
inline uint32_t token(Text text) {
    uint32_t h=seed;
    for(auto c:text) h=extend(h,symbol(c));
    return h;
}
// Shared by the offline estimator and the two clients. A link predicts a
// *later* term. Local continuations and next-turn associations have separate
// confidence estimates and are never applied across a hard context reset.
struct Link {Id target;uint8_t nearScore,turnScore;};
struct Term {
    uint32_t tag;
    uint8_t size,length,salience,edges;
    wchar_t value[width];
    char reading[letters];
    Text text() const {return {value,std::min<unsigned>(size,width)};}
    std::string_view code() const {return {reading,std::min<unsigned>(length,letters)};}
    bool reply() const {return (edges&128u)!=0;}
    unsigned count() const {return edges&127u;}
};
struct Header {
    static constexpr uint32_t signature=0x31465a42u;
    uint32_t magic,terms,edges,dialogs,turns,lines;
    bool valid() const {
        return magic==signature && terms>0 && terms<vocabularySize && edges>0 && edges<=terms*fanout &&
               dialogs && turns>=dialogs && lines;
    }
};
struct Table {
    Header info;
    Id index[slots];
    Term terms[vocabularySize];
    Link links[vocabularySize][fanout];
    bool insert(Id id) {
        uint32_t h=terms[id].tag;
        for(unsigned j=0;j<probes;++j) {
            auto& p=index[(h+j)&(slots-1)];
            if(!p) {p=id;return true;}
            if(terms[p].tag==h) return false;
        }
        return false;
    }
    Id find(uint32_t h) const {
        for(unsigned j=0;j<probes;++j) {
            const auto id=index[(h+j)&(slots-1)];
            if(!id || id>info.terms || id>=vocabularySize) break;
            if(terms[id].tag==h) return id;
        }
        return 0;
    }
    Id lookup(Text text) const {
        if(text.size()<2 || text.size()>width) return 0;
        const auto id=find(token(text));
        return id && terms[id].text()==text?id:0;
    }
    // Index both the complete word and its shorter components. The caller
    // supplies a single segment or checks boundaries in the callback.
    template<class Symbol,class Emit>
    void scan(unsigned count,Symbol get,Emit emit) const {
        for(unsigned i=0;i+1<count;++i) {
            auto h=extend(seed,get(i));
            for(unsigned end=i+1;end<count && end<i+width;++end) {
                h=extend(h,get(end));
                if(auto id=find(h)) emit(id,i,end+1);
            }
        }
    }
};
static_assert(sizeof(Link)==4 && sizeof(Term)==80);
static_assert(sizeof(Table)==24+2*slots+vocabularySize*(sizeof(Term)+fanout*sizeof(Link)));
} // namespace baizhi::forecast
