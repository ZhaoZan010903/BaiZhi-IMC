#pragma once
#include <cstdint>
#include <cstring>

namespace baizhi::phoneme {
// Portable binary ABI. Fixed-width types, 4-byte alignment, no stored pointers.
// Recurrent inputs are folded into the two embedding tables by the exporter.
inline constexpr int H=128, C=6400, P=512, M=32768;
struct Header {
    static constexpr uint32_t signature=0x31525a42; // BZR1
    uint32_t magic,version,dimension,characters,phones,links,epochs,targets;
    bool valid() const {
        return magic==signature && version==1 && dimension==H && characters==C &&
               phones==P && links>0 && links<=M && epochs>0 && epochs<=128 && targets;
    }
};
struct Quantized {
    float scale;
    int8_t values[3*H];
};
struct Model {
    Header info;
    uint16_t codepoint[C],token[65536];
    char label[P][8];
    uint16_t begin[P+2],indices[M];
    Quantized past[C],future[P];
    float left[H][3*H],right[H][3*H];
    float a[H][H],b[H][H],bias[H],skip[P][H];
    float output[C][H],offset[C];

    // Only the index pages are touched at open. The recurrent matrices,
    // projections and character rows are faulted in as needed.
    bool valid() const {
        if(!info.valid() || begin[0] || begin[P]!=info.links || begin[P+1]) return false;
        for(unsigned p=0;p<P;++p) {
            if(begin[p]>begin[p+1] || label[p][7]) return false;
            if(!label[p][0] && begin[p]<begin[p+1]) return false;
        }
        for(unsigned i=0;i<info.links;++i) {
            auto id=indices[i];
            if(id<5 || id>=C || codepoint[id]<0x3400 || codepoint[id]>0x9fff || token[codepoint[id]]!=id)
                return false;
        }
        return true;
    }
    unsigned id(wchar_t c) const {
        auto index=token[uint16_t(c)];
        return index>=5 && index<C && codepoint[index]==uint16_t(c)?index:4;
    }
};
static_assert(sizeof(Header)==32 && sizeof(Quantized)==4+3*H && alignof(Model)==4);
} // namespace baizhi::phoneme
