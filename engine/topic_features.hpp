#pragma once
#include <cstdint>
#include <string_view>

// Feature IDs are collision free for the two-byte Chinese characters used
// here. The trainer and both inference targets must agree on the encoding.
namespace baizhi::topics {
constexpr float singleWeight=.22f;
constexpr float quantization=16.f;
constexpr uint32_t gram(wchar_t left,wchar_t right) {
    return (uint32_t(left)<<16)|uint32_t(right);
}
struct Word {
    uint16_t text,reading;
    uint8_t label,units,letters;
};
}
