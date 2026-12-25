#pragma once
#include "runtime.hpp"
#include <cstdint>
#include <string>
#include <string_view>
#include <algorithm>
#include <vector>

namespace baizhi {
// The frequency, recency and two-character context tables share the same
// persisted fingerprint. Compute its spelling prefix once per result set.
class SelectionKey {
    uint32_t seed_=2166136261u;
public:
    explicit SelectionKey(std::string_view code) {
        for(char ch:code) seed_=(seed_^ch)*16777619u;
    }
    uint32_t word(std::wstring_view text={}) const {
        auto h=seed_;
        for(wchar_t c:text) h=(h^c)*16777619u;
        return (h^(h>>16))|0x80000000u;
    }
    uint32_t pair(std::wstring_view previous) const {
        if(previous.size()>2) previous.remove_prefix(previous.size()-2);
        return word(previous);
    }
};

// No sentence or keystroke log. Each completed selection replaces a bounded
// recent/context slot. Manually composed phrases refer to dictionary records.
class Habits {
    struct Phrase {
        LONG signature, checksum, size, dictionaryBytes;
        LONG records[12];
    };
    struct Data {
        LONG recent[1024], pairs[1024];
        Phrase phrases[128];
    };
    static_assert(sizeof(Data)==16384);
    Mapping mapping_;
    Data* data_{};
    // Four competing continuations per bucket. Keep only references to
    // dictionary records, never text from an application or literal input.
    struct Link { LONG tag, record, ageCount; };
    struct Links { Link groups[256][4]; };
    static_assert(sizeof(Links)==12288);
    Mapping linkMapping_;
    Links* links_{};
    static uint32_t hash(std::string_view code, std::wstring_view text={}) {
        return SelectionKey(code).word(text);
    }
public:
    static uint32_t today() {
        // Preserve the modulo-4096 day number of legacy FILETIME profiles.
        return (brainDay()+134774u)&4095u;
    }
private:
    static uint32_t pairKey(std::string_view code, std::wstring_view previous) {
        return SelectionKey(code).pair(previous);
    }
    static unsigned load(const LONG* word) { return sharedRead(*word); }
public:
    void open(const std::wstring& profile) {
        data_=profileMap<Data>(mapping_,profile,L"habits-v1.bin",L".habits");
        links_=profileMap<Links>(linkMapping_,profile,L"links-v1.bin",L".links");
    }
    void clear() {
        if(data_) {
            for(auto& w:data_->recent) InterlockedExchange(&w,0);
            for(auto& w:data_->pairs) InterlockedExchange(&w,0);
            for(auto& p:data_->phrases) {
                InterlockedExchange(&p.signature,0);InterlockedExchange(&p.checksum,0);
                InterlockedExchange(&p.size,0);InterlockedExchange(&p.dictionaryBytes,0);
                for(auto& r:p.records) InterlockedExchange(&r,0);
            }
        }
        if(links_) for(auto& group:links_->groups) for(auto& l:group) {
            InterlockedExchange(&l.tag,0);InterlockedExchange(&l.record,0);InterlockedExchange(&l.ageCount,0);
        }
    }
    void forget(std::string_view code,std::wstring_view word,std::wstring_view previous) {
        if(!data_) return;
        auto h=hash(code,word);
        LONG *p=&data_->recent[hash(code)&1023];
        auto n=load(p);
        if((n&~4095u)==(h&~4095u)) InterlockedCompareExchange(p,0,LONG(n));
        auto key=pairKey(code,previous);
        InterlockedCompareExchange(&data_->pairs[key&1023],0,LONG(h^(key*0x9e3779b1u)));
    }
    template<class Dict>
    void forget(std::string_view code,std::wstring_view word,std::wstring_view previous,const Dict& lex) {
        forget(code,word,previous);
        // Forgetting a selection also removes manual piece and next-word
        // shortcuts. Do this only on the explicit menu command.
        auto signature=hash(code);
        if(data_ && !word.empty() && recall(code,lex)==word)
            InterlockedCompareExchange(&data_->phrases[signature&127].signature,0,LONG(signature));
        if(!code.empty() && code.front()>='a' && links_) for(auto& group:links_->groups) for(auto& row:group) {
            auto tag=load(&row.tag), id=load(&row.record);
            if(tag && id && lex.recover(id)==word) InterlockedCompareExchange(&row.tag,0,LONG(tag));
        }
    }
    void connect(std::wstring_view prior, unsigned dictSize, unsigned record, bool deliberate) {
        if (!links_ || prior.empty() || !record) return;
        const unsigned key=pairKey({},prior)^dictSize;
        auto& group=links_->groups[key&255];
        auto* slot=&group[0];
        unsigned low=256,count=0,now=today();
        for (auto& row:group) {
            const auto r=load(&row.record), tag=load(&row.tag), stamp=load(&row.ageCount);
            const auto age=(now-(stamp>>8))&4095u;
            const unsigned weight=tag && age<56 ? (stamp&255) >> (age/14) : 0;
            if (r==record && tag==((key^(r*0x9e3779b1u))|1u)) {
                count=weight; slot=&row; break;
            }
            if (weight<low) { low=weight; slot=&row; }
        }
        InterlockedExchange(&slot->tag,0);
        InterlockedExchange(&slot->record,LONG(record));
        InterlockedExchange(&slot->ageCount,LONG((now<<8)|std::min(255u,count+(deliberate ? 4u : 1u))));
        InterlockedExchange(&slot->tag,LONG((key^(record*0x9e3779b1u))|1u));
    }
    template<class Visitor>
    void continuations(std::wstring_view prior,unsigned dictSize,Visitor&& visit) const {
        if (!links_ || prior.empty()) return;
        const unsigned key=pairKey({},prior)^dictSize,now=today();
        for (auto& row:links_->groups[key&255]) {
            const auto tag=load(&row.tag), r=load(&row.record), stamp=load(&row.ageCount);
            const auto age=(now-(stamp>>8))&4095u;
            if (age>=56 || !r || tag!=((key^(r*0x9e3779b1u))|1u) || tag!=load(&row.tag)) continue;
            const auto strength=(stamp&255) >> (age/14);
            if (strength) visit(r,strength);
        }
    }
    void selected(std::string_view code, std::wstring_view word, std::wstring_view previous, bool manual) {
        if (!data_ || code.empty()) return;
        unsigned printed = hash(code,word);
        // The time boost is for corrections. Typing a default repeatedly
        // contributes to frequency without continually reinforcing a mistake.
        if (manual)
            InterlockedExchange(data_->recent+(hash(code)&1023),LONG((printed&~4095u) | today()));
        if (!previous.empty()) {
            auto pair=pairKey(code,previous);
            InterlockedExchange(data_->pairs+(pair&1023),LONG(printed ^ (pair*0x9e3779b1u)));
        }
    }
    struct Bias {
        unsigned recent{},paired{};
        float score(unsigned id) const {
            float value=paired==id ? 13.5f : 0.f;
            if((recent&~4095u)==(id&~4095u)) {
                unsigned days=(today()-recent)&4095;
                if(days<28) value+=5.5f*(28-days)/28.f;
            }
            return value;
        }
    };
    Bias bias(const SelectionKey& key,std::wstring_view previous) const {
        if(!data_) return {};
        Bias result{load(data_->recent+(key.word()&1023)),0};
        if(!previous.empty()) {
            auto pair=key.pair(previous);
            auto entry=load(data_->pairs+(pair&1023));
            if(entry) result.paired=entry^(pair*0x9e3779b1u);
        }
        return result;
    }
    float boost(std::string_view code,std::wstring_view word,std::wstring_view previous) const {
        if(!data_) return 0;
        SelectionKey key(code);
        return bias(key,previous).score(key.word(word));
    }
    void remember(std::string_view code,std::wstring_view text,const std::vector<uint32_t>& ids,
                  uint32_t size,unsigned correctedTail=0) {
        if (!data_ || ids.size()<2 || ids.size()>12 || code.size()<2 ||
            correctedTail>=code.size() || correctedTail>96 ||
            std::find(ids.begin(),ids.end(),0u)!=ids.end()) return;
        auto signature=hash(code);
        auto& p = data_->phrases[signature&127];
        InterlockedExchange(&p.signature,0);
        // A correction consumes the entire remaining input. Store its length
        // with the piece count, without storing any keys or growing the file.
        // Older builds skip annotated entries because the count exceeds 12.
        p.size=static_cast<LONG>(ids.size() | (correctedTail<<8));
        p.dictionaryBytes=LONG(size);
        for (size_t i=0;i<12;++i) p.records[i] = i<ids.size() ? LONG(ids[i]) : 0;
        p.checksum=LONG(hash(code,text) ^ (correctedTail*0x9e3779b1u));
        InterlockedExchange(&p.signature,LONG(signature));
    }
    template<class Dict>
    std::wstring recall(std::string_view code,const Dict& lex,unsigned* correctedTail=nullptr,
                        uint32_t* lastRecord=nullptr) const {
        if (correctedTail) *correctedTail=0;
        if (lastRecord) *lastRecord=0;
        if (!data_) return {};
        auto signature=hash(code);
        auto& p=data_->phrases[signature&127];
        if (load(&p.signature)!=signature || load(&p.dictionaryBytes)!=lex.size()) return {};
        const auto packed=load(&p.size);
        const auto n=packed&255u, tail=packed>>8;
        if (n<2 || n>12 || tail>=code.size() || tail>96) return {};
        std::wstring text;
        uint32_t record=0;
        for (unsigned i=0;i<n;++i) {
            record=load(&p.records[i]);
            auto piece=lex.recover(record);
            if (piece.empty() || text.size()+piece.size()>96) return {};
            text+=piece;
        }
        if (load(&p.signature)!=signature || load(&p.checksum)!=(hash(code,text) ^ (tail*0x9e3779b1u))) return {};
        if (correctedTail) *correctedTail=tail;
        if (lastRecord && tail) *lastRecord=record;
        return text;
    }
};
}
