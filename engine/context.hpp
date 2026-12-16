#pragma once
#include "lexicon.hpp"

namespace baizhi {
// This lives only in the composing session. Keep a pronunciation only where
// the dictionary gave us exactly one syllable per UTF-16 character.
struct History {
    static constexpr unsigned units=32,soundsKept=8;
    std::wstring text;
    std::string reading;
    void clear() {text.clear(); reading.clear();}
    void push(const Lexicon& lex,const Candidate& item) {
        text+=item.text;
        if (text.size()>units) text.erase(0,text.size()-units);
        auto sounds=lex.pronunciation(item.record,item.text);
        if(sounds.empty() && item.path) {
            std::array<uint32_t,8> ids{};
            unsigned count=item.records(lex,ids);
            for(unsigned i=0;i<count;++i) {
                auto part=lex.pronunciation(ids[i],lex.recover(ids[i]));
                if(part.empty()) {sounds.clear();break;}
                if(i) sounds+=L'\'';
                sounds+=part;
            }
        }
        if (sounds.empty() || size_t(std::count(sounds.begin(),sounds.end(),L'\''))+1!=item.text.size()) {
            reading.clear();
            return;
        }
        if (!reading.empty()) reading+='\'';
        reading.append(sounds.begin(),sounds.end());
        unsigned count=0;
        for (size_t i=reading.size();i>0;--i) {
            if (reading[i-1]=='\'' && ++count==soundsKept) {reading.erase(0,i);break;}
        }
    }
};

// Next contains at most twelve common tails per prefix. Also query the full
// spelling index across the commit boundary: even an uncommon compound can
// disambiguate a very common syllable, without building a second dictionary.
class Context {
    struct Entry {std::wstring_view word; float floor;};
    std::vector<Entry> entries_;
    void add(std::wstring_view word,float floor) {
        for (auto& e:entries_) if (e.word==word) {
            e.floor=std::max(e.floor,floor);
            return;
        }
        entries_.push_back({word,floor});
    }
public:
    Context(const Lexicon& lex,std::wstring_view previous) {
        if (previous.empty()) return;
        for (size_t n=std::min<size_t>(History::soundsKept,previous.size());n;--n) {
            auto head=previous.substr(previous.size()-n);
            lex.visit(format::Next,format::asBytes(head),[&](Hit h) {
                add(h.text, std::clamp(6.f+.70f*h.weight,14.f,21.f)+.55f*(n-1));
                return true;
            });
        }
    }
    void expand(const Lexicon& lex,std::wstring_view previous,std::string_view reading,
                std::string_view raw,bool initials,std::vector<Candidate>& pool) {
        if (reading.empty() || raw.empty() || raw.size()>(initials ? 8u : 30u) ||
            raw.find('\'')!=raw.npos) return;
        size_t n=1+std::count(reading.begin(),reading.end(),'\'');
        if (n>History::soundsKept || n>previous.size()) return;
        unsigned added=0;
        for (;n;--n) {
            auto head=previous.substr(previous.size()-n);
            std::string key;
            for (size_t i=0;i<reading.size();++i) {
                if (reading[i]!='\'' && (!initials || !i || reading[i-1]=='\'')) key+=reading[i];
            }
            key+=raw;
            unsigned visits=0;
            bool exact=false;
            auto match=[&](Hit h,bool completion) {
                if (++visits>64 || h.weight<6.f) return false;
                if (h.text.size()<=n || h.text.size()!=size_t(h.count) || !h.text.starts_with(head)) return true;
                // A spelling match alone can cross the wrong boundary or
                // select another reading of a polyphonic character.
                auto prefix=reading;
                for (size_t i=0;i<n;++i) {
                    std::string_view part=lex.syllable(h.ids[i]);
                    if (!prefix.starts_with(part)) return true;
                    prefix.remove_prefix(part.size());
                    if (i+1<n) {
                        if (!prefix.starts_with('\'')) return true;
                        prefix.remove_prefix(1);
                    }
                }
                if (!prefix.empty()) return true;
                auto tail=h.text.substr(n);
                if (completion && (tail.size()!=1 || h.weight<15.f)) return true;
                float score=std::clamp(1.4f*h.weight-1.f,10.f,24.f)+.8f*(n-1);
                if (initials) score-=raw.size()==1 ? 7.f : 3.f;
                if (completion) score-=5.f;
                else if (score>=16.f) exact=true;
                add(tail,score);
                // A fragment such as 算机 in 计 + suanji may have no record
                // of its own. Never attach the compound's offset to the tail.
                if (added<6 && score>=14.f && std::none_of(pool.begin(),pool.end(),[&](const Candidate& c) {
                    return c.used==raw.size() && !c.corrected && c.text==tail;
                })) {
                    pool.push_back({std::wstring(tail),unsigned(raw.size()),score});
                    pool.back().exact=!initials && !completion;
                    ++added;
                }
                return true;
            };
            lex.visit(initials ? format::Short : format::Full,key,[&](Hit h) {
                return match(h,false);
            });
            // Let 意 + wa offer 外 before the last key. This is a compatible
            // prefix, so it has no struck letters and cannot steal an exact
            // compound. Limit completions to a single trailing letter.
            if (!initials && !exact && raw.size()>=2 && raw.size()<=6)
                lex.completions(key,[&](Hit h,size_t missing) {if (missing==1) match(h,true);});
            if (n>1) reading.remove_prefix(reading.find('\'')+1);
        }
    }
    float floor(std::wstring_view word) const {
        for (auto& entry:entries_) if (entry.word==word) return entry.floor;
        return 0;
    }
    float bonus(std::wstring_view word) const {
        for (size_t k=0;k<entries_.size() && k<5;++k)
            if (word==entries_[k].word) return 2.4f-.3f*k;
        return 0;
    }
    bool empty() const {return entries_.empty();}
};

// Suggestions enter the same pool as ordinary conversions, only while the
// user is typing a compatible prefix. Never read the host's document text.
inline void continuations(const Lexicon& lex,const Habits& habits,std::wstring_view prior,
                          std::string_view raw,std::vector<Candidate>& pool) {
    if (prior.empty() || raw.empty() || raw.size()>30 || raw.find('\'')!=raw.npos) return;
    const unsigned used=unsigned(raw.size());
    habits.continuations(prior,lex.size(),[&](unsigned record,unsigned count) {
        auto word=lex.recover(record);
        auto reading=lex.pronunciation(record,word);
        if (reading.empty() || reading.front()!=raw.front()) return;
        std::string full,shortCode;
        bool first=true;
        for (auto ch:reading) {
            if (ch==L'\'') {first=true; continue;}
            full+=char(ch);
            if (first) shortCode+=char(ch);
            first=false;
        }
        if (!full.starts_with(raw) && !shortCode.starts_with(raw)) return;
        const float score=13.5f + std::min(8u,count)*1.4f;
        pool.push_back({std::wstring(word),used,score,record});
    });
    // Add frequent collocations without changing the offsets of old learned
    // phrases in baizhi.lex. Keep single-key suggestions behind deliberate picks.
    struct Pair { std::wstring_view before,word; std::string_view full,shortCode; };
    static constexpr Pair pairs[]{
        {L"今天",L"天气","tianqi","tq"}, {L"今天",L"下午","xiawu","xw"},
        {L"明天",L"早上","zaoshang","zs"}, {L"明天",L"见","jian","j"},
        {L"今天天气",L"怎么样","zenmeyang","zmy"}, {L"天气",L"预报","yubao","yb"},
        {L"周末",L"愉快","yukuai","yk"}, {L"生日",L"快乐","kuaile","kl"},
        {L"新年",L"快乐","kuaile","kl"}, {L"新春",L"快乐","kuaile","kl"},
        {L"一路",L"平安","pingan","pa"}, {L"注意",L"安全","anquan","aq"},
        {L"早点",L"休息","xiuxi","xx"}, {L"路上",L"小心","xiaoxin","xx"},
        {L"下班",L"回家","huijia","hj"}, {L"一起",L"吃饭","chifan","cf"},
        {L"到了",L"告诉我","gaosuwo","gsw"}, {L"收到",L"谢谢","xiexie","xx"},
        {L"谢谢",L"大家","dajia","dj"}, {L"感谢",L"支持","zhichi","zc"},
        {L"麻烦",L"帮忙","bangmang","bm"}, {L"请",L"查收","chashou","cs"},
        {L"请",L"稍等","shaodeng","sd"}, {L"请问",L"一下","yixia","yx"},
        {L"你好",L"世界","shijie","sj"}, {L"您好",L"请问","qingwen","qw"},
        {L"北京",L"大学","daxue","dx"}, {L"中国",L"银行","yinhang","yh"},
        {L"交通",L"银行","yinhang","yh"}, {L"招商",L"银行","yinhang","yh"},
        {L"项目",L"进度","jindu","jd"}, {L"会议",L"纪要","jiyao","jy"},
        {L"会议",L"时间","shijian","sj"}, {L"工作",L"安排","anpai","ap"},
        {L"需求",L"评审","pingshen","ps"}, {L"代码",L"评审","pingshen","ps"},
        {L"产品",L"经理","jingli","jl"}, {L"公司",L"地址","dizhi","dz"},
        {L"手机",L"号码","haoma","hm"}, {L"快递",L"单号","danhao","dh"},
        {L"收货",L"地址","dizhi","dz"}, {L"发票",L"抬头","taitou","tt"},
        {L"白纸",L"输入法","shurufa","srf"}, {L"输入法",L"设置","shezhi","sz"},
        {L"拼音",L"输入法","shurufa","srf"}, {L"个人",L"词库","ciku","ck"},
        {L"软件",L"开发","kaifa","kf"}, {L"操作",L"系统","xitong","xt"},
        {L"数据",L"分析","fenxi","fx"}, {L"用户",L"体验","tiyan","ty"},
        {L"网络",L"连接","lianjie","lj"}, {L"下载",L"链接","lianjie","lj"},
        {L"安装",L"完成","wancheng","wc"}, {L"版本",L"更新","gengxin","gx"}
    };
    for (auto& pair:pairs) {
        if (pair.full.front()!=raw.front() || !prior.ends_with(pair.before) ||
            (!pair.full.starts_with(raw) && !pair.shortCode.starts_with(raw))) continue;
        float score=raw.size()==1 ? 13.2f : raw==pair.shortCode || raw==pair.full ? 19.f : 16.f;
        unsigned record=0;
        lex.visit(format::Full,pair.full,[&](Hit hit) {
            if (hit.text!=pair.word) return true;
            record=hit.record;
            return false;
        });
        pool.push_back({std::wstring(pair.word),used,score,record});
    }
}
}
