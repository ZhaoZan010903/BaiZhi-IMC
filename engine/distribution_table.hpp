#pragma once
#include "forecast_table.hpp"

namespace baizhi::distribution {
using Id=uint16_t;
constexpr uint32_t magic=0x31445342u;
constexpr unsigned limit=65536,capacity=59500*72,slotCount=1u<<18;
struct Header {
    uint32_t signature,terms,links;
    bool valid() const {
        return signature==magic && terms>1 && terms<=limit && links>0 &&
               links<=capacity && links<=(terms-1)*72;
    }
};
struct Term {uint32_t key,start,freq;uint16_t degree;uint8_t length,weight;};
struct Edge {Id to;uint8_t confidence,direct;};
static_assert(sizeof(Term)==16 && sizeof(Edge)==4 && sizeof(Header)==12);
struct Model {
    Header header;
    Id slots[slotCount];
    Term terms[limit];
    Edge links[capacity];
    bool insert(Id id) {
        const auto& t=terms[id];
        for(unsigned i=0;i<48;++i) {
            auto& s=slots[(t.key+i)&(slotCount-1)];
            if(!s) {s=id;return true;}
            if(terms[s].key==t.key && terms[s].length==t.length) return false;
        }
        return false;
    }
    Id find(uint32_t key,unsigned length) const {
        for(unsigned i=0;i<48;++i) {
            const auto id=slots[(key+i)&(slotCount-1)];
            if(!id || id>=header.terms) break;
            if(terms[id].key==key && terms[id].length==length) return id;
        }
        return 0;
    }
};
static_assert(sizeof(Model)==12+slotCount*2+limit*16+capacity*4);
} // namespace baizhi::distribution
