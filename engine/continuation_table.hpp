#pragma once
#include "phoneme_table.hpp"
#include <cstdint>

namespace baizhi::continuation {
// A direct address made from 1 or 2 initial letters and the nearest
// character. Store 17 low bits in the row number, the remaining 6 bits
// and two 13-bit history IDs in the tag. No lossy hashing.
inline constexpr unsigned bits=17,buckets=1u<<bits;
inline constexpr uint32_t route(unsigned first,unsigned a,unsigned b) {
    return (a-1+26*b)*phoneme::C+first;
}
inline constexpr uint32_t tag(uint32_t key,unsigned second,unsigned third) {
    return ((key>>bits)<<26)|(second<<13)|third;
}
static_assert(phoneme::C<=8192 && route(phoneme::C-1,26,26)<(1u<<(bits+6)));
struct Entry {uint32_t key,value;};
struct Header {
    static constexpr uint32_t signature=0x31435a42; // BZC1
    uint32_t magic,version,dictionary,count;
};
// Append-only mapped table. Offsets are validated when accessed so opening
// a dictionary does not scan the cold pages.
inline constexpr unsigned capacity=9u<<17;
struct Table {
    Header header;
    uint32_t begin[buckets+1];
    Entry items[capacity];
    bool valid(uint32_t vocabulary) const {
        return header.magic==Header::signature && header.version==1 &&
               header.dictionary==vocabulary && header.count && header.count<=capacity &&
               !begin[0] && begin[buckets]==header.count;
    }
    uint32_t find(uint32_t addr,uint32_t key) const {
        const auto pos=addr&(buckets-1);
        unsigned lo=begin[pos],hi=begin[pos+1];
        if(hi>header.count || hi>capacity || lo>=hi) return 0;
        while(lo<hi) {
            const auto i=lo+(hi-lo)/2;
            const auto k=items[i].key;
            if(k==key) return items[i].value;
            if(k>key) hi=i;
            else lo=i+1;
        }
        return 0;
    }
};
static_assert(sizeof(Entry)==8 && sizeof(Header)==16 && alignof(Table)==4);
} // namespace baizhi::continuation
