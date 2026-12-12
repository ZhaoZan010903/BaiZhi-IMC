#pragma once
#include "lexicon.hpp"

namespace qing {
namespace trend_data {
struct Entry {
    uint16_t offset,word;
    uint8_t length,prefix; // prefix == 0 means initials; never complete these.
};
#include "../build/trends.inc"
inline std::string_view key(const Entry& row) {return {codes+row.offset,row.length};}
inline std::wstring_view text(const Entry& row) {return words+row.word;}
}

// Top two exact matches, or one spelling completion after two syllables.
// A sorted, read-only table is shared by processes. There is no per-session
// dictionary allocation, disk access, timer or network request here.
inline void addTrends(std::string_view raw,std::vector<Candidate>& choices,
                      const Preferences& prefs,const Habits& habits,std::wstring_view previous) {
    using namespace trend_data;
    if (raw.size()<3 || raw.size()>format::maxInput) return;
    auto it=std::lower_bound(std::begin(trend_data::index),std::end(trend_data::index),raw,
        [](const Entry& row,std::string_view s){return key(row)<s;});
    auto affinity=[&](std::wstring_view word) {
        return prefs.bonus(raw,word)+habits.boost(raw,word,previous);
    };
    struct Match {std::wstring_view word; float weight; bool full,exact;};
    Match best[2]{};
    for(unsigned seen=0;it!=std::end(trend_data::index) && seen<16;++it,++seen) {
        auto code=key(*it);
        if (!code.starts_with(raw)) break;
        bool exact=raw.size()==code.size();
        if (!exact && (!it->prefix || raw.size()<it->prefix || code.size()>raw.size()+16)) continue;
        auto word=text(*it);
        if (best[0].word==word || best[1].word==word) continue;
        auto rating=affinity(word);
        Match hit{word,rating,bool(it->prefix),exact};
        auto better=[](const Match& a,const Match& b) {
            if (b.word.empty()) return true;
            if (a.exact!=b.exact) return a.exact;
            if (a.weight!=b.weight) return a.weight>b.weight;
            return a.full && !b.full;
        };
        if (better(hit,best[0])) { best[1]=best[0];best[0]=hit; }
        else if (better(hit,best[1])) best[1]=hit;
    }
    if (best[0].word.empty()) return;
    size_t slot=0;
    if (!choices.empty() && choices.front().text!=best[0].word) {
        const auto& current=choices.front();
        const bool known=current.used==raw.size() && current.record && !current.corrected;
        const auto score=affinity(current.text);
        const bool learned=best[0].weight>=3 && best[0].weight>score;
        // Preserve a user's preferred conversion and real vocabulary on short
        // codes. An exact term may replace a weak assembled sentence.
        if (!learned && (score>0 || known || current.score>=18.5f || !best[0].full || !best[0].exact))
            slot=best[0].exact ? 1 : std::min<size_t>(2,choices.size());
    }
    for (auto& hit:best) {
        if (hit.word.empty() || (!hit.exact && &hit!=best)) break;
        auto pos=std::find_if(choices.begin(),choices.end(),[&](const Candidate& c){return c.text==hit.word;});
        if (pos!=choices.end()) {
            // Do not lose the pronunciation or the offset of an existing word.
            if (pos->used==raw.size() && !pos->corrected) {
                size_t old=size_t(pos-choices.begin());
                if (old>slot) std::rotate(choices.begin()+slot,pos,pos+1);
                slot=std::min(old,slot)+1;
                continue;
            }
            choices.erase(pos);
            slot=std::min(slot,choices.size());
        }
        choices.insert(choices.begin()+slot,{std::wstring(hit.word),unsigned(raw.size()),18.f+hit.weight});
        ++slot;
    }
}
}
