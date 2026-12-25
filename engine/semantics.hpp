#pragma once
#include "forecast.hpp"

namespace baizhi::semantics {
using Text=std::wstring_view;
struct Association {
    uint32_t key;
    uint8_t length,domain,cue,target;
};
#include "../data/writing/senses.inc"
static_assert(sizeof(Association)==8 && std::size(offsets)==4097 &&
              offsets[4096]==std::size(weights) && domains<=192);
constexpr size_t storage=sizeof(offsets)+sizeof(weights);
template<class Apply>
inline void matches(uint32_t key,unsigned length,Apply apply) {
    const auto bucket=key>>20;
    for(unsigned i=offsets[bucket];i<offsets[bucket+1];++i) {
        const auto& link=weights[i];
        if(link.key>key) break;
        if(link.key==key && link.length==length && link.domain<domains) apply(link);
    }
}

// Interpret a confirmed window once. A spelling never becomes a topic cue.
// A single frequent or repeatedly pasted phrase cannot flood out a new one.
class Context {
    std::array<float,domains> active_{};
    bool ready_{};
public:
    void clear() {active_={};ready_=false;}
    void read(const forecast::Trace& history) {
        clear();
        if(history.count<2) return;
        std::array<float,domains> second{};
        std::array<uint32_t,domains> strongest{};
        for(unsigned i=history.count-1;i-->0;) {
            auto& first=history.at(i);
            auto key=forecast::extend(forecast::seed,first.feature);
            for(unsigned j=i+1;j<history.count && j<i+6;++j) {
                const auto& last=history.at(j);
                if(last.clause!=first.clause) break;
                key=forecast::extend(key,last.feature);
                matches(key,j-i+1,[&](const Association& link) {
                    if(!link.cue) return;
                    const unsigned age=history.count-1-j;
                    const unsigned turns=uint16_t(history.turn-last.turn);
                    const unsigned clauses=uint16_t(history.clause-last.clause);
                    // Keep distant evidence available until eviction but let
                    // a recent, explicit topic change win the comparison.
                    const float fresh=turns>1?.31f:.64f;
                    const float decay=.36f+fresh/(1.f+age/65.f+.21f*turns+.09f*clauses);
                    float value=decay*(link.cue/246.f);
                    auto d=link.domain;
                    if(key==strongest[d] && value<=active_[d]) return;
                    if(value>active_[d]) {
                        second[d]=active_[d];active_[d]=value;strongest[d]=key;
                    } else second[d]=std::max(second[d],value);
                    ready_=true;
                });
            }
        }
        for(unsigned i=0;i<domains;++i) active_[i]+=.19f*second[i];
    }
    bool active() const {return ready_;}
    float score(Text text) const {
        if(!ready_ || text.size()<2 || text.size()>6) return 0;
        float value=0;
        matches(forecast::token(text),unsigned(text.size()),[&](const Association& link) {
            value=std::max(value,active_[link.domain]*(link.target/248.f));
        });
        return value;
    }
};
} // namespace baizhi::semantics
