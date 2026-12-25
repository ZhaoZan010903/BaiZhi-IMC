// Train an interpolated character model on licensed, normalized text.
// The compact distribution contains quantized coefficients only. Expansion
// at build time uses the same bounded hash probes as inference.
#include "sequence.hpp"
#include "writing_data.hpp"
#include <array>
#include <cmath>
#include <memory>
#include <numeric>

namespace {
using namespace writing_data;
using namespace baizhi::sequence;

constexpr unsigned unit=16;
struct Counts {
    // Store observations as (two/three UTF-16 units, integer weight).
    // Sorting contiguous integers avoids a node allocation for every n-gram.
    std::vector<uint64_t> observations;
    std::vector<uint32_t> counts;
    void observe(uint64_t key,unsigned weight) {
        observations.push_back((key<<16)|weight);
    }
    void aggregate() {
        std::sort(observations.begin(),observations.end());
        size_t n=0;
        for(size_t i=0;i<observations.size();) {
            auto key=observations[i]>>16;
            uint64_t weight=0;
            do {weight+=observations[i++]&65535;} while(i<observations.size() && observations[i]>>16==key);
            require(weight<=UINT32_MAX,"context count overflow");
            observations[n++]=key;
            counts.push_back(unsigned(weight));
        }
        observations.resize(n);
        observations.shrink_to_fit();
    }
    double get(uint64_t id) const {
        const auto it=std::lower_bound(observations.begin(),observations.end(),id);
        return it==observations.end() || *it!=id?0.:counts[size_t(it-observations.begin())]/double(unit);
    }
};
struct Entry { Key id; uint32_t strength; int8_t value; };
struct Trainer {
    std::array<uint64_t,65536> unigrams{};
    Counts pairs,triples;
    uint32_t characters{},dictionary{};
    BzpNet net{};
    Extended model{};
    std::vector<Entry> entries;
    void add(Text line,unsigned weight,bool boundary) {
        wchar_t a=0,b=0;
        const auto emit=[&](wchar_t c) {
            unigrams[c]+=weight;
            if(b) pairs.observe((uint32_t(b)<<16)|c,weight);
            if(a) triples.observe((uint64_t(a)<<32)|(uint32_t(b)<<16)|c,weight);
            a=b;b=c;
        };
        if(boundary) emit(L'^');
        for(auto c:line) emit(c);
        if(boundary) emit(L'$');
        if(boundary) characters+=uint32_t(line.size());else ++dictionary;
    }
    static int8_t quantize(double value) {
        return int8_t(std::clamp(std::lround(value*Extended::scale),-127l,127l));
    }
    void fit() {
        pairs.aggregate();triples.aggregate();
        double total=std::accumulate(unigrams.begin(),unigrams.end(),0.)/unit;
        require(total>=100000,"training text is too small");
        auto count=[&](wchar_t c){return unigrams[c]/double(unit);};
        auto prior=[&](wchar_t c){return (count(c)+8.)/(total+80000.);};
        constexpr double alpha=128.,beta=15.;
        for(unsigned i=0;i<65536;++i) if(unigrams[i]) {
            auto c=wchar_t(i);
            auto q=quantize(std::log2(prior(c))+9.);
            model.unigram[i]=q?q:1;
            model.backoff[i]=quantize(std::log2(alpha/(alpha+count(c))));
        }
        auto insert=[&](Key id,double value,uint32_t support) {
            auto q=quantize(value);
            if(q) entries.push_back({id,support,q});
        };
        for(size_t i=0;i<pairs.observations.size();++i) {
            const auto key=pairs.observations[i];
            const auto raw=pairs.counts[i];
            auto a=wchar_t(key>>16),b=wchar_t(key&65535);
            double n=raw/double(unit);
            // Retain well-supported dictionary transitions even if they did
            // not occur in the smaller conversational portion of the sample.
            if(raw>=4) insert(pair(a,b),std::log2(1.+n/(alpha*prior(b))),raw*3);
            insert(Extended::history(a,b),std::log2(beta/(beta+n)),raw*2);
        }
        for(size_t i=0;i<triples.observations.size();++i) {
            auto key=triples.observations[i];
            auto raw=triples.counts[i];
            if(raw<2*unit) continue;
            auto a=wchar_t(key>>32),b=wchar_t((key>>16)&65535),c=wchar_t(key&65535);
            auto lower=(pairs.get(key&UINT32_MAX)+alpha*prior(c))/(count(b)+alpha);
            insert(triple(a,b,c),std::log2(1.+raw/(unit*beta*lower)),raw);
        }
        std::cout<<pairs.counts.size()<<" distinct pairs, "<<triples.counts.size()<<" triples, "
                 <<entries.size()<<" weighted features"<<std::endl;
        // Prioritize frequent IDs on a collision and bound the final load.
        // Never replace an existing cell, which would invalidate its probes.
        std::sort(entries.begin(),entries.end(),[](const Entry& a,const Entry& b) {
            if(a.strength!=b.strength) return a.strength>b.strength;
            return a.id!=b.id?a.id<b.id:a.value>b.value;
        });
        size_t n=0;
        for(auto e:entries) {
            if(n>=std::size(model.gains.cells)*3/5) break;
            if(!model.gains.lookup(e.id) && model.gains.insert(e.id,e.value)) entries[n++]=e;
        }
        entries.resize(n);
    }
    void phrases(const fs::path& root,const std::vector<Source>& files) {
        // Use only remaining capacity after smoothing the lower orders.
        // Group one span length at a time to bound host training memory.
        pairs={};triples={};
        std::vector<Entry> collected;
        for(unsigned length : {4u,5u,6u}) {
            std::vector<uint64_t> ids;
            ids.reserve(characters);
            for(auto& src:files) sentences(root,src,[&](Text row) {
                for(size_t i=0;i+length<=row.size();++i) {
                    auto key=Usage::phrase(row.substr(i,length));
                    ids.push_back((uint64_t(key)<<8)|src.weight);
                }
            });
            std::sort(ids.begin(),ids.end());
            size_t initial=collected.size();
            for(size_t i=0;i<ids.size();) {
                auto key=uint32_t(ids[i]>>8);
                uint64_t n=0;
                unsigned seen=0;
                do {n+=ids[i++]&255;++seen;} while(i<ids.size() && ids[i]>>8==key);
                if(n<10 || seen<2 || model.gains.lookup(key)) continue;
                require(n<=UINT32_MAX,"phrase count overflow");
                auto w=std::min<long>(127,std::lround(std::log2(1.+n/8.)*12.));
                collected.push_back({key,unsigned(n),int8_t(w)});
            }
            std::cout<<length<<"-grams "<<collected.size()-initial<<std::endl;
        }
        std::sort(collected.begin(),collected.end(),[](const Entry& a,const Entry& b) {
            return a.strength!=b.strength?a.strength>b.strength:a.id<b.id;
        });
        for(auto& e:collected) {
            if(entries.size()>=std::size(model.gains.cells)*3/5) break;
            if(!model.gains.lookup(e.id) && model.gains.insert(e.id,e.value)) entries.push_back(e);
        }
    }
    void write(const char* path,unsigned epochs) const {
        ModelInfo info{ModelInfo::signature,slots*8,BZP_H,BZP_SYMBOLS,uint32_t(entries.size()),
                       characters,dictionary,epochs};
        require(info.valid(),"invalid model metadata");
        std::ofstream out(path,std::ios::binary);
        auto put=[&](const auto& value) {out.write(reinterpret_cast<const char*>(&value),sizeof value);};
        put(info);put(net);put(model.unigram);put(model.backoff);
        for(auto row:entries) {put(row.id);put(row.value);}
        auto bytes=out.tellp();
        out.close();
        require(bool(out),"cannot write parameter file");
        std::cout<<characters<<" characters, "<<dictionary<<" terms, "<<entries.size()
                 <<" packed gains, "<<bytes<<" bytes on disk, "<<sizeof(Writing)<<" bytes mapped"<<std::endl;
    }
};
}
int main(int argc,char** argv) try {
    require(argc==6,"usage: writing <prepared root> <sources.tsv> <network> <epochs> <output>");
    fs::path root(argv[1]);
    auto trainer=std::make_unique<Trainer>();
    std::ifstream network(argv[3],std::ios::binary);
    require(network.read(reinterpret_cast<char*>(&trainer->net),sizeof(BzpNet)) &&
            network.peek()==EOF,"invalid neural parameters");
    auto files=sources(argv[2]);
    for(auto& src:files)
        sentences(root,src,[&](Text line){trainer->add(line,src.weight,true);});
    words(root,[&](Text word,unsigned frequency,Code source) {
        if(word.size()>8 || source=="thu-lishimingren") return;
        // Counts from different dictionaries have incomparable scales.
        // Supplement rare internal transitions without inventing complete
        // utterances, word boundaries or an artificial sentence ending.
        unsigned weight=source=="jieba-dict" ? std::min(15u,1u+unsigned(std::log2(frequency))) :
                        source=="thu-diming"?2u:source=="thu-IT"?9u:5u;
        trainer->add(word,weight,false);
    });
    trainer->fit();
    trainer->phrases(root,files);
    trainer->write(argv[5],number(argv[4]));
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"writing: "<<e.what()<<"\n";
    return 1;
}
