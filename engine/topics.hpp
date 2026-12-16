#pragma once
#include "modes.hpp"
#include "lexicon.hpp"
#include "phonetic.hpp"
#include "topic_features.hpp"
#include <array>
#include <cmath>
#include <iterator>

namespace baizhi::topics {
using Text=std::wstring_view;
using Code=std::string_view;
struct Dialogue {Text cue,reply;Code spelling;};
#include "../build/topics.inc"
static_assert(std::size(weights)==count*std::size(features));
static_assert(std::size(offsets)==phonetic::buckets+1 && std::size(labelKeys)==count);
constexpr unsigned turns=6;
constexpr unsigned maxUnits=160;
inline Text text(const Word& word) {return {characters+word.text,word.units};}
inline Code spelling(const Word& word) {return {parts+word.reading,word.letters};}
inline std::wstring reading(unsigned index) {
    auto code=spelling(words[index]);
    return {code.begin(),code.end()};
}

// Each commitment updates logits. No feature extraction or classification
// runs while traversing candidate pages. Only compact topic scores survive a
// sentence boundary, never the text or a transcript of an earlier sentence.
class Trace {
    using Scores=std::array<float,count>;
    Scores sum_{},active_{},history_{};
    std::array<Scores,turns> completed_{};
    float norm_{},pairs_{};
    wchar_t last_{};
    unsigned head_{};
    static constexpr float decay=.95f;
    bool add(uint32_t feature,float coefficient) {
        auto row=std::lower_bound(std::begin(features),std::end(features),feature);
        if(row==std::end(features) || *row!=feature) return false;
        auto values=weights+size_t(row-features)*count;
        for(unsigned i=0;i<count;++i) sum_[i]+=values[i]*coefficient;
        norm_+=coefficient*coefficient;
        return true;
    }
    float scale() const {return 1.f/(quantization*std::sqrt(std::max(1.f,norm_)));}
    Scores classify() const {
        Scores out{};
        if(pairs_<.45f) return out;
        const auto top=std::max_element(sum_.begin(),sum_.end());
        const auto factor=scale();
        const float high=*top*factor;
        if(high<3.6f) return out;
        // For ambiguous cues keep both labels, but only as secondary hints.
        float next=0;
        for(auto it=sum_.begin();it!=sum_.end();++it) if(it!=top) next=std::max(next,*it*factor);
        if(high-next>=1.4f) out[top-sum_.begin()]=std::min(high,8.f);
        else for(unsigned i=0;i<count;++i) if(sum_[i]*factor>=high-1.4f) out[i]=3.5f;
        return out;
    }
public:
    void append(Text word) {
        for(auto c:word) {
            for(auto& v:sum_) v*=decay;
            norm_*=decay*decay;
            pairs_*=decay;
            add(c,singleWeight);
            if(last_ && add(gram(last_,c),1.f)) pairs_+=1.f;
            last_=c;
        }
        active_=classify();
        for(unsigned i=0;i<count;++i) active_[i]=std::max(active_[i],history_[i]*.8f);
    }
    void close() {
        completed_[head_]=classify();
        history_={};
        float weight=1.f;
        for(unsigned turn=0;turn<turns;++turn) {
            auto& row=completed_[(head_+turns-turn)%turns];
            for(unsigned i=0;i<count;++i) history_[i]=std::max(history_[i],row[i]*weight);
            weight*=.9f;
        }
        head_=(head_+1)%turns;
        sum_={};norm_=pairs_=0;last_=0;
        active_=history_;
    }
    // Unfiltered logit for the replay tool. Decisions always use score().
    float logit(unsigned i) const {return sum_[i]*scale();}
    float score(unsigned i) const {return active_[i];}
    // A stable key for personal topic transfer, never an ID derived from
    // text. Ignore weak or conflicting evidence at write and lookup time.
    unsigned label() const {
        auto best=std::max_element(active_.begin(),active_.end());
        if(*best<4.8f) return 0;
        for(auto p=active_.begin();p!=active_.end();++p) if(p!=best && *p>*best-1.f) return 0;
        return labelKeys[best-active_.begin()];
    }
};

struct Hit {
    uint16_t id{};
    phonetic::Match kind=phonetic::None;
    float affinity{},score{};
    explicit operator bool() const {return kind!=phonetic::None;}
    Text word() const {return text(words[id]);}
};

// Only two possible second letters for a known reading, so even mixed
// spellings normally visit fewer than ten rows. No per-key scan of the table.
inline Hit lookup(Code raw,const Trace* trace) {
    if(raw.size()<2 || (!trace && raw.size()<4) || raw.front()<'a' || raw.front()>'z') return {};
    const auto key=phonetic::bucket(raw);
    if(key>=phonetic::buckets) return {};
    Hit best;
    for(unsigned i=offsets[key];i<offsets[key+1];++i) {
        const auto& row=words[ids[i]];
        const float affinity=trace?trace->score(row.label):0;
        if(!affinity && (row.units<3 || raw.size()<row.units || (row.units==3 && raw.size()+2<row.letters))) continue;
        auto kind=phonetic::match(raw,spelling(row));
        if(!kind) continue;
        if(kind==phonetic::Prefix && (affinity<1.f || row.units<3 || raw.size()<2)) continue;
        if(kind==phonetic::Mixed && affinity<1.f && row.units<4) continue;
        if(kind==phonetic::Full && !affinity && row.units==2) continue;
        float score=(kind==phonetic::Full?24.f:kind==phonetic::Mixed?12.f:0.f)+
                     affinity-.09f*row.units;
        if(!best || score>best.score) best={ids[i],kind,affinity,score};
    }
    return best;
}

// A complete, verified reading may break ties between homophones. Incomplete
// suggestions are passed to the usual (one-slot) recommendation policy.
inline Hit augment(Code raw,const Trace* trace,unsigned flags,std::vector<Candidate>& pool,
                   const Preferences& prefs,const Habits& habits,Text previous) {
    auto hit=lookup(raw,trace);
    if(!hit || hit.kind==phonetic::Prefix) return hit;
    auto word=hit.word();
    auto same=std::find_if(pool.begin(),pool.end(),[&](const auto& c){return c.text==word;});
    const bool full=hit.kind==phonetic::Full;
    if(!full && hit.affinity && word.size()<4) return hit;
    const auto size=unsigned(raw.size());
    auto learned=prefs.forReading(habits,raw,previous);
    const bool found=same!=pool.end();
    const bool exists=found && same->used==size && !same->corrected;
    // A spelling already offered by the regular or supplemental dictionary
    // keeps its position unless actual context supports moving it.
    if(!full && exists && !hit.affinity && !same->path) return {};
    bool first=pool.empty() || (found && same==pool.begin());
    if(!first) {
        const auto& old=pool.front();
        const bool exact=old.exact || (old.record && !old.corrected && old.used==size && !full && hit.affinity<5.f);
        const bool confident=hit.affinity>=4.2f && !(flags&Modes::Cautious);
        const bool specific=full ? word.size()>=3 || confident : confident && word.size()>=4;
        if(!old.transient && (specific || (!full && word.size()>=5)) && (!exact || (full && confident))) {
            auto prior=learned(old.text);
            first=prior<=0 || learned(word)>prior+1;
        }
    }
    if(!first && exists && !hit.affinity && !same->path) return {};
    const bool assembled=trace && pool.size()>1 && pool[1].path && !pool[1].record;
    const auto slot=first?0u:std::min<unsigned>(unsigned(pool.size()),
        (full || hit.affinity || assembled) && !(flags&Modes::Cautious) ? 1u:2u);
    if(exists) {
        if(full) {
            same->exact=true;
            if(!same->record) same->topicId=hit.id;
        }
        if(size_t(same-pool.begin())>slot) std::rotate(pool.begin()+slot,same,same+1);
    } else {
        if(found) pool.erase(same);
        Candidate add{std::wstring(word),size,full?17.f:13.f};
        add.exact=full;
        if(full) add.topicId=hit.id;
        pool.insert(pool.begin()+std::min<size_t>(slot,pool.size()),std::move(add));
    }
    return {};
}
} // namespace baizhi::topics
