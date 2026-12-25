#pragma once
#include "listener_table.hpp"
#include "forecast.hpp"
#include "phoneme.hpp"
#include <cmath>

namespace baizhi::listener {
// History is encoded directly from the session's expiring feature ring.
// There are no reads from applications, files, the clipboard or a network.
// Keep the arrays on the heap. Every size is independent of corpus size.
using Row = float[dims];
struct Frame {
    alignas(16) Row x[rows];
    Row tmp[rows];
    Row attended[rows];
    alignas(16) float qkv[rows][3*dims];
    alignas(16) float hidden[rows][2*dims];

    static void add(Row& to,const Embedding& from) {
        for(unsigned k=0;k<dims;++k) to[k]+=from.values[k]*from.scale;
    }
    void history(const Model& m,const phoneme::Model& r,const forecast::Trace* past) {
        for(unsigned i=0;i<bands;++i) std::fill_n(x[i],dims,0.f);
        const unsigned n=past?std::min(past->count,cuts[bands]):0;
        unsigned id=n?m.lookup(r,past->at(n-1).feature):4;
        for(unsigned i=0;i<bands;++i) {
            const unsigned end=std::min(n,cuts[i+1]);
            for(unsigned age=cuts[i];age<end;++age) {
                add(x[i],m.memory[id]);
                const unsigned at=n-1-age;
                if(!at) break;
                const auto& current=past->at(at);
                const auto& before=past->at(at-1);
                const unsigned prev=m.lookup(r,before.feature);
                if(current.clause==before.clause && current.turn==before.turn && prev>=5 && id>=5)
                    add(x[i],m.memory[bigram(prev,id)]);
                id=prev;
            }
            float scale=end>cuts[i]?1.f/std::sqrt(float(end-cuts[i])):0.f;
            for(unsigned j=0;j<dims;++j) x[i][j]=m.roles[i][j]+scale*x[i][j];
        }
    }
    static void norm(Row& dst,const Row& src,const Norm& weights) {
        float mean=0,variance=0;
        for(auto z:src) mean+=z;
        mean/=dims;
        for(auto z:src) variance+=(z-mean)*(z-mean);
        const float inverse=1.f/std::sqrt(1.e-5f+variance/dims);
        for(unsigned j=0;j<dims;++j)
            dst[j]=weights.bias[j]+(src[j]-mean)*inverse*weights.scale[j];
    }

