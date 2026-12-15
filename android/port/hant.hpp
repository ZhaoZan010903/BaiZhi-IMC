#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>

namespace baizhi::hant {
struct Rule { uint16_t offset, length; };
#include "hant.inc"

// Longest forward phrase first. Preserve unrecognized text (including UTF-16
// surrogate pairs) and evaluate CLDR context against the original spelling.
inline std::u16string convert(std::u16string_view input) {
    constexpr std::u16string_view digits=u"零一二三四五六七八九十百千万亿两";
    std::u16string output;
    output.reserve(input.size());
    for (size_t i=0; i<input.size();) {
        auto rest=input.substr(i);
        const auto c=rest.front();
        const auto next=rest.size()>1 ? rest[1] : u'\0';
        std::u16string_view mapped;
        if (i && digits.find(input[i-1])!=digits.npos) {
            if (c==u'余') mapped=u"餘";
            else if (rest.starts_with(u"海里")) mapped=u"海里";
            else if (c==u'斗') mapped=u"斗";
            else if (c==u'只') mapped=u"隻";
            else if (c==u'出' && next==u'戏') mapped=u"齣";
        }
        if (c==u'周' && digits.find(next)!=digits.npos) mapped=u"週";
        if (c==u'丰' && std::u16string_view(u"度情茸姿神采").find(next)!=digits.npos) mapped=u"丰";
        if (mapped.empty() && c>=0x3400 && c<=0x9fff) {
            auto r=std::lower_bound(std::begin(rules),std::end(rules),c,
                [](Rule row,char16_t key){return pool[row.offset]<key;});
            for (; r!=std::end(rules) && pool[r->offset]==c; ++r) {
                const auto* source=pool+r->offset;
                if (rest.starts_with(std::u16string_view(source,r->length))) {
                    mapped={source+r->length,r->length};
                    break;
                }
            }
        }
        if (mapped.empty()) mapped=rest.substr(0,1);
        output+=mapped;
        i+=mapped.size(); // Forward rules have equal UTF-16 input and output lengths.
    }
    return output;
}
} // namespace baizhi::hant
