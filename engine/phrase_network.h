#pragma once
/* Quantized position-aware network for ranking alternative spellings.
   The recurrent keyboard state never advances here. Both left and right
   neighbours are known for a proposed sentence; the middle is masked.
   Slots 0..5 see distance 1, 2, 3 on each side. Slots 6 and 7 share their
   embeddings across the more distant context at distances 4..9. */
#include <stdint.h>

enum {
    BZP_H=64, BZP_SYMBOLS=8192, BZP_SLOTS=8, BZP_RADIUS=9,
    BZP_UNKNOWN=0, BZP_START=1, BZP_STOP=2, BZP_FIRST=3,
    BZP_INPUT_SCALE=64, BZP_OUTPUT_SCALE=32
};
typedef struct {
    uint16_t symbols[65536];
    int8_t context[BZP_SLOTS][BZP_SYMBOLS][BZP_H];
    int8_t output[BZP_SYMBOLS][BZP_H];
} BzpNet;
typedef struct { int16_t h[BZP_H]; } BzpHidden;

/* A damaged index must not direct a lookup beyond the read-only mapping. */
static inline uint16_t bzp_id(const BzpNet* net, uint16_t c) {
    const uint16_t id=net->symbols[c];
    return id < BZP_SYMBOLS ? id : (uint16_t)BZP_UNKNOWN;
}
/* tokens has BZP_RADIUS symbols of padding on both sides. Zero padding
   contributes nothing. The caller never passes IDs from an untrusted file
   without converting them with bzp_id first. */
static inline void bzp_hidden(const BzpNet* net, const uint16_t* center,BzpHidden* hidden) {
    int16_t nearSum[BZP_H]={0}, farSum[BZP_H]={0};
    for(int side=0;side!=2;++side) {
        const int direction=2*side-1;
        for(int d=1;d<=BZP_RADIUS;++d) {
            unsigned id=center[d*direction];
            if(!id) continue;
            const int slot=d<=3?2*(d-1)+side:6+side;
            const int8_t* src=net->context[slot][id];
            int16_t* sum=d<=3?nearSum:farSum;
            for(int k=0;k<BZP_H;++k) sum[k]=(int16_t)(sum[k]+src[k]);
        }
    }
    for(int k=0;k<BZP_H;++k) {
        const int v=nearSum[k]+farSum[k]/3;
        hidden->h[k]=(int16_t)(v>BZP_INPUT_SCALE?BZP_INPUT_SCALE:v<-BZP_INPUT_SCALE?-BZP_INPUT_SCALE:v);
    }
}
static inline float bzp_logit(const BzpNet* net,const BzpHidden* hidden,uint16_t token) {
    if(!token || token>=BZP_SYMBOLS) return 0;
    const int8_t* row=net->output[token];
    int32_t total=0;
    for(int k=0;k<BZP_H;++k) total+=row[k]*hidden->h[k];
    return (float)total/(BZP_INPUT_SCALE*BZP_OUTPUT_SCALE);
}
