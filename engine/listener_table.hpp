#pragma once
#include "phoneme_table.hpp"
#include "forecast_table.hpp"
#include <cstdint>

namespace baizhi::listener {
inline constexpr unsigned dims=96,heads=4,layers=4,bands=6,width=48,rows=width+bands;
inline constexpr unsigned perHead=dims/heads,bigrams=32768,slots=16384,probes=32;
inline constexpr unsigned cuts[bands+1]={0,1,2,8,32,128,500};
static_assert(cuts[bands]==forecast::capacity && perHead%2==0);
inline constexpr unsigned bigram(unsigned prev,unsigned next) {
    return phoneme::C+((prev*251+next*19+prev*next*7)&(bigrams-1));
}
struct Header {
    static constexpr uint32_t signature=0x314c5a42; // BZL1
    uint32_t magic,version,channels,blocks,words,epochs,targets,dictionary;
    bool valid() const {
        return magic==signature && version==1 && channels==dims && blocks==layers &&
               words==phoneme::C && epochs>0 && epochs<=128 && targets && dictionary;
    }
};
struct Norm {
    float scale[dims],bias[dims];
};
struct Embedding {
    float scale;
    int8_t values[dims];
};
struct Layer {
    Norm first;
    float qkv[dims][3*dims],projection[dims][dims];
    Norm second;
    float up[dims][2*dims],more[2*dims];
    float down[2*dims][dims],less[dims];
};
struct Model {
    Header info;
    uint16_t symbols[slots];
    float roles[bands][dims],wave[2][rows][perHead/2];
    float keys[phoneme::P][dims];
    Embedding memory[phoneme::C+bigrams];
    Layer blocks[layers];
    Norm norm;
    float output[phoneme::C][dims],offset[phoneme::C];

    // Map a sparse history feature to a learned row, checking a collision
    // against the dictionary before use. No second history buffer.
    unsigned lookup(const phoneme::Model& reader,uint32_t feature) const {
        for(unsigned k=0;k<probes;++k) {
            auto id=symbols[(feature+k)&(slots-1)];
            if(!id) break;
            if(id>=5 && id<phoneme::C && forecast::symbol(reader.codepoint[id])==feature) return id;
        }
        return 4;
    }
    bool valid(const phoneme::Model& reader) const {
        if(!info.valid()) return false;
        uint32_t token=2166136261u;
        for(auto c:reader.codepoint) token=(token^uint32_t(c))*16777619u;
        return token==info.dictionary;
    }
};
static_assert(sizeof(Embedding)==4+dims && sizeof(Header)==32 && alignof(Model)==4);
} // namespace baizhi::listener
