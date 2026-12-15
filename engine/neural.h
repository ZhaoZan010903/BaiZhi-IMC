#pragma once
/* Shared C11 kernels. One update step per committed symbol, never per key.
   The trainer stores all gates for truncated backpropagation. Runtime only
   needs a single frame and the short, quantized personal output projection. */
#include <math.h>
#include <stdint.h>
#include <string.h>

enum { BZ_D = 32, BZ_N = 4096, BZ_W = BZ_D * 2 + 1 };
typedef struct { float w[3][BZ_D][BZ_W]; } BzGru;
typedef struct {
    float a[BZ_W], b[BZ_W], z[BZ_D], r[BZ_D], n[BZ_D], h[BZ_D];
} BzFrame;

static inline float bz_dot(const float *a,const float *b,int n) {
    float s=0;
    for (int i=0;i<n;i++) s+=a[i]*b[i];
    return s;
}
static inline unsigned bz_symbol(uint32_t unit) {
    return (unit*2654435761u) >> 20;
}
static inline float bz_sigmoid(float x) {
    return 1.f/(1.f+expf(-fminf(16.f,fmaxf(-16.f,x))));
}
static inline float bz_value(int8_t w) {return (float)w*(2.f/127.f);}
static inline void bz_forward(const BzGru *g,const float *x,const float *prev,BzFrame *v) {
    memcpy(v->a,x,BZ_D*sizeof(float));
    memcpy(v->a+BZ_D,prev,BZ_D*sizeof(float));
    v->a[2*BZ_D]=1.f;
    memcpy(v->b,v->a,sizeof(v->a));
    for (int i=0;i<BZ_D;i++) {
        v->z[i]=bz_sigmoid(bz_dot(g->w[0][i],v->a,BZ_W));
        v->r[i]=bz_sigmoid(bz_dot(g->w[1][i],v->a,BZ_W));
        v->b[BZ_D+i]=v->r[i]*prev[i];
    }
    for (int i=0;i<BZ_D;i++) {
        v->n[i]=tanhf(bz_dot(g->w[2][i],v->b,BZ_W));
        v->h[i]=v->z[i]*prev[i]+(1-v->z[i])*v->n[i];
    }
}

/* Runtime uses the same gates as the trainer, transposed once on load.
   Adjacent output channels accumulate independently, so the compiler can
   vectorize without changing dot-product order or enabling fast-math. */
typedef struct { float w[3][BZ_W][BZ_D]; } BzInference;
static inline void bz_gate(const float w[BZ_W][BZ_D],const float *in,float *out) {
    memset(out,0,BZ_D*sizeof(float));
    for (int j=0;j<BZ_W;j++)
        for (int i=0;i<BZ_D;i++) out[i]+=w[j][i]*in[j];
}
static inline void bz_step(const BzInference *g,const int8_t *embedding,float *state) {
    float in[BZ_W],z[BZ_D],r[BZ_D],n[BZ_D];
    for(int i=0;i<BZ_D;i++) {
        in[i]=bz_value(embedding[i]);
        in[BZ_D+i]=state[i];
    }
    in[2*BZ_D]=1.f;
    bz_gate(g->w[0],in,z);
    bz_gate(g->w[1],in,r);
    for(int i=0;i<BZ_D;i++) in[BZ_D+i]=bz_sigmoid(r[i])*state[i];
    bz_gate(g->w[2],in,n);
    for(int i=0;i<BZ_D;i++) {
        z[i]=bz_sigmoid(z[i]);
        state[i]=z[i]*state[i]+(1.f-z[i])*tanhf(n[i]);
    }
}
static inline float bz_clip(float x) {return fminf(1.f,fmaxf(-1.f,x));}
static inline void bz_back_row(float *w,const float *a,float *da,float d,float lr) {
    for (int j=0;j<BZ_W;j++) {
        da[j]+=w[j]*d;
        w[j]-=lr*bz_clip(a[j]*d);
    }
}
/* dh is replaced with the previous state's derivative. lr=0 allows exact
   finite-difference checks against a frozen model. */
static inline void bz_backward(BzGru *g,const BzFrame *v,float *x,float *dh,float lr) {
    float da[BZ_W]={0},db[BZ_W]={0};
    for (int i=0;i<BZ_D;i++) {
        float dn=dh[i]*(1-v->z[i])*(1-v->n[i]*v->n[i]);
        bz_back_row(g->w[2][i],v->b,db,dn,lr);
    }
    for (int i=0;i<BZ_D;i++) {
        float prev=v->a[BZ_D+i];
        float dz=dh[i]*(prev-v->n[i])*v->z[i]*(1-v->z[i]);
        float dr=db[BZ_D+i]*prev*v->r[i]*(1-v->r[i]);
        bz_back_row(g->w[0][i],v->a,da,dz,lr);
        bz_back_row(g->w[1][i],v->a,da,dr,lr);
    }
    for (int i=0;i<BZ_D;i++) {
        x[i]-=lr*bz_clip(da[i]+db[i]);
        dh[i]=dh[i]*v->z[i]+db[BZ_D+i]*v->r[i]+da[BZ_D+i];
    }
}
static inline int8_t bz_quant(float x) {
    return (int8_t)lrintf(bz_clip(x*.5f)*127.f);
}
static inline float bz_project(const float *h,const int8_t *w) {
    float s=0;
    for(int i=0;i<BZ_D;i++) s+=h[i]*bz_value(w[i]);
    return s;
}
/* Pairwise logistic loss on the actual chosen word versus the skipped word.
   Update only the private adapter, never the shared pretrained backbone. */
static inline void bz_adapt(int16_t *w,const float *h,float gradient) {
    for(int i=0;i<BZ_D;i++) {
        long q=lrintf(w[i]+2048.f*bz_clip(gradient)*h[i]);
        w[i]=(int16_t)(q>32767 ? 32767 : q< -32767 ? -32767 : q);
    }
}
static inline float bz_personal(const int16_t *w,const float *h) {
    float s=0;
    for(int i=0;i<BZ_D;i++) s+=w[i]*h[i];
    return s/2048.f;
}
