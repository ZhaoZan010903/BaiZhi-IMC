#pragma once
#include "personal.hpp"
#include "vocabulary.hpp"

namespace baizhi {
namespace language {
struct Dialogue {std::wstring_view cue,reply;std::string_view full,abbr;};
#include "../build/language.inc"
static_assert(sizeof(gates)+sizeof(inputs)+sizeof(targets)+Personal::bytes+108*1024<128000000);
inline const BzInference& model() {
    static const auto weights=[] {
        BzInference g{};
        for(int k=0;k<3;k++) for(int i=0;i<BZ_D;i++) for(int j=0;j<BZ_W;j++)
            g.w[k][j][i]=bz_value(gates[k][i][j]);
        return g;
    }();
    return weights;
}
inline void advance(float *state,wchar_t ch) {
    bz_step(&model(),inputs[bz_symbol(ch)],state);
}
inline bool sensitive(std::wstring_view word) {
    if(word.empty() || word.size()>32) return true;
    unsigned digits=0;
    for(auto c:word) {
        if(c<32 || c==L'@' || c==L'/' || c==L'\\' || c==L'=' || c==L':') return true;
        if((c>=L'0' && c<=L'9') || (c>=L'０' && c<=L'９')) ++digits;
    }
    return digits>=3 || (digits && word.size()>=12);
}
}
class Intelligence {
    using Text=std::wstring_view;
    using Code=std::string_view;
    using Choices=std::vector<Candidate>;
    using Clock=std::chrono::steady_clock;
    Clock::time_point last_{};
    float state_[BZ_D]{};
    std::wstring sentence_,previous_,older_;
    std::array<unsigned,8> ids_{};
    unsigned used_{},epoch_{},symbols_{};
    bool blocked_{};
    static unsigned wordKey(unsigned scheme,Text word) {return fingerprint(word,2166136261u^scheme);}
    static unsigned across(Text context) {return fingerprint(context,0xb3020u);}
    static unsigned within(Text context) {
        return fingerprint(context.substr(context.size()>6?context.size()-6:0),0x8ced2u);
    }
    static unsigned tail(Text context) {return fingerprint(context.substr(context.size()>4?context.size()-4:0),0xc32403u);}
    static unsigned phrase(Code abbr) {
        unsigned h=0x8733u;
        for(char c:abbr) h=(h^c)*16777619u;
        return h|0x80000000u;
    }
    static bool enabled(unsigned flags) {return !(flags&(Modes::NoLearning|Modes::NoAdaptive));}
    static bool neural(unsigned flags) {return !(flags&(Modes::NoContext|Modes::NoNeural|Modes::NoAdaptive));}
    static bool dialogue(unsigned flags) {return !(flags&(Modes::NoContext|Modes::NoDialogue));}
    // For a reply such as 记得准时参加 the user can switch between full
    // syllables and initials at any boundary (jidezs, jdzhunshi, ...).
    // Bit k means the previous syllables covered exactly k typed letters.
    static bool matches(const Lexicon& lex,Code raw,Code full,Code abbreviated) {
        if (full.starts_with(raw) || abbreviated.starts_with(raw)) return true;
        if (raw.size()<2 || raw.size()>63 || raw.size()>full.size() || full.empty() ||
            raw.front()!=full.front() || raw.find('\'')!=raw.npos) return false;
        uint64_t positions=1;
        for (size_t i=0;positions && i<abbreviated.size();++i) {
            if (full.empty() || full.front()!=abbreviated[i]) return false;
            unsigned lengths;
            int n=lex.prefixes(full,lengths);
            for (;n;--n) {
                if (!(lengths&(1u<<n))) continue;
                const auto rest=full.substr(n);
                if (i+1==abbreviated.size() ? rest.empty() : rest.starts_with(abbreviated[i+1])) break;
            }
            if (!n) return false;
            const auto syllable=full.substr(0,n);
            uint64_t next=0;
            for (;positions;positions&=positions-1) {
                const unsigned pos=std::countr_zero(positions);
                const auto left=raw.substr(pos);
                if (syllable.starts_with(left)) return true;
                if (left.front()!=syllable.front()) continue;
                next|=uint64_t(1)<<(pos+1);
                if (left.starts_with(syllable)) next|=uint64_t(1)<<(pos+n);
            }
            full.remove_prefix(n);
            positions=next;
        }
        return false;
    }
    static bool spelling(const Lexicon& lex,unsigned rec,Text text,std::string& full,std::string& abbr) {
        auto read=lex.pronunciation(rec,text);
        if(read.empty()) return false;
        bool start=true;
        for(auto c:read) {
            if(c==L'\'') {start=true;continue;}
            if(c<L'a' || c>L'z') return false;
            if(start) abbr+=char(c);
            full+=char(c);
            start=false;
        }
        return true;
    }
    void feed(Text text) {
        for(auto c:text) {
            if(symbols_>=128) {std::fill_n(state_,BZ_D,0);symbols_=0;}
            language::advance(state_,c);
            ++symbols_;
        }
    }
    float relevance(unsigned scheme,Text text,unsigned day,bool adapt) const {
        if(!symbols_ || text.empty()) return 0;
        float score=bz_project(state_,language::targets[bz_symbol(text.front())])*.26f;
        if(adapt) score+=memory.score(wordKey(scheme,text),state_,day);
        return std::clamp(score,-6.f,6.f);
    }
    // An association contains dictionary offsets only. Unrecognised text,
    // raw letters and generated sentences never enter the phrase cache.
    void link(const Lexicon& lex,const Candidate& selected,unsigned flags) {
        if(!selected.record || selected.correctedTail ||
           lex.recover(selected.record)!=selected.text || !vocabulary::han(selected.text)) {
            blocked_=true;
            return;
        }
        if(!sentence_.empty() && selected.text.size()<=12)
            memory.associate(within(sentence_),lex.size(),&selected.record,1);
        if(blocked_ || used_>=ids_.size()) return;
        ids_[used_++]=selected.record;
        if(sentence_.size()+selected.text.size()>16) {blocked_=true;return;}
        if(dialogue(flags) && !previous_.empty()) {
            memory.associate(across(previous_),lex.size(),ids_.data(),used_);
            memory.associate(tail(previous_),lex.size(),ids_.data(),used_);
        }
        if(used_>=2 && !(flags&Modes::NoShortcuts)) {
            std::string full,abbr;
            for(unsigned i=0;i<used_;++i)
                if(!spelling(lex,ids_[i],lex.recover(ids_[i]),full,abbr)) return;
            if(abbr.size()>=2) memory.associate(phrase(abbr),lex.size(),ids_.data(),used_);
        }
    }
public:
    Personal memory;
    bool names{};
    void reset() {
        sentence_.clear();previous_.clear();older_.clear();
        used_=symbols_=0;blocked_=false;names=false;
        std::fill_n(state_,BZ_D,0);
        epoch_=memory.epoch();last_=Clock::now();
    }
    bool expire(Clock::time_point now=Clock::now()) {
        if(epoch_!=memory.epoch() || now-last_>std::chrono::seconds(90)) {reset();return true;}
        return false;
    }
    void boundary(unsigned flags) {
        expire();
        if(!dialogue(flags)) {reset();return;}
        if(sentence_.empty()) return;
        older_=std::move(previous_);
        previous_=std::move(sentence_);
        sentence_.clear();used_=0;blocked_=false;
        if(neural(flags)) feed(L"。");
        last_=Clock::now();
    }
    void rememberName(const Lexicon& lex,Code code,Text word) {
        if(!vocabulary::han(word) || word.size()<2 || word.size()>4) return;
        memory.set(0,code,word,Personal::Name);
        for(auto& n:vocabulary::names(lex,code,true)) if(n.word==word) {
            if(n.abbr!=code) memory.set(0,n.abbr,word,Personal::Name);
            break;
        }
    }
    void learn(const Lexicon& lex,unsigned flags,unsigned scheme,Code code,const Candidate& picked,
               const Candidate& first,bool manual,bool offered,bool replaced=false) {
        expire();
        last_=Clock::now();
        if(language::sensitive(picked.text)) {reset();return;}
        const bool training=enabled(flags) && memory;
        const bool english=vocabulary::latin(picked.text);
        if(training) {
            if(offered) {memory.count(false);if(picked.suggested) memory.count(true);}
            if(names && !scheme) rememberName(lex,code,picked.text);
            else if(!code.empty() && code.size()<=2 && !(flags&Modes::NoShortcuts) &&
                    vocabulary::han(picked.text) && picked.text.size()<=6 && (!picked.suggested || picked.text.size()==1)) {
                // Single-letter choices are scoped to their actual layout and code.
                if(manual && first.text!=picked.text) memory.rejected(scheme,code,first.text,replaced);
                memory.set(scheme,code,picked.text,Personal::Short,replaced?7u:manual?3u:1u);
            }
            if(english && !scheme && !(flags&Modes::NoEnglish))
                for(auto& item:vocabulary::english) if(item.word==picked.text && item.code.starts_with(code)) {
                    memory.set(0,code,item.word,Personal::English,manual?3u:1u);
                    if(code.size()>3 && std::all_of(item.word.begin(),item.word.end(),[](wchar_t c){return c<128;}))
                        memory.set(0,code.substr(0,3),item.word,Personal::English,1);
                    break;
                }
            if(neural(flags) && symbols_ && !code.empty() && !first.transient && picked.used==first.used) {
                unsigned day=brainDay();
                float delta=relevance(scheme,picked.text,day,true)-relevance(scheme,first.text,day,true);
                float rate=manual ? (replaced?1.f:.7f)*bz_sigmoid(-delta) : .045f;
                memory.train(wordKey(scheme,picked.text),state_,rate);
                if(manual && picked.text!=first.text) memory.train(wordKey(scheme,first.text),state_,-rate);
            }
        }
        // An unconfirmed automatic repair can be used as live context, but
        // must not create a learned phrase with a hole where that word was.
        if(training && !scheme && !(flags&Modes::NoContext)) link(lex,picked,flags);
        else blocked_=true;
        names=false;
        if(!(flags&Modes::NoContext)) {
            if(neural(flags)) feed(picked.text);
            sentence_+=picked.text;
            if(sentence_.size()>96) sentence_.erase(0,sentence_.size()-96);
        }
    }
    bool afterLatin() const {return !sentence_.empty() && sentence_.back()<128;}
    bool hasSentence() const {return !sentence_.empty();}
    void rank(const Lexicon& lex,unsigned flags,unsigned scheme,Code raw,Choices& pool) {
        expire();
        const bool personal=enabled(flags) && memory;
        const bool network=neural(flags) && symbols_;
        const bool privacy=(flags&Modes::NoLearning)!=0;
        const bool typed=!raw.empty();
        const unsigned today=memory && !privacy ? brainDay() : 0;
        const unsigned length=unsigned(raw.size());
        const bool explicitName=names && !scheme && typed;
        struct Offer {std::wstring word;float score{};};
        Offer best;
        std::wstring pinned,preferred;
        std::vector<std::wstring> hidden,lower;
        unsigned frequency=0;
        auto find=[&](Text w){return std::find_if(pool.begin(),pool.end(),[&](const Candidate& c){return c.text==w;});};
        auto offer=[&](Text word,float value,Text leading={}) {
            if(word.empty() || (!pool.empty() && pool.front().text==word && !explicitName)) return;
            if(std::find(hidden.begin(),hidden.end(),word)!=hidden.end() ||
               std::find(lower.begin(),lower.end(),word)!=lower.end()) return;
            if(network) value+=relevance(scheme,leading.empty()?word:leading,today,personal)*.55f;
            if(value>best.score) best={std::wstring(word),value};
        };
        if(typed && !privacy) memory.visit(scheme,raw,[&](const Personal::Rule& r) {
            auto word=r.text();
            unsigned age=today-r.day;
            if(r.kind==Personal::Pin) pinned=word;
            if(r.kind==Personal::Hidden) hidden.emplace_back(word);
            if(r.kind==Personal::Lower) lower.emplace_back(word);
            if(r.kind==Personal::Higher) offer(word,17);
            if(r.kind==Personal::Name && (!(flags&Modes::NoNames)||explicitName)) offer(word,19);
            if(!personal || age>=180) return;
            unsigned n=r.count>>(age/30);
            if(r.kind==Personal::Short && n>=3 && n>frequency && !(flags&Modes::NoShortcuts)) {
                preferred=word;frequency=n;
            }
            if(r.kind==Personal::English && n && !(flags&Modes::NoEnglish)) offer(word,11+std::min(n,5u));
        });
        for(auto& x:hidden) std::erase_if(pool,[&](const Candidate& c){return c.text==x;});
        for(auto& x:lower) if(auto i=find(x);i!=pool.end()) std::rotate(i,i+1,pool.end());
        auto insert=[&](Text word,unsigned pos,bool suggestion) {
            if(word.empty() || std::find(hidden.begin(),hidden.end(),word)!=hidden.end()) return;
            Candidate value{std::wstring(word),length,16.f};
            auto it=find(word);
            if(it!=pool.end()) {
                if(it->used==length) value=*it;
                pool.erase(it);
            }
            value.suggested=suggestion;
            pool.insert(pool.begin()+std::min<size_t>(pos,pool.size()),std::move(value));
        };
        if(!scheme && typed && (explicitName || (!(flags&Modes::NoNames) && vocabulary::nameContext(sentence_)))) {
            auto candidates=vocabulary::names(lex,raw,explicitName);
            if(explicitName) {
                for(auto it=candidates.rbegin();it!=candidates.rend();++it) insert(it->word,0,true);
                if(best.score>=15) insert(best.word,0,true);
                return;
            }
            if(!candidates.empty()) offer(candidates.front().word,12);
        }
        if(typed && !scheme && !(flags&Modes::NoEnglish) && (raw.size()>=3 || raw=="qq")) {
            const bool empty=pool.empty();
            unsigned added=0;
            const auto& index=vocabulary::englishIndex;
            for(auto i=index.first(raw);i;i=index.next[i]) {
                auto& e=vocabulary::english[i-1];
                if(!e.code.starts_with(raw)) continue;
                if(e.code==raw) {
                    if(empty && !pool.empty() && pool.front().transient) {
                        if(added<4 && find(e.word)==pool.end()) insert(e.word,++added,true);
                        continue;
                    }
                    if(find(e.word)==pool.end()) {
                        if(pool.empty() || (pool.front().used<length && raw.size()>3)) insert(e.word,0,false);
                        else offer(e.word,16);
                    }
                } else if(!std::all_of(e.word.begin(),e.word.end(),[](wchar_t c){return c<128;})) continue;
                else if(empty) {
                    if(pool.empty()) pool.push_back({std::wstring(raw.begin(),raw.end()),length,10.f,0,false,true});
                    if(added<4 && find(e.word)==pool.end()) insert(e.word,++added,true);
                } else offer(e.word,6.5f-.01f*float(e.code.size()));
            }
            if(empty && best.score<10 && !pool.empty() && pinned.empty() && lower.empty()) return;
        }
        if(typed && !scheme && raw=="l" && !(flags&Modes::NoShortcuts)) offer(L"了",5);
        // Recall a confirmed cross-sentence prefix only after repetition.
        auto recall=[&](unsigned key,float base) {
            memory.recall(key,lex.size(),[&](const Personal::Link& row,unsigned n) {
                if(n<2) return;
                std::wstring word;
                std::string full,abbr;
                for(auto id:row.records) {
                    if(!id) break;
                    auto w=lex.recover(id);
                    if(!vocabulary::han(w) || !spelling(lex,id,w,full,abbr)) return;
                    word+=w;
                }
                // Prefix and full continuation share the same learned first
                // step. Score that step once so accepting its first word in
                // pieces never suppresses the longer, equally frequent reply.
                if(word.size()<=16 && matches(lex,raw,full,abbr))
                    offer(word,base+std::min(5u,n)+word.size()*.18f,lex.recover(row.records[0]));
            });
        };
        if(!scheme && personal && typed && !(flags&(Modes::NoShortcuts|Modes::NoContext)) && length>=2 && length<=16)
            recall(phrase(raw),11);
        if(!scheme && personal && typed && !(flags&Modes::NoContext) && !sentence_.empty())
            recall(within(sentence_),12);
        if(!scheme && dialogue(flags) && !previous_.empty() && sentence_.empty()) {
            if(personal) {recall(across(previous_),24);recall(tail(previous_),18);}
            for(auto& d:language::conversations) {
                if(typed && raw.front()!=d.full.front()) continue;
                float base=previous_.ends_with(d.cue) ? 12+.3f*d.cue.size() :
                    previous_.find(d.cue)!=previous_.npos ? 9 :
                    d.cue.size()>=3 && older_.ends_with(d.cue) ? 6 : 0;
                if(base && matches(lex,raw,d.full,d.abbr)) offer(d.reply,base);
            }
        }
        // The recurrent model can nominate a normal conversion independently
        // of the phrase index. Limit scoring work and require a clear margin.
        if(typed && network && pool.size()>=2 && pool.front().used==length && !pool.front().transient) {
            const Text first=pool[0].text;
            const float baseline=relevance(scheme,first,today,personal);
            // First-character projections tie for 开会 / 开户. Advance a
            // private copy once for all siblings, never feed a viewed word
            // into the committed state or the user's persistent adapter.
            float preview[BZ_D],second=0;
            bool projected=false;
            for(size_t i=1;i<std::min<size_t>(12,pool.size());++i) {
                const auto& c=pool[i];
                if(c.used!=length || c.transient || c.corrected || c.score<pool.front().score-9.f) continue;
                auto gain=relevance(scheme,c.text,today,personal)-baseline;
                if(first.size()>1 && c.text.size()>1 && first[0]==c.text[0] && first[1]!=c.text[1] &&
                   vocabulary::han(first) && vocabulary::han(c.text)) {
                    if(!projected) {
                        std::copy_n(state_,BZ_D,preview);
                        language::advance(preview,first[0]);
                        second=bz_project(preview,language::targets[bz_symbol(first[1])]);
                        projected=true;
                    }
                    float alternative=bz_project(preview,language::targets[bz_symbol(c.text[1])]);
                    gain+=std::clamp((alternative-second)*.26f,-2.f,2.f);
                }
                if(gain>1.15f) offer(c.text,4+gain-i*.08f);
            }
        }
        if(!explicitName && !preferred.empty() && !pool.empty() && !pool[0].transient)
            insert(preferred,0,false);
        if(!pinned.empty()) insert(pinned,0,false);
        if(!best.word.empty() && (pool.empty() || best.word!=pool.front().text)) {
            const bool aggressive=(flags&Modes::Eager) && best.score>=10 && preferred.empty() && pinned.empty()
                && !pool.empty() && !pool[0].transient && !pool[0].exact;
            unsigned pos=!typed||aggressive?0:flags&Modes::Cautious?2:1;
            insert(best.word,pos,true);
        }
    }
};
}
