#pragma once
#include <cstdint>
#include <cstring>
#include <string_view>

// All offsets are relative to the start of the mapping. No native pointers or
// size_t in this format, so 32-bit and 64-bit clients share the same file.
namespace baizhi::format {
constexpr char magic[] = "BAIZHIL4";
constexpr unsigned maxInput = 96, maxWord = 48;
constexpr int nSyl = 512;
enum Table : unsigned { Full, Short, Next, Tables };
constexpr unsigned fullBuckets = 27 * 27 * 27;
constexpr unsigned shortBuckets = 27 * 27;
constexpr unsigned nextBuckets = 1024;
constexpr unsigned buckets = fullBuckets + shortBuckets + nextBuckets;
struct Header {
    char signature[sizeof(magic)]{};
    char syllable[nSyl][8]{};
    uint32_t bytes{}, entries{}, groups{}, syllables{};
    uint32_t start[buckets + 1]{};
};
static_assert(sizeof(wchar_t) == 2);
inline unsigned bucket(Table table, std::string_view key) {
    if (table == Next) {
        uint16_t first = 0;
        if (key.size() >= 2) std::memcpy(&first, key.data(), 2);
        return fullBuckets + shortBuckets + (first % nextBuckets);
    }
    auto letter = [&](size_t i) -> unsigned {
        return i < key.size() && key[i] >= 'a' && key[i] <= 'z' ? key[i] - 'a' + 1 : 0;
    };
    unsigned p = letter(0) * 27 + letter(1);
    return table == Short ? fullBuckets + p : p * 27 + letter(2);
}
struct Group { uint16_t bytes, count; }; // key bytes, then align to 2
struct Record {
    uint16_t weight;  // log2(frequency + 1) * 1024
    uint8_t units;    // UTF-16 code units
    uint8_t sounds;   // number of uint16_t syllable ids following the text
};
inline std::string_view asBytes(std::wstring_view text) {
    return {reinterpret_cast<const char*>(text.data()), text.size() * 2};
}
}
