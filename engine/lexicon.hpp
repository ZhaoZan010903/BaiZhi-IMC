#pragma once
#include "format.hpp"
#include "habits.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <string>
#include <vector>
#include <utility>

namespace qing {
struct Hit {
    std::wstring_view text;
    const uint16_t* ids;
    int count;
    float weight;
    uint32_t record;
};

class Lexicon {
    Mapping mapping_;
    const char* base_{};
    const format::Header* head_{};
    const uint32_t* offsets_{};
    struct Node { uint16_t next[26]{}; bool terminal{}; uint32_t letters{}; };
    std::vector<Node> nodes_;
public:
    bool open(const std::wstring& file) {
        using namespace format;
        uint32_t bytes = 0;
        base_ = static_cast<const char*>(mapping_.map(file, 0, bytes));
        head_ = nullptr;
        if (!base_ || bytes < sizeof(Header) + 4) return false;
        auto h = reinterpret_cast<const Header*>(base_);
        if (std::memcmp(h->signature, magic, sizeof magic) != 0 || h->bytes != bytes ||
            h->groups > (bytes - sizeof(Header) - 4) / 4 || !h->syllables || h->syllables > nSyl) return false;
        offsets_ = reinterpret_cast<const uint32_t*>(h + 1);
        nodes_.clear();
        nodes_.reserve(640);
        nodes_.emplace_back();
        for (unsigned i = 0; i < h->syllables; ++i) {
            auto s = h->syllable[i];
            if (s[7] || !s[0]) return false;
            unsigned p = 0;
            for (; *s; ++s) {
                if (*s < 'a' || *s > 'z') return false;
                auto index = *s - 'a';
                if (!nodes_[p].next[index]) {
                    nodes_[p].letters|=1u<<index;
                    nodes_[p].next[index] = static_cast<uint16_t>(nodes_.size());
                    nodes_.emplace_back();
                }
                p = nodes_[p].next[index];
            }
            nodes_[p].terminal = true;
        }
        head_ = h;
        return true;
    }
    explicit operator bool() const { return head_ != nullptr; }
    uint32_t size() const { return head_ ? head_->bytes : 0; }
    std::wstring_view recover(uint32_t offset) const {
        if (!head_ || (offset&1) || offset < offsets_[0] || offset > size()-sizeof(format::Record)) return {};
        auto r = reinterpret_cast<const format::Record*>(base_+offset);
        if (!r->units || r->units>format::maxInput || !r->sounds || r->sounds>format::maxWord ||
            offset+sizeof(*r)+(r->units+r->sounds)*2 > size()) return {};
        return {reinterpret_cast<const wchar_t*>(r+1),r->units};
    }
    // Read the chosen pronunciation, including the correct pronunciation for
    // polyphonic characters. The record is an offset, not a retained pointer.
    std::wstring pronunciation(uint32_t offset, std::wstring_view expected) const {
        auto text = recover(offset);
        if (text.empty() || text != expected) return {};
        auto r = reinterpret_cast<const format::Record*>(base_+offset);
        auto ids = reinterpret_cast<const uint16_t*>(text.data()+text.size());
        std::wstring result;
        for (unsigned i=0; i<r->sounds; ++i) {
            if (ids[i] >= head_->syllables) return {};
            if (i) result += L'\'';
            for (auto s=syllable(ids[i]); *s; ++s) result += wchar_t(*s);
        }
        return result;
    }
    const char* syllable(uint16_t id) const { return head_->syllable[id]; }

