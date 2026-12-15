#pragma once
#include "format.hpp"
#include <algorithm>
#include <bitset>

namespace baizhi::phonetic {
enum Match { None,Prefix,Mixed,Full };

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
