// Standalone host probe. Feed numeric Han code points, punctuation breaks,
// and typed phonetic rows. The expected labels are never model inputs.
#include "listener.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <iomanip>

namespace bz=baizhi;
template<typename T> auto openTable(const char *path) {
    auto table=std::make_unique<T>();
    std::ifstream in(path,std::ios::binary);
    if(!in.read(reinterpret_cast<char*>(table.get()),sizeof(T)) || in.peek()!=EOF)
        throw std::runtime_error("invalid table size");
    return table;
}
int main(int argc,char** argv) try {
    if(argc!=3) return 1;
    auto reader=openTable<bz::phoneme::Model>(argv[1]);
    auto model=openTable<bz::listener::Model>(argv[2]);
    if(!reader->valid() || !model->valid(*reader)) return 2;
    auto frame=std::make_unique<bz::listener::Frame>();
    std::string line;
    std::cout<<std::setprecision(9);
    while(std::getline(std::cin,line)) {
        std::istringstream in(line);
        unsigned h,n;
        if(!(in>>h>>n) || h>4096 || n<1 || n>bz::listener::width) return 3;
        bz::forecast::Trace trace;
        for(unsigned j=0;j<h;++j) {
            uint32_t c;
            if(!(in>>c) || c>65535) return 4;
            if(c==3 || c==2) trace.pause(c==3);
            else {
                wchar_t ch=wchar_t(c);
                trace.append(std::wstring_view(&ch,1));
            }
        }
        uint16_t input[bz::listener::width],labels[bz::listener::width];
        for(unsigned j=0;j<n;++j) {
            if(!(in>>input[j]>>labels[j]) || labels[j]>=bz::phoneme::C) return 5;
        }
        if(!frame->predict(*model,*reader,&trace,input,n)) return 6;
        for(unsigned i=0;i<n;++i) {
            auto p=input[i];
            float best=-1.e30f;
            unsigned id=0;
            for(unsigned j=reader->begin[p];j<reader->begin[p+1];++j) {
                auto candidate=reader->indices[j];
                float score=frame->score(*model,i,candidate);
                if(score>best) {id=candidate;best=score;}
            }
            std::cout<<frame->score(*model,i,labels[i])<<" "<<id<<" ";
        }
        std::cout<<"\n";
    }
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 7;
}
