#pragma once
#include "lexlinks_table.hpp"
#include "forecast.hpp"

namespace baizhi::lexlinks {
// Build once for a short-code query. No cue crosses punctuation. Never
// apply to automatic completions, older fields or spelling corrections.
class Context {
    struct Cue {const Edge* first;unsigned n,age;float discount;};
    Cue cues[30]{};
    unsigned n_{};
public:
    void read(const Table* model,const forecast::Trace& trace) {
        n_=0;
        if(!model || !model->info.valid() || trace.count<2) return;
        for(unsigned age=0;age<=14 && age+1<trace.count;++age) {
            unsigned end=trace.count-1-age;
            const auto& tail=trace.at(end);
            if(tail.turn!=trace.turn)break;
            auto clauses=uint16_t(trace.clause-tail.clause);
            if(clauses>1)break;
            for(unsigned width=2;width<=3 && width<=end+1;width++) {
                auto start=end+1-width;
                if(trace.at(start).clause!=tail.clause)break;
                uint32_t tag=forecast::seed;
                for(unsigned i=start;i<=end;i++) tag=forecast::extend(tag,trace.at(i).feature);
                unsigned id=model->find(tag);
                if(!id)continue;
                const auto& r=model->terms[id];
                if(!r.count || r.count>64 || r.start>model->info.links || r.count>model->info.links-r.start)continue;
                const Edge* ptr=model->edges+r.start;
                bool duplicate=false;
                for(unsigned i=0;i<n_;++i)duplicate|=cues[i].first==ptr;
                if(duplicate)continue;
                cues[n_++]={ptr,r.count,age+unsigned(clauses!=0),clauses?.52f:1.f};
            }
        }
    }
    bool active() const {return n_!=0;}
    unsigned size() const {return n_;}
    float match(forecast::Text word) const {
        if(!n_ || word.size()<2 || word.size()>4)return 0;
        uint32_t key=forecast::token(word);
        float best=0,other=0;
        for(unsigned i=0;i<n_;i++) {
            const auto& c=cues[i];
            auto e=std::lower_bound(c.first,c.first+c.n,key,[](const Edge& x,uint32_t v){return x.target<v;});
            if(e==c.first+c.n || e->target!=key)continue;
            float score=!c.age?e->adjacent:c.age<=5?e->nearby:e->distant;
            score*=c.discount*(c.age>5?.84f:c.age?.96f:1.f);
            if(score>best) std::swap(score,best);
            other=std::max(other,score);
        }
        return std::min(1.f,(best+.20f*other)/255.f);
    }
};
} // namespace baizhi::lexlinks
