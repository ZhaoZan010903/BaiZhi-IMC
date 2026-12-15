#pragma once
#include <cstdint>

// Feature IDs are collision free for the two-byte Chinese characters used
// here. The trainer and both inference targets must agree on the encoding.
namespace baizhi::topics {
constexpr float singleWeight=.22f;
constexpr float quantization=16.f;
constexpr uint32_t gram(wchar_t left,wchar_t right) {
    return (uint32_t(left)<<16)|uint32_t(right);
}
constexpr unsigned buckets=26*26;
constexpr unsigned bucket(char a,char b) { return (a-'a')*26u+(b-'a'); }
struct Word {
    uint16_t text,reading;
    uint8_t label,units,letters;
};
}