    // Bit i represents a complete syllable of length i. The return value
    // includes unfinished prefixes, used when the user is still typing.
    int prefixes(std::string_view s, unsigned& complete, unsigned p=0) const {
        complete = 0;
        int len = 0;
        for (char c : s) {
            if (c < 'a' || c > 'z' || !(p = nodes_[p].next[c - 'a'])) break;
            ++len;
            if (nodes_[p].terminal) complete |= 1u << len;
        }
        return len;
    }
    // Reuse the unchanged part of every possible syllable before an edit.
    // The returned nodes are private to this mapping and this lookup.
    template<class Visit> void spellingEdges(std::string_view s,Visit visit) const {
        uint16_t node=0;
        visit(node,nodes_[node].letters);
        for (char ch:s) {
            if (ch<'a' || ch>'z' || !(node=nodes_[node].next[ch-'a'])) return;
            visit(node,nodes_[node].letters);
        }
    }

private:
    // Validate the group boundaries once. Both exact search and completion
    // scanning can then consume its records by index without a second search.
    std::string_view keyAt(uint32_t index) const {
        using namespace format;
        uint32_t begin=offsets_[index], end=offsets_[index+1];
        if ((begin & 1) || end>head_->bytes || begin>=end || end-begin<sizeof(Group)) return {};
        auto g=reinterpret_cast<const Group*>(base_+begin);
        if (g->bytes>end-begin-sizeof(Group)) return {};
        return {reinterpret_cast<const char*>(g+1),g->bytes};
    }
    template<class Visitor>
    void visitRecords(format::Table table,uint32_t index,Visitor&& visitor) const {
        using namespace format;
        uint32_t begin=offsets_[index], end=offsets_[index+1];
        auto g=reinterpret_cast<const Group*>(base_+begin);
        uint32_t pos = begin + sizeof(Group) + ((g->bytes + 1u) & ~1u);
        for (unsigned i = 0; i < g->count; ++i) {
            if (pos > end || end-pos < sizeof(Record)) return;
            auto r = reinterpret_cast<const Record*>(base_ + pos);
            pos += sizeof(Record) + (r->units + r->sounds) * 2;
            if (pos > end || !r->units || r->sounds > maxWord ||
                (!r->sounds && table != Next)) return;
            auto str = reinterpret_cast<const wchar_t*>(r+1);
            auto ids = reinterpret_cast<const uint16_t*>(str + r->units);
            for (unsigned j=0; j<r->sounds; ++j) if (ids[j] >= head_->syllables) return;
            uint32_t id=static_cast<uint32_t>(reinterpret_cast<const char*>(r)-base_);
            if (!visitor(Hit{{str, r->units}, ids, r->sounds, r->weight / 1024.f,id})) return;
        }
    }

public:
    // Scan a bounded window after the upper bound of the typed prefix.
    template<class Visitor>
    void completions(std::string_view prefix, Visitor&& visitor) const {
        using namespace format;
        if (prefix.size()<4 || !head_) return;
        auto bin=bucket(Full,prefix);
        uint32_t lo=head_->start[bin], hi=head_->start[bin+1], limit=hi;
        if (lo>=hi || hi>head_->groups) return;
        while (lo<hi) {
            auto mid=lo+(hi-lo)/2;
            if (keyAt(mid)<=prefix) lo=mid+1;
            else hi=mid;
        }
        for (auto end=std::min(limit,lo+36);lo<end;++lo) {
            auto key=keyAt(lo);
            if (!key.starts_with(prefix)) break;
            if (key.size()>prefix.size()+8) continue;
            visitRecords(Full,lo,[&](Hit hit) {
                visitor(hit,key.size()-prefix.size());
                return false;
            });
        }
    }

