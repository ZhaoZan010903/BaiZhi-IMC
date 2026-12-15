#pragma once
#include "emoji.hpp"

namespace baizhi::symbols {
enum Group : unsigned { Numbers, Math, Sets, Greek, Physics, Powers, Arrows, Shapes,
                        Marks, Money, Roman, Sound, Faces, Count };
struct Section { const wchar_t* title; const char* codes; };
inline constexpr Section sections[]{
    {L"序号","vn vsz vshuzi vbianhao vyuanquan"},
    {L"数学","vm vsx vshuxue"},
    {L"集合","vjh vjihe"},
    {L"希腊字母","vg vxl vxila vxilazimu"},
    {L"物理","vp vwl vwuli vdanwei"},
    {L"上下标","vb vsxb vshangxiabiao"},
    {L"箭头","vt vjt vjiantou"},
    {L"图形","vtx vtuxing"},
    {L"标点","vbd vbiaodian"},
    {L"货币","vhb vhuobi"},
    {L"罗马数与字母","vlm vluoma"},
    {L"拼音","vpy vpinyin"},
    {L"颜文字","vy vywz vyan vyanwenzi vkaomoji"}
};
static_assert(std::size(sections)==Count);
struct Entry { Group group; const char* names; const wchar_t* words; unsigned slot=1; };
inline constexpr Entry rows[]{
#include "symbols.inc"
};

// Ordinary pinyin should pay for only one small bucket. This index is built
// at compile time and has no process-wide heap allocation or startup work.
constexpr unsigned bucket(std::string_view s) {
    unsigned h=0;
    for(char c:s) if(c!='\'') h=h*31u+unsigned(c);
    return h%512;
}
template<class F> constexpr void names(std::string_view list,F visit) {
    while(!list.empty()) {
        auto end=list.find(' ');
        visit(list.substr(0,end));
        if(end==list.npos) break;
        list.remove_prefix(end+1);
    }
}
struct Index {
    struct Node { uint16_t row,next; };
    uint16_t head[512]{};
    Node nodes[std::size(rows)*4]{};
    constexpr Index() {
        unsigned n=0;
        for(unsigned i=0;i<std::size(rows);++i) {
            if(rows[i].group==Faces) continue;
            names(rows[i].names,[&](std::string_view key){
                auto& first=head[bucket(key)];
                nodes[++n]={uint16_t(i),first};
                first=uint16_t(n);
            });
        }
    }
};
inline constexpr Index index{};
inline const Entry* lookup(std::string_view code) {
    if(code.size()<2 || code.size()>32) return nullptr;
    const auto first=index.head[bucket(code)];
    if(!first) return nullptr;
    char flat[32];
    if(code.find('\'')!=code.npos)
        code={flat,size_t(std::remove_copy(code.begin(),code.end(),flat,'\'')-flat)};
    for(auto n=first;n;n=index.nodes[n].next) {
        const auto& row=rows[index.nodes[n].row];
        if(emoji_data::tokenMatch(row.names,code,true)) return &row;
    }
    return nullptr;
}
template<class F> inline void split(std::wstring_view words,F visit) {
    while(!words.empty()) {
        auto end=words.find(L' ');
        visit(words.substr(0,end));
        if(end==words.npos) break;
        words.remove_prefix(end+1);
    }
}

// Prefer a whole, correctly pronounced Greek letter name over a synthetic
// string of syllables (e.g. 德尔塔 vs 的而他). Personal rules still run later.
inline void preferName(const Entry* row,std::string_view code,std::vector<Candidate>& out) {
    if(!row || row->group!=Greek || code.size()<5 || out.empty() || out.front().record ||
       out.front().score>=18.5f) return;
    auto full=std::find_if(out.begin(),out.end(),[&](const auto& c) {
        return c.used==code.size() && c.record && !c.corrected && c.text.size()>=2;
    });
    if(full!=out.end()) std::rotate(out.begin(),full,full+1);
}
inline void add(const Entry* row,std::string_view code,std::vector<Candidate>& out) {
    if(!row || row->slot>=5) return;
    size_t slot=std::min<size_t>(row->slot,out.size());
    if(row->slot==1 && slot && out.front().used!=code.size()) slot=0;
    const auto limit=row->slot==1 ? 3u : row->slot+1;
    split(row->words,[&](std::wstring_view word) {
        if(slot>=limit || std::any_of(out.begin(),out.end(),[&](const auto& c){return c.text==word;})) return;
        out.insert(out.begin()+slot++,{std::wstring(word),unsigned(code.size()),0,0,false,true});
    });
}

using List=std::vector<std::wstring_view>;
inline void append(List& list,const Entry& row,bool firstOnly=false) {
    std::wstring_view words=row.words;
    if(firstOnly) words=words.substr(0,words.find(L' '));
    split(words,[&](auto w) {
        if(std::find(list.begin(),list.end(),w)==list.end()) list.push_back(w);
    });
}
inline List section(unsigned group) {
    List list;
    // Make the first page useful before listing the alternate forms.
    if(group==Numbers || group==Math || group==Greek || group==Faces)
        for(auto& row:rows) if(row.group==group) append(list,row,true);
    for(auto& row:rows) if(row.group==group) append(list,row);
    return list;
}
inline List search(std::string_view term,bool faces) {
    List list;
    for(bool exact:{true,false})
        for(auto& row:rows) if((row.group==Faces)==faces && emoji_data::tokenMatch(row.names,term,exact))
            append(list,row);
    return list;
}
inline void candidates(const List& list,unsigned used,std::vector<Candidate>& out) {
    out.reserve(list.size());
    for(auto word:list) out.push_back({std::wstring(word),used,0,0,false,true});
}

// Explicit v commands belong only to full pinyin. Other v words, including
// VS Code, go through the usual decoder. Enter always keeps the typed keys.
inline bool command(std::string_view raw,const LONG* recent,std::vector<Candidate>& out,std::wstring& title) {
    if(raw.size()<2 || raw.front()!='v') return false;
    List list;
    auto tail=raw.substr(1);
    for(unsigned i=0;i<Count;++i) if(emoji_data::tokenMatch(sections[i].codes,raw,true)) {
        title=sections[i].title;
        candidates(section(i),unsigned(raw.size()),out);
        return true;
    }
    if(auto row=lookup(tail)) {
        title=sections[row->group].title;
        append(list,*row);
    } else if(raw=="vf" || raw=="vfh" || raw=="vfuhao") {
        title=L"常用符号";
        split(L"① ② ③ + − × ÷ ± = ≠ √ ∞ π Δ Ω ℃ ㎡ → ✓ ★", [&](auto word){list.push_back(word);});
    } else if(raw.starts_with("vf")) {
        title=L"符号";
        list=search(raw.substr(2),false);
    } else if(raw.starts_with("vy")) {
        title=L"颜文字";
        list=search(raw.substr(2),true);
    } else if(raw.starts_with("vx") || raw=="vemoji" || raw=="vemjio" || !emoji_data::direct(tail).empty()) {
        title=L"Emoji";
        auto query=raw=="vemoji" || raw=="vemjio" ? std::string_view{} :
            raw.starts_with("vx") && emoji_data::direct(tail).empty() ? raw.substr(2) : tail;
        out=emoji_data::choose(query,0,recent);
        if(out.empty() && raw.starts_with("vx") && query!=tail) out=emoji_data::choose(tail,0,recent);
        for(auto& c:out) c.used=unsigned(raw.size());
        return true;
    } else return false;
    candidates(list,unsigned(raw.size()),out);
    return true;
}
} // namespace baizhi::symbols
