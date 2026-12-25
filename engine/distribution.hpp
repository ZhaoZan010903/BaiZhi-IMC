#pragma once
#include "distribution_table.hpp"
#include "forecast.hpp"
#include <cmath>

namespace baizhi::distribution {
// Dynamic state is private to this session. All model data lives in the
// existing read-only mapping. Clear only the IDs touched by the last pass.
class Predictor {
    struct Cell {float peak{},rest{};bool seen{};};
    const Model* model_{};
    std::vector<Cell> cells_;
    std::vector<Id> touched_;
    float raw(Id id) const {
        if(!id || cells_.empty()) return 0;
        const auto& c=cells_[id];
        return c.peak+.24f*std::min(c.rest,1.8f*c.peak);
    }
public:
    void clear() {
        for(auto id:touched_) cells_[id]={};
        touched_.clear();
        model_=nullptr;
    }
    bool active() const {return !touched_.empty();}
    void reweight(const forecast::Trace& history) {read(model_,history);}
    void read(const Model* model,const forecast::Trace& history) {
        clear();
        model_=model;
        if(!model || !history.count) return;
        if(cells_.size()!=model->header.terms) cells_.assign(model->header.terms,{});
        const auto& m=*model_;
        for(unsigned i=history.count;i-->0;) {
            const auto& first=history.at(i);
            uint32_t key=forecast::seed;
            Id chosen=0;
            unsigned end=i;
            for(unsigned j=i;j<history.count && j<i+4;j++) {
                auto& p=history.at(j);
                if(p.clause!=first.clause) break;
                key=forecast::extend(key,p.feature);
                auto id=m.find(key,j-i+1);
                if(id && m.terms[id].degree) {chosen=id;end=j;}
            }
            if(!chosen || cells_[chosen].seen) continue;
            auto& origin=cells_[chosen];
            if(!origin.peak) touched_.push_back(chosen);
            origin.seen=true;
            const auto& term=m.terms[chosen];
            const unsigned age=history.count-1-end;
            const unsigned turns=uint16_t(history.turn-first.turn);
            const unsigned clauses=uint16_t(history.clause-first.clause);
            const float decay=.24f+.76f/(1.f+age/68.f+.25f*turns+.10f*clauses);
            const float source=decay*(term.weight/255.f)*(term.length==1?.53f:1.f);
            if(term.degree>72 || term.start>m.header.links || term.degree>m.header.links-term.start) continue;
            for(unsigned j=0;j<term.degree;j++) {
                const auto& e=m.links[term.start+j];
                if(!e.to || e.to>=m.header.terms) continue;
                float w=source*(e.confidence/255.f);
                if(w<=.018f) continue;
                auto& dst=cells_[e.to];
                if(!dst.peak && !dst.seen) touched_.push_back(e.to);
                if(w>dst.peak) std::swap(w,dst.peak);
                dst.rest+=w;
            }
        }
    }
    // Same order of magnitude as semantics::Context, without supplying any
    // spelling, unigram probability or user-memory prior.
    float score(std::wstring_view word) const {
        if(!active() || word.empty() || word.size()>8) return 0;
        const auto& m=*model_;
        float best=0;
        if(word.size()<=4) best=raw(m.find(forecast::token(word),unsigned(word.size())));
        if(word.size()>=2 && best<.42f) {
            float partial=0;
            for(unsigned i=0;i<word.size();i++) {
                uint32_t key=forecast::seed;
                for(unsigned j=i;j<word.size() && j<i+4;j++) {
                    key=forecast::extend(key,forecast::symbol(word[j]));
                    auto len=j-i+1;
                    if(len==word.size()) break;
                    auto id=m.find(key,len);
                    if(!id) continue;
                    float w=raw(id)*(len==1?.24f:.54f);
                    partial=std::max(partial,w);
                }
            }
            best=std::max(best,partial);
        }
        return std::min(1.05f,best*1.22f);
    }
};
} // namespace baizhi::distribution
