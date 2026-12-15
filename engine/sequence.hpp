#pragma once
#include <cstdint>
#include <string_view>

namespace baizhi::sequence {
// Character pairs and triples score the written string independently of
// how the phonetic path was divided into words. The trainer uses the same
// feature IDs, and the decoder only materializes the winning paths.
using Text=std::wstring_view;
using Key=uint32_t;
constexpr unsigned slots=1u<<19;
constexpr unsigned maxSteps=24;
constexpr float quant=24.f;
constexpr Key mix(Key x) {
    x=(x^(x>>16))*0x7feb352du;
    x=(x^(x>>15))*0x846ca68bu;
    return x^(x>>16);
}
constexpr Key pair(wchar_t a,wchar_t b) {return mix((Key(a)<<16)|b);}
constexpr Key triple(wchar_t a,wchar_t b,wchar_t c) {
    return mix(((Key(a)*65537u+Key(b))*16777619u)^Key(c)^0x80000000u);
}
constexpr unsigned initial(Key id) {return id&(slots-1);}
constexpr unsigned next(unsigned slot) {
    // Preserve the low byte of the key at every step. The remaining bits
    // share one 32-bit cell with the signed, quantized model coefficient.
    return (slot+256u)&(slots-1);
}
struct Weights {
    uint32_t cells[slots];
    int lookup(Key id) const {
        auto pos=initial(id);
        for(unsigned i=0;i<maxSteps;++i) {
            const auto cell=cells[pos];
            if(!cell) return 0;
            if(!((cell^id)&~255u)) return int8_t(cell);
            pos=next(pos);
        }
        return 0;
    }
    int inside(Text word) const {
        int result=0;
        for(size_t i=1;i<word.size();++i) {
            result+=lookup(pair(word[i-1],word[i]));
            if(i>=2) result+=lookup(triple(word[i-2],word[i-1],word[i]));
        }
        return result;
    }
    int join(Text word,wchar_t right,wchar_t following) const {
        if(!right || word.empty()) return 0;
        auto last=word.back();
        int result=lookup(pair(last,right));
        if(word.size()>=2) result+=lookup(triple(word[word.size()-2],last,right));
        if(following) result+=lookup(triple(last,right,following));
        return result;
    }
};
static_assert(sizeof(Weights)==4*slots);
} // namespace baizhi::sequence
