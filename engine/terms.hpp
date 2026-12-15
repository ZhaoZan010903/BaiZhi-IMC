#pragma once
#include "lexicon.hpp"
#include "lookup.hpp"
namespace baizhi {
// Shared by direct conversion, case-sensitive output and the T9 compiler.
// Record offsets in the base dictionary never depend on the order of this list.
struct Term {
    std::string_view code,initials;
    std::wstring_view word;
    bool direct,english;
};
inline constexpr Term terms[]{
#include "../build/terms.inc"
};
inline constexpr LetterIndex<std::size(terms)*2> termIndex([](size_t i) {
    const auto& t=terms[i/2];
    return !t.direct ? std::string_view{} : i%2 ? t.initials : t.code;
});
inline constexpr LetterIndex<std::size(terms)> englishIndex([](size_t i) {
    return terms[i].english ? terms[i].code : std::string_view{};
});
inline void supplement(std::string_view key,std::vector<Candidate>& choices,bool english=true) {
    if(key.size()<3) return;
    for(auto i=termIndex.first(key);i;i=termIndex.next[i]) {
        const auto& t=terms[(i-1)/2];
        if(!english && t.word[0]<128) continue;
        bool full=(i%2)!=0;
        if(key!=(full ? t.code : t.initials)) continue;
        auto item=std::find_if(choices.begin(),choices.end(),[&](const auto& c){return c.text==t.word;});
        if(item!=choices.end()) {
            // A common abbreviation may already occur far down the base list.
            // Keep its original record and the first two regular choices.
            if(item->used==key.size() && !item->corrected) {
                if(item-choices.begin()>2) std::rotate(choices.begin()+2,item,item+1);
                continue;
            }
            choices.erase(item);
        }
        size_t n=(!choices.empty() && choices.front().score>21) ? 1 : 0;
        if(!full) n=std::min<size_t>(n+1,choices.size());
        choices.insert(choices.begin()+n,{std::wstring(t.word),unsigned(key.size()),18.5f});
    }
}
}
