#pragma once
#include "lexicon.hpp"
#include "adaptive.hpp"
#include "modes.hpp"
#include "terms.hpp"
#include <memory>

namespace baizhi {
namespace double_pinyin {
// The two schemes share the initial keys. A final key may have two values,
// e.g. 小鹤 k means ing after j and uai after k. Check against the resident
// syllable trie before consuming the second key.
struct Final {std::string_view a, b{};};
constexpr Final flypy[26]{
    {"a"},{"in"},{"ao"},{"ai"},{"e"},{"en"},{"eng"},{"ang"},{"i"},
    {"an"},{"ing","uai"},{"iang","uang"},{"ian"},{"iao"},{"uo","o"},
    {"ie"},{"iu"},{"uan"},{"ong","iong"},{"ue","ve"},{"u"},{"ui","v"},
    {"ei"},{"ia","ua"},{"un"},{"ou"}
};
constexpr Final ziranma[26]{
    {"a"},{"ou"},{"iao"},{"iang","uang"},{"e"},{"en"},{"eng"},{"ang"},{"i"},
    {"an"},{"ao"},{"ai"},{"ian"},{"in"},{"uo","o"},{"un"},{"iu"},{"uan"},
    {"ong","iong"},{"ue","ve"},{"u"},{"ui","v"},{"ia","ua"},{"ie"},
    {"ing","uai"},{"ei"}
};
inline std::string initial(char ch) {
    switch(ch) {
        case 'v': return "zh";
        case 'i': return "ch";
        case 'u': return "sh";
        default: return std::string(1,ch);
    }
}
inline std::string pair(const Lexicon& lex,char first,char last,bool fly) {
    if (!lex || first<'a' || first>'z' || last<'a' || last>'z') return {};
    auto onset=initial(first);
    if (first=='a' || first=='o' || first=='e') {
        if (first==last) return onset;
        if (first=='e' && last=='r') return "er";
        // Two-letter zero-initial syllables are typed literally. Also
        // accept the same final key as in an ordinary consonant pair.
        if ((first=='a' && (last=='i'||last=='n'||last=='o')) ||
            (first=='e' && (last=='i'||last=='n')) ||
            (first=='o' && last=='u')) return onset+last;
        onset.clear();
    }
    if (last=='v' && (first=='j'||first=='q'||first=='x'||first=='y')) return onset+"u";
    auto f=(fly ? flypy : ziranma)[last-'a'];
    for (auto tail:{f.a,f.b}) {
        if (tail.empty() || (onset.empty() && tail.front()!=first)) continue;
        std::string syllable=onset;
        syllable+=tail;
        unsigned complete;
        lex.prefixes(syllable,complete);
        if (complete & (1u<<syllable.size())) return syllable;
    }
    return {};
}

struct Spelling {
    std::string expanded,joined;
    // Index by expanded byte offset, including synthetic apostrophes. Zero
    // rejects a candidate that stops halfway through a two-key syllable.
    uint8_t consumed[format::maxInput+1]{}, sounds[format::maxInput+1]{};
    unsigned limit=0;
    bool hasPairs=false;

