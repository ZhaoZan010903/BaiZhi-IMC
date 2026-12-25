#pragma once
#include "listener.hpp"

namespace baizhi::phoneme {
inline History context(const Model& m,const listener::Model* model,const forecast::Trace* past,std::wstring_view before) {
    History h;
    if(!past || !past->count || !model) h.text(m,before);
    else {
        // The GRU saw a separator only between turns, not after every
        // single selection inside a phrase. Retain punctuation boundaries.
        unsigned n=0;
        auto clause=past->clause;
        auto turn=past->turn;
        for(unsigned i=past->count;i && n<h.tokens.size();) {
            const auto& mark=past->at(--i);
            if(mark.clause!=clause || mark.turn!=turn) {
                h.tokens[n++]=3;
                if(n==h.tokens.size()) break;
            }
            h.tokens[n++]=uint16_t(model->lookup(m,mark.feature));
            clause=mark.clause;
            turn=mark.turn;
        }
    }
    return h;
}

// Score a whole dictionary reading while conditioning each successive
// character on the actual prefix of that word. A fixed shortlist and the
// common prefix of adjacent records keep the amount of recurrent work
// independent of the size of the short-code bucket.
class Following {
    static constexpr unsigned limit=6;
    struct Step {
        State history,output;
        float partition{};
    };
    struct Path {
        Step steps[limit];
        uint16_t prior[limit]{};
        float total[limit+1]{};
        bool ready{};
    } paths[2];
    State right[limit];
    uint16_t labels[limit]{};
    unsigned length{};
    const Model& reader;
    float partition(const State& output,unsigned key) const {
        // The first-key partition cancels between all readings. Later
        // partitions depend on the prefix and must be computed separately.
        constexpr unsigned cap=192;
        auto ids=reader.indices+reader.begin[key];
        unsigned count=std::min<unsigned>(reader.begin[key+1]-reader.begin[key],cap);
        float values[cap],high=-1.e30f;
        for(unsigned j=0;j<count;++j) {
            values[j]=score(reader,output,ids[j]);
            high=std::max(high,values[j]);
        }
        float sum=0;
        for(unsigned j=0;j<count;++j)
            if(values[j]>high-12.f) sum+=std::exp(values[j]-high);
        return high+std::log(sum);
    }
public:
    explicit Following(const Model& model):reader(model) {}
    bool start(const uint16_t* keys,unsigned n,const listener::Model& model,const forecast::Trace& past) {
        if(!n || n>limit || !past.count) return false;
        length=n;
        State tail;
        for(unsigned j=n;j--;) {
            const auto key=keys[j];
            if(key<5 || key>=P || reader.begin[key]>=reader.begin[key+1]) return false;
            labels[j]=key;
            right[j]=condition(reader,tail,key);
        }
        for(unsigned i=0;i<2;++i) {
            auto& p=paths[i];
            p.ready=false;
            auto& first=p.steps[0];
            first.history=(i?context(reader,&model,&past,{}):History{}).run(reader);
            first.output=combine(reader,first.history,right[0]);
        }
        return true;
    }
    float first(unsigned id) const {return score(reader,paths[1].steps[0].output,id);}
    float read(const uint16_t* ids,bool live) {
        auto& p=paths[live];
        unsigned j=0;
        if(p.ready) {
            while(j<length && ids[j]==p.prior[j]) ++j;
            if(j==length) return p.total[length];
        }
        // steps[j] has seen the j common characters, not the current one.
        bool reuse=true;
        for(;j<length;++j) {
            auto& step=p.steps[j];
            if(!reuse) {
                step.history=p.steps[j-1].history;
                advance(step.history,reader.past[ids[j-1]],reader.left);
                step.output=combine(reader,step.history,right[j]);
                step.partition=partition(step.output,labels[j]);
            }
            p.total[j+1]=p.total[j]+score(reader,step.output,ids[j])-step.partition;
            p.prior[j]=ids[j];
            reuse=false;
        }
        p.ready=true;
        return p.total[length];
    }
};
} // namespace baizhi::phoneme
