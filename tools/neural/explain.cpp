// Reproduce the worked examples in README.md from the shipped C++ tables.
// Only the fixed examples below are read. No profile, clipboard or test ranking.
#include "reading_context.hpp"
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace ph=baizhi::phoneme;
namespace ls=baizhi::listener;

static void check(bool ok,const char* why) {
    if(!ok) throw std::runtime_error(why);
}
template<class T> static auto table(const char* path) {
    auto ptr=std::make_unique<T>();
    std::ifstream in(path,std::ios::binary);
    check(in.read(reinterpret_cast<char*>(ptr.get()),sizeof(T)) && in.peek()==EOF,"table size");
    return ptr;
}

// Left branch of the Reader while the path for wxzby is expanded.
// Consume the already proposed 我 and 现 before predicting the third character.
static void cell(const ph::Model& m) {
    ph::History begin;
    auto h=begin.run(m);
    check(m.id(L'我')>=5 && m.id(L'现')>=5,"missing Reader labels");
    ph::advance(h,m.past[m.id(L'我')],m.left);
    const auto previous=h;
    const auto& x=m.past[m.id(L'现')];
    float u[3*ph::H]{};
    ph::add(u,h,m.left);
    ph::advance(h,x,m.left);
    std::cout<<"\"gates\":[";
    for(int i=0;i<ph::H;++i) {
        float r=ph::sigmoid(x.values[i]*x.scale+u[i]);
        float z=ph::sigmoid(x.values[ph::H+i]*x.scale+u[ph::H+i]);
        float value=ph::squash(x.values[2*ph::H+i]*x.scale+r*u[2*ph::H+i]);
        float expected=z*previous.v[i]+(1-z)*value;
        check(std::abs(h.v[i]-expected)<1.e-5f,"Reader update mismatch");
        if(i) std::cout<<",";
        std::cout<<"["<<previous.v[i]<<","<<r<<","<<z<<","<<value<<","<<h.v[i]<<"]";
    }
    std::cout<<"]";
}

// Frame::predict leaves rotated Q and K and the projected V rows from the
// last block intact. Recompute the normalized weights and cross-check all
// 24 components of each head against the original attention output.
static void attention(const ls::Frame& f,unsigned query,unsigned length) {
    using namespace ls;
    const unsigned n=bands+length,at=bands+query;
    std::cout<<"[";
    for(unsigned k=0;k<dims;k+=perHead) {
        float weights[rows],hi=-1.e30f;
        const float scale=1.f/std::sqrt(float(perHead));
        for(unsigned j=0;j<n;++j) {
            weights[j]=scale*Frame::dot<perHead>(f.qkv[at]+k,f.qkv[j]+dims+k);
            hi=std::max(hi,weights[j]);
        }
        float sum=0;
        for(unsigned j=0;j<n;++j) sum+=(weights[j]=std::exp(weights[j]-hi));
        check(sum>0 && std::isfinite(sum),"invalid attention");
        const float inv=1.f/sum;
        for(unsigned u=0;u<perHead;++u) {
            float result=0;
            for(unsigned j=0;j<n;++j) result+=(weights[j]*inv)*f.qkv[j][2*dims+k+u];
            check(std::abs(f.attended[at][k+u]-result)<1.e-5f,"attention mismatch");
        }
        if(k) std::cout<<",";
        std::cout<<"[";
        for(unsigned j=0;j<n;++j) std::cout<<(j?",":"")<<weights[j]*inv;
        std::cout<<"]";
    }
    std::cout<<"]";
}

static void context(const ph::Model& r,const ls::Model& m) {
    uint16_t keys[]={uint16_t(ph::code(r,"chu")),uint16_t(ph::code(r,"fa"))};
    const wchar_t* topics[]={L"火锅",L"程序",L"违规",L"乘法"};
    const wchar_t* targets[]={L"出发",L"触发",L"处罚",L"除法"};
    auto frame=std::make_unique<ls::Frame>();
    std::cout<<",\"topics\":[";
    for(int i=0;i<4;++i) {
        baizhi::forecast::Trace trace;
        trace.append(topics[i]);trace.pause(true);
        ph::Following path(r);
        check(path.start(keys,2,m,trace),"invalid reading");
        if(i) std::cout<<",";
        std::cout<<"{\"scores\":[";
        for(unsigned active=0;active<2;++active) {
            check(frame->predict(m,r,active?&trace:nullptr,keys,2),"listener failed");
            if(active) std::cout<<",";
            std::cout<<"[";
            for(int j=0;j<4;++j) {
                uint16_t ids[]={uint16_t(r.id(targets[j][0])),uint16_t(r.id(targets[j][1]))};
                check(ids[0]>=5 && ids[1]>=5,"missing candidate");
                const float a=path.read(ids,active!=0);
                const float b=frame->score(m,0,ids[0])+frame->score(m,1,ids[1]);
                check(std::isfinite(a) && std::isfinite(b),"invalid score");
                std::cout<<(j?",":"")<<"["<<a<<","<<b<<","<<.65f*a+.35f*b<<"]";
            }
            std::cout<<"]";
        }
        std::cout<<"],\"chu\":";
        attention(*frame,0,2);
        std::cout<<",\"fa\":";
        attention(*frame,1,2);
        std::cout<<"}";
    }
    std::cout<<"]";
}

int main(int argc,char** argv) try {
    check(argc==3,"usage: explain reader.bzn listener.bzl");
    auto reader=table<ph::Model>(argv[1]);
    auto listener=table<ls::Model>(argv[2]);
    check(reader->valid() && listener->valid(*reader),"models are not a pair");
    std::cout<<std::setprecision(8)<<"{";
    cell(*reader);
    context(*reader,*listener);
    std::cout<<"}\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
