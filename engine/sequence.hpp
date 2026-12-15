#pragma once
#include <algorithm>
#include <cstdint>
#include <string_view>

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
} // namespace baizhi::sequence
