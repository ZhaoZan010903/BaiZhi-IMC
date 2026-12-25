#pragma once
#include "lexicon.hpp"
#include "reading_context.hpp"
#include "repeat.hpp"

namespace baizhi::listener {
// A short, reliable suffix match is more informative than a word's
// overall frequency. The compact table contains only the changes from
// the shorter suffix. The stored IDs can score a real dictionary entry,
// never insert text or bypass the keyboard.
inline uint32_t continuationVote(const continuation::Table* model,const forecast::Trace& past,
                                 const phoneme::Model& reader,const Model& listener,
                                 std::string_view raw) {
    if(!model || !past.count || raw.empty() || raw.size()>2 ||
       raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz")!=raw.npos) return 0;
    unsigned suffix[3]{},value=0;
    for(unsigned i=0;i<3 && i<past.count;++i) {
        const auto& mark=past.at(past.count-1-i);
        if(mark.clause!=past.clause || mark.turn!=past.turn) break;
        suffix[i]=listener.lookup(reader,mark.feature);
        if(suffix[i]<5) break;
        auto code=continuation::route(suffix[0],raw[0]-'a'+1,raw.size()==2?raw[1]-'a'+1:0);
        auto v=model->find(code,continuation::tag(code,suffix[1],suffix[2]));
        if(v) value=v;
    }
    return value&((1u<<26)-1);
}

// Compare the same, fully typed pronunciation with and without committed
// history. Subtracting the generic preference is important: a common word
// should not become a topic recommendation merely because it is common.
class Senses {
    static constexpr unsigned limit=32,maxLength=6;
    struct Choice {
        uint16_t ids[maxLength]{};
        float plain{},contextual{};
        bool active=false;
    } items[limit];
    unsigned n{},used{};
    uint32_t suffix{};
    uint16_t keys[maxLength]{};
    bool match(const Lexicon& lex,const phoneme::Model& r,const Candidate& candidate,
               std::string_view raw,unsigned index) {
        if(!candidate.record || !candidate.exact || candidate.corrected || candidate.transient ||
           candidate.text.size()!=n || candidate.used!=raw.size()) return false;
        auto reading=lex.pronunciation(candidate.record,candidate.text);
        unsigned offset=0,letters=0,k=0;
        for(unsigned i=0;i<=reading.size();++i) {
            if(i!=reading.size() && reading[i]!=L'\'') {
                if(letters>=raw.size() || reading[i]!=raw[letters++]) return false;
                continue;
            }
            if(k>=n || letters<=offset) return false;
            auto phone=phoneme::code(r,raw.substr(offset,letters-offset));
            if(phone<32 || (index && keys[k]!=phone)) return false;
            if(!index) keys[k]=uint16_t(phone);
            unsigned id=r.id(candidate.text[k]);
            if(id<5 || std::find(r.indices+r.begin[phone],r.indices+r.begin[phone+1],id)==
                           r.indices+r.begin[phone+1]) return false;
            items[index].ids[k++]=uint16_t(id);
            offset=letters;
        }
        return letters==raw.size() && k==n;
    }
public:
    void compare(const Lexicon& lex,const forecast::Trace& trace,std::string_view raw,
                 const std::vector<Candidate>& pool) {
        const auto* r=lex.reader();
        const auto* m=lex.listenerModel();
        *this={};
        if(!r || !m || !trace.count || pool.size()<2 || raw.size()<3 ||
           raw.find('\'')!=raw.npos || (n=unsigned(pool.front().text.size()))<2 || n>maxLength)
            return;
        used=unsigned(std::min<size_t>(pool.size(),limit));
        unsigned count=0;
        for(unsigned i=0;i<used;++i) {
            items[i].active=match(lex,*r,pool[i],raw,i);
            if(!i && !items[i].active) return;
            count+=items[i].active;
        }
        if(count<2) return;
        if(n==2) {
            const char initials[]{r->label[keys[0]][0],r->label[keys[1]][0]};
            suffix=continuationVote(lex.continuations(),trace,*r,*m,std::string_view(initials,2));
        }
        // The attention model reads the keys and history, never the
        // proposed word. The recurrent model checks each proposed
        // character with the preceding characters in that reading.
        auto following=std::make_unique<phoneme::Following>(*r);
        if(!following->start(keys,n,*m,trace)) {used=0;return;}
        auto frame=std::make_unique<Frame>();
        for(bool withHistory:{false,true}) {
            if(!frame->predict(*m,*r,withHistory?&trace:nullptr,keys,n)) {
                used=0;
                return;
            }
            for(unsigned i=0;i<used;++i) if(items[i].active) {
                float s=0;
                for(unsigned j=0;j<n;++j) s+=frame->score(*m,j,items[i].ids[j]);
                const auto sequential=following->read(items[i].ids,withHistory);
                (withHistory?items[i].contextual:items[i].plain)=.65f*sequential+.35f*s;
            }
        }
    }
    // Shared evidence is available only to words which passed the exact
    // pronunciation and syllable-boundary checks above.
    float suffixScore(unsigned i) const {
        if(!suffix || i>=used || !items[i].active) return 0.f;
        const auto* ids=items[i].ids;
        return suffix==(uint32_t(ids[0])<<13|ids[1])?.56f:0.f;
    }
    struct Contrast {
        float lead{},gain{};
        explicit operator bool() const {return lead>0 && gain>0;}
        float confidence() const {
            // Require positive evidence on both axes. Weak, conflicting
            // or out-of-vocabulary results defer to the dictionary.
            if(!*this) return 0.f;
            return std::min(.60f,std::min(.15f*lead,.13f*gain));
        }
    };
    Contrast evidence(unsigned i) const {
        if(i>=used || !items[i].active || !items[0].active) return {};
        const float lead=items[i].contextual-items[0].contextual;
        const float gain=lead-(items[i].plain-items[0].plain);
        return std::isfinite(lead) && std::isfinite(gain)?Contrast{lead,gain}:Contrast{};
    }
};

// Short keys can point to several hundred dictionary entries. The usual
// decoder keeps the frequent words. Score a bounded set of extra records
// directly from the short-code index so the context can retrieve a word
// even after it has fallen out of the ordinary first page.
struct InitialChoice {
    std::wstring_view word;
    uint32_t record{};
    float score{-1.e20f},lift{},gap{},lead{};
    bool supported{},uncertainEnding{};
    bool strong() const {
        if(supported) return true;
        if(uncertainEnding) return false;
        if(word.size()==1) return lift>1.55f && gap>.85f && lead>1.65f;
        if(word.size()>=4) return lift>1.5f && gap>1.f && lead>1.65f;
        return lift>1.f && gap>.40f && lead>1.15f;
    }
    explicit operator bool() const {
        if(!record) return false;
        if(supported) return true;
        // A weak guess must not crowd out the ordinary phrase shortlist.
        if(word.size()>=4 && !strong()) return false;
        return lift>.45f && lead>.30f;
    }
};
template<class Eligible,class Support,class Topic>
inline InitialChoice initials(const Lexicon& lex,const forecast::Trace& past,std::string_view raw,
                              std::wstring_view anchor,Eligible eligible,Support support,Topic topic,
                              InitialChoice& alternative,std::wstring_view sentence={}) {
    alternative={};
    const auto* r=lex.reader();
    const auto* m=lex.listenerModel();
    const auto n=unsigned(raw.size());
    if(!r || !m || !past.count || !n || n>6 || anchor.size()!=n ||
       raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz")!=raw.npos ||
       raw.find_first_of("iuv")!=raw.npos || (n>1 && phoneme::code(*r,raw))) return {};
    if(n==1 && (raw.find_first_of("aeo")!=raw.npos ||
                past.at(past.count-1).clause!=past.clause)) return {};
    const uint32_t preferred=continuationVote(lex.continuations(),past,*r,*m,raw);
    InitialChoice recent;
    // One key can stand for a repeated predicate. Only a verified entry
    // from the short-code index can move. A conflicting suffix takes
    // precedence, and an uncertain repetition is a third-slot hint.
    if(n==1) {
        const int again=repetition::slot(sentence,raw,past);
        const auto repeat=again<0?0:sentence[sentence.size()-2];
        if(preferred || again>=0) {
            InitialChoice echo;
            unsigned examined=0;
            lex.visit(format::Short,raw,[&](Hit h) {
                if(++examined>192u) return false;
                if(h.count!=1 || h.text.size()!=1 || !h.record || h.ids[0]>=format::nSyl ||
                   lex.syllable(h.ids[0])[0]!=raw[0]) return true;
                const auto c=h.text[0];
                const auto id=r->id(c);
                const bool direct=id>=5 && preferred==(id<<13);
                if((direct || repeat==c) && eligible(h.text)) {
                    InitialChoice choice{h.text,h.record};
                    choice.supported=true;
                    if(direct) recent=choice;
                    if(repeat==c) echo=choice;
                }
                return !(recent.record && (again<0 || echo.record));
            });
            if(echo.record && again==0 && !recent.record) recent=echo;
            if(echo.record && echo.word!=anchor && echo.word!=recent.word) alternative=echo;
            if(recent.record) return recent.word==anchor?InitialChoice{}:recent;
        }
    }
    uint16_t keys[6];
    for(unsigned i=0;i<n;++i) keys[i]=uint16_t(5+raw[i]-'a');
    auto frame=std::make_unique<Frame>();
    if(!frame->predict(*m,*r,nullptr,keys,n)) return {};
    Row empty[6];
    for(unsigned i=0;i<n;++i) std::copy_n(frame->tmp[i],dims,empty[i]);
    if(!frame->predict(*m,*r,&past,keys,n)) return {};
    auto following=std::make_unique<phoneme::Following>(*r);
    if(!following->start(keys,n,*m,past)) return {};
    struct Entry {
        std::wstring_view word;
        uint16_t ids[6]{};
        uint32_t record{};
        float dictionary{},before{},after{},estimate{},support{};
    };
    // Older turns supply little sequential information. Give the pooled
    // history more influence after a sentence break.
    const bool remote=past.at(past.count-1).clause!=past.clause;
    const float parallel=remote?.62f:.35f,sequential=1.f-parallel;
    const float prior=remote?.48f:.30f;
    constexpr unsigned maximum=160;
    const unsigned keep=n<=2?12u:n==3?9u:6u;
    Entry candidates[13]{},reference;
    // For a short, explicit cue with little syntax, allow a topic hint
    // in slot two or three. A longer clause carries more word-order
    // evidence, so preserve the stricter neural shortlist in that case.
    const bool shortCue=n==2 && (past.count<=6 ||
        past.at(past.count-7).clause!=past.at(past.count-1).clause);
    InitialChoice related,runner;
    unsigned count=0,seen=0;
    lex.visit(format::Short,raw,[&](Hit h) {
        if(++seen>maximum) return false;
        if(h.count!=int(n) || h.text.size()!=n || !eligible(h.text)) return true;
        Entry item;
        item.word=h.text;
        item.record=h.record;
        item.dictionary=h.weight;
        for(unsigned j=0;j<n;++j) {
            const unsigned id=r->id(h.text[j]);
            if(id<5 || h.ids[j]>=format::nSyl || lex.syllable(h.ids[j])[0]!=raw[j]) return true;
            item.ids[j]=uint16_t(id);
            item.after+=frame->score(*m,j,id);
            item.before+=m->offset[id]+Frame::dot<dims>(empty[j],m->output[id]);
        }
        if(n==2 && preferred && preferred==(uint32_t(item.ids[0])<<13|item.ids[1])) {
            recent.word=h.text;
            recent.record=h.record;
            recent.supported=true;
        }
        // Use the same topic and relation scores as full homophones.
        // An isolated character is too short for reliable topic evidence.
        if(n>=2) item.support=std::clamp((support(item.word)-.12f)*4.5f,0.f,3.8f);
        item.estimate=sequential*following->first(item.ids[0])+parallel*item.after+
                      prior*item.dictionary+item.support;
        if(!std::isfinite(item.estimate) || !std::isfinite(item.before)) return true;
        if(h.text==anchor) {
            if(!reference.record || item.dictionary>reference.dictionary) reference=item;
            return true;
        }
        // A strong topic link can retrieve a less frequent word even if
        // a common rival fits the immediate text better.
        if(n>=2 && item.support>=1.65f) {
            float evidence=topic(h.text);
            float rank=evidence+.012f*item.estimate;
            if(evidence>.72f || (shortCue && evidence>.58f && item.support>=2.f)) {
                InitialChoice suggestion{h.text,h.record,rank,evidence};
                if(rank>related.score) {
                    if(h.text!=related.word) runner=related;
                    related=suggestion;
                } else if(shortCue && h.text!=related.word && rank>runner.score) runner=suggestion;
            }
        }
        if(count==keep && item.estimate<=candidates[count-1].estimate) return true;
        unsigned where=std::min(count,keep-1);
        while(where && candidates[where-1].estimate<item.estimate) {
            candidates[where]=candidates[where-1];
            --where;
        }
        candidates[where]=item;
        if(count<keep) ++count;
        return true;
    });
    if(!reference.record || !count) return {};
    candidates[count++]=reference;
    std::sort(candidates,candidates+count,[](const Entry& a,const Entry& b){return a.word<b.word;});
    InitialChoice first,second,baseline;
    for(unsigned i=0;i<count;++i) {
        const auto& item=candidates[i];
        const float now=sequential*following->read(item.ids,true)+parallel*item.after+item.support;
        const float priorScore=sequential*following->read(item.ids,false)+parallel*item.before;
        if(!std::isfinite(now) || !std::isfinite(priorScore)) return {};
        const float boost=now-priorScore;
        const float value=now+prior*item.dictionary;
        InitialChoice choice{item.word,item.record,value,boost};
        if(item.word==anchor) baseline=choice;
        if(value>first.score) {
            if(first.word!=item.word) second=first;
            first=choice;
        } else if(value>second.score && first.word!=item.word) second=choice;
    }
    if(!baseline.record || !first.record) return {};
    if(n>=2 && n<=3 && second.record && second.word!=anchor &&
       second.score>first.score-3.f && second.lift>baseline.lift+.55f)
        alternative=second;
    if(shortCue && first.word==related.word && runner.record && runner.lift>=related.lift-.08f &&
       (!alternative.record || runner.lift>topic(alternative.word)+.12f))
        alternative=runner;
    if(related.record && (related.word!=first.word || first.word==anchor)) {
        // When the two initials also start a very common unrelated phrase,
        // reserve a secondary suggestion for a verified topic match. Never
        // promote it ahead of the dictionary or a personal preference here.
        const bool distinct=shortCue && related.lift>topic(anchor)+.04f &&
            related.lift>topic(first.word)+.04f &&
            (!alternative.record || related.lift>topic(alternative.word)+.12f);
        if(distinct || related.lift>=.96f ||
           (!alternative.record && related.lift>.72f && related.lift>topic(anchor)+.2f))
            alternative=related;
    }
    if(recent.record) {
        if(first.word!=anchor && first.word!=recent.word && first.lift>baseline.lift+.45f &&
           !related.record) alternative=first;
        if(recent.word==anchor) return {};
        if(recent.word==alternative.word) alternative={};
        return recent;
    }
    if(first.word==anchor || (n>=3 && first.lift<=0.f)) return {};
    // When different leading characters share a common ending, that
    // ending can explain most of the model score. Require more evidence
    // to displace a dictionary term with a different ending.
    const bool repeatedEnd=n>=3 && second.record && first.word.substr(1)==second.word.substr(1) &&
                           first.word.substr(1)!=anchor.substr(1);
    first.gap=first.score-second.score;
    first.lead=first.score-baseline.score;
    first.lift-=baseline.lift;
    first.uncertainEnding=repeatedEnd && first.lift<=1.6f;
    return first;
}
} // namespace baizhi::listener
