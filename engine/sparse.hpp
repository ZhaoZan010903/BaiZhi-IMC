#pragma once
#include "forecast.hpp"
#include "sparse_table.hpp"

namespace baizhi::sparse {
// One small working set per ambiguous reading. No storage, lookup or
// prefetch for the other groups, and no mutable cache across editors.
class Decision {
    struct Scores {
        float prior{},local{},best{},second{};
        uint32_t cue{};
    };
    const Term* terms_{};
    std::array<Scores,maxRivals> scores_{};
    unsigned words_{},lookups_{};
public:
    Decision(const Table* model,std::string_view input,unsigned length,const forecast::Trace& trace) {
        if(!model || !trace.count || length<2 || length>6) return;
        auto g=model->lookup(spelling(input,length));
        if(!g) return;
        words_=g->words;
        terms_=model->terms+g->base;
        uint64_t total=0;
        for(unsigned i=0;i<words_;++i) total+=terms_[i].observations;
        for(unsigned i=0;i<words_;++i) scores_[i].prior=(terms_[i].observations+8.f)/(total+words_*8.f);
        // Back off from the longest contiguous suffix to shorter matches.
        // Multiple lengths with the same target are correlated evidence.
        auto h=suffixSeed;
        for(unsigned n=1;n<=span && n<=trace.count;++n) {
            auto& m=trace.at(trace.count-n);
            if(m.clause!=trace.clause) break;
            h=forecast::extend(h,m.feature);
            ++lookups_;
            if(auto r=model->evidence(*g,suffix(h))) {
                auto& s=scores_[r->winner];
                float purity=r->share/255.f,confidence=r->support/(r->support+22.f);
                float value=purity*confidence*(n==1?.57f:n==2?.80f:.92f);
                // A generic ending (such as a demonstrative classifier)
                // can have very different uses in technical transcripts.
                // Shrink a rare winner when the shorter suffix strongly
                // supports a different common reading.
                if(n>1 && s.prior<.30f) {
                    float rival=0;
                    for(unsigned i=0;i<words_;++i)
                        if(i!=r->winner) rival=std::max(rival,scores_[i].local);
                    value*=1.f-std::min(.40f,rival)*(.30f-s.prior)/.30f;
                }
                s.local=std::max(s.local,value);
            }
        }
        // Lookup is restricted to this spelling's sparse row range. A
        // repeated cue does not vote for itself repeatedly. The ring is
        // already limited to the last 500 confirmed Han characters.
        for(unsigned i=trace.count-1;i>0;--i) {
            auto& a=trace.at(i-1);
            auto& b=trace.at(i);
            if(a.clause!=b.clause) continue;
            ++lookups_;
            auto key=cue(a.feature,b.feature);
            auto r=model->evidence(*g,key);
            if(!r) continue;
            auto& s=scores_[r->winner];
            float purity=r->share/255.f;
            auto distance=trace.count-1-i;
            // A complete adjacent word can corroborate the ordinary choice
            // even when its conditional probability barely beats the prior.
            // Otherwise the final character of that word can win alone.
            // Never extend this absolute-frequency vote across a pause.
            if(!distance && b.clause==trace.clause && purity>=.70f)
                s.local=std::max(s.local,.50f*purity*r->support/(r->support+56.f));
            if(purity<=s.prior+.04f) continue;
            auto age=uint16_t(trace.turn-b.turn);
            float decay=.22f+.78f/(1.f+distance/58.f+age*.38f);
            float strength=purity*r->support/(r->support+35.f);
            float gain=std::min(1.f,(purity-s.prior)*1.85f);
            float v=.59f*strength*gain*decay;
            if(key==s.cue) continue;
            if(v>s.best) {s.second=s.best;s.best=v;s.cue=key;}
            else s.second=std::max(s.second,v);
        }
    }
    unsigned activeClasses() const {return words_;}
    unsigned lookups() const {return lookups_;}
    float score(Text text) const {
        if(!words_) return 0;
        auto tag=forecast::token(text);
        for(unsigned i=0;i<words_;++i) if(terms_[i].tag==tag) {
            auto& s=scores_[i];
            float topic=s.best+.24f*s.second;
            return std::max(s.local,topic)+.17f*std::min(s.local,topic);
        }
        return 0;
    }
};
} // namespace baizhi::sparse
