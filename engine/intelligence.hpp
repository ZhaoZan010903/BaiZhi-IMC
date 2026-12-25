#pragma once
#include "dialogue.hpp"
#include "adaptive.hpp"
#include "forecast.hpp"
#include "semantics.hpp"
#include "distribution.hpp"
#include "sparse.hpp"
#include "sentence.hpp"
#include "vocabulary.hpp"
#include "name_match.hpp"
#include "preference.hpp"
#include "boundaries.hpp"
#include "sense.hpp"
#include "lexlinks.hpp"
#include <utility>

namespace baizhi {
namespace language {
#include "../build/language.inc"
// Decimal MB. This is an upper bound, not a reservation in each host.
inline constexpr uint64_t budget=512'000'000;
inline constexpr uint64_t tensors=sizeof(gates)+sizeof(inputs)+sizeof(targets)+semantics::storage+
                                  sizeof(BzInference)+sizeof(sequence::Bundle)+sizeof(topics::weights)+sizeof(topics::features)+
                                  sizeof(boundaries::detail::nodes)+sizeof(boundaries::detail::cost)+repetition::bytes;
inline constexpr uint64_t mutableBytes=Personal::bytes+108*1024+sizeof(Modes::Storage);
static_assert(tensors+mutableBytes+16*1024<=budget); // Include Android's nine-key ranking.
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
// Long Chinese compositions need their suffix for the next keystroke, but
// keep the 32-unit privacy cutoff for all persistent learning and rules.
inline bool contextOnly(const Candidate& item) {
    return !item.corrected && item.text.size()>32 && item.text.size()<=format::maxComposition &&
           vocabulary::han(item.text);
}
}
class Intelligence {
    using Text=std::wstring_view;
    using Code=std::string_view;
    using Choices=std::vector<Candidate>;
    using Clock=std::chrono::steady_clock;
    Clock::time_point last_{};
    bool expiryPending_{};
    float state_[BZ_D]{};
    std::wstring sentence_;
    DialogueWindow dialogue_;
    forecast::Trace turns_;
    forecast::Projection predictions_;
    semantics::Context meaning_;
    distribution::Predictor relations_;
    std::array<unsigned,8> ids_{};
    unsigned used_{},epoch_{};
    bool projected_{};
    bool blocked_{};
    preference::Pieces pieces_;
    unsigned lastTurn_{},confirmed_{};
    Text confirmed() const {
        const Text text=sentence_;
        return text.substr(text.size()-std::min<size_t>(text.size(),confirmed_));
    }
    static unsigned wordKey(unsigned scheme,Text word) {return fingerprint(word,2166136261u^scheme);}
    static unsigned within(Text context) {
        return fingerprint(context.substr(context.size()>6?context.size()-6:0),0x8ced2u);
    }
    static unsigned phrase(Code abbr) {
        unsigned h=0x8733u;
        for(char c:abbr) h=(h^c)*16777619u;
        return h|0x80000000u;
    }
    static bool enabled(unsigned flags) {return !(flags&(Modes::NoLearning|Modes::NoAdaptive));}
    static bool neural(unsigned flags) {return !(flags&(Modes::NoContext|Modes::NoNeural|Modes::NoAdaptive));}
    static bool dialogue(unsigned flags) {return !(flags&(Modes::NoContext|Modes::NoDialogue));}
    static bool topical(unsigned flags) {return neural(flags) && !(flags&Modes::NoTopics);}
    static bool forecasting(unsigned flags) {return topical(flags) && dialogue(flags);}
    static bool spelling(const Lexicon& lex,unsigned rec,Text text,std::string& parts,std::string& abbr) {
        auto read=lex.pronunciation(rec,text);
        if(read.empty()) return false;
        if(!parts.empty()) parts+='\'';
        bool start=true;
        for(auto c:read) {
            if(c==L'\'') {parts+='\'';start=true;continue;}
            if(c<L'a' || c>L'z') return false;
            if(start) abbr+=char(c);
            parts+=char(c);
            start=false;
        }
        return true;
    }
    void feed(Text text) {
        for(auto c:text) language::advance(state_,c);
        projected_=true;
    }
    void project(const Lexicon& lex) {
        predictions_.project(lex.forecastModel(),turns_);
        meaning_.read(turns_);
        relations_.read(lex.wordRelations(),turns_);
    }
    void reweight() {
        predictions_.reweight(turns_);
        meaning_.read(turns_);
        relations_.reweight(turns_);
    }
    float relevance(unsigned scheme,Text text,unsigned day,bool adapt) const {
        if(!projected_ || text.empty()) return 0;
        float score=bz_project(state_,language::targets[bz_symbol(text.front())])*.26f;
        if(adapt) score+=memory.score(wordKey(scheme,text),state_,day);
        return std::clamp(score,-6.f,6.f);
    }
    // Session-only entity cache. Only dictionary IDs, fingerprints, ages
    // and counts survive a sentence boundary. No window/document scraping.
    struct Mention {uint32_t token{},record{},position{},count{};};
    std::array<Mention,64> mentions_{};
    uint32_t position_{};
    unsigned cursor_{};
    void mention(const Lexicon& lex,const Candidate& picked) {
        std::array<uint32_t,8> records{};
        auto count=picked.records(lex,records);
        for(unsigned i=0;i<count;++i) {
            auto word=lex.recover(records[i]);
            if(word.size()<2 || word.size()>12 || !vocabulary::han(word)) continue;
            auto id=sequence::Usage::token(word);
            auto it=std::find_if(mentions_.begin(),mentions_.end(),[&](auto& m){
                return m.record && m.token==id && lex.recover(m.record)==word;
            });
            if(it==mentions_.end()) {
                auto& slot=mentions_[cursor_++%mentions_.size()];
                slot={id,records[i],position_,1};
            } else {
                it->count=position_-it->position>=forecast::capacity?1:std::min(4u,it->count+1);
                it->position=position_;
            }
        }
    }
    float recent(Text word) const {
        if(word.size()<2 || word.size()>12 || !cursor_) return 0;
        auto id=sequence::Usage::token(word);
        for(auto& m:mentions_) if(m.record && m.token==id) {
            auto age=position_-m.position;
            if(age+word.size()>forecast::capacity) return 0;
            return (1.9f+.9f*m.count)*(1.f-age/640.f);
        }
        return 0;
    }
    static unsigned mixedKey(unsigned bucket) {return 0x43b10000u+bucket;}
    void rememberPhrase(const Lexicon& lex,const unsigned* ids,unsigned count) {
        if(!count) return;
        std::string full,abbr;
        for(unsigned i=0;i<count;++i)
            if(!spelling(lex,ids[i],lex.recover(ids[i]),full,abbr)) return;
        if(abbr.size()<2 || abbr.size()>16) return;
        memory.associate(phrase(abbr),lex.size(),ids,count);
        // First four keystrokes index every mixed form in bounded space.
        // The complete pronunciation is checked again when recalling a hit.
        if(abbr.size()>=3) phonetic::indexReading(full,[&](unsigned bucket) {
            if(bucket>=phonetic::shortBuckets)
                memory.associate(mixedKey(bucket),lex.size(),ids,count);
        });
    }
    void link(const Lexicon& lex,const Candidate& selected,unsigned flags) {
        std::array<uint32_t,8> records{};
        auto count=selected.records(lex,records);
        if(!count || !vocabulary::han(selected.text)) {blocked_=true;pieces_.reset();return;}
        // Do not also index an inferred name in the unrestricted dialogue
        // or mixed-spelling tables. Its own channel observes NoNames.
        if(pieces_.observe(memory,lex,sentence_,records.data(),count,flags)) {blocked_=true;return;}
        if(!sentence_.empty() && selected.text.size()<=12)
            memory.associate(within(sentence_),lex.size(),records.data(),count);
        if(!(flags&Modes::NoShortcuts) && (count>=2 || selected.text.size()>=3))
            rememberPhrase(lex,records.data(),count);
        if(blocked_ || used_+count>ids_.size() || sentence_.size()+selected.text.size()>16) {
            blocked_=true;
            return;
        }
        std::copy_n(records.begin(),count,ids_.begin()+used_);
        used_+=count;
        if(dialogue(flags)) dialogue_.learn(topical(flags),[&](unsigned key) {
            memory.associate(key,lex.size(),ids_.data(),used_);
        });
        if(used_>count && !(flags&Modes::NoShortcuts)) rememberPhrase(lex,ids_.data(),used_);
    }
public:
    const forecast::Trace* history(unsigned flags) const {
        return forecasting(flags) && !(flags&Modes::Cautious) && turns_.count ? &turns_ : nullptr;
    }
    DecodeContext context(unsigned flags) const {
        if(!neural(flags) || (!projected_ && !predictions_.active()) || (flags&Modes::Cautious)) return {};
        return {this,[](const void* source,Text word,bool first) {
            const auto& brain=*static_cast<const Intelligence*>(source);
            // Score the first arc before beam pruning. Later words may
            // reuse an entity but never advance the committed GRU state.
            float network=first?std::clamp(brain.relevance(0,word,0,false)*.3f,-1.f,1.f):0.f;
            return std::max(brain.recent(word),brain.predictions_.boost(word))+network;
        }};
    }
    Personal memory;
    bool names{};
    void reset() {
        sentence_.clear();dialogue_.reset();
        turns_={};predictions_.clear();meaning_.clear();relations_.clear();
        mentions_={};cursor_=position_=0;
        pieces_.reset();lastTurn_=confirmed_=0;
        used_=0;projected_=blocked_=names=false;
        std::fill_n(state_,BZ_D,0);
        epoch_=memory.epoch();last_=Clock::now();
    }
    bool expire(Clock::time_point now=Clock::now()) {
        if(epoch_!=memory.epoch() || now-last_>std::chrono::seconds(90)) {
            reset();
            expiryPending_=true;
            return true;
        }
        return false;
    }
    // A rank or commit can cross the deadline after Session::refresh.
    // Preserve that event until the caller also invalidates its decoding
    // cache, the adjacent word and all paused editors.
    bool takeExpiry() {
        expire();
        return std::exchange(expiryPending_,false);
    }
    void boundary(unsigned flags) {
        expire();
        if(!dialogue(flags)) {reset();return;}
        turns_.pause(true);
        reweight();
        if(sentence_.empty()) return;
        lastTurn_=enabled(flags)?preference::token(confirmed(),true):0;
        confirmed_=0;
        pieces_.reset();
        dialogue_.close(sentence_);
        sentence_.clear();used_=0;blocked_=false;
        if(neural(flags)) feed(L"。");
        last_=Clock::now();
    }
    void clause(unsigned flags) {
        expire();
        if(!forecasting(flags)) {reset();return;}
        // Do not concatenate two sides of a comma into a learned shortcut.
        turns_.pause(false);
        reweight();
        pieces_.reset();lastTurn_=confirmed_=0;
        used_=0;blocked_=true;names=false;
        if(!sentence_.empty() && sentence_.back()!=L'，') {
            sentence_+=L'，';
            if(sentence_.size()>topics::maxUnits) sentence_.erase(0,1);
            feed(L"，");
        }
    }
    struct SavedField {
        forecast::Trace trace;
        Clock::time_point last{};
        unsigned epoch{},options{};
    };
    bool save(SavedField& field,unsigned flags) {
        field={};
        if(expire() || !turns_.count || !forecasting(flags) || flags&Modes::NoLearning) return false;
        field={turns_,last_,epoch_,flags};
        return true;
    }
    bool restore(const SavedField& field,const Lexicon& lex,unsigned flags) {
        if(!field.trace.count || !forecasting(flags) || flags&Modes::NoLearning ||
           field.epoch!=memory.epoch() || field.options!=flags || !lex.forecastModel() ||
           Clock::now()-field.last>std::chrono::seconds(90)) return false;
        turns_=field.trace;
        project(lex);
        last_=field.last;
        return true;
    }
    void rememberName(const Lexicon& lex,Code code,Text word) {
        if(!vocabulary::han(word) || word.size()<2 || word.size()>4) return;
        memory.set(0,code,word,Personal::Name);
        for(auto& n:vocabulary::names(lex,code,true)) if(n.word==word) {
            if(n.abbr!=code) memory.set(0,n.abbr,word,Personal::Name);
            // A deliberate selection from a mixed or separated spelling also
            // supplies the full reading, including surname-specific sounds.
            if(n.full!=code && n.full!=n.abbr) memory.set(0,n.full,word,Personal::Name);
            break;
        }
    }
    unsigned choiceContext(unsigned flags) const {
        if(!memory || !enabled(flags) || (flags&Modes::NoContext)) return 0;
        return sentence_.empty() ? (dialogue(flags)?lastTurn_:0u) : preference::token(confirmed());
    }
    void forgetPreference(const Lexicon& lex,Text word) {
        memory.forgetNames(word);
        memory.forgetLinks([&](const Personal::Link& row) {
            auto domain=lex.size()^row.bytes;
            if(domain && domain!=preference::nameSpace && domain!=preference::phraseSpace &&
               domain!=preference::contextSpace) return false;
            if(domain==preference::nameSpace && word.size()>=2) {
                std::wstring phrase;
                for(auto id:row.records) {
                    if(!id) break;
                    auto part=lex.recover(id);
                    if(part.empty() || phrase.size()+part.size()>12) return false;
                    phrase+=part;
                }
                return phrase.find(word)!=Text::npos;
            }
            return preference::matches(lex,row,word);
        });
        pieces_.reset();
    }
    void learn(const Lexicon& lex,unsigned flags,unsigned scheme,Code code,const Candidate& picked,
               const Candidate& first,bool manual,bool offered,bool replaced=false,unsigned erasedContext=0) {
        expire();
        last_=Clock::now();
        const bool contextOnly=language::contextOnly(picked);
        if(language::sensitive(picked.text) && !contextOnly) {reset();return;}
        // Consenting to a suggested name confirms the characters only.
        // Never turn a corrected key sequence into a new personal alias.
        const bool training=!contextOnly && enabled(flags) && memory && !(names && picked.corrected);
        const bool english=vocabulary::latin(picked.text);
        if(training) {
            const auto prior=!scheme && !(flags&Modes::NoContext)?
                (replaced && erasedContext?erasedContext:choiceContext(flags)):0u;
            if(prior && !names && (code.size()>2 || !(flags&Modes::NoShortcuts)))
                preference::record(memory,lex,prior,code,picked,first,manual,replaced,flags);
            if(offered) {memory.count(false);if(picked.suggested) memory.count(true);}
            if(names && !scheme) rememberName(lex,code,picked.text);
            else if(!picked.corrected && !code.empty() && code.size()<=2 && !(flags&Modes::NoShortcuts) &&
                    vocabulary::han(picked.text) && picked.text.size()<=6 && (!picked.suggested || picked.text.size()==1)) {
                // Single-letter choices are scoped to their actual layout and code.
                // A local exception should not demote a well-established global key.
                bool established=false;
                if(prior) memory.visit(scheme,code,[&](const Personal::Rule& rule) {
                    auto age=brainDay()-rule.day;
                    if(rule.kind==Personal::Short && age<180 && (rule.count>>(age/30))>=3 &&
                       rule.text()!=picked.text) established=true;
                });
                if(!established) {
                    if(manual && first.text!=picked.text) memory.rejected(scheme,code,first.text,replaced);
                    memory.set(scheme,code,picked.text,Personal::Short,replaced?7u:manual?3u:1u);
                }
            }
            if(english && !scheme && !(flags&Modes::NoEnglish))
                for(auto i=englishIndex.first(code);i;i=englishIndex.next[i]) {
                    const auto& item=terms[i-1];
                    if(item.word!=picked.text || !item.code.starts_with(code)) continue;
                    memory.set(0,code,item.word,Personal::English,manual?3u:1u);
                    if(code.size()>3 && std::all_of(item.word.begin(),item.word.end(),[](wchar_t c){return c<128;}))
                        memory.set(0,code.substr(0,3),item.word,Personal::English,1);
                    break;
                }
            if(neural(flags) && projected_ && !code.empty() && !first.transient && picked.used==first.used) {
                unsigned day=brainDay();
                float delta=relevance(scheme,picked.text,day,true)-relevance(scheme,first.text,day,true);
                float rate=manual ? (replaced?1.f:.7f)*bz_sigmoid(-delta) : .045f;
                memory.train(wordKey(scheme,picked.text),state_,rate);
                if(manual && picked.text!=first.text) memory.train(wordKey(scheme,first.text),state_,-rate);
            }
        }
        // An unconfirmed automatic repair can be used as live context, but
        // must not create a learned phrase with a hole where that word was.
        confirmed_=training && !scheme && !(flags&Modes::NoContext) && !picked.corrected &&
                   vocabulary::han(picked.text) ? std::min(32u,confirmed_+unsigned(picked.text.size())):0;
        position_+=unsigned(picked.text.size());
        if(training && !scheme && !(flags&Modes::NoContext)) {
            link(lex,picked,flags);
            if(neural(flags)) mention(lex,picked);
        }
        else {blocked_=true;pieces_.reset();}
        names=false;
        if(!(flags&Modes::NoContext)) {
            if(!scheme && forecasting(flags) && lex.forecastModel()) {
                if((!picked.corrected || manual) && vocabulary::han(picked.text))
                    turns_.append(picked.text);
                else turns_.pause(false);
                project(lex);
            }
            if(neural(flags)) feed(picked.text);
            if(topical(flags)) dialogue_.trace.append(picked.text);
            sentence_+=picked.text;
            if(sentence_.size()>topics::maxUnits) sentence_.erase(0,sentence_.size()-topics::maxUnits);
        }
    }
    bool afterLatin() const {return !sentence_.empty() && sentence_.back()<128;}
    bool hasSentence() const {return !sentence_.empty();}
    topics::Hit augment(unsigned flags,Code raw,Choices& pool,const Preferences& prefs,
                        const Habits& habits,Text previous) {
        if(names) return {};
        return topics::augment(raw,projected_ && topical(flags)?&dialogue_.trace:nullptr,flags,pool,prefs,habits,previous);
    }
    void rank(const Lexicon& lex,unsigned flags,unsigned scheme,Code raw,Choices& pool,topics::Hit topic={},
              const Preferences* prefs=nullptr,const Habits* habits=nullptr,Text previous={},
              const AdaptiveRanker* adaptive=nullptr) {
        if(expire()) topic={};
        const bool personal=enabled(flags) && memory;
        const bool network=neural(flags) && projected_;
        const bool privacy=(flags&Modes::NoLearning)!=0;
        const bool typed=!raw.empty();
        const unsigned today=memory && !privacy ? brainDay() : 0;
        const unsigned length=unsigned(raw.size());
        const bool explicitName=names && !scheme && typed;
        struct Offer {std::wstring word;float score{};};
        Offer best;
        std::array<Offer,3> replies;
        std::wstring pinned,preferred;
        std::vector<std::wstring> hidden,lower;
        unsigned frequency=0;
        auto find=[&](Text w){return std::find_if(pool.begin(),pool.end(),[&](const Candidate& c){return c.text==w;});};
        auto contextSupport=[&](Text word) {
            const float related=std::clamp((predictions_.affinity(word)-38.f)/100.f,0.f,1.f);
            return meaning_.score(word)+.24f*related+relations_.score(word);
        };
        auto offer=[&](Text word,float value,Text leading={}) {
            if(word.empty() || (!pool.empty() && pool.front().text==word && !explicitName)) return;
            if(std::find(hidden.begin(),hidden.end(),word)!=hidden.end() ||
               std::find(lower.begin(),lower.end(),word)!=lower.end()) return;
            if(network) value+=relevance(scheme,leading.empty()?word:leading,today,personal)*.55f;
            if(value>best.score) best={std::wstring(word),value};
            if(!typed && (flags&Modes::Continuous) && value>=5.f) {
                Offer incoming{std::wstring(word),value};
                for(auto& item:replies) {
                    if(!item.word.empty() && (item.word.starts_with(incoming.word) ||
                                             incoming.word.starts_with(item.word))) {
                        if(incoming.score>item.score) item=std::move(incoming);
                        break;
                    }
                    if(incoming.score>item.score) std::swap(item,incoming);
                    if(!incoming.score) break;
                }
            }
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
        // A repeated exact choice for this same prompt is more specific
        // than a global short code. Keep manual rules and typing boundaries.
        if(personal && typed && !scheme && !explicitName && pinned.empty() &&
           (length>2 || !(flags&Modes::NoShortcuts)) && !pool.empty() && !pool[0].transient) {
            auto local=preference::favorite(memory,lex,choiceContext(flags),raw);
            // A learned short prompt can also end a longer utterance.
            if(local.text.empty() && length==1 && !(flags&Modes::NoContext) && confirmed().size()>2) {
                const auto suffix=confirmed().substr(confirmed().size()-2);
                local=preference::favorite(memory,lex,preference::token(suffix),raw);
            }
            if(!local.text.empty() && (local.full || !(flags&Modes::NoShortcuts)) &&
               std::find(lower.begin(),lower.end(),local.text)==lower.end() &&
               std::find(hidden.begin(),hidden.end(),local.text)==hidden.end()) {
                auto it=find(local.text);
                // A short-code beam can prune the confirmed word. Restore
                // only a verified single record, never an inferred phrase.
                if(it==pool.end() && local.record) {
                    pool.push_back({local.text,length,16.f,local.record});
                    it=std::prev(pool.end());
                    it->exact=local.full;
                }
                if(it!=pool.end() && it->used==length && !it->corrected && !it->transient) {
                    if(!pool[0].exact || it->exact) preferred=std::move(local.text);
                    else if(length>=2) offer(local.text,15.f);
                }
            }
        }
        // Spelling protection and sense selection are independent. Only
        // compare exact, equal-length dictionary readings. Preserve manual
        // preferences and leave short codes to the usual recommender.
        if(typed && !scheme && !explicitName && prefs && habits && forecasting(flags) &&
           turns_.count &&
           pool.size()>1 && pool[0].exact && !pool[0].corrected && pool[0].used==length &&
           pool[0].text.size()>=2 && pool[0].text.size()<=6 && pinned.empty() && preferred.empty()) {
            const auto learned=prefs->forReading(*habits,raw,previous);
            const auto units=pool[0].text.size();
            const auto last=pool.begin()+std::min<size_t>(pool.size(),32);
            const auto competes=[&](const Candidate& c) {
                return c.exact && !c.corrected && !c.transient && c.used==length && c.text.size()==units &&
                       std::find(lower.begin(),lower.end(),c.text)==lower.end();
            };
            const auto conditional=std::any_of(pool.begin()+1,last,competes)?lex.conditionalModel():nullptr;
            const sparse::Decision active(conditional,raw,unsigned(units),turns_);
            listener::Senses readings;
            if(conditional && !(flags&Modes::Cautious)) readings.compare(lex,turns_,raw,pool);
            auto confidence=[&](Text term) {
                const float previousScore=contextSupport(term);
                const float local=active.score(term);
                return std::max(previousScore,local)+.25f*std::min(previousScore,local);
            };
            float base=std::max(confidence(pool[0].text),readings.suffixScore(0)),high=base,second=0;
            size_t winner=0;
            for(size_t i=1;i<std::min<size_t>(pool.size(),32);++i) {
                const auto& choice=pool[i];
                if(!competes(choice)) continue;
                float score=confidence(choice.text);
                float learnedSense=std::max(readings.evidence(unsigned(i)).confidence(),readings.suffixScore(unsigned(i)));
                score=std::max(score,learnedSense)+.20f*std::min(score,learnedSense);
                if(score>high) {second=high;high=score;winner=i;}
                else second=std::max(second,score);
            }
            if(winner && high>.20f && high-base>.06f) {
                // A strong current topic from the shorter classifier can
                // invalidate a plausible but stale association.
                const auto local=topics::lookup(raw,&dialogue_.trace);
                const bool recent=local && local.kind==phonetic::Full &&
                                  local.affinity>=4.2f && local.word()==pool[0].text;
                // The two-character history can disagree with a deliberate
                // choice in a longer matching context. Reuse the decoder's
                // effective preference, including its negative evidence.
                const auto day=adaptive?Habits::today():0;
                auto preference=[&](const Candidate& c) {
                    const auto base=learned(c.text);
                    return adaptive && !privacy && !(flags&Modes::NoAdaptive)?
                        adaptive->score(lex,scheme,previous,raw,c,day,base):base;
                };
                bool protect=recent || preference(pool[0])>preference(pool[winner])+.15f;
                bool confident=high>=.34f && high-second>=.085f;
                const auto contrast=readings.evidence(unsigned(winner));
                if(contrast.lead<0 && active.score(pool[winner].text)<.20f && high<.5f &&
                   meaning_.score(pool[winner].text)<.28f) confident=false;
                const size_t slot=(flags&Modes::Cautious)?2u:(protect || !confident)?1u:0u;
                // This is an ordinary, verified dictionary entry. Routing
                // it through offer() would suppress learning a manual pick.
                if(winner>slot) std::rotate(pool.begin()+slot,pool.begin()+winner,pool.begin()+winner+1);
            }
        }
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
        const bool recallPieces=!scheme && typed && personal && length>=2 &&
                                !(flags&(Modes::NoShortcuts|Modes::NoContext));
        if(recallPieces && !(flags&Modes::NoNames)) {
            auto name=preference::Pieces::recall(memory,lex,raw,true);
            if(!name.empty()) offer(name,17.f);
        }
        if(!scheme && typed && (explicitName || !(flags&Modes::NoNames))) {
            if(explicitName) {
                auto candidates=vocabulary::names(lex,raw,true);
                for(auto it=candidates.rbegin();it!=candidates.rend();++it) insert(it->word,0,true);
                if(best.score>=15) insert(best.word,0,true);
                else if(personal && !privacy && !(flags&(Modes::NoNames|Modes::NoTypos|Modes::NoCorrection)) &&
                        raw.size()>=5 && raw.size()<=21 && raw.find('\'')==Code::npos &&
                        (candidates.empty() || candidates.front().shortened || candidates.front().score<2.f)) {
                    vocabulary::naming::Repair repair;
                    memory.list([&](const Personal::Rule& rule) {
                        if(!rule.scheme && rule.kind==Personal::Name)
                            repair.consider(lex,raw,rule.key(),rule.text());
                    });
                    if(!repair.ambiguous && !repair.word.empty() && find(repair.word)==pool.end()) {
                        insert(repair.word,0,true);
                        if(!pool.empty() && pool.front().text==repair.word) {
                            auto path=std::make_shared<WordPath>();
                            path->display=std::move(repair.display);
                            pool.front().path=std::move(path);
                            pool.front().corrected=true;
                        }
                    }
                }
                return;
            }
            auto recallName=[&](Code code) {
                std::wstring word;
                if(!privacy)memory.visit(0,code,[&](const Personal::Rule& rule){
                    if(rule.kind==Personal::Name && vocabulary::han(rule.text()))word=rule.text();
                });
                if(word.empty() && recallPieces) word=preference::Pieces::recall(memory,lex,code,true);
                return word;
            };
            const auto context=(flags&Modes::NoContext)?Text{}:Text(sentence_);
            auto name=vocabulary::naming::suggest(lex,raw,context,pool,!(flags&Modes::NoLongSentences),recallName);
            // A generated name is an alternative. Even in eager mode leave
            // enough headroom for the maximum neural relevance bonus.
            if(!name.word.empty())offer(name.word,(flags&Modes::Eager)?6.5f:11.f);
            if(!name.other.empty() && best.score<15 && find(name.other)==pool.end())
                insert(name.other,3,true);
        }
        if(typed && !scheme && !(flags&Modes::NoEnglish) && (raw.size()>=3 || raw=="qq")) {
            const bool empty=pool.empty();
            unsigned added=0;
            for(auto i=englishIndex.first(raw);i;i=englishIndex.next[i]) {
                const auto& e=terms[i-1];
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
        // A second-stage suggestion must not push a strong, compatible
        // continuation off the first page as the user types the next key.
        if(typed && !scheme && !explicitName && !(flags&(Modes::NoContext|Modes::NoLongSentences))) {
            auto term=sentence::complete(sentence_,raw);
            if(!term.empty() && find(term)!=pool.end()) offer(term,12.f);
        }
        if(topic && topical(flags)) offer(topic.word(),4.f+topic.affinity*.65f+
                                         (topic.kind==phonetic::Mixed?2.f:0.f));
        // Recall a confirmed cross-sentence prefix only after repetition.
        auto recall=[&](unsigned key,float base,unsigned minimum=2) {
            memory.recall(key,lex.size(),[&](const Personal::Link& row,unsigned n) {
                if(n<minimum) return;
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
                if(word.size()<=16 && phonetic::match(raw,full))
                    offer(word,base+std::min(5u,n)+word.size()*.18f,lex.recover(row.records[0]));
            });
        };
        if(!scheme && personal && typed && !(flags&(Modes::NoShortcuts|Modes::NoContext)) && length>=2) {
            auto phraseHit=preference::Pieces::recall(memory,lex,raw,false);
            if(!phraseHit.empty()) offer(phraseHit,16.f);
            if(length<=16) recall(phrase(raw),11);
            auto key=phonetic::bucket(raw);
            if(key>=phonetic::shortBuckets && key<phonetic::buckets) recall(mixedKey(key),11);
        }
        if(!scheme && personal && typed && !(flags&Modes::NoContext) && !sentence_.empty())
            recall(within(sentence_),12);
        if(!scheme && dialogue(flags) && sentence_.empty())
            dialogue_.suggest(raw,personal,topical(flags),recall,offer);
        if(!scheme && !explicitName && forecasting(flags) && (typed || (flags&Modes::Continuous)))
            predictions_.suggest(raw,offer);
        // The recurrent model can nominate a normal conversion independently
        // of the phrase index. Limit scoring work and require a clear margin.
        if(typed && network && pool.size()>=2 && pool.front().used==length && !pool.front().transient) {
            const Text first=pool[0].text;
            const float baseline=relevance(scheme,first,today,personal);
            // Only advance as far as the first differing character. Candidate
            // siblings share these states, which never enter committed history.
            constexpr size_t depth=6;
            float preview[depth][BZ_D],reference[depth];
            size_t computed=0;
            for(size_t i=1;i<std::min<size_t>(12,pool.size());++i) {
                const auto& c=pool[i];
                if(c.used!=length || c.transient || c.corrected || c.score<pool.front().score-9.f) continue;
                auto gain=relevance(scheme,c.text,today,personal)-baseline;
                size_t same=0,limit=std::min(first.size(),c.text.size());
                while(same<limit && same<=depth && first[same]==c.text[same]) ++same;
                if(same && same<=depth && same<limit && vocabulary::han(first) && vocabulary::han(c.text)) {
                    while(computed<same) {
                        auto row=preview[computed];
                        std::copy_n(computed?preview[computed-1]:state_,BZ_D,row);
                        language::advance(row,first[computed]);
                        reference[computed]=bz_project(row,language::targets[bz_symbol(first[computed+1])]);
                        ++computed;
                    }
                    float alt=bz_project(preview[same-1],language::targets[bz_symbol(c.text[same])]);
                    gain+=std::clamp((alt-reference[same-1])*.26f,-2.f,2.f);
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
        // Keep ordinary shortcuts and manual selections ahead of a weak
        // context match. A newly retrieved term always has a dictionary ID
        // and consumes the original spelling without any edit.
        if(!scheme && typed && !explicitName && length<=6 && !pool.empty() &&
           pinned.empty() && preferred.empty() && prefs && habits && forecasting(flags) &&
           !(flags&(Modes::Cautious|Modes::NoShortcuts)) && turns_.count &&
           pool[0].used==length && pool[0].record && !pool[0].exact && !pool[0].suggested &&
           !pool[0].corrected && !pool[0].transient && pool[0].text.size()==length) {
            auto allowed=[&](Text word) {
                return std::find(hidden.begin(),hidden.end(),word)==hidden.end() &&
                       std::find(lower.begin(),lower.end(),word)==lower.end();
            };
            lexlinks::Context links;
            if(length>=2) links.read(lex.lexlinksModel(),turns_);
            auto support=[&](Text word) {
                const float general=contextSupport(word);
                const float specific=links.match(word);
                return std::max(general,specific)+.18f*std::min(general,specific);
            };
            listener::InitialChoice alternative;
            auto scene=[&](Text word) {
                return std::max(meaning_.score(word),std::min(1.12f,2.f*links.match(word)));
            };
            auto match=listener::initials(lex,turns_,raw,pool[0].text,allowed,support,scene,
                                          alternative,best.score<12?Text(sentence_):Text{});
            auto place=[&](const listener::InitialChoice& choice,size_t slot) {
                auto it=find(choice.word);
                if(it==pool.end()) {
                    Candidate c{std::wstring(choice.word),length,pool[0].score,choice.record};
                    pool.insert(pool.begin()+std::min(slot,pool.size()),std::move(c));
                } else if(it->used==length && !it->corrected && !it->transient &&
                          size_t(it-pool.begin())>slot) {
                    std::rotate(pool.begin()+slot,it,it+1);
                }
            };
            if(match) {
                const auto learned=prefs->forReading(*habits,raw,previous);
                // A longer predicted reply owns a dedicated suggestion
                // slot. Do not turn an initial-key hint into an automatic
                // first choice ahead of an explicitly offered response.
                const bool protect=best.score>=15.f || (best.word.size()>length && sentence_.empty()) ||
                    learned(pool[0].text)>learned(match.word)+.15f ||
                    (topic && topic.word()==pool[0].text && topic.affinity>=4.2f);
                place(match,match.strong() && !protect?0:best.word.empty()?1:2);
            }
            if(alternative.record && alternative.word!=pool.front().text &&
               (length<=2 || !match || best.word.empty()))
                place(alternative,(length==1 || match || !best.word.empty())?2u:1u);
            // A multiword abbreviation can begin with a close associate
            // of a prior word even if the whole phrase lacks its own record.
            // Keep the existing complete composition and its actual key path.
            if(length>=4 && links.active() && best.word.empty() &&
               raw.find_first_not_of("abcdefghjklmnopqrstwxyz")==raw.npos) {
                size_t pos=0;
                float strongest=.30f;
                for(size_t i=0;i<std::min<size_t>(pool.size(),12);++i) {
                    const auto& x=pool[i];
                    if(x.text.size()!=length || x.used!=length || x.corrected || x.suggested ||
                       x.transient || !allowed(x.text) || !(x.path || x.record)) continue;
                    const auto value=links.match(Text(x.text).substr(0,2));
                    if(value>strongest) {strongest=value;pos=i;}
                }
                constexpr size_t dest=1;
                if(pos>dest) std::rotate(pool.begin()+dest,pool.begin()+pos,pool.begin()+pos+1);
            }
        }
        // A sentence-end popup is opt-in and click-only. Show a small set
        // of distinct responses instead of variants of the same prefix.
        if(!typed && (flags&Modes::Continuous)) for(const auto& reply:replies) {
            if(pool.size()>=3) break;
            if(reply.word.empty() || std::any_of(pool.begin(),pool.end(),[&](const Candidate& c) {
                return reply.word.starts_with(c.text) || c.text.starts_with(reply.word);
            })) continue;
            insert(reply.word,unsigned(pool.size()),true);
        }
    }
};
}