    template<class Visitor>
    void visit(format::Table table, std::string_view key, Visitor&& visitor) const {
        if (!head_ || key.empty()) return;
        unsigned bin=format::bucket(table,key);
        uint32_t lo=head_->start[bin], hi=head_->start[bin+1];
        if (hi>head_->groups) return;
        while (lo<hi) {
            auto mid=lo+(hi-lo)/2;
            int cmp=keyAt(mid).compare(key);
            if (cmp<0) lo=mid+1;
            else if (cmp>0) hi=mid;
            else {
                visitRecords(table,mid,visitor);
                return;
            }
        }
    }
};

// Four-way buckets store only a fingerprint and a small, saturating counter.
// Updates use aligned atomic operations across all processes using the mapping.
class Preferences {
    Mapping storage_;
    static constexpr unsigned slots = 4096;
    LONG* data_{};
    static uint32_t fingerprint(std::string_view code, std::wstring_view text) {
        uint32_t h = 2166136261u;
        for (char c : code) h = (h ^ c) * 16777619u;
        for (auto c : text) h = (h ^ c) * 16777619u;
        return (h ^ (h >> 16)) | 0x80000000u;
    }
    static constexpr unsigned tag = 0xffffff00u;
public:
    void open(std::wstring path) {
        data_ = nullptr;
        if (path == L":disabled:") return;
        if (path.empty()) path=userFile(L"ranking-v1.bin");
        if (path.empty()) return;
        uint32_t ignored{};
        data_ = static_cast<LONG*>(storage_.map(path, slots * sizeof(LONG), ignored));
    }
    void clear() { if(data_) for(unsigned i=0;i<slots;++i) InterlockedExchange(data_+i,0); }
    void forget(std::string_view code,std::wstring_view text) {
        if(!data_) return;
        auto h=fingerprint(code,text);
        auto g=data_+(h%(slots/4))*4;
        for(int i=0;i<4;++i) {
            auto old=static_cast<volatile LONG*>(g)[i];
            if((unsigned(old)&tag)==(h&tag)) InterlockedCompareExchange(g+i,0,old);
        }
    }
    float bonus(std::string_view code, std::wstring_view text) const {
        if (!data_) return 0;
        auto h = fingerprint(code, text);
        const volatile LONG* group = data_ + (h % (slots / 4)) * 4;
        for (int i = 0; i < 4; ++i) {
            uint32_t entry = group[i];
            if ((entry & tag) == (h & tag)) return std::min(5.f, (entry & 255) * 0.36f);
        }
        return 0;
    }
    void learn(std::string_view code, std::wstring_view text, bool deliberate) {
        if (!data_ || code.empty()) return;
        auto h = fingerprint(code, text);
        LONG* group = data_ + (h % (slots / 4)) * 4;
        for (int attempt=0; attempt<3; ++attempt) {
            int index = 0;
            unsigned count = 256;
            uint32_t old = 0;
            for (int i=0; i<4; ++i) {
                uint32_t v = static_cast<volatile LONG*>(group)[i];
                if ((v & tag) == (h & tag)) { index = i; old = v; count = v & 255; break; }
                if ((v & 255) < count) { count = v & 255; index = i; old = v; }
            }
            unsigned n = ((old & tag) == (h & tag)) ? count : 0;
            uint32_t v = (h & tag) | std::min(255u, n + (deliberate ? 9u : 1u));
            if (static_cast<uint32_t>(InterlockedCompareExchange(group + index, v, old)) == old) break;
        }
    }
};

struct Candidate {
    std::wstring text;
    unsigned used; // raw ASCII bytes consumed, including apostrophes
    float score;
    uint32_t record = 0;
    bool corrected : 1 = false;
    bool transient : 1 = false; // Dynamic values such as the current time must not be learned.
    uint8_t correctedTail = 0; // Raw bytes in a learned phrase's corrected final piece.
    uint16_t trendOffset = UINT16_MAX; // Separate from learned qing.lex record IDs.
    bool suggested = false; // Never feed a supplemental suggestion back into the base ranker.
    // All typed syllables match a dictionary entry. 'used' alone cannot
    // distinguish this from a completion, abbreviation or corrected spelling.
    bool exact = false;
};
std::wstring spaced(const Lexicon&, std::string_view);
std::wstring correctedReading(const Lexicon&, const Candidate&);
std::wstring candidateReading(const Lexicon&, const Candidate&, std::string_view raw);
class AdaptiveRanker;
std::vector<Candidate> decode(const Lexicon&, const Preferences&, const Habits&, std::string_view,
                              std::wstring_view, std::wstring* reading = nullptr,
                              bool typoCorrections = true, bool fuzzy = true, bool longSentences = true,
                              std::string_view priorReading = {}, const AdaptiveRanker* model = nullptr);
}
