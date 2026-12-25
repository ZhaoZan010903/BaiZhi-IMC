// Host-only parity probe. Recomputes complete right contexts and scores a
// supplied character path. A label here is never a training signal.
#include "phoneme.hpp"
#include <fstream>
#include <memory>
#include <iostream>
#include <string>
#include <sstream>
#include <vector>
#include <iomanip>
using namespace baizhi::phoneme;
int main(int argc,char** argv) try {
    if(argc!=2) return 1;
    auto m=std::make_unique<Model>();
    std::ifstream file(argv[1],std::ios::binary);
    if(!file.read(reinterpret_cast<char*>(m.get()),sizeof *m) || file.peek()!=EOF || !m->valid())
        throw std::runtime_error("reader format");
    std::string line;
    while(std::getline(std::cin,line)) {
        std::istringstream in(line);
        unsigned n,known;
        if(!(in>>known>>n) || n<1 || n>192 || known>47) return 2;
        std::wstring earlier;
        for(unsigned i=0;i<known;++i) {
            int c;
            if(!(in>>c)||c<=0||c>65535) return 3;
            earlier+=wchar_t(c);
        }
        std::vector<unsigned> labels(n),tgt(n);
        for(unsigned i=0;i<n;++i) {
            std::string text;
            if(!(in>>text>>tgt[i]) || !(labels[i]=code(*m,text)) || tgt[i]>=C) return 4;
        }
        std::vector<State> right(n);
        State future;
        for(unsigned i=n;i--;) right[i]=condition(*m,future,labels[i]);
        History prefix;
        prefix.text(*m,earlier,known%2);
        State left=prefix.run(*m);
        for(unsigned i=0;i<n;++i) {
            const auto feature=combine(*m,left,right[i]);
            std::cout<<std::setprecision(10)<<score(*m,feature,tgt[i])<<' ';
            float best=-1e12;
            unsigned top=0;
            for(auto k=m->begin[labels[i]];k<m->begin[labels[i]+1];++k) {
                auto id=m->indices[k];
                auto value=score(*m,feature,id);
                if(value>best) {best=value;top=id;}
            }
            std::cout<<top<<' ';
            advance(left,m->past[tgt[i]],m->left);
        }
        std::cout<<'\n';
    }
    return 0;
} catch(const std::exception& ex) {
    std::cerr<<ex.what()<<'\n';
    return 5;
}
