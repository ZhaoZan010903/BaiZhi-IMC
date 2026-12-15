#pragma once
#include <cstdint>
#include <string_view>

namespace baizhi {
// All three auxiliary dictionaries are queried on every keystroke. Hash
// their first two letters at compile time, preserving source order within
// each bucket. Always check the complete key after a bucket hit.
template<size_t N> struct LetterIndex {
    static_assert(N<65536);
    uint16_t heads[256]{},next[N+1]{};
    static constexpr unsigned bucket(std::string_view key) {
        return (unsigned(key[0])*31u+unsigned(key[1]))&255u;
    }
    template<class Get> constexpr LetterIndex(Get key) {
        for (size_t i=N;i;--i) {
            std::string_view code=key(i-1);
            if (code.size()<2) continue;
            auto& head=heads[bucket(code)];
            next[i]=head;
            head=uint16_t(i);
        }
    }
    unsigned first(std::string_view key) const {return key.size()<2 ? 0 : heads[bucket(key)];}
};
}
