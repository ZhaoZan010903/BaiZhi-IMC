#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string_view>

namespace baizhi::repetition {
struct Rule { uint32_t key; char initial; unsigned char confidence; };
#include "repeat.inc"
inline constexpr auto bytes=sizeof(rules)+sizeof(cues)+sizeof(blocked);
static_assert(bytes<=4096);

// Inspect at most four Han characters from the active clause. Do not cross a
// punctuation mark, skipped repair, field boundary or sentence transition.
// -1 leaves the shortlist unchanged. 0 allows first place. 2 permits a hint
// without displacing either of the two most likely ordinary conversions.
template<class Trace>
inline int slot(std::wstring_view text,std::string_view raw,const Trace& past) noexcept {
    if(raw.size()!=1 || text.size()<2 || past.count<2) return -1;
    const auto n=text.size();
    const auto b=text[n-1];
    if(b!=L'不' && b!=L'没' && b!=L'一') return -1;
    unsigned active=0;
    while(active<4 && active<n && active<past.count &&
          past.at(past.count-1-active).clause==past.clause) ++active;
    if(active<2) return -1;

    const uint32_t key=(uint32_t(text[n-2])<<16)|uint32_t(b);
    const auto rule=std::lower_bound(std::begin(rules),std::end(rules),key,
                                      [](Rule r,uint32_t k){return r.key<k;});
    if(rule==std::end(rules) || rule->key!=key || rule->initial!=raw[0]) return -1;
    if(active>=3 && std::binary_search(std::begin(blocked),std::end(blocked),
                                       (uint64_t(text[n-3])<<32)|key)) return -1;
    if(rule->confidence==3) return 0;
    if(rule->confidence==2 && active>=3) {
        const auto cue=[](uint32_t id){return std::binary_search(std::begin(cues),std::end(cues),id);};
        if(cue(uint32_t(text[n-3])) || (active>=4 && cue((uint32_t(text[n-4])<<16)|uint32_t(text[n-3]))))
            return 0;
    }
    return 2;
}
} // namespace baizhi::repetition
