#pragma once
#include <cstdint>
#include <cstring>
#include <string_view>

// All offsets are relative to the start of the mapping. No native pointers or
// size_t in this format, so 32-bit and 64-bit clients share the same file.
namespace baizhi::format {
constexpr char magic[] = "BAIZHIL4";
constexpr unsigned maxInput = 96, maxWord = 48;
// Stored dictionary keys and non-pinyin layouts keep their original limit.
// A free-form pinyin composition can span multiple words without changing
// record sizes or the meaning of offsets in existing learning profiles.
constexpr unsigned maxComposition = 192;
static_assert(maxInput <= maxComposition && maxComposition <= 255);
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
// An optional, read-only accelerator follows the original record area.
// Header::bytes stays the identity of the dictionary used by personal links.
// Keys sharing a bucket are verified against the actual group before use.
constexpr unsigned lookupSlots=1u<<20, groupMask=lookupSlots-1;
struct Index {
    static constexpr uint32_t signature=0x31495a42;
    uint32_t magic,slots,modelBytes,editBytes;
};
constexpr uint32_t indexOffset(uint32_t bytes) {return (bytes+3)&~3u;}
inline unsigned hash(Table table,std::string_view key) {
    auto h=2166136261u^unsigned(table);
    for(auto c:key) h=(h^static_cast<unsigned char>(c))*16777619u;
    h=(h^(h>>16))*0x7feb352du;
    return h^(h>>15);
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
