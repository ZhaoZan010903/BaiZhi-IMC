#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string_view>

namespace baizhi::emoji_data {
// Only this read-only table and its keys are needed to name an icon in the
// popup. Keep UI code independent of the lexicon and user-history mappings.
struct Icon {const wchar_t* glyph;unsigned group;const char* keywords;const wchar_t* name;};
inline constexpr Icon icons[]{
#include "emoji.inc"
};
#include "emoji_index.inc"
static_assert(std::size(glyphOrder)==std::size(icons));
static_assert(std::size(tokenOffsets)==26+26*26+1 &&
              tokenOffsets[std::size(tokenOffsets)-1]==std::size(tokenIcons));

// Numbers persisted in recent-Emoji lists are one-based source positions.
// The reverse index is sorted by UTF-16 units on both supported platforms.
inline unsigned indexOf(std::wstring_view glyph) {
    const auto pos=std::lower_bound(std::begin(glyphOrder),std::end(glyphOrder),glyph,
        [](auto i,auto key){return icons[i].glyph<key;});
    return pos!=std::end(glyphOrder) && glyph==icons[*pos].glyph ? unsigned(*pos)+1 : 0;
}
inline std::wstring_view nameOf(std::wstring_view glyph) {
    auto i=indexOf(glyph);
    return i ? std::wstring_view(icons[i-1].name) : std::wstring_view{};
}
inline unsigned tokenBucket(std::string_view key) {
    const unsigned invalid=unsigned(std::size(tokenOffsets))-1;
    if (key.empty() || key[0]<'a' || key[0]>'z') return invalid;
    unsigned first=key[0]-'a';
    if (key.size()==1) return first;
    return key[1]>='a' && key[1]<='z' ? 26+26*first+unsigned(key[1]-'a') : invalid;
}
}
