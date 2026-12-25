#pragma once
#include "phoneme_table.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace baizhi::phoneme {
struct alignas(16) State {float v[H]{};};

// Small row-major matrix products. The hot loop updates contiguous lanes
// so auto-vectorisation also works on the 32-bit build and ARM.
template<int N>
inline void add(float (&dest)[N],const State& x,const float (&matrix)[H][N]) {
    for(int k=0;k<H;++k) {
        const float a=x.v[k];
        for(int i=0;i<N;++i) dest[i]+=a*matrix[k][i];
    }
}
inline float dot(const State& x,const float* w) {
    float sums[8]{};
    for(int i=0;i<H;i+=8)
        for(int k=0;k<8;++k) sums[k]+=x.v[i+k]*w[i+k];
    for(int k=0;k<4;++k) sums[k]+=sums[k+4];
    return (sums[0]+sums[1])+(sums[2]+sums[3]);
}
// Odd Pade approximation on [-4.97,4.97]. Saturating tails avoid
// scalar expf in the inner loop, with < 0.0001 absolute error.
inline float squash(float t) {
    const float x=std::clamp(t,-4.97f,4.97f),s=x*x;
    const float p=135135.f+s*(17325.f+s*(378.f+s));
    const float q=135135.f+s*(62370.f+s*(3150.f+s*28.f));
    return (x*p)/q;
}
inline float sigmoid(float t) {return .5f+.5f*squash(.5f*t);}
inline void advance(State& h,const Quantized& input,const float (&recurrent)[H][3*H]) {
    alignas(16) float hidden[3*H]{};
    add(hidden,h,recurrent);
    // PyTorch gate order: reset, update, new. Reset multiplies the
    // hidden contribution only, after the recurrent matrix product.
    for(int k=0;k<H;++k) {
        float r=sigmoid(input.values[k]*input.scale+hidden[k]);
        float z=sigmoid(input.values[H+k]*input.scale+hidden[H+k]);
        float n=squash(input.values[2*H+k]*input.scale+r*hidden[2*H+k]);
        h.v[k]=n+z*(h.v[k]-n);
    }
}
inline State history(const Model& m,std::wstring_view before) {
    State state;
    advance(state,m.past[1],m.left);
    if(!before.empty()) {
        for(auto c:before.substr(before.size()>47?before.size()-47:0))
            advance(state,m.past[m.id(c)],m.left);
        advance(state,m.past[3],m.left);
    }
    return state;
}
inline State condition(const Model& m,State& tail,unsigned code) {
    advance(tail,m.future[code],m.right);
    State x;
    for(int i=0;i<H;++i) x.v[i]=m.bias[i]+m.skip[code][i];
    add(x.v,tail,m.b);
    return x;
}
inline State combine(const Model& m,const State& past,State key) {
    add(key.v,past,m.a);
    for(auto& v:key.v) v=squash(v);
    return key;
}
inline float score(const Model& m,const State& feature,unsigned symbol) {
    return m.offset[symbol]+dot(feature,m.output[symbol]);
}
inline int code(const Model& m,std::string_view spelling) {
    if(spelling.empty() || spelling.size()>7 || spelling[0]<'a' || spelling[0]>'z') return 0;
    if(spelling.size()==1) return 5+(spelling[0]-'a');
    int lo=32,hi=P;
    while(lo<hi) {
        auto i=(lo+hi)/2;
        auto name=std::string_view(m.label[i]);
        if(!name.empty() && name<spelling) lo=i+1;
        else hi=i;
    }
    return lo<P && spelling==m.label[lo]?lo:0;
}
} // namespace baizhi::phoneme
