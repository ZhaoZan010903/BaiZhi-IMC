#pragma once
#include "lexicon.hpp"
#include <cstdlib>

namespace qing {
// A sparse online ranker. Each weight, fingerprint and clock fit in one
// aligned word, shared by the 32- and 64-bit services. Never store examples.
class AdaptiveRanker {
    struct Table { LONG rows[4096][4]; };
    static_assert(sizeof(Table)==65536);
    Mapping file_;
    Table* table_{};
    static constexpr unsigned mask=0xffff0000u;
    static unsigned mix(unsigned h,unsigned c) {return (h^c)*16777619u;}
    static unsigned key(unsigned h) {
        h=(h^(h>>16))*0x7feb352du;
        return h^(h>>15);
    }
    static unsigned load(const LONG* p) {
        return static_cast<unsigned>(*static_cast<const volatile LONG*>(p));
    }
    // 16 bits of fingerprint, 10 bits of four-day ticks and a signed weight
    // biased by 32. Decay on access avoids a timer or a background scan.
    static int value(unsigned row,unsigned tick) {
        if (!row) return 0;
        unsigned age=(tick-(row>>6))&1023;
        if (age>=20) return 0;
        return (int(row&63)-32) / (1<<int(age/4));
    }
    int read(unsigned h,unsigned tick) const {
        for (auto& slot:table_->rows[h&4095]) {
            unsigned row=load(&slot);
            if (row && (row&mask)==(h&mask)) return value(row,tick);
        }
        return 0;
    }
    void adjust(unsigned h,int delta,unsigned tick) {
        auto& group=table_->rows[h&4095];
        for (int retry=0;retry<4;++retry) {
            LONG* slot=nullptr;
            int weakest=33,weight=0;
            unsigned old=0;
            for (auto& p:group) {
                unsigned row=load(&p);
                int w=value(row,tick);
                if (row && (row&mask)==(h&mask)) {
                    slot=&p; old=row; weight=w; break;
                }
                if (std::abs(w)<weakest) {weakest=std::abs(w);slot=&p;old=row;}
            }
            // Incidental space confirmations cannot evict deliberate picks.
            if (!weight && weakest>std::abs(delta) && std::abs(delta)<=1) return;
            int next=std::clamp(weight+delta,-31,31);
            unsigned bits=next ? (h&mask)|(tick<<6)|unsigned(next+32) : 0;
            if (unsigned(InterlockedCompareExchange(slot,LONG(bits),LONG(old)))==old) return;
        }
    }

    // Generalize from one spelling to another in the same layout. Longer
    // suffixes separate e.g. two sentences ending in the same two characters.
    template<class F>
    static void features(unsigned scheme,std::wstring_view prior,std::wstring_view word,F visit) {
        unsigned h=mix(2166136261u,scheme);
        for (auto ch:word) h=mix(h,ch);
        visit(key(h),0u);
        h=mix(h,0x10000);
        for (unsigned i=1;i<=prior.size() && i<=8;++i) {
            h=mix(h,prior[prior.size()-i]);
            if (i<=4 || i==6 || i==8) visit(key(h),i);
        }
    }
    // Share a small, bounded bias for a recurring key error across words.
    // Keep the differing letters only, never a literal string or sentence.
    static unsigned edit(const Lexicon& lex,std::string_view raw,const Candidate& c) {
        if (!c.corrected || c.correctedTail || raw.find('\'')!=raw.npos) return 0;
        auto reading=lex.pronunciation(c.record,c.text);
        if (reading.empty()) return 0;
        std::erase(reading,L'\'');
        std::wstring_view fixed=reading;
        while (!fixed.empty() && !raw.empty() && fixed.front()==raw.front()) {
            fixed.remove_prefix(1); raw.remove_prefix(1);
        }
        while (!fixed.empty() && !raw.empty() && fixed.back()==raw.back()) {
            fixed.remove_suffix(1); raw.remove_suffix(1);
        }
        if (raw.size()>2 || fixed.size()>2 || (raw.empty() && fixed.empty())) return 0;
        unsigned h=mix(2166136261u,0x20000);
        for (char ch:raw) h=mix(h,ch);
        h=mix(h,0);
        for (auto ch:fixed) h=mix(h,ch);
        return key(h);
    }
public:
    bool typos=true;
    void forget(unsigned scheme,std::wstring_view prior,std::wstring_view word) {
        if(!table_) return;
        features(scheme,prior,word,[&](unsigned h,unsigned) {
            for(auto& p:table_->rows[h&4095]) {
                auto old=load(&p);
                if((old&mask)==(h&mask)) InterlockedCompareExchange(&p,0,LONG(old));
            }
        });
    }
    bool open(const std::wstring& profile) {
        table_=nullptr;
        if (profile==L":disabled:") return false;
        auto path=profile.empty()?userFile(L"adaptive-v1.bin"):profile+L".adaptive";
        uint32_t unused{};
        if (!path.empty()) table_=static_cast<Table*>(file_.map(path,sizeof(Table),unused));
        return table_!=nullptr;
    }
    explicit operator bool() const {return table_!=nullptr;}
    void clear() {
        if (table_) for (auto& row:table_->rows) for (auto& p:row) InterlockedExchange(&p,0);
    }
    float score(const Lexicon& lex,unsigned scheme,std::wstring_view prior,
                std::string_view raw,const Candidate& c,unsigned day,float fallback=0) const {
        if (!table_ || c.transient || c.used!=raw.size()) return fallback;
        unsigned tick=day>>2;
        float global=0,context=0;
        int specific=0;
        features(scheme,prior,c.text,[&](unsigned id,unsigned length) {
            int w=read(id,tick);
            if (!length) global=w*.10f;
            else context+=w*(length==1 ? .14f : length==2 ? .20f : .30f);
            if (length>=3 && std::abs(w)>=4) specific=w;
        });
        // Legacy pairs remember only the last two characters. A deliberate
        // rejection in a longer matching context outweighs that short memory.
        if (specific<0) fallback*=.10f;
        float typo=0;
        if (typos) if (auto id=edit(lex,raw,c)) typo=read(id,tick)*.06f;
        return fallback+global+std::clamp(context,-12.f,12.f)+typo;
    }
    void learn(const Lexicon& lex,unsigned scheme,std::wstring_view prior,std::string_view code,
               const Candidate& selected,const Candidate& first,unsigned day=Habits::today()) {
        if (!table_ || selected.transient || code.empty()) return;
        unsigned tick=day>>2;
        bool manual=&selected!=&first;
        auto update=[&](const Candidate& item,int direction) {
            features(scheme,prior,item.text,[&](unsigned id,unsigned length) {
                int rate=manual ? (length ? 8 : prior.empty() ? 6 : 2) : 1;
                adjust(id,direction*rate,tick);
            });
            if (typos) if (auto id=edit(lex,code,item)) adjust(id,direction*(manual?5:1),tick);
        };
        update(selected,1);
        // A prefix and a whole sentence do not compete for the same input.
        if (manual && !first.transient && first.used==selected.used && first.text!=selected.text)
            update(first,-1);
    }
};
}
