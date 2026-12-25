#pragma once
#include "format.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace baizhi::boundaries {
// A proposed reading only inserts separators. It cannot delete an initial,
// expand an unfinished final or cross an apostrophe supplied by the typist.
struct Path {
    std::string spelling;
    unsigned units{};
    float score{};
    bool partial{};
};
struct Result {
    std::array<Path,3> paths;
    unsigned count{};
    // Difference in log scores, not a calibrated probability.
    float gap{};
};
namespace detail {
struct Node {
    uint32_t children;
    uint16_t start,full,favorite;
};
#include "../data/writing/boundaries.inc"

constexpr unsigned width=8;
struct Link {uint8_t before,rank;};
struct Step {
    float score;
    uint16_t id;
    Link from;
    uint8_t count[2],transitions[2][2],single;
    bool abbreviated,retroflex,partial;
    unsigned units() const {return count[0]+count[1];}
    // Predict full versus abbreviated spelling from the current path.
    // Blend its overall proportion with the transition out of the previous
    // spelling style, so alternating and clustered initials are both legal.
    float style(bool next) const {
        if(!units()) return next?.4f:.6f;
        const auto& t=transitions[abbreviated];
        const float global=(count[next]+.4f)/(units()+.8f);
        const float local=(t[next]+.4f)/(t[0]+t[1]+.8f);
        return .1f*global+.9f*local;
    }
};
struct Beam {
    Step steps[width];
    unsigned size{};
    void offer(const Step& item) {
        if(size==width && steps[width-1].score>=item.score) return;
        unsigned at=size;
        if(size<width) ++size;
        else --at;
        while(at && steps[at-1].score<item.score) {
            steps[at]=steps[at-1];
            --at;
        }
        steps[at]=item;
    }
};
inline float transition(const Step& left,unsigned id,bool abbreviated,bool final) {
    float value=.8f*std::log(left.style(abbreviated))-cost[left.id][id]*(1.f/14.f);
    if(final) value-=cost[id][2]*(.5f/14.f);
    return value;
}
inline float initialBonus(unsigned size) {return size>=5?2.25f:0.f;}
// With several adjacent ch/sh/zh onsets, near-identical digraph readings
// can fill the beam. The one-key-per-character path is always possible in
// a consonant-only spelling. Recover it independently of beam pruning.
inline void includeInitials(Result& result,std::string_view keys,bool trailing) {
    if(result.count<3 || keys.find_first_of("aeiouv")!=keys.npos) return;
    const auto n=unsigned(keys.size());
    for(const auto& path:result.paths) if(path.units==n) return;
    auto& path=result.paths[2];
    path.units=n;
    path.partial=false;
    path.spelling.clear();
    Step prefix{};
    prefix.id=1;
    for(unsigned i=0;i<n;++i) {
        const unsigned id=3+keys[i]-'a';
        prefix.score+=transition(prefix,id,true,i+1==n);
        prefix.id=uint16_t(id);
        prefix.abbreviated=true;
        if(i) ++prefix.transitions[1][1];
        ++prefix.count[1];
        if(i) path.spelling+='\'';
        path.spelling+=keys[i];
    }
    if(trailing) path.spelling+='\'';
    path.score=std::min(result.paths[1].score,prefix.score+initialBonus(n));
}
} // namespace detail

