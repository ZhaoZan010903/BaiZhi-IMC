#pragma once
#include <algorithm>
#include <cstdint>
#include <string_view>
#include "phrase_network.h"
#include "forecast_table.hpp"
#include "distribution_table.hpp"
#include "sparse_table.hpp"
#include "listener_table.hpp"
#include "continuation_table.hpp"
#include "lexlinks_table.hpp"
#include <cstddef>

namespace baizhi::sequence {
// Character pairs and triples score text independently of word boundaries.
// Training and inference use the same feature IDs and integer precision.
using Text=std::wstring_view;
using Key=uint32_t;
constexpr unsigned slots=1u<<19;
constexpr unsigned maxSteps=32;
constexpr float quant=24.f;
constexpr float lexicalScale=8.f;
constexpr Key mix(Key x) {
    x=(x^(x>>16))*0x7feb352du;
    x=(x^(x>>15))*0x846ca68bu;
    return x^(x>>16);
}
constexpr Key pair(wchar_t a,wchar_t b) {return mix((Key(a)<<16)|b);}
constexpr Key triple(wchar_t a,wchar_t b,wchar_t c) {
    return mix(((Key(a)*65537u+Key(b))*16777619u)^Key(c)^0x80000000u);
}

// Keep the low byte of the ID in the slot number at every probe. This lets
// the remaining 24 bits share one cell with a signed quantized coefficient.
template<unsigned Size> struct Bank {
    static_assert(Size>=256 && !(Size&(Size-1)));
    uint32_t cells[Size];
    static constexpr unsigned initial(Key id) {return id&(Size-1);}
    static constexpr unsigned next(unsigned slot,unsigned step) {return (slot+step*256u)&(Size-1);}
    int lookup(Key id) const {
        auto pos=initial(id);
        for(unsigned i=1;i<=maxSteps;++i) {
            auto cell=cells[pos];
            if(!cell) return 0;
            if(!((cell^id)&~255u)) return int8_t(cell);
            pos=next(pos,i);
        }
        return 0;
    }
    bool insert(Key id,int value) {
        if(!value) return true;
        if(value<-127 || value>127) return false;
        auto pos=initial(id);
        for(unsigned i=1;i<=maxSteps;++i) {
            if(!cells[pos]) {
                cells[pos]=(id&~255u)|uint8_t(value);
                return true;
            }
            pos=next(pos,i);
        }
        return false;
    }
    int bridge(Text word,wchar_t right,wchar_t following,int pairWeight=1,int tripleWeight=1) const {
        if(!right || word.empty()) return 0;
        auto last=word.back();
        auto result=pairWeight*lookup(pair(last,right));
        if(word.size()>=2) result+=tripleWeight*lookup(triple(word[word.size()-2],last,right));
        if(following) result+=tripleWeight*lookup(triple(last,right,following));
        return result;
    }
};
using Phrasing=Bank<slots>;
struct Weights {
    Phrasing phrasing;
    Bank<slots*2> lexical;
    int inside(Text word) const {
        int result=0;
        for(size_t i=1;i<word.size();++i) {
            result+=phrasing.lookup(pair(word[i-1],word[i]));
            if(i>=2) result+=phrasing.lookup(triple(word[i-2],word[i-1],word[i]));
        }
        return result;
    }
    int join(Text word,wchar_t right,wchar_t following) const {
        return phrasing.bridge(word,right,following);
    }
    // Score a homophone only at the current commit boundary. The pair
    // statistic is shared by more contexts and carries half a triple's vote.
    float continuation(Text left,Text right) const {
        if(left.empty() || right.empty()) return 0;
        const auto next=right.size()>1 ? right[1]:wchar_t{};
        float learned=join(left,right[0],next)/quant;
        float prior=lexical.bridge(left,right[0],next,1,2)/(2*lexicalScale);
        return std::clamp(1.3f*learned+.5f*prior,0.f,5.5f);
    }
};
static_assert(sizeof(Weights)==12*slots);

// The homophone model learns to discriminate characters with the same
// reading. Initials need a different prior: whole words and combinations
// of words with completely different readings compete at each boundary.
// Separate hashed feature spaces, log2(count+1) quantized in eighths.
struct Usage : Bank<slots*2> {
    static Key token(Text text) {
        Key h=0x68b76f59u;
        for(auto c:text) h=(h^c)*16777619u;
        return mix(h);
    }
    static Key seam(Key l,Key r) {return mix(l*31u+r+0x6a0383a5u);}
    static Key phrase(Text text) {return token(text)^0x2b49b84du;}
    static Key gram(wchar_t l,wchar_t r) {return pair(l,r)^0x35ad1b33u;}
    static Key gram(wchar_t a,wchar_t b,wchar_t c) {return triple(a,b,c)^0xdaa80f45u;}
    float evidence(Key key) const {return lookup(key)*.125f;}
};
// Preserve the existing record offsets, index and V0.9.0 model prefix.
// Signed log probabilities for characters, conditional gain for bigrams
// and trigrams, and the cost of backing off after an unseen continuation.
// All logs and smoothing are computed once by the host trainer.
template<unsigned Size> struct CharacterModel {
    int8_t unigram[65536],backoff[65536];
    Bank<Size> gains;
    static constexpr float scale=8.f;
    static Key history(wchar_t a,wchar_t b) {return pair(a,b)^0xa2e9f51bu;}
    float next(wchar_t a,wchar_t b,wchar_t c) const {
        auto i=uint16_t(c),j=uint16_t(b);
        int sum=unigram[i]?unigram[i]:-54;
        sum+=backoff[j]+gains.lookup(pair(b,c));
        if(a) sum+=gains.lookup(history(a,b))+gains.lookup(triple(a,b,c));
        return std::clamp(sum/scale,-7.f,8.f);
    }
};
using Original=CharacterModel<slots*2>;
using Extended=CharacterModel<slots*8>;
// This append-only extension can be discarded when opening a legacy file.
// All arrays are fixed-size and accessed directly in the read-only mapping.
// No pointers, host structs, training samples or user text are serialized.
struct ModelInfo {
    static constexpr uint32_t signature=0x31575a42u;
    uint32_t magic, tableSize, dimensions, symbols;
    uint32_t entries, characters, dictionary, epochs;
    bool valid() const {
        return magic==signature && tableSize==slots*8 && dimensions==BZP_H &&
               symbols==BZP_SYMBOLS && entries && entries<tableSize && epochs>=1 && epochs<=50;
    }
};
struct Writing {
    ModelInfo info;
    BzpNet network;
    Extended characters;
};
struct Spoken {
    const Original* base{};
    const Writing* writing{};
    float amount=.74f;
    // Prefix rows are cached. A word must receive the same score when
    // entering a row for the first time and when a later key reuses it.
    Spoken at(unsigned end) const {
        return {base,writing,end<=10?.24f:end>=22?.74f:.24f+(end-10)*(.50f/12.f)};
    }
    float next(wchar_t a,wchar_t b,wchar_t c) const {
        if(!writing) return base->next(a,b,c);
        const auto old=base->next(a,b,c);
        return old+amount*(writing->characters.next(a,b,c)-old);
    }
    // Only the first two transitions of a word depend on its predecessor.
    float enter(wchar_t a,wchar_t b,Text word) const {
        auto s=next(a,b,word[0]);
        if(word.size()>1) s+=next(b,word[0],word[1]);
        return s;
    }
    float rest(Text word) const {
        float sum=0;
        for(size_t i=2;i<word.size();++i) sum+=next(word[i-2],word[i-1],word[i]);
        return sum;
    }
    float score(Text text) const {
        if(text.empty()) return 0;
        return enter(0,L'^',text)+rest(text)+.5f*next(text.size()>1?text[text.size()-2]:L'^',text.back(),L'$');
    }
};
struct LegacyBundle {Weights weights; Usage usage; Original spoken;};
struct Bundle {
    Weights weights; Usage usage; Original spoken; Writing writing;
    forecast::Table forecast;
    distribution::Model distribution;
    sparse::Table conditional;
    Writing expanded;
    phoneme::Model reader;
    listener::Model listener;
    continuation::Table continuations;
    lexlinks::Table links;
};
constexpr uint32_t bundle092=offsetof(Bundle,reader);
constexpr uint32_t readerBundle=offsetof(Bundle,listener);
constexpr uint32_t listenerBundle=offsetof(Bundle,continuations);
constexpr uint32_t continuationBundle=offsetof(Bundle,links);
static_assert(sizeof(LegacyBundle)==28*slots+131072);
static_assert(sizeof(BzpNet)==65536*2+(BZP_SLOTS+1)*BZP_SYMBOLS*BZP_H);
static_assert(readerBundle==bundle092+sizeof(phoneme::Model));
static_assert(listenerBundle==readerBundle+sizeof(listener::Model));
static_assert(continuationBundle==listenerBundle+sizeof(continuation::Table));
static_assert(sizeof(Bundle)==continuationBundle+sizeof(lexlinks::Table));
static_assert(bundle092==sizeof(LegacyBundle)+sizeof(Writing)+sizeof(forecast::Table)+
                              sizeof(distribution::Model)+sizeof(sparse::Table)+sizeof(Writing));
} // namespace baizhi::sequence
