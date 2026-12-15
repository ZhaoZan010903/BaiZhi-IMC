#pragma once
#include "lexicon.hpp"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

// The digit index contains spellings, not Chinese strings. Session remains
// responsible for character selection, corrections and contextual ranking.
namespace baizhi {
namespace t9_data {
constexpr char magic[] = "BZT901";
constexpr unsigned limit = format::maxInput;
constexpr unsigned bins = limit * 64;
constexpr unsigned maxRows = 12;
constexpr char groups[] = "22233344455566677778889999";
constexpr char bases[] = "adgjmptw";
constexpr uint8_t finalOnly = 0x40, trend = 0x80;
struct Header {
    char signature[8];
    uint32_t bytes;
    // File offsets for (digit count, first two digits). Fixed-width records
    // within each bin allow binary search in-place without a startup scan.
    uint32_t offsets[bins+1];
};
inline unsigned bucket(std::string_view digits) {
    return unsigned(digits.size()-1)*64 + (digits[0]-'2')*8 +
           (digits.size()>1 ? digits[1]-'2' : 0);
}
constexpr unsigned suffixBytes(unsigned n) {return n<=2 ? 0 : (3*(n-2)+7)/8;}
constexpr unsigned rowBytes(unsigned n) {return suffixBytes(n) + 1 + (n+3)/4;}
// Pack the suffix in digit order. A record also stores the choice within
// each key (two bits per letter), a six-bit score and two flags.
inline void suffix(std::string_view digits,uint8_t* dst) {
    unsigned acc=0,bits=0;
    for (size_t i=2;i<digits.size();++i) {
        acc=(acc<<3)|unsigned(digits[i]-'2');
        bits+=3;
        if (bits>=8) {
            bits-=8;
            *dst++=uint8_t(acc>>bits);
        }
    }
    if (bits) *dst=uint8_t(acc<<(8-bits));
}
}

class T9 {
    using Header=t9_data::Header;
    static constexpr unsigned limit=t9_data::limit, width=t9_data::maxRows;
    Mapping file_;
    const Header* header_{};
    Preferences preferred_;
    bool learning_{};
    struct Path {
        char code[limit];
        int value;
    };
    struct Beam {
        Path paths[width];
        unsigned count=0;
        void offer(const Path& base,unsigned start,std::string_view tail,int value) {
            if (count==width && value<=paths[count-1].value) return;
            // Distinct word breaks often yield exactly the same spelling.
            unsigned at=count;
            for (unsigned i=0;i<count;++i) {
                if (std::memcmp(paths[i].code,base.code,start) ||
                    std::memcmp(paths[i].code+start,tail.data(),tail.size())) continue;
                if (paths[i].value>=value) return;
                at=i;
                break;
            }
            if (at==count && count<width) ++count;
            while (at && paths[at-1].value<value) {
                if (at<width) paths[at]=paths[at-1];
                --at;
            }
            if (at>=width) return;
            auto& p=paths[at];
            std::memcpy(p.code,base.code,start);
            std::memcpy(p.code+start,tail.data(),tail.size());
            p.value=value;
        }
    };
    static bool valid(std::string_view digits) {
        return !digits.empty() && digits.size()<=limit &&
               digits.find_first_not_of("23456789")==digits.npos;
    }
    template<class Visitor>
    void lookup(std::string_view digits,bool final,bool trends,Visitor visit) const {
        using namespace t9_data;
        const unsigned n=unsigned(digits.size()),bin=bucket(digits);
        const unsigned a=header_->offsets[bin],b=header_->offsets[bin+1];
        const unsigned bytes=rowBytes(n),k=suffixBytes(n);
        if (a<sizeof(Header) || b<=a || b>header_->bytes || (b-a)%bytes) return;
        const uint8_t* group=reinterpret_cast<const uint8_t*>(header_)+a;
        uint8_t key[suffixBytes(limit)];
        suffix(digits,key);
        unsigned lo=0,hi=(b-a)/bytes,end=hi;
        while (lo<hi) {
            unsigned mid=lo+(hi-lo)/2;
            if (std::memcmp(group+mid*bytes,key,k)<0) lo=mid+1;
            else hi=mid;
        }
        for (unsigned read=0; lo<end && read<width*2; ++lo,++read) {
            auto row=group+lo*bytes;
            if (std::memcmp(row,key,k)) break;
            const uint8_t flags=row[k];
            if ((!final && (flags&finalOnly)) || (!trends && (flags&trend))) continue;
            char letters[limit];
            for (unsigned i=0;i<n;++i) {
                unsigned d=digits[i]-'2';
                unsigned choice=(row[k+1+i/4]>>(2*(i%4)))&3;
                if (choice==3 && d!=5 && d!=7) return;
                letters[i]=char(bases[d]+choice);
            }
            visit(std::string_view(letters,n),int(flags&63)-62);
        }
    }
public:
    // Supply an app-private file only for normal (non-incognito) sessions.
    bool open(const std::wstring& path,const std::wstring& preferencePath={}) {
        header_=nullptr;
        uint32_t bytes=0;
        auto h=static_cast<const Header*>(file_.map(path,0,bytes));
        if (!h || bytes<sizeof(Header) || std::memcmp(h->signature,t9_data::magic,sizeof t9_data::magic)
            || h->bytes!=bytes || h->offsets[0]!=sizeof(Header)
            || h->offsets[t9_data::bins]!=bytes) return false;
        header_=h;
        learning_=!preferencePath.empty() && preferencePath!=L":disabled:";
        if (learning_) preferred_.open(preferencePath);
        return true;
    }
    void learn(std::string_view digits,std::string_view spelling) {
        if (!header_ || !learning_ || !valid(digits) || spelling.size()!=digits.size()) return;
        for (size_t i=0;i<digits.size();++i) {
            char c=spelling[i];
            if (c<'a' || c>'z' || t9_data::groups[c-'a']!=digits[i]) return;
        }
        preferred_.learn(digits,std::wstring(spelling.begin(),spelling.end()),true);
    }
    std::vector<std::string> spellings(std::string_view digits,bool learn=true,bool trends=true) const {
        if (!header_ || !valid(digits)) return {};
        const unsigned n=unsigned(digits.size());
        // Rolling Viterbi state. Longer words are still looked up as a whole.
        // Limit partial paths to avoid expanding 3^N or 4^N possibilities.
        constexpr unsigned window=16;
        Beam beams[window+1];
        Path root{};
        for (unsigned stop=1; stop<=n; ++stop) {
            auto& out=beams[stop%(window+1)];
            out.count=0;
            const bool final=stop==n;
            auto join=[&](unsigned from) {
                const auto& prev=beams[from%(window+1)];
                if (from && !prev.count) return;
                auto part=digits.substr(from,stop-from);
                lookup(part,final,trends,[&](std::string_view letters,int score) {
                    if (!from) {out.offer(root,0,letters,score); return;}
                    for (unsigned i=0;i<prev.count;++i) {
                        const auto& path=prev.paths[i];
                        if (out.count==width && path.value+score<=out.paths[width-1].value) break;
                        out.offer(path,from,letters,path.value+score);
                    }
                });
            };
            join(0);
            for (unsigned from=stop>window ? stop-window : 1;from<stop;++from) join(from);
        }
        auto& best=beams[n%(window+1)];
        if (learning_ && learn && best.count>1) {
            for (unsigned i=0;i<best.count;++i) {
                auto& p=best.paths[i];
                float bonus=preferred_.bonus(digits,std::wstring(p.code,p.code+n));
                if (!bonus) continue;
                p.value+=int(bonus*6);
                for (unsigned j=i; j && best.paths[j].value>best.paths[j-1].value; --j)
                    std::swap(best.paths[j],best.paths[j-1]);
            }
        }
        std::vector<std::string> result;
        result.reserve(best.count);
        for (unsigned i=0;i<best.count;++i) result.emplace_back(best.paths[i].code,n);
        return result;
    }
};
}
