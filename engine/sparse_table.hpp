#pragma once
#include "forecast_table.hpp"

namespace baizhi::sparse {
using forecast::Text;
constexpr uint32_t magic=0x31535a42u;
constexpr unsigned maxGroups=24576,maxTerms=98304,maxRows=3670016,maxRivals=32;
constexpr unsigned span=5;
constexpr uint32_t suffixSeed=0xb1c84629u,cueSeed=0xbe59617bu;
inline uint32_t spelling(std::string_view raw,unsigned length) {
    auto h=forecast::extend(0x5e2f13b1u,length);
    for(unsigned char c:raw) {
        if(c>='a' && c<='z') h=forecast::extend(h,c);
        else if(c!=' ' && c!='\'') return 0;
    }
    return h;
}
constexpr uint32_t cue(uint32_t a,uint32_t b) {
    return forecast::extend(forecast::extend(cueSeed,a),b)|1u;
}
constexpr uint32_t suffix(uint32_t h){return h&~1u;}
struct Header {
    uint32_t signature,groups,terms,rows;
    bool valid() const {
        return signature==magic && groups && groups<=maxGroups && terms>=2*groups &&
               terms<=maxTerms && rows && rows<=maxRows;
    }
};
// Rows belong to exactly one reading + output length. A word id never
// addresses memory outside that reading, even with a damaged mapped file.
struct Group {uint32_t key,base,first,count,words;};
struct Term {uint32_t tag,observations;};
struct Row {
    uint32_t key;
    uint16_t support;
    uint8_t winner,share;
};
static_assert(sizeof(Group)==20 && sizeof(Term)==8 && sizeof(Row)==8);
struct Table {
    Header info;
    Group groups[maxGroups];
    Term terms[maxTerms];
    Row rows[maxRows];
    const Group* lookup(uint32_t key) const {
        if(!key || !info.valid()) return nullptr;
        auto end=groups+info.groups;
        auto g=std::lower_bound(groups,end,key,[](const Group& a,uint32_t h){return a.key<h;});
        if(g==end || g->key!=key || g->words<2 || g->words>maxRivals ||
           g->base>info.terms || g->words>info.terms-g->base ||
           g->first>info.rows || g->count>info.rows-g->first) return nullptr;
        return g;
    }
    // Called only with a group validated by lookup().
    const Row* evidence(const Group& g,uint32_t key) const {
        auto begin=rows+g.first,end=begin+g.count;
        auto r=std::lower_bound(begin,end,key,[](const Row& a,uint32_t k){return a.key<k;});
        return r!=end && r->key==key && r->winner<g.words && r->support && r->share?r:nullptr;
    }
};
} // namespace baizhi::sparse
