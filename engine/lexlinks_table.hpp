#pragma once
#include "forecast_table.hpp"
#include <algorithm>
#include <cstdint>
#include <string_view>

namespace baizhi::lexlinks {
// Directional associations from a two- or three-character cue to a
// dictionary word. No prompt, reply text or user string is stored here.
constexpr uint32_t signature=0x314B5A42u, maxRows=49152, maxLinks=786432, buckets=131072;
// On disk the first four bytes spell BZK1.
struct Header {
    uint32_t magic{},rows{},links{},version{};
    bool valid() const {
        return magic==signature && version==1 && rows && rows<=maxRows &&
               links && links<=maxLinks && links<=rows*64;
    }
};
struct Row {uint32_t tag,start;uint16_t count,reserved;};
struct Edge {uint32_t target;uint8_t adjacent,nearby,distant,support;};
struct Table {
    Header info;
    uint16_t slots[buckets]{};
    Row terms[maxRows+1]{};
    Edge edges[maxLinks]{};
    bool insert(unsigned i) {
        auto hash=terms[i].tag;
        for(unsigned j=0;j<40;++j) {
            auto& pos=slots[(hash+j)&(buckets-1)];
            if(!pos){pos=uint16_t(i);return true;}
            if(terms[pos].tag==hash)return false;
        }
        return false;
    }
    unsigned find(uint32_t tag) const {
        for(unsigned j=0;j<40;++j) {
            unsigned id=slots[(tag+j)&(buckets-1)];
            if(!id || id>info.rows || id>maxRows) return 0;
            if(terms[id].tag==tag)return id;
        }
        return 0;
    }
};
static_assert(sizeof(Header)==16 && sizeof(Row)==12 && sizeof(Edge)==8);
static_assert(sizeof(Table)==16+2*buckets+(maxRows+1)*12+maxLinks*8);
} // namespace baizhi::lexlinks
