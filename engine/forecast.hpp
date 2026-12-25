#pragma once
#include "forecast_table.hpp"
#include "phonetic.hpp"
#include <memory>
#include <vector>

namespace baizhi::forecast {
// Only codes for accepted Han characters and clause/turn boundaries. No
// keystrokes, host selections, candidate previews or user-file references.
// Codes are internal features, NOT encryption. Treat them as private state.
struct Trace {
    struct Mark {uint32_t feature;uint16_t clause,turn;};
    std::array<Mark,capacity> marks{};
    unsigned count{},begin{};
    uint16_t clause{},turn{};
    const Mark& at(unsigned i) const {return marks[(begin+i)%capacity];}
    void pause(bool sentence) {
        if(!count) return;
        const auto& tail=at(count-1);
        if(tail.clause==clause) ++clause;
        if(sentence && tail.turn==turn) ++turn;
    }
    void append(Text text) {
        for(auto c:text) {
            if(c<0x3400 || c>0x9fff) {pause(false);continue;}
            auto i=(begin+count)%capacity;
            if(count==capacity) begin=(begin+1)%capacity;
            else ++count;
            marks[i]={symbol(c),clause,turn};
        }
    }
};

struct Suggestion {
    Id id{};
    float value{};
    phonetic::Match kind=phonetic::None;
    bool repeated{};
    explicit operator bool() const {return id!=0;}
};

// Rebuild at most once per commit. The beam and the UI only ever read it.
// Lookup is constant time; prefix checks are limited to the strongest terms.
class Projection {
    struct Hit {
        Id id{};
        float strongest{},sum{},recent{},confirmed{};
        unsigned occurrences{};
        float value() const {
            return std::max(recent,strongest+std::min(36.f,(sum-strongest)*.28f))+
                   std::min(22.f,std::min(strongest,recent)*.35f);
        }
        // A later, complete spelling (including a full set of initials)
        // can reactivate an older topic. Prefixes cannot do this.
        float matching() const {return std::max(value(),confirmed);}
    };
    struct Data {
        std::array<Id,vocabularySize> slot{};
        std::vector<Hit> hits;
        std::vector<Id> top,matching;
        void reset() {
            for(auto& h:hits) slot[h.id]=0;
            hits.clear();top.clear();matching.clear();
        }
        Hit& get(Id id) {
            if(!slot[id]) {
                hits.push_back(Hit{id});
                slot[id]=Id(hits.size());
            }
            return hits[slot[id]-1];
        }
        const Hit& read(Id id) const {return hits[slot[id]-1];}
    };
    std::unique_ptr<Data> data_;
    const Table* model_{};
public:
    void clear() {model_=nullptr;data_.reset();}
    bool active() const {return model_ && data_ && !data_->matching.empty();}
    void reweight(const Trace& trace) {project(model_,trace);}
    void project(const Table* table,const Trace& trace) {
        if(!table || trace.count<2) {clear();return;}
        if(!data_) data_=std::make_unique<Data>();
        model_=table;
        data_->reset();
        // Move backwards so an older mention cannot suppress more recent
        // evidence. Separate word formation at commas and sentence marks.
        for(unsigned i=trace.count-1;i-->0;) {
            const auto& left=trace.at(i);
            auto key=extend(seed,left.feature);
            for(unsigned end=i+1;end<trace.count && end<i+width;++end) {
                const auto& right=trace.at(end);
                if(right.clause!=left.clause) break;
                key=extend(key,right.feature);
                auto id=table->find(key);
                if(!id) continue;
                auto& term=table->terms[id];
                if(term.size!=end+1-i) continue;
                const unsigned age=trace.count-1-end;
                const unsigned distance=uint16_t(trace.turn-right.turn);
                const bool clause=trace.clause!=right.clause;
                // A repeated term is useful for a typed abbreviation, but
                // should not start a conversation or echo the latest commit.
                const float importance=term.salience/255.f;
                auto& origin=data_->get(id);
                const unsigned repeats=origin.occurrences++;
                if(age>=2 || clause) {
                    const float recency=.55f+.45f/(1.f+age/115.f+distance*.19f);
                    const auto echo=importance*recency*(112.f+20.f*std::min(repeats,2u));
                    origin.recent=std::max(origin.recent,echo*(distance>1?.6f:1.f));
                    origin.confirmed=std::max(origin.confirmed,echo);
                }
                if(repeats>=2) continue;
                // A word several turns back can be retrieved by typing its
                // initials. Its indirect neighbours have much less evidence.
                const float weight=(.22f+.78f*importance)*(repeats?.45f:1.f);
                const float adjacent=weight*14.f/(14.f+age)*(distance?.37f:clause?.8f:1.f);
                const float across=weight*150.f/(150.f+age)*
                    (distance?1.f/(1.f+.32f*(distance-1)):clause?.73f:.5f);
                for(unsigned j=0;j<std::min<unsigned>(term.count(),fanout);++j) {
                    auto& edge=table->links[id][j];
                    if(!edge.target || edge.target>table->info.terms || edge.target>=vocabularySize) continue;
                    const float evidence=std::max(edge.nearScore*adjacent,edge.turnScore*across);
                    if(evidence<5.f) continue;
                    const float score=evidence*(distance>1?.22f:1.f);
                    auto& hit=data_->get(edge.target);
                    hit.confirmed=std::max(hit.confirmed,evidence);
                    hit.strongest=std::max(hit.strongest,score);
                    hit.sum+=score;
                }
            }
        }
        auto shortlist=[&](std::vector<Id>& list,auto score) {
            for(auto& h:data_->hits) if(score(h)>=22.f) list.push_back(h.id);
            const auto keep=std::min<size_t>(list.size(),128);
            std::partial_sort(list.begin(),list.begin()+keep,list.end(),[&](Id a,Id b) {
                const float x=score(data_->read(a)),y=score(data_->read(b));
                return x!=y ? x>y:a<b;
            });
            list.resize(keep);
        };
        shortlist(data_->top,[](const Hit& h){return h.value();});
        shortlist(data_->matching,[](const Hit& h){return h.matching();});
    }
    float affinity(Text word) const {
        if(!active()) return 0;
        auto id=model_->lookup(word);
        return id && data_->slot[id]?data_->read(id).matching():0.f;
    }
    float boost(Text word) const {
        return std::clamp((affinity(word)-45.f)*.022f,0.f,1.8f);
    }
    // Never generate letters. Each proposal must match an actual syllable
    // path in the static dictionary. A prefix requires stronger evidence.
    template<class Visitor>
    void each(std::string_view raw,Visitor visit) const {
        if(!active() || raw.size()>letters || raw.size()==1) return;
        for(auto id:raw.empty()?data_->top:data_->matching) {
            const auto& hit=data_->read(id);
            const auto& row=model_->terms[id];
            if(row.size<2 || row.size>width || !row.length || row.length>letters) continue;
            if(!raw.empty() && row.reading[0]!=raw.front()) continue;
            auto kind=phonetic::match(raw,row.code());
            if(kind==phonetic::None) continue;
            const float value=kind==phonetic::Prefix ? hit.value():hit.matching();
            if(!visit(Suggestion{id,value,kind,hit.occurrences>0},row)) break;
        }
    }
    template<class Offer>
    void suggest(std::string_view raw,Offer offer) const {
        unsigned n=0;
        each(raw,[&](Suggestion item,const Term& term) {
            if(raw.empty()) {
                // Only the optional continuous mode requests untyped words.
                // No repetition and no arbitrary release of private text.
                if(term.reply() && !item.repeated && item.value>=38.f)
                    offer(term.text(),std::min(8.7f,4.f+.021f*item.value));
            } else {
                const bool prefix=item.kind==phonetic::Prefix;
                // One complete everyday syllable is a poor reason to evict
                // a homophone with a longer first syllable (jia / jian).
                if(prefix && term.code().substr(0,term.code().find('\'')).starts_with(raw)) return true;
                float threshold=prefix?(raw.size()<=2?68.f:51.f):37.f;
                if(item.value<threshold) return true;
                const float base=prefix?3.3f:item.kind==phonetic::Full?6.2f:5.6f;
                offer(term.text(),std::min(11.f,base+item.value*.039f));
            }
            return ++n<6;
        });
    }
};
} // namespace baizhi::forecast
