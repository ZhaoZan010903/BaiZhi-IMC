#pragma once
#include "modes.hpp"
#include "neural.h"
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <iterator>

namespace baizhi {
inline unsigned fingerprint(std::wstring_view word, unsigned seed=2166136261u) {
    for (auto c:word) seed=(seed^unsigned(c))*16777619u;
    seed=(seed^(seed>>16))*0x7feb352du;
    return (seed^(seed>>15))|0x80000000u;
}
// Bounded shared storage with the same layout in all 32/64-bit processes.
// Use 32-bit atomic accesses, plus a checksum published last. A concurrent,
// torn or obsolete row is a cache miss, never a variable-length read.
class Personal {
public:
    enum Kind : unsigned { Short=1, Pin, Name, Hidden, Higher, Lower, English };
    struct Rule {
        unsigned kind,scheme,day,count;
        char code[52];
        wchar_t word[28];
        std::string_view key() const {return {code,size_t(std::find(code,code+52,0)-code)};}
        std::wstring_view text() const {return {word,size_t(std::find(word,word+28,0)-word)};}
    };
    struct Link {
        unsigned tag,day,count,bytes,records[8];
    };
    struct Vector {
        unsigned tag,day;
        int16_t values[BZ_D];
    };
private:
    template<class T> struct Slot {
        static_assert(sizeof(T)%4==0);
        using Words=std::array<LONG,sizeof(T)/4>;
        LONG stamp;
        Words payload;
        static unsigned checksum(const Words& p) {
            unsigned h=2166136261u;
            for (auto c:p) h=(h^unsigned(c))*16777619u;
            return h|0x80000000u;
        }
        bool get(T& value) {
            unsigned before=load(stamp);
            if (!before) return false;
            Words copy;
            for (unsigned i=0;i<copy.size();++i) copy[i]=LONG(load(payload[i]));
            if (before!=load(stamp) || checksum(copy)!=before) return false;
            value=std::bit_cast<T>(copy);
            return true;
        }
        void put(const T& value) {
            Words words=std::bit_cast<Words>(value);
            InterlockedExchange(&stamp,0);
            for (unsigned i=0;i<words.size();++i) std::atomic_ref<LONG>(payload[i]).store(words[i],std::memory_order_relaxed);
            InterlockedExchange(&stamp,LONG(checksum(words)));
        }
        void clear() {
            InterlockedExchange(&stamp,0);
            for(auto& i:payload) std::atomic_ref<LONG>(i).store(0,std::memory_order_relaxed);
        }
    };
    static unsigned load(LONG& x) {return sharedRead(x);}
    struct Data {
        LONG magic,epoch,accepted,offered;
        LONG reserved[12];
        Slot<Rule> rules[512][8];
        Slot<Link> links[32768][4];
        Slot<Vector> vectors[65536][4];
    };
    static_assert(sizeof(Data)==64+128*4096+52*131072+76*262144);
    static constexpr LONG signature=0x425A0801;
    Mapping map_;
    Data *data_{};
    static unsigned group(unsigned scheme,std::string_view code) {
        unsigned h=2166136261u^scheme;
        for(char ch:code) h=(h^unsigned(ch))*16777619u;
        return (h^(h>>16))&511u;
    }
    static unsigned aged(unsigned count,unsigned age) {
        return age<180 ? count >> (age/30) : 0;
    }
public:
    static constexpr unsigned bytes=sizeof(Data);
    bool open(const std::wstring& profile) {
        data_=nullptr;
        auto p=profileMap<Data>(map_,profile,L"intelligence-v1.bin",L".intelligence");
        if(!p) return false;
        if(!load(p->magic) && !load(p->epoch))
            InterlockedCompareExchange(&p->magic,signature,0);
        if(load(p->magic)!=signature) return false;
        data_=p;
        return true;
    }
    explicit operator bool() const {return data_!=nullptr;}
    unsigned epoch() const {return data_ ? load(data_->epoch):0;}
    // Invalidate outstanding rankings and parked editors in this profile.
    // The generation already exists in v1. No learning rows are changed.
    void invalidate() {
        if(data_) std::atomic_ref<LONG>(data_->epoch).fetch_add(1,std::memory_order_release);
    }
    // Removing a pin changes the candidate list, but the same sentence
    // must still be available to rank its replacement. Use a spare v1 word.
    unsigned ruleRevision() const {return data_ ? load(data_->reserved[0]):0;}
    void count(bool accepted) {
        if(!data_) return;
        LONG& n=accepted ? data_->accepted:data_->offered;
        auto before=load(n);
        if(before<0x7fffffff) InterlockedCompareExchange(&n,LONG(before+1),LONG(before));
    }
    unsigned total(bool accepted) const {return !data_?0:load(accepted?data_->accepted:data_->offered);}
    template<class F> void visit(unsigned scheme,std::string_view code,F f) const {
        if (!data_) return;
        Rule r{};
        for(auto& s:data_->rules[group(scheme,code)])
            if(s.get(r) && r.scheme==scheme && r.key()==code && r.kind && r.kind<=English) f(r);
    }
    template<class F> void list(F f) const {
        if (!data_) return;
        Rule r{};
        for(auto& group:data_->rules) for(auto& s:group)
            if(s.get(r) && r.kind && r.kind<=English && r.scheme<4 && r.key().size()<52 && r.text().size()<28)
                f(r);
    }
    // Deliberate changes outrank repeated passive confirmations. Explicit
    // pins are never subject to automatic negative feedback.
    void rejected(unsigned scheme,std::string_view code,std::wstring_view text,bool replaced) {
        if(!data_ || code.size()>2) return;
        for(auto& slot:data_->rules[group(scheme,code)]) {
            Rule r{};
            if(slot.get(r) && r.scheme==scheme && r.kind==Short && r.key()==code && r.text()==text) {
                r.count/=replaced?8:3;
                if(r.count) slot.put(r);else slot.clear();
            }
        }
    }
    bool set(unsigned scheme,std::string_view code,std::wstring_view text,unsigned kind,unsigned strength=1) {
        if (!data_ || code.empty() || code.size()>=52 || text.empty() || text.size()>=28) return false;
        Slot<Rule> *best=nullptr,*matched=nullptr;
        unsigned now=brainDay(),weakest=UINT32_MAX,prior=0;
        for(auto& slot:data_->rules[group(scheme,code)]) {
            Rule old{};
            if(!slot.get(old)) {best=&slot;weakest=0;continue;}
            if(old.scheme==scheme && old.key()==code) {
                if (old.text()==text) {
                    if (kind==Short || kind==English) {
                        if (old.kind!=kind) return false;
                        prior=aged(old.count,now-old.day);
                    }
                    if(!kind) {
                        slot.clear();
                        std::atomic_ref<LONG>(data_->reserved[0]).fetch_add(1,std::memory_order_release);
                        return true;
                    }
                    matched=&slot;
                    continue;
                }
                if(kind==Pin && old.kind==Pin) {slot.clear();best=&slot;weakest=0;}
            }
            if(old.kind!=Short && old.kind!=English) continue;
            unsigned score=aged(old.count,now-old.day);
            if(score<weakest) {weakest=score;best=&slot;}
        }
        if(matched) best=matched;
        if(!best || !kind) return false;
        Rule r{kind,scheme,now,std::min(255u,prior+strength),{},{}};
        std::copy(code.begin(),code.end(),r.code);
        std::copy(text.begin(),text.end(),r.word);
        best->put(r);
        return true;
    }
    template<class F> void recall(unsigned tag,unsigned bytes,F f) const {
        if (!data_) return;
        Link r{};
        unsigned now=brainDay();
        for(auto& s:data_->links[tag&32767]) {
            if(!s.get(r) || r.tag!=tag || r.bytes!=bytes) continue;
            auto n=aged(r.count,now-r.day);
            if(n) f(r,n);
        }
    }
    template<class Match> void weaken(unsigned tag,unsigned bytes,bool replaced,Match match) {
        if(!data_) return;
        for(auto& slot:data_->links[tag&32767]) {
            Link row{};
            if(!slot.get(row) || row.tag!=tag || row.bytes!=bytes || !match(row)) continue;
            row.count=replaced?0u:std::min(3u,aged(row.count,brainDay()-row.day)/4);
            if(row.count) {row.day=brainDay();slot.put(row);} else slot.clear();
        }
    }
    // Explicit forgetting can remove alternate readings and context rows.
    // A complete scan is never performed during candidate ranking.
    template<class Match> void forgetLinks(Match match) {
        if(!data_) return;
        for(auto& group:data_->links) for(auto& slot:group) {
            Link row{};
            if(slot.get(row) && match(row)) slot.clear();
        }
    }
    void forgetNames(std::wstring_view word) {
        if(!data_) return;
        for(auto& group:data_->rules) for(auto& slot:group) {
            Rule row{};
            if(slot.get(row) && row.kind==Name && row.text()==word) slot.clear();
        }
    }
    void associate(unsigned tag,unsigned bytes,const unsigned* records,unsigned length,unsigned strength=1) {
        if(!data_ || !length || length>8) return;
        Link next{tag,brainDay(),std::clamp(strength,1u,255u),bytes,{}};
        std::copy_n(records,length,next.records);
        auto& options=data_->links[tag&32767];
        auto best=&options[0];
        unsigned weakest=UINT32_MAX;
        for(auto& slot:options) {
            Link r{};
            unsigned score=slot.get(r) ? aged(r.count,next.day-r.day) : 0;
            if(score && r.tag==tag && r.bytes==bytes && !memcmp(next.records,r.records,sizeof(r.records))) {
                next.count=std::min(255u,score+next.count);best=&slot;break;
            }
            if(score<weakest) {weakest=score;best=&slot;}
        }
        best->put(next);
    }
    float score(unsigned tag,const float *h,unsigned now) const {
        if(!data_) return 0;
        Vector row{};
        for(auto& s:data_->vectors[tag&65535]) if(s.get(row) && row.tag==tag) {
            unsigned age=now-row.day;
            return age<180 ? bz_personal(row.values,h)/float(1u<<(age/30)):0;
        }
        return 0;
    }
    void forget(unsigned tag) {
        if(!data_) return;
        Vector row{};
        for(auto& s:data_->vectors[tag&65535]) if(s.get(row) && row.tag==tag) s.clear();
    }
    void train(unsigned tag,const float *h,float gradient) {
        if(!data_) return;
        unsigned now=brainDay(),maxAge=0;
        auto& bucket=data_->vectors[tag&65535];
        auto best=&bucket[0];
        Vector out{tag,now,{}};
        for(auto& slot:bucket) {
            Vector v{};
            if(!slot.get(v)) {best=&slot;maxAge=UINT32_MAX;continue;}
            unsigned age=now-v.day;
            if(v.tag==tag) {
                if(age<180) for(int i=0;i<BZ_D;i++) out.values[i]=int16_t(v.values[i]/int(1u<<(age/30)));
                best=&slot;break;
            }
            if(age>maxAge) {best=&slot;maxAge=age;}
        }
        bz_adapt(out.values,h,gradient);
        best->put(out);
    }
    void reset(bool rules) {
        if(!data_) return;
        // Explicit user operation, never on the keystroke path.
        for(auto& bucket:data_->rules) for(auto& s:bucket) {
            Rule r{};
            if(rules || !s.get(r) || r.kind==Short || r.kind==English) s.clear();
        }
        for(auto& bucket:data_->links) for(auto& s:bucket) s.clear();
        for(auto& bucket:data_->vectors) for(auto& s:bucket) s.clear();
        InterlockedExchange(&data_->accepted,0);
        InterlockedExchange(&data_->offered,0);
        invalidate();
    }
};
}
