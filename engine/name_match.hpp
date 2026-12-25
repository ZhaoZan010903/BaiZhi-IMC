
#pragma once
#include "vocabulary.hpp"
#include "correction.hpp"

namespace baizhi::vocabulary::naming {
// Compare one *confirmed* full spelling with an explicit name-mode input.
// Ambiguous matches are not guessed. The normal decoder never calls this
// search, and the caller skips it in private fields and with typos off.
inline unsigned editCost(Code key,Code full) {
    if(key==full || key.size()+1<full.size() || full.size()+1<key.size())return 0;
    size_t i=0;
    while(i<key.size() && i<full.size() && key[i]==full[i])++i;
    if(key.size()==full.size()) {
        if(i+1<key.size() && key[i+1]==full[i] && key[i]==full[i+1] &&
           key.substr(i+2)==full.substr(i+2))return 1;
        if(key[i]>='a' && key[i]<='z' && correction::nearby[key[i]-'a'].find(full[i])!=Code::npos &&
           key.substr(i+1)==full.substr(i+1))return 2;
    } else {
        if(key.size()<full.size())std::swap(key,full);
        if(key.substr(i+1)==full.substr(i))return i && key[i]==key[i-1]?1:3;
    }
    return 0;
}
struct Repair {
    std::wstring word,display;
    unsigned cost=4;
    bool ambiguous=false;
    void consider(const Lexicon& lex,Code key,Code full,Text name) {
        if(full.size()<=name.size()+1 || full.find_first_not_of("abcdefghijklmnopqrstuvwxyz")!=Code::npos ||
           !han(name) || name.size()<2 || name.size()>4)return;
        unsigned price=editCost(key,full);
        if(!price || price>cost)return;
        auto reading=spaced(lex,full);
        if(reading.empty() || size_t(std::count(reading.begin(),reading.end(),L'\''))+1!=name.size())return;
        if(price==cost) {
            if(word!=name)ambiguous=true;
            return;
        }
        cost=price;
        ambiguous=false;
        word=name;
        display=std::move(reading);
    }
};

// A full dictionary word is a safer reading than a new, unconfirmed name.
// This also protects examples such as 请注意 and 联系客服 after a name cue.
inline bool commonWord(const Lexicon& lex,Code key,Text name,int cue,float score) {
    bool common=false;
    lex.visit(format::Full,key,[&](Hit hit) {
        if(hit.count<2 || hit.text==name || hit.weight<11.f)return false;
        if(hit.text.front()==name.front() && name.size()>=3 && score>=8.f && (cue || hit.weight<16.f))return false;
        if(cue>=2 && score>=6.f && (cue>2 || hit.weight<14.f))return false;
        common=true;
        return false;
    });
    return common;
}

struct Fragment {
    std::wstring word;
    float score{};
    std::wstring other{};
};

template<class Recall>
Fragment match(const Lexicon& lex,Code key,int cue,Recall& recall,bool variations=false) {
    if(key.size()<2 || key.size()>24)return {};
    if(cue) {
        auto learned=recall(key);
        if(!learned.empty())return {std::move(learned),17.f};
    }
    auto candidates=names(lex,key,false,cue!=0,variations?4:1);
    if(candidates.empty())return {};
    auto& n=candidates.front();
    if(!cue && (n.shortened || n.word.size()<3 || n.score<8.f))return {};
    if(commonWord(lex,key,n.word,cue,n.score))return {};
    Fragment result{std::move(n.word),n.score+5.f*n.shortened};
    if(variations && n.score>=4.f)for(size_t i=1;i<candidates.size();++i) {
        auto& other=candidates[i];
        if(other.score<n.score-2.5f)break;
        if(other.word.front()==result.word.front() && other.word.size()==result.word.size()) {
            result.other=std::move(other.word);
            break;
        }
    }
    return result;
}

struct Frame {Code key;Text word;};
inline constexpr Frame cues[]{
    {"fuzerenshi",L"负责人是"},{"lianxirenshi",L"联系人是"},{"mingzishi",L"名字是"},
    {"zhaoyixia",L"找一下"},{"qingjiao",L"请教"},{"fagei",L"发给"},{"jiaogei",L"交给"},
    {"zhuangei",L"转给"},{"lianxi",L"联系"},{"tongzhi",L"通知"},{"gaosu",L"告诉"},
    {"mafan",L"麻烦"},{"wojiao",L"我叫"},{"yaoqing",L"邀请"},{"qingwen",L"请问"},
    {"renshi",L"认识"},{"zhao",L"找"},{"qing",L"请"},{"rang",L"让"}
};
inline constexpr Frame connectors[]{
    {"haiyou",L"还有"},{"yiji",L"以及"},{"he",L"和"},{"gen",L"跟"},{"yu",L"与"},
    {"tongzhi",L"通知"},{"lianxi",L"联系"}
};

// A previous conversion may have committed one person and the conjunction
// separately. Keep that context only for a plausible name or an explicit
// role, so unrelated expressions ending in 和 do not start a list of names.
inline int previousRole(Text previous) {
    if(auto cue=nameContext(previous))return cue;
    for(Text conjunction:{L"和",L"与",L"跟",L"以及",L"还有"}) {
        if(!previous.ends_with(conjunction))continue;
        auto prefix=previous.substr(0,previous.size()-conjunction.size());
        if(prefix.size()<2)return 0;
        for(unsigned tail:{2u,1u}) {
            if(prefix.size()<=tail)continue;
            auto surname=prefix.substr(0,prefix.size()-tail);
            for(auto& row:families) {
                if(row.cut ? !surname.ends_with(row.forms) : row.forms.find(surname.back())==Text::npos)continue;
                const auto before=surname.substr(0,surname.size()-(row.cut?2:1));
                if(nameContext(before))return 2;
                if(!before.empty())continue;
                if(tail==2 && pair(prefix[prefix.size()-2],prefix.back())>0)return 2;
                if(tail==1 && position(prefix.back(),Position::Single)>0)return 1;
            }
        }
        break;
    }
    return 0;
}
inline constexpr Code titles[]{
    "laoshi","tongxue","tongshi","jingli","zhuren","xiansheng","nvshi","boshi",
    "gongchengshi","jiaoshou","yisheng","zhuguan","zongjian"
};
inline constexpr Code actions[]{
    "canjia","yiqi","lai","guolai","bangmang","kanyixia","chuli","kaihui","queren",
    "mingtian","jintian","xiawu","shangwu","wanshang","shuo","fuze","genjin","dianhua","yigong"
};

// Map decoder syllables to typed offsets. Never splice a display string for
// an edit, a completion or a Latin token into the original input.
struct Boundaries {
    std::array<unsigned,format::maxComposition+1> at{};
    unsigned count{};
    bool align(Code raw,Text text,Text display) {
        if(text.size()>format::maxComposition || !han(text))return false;
        unsigned pos=0;
        for(auto ch:display) {
            if(ch==L'\'') {
                if(count==text.size() || pos==at[count])return false;
                at[++count]=pos;
            } else if(pos>=raw.size() || ch!=raw[pos++])return false;
        }
        if(pos!=raw.size() || pos==at[count] || count+1!=text.size())return false;
        at[++count]=pos;
        return true;
    }
    unsigned ending(unsigned start,size_t width) const {
        for(unsigned j=start+1;j<=count && at[j]<=at[start]+width;++j)
            if(at[j]==at[start]+width)return j;
        return 0;
    }
    Frame left(Code raw,unsigned pos,unsigned& from) const {
        const auto before=raw.substr(0,at[pos]);
        for(auto cue:cues)if(before.ends_with(cue.key)) {
            auto offset=before.size()-cue.key.size();
            for(unsigned j=pos;j && at[j-1]>=offset;--j)
                if(at[j-1]==offset){
                    // Do not cut the shorter cue inside a longer one.
                    for(auto longer:cues)if(longer.key.size()>cue.key.size() &&
                            longer.key.starts_with(cue.key) && raw.substr(offset).starts_with(longer.key))return {};
                    from=j-1;
                    return cue;
                }
        }
        return {};
    }
};

inline bool follows(Code rest,const auto& set) {
    for(auto word:set)if(rest.starts_with(word))return true;
    return false;
}

// Reuse the winning spelling rather than decoding arbitrary substrings.
// Accept a short span after a cue, before a title, or on both sides of a
// connector. The surrounding words keep their original reading and text.
template<class Recall>
std::wstring sentence(const Lexicon& lex,Code raw,const Candidate& item,bool cue,Recall& recall) {
    if(raw.size()<6 || !item.path || item.corrected || item.used!=raw.size() ||
       item.text.size()<3 || raw.find('\'')!=Code::npos)return {};
    Boundaries boundaries;
    if(!boundaries.align(raw,item.text,item.path->display))return {};
    const auto n=boundaries.count;
    const auto& at=boundaries.at;
    const Text text=item.text;
    std::wstring best;
    float high=0;
    unsigned probes=0;
    auto read=[&](unsigned begin,unsigned end,bool joined) {
        auto key=raw.substr(at[begin],at[end]-at[begin]);
        if(key.size()>20 || ++probes>20)return Fragment{};
        return match(lex,key,joined?3:2,recall);
    };
    for(unsigned i=0;i+1<n && probes<20;++i) {
        unsigned from=i;
        auto left=boundaries.left(raw,i,from);
        if(i && left.word.empty())continue;
        const bool anchored=!left.word.empty() || (!i && cue);
        std::wstring prefix(text.substr(0,from));
        prefix+=left.word;
        // Explore only explicit connectors. Bound both the number of people
        // and the total number of hypotheses, independent of sentence size.
        auto extend=[&](auto& self,unsigned start,unsigned people,float score)->void {
            const auto saved=prefix.size();
            for(unsigned j=start+2;j<=std::min(n,start+5) && probes<20;++j) {
                const Code rest=raw.substr(at[j]);
                bool end=rest.empty() && (anchored || people);
                bool titled=follows(rest,titles);
                bool action=(anchored || people) && follows(rest,actions);
                Frame connector{};
                unsigned next=0;
                if(people<3)for(auto link:connectors)if(rest.starts_with(link.key)) {
                    auto where=boundaries.ending(j,link.key.size());
                    if(where && where+1<n){next=where;connector=link;break;}
                }
                if(!end && !titled && !action && !next)continue;
                auto person=read(start,j,people || next);
                if(person.word.empty())continue;
                const auto sum=score+person.score;
                prefix+=person.word;
                const float value=sum+(titled?3.f:0.f)+(end?2.f:0.f);
                if((end || titled || action) && value>high) {
                    best=prefix;
                    best+=text.substr(j);
                    high=value;
                }
                if(next) {
                    prefix+=connector.word;
                    self(self,next,people+1,sum);
                }
                prefix.resize(saved);
            }
        };
        extend(extend,i,0,0);
    }
    return best;
}

template<class Recall>
Fragment suggest(const Lexicon& lex,Code raw,Text previous,const std::vector<Candidate>& pool,
                 bool sentences,Recall&& recall) {
    if(pool.empty() || raw.size()<4 || pool.front().transient)return {};
    const auto& first=pool.front();
    const int context=previousRole(previous);
    if(raw.size()<=24 && (context || (raw.size()>=6 && (!first.exact || first.text.size()>=3)))) {
        auto direct=match(lex,raw,context,recall,context==2);
        // If the ordinary decoder already supplied the best spelling,
        // retain its ordinary alternatives too. Otherwise a common noun
        // after a cue can attract an unrelated name variant.
        if(!direct.word.empty() && direct.word==first.text)return {};
        if(!direct.word.empty() && (context!=1 || direct.score>=4.f))return direct;
    }
    if(!sentences || first.exact || first.text.size()<3)return {};
    const auto count=std::min<size_t>(pool.size(),3);
    for(size_t i=0;i<count;++i) {
        auto full=sentence(lex,raw,pool[i],context!=0,recall);
        if(!full.empty())return {std::move(full),12.f};
    }
    return {};
}
}
