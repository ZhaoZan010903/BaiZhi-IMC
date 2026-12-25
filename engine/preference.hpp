#pragma once
#include "lexicon.hpp"
#include "personal.hpp"
#include "phonetic.hpp"
#include "vocabulary.hpp"

namespace baizhi::preference {
using Text=std::wstring_view;
using Code=std::string_view;

// Keep automatic evidence separate from explicit names and dialogue replies.
// A legacy reader ignores these rows by dictionary identity. The existing
// checked links provide four ways, expiry, reset and cross-process storage.
constexpr uint32_t contextSpace=0xa9130c15u,phraseSpace=0xce650facu,nameSpace=0xb7621d43u;

inline unsigned token(Text text,bool turn=false) {
    if(text.empty()) return 0;
    if(text.size()>32) text.remove_prefix(text.size()-32);
    return fingerprint(text,turn?0xe0b46b35u:0x325c88a3u);
}
inline unsigned contextKey(unsigned context,char initial) {
    return sequence::mix(context^(unsigned(initial)*0x9e3779b1u));
}
inline bool matches(const Lexicon& lex,const Personal::Link& row,Text word) {
    for(auto id:row.records) {
        if(!id) break;
        const auto w=lex.recover(id);
        if(w.empty() || !word.starts_with(w)) return false;
        word.remove_prefix(w.size());
    }
    return word.empty();
}

// A link can have come from either a full or an abbreviated record. Always
// check the exact syllables at recall time, including any explicit separators.
struct Reading {
    std::wstring text;
    std::string full;
    bool append(const Lexicon& lex,unsigned id) {
        auto word=lex.recover(id);
        if(!vocabulary::han(word) || text.size()+word.size()>16) return false;
        auto sounds=lex.pronunciation(id,word);
        if(sounds.empty()) return false;
        if(!full.empty()) full+='\'';
        full.append(sounds.begin(),sounds.end());
        text+=word;
        return true;
    }
    phonetic::Match read(const Lexicon& lex,const Personal::Link& row,Code code) {
        for(auto id:row.records) {
            if(!id) break;
            if(!append(lex,id)) return phonetic::None;
        }
        return text.empty()?phonetic::None:phonetic::match(code,full);
    }
};

inline void record(Personal& store,const Lexicon& lex,unsigned prior,Code code,
                   const Candidate& choice,const Candidate& first,bool manual,bool replaced,unsigned flags) {
    if(!prior || code.empty() || code.front()<'a' || code.front()>'z' || choice.text.size()>8 ||
       choice.used!=code.size() || choice.corrected || choice.transient) return;
    std::array<uint32_t,8> ids{};
    auto n=choice.records(lex,ids);
    if(!n) return;
    Reading actual;
    for(unsigned i=0;i<n;++i) if(!actual.append(lex,ids[i])) return;
    if(phonetic::match(code,actual.full)<((flags&Modes::NoShortcuts)?phonetic::Full:phonetic::Mixed)) return;
    auto tag=contextKey(prior,code.front()), bytes=lex.size()^contextSpace;
    if(manual && first.text!=choice.text && first.used==choice.used)
        store.weaken(tag,bytes,replaced,[&](const Personal::Link& r) {return matches(lex,r,first.text);});
    store.associate(tag,bytes,ids.data(),n,replaced?2u:1u);
}

struct Choice {
    std::wstring text;
    unsigned record{};
    bool full{};
};
inline Choice favorite(const Personal& store,const Lexicon& lex,unsigned prior,Code code) {
    if(!prior || code.empty() || code.front()<'a' || code.front()>'z') return {};
    Choice best;
    unsigned weight=0,second=0;
    store.recall(contextKey(prior,code.front()),lex.size()^contextSpace,[&](const Personal::Link& r,unsigned n) {
        Reading read;
        const auto kind=read.read(lex,r,code);
        if(kind<phonetic::Mixed) return;
        if(read.text==best.text) weight=std::max(weight,n);
        else if(n>weight) {
            second=weight;weight=n;
            best={std::move(read.text),r.records[1]?0u:r.records[0],kind==phonetic::Full};
        }
        else second=std::max(second,n);
    });
    if(weight<2 || weight<=second) return {};
    return best;
}

// Local rolling window of independently confirmed dictionary pieces. A
// punctuation mark, failed verification or skipped correction breaks it.
// No sentence string, spelling or inferred name is placed in the profile.
class Pieces {
    struct Part {unsigned id;bool start,role;};
    std::array<Part,6> window_{};
    unsigned count_{};
    static unsigned key(unsigned bucket) {return 0x9cb65000u+bucket;}
    static bool family(Text part) {
        if(part.empty() || part.size()>2) return false;
        for(auto& row:vocabulary::families)
            if(row.cut ? part==row.forms : part.size()==1 && row.forms.find(part.front())!=Text::npos) return true;
        return false;
    }
public:
    void reset() {window_={};count_=0;}
    bool observe(Personal& store,const Lexicon& lex,Text sentence,const uint32_t* ids,unsigned n,unsigned flags) {
        if(!n || n>=window_.size() || (flags&Modes::NoShortcuts)) {reset();return false;}
        const auto kept=std::min<unsigned>(count_,unsigned(window_.size())-n);
        if(kept<count_) std::move(window_.begin()+(count_-kept),window_.begin()+count_,window_.begin());
        count_=kept;
        const bool named=vocabulary::nameContext(sentence)!=0;
        for(unsigned i=0;i<n;++i) window_[count_++]={ids[i],!i,named && !i};
        unsigned records[6]{};
        bool person=false;
        // At most three short spans enter the index for any confirmation.
        for(unsigned i=kept,spans=0;i && spans<3;) {
            auto part=window_[--i];
            if(!part.start) continue;
            ++spans;
            const auto length=count_-i;
            Reading read;
            for(unsigned j=0;j<length;++j) {
                records[j]=window_[i+j].id;
                if(!read.append(lex,records[j])) return person;
            }
            if(read.text.size()>12) break;
            auto head=lex.recover(part.id);
            person|=read.text.size()<=4 && read.text.size()<=head.size()+2 &&
                    (part.role || read.text.size()==length) && family(head);
            if(person && (flags&Modes::NoNames)) continue;
            // Existing phrase recall already covers a complete short sentence.
            if(!person && n==1 && read.text.size()==sentence.size()+lex.recover(ids[0]).size()) continue;
            auto bytes=lex.size()^(person?nameSpace:phraseSpace);
            phonetic::indexReading(read.full,[&](unsigned bucket) {
                if(bucket<phonetic::shortBuckets && read.text.size()>3) return;
                store.associate(key(bucket),bytes,records,length);
            });
        }
        return person;
    }
    static std::wstring recall(const Personal& store,const Lexicon& lex,Code code,bool name) {
        const auto bucket=phonetic::bucket(code);
        if(bucket>=phonetic::buckets) return {};
        std::wstring best;
        unsigned weight=0;
        store.recall(key(bucket),lex.size()^(name?nameSpace:phraseSpace),[&](const Personal::Link& row,unsigned n) {
            if(n<2 || n<=weight) return;
            Reading read;
            if(read.read(lex,row,code)>=phonetic::Mixed) {weight=n;best=std::move(read.text);}
        });
        return best;
    }
};
} // namespace baizhi::preference