    // The same weight tile is applied to four adjacent positions. This
    // keeps the hot data contiguous on x86 as well as NEON, without BLAS.
    template<bool residual,unsigned I,unsigned O>
#if BZ_WIDE_MATH
    __attribute__((always_inline))
#endif
    static void product(unsigned n,const float (*src)[I],const float (&matrix)[I][O],
                       float (*dst)[O],const float* bias=nullptr) {
        unsigned i=0;
        for(;i+4<=n;i+=4) {
            if(!residual) for(unsigned a=0;a<4;++a) {
                if(bias) std::copy_n(bias,O,dst[i+a]);
                else std::fill_n(dst[i+a],O,0.f);
            } else if(bias) {
                for(unsigned a=0;a<4;++a)
                    for(unsigned j=0;j<O;++j) dst[i+a][j]+=bias[j];
            }
            for(unsigned k=0;k<I;++k) {
                const float a=src[i][k],b=src[i+1][k],c=src[i+2][k],d=src[i+3][k];
                for(unsigned j=0;j<O;++j) {
                    const float s=matrix[k][j];
                    dst[i][j]+=a*s;
                    dst[i+1][j]+=b*s;
                    dst[i+2][j]+=c*s;
                    dst[i+3][j]+=d*s;
                }
            }
        }
        for(;i<n;++i) {
            if(!residual) std::fill_n(dst[i],O,0.f);
            if(bias) for(unsigned j=0;j<O;++j) dst[i][j]+=bias[j];
            for(unsigned k=0;k<I;++k) {
                const float a=src[i][k];
                for(unsigned j=0;j<O;++j) dst[i][j]+=a*matrix[k][j];
            }
        }
    }
#if BZ_WIDE_MATH
    template<bool residual,unsigned I,unsigned O>
    __attribute__((target("avx2")))
    static void wide(unsigned n,const float (*src)[I],const float (&matrix)[I][O],
                     float (*dst)[O],const float* bias) {
        product<residual>(n,src,matrix,dst,bias);
    }
#endif
    template<bool residual,unsigned I,unsigned O>
    static void linear(unsigned n,const float (*src)[I],const float (&matrix)[I][O],
                       float (*dst)[O],const float* bias=nullptr) {
#if BZ_WIDE_MATH
        if(phoneme::wideMath()) return wide<residual>(n,src,matrix,dst,bias);
#endif
        product<residual>(n,src,matrix,dst,bias);
    }
    template<unsigned length> static float dot(const float* a,const float* b) {
        static_assert(length%8==0);
        float s[8]{};
        for(unsigned j=0;j<length;j+=8)
            for(unsigned k=0;k<8;++k) s[k]+=a[j+k]*b[j+k];
        for(unsigned k=0;k<4;++k) s[k]+=s[k+4];
        return (s[0]+s[1])+(s[2]+s[3]);
    }
    void attention(unsigned n,const Model& m) {
        for(unsigned i=0;i<n;++i) {
            for(unsigned o=0;o<2*dims;o+=perHead) {
                for(unsigned j=0;j<perHead/2;++j) {
                    const float c=m.wave[0][i][j],s=m.wave[1][i][j];
                    float a=qkv[i][o+2*j],b=qkv[i][o+2*j+1];
                    qkv[i][o+2*j]=a*c-b*s;
                    qkv[i][o+2*j+1]=a*s+b*c;
                }
            }
        }
        const float scale=1.f/std::sqrt(float(perHead));
        for(unsigned i=0;i<n;++i) for(unsigned k=0;k<dims;k+=perHead) {
            float scores[rows],high=-1.e30f;
            for(unsigned j=0;j<n;++j) {
                float f=scale*dot<perHead>(&qkv[i][k],&qkv[j][dims+k]);
                high=std::max(high,f);
                scores[j]=f;
            }
            float mass=0;
            for(unsigned j=0;j<n;++j) {
                const float p=std::exp(scores[j]-high);
                scores[j]=p;
                mass+=p;
            }
            auto out=&attended[i][k];
            std::fill_n(out,perHead,0.f);
            float inv=1.f/mass;
            for(unsigned j=0;j<n;++j) {
                const float p=scores[j]*inv;
                for(unsigned u=0;u<perHead;++u) out[u]+=p*qkv[j][2*dims+k+u];
            }
        }
    }
    bool predict(const Model& m,const phoneme::Model& r,const forecast::Trace* past,
                 const uint16_t* keys,unsigned length) {
        if(length<1 || length>width) return false;
        for(unsigned i=0;i<length;++i) {
            if(keys[i]<4 || keys[i]>=phoneme::P) return false;
            std::copy_n(m.keys[keys[i]],dims,x[bands+i]);
        }
        history(m,r,past);
        const unsigned n=bands+length;
        for(const auto& block:m.blocks) {
            for(unsigned i=0;i<n;++i) norm(tmp[i],x[i],block.first);
            linear<false>(n,tmp,block.qkv,qkv);
            attention(n,m);
            linear<true>(n,attended,block.projection,x);
            for(unsigned i=0;i<n;++i) norm(tmp[i],x[i],block.second);
            linear<false>(n,tmp,block.up,hidden,block.more);
            for(unsigned i=0;i<n;++i)
                for(float& f:hidden[i]) f*=phoneme::sigmoid(f);
            linear<true>(n,hidden,block.down,x,block.less);
        }
        for(unsigned i=0;i<length;++i) {
            norm(tmp[i],x[bands+i],m.norm);
            if(!std::isfinite(tmp[i][0])) return false;
        }
        return true;
    }
    // The pinyin index supplies candidate IDs. No scan of the whole 6400
    // character output vocabulary is required on a keystroke.
    float score(const Model& m,unsigned i,unsigned id) const {
        return m.offset[id]+dot<dims>(tmp[i],m.output[id]);
    }
};
} // namespace baizhi::listener
