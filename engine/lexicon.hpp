#pragma once
#include "format.hpp"
#include "edit_filter.hpp"
#include "sequence.hpp"
#include "habits.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>
#include <utility>

namespace baizhi {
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
    const uint32_t* index_{};
    const sequence::Weights* model_{};
    const sequence::Usage* usage_{};
    sequence::Spoken speech_{};
    const forecast::Table* forecast_{};
    const distribution::Model* distribution_{};
    const sparse::Table* sparse_{};
    const sequence::Writing* expanded_{};
    const phoneme::Model* reader_{};
    const listener::Model* listener_{};
    const continuation::Table* continuations_{};
    const lexlinks::Table* links_{};
    const correction::EditFilter* filter_{};
    struct Node { uint16_t next[26]{}; bool terminal{}; uint32_t letters{}; };
    std::vector<Node> nodes_;
public:
    bool open(const std::wstring& file) {
        using namespace format;
        uint32_t bytes = 0;
        base_ = static_cast<const char*>(mapping_.map(file, 0, bytes));
        head_ = nullptr;
        index_=nullptr;
        model_=nullptr;
        usage_=nullptr;
        speech_={};
        forecast_=nullptr;
        distribution_=nullptr;
        sparse_=nullptr;
        expanded_=nullptr;
        reader_=nullptr;
        listener_=nullptr;
        continuations_=nullptr;
        links_=nullptr;
        filter_=nullptr;
        if (!base_ || bytes < sizeof(Header) + 4) return false;
        auto h = reinterpret_cast<const Header*>(base_);
        if (std::memcmp(h->signature, magic, sizeof magic) != 0 || h->bytes>bytes || h->bytes<sizeof(Header)+4 ||
            h->groups>(h->bytes-sizeof(Header)-4)/4 || !h->syllables || h->syllables>nSyl) return false;
        offsets_=reinterpret_cast<const uint32_t*>(h+1);
        if(offsets_[0]!=sizeof(Header)+4*(h->groups+1) || offsets_[h->groups]!=h->bytes) return false;
        if(h->bytes!=bytes) {
            const auto offset=indexOffset(h->bytes);
            if(bytes<offset+sizeof(Index)+lookupSlots*4) return false;
            auto extra=reinterpret_cast<const Index*>(base_+offset);
            if(extra->magic!=Index::signature || extra->slots!=lookupSlots ||
               (extra->modelBytes!=sizeof(sequence::Weights) && extra->modelBytes!=sizeof(sequence::LegacyBundle) &&
                extra->modelBytes!=sequence::bundle092 && extra->modelBytes!=sequence::readerBundle &&
                extra->modelBytes!=sequence::listenerBundle && extra->modelBytes!=sequence::continuationBundle &&
                extra->modelBytes!=sizeof(sequence::Bundle)) ||
               extra->editBytes!=sizeof(correction::EditFilter) || h->groups>groupMask ||
               bytes!=offset+sizeof(Index)+lookupSlots*4+extra->modelBytes+extra->editBytes) return false;
            index_=reinterpret_cast<const uint32_t*>(extra+1);
            model_=reinterpret_cast<const sequence::Weights*>(index_+lookupSlots);
            if(extra->modelBytes>=sizeof(sequence::LegacyBundle)) {
                const auto* bytes=reinterpret_cast<const char*>(model_);
                usage_=reinterpret_cast<const sequence::Usage*>(bytes+sizeof(sequence::Weights));
                speech_.base=reinterpret_cast<const sequence::Original*>(bytes+sizeof(sequence::Weights)+sizeof(sequence::Usage));
                if(extra->modelBytes>=sequence::bundle092) {
                    auto* writing=reinterpret_cast<const sequence::Writing*>(bytes+sizeof(sequence::LegacyBundle));
                    if(!writing->info.valid()) return false;
                    speech_.writing=writing;
                    expanded_=reinterpret_cast<const sequence::Writing*>(bytes+offsetof(sequence::Bundle,expanded));
                    if(!expanded_->info.valid()) return false;
                    forecast_=reinterpret_cast<const forecast::Table*>(bytes+sizeof(sequence::LegacyBundle)+sizeof(sequence::Writing));
                    if(!forecast_->info.valid()) return false;
                    distribution_=reinterpret_cast<const distribution::Model*>(bytes+offsetof(sequence::Bundle,distribution));
                    if(!distribution_->header.valid()) return false;
                    sparse_=reinterpret_cast<const sparse::Table*>(bytes+offsetof(sequence::Bundle,conditional));
                    if(!sparse_->info.valid()) return false;
                    if(extra->modelBytes>=sequence::readerBundle) {
                        reader_=reinterpret_cast<const phoneme::Model*>(bytes+sequence::bundle092);
                        if(!reader_->valid()) return false;
                    }
                    if(extra->modelBytes>=sequence::listenerBundle) {
                        listener_=reinterpret_cast<const listener::Model*>(bytes+sequence::readerBundle);
                        if(!listener_->valid(*reader_)) return false;
                    }
                    if(extra->modelBytes>=sequence::continuationBundle) {
                        continuations_=reinterpret_cast<const continuation::Table*>(bytes+sequence::listenerBundle);
                        if(!continuations_->valid(listener_->info.dictionary)) return false;
                    }
                    if(extra->modelBytes==sizeof(sequence::Bundle)) {
                        links_=reinterpret_cast<const lexlinks::Table*>(bytes+sequence::continuationBundle);
                        if(!links_->info.valid()) return false;
                    }
                }
            }
            filter_=reinterpret_cast<const correction::EditFilter*>(base_+offset+sizeof(Index)+lookupSlots*4+extra->modelBytes);
        }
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
    const sequence::Weights* model() const {return head_ ? model_:nullptr;}
    const sequence::Usage* usage() const {return head_ ? usage_:nullptr;}
    const sequence::Spoken* spoken() const {
        return usage()?&speech_:nullptr;
    }
    const sequence::Writing* writing() const { return head_?speech_.writing:nullptr; }
    const sequence::Writing* expandedWriting() const {return head_?expanded_:nullptr;}
    const phoneme::Model* reader() const {return head_?reader_:nullptr;}
    const listener::Model* listenerModel() const {return head_?listener_:nullptr;}
    const continuation::Table* continuations() const {return head_?continuations_:nullptr;}
    const lexlinks::Table* lexlinksModel() const {return head_?links_:nullptr;}
    const forecast::Table* forecastModel() const { return head_?forecast_:nullptr; }
    const distribution::Model* wordRelations() const {return head_?distribution_:nullptr;}
    const sparse::Table* conditionalModel() const {return head_?sparse_:nullptr;}
    correction::Sites edits(std::string_view key,correction::Scope scope) const {
        return head_ && filter_ ? filter_->match(key,scope) : correction::Sites{};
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
        if ((begin & 1) || begin<offsets_[0] || end>head_->bytes || begin>=end || end-begin<sizeof(Group)) return {};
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
        if (lo>=hi || hi>head_->groups) return;
        if (hi-lo==1) {
            if(keyAt(lo)==key) visitRecords(table,lo,visitor);
            return;
        }
        if(index_) {
            using namespace format;
            auto value=format::hash(table,key);
            unsigned slot=value&groupMask;
            // Cap probes even for a malformed table. Fall through to the
            // sorted records if the compiler encountered a long collision chain.
            for(unsigned step=1;step<=32;++step) {
                auto item=index_[slot];
                if(!item) return;
                auto id=(item&groupMask)-1;
                if(!((value^item)&~groupMask) && id>=lo && id<hi && keyAt(id)==key) {
                    visitRecords(table,id,visitor);
                    return;
                }
                slot=(slot+step)&groupMask;
            }
        }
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
    static constexpr unsigned tag = 0xffffff00u;
public:
    void open(const std::wstring& profile) {
        using Rows=LONG[slots];
        auto rows=profileMap<Rows>(storage_,profile,L"ranking-v1.bin",L"");
        data_=rows ? *rows : nullptr;
    }
    void clear() { if(data_) for(unsigned i=0;i<slots;++i) InterlockedExchange(data_+i,0); }
    void forget(std::string_view code,std::wstring_view text) {
        if(!data_) return;
        auto h=SelectionKey(code).word(text);
        auto g=data_+(h%(slots/4))*4;
        for(int i=0;i<4;++i) {
            auto old=LONG(sharedRead(g[i]));
            if((unsigned(old)&tag)==(h&tag)) InterlockedCompareExchange(g+i,0,old);
        }
    }
    auto forReading(const Habits& habits,std::string_view code,std::wstring_view previous) const {
        SelectionKey key(code);
        auto context=habits.bias(key,previous);
        return [this,key,context](std::wstring_view text) {
            if(!data_ && !context.paired && !context.recent) return 0.f;
            auto id=key.word(text);
            return bonus(id)+context.score(id);
        };
    }
    float bonus(std::string_view code, std::wstring_view text) const {
        return data_ ? bonus(SelectionKey(code).word(text)) : 0.f;
    }
private:
    float bonus(uint32_t h) const {
        if (!data_) return 0;
        const LONG* group = data_ + (h % (slots / 4)) * 4;
        for (int i = 0; i < 4; ++i) {
            uint32_t entry = sharedRead(group[i]);
            if ((entry & tag) == (h & tag)) return std::min(5.f, (entry & 255) * 0.36f);
        }
        return 0;
    }
public:
    void learn(std::string_view code, std::wstring_view text, bool deliberate) {
        if (!data_ || code.empty()) return;
        auto h = SelectionKey(code).word(text);
        LONG* group = data_ + (h % (slots / 4)) * 4;
        for (int attempt=0; attempt<3; ++attempt) {
            int index = 0;
            unsigned count = 256;
            uint32_t old = 0;
            for (int i=0; i<4; ++i) {
                uint32_t v = sharedRead(group[i]);
                if ((v & tag) == (h & tag)) { index = i; old = v; count = v & 255; break; }
                if ((v & 255) < count) { count = v & 255; index = i; old = v; }
            }
            unsigned n = ((old & tag) == (h & tag)) ? count : 0;
            uint32_t v = (h & tag) | std::min(255u, n + (deliberate ? 9u : 1u));
            if (static_cast<uint32_t>(InterlockedCompareExchange(group + index, v, old)) == old) break;
        }
    }
};

// Only assembled paths own this payload. Do not pass a generated sentence
// off as one dictionary record. An empty records array disables persistence.
struct WordPath {
    std::wstring display;
    std::array<uint32_t,8> records{};
};
struct Candidate {
    std::wstring text;
    unsigned used; // raw ASCII bytes consumed, including apostrophes
    float score;
    uint32_t record = 0;
    bool corrected : 1 = false;
    bool transient : 1 = false; // Dynamic values such as the current time must not be learned.
    uint8_t correctedTail = 0; // Raw bytes in a learned phrase's corrected final piece.
    uint16_t trendOffset = UINT16_MAX; // Separate from learned baizhi.lex record IDs.
    bool suggested = false; // Never feed a supplemental suggestion back into the base ranker.
    // All typed syllables match a dictionary entry. 'used' alone cannot
    // distinguish this from a completion, abbreviation or corrected spelling.
    bool exact = false;
    uint16_t topicId = UINT16_MAX; // An independent, fully typed reading in the local phrase index.
    std::shared_ptr<const WordPath> path{};
    // Reconstruct only verified dictionary paths. Never persist an edit,
    // partial path, or synthetic completion as an ordinary phrase.
    unsigned records(const Lexicon& lex,std::array<uint32_t,8>& pieces) const {
        if(corrected || correctedTail || transient || text.empty()) return 0;
        if(record && lex.recover(record)==text) {pieces[0]=record;return 1;}
        if(!path) return 0;
        std::wstring_view rest=text;
        unsigned n=0;
        for(auto id:path->records) {
            if(!id) break;
            auto part=lex.recover(id);
            if(part.empty() || !rest.starts_with(part)) return 0;
            pieces[n++]=id;
            rest.remove_prefix(part.size());
        }
        return rest.empty()?n:0;
    }
};
std::wstring spaced(const Lexicon&, std::string_view);
std::wstring correctedReading(const Lexicon&, const Candidate&);
std::wstring candidateReading(const Lexicon&, const Candidate&, std::string_view raw);
class AdaptiveRanker;
// Read-only scoring of proposed words against the last *committed* state.
// Decoding cannot advance the GRU or learn from its own hypotheses.
struct DecodeContext {
    const void* source{};
    float (*evaluate)(const void*,std::wstring_view,bool){};
    float operator()(std::wstring_view word,bool first) const {
        return evaluate?evaluate(source,word,first):0.f;
    }
};
namespace forecast {struct Trace;}
struct DecodeCache;
struct DecodeOptions {
    bool typoCorrections=true,fuzzy=true,longSentences=true,contextModel=true;
    std::string_view priorReading;
    const AdaptiveRanker* model=nullptr;
    DecodeContext live{};
    std::shared_ptr<DecodeCache>* cache=nullptr;
    const forecast::Trace* trace=nullptr;
};
std::vector<Candidate> decode(const Lexicon&, const Preferences&, const Habits&, std::string_view,
                              std::wstring_view, std::wstring* reading = nullptr,
                              const DecodeOptions& options = {}, std::vector<Candidate> pool = {});
}