    Spelling(const Lexicon& lex,std::string_view raw,bool fly) {
        static_assert(format::maxInput<=255);
        for (unsigned i=0,syllables=0; i<raw.size();) {
            char first=raw[i++];
            auto part=i<raw.size() ? pair(lex,first,raw[i],fly) : std::string{};
            if (part.empty()) part=initial(first);
            else {++i;hasPairs=true;}
            bool explicitBreak=i<raw.size() && raw[i]=='\'';
            while (i<raw.size() && raw[i]=='\'') ++i;
            joined+=part;
            expanded+=part;
            if (i<raw.size() || explicitBreak) expanded+='\'';
            ++syllables;
            if (expanded.size()<=format::maxInput) {
                limit=unsigned(expanded.size());
                consumed[limit]=uint8_t(i);
                sounds[limit]=uint8_t(syllables);
            }
        }
    }
};

inline unsigned characters(std::wstring_view text) {
    // A supplementary CJK character occupies two UTF-16 units.
    return unsigned(std::count_if(text.begin(),text.end(),[](wchar_t ch){
        return ch<0xdc00 || ch>0xdfff;
    }));
}

inline void initials(const Lexicon& lex,std::string_view raw,std::vector<Candidate>& out) {
    if (raw.size()<2 || raw.size()>12 || raw.find_first_of("aeo'")!=raw.npos) return;
    // i/u/v in a final position normally mean a vowel. Do not show 拿出
    // for ni or 不是 for bu. An explicit n'i still means the two initials.
    for (size_t i=1;i<raw.size();i+=2)
        if (raw[i]=='i'||raw[i]=='u'||raw[i]=='v') return;
    std::string key;
    for (char ch:raw) key+=initial(ch).front();
    // An exact two-key syllable still wins, but e.g. nh (nang) also offers
    // 你好 as an abbreviation without forcing the user to add separators.
    unsigned added=0;
    float ceiling=!out.empty() && out.front().used==raw.size() ? out.front().score-0.25f : 16.f;
    lex.visit(format::Short,key,[&](Hit h) {
        if (h.count!=int(raw.size())) return true;
        for (unsigned i=0;i<raw.size();++i)
            if ((raw[i]=='v'||raw[i]=='i'||raw[i]=='u') && lex.syllable(h.ids[i])[1]!='h') return true;
        if (std::any_of(out.begin(),out.end(),[&](const auto& c){return c.text==h.text;})) return true;
        float score=std::min(ceiling,h.weight-2.8f)-3.f*added;
        out.push_back({std::wstring(h.text),unsigned(raw.size()),score,h.record});
        return ++added<4;
    });
}
}

inline std::vector<Candidate> decodeDouble(const Lexicon& lex,const Preferences& prefs,
                                          const Habits& habits,std::string_view raw,
                                          std::wstring_view previous,bool fly,
                                          std::wstring* reading=nullptr,const DecodeOptions& options={}) {
    const auto* model=options.model;
    using namespace double_pinyin;
    if (reading) reading->clear();
    if (!lex || raw.empty() || raw.size()>format::maxInput || raw.front()=='\'' ||
        raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz'")!=raw.npos) return {};
    Spelling spelling(lex,raw,fly);
    if (reading) reading->assign(spelling.expanded.begin(),spelling.expanded.end());
    // Do not inherit full Pinyin corrections or frequency overrides. Learning
    // is keyed by the original keystrokes and the selected double layout.
    auto out=decode(lex,Preferences{},Habits{},std::string_view(spelling.expanded).substr(0,spelling.limit),
                    previous,nullptr,{false,false,false,options.contextModel,options.priorReading});
    std::erase_if(out,[&](const Candidate& c) {
        return c.used>spelling.limit || !spelling.consumed[c.used] ||
               characters(c.text)!=spelling.sounds[c.used];
    });
    for (auto& c:out) c.used=spelling.consumed[c.used];
    // luo and the interjection lo share a key on both layouts.
    if (raw=="lo") lex.visit(format::Full,raw,[&](Hit h) {
        if (std::none_of(out.begin(),out.end(),[&](const auto& c){return c.text==h.text;}))
            out.push_back({std::wstring(h.text),2,h.weight-4.6f,h.record});
        return true;
    });
    if (spelling.hasPairs) initials(lex,raw,out);
    std::vector<Candidate> extra;
    supplement(spelling.joined,extra);
    for (auto& c:extra) {
        if (std::any_of(out.begin(),out.end(),[&](const auto& x){return x.text==c.text;})) continue;
        c.used=unsigned(raw.size());
        out.push_back(std::move(c));
    }
    const auto scoped=scopedCode(fly ? 1u : 2u,raw);
    if (auto remembered=habits.recall(scoped,lex); !remembered.empty() &&
        std::none_of(out.begin(),out.end(),[&](const auto& c){return c.text==remembered;}))
        out.push_back({std::move(remembered),unsigned(raw.size()),18.5f});
    unsigned day=model ? Habits::today() : 0;
    auto learned=prefs.forReading(habits,scoped,previous);
    for (auto& c:out) {
        float personal=c.used==raw.size() ? learned(c.text) :
                       prefs.bonus(std::string_view(scoped).substr(0,1+c.used),c.text);
        c.score+=model ? model->score(lex,fly ? 1u : 2u,previous,raw,c,day,personal) : personal;
    }
    auto better=[&](const Candidate& a,const Candidate& b) {
        if ((a.used==raw.size())!=(b.used==raw.size())) return a.used==raw.size();
        return a.score>b.score;
    };
    if (!std::is_sorted(out.begin(),out.end(),better)) std::stable_sort(out.begin(),out.end(),better);
    if (reading && spelling.hasPairs && !out.empty() && out.front().used==raw.size() &&
        characters(out.front().text)==raw.size() && raw.find('\'')==raw.npos) {
        reading->clear();
        for (char ch:raw) {
            if (!reading->empty()) *reading+=L'\'';
            auto part=initial(ch);
            reading->append(part.begin(),part.end());
        }
    }
    return out;
}

// A small, read-only sidecar. A code is a base-27 sequence (1..26). Its
// records start with a UTF-16 unit count; bit 15 marks a prefix completion.
// The sentinel index entry supplies the end of the last record group.
namespace wubi_format {
constexpr uint32_t magic=0x31425751; // QWB1
struct Header {uint32_t signature,bytes,groups,entries;};
struct Index {uint32_t code,offset;};
static_assert(sizeof(Header)==16 && sizeof(Index)==8);
constexpr uint16_t completion=0x8000;
constexpr unsigned suggestions=5, maxGroup=256;
constexpr uint32_t key(std::string_view code) {
    if (code.size()>4) return 0;
    uint32_t result=0;
    for (char ch:code) {
        if (ch<'a' || ch>'z') return 0;
        result=result*27+(ch-'a'+1);
    }
    return result;
}
}

class Wubi86 {
    std::wstring path_;
    std::unique_ptr<Mapping> mapping_;
    const wubi_format::Header* header_{};

    bool ensure() {
        using namespace wubi_format;
        if (header_) return true;
        if (path_.empty() || mapping_) return false;
        mapping_=std::make_unique<Mapping>();
        uint32_t size=0;
        auto h=static_cast<const Header*>(mapping_->map(path_,0,size));
        if (!h || size<sizeof(Header)+2*sizeof(Index) || h->signature!=magic ||
            h->bytes!=size || !h->entries || !h->groups || h->groups>(size-sizeof(Header))/sizeof(Index)-1)
            return false;
        auto index=reinterpret_cast<const Index*>(h+1);
        if (index[0].offset!=sizeof(Header)+(h->groups+1)*sizeof(Index) ||
            index[h->groups].offset!=size) return false;
        header_=h;
        return true;
    }
    std::vector<Candidate> find(std::string_view code,unsigned used,bool predict) const {
        using namespace wubi_format;
        auto index=reinterpret_cast<const Index*>(header_+1);
        auto value=key(code);
        auto it=std::lower_bound(index,index+header_->groups,value,
            [](const Index& row,uint32_t k){return row.code<k;});
        if (it==index+header_->groups || it->code!=value) return {};
        uint32_t pos=it->offset,end=it[1].offset;
        if ((pos&1u) || (end&1u) || pos<index[0].offset || end>header_->bytes || pos>=end) return {};
        auto bytes=reinterpret_cast<const char*>(header_);
        std::vector<Candidate> result;
        while (pos<end) {
            uint16_t count;
            std::memcpy(&count,bytes+pos,sizeof count);
            pos+=sizeof count;
            bool preview=(count&completion)!=0;
            if (preview && !predict) break;
            count &= ~completion;
            if (!count || count>format::maxInput || (end-pos)/2<count || result.size()>=maxGroup)
                return {};
            float score=(preview ? 6.f : 20.f)-0.5f*result.size();
            result.push_back({std::wstring(reinterpret_cast<const wchar_t*>(bytes+pos),count),used,score});
            pos+=2*count;
        }
        return result;
    }
public:
    void unload() {
        header_=nullptr;
        mapping_.reset();
    }
    // Store only a path on session open. No I/O, heap index or word cache in
    // Pinyin mode. A new prepare also releases any mapping from an older path.
    void prepare(const std::wstring& lexPath) {
        unload();
        path_=lexPath.substr(0,lexPath.find_last_of(L"\\/")+1)+L"wubi.lex";
    }
    bool loaded() const {return header_!=nullptr;}
    std::vector<Candidate> decode(std::string_view raw) {
        if (raw.empty() || raw.size()>format::maxInput || raw.front()=='\'' ||
            raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz'")!=raw.npos || !ensure()) return {};
        // Single codes include top prefix matches. Never let a suggested
        // completion consume a following code during continuous typing.
        auto split=raw.find('\'');
        auto len=std::min<size_t>(4,std::min(split,raw.size()));
        for (;len;--len) {
            unsigned used=unsigned(len);
            while (used<raw.size() && raw[used]=='\'') ++used;
            auto results=find(raw.substr(0,len),used,len==raw.size());
            if (!results.empty() || raw.size()<=4 || split<=4) return results;
        }
        return {};
    }
};
}
