// Optional differential replay for performance work. Build against two
// engine revisions with the same data and compare the output lines. Sample
// readings, short forms, separators and single edits. Only the temporary
// profile below is used. Dynamic time/date candidates are disabled.
#include <baizhi/session.hpp>
#include "fixture.hpp"
#include "modes.hpp"
#include "edit_filter.hpp"
#include <fstream>
#include <iostream>
#include <random>
#include <algorithm>
using namespace baizhi;
int wmain(int argc,wchar_t** argv) {
    if(argc!=2 && (argc!=3 || std::wstring_view(argv[2])!=L"--without-filter")) return 2;
    fixture::Profile profile;
    std::filesystem::path dictionary=argv[1];
    if(argc==3) {
        // A filled Bloom filter accepts every probe. Retain the mapping
        // layout and model so this really isolates the negative lookup.
        auto copy=profile.stem+L".unfiltered";
        std::filesystem::copy_file(dictionary,copy);
        std::fstream f(std::filesystem::path(copy),std::ios::binary|std::ios::in|std::ios::out);
        const std::string all(sizeof(correction::EditFilter),char(0xff));
        f.seekp(-std::streamoff(all.size()),std::ios::end);
        f.write(all.data(),all.size());
        f.close();
        if(!f) return 3;
        dictionary=copy;
    }
    Modes m;
    m.open(profile.stem);
    m.set(Modes::Known,Modes::NoQuick);
    Session s;
    if(!s.open(dictionary.wstring(),profile.stem)) return 2;
    std::mt19937 rng{639};
    std::ifstream file("data/lexicon.tsv");
    std::string row;
    uint64_t a=0,b=0,total=0,keys=0,examples=0;
    auto mix=[&](uint64_t x){a=(a^x)*1099511628211ULL;b=(b<<5) + b + x;};
    auto emit=[&](std::wstring_view text){mix(text.size());for(auto ch:text)mix(ch);};
    auto report=[&] {std::cout<<examples<<" "<<keys<<" "<<total<<" "<<a<<" "<<b<<"\n";};
    while(getline(file,row)) {
        if(rng()%40) continue;
        auto p=row.substr(0,row.find('\t'));
        auto k=rng()%7;
        if(k==1)std::replace(p.begin(),p.end(),' ','\'');
        if(k==2) {
            std::string clean;
            for(unsigned i=0;i<p.size();++i)if(!i||p[i-1]==' ')clean+=p[i];
            p=clean;
        }
        std::erase(p,' ');
        if(p.empty()||p[0]=='v'||p.size()>=96)continue;
        if(k==3)p[rng()%p.size()]='a'+rng()%26;
        if(k==4&&p.size()>1)p.erase(rng()%p.size(),1);
        if(k==5&&p.size()>1){auto j=rng()%(p.size()-1);std::swap(p[j],p[j+1]);}
        ++examples;
        if(examples%4==1)s.reset();
        for(auto c:p) {
            s.key(c=='\''?VK_OEM_7:c-'a'+'A',false);
            auto count=s.candidateCount();
            ++keys;mix(count);total+=count;
            emit(s.view().reading);emit(s.view().markedReading);
            for(unsigned i=0;i<count;++i)emit(s.candidateText(i));
        }
        if(s.candidateCount()) emit(s.click(rng()%std::min(5u,s.candidateCount())));
        if(s.composing())s.reset();
        if(examples%1000==0) report();
    }
    report();
    return file.bad() || examples<10000;
}