inline Result parse(std::string_view raw) {
    using namespace detail;
    Result out;
    constexpr unsigned limit=format::maxComposition;
    if(raw.empty() || raw.size()>limit) return out;
    char keys[limit];
    bool split[limit+1]{};
    unsigned n=0;
    for(char ch:raw) {
        if(ch=='\'') {
            if(!n || split[n]) return out;
            split[n]=true;
        } else {
            if(ch<'a' || ch>'z') return out;
            keys[n++]=ch;
        }
    }
    // Each arc consumes at most seven letters. Once a row is complete,
    // keep just its two-byte parent links and recycle the scoring state.
    Link parents[limit+1][width];
    Beam rows[8];
    Step root{};
    root.id=1;
    rows[0].offer(root);
    bool single=false;
    for(unsigned i=0;i<n;++i) {
        auto& src=rows[i%8];
        if(!src.size) continue;
        for(unsigned k=0;k<src.size;++k) parents[i][k]=src.steps[k].from;
        unsigned node=0;
        for(unsigned end=i+1;end<=std::min(n,i+7);++end) {
            if(end>i+1 && split[end-1]) break;
            const auto mask=nodes[node].children;
            const auto bit=1u<<(keys[end-1]-'a');
            if(!(mask&bit)) break;
            node=nodes[node].start+std::popcount(mask&(bit-1));
            const unsigned full=nodes[node].full;
            const bool letter=end==i+1,final=end==n;
            if(!i && final && full) single=true;
            const bool digraph=end==i+2 && keys[i+1]=='h';
            const bool partial=!letter && !digraph && !full;
            if(partial && (!final || split[n])) continue;
            // The packed table reserves 3..28 for initials, 29..31 for
            // ch/sh/zh and 32 onwards for dictionary syllables.
            const unsigned initial=3+keys[i]-'a';
            const unsigned token=full?full:letter?initial:digraph?
                (keys[i]=='c'?29u:keys[i]=='s'?30u:31u):nodes[node].favorite;
            for(unsigned k=0;k<src.size;++k) {
                const auto& left=src.steps[k];
                auto next=left;
                next.from={uint8_t(i),uint8_t(k)};
                next.partial=partial;
                unsigned id=token;
                bool abbreviation=!full && !partial;
                float gain=transition(left,id,abbreviation,final);
                // a, e and o can be full vowels or initials. They yield the
                // same visible cut, so only keep the stronger explanation.
                if(letter && full) {
                    float alternative=transition(left,initial,true,final);
                    if(alternative>gain) {abbreviation=true;id=initial;gain=alternative;}
                }
                if(digraph) {
                    // Pay the cost of switching to two-letter initials once.
                    // Repeated ch/sh/zh support that interpretation, whereas
                    // many unpaired c/s/z favor a run of single initials.
                    if(!left.retroflex) gain-=2.2f+.4f*left.single;
                    next.retroflex=true;
                } else if(letter && (keys[i]=='c' || keys[i]=='s' || keys[i]=='z')) {
                    if(left.retroflex) gain-=.4f;
                    ++next.single;
                }
                if(partial) gain-=4.f;
                if(final && !partial) {
                    if(abbreviation && !left.count[0]) gain+=initialBonus(n);
                    if(!abbreviation && !left.count[1]) gain+=.5f;
                }
                next.score+=gain;
                next.id=uint16_t(id);
                next.abbreviated=abbreviation;
                ++next.count[abbreviation];
                if(i) ++next.transitions[left.abbreviated][abbreviation];
                rows[end%8].offer(next);
            }
        }
        src.size=0;
    }
    auto& last=rows[n%8];
    // A valid standalone syllable can have very little sentence evidence.
    // Keep it first, with a zero gap if the statistical model preferred a
    // split. The complete edge was offered first and is either still in
    // this row or was displaced from a full beam.
    if(single && last.steps[0].units()!=1) {
        unsigned at=1;
        while(at+1<last.size && last.steps[at].units()!=1) ++at;
        for(;at;--at) last.steps[at]=last.steps[at-1];
        Step literal{};
        literal.count[0]=1;
        literal.score=last.steps[0].score;
        last.steps[0]=literal;
    }
    out.count=std::min(unsigned(out.paths.size()),last.size);
    for(unsigned i=0;i<out.count;++i) {
        const auto& step=last.steps[i];
        auto& path=out.paths[i];
        path.units=step.units();
        path.score=step.score;
        path.partial=step.partial;
        path.spelling.resize(n+path.units-1+split[n]);
        unsigned pos=unsigned(path.spelling.size()),end=n;
        if(split[n]) path.spelling[--pos]='\'';
        for(auto link=step.from;;link=parents[end][link.rank]) {
            while(end>link.before) path.spelling[--pos]=keys[--end];
            if(!end) break;
            path.spelling[--pos]='\'';
        }
    }
    includeInitials(out,std::string_view(keys,n),split[n]);
    if(out.count) out.gap=out.count==1?32.f:last.steps[0].score-last.steps[1].score;
    return out;
}
} // namespace baizhi::boundaries
