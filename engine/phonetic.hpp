#pragma once
#include "format.hpp"
#include <algorithm>
#include <bitset>

namespace baizhi::phonetic {
enum Match { None,Prefix,Mixed,Full };

// One prefix index serves both the compiled project vocabulary and the
// optional mixed-spelling section of a user dictionary. The bucket only
// narrows the search. Every result must still pass the syllable matcher.
constexpr unsigned shortBuckets=26*26, buckets=shortBuckets+4096;
constexpr unsigned longKey(std::string_view code) {
    uint32_t key=0;
    for(unsigned i=0;i<4;++i) key=key*27u+unsigned(code[i]-'a'+1);
    return shortBuckets+((key*2654435761u)>>20);
}
constexpr unsigned shortKey(char a,char b) {return (a-'a')*26u+(b-'a');}
inline unsigned bucket(std::string_view raw) {
    char letters[4];
    unsigned n=0;
    for(auto c:raw) {
        if(c=='\'') continue;
        if(c<'a' || c>'z') return buckets;
        letters[n++]=c;
        if(n==4) return longKey({letters,4});
    }
    return n>=2 ? shortKey(letters[0],letters[1]):buckets;
}
template<class Visit> void indexReading(std::string_view parts,Visit visit) {
    auto sep=parts.find('\'');
    if(!sep || sep==parts.npos || sep+1>=parts.size()) return;
    const auto second=parts[sep+1];
    visit(shortKey(parts.front(),second));
    if(sep>1 && parts[1]!=second) visit(shortKey(parts.front(),parts[1]));
    // Only the first four syllables can contribute to the first four keys.
    // Enumerate those local variants once at compile time, never 2^N codes.
    unsigned seen[16],count=0;
    for(unsigned mask=0;mask<16;++mask) {
        auto rest=parts;
        char prefix[4];
        unsigned written=0;
        for(unsigned i=0;written<4 && !rest.empty();++i) {
            auto end=rest.find('\'');
            auto sound=rest.substr(0,end);
            if(sound.empty()) return;
            auto n=(mask&(1u<<i)) ? std::min<unsigned>(unsigned(sound.size()),4-written):1u;
            std::copy_n(sound.data(),n,prefix+written);
            written+=n;
            if(end==rest.npos) break;
            rest.remove_prefix(end+1);
        }
        if(written!=4) continue;
        auto key=longKey({prefix,4});
        if(std::find(seen,seen+count,key)==seen+count) {seen[count++]=key;visit(key);}
    }
}


// Match a partial or full keyboard input against *known* syllable boundaries.
// A user may type one initial or the whole syllable at any step. Both paths
// stay live if an initial is also the start of a valid full spelling.
inline Match match(std::string_view raw,std::string_view parts) {
    if(raw.empty()) return Prefix;
    if(parts.empty() || raw.front()!=parts.front() || raw.size()>format::maxInput || raw.size()>parts.size()) return None;
    using Positions=std::bitset<format::maxInput+1>;
    Positions paths;
    paths.set(0);
    unsigned low=0,high=0;
    size_t exact=0;
    bool prefix=false,first=true;
    while(!parts.empty()) {
        auto end=parts.find('\'');
        const auto sound=parts.substr(0,end);
        if(sound.empty()) return None;
        if(end==parts.npos) parts={}; else parts.remove_prefix(end+1);
        Positions next;
        unsigned begin=format::maxInput+1,last=0;
        auto advance=[&](unsigned n) {
            next[n]=true;
            begin=std::min(begin,n);
            last=std::max(last,n);
        };
        if(exact<raw.size()) {
            if(!first && raw[exact]=='\'') ++exact;
            if(raw.substr(exact).starts_with(sound)) exact+=sound.size();
            else exact=raw.size()+1;
        } else exact=raw.size()+1;
        for(unsigned i=low;i<=high;++i) if(paths[i]) {
            if(i==raw.size()) {prefix=true;continue;}
            unsigned pos=i+(!first && raw[i]=='\'');
            if(pos==raw.size()) {prefix=true;continue;}
            if(raw[pos]!=sound[0]) continue;
            auto left=raw.substr(pos);
            if(left.size()<sound.size() && sound.starts_with(left)) prefix=true;
            advance(pos+1);
            if(sound.size()>1 && left.starts_with(sound)) advance(pos+unsigned(sound.size()));
        }
        if(begin>last) return prefix ? Prefix:None;
        first=false;
        paths=next;
        low=begin;high=last;
    }
    if(exact==raw.size()) return Full;
    if(paths[raw.size()]) return Mixed;
    return prefix ? Prefix:None;
}
}
