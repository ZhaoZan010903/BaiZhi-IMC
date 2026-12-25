// Sparse next-character and two-character choices, conditioned on both
// the immediately preceding Han suffix and the literal initial key(s).
// Input is the same transcribed *training* stream as train_context.py.
#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <iostream>
#include <fstream>
#include <vector>
#include <array>
#include <limits>
#include "continuation_table.hpp"

namespace {
using namespace baizhi::continuation;
using Id=uint32_t;
struct Pair {uint16_t id,letter;};
struct Span {Id start,end,weight;};
struct Event {
    Id bucket,key,weighted;
    bool operator<(const Event& other) const {
        if(bucket!=other.bucket) return bucket<other.bucket;
        if(key!=other.key) return key<other.key;
        return weighted<other.weighted;
    }
};
void require(bool test,const char* error) {if(!test) throw std::runtime_error(error);}
template<class T> void read(std::ifstream& stream,T* ptr,size_t count) {
    require(bool(stream.read(reinterpret_cast<char*>(ptr),std::streamsize(count*sizeof(T)))),"short input");
}
struct Trainer {
    Id vocabulary{};
    std::vector<Pair> pairs;
    std::vector<Span> spans;
    std::vector<uint16_t> data;
    std::vector<Event> events,model;
    uint64_t targets{};
    // Shard by the nearest character to keep sort memory bounded.
    static constexpr unsigned shards=8;
    void load(const char* links,const char* corpus) {
        std::ifstream layout(links,std::ios::binary),input(corpus,std::ios::binary);
        Id n,g;
        read(layout,&n,1);
        read(layout,&g,1);
        read(layout,&vocabulary,1);
        require(n>5 && n<=65536 && g && g<=1024 && vocabulary,"bad layout");
        pairs.resize(n);
        spans.resize(g);
        read(layout,pairs.data(),n);
        read(layout,spans.data(),g);
        require(layout.peek()==EOF,"unexpected layout data");
        for(auto p:pairs) require(p.id<baizhi::phoneme::C && p.letter<=26 && (p.id>=5 || !p.letter),"bad character");
        Id end=0;
        for(auto& s:spans) {
            require(s.start==end && s.start<s.end && s.weight<=16,"bad group");
            end=s.end;
        }
        require(end && end<(1u<<28),"token count");
        data.resize(end);
        read(input,data.data(),end);
        require(input.peek()==EOF && *std::max_element(data.begin(),data.end())<n,"token not in layout");
        for(auto& s:spans) require(data[s.end-1]==0,"record crosses sources");
        events.reserve(size_t(end)/shards);
    }
    // Every nonempty source ends in a 0 token, so looking at i+1
    // is safe when the current token is a valid character.
    void collect(unsigned length,bool two,unsigned shard) {
        events.clear();
        for(auto& span:spans) {
            if(!span.weight) continue;
            unsigned prev=0,second=0,third=0,depth=0;
            for(unsigned i=span.start;i<span.end;++i) {
                const auto p=pairs[data[i]];
                if(!p.letter) {prev=second=third=depth=0;continue;}
                if(depth>=length) {
                    const Pair q=two?pairs[data[i+1]]:Pair{};
                    if(!two || q.letter) {
                        auto bits=route(prev,p.letter,q.letter);
                        if((bits&(shards-1))==shard) {
                            auto k=tag(bits,length>=2?second:0,length>=3?third:0);
                            events.push_back({bits&(buckets-1),k,((Id(p.id)<<13|q.id)<<5)|span.weight});
                        }
                    }
                }
                third=second;second=prev;prev=p.id;++depth;
            }
        }
        targets+=events.size();
        std::sort(events.begin(),events.end());
    }
    void reduce() {
        for(size_t at=0;at<events.size();) {
            const auto item=events[at];
            uint64_t best=0,next=0,sum=0;
            Id leader=0,observations=0;
            do {
                const auto token=events[at].weighted>>5;
                Id count=0;
                uint64_t votes=0;
                do {
                    ++count;
                    votes+=events[at++].weighted&31;
                } while(at<events.size() && events[at].bucket==item.bucket &&
                        events[at].key==item.key && (events[at].weighted>>5)==token);
                if(votes>best) {
                    next=best;best=votes;leader=token;observations=count;
                } else next=std::max(votes,next);
                sum+=votes;
            } while(at<events.size() && events[at].bucket==item.bucket && events[at].key==item.key);
            if(observations<2 || best<16 || best<=next || 2*best<sum) continue;
            const Id strength=observations>=20?3:observations>=6?2:observations>=3?1:0;
            const Id purity=std::min<Id>(15,Id(best*32/sum)-16);
            model.push_back({item.bucket,item.key,leader|(purity<<26)|(strength<<30)});
        }
    }
    void train() {
        for(unsigned n=1;n<=3;++n) for(bool two:{false,true}) {
            const auto start=model.size();
            for(unsigned s=0;s<shards;++s) {
                collect(n,two,s);
                reduce();
            }
            size_t strong=0;
            for(size_t i=start;i<model.size();++i) strong+=(model[i].weighted>>30)>0;
            std::cout<<"Suffix "<<n<<" keys "<<(1+two)<<" retained "<<model.size()-start
                     <<", three or more "<<strong<<", total "<<model.size()<<std::endl;
        }
        events={};
        std::sort(model.begin(),model.end());
        for(size_t i=1;i<model.size();++i)
            require(model[i-1].bucket!=model[i].bucket || model[i-1].key!=model[i].key,"duplicate key");
    }
    void save(const char* file) {
        std::ofstream out(file,std::ios::binary);
        const uint32_t head[]={0x31435a42,1,vocabulary,Id(model.size())};
        out.write(reinterpret_cast<const char*>(head),sizeof head);
        out.write(reinterpret_cast<const char*>(model.data()),sizeof(Event)*model.size());
        out.close();
        require(bool(out),"output write");
    }
};
}
int main(int argc,char** argv) try {
    require(argc==4,"usage: continuations layout.bin tokens.u16 output");
    Trainer trainer;
    trainer.load(argv[1],argv[2]);
    trainer.train();
    trainer.save(argv[3]);
    std::cout<<trainer.targets<<" observations, "<<trainer.model.size()<<" conditional choices\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<"Initials: "<<error.what()<<'\n';
    return 1;
}
