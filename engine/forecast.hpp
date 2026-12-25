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

// The public graph is shared. Per-session state contains only IDs, scores,
// and a two-letter index over the currently active terms.
class Projection {
    struct Hit {
        Id id{};
        uint16_t occurrences{},replyCues{};
        bool seenNow{},atEnd{};

        // The next-word distribution and the spelling-specific evidence
        // answer different questions. A word's high base rate can improve
        // retrieval but must not, by itself, defeat a typed homophone.
        float peak{},sum{},echo{},current{},currentSum{};
        float recent{},best{},accum{},confirmed{},explicitWord{};
        float prediction{},matching{},affinity{},bonus{},reply{};

        void finish(float salience,float fresh) {
            // The graph stores lift over a unigram prior. Restore a bounded
            // amount of that prior before comparing different target words.
            const float prior=1.f+2.f*(1.f-salience);
            const float support=(peak+.6f*std::min(sum-peak,5.f*peak))*prior;
            prediction=std::max(support,echo)+.28f*std::min(support,echo);

            const float cumulative=std::max(recent,best+std::min(36.f,(accum-best)*.28f))+
                                   std::min(22.f,std::min(best,recent)*.35f);
            const float specific=std::max(cumulative,confirmed);
            const float directional=.8f*prediction/(1.f+prediction/160.f);
            const float proposed=std::max(explicitWord,directional)+.18f*std::min(explicitWord,directional);
            // An old direct mention is still discoverable with its spelling.
            // An old indirect link needs support from the new subject.
            const float discount=seenNow || current ? 1.f : 1.f/(1.f+fresh);
            affinity=specific*discount;
            matching=std::max(proposed,.8f*affinity);
            if(!occurrences && !current) matching*=discount;

            // Only current evidence may strongly change beam pruning. With
            // no such evidence keep a small, bounded memory contribution.
            const float confidence=seenNow?1.f:std::min(1.f,.05f+current/32.f);
            const float weak=std::clamp((specific-45.f)*.0055f,0.f,.45f);
            const float evidence=specific+.15f*std::min(60.f,std::max(current,echo))+
                                 .15f*std::min(95.f,currentSum-current);
            const float strong=std::clamp((evidence-43.f)*.053f,0.f,4.5f);
            bonus=weak+confidence*(strong-weak);
        }
    };
    struct Route {Id word,previous;};
    struct Data {
        std::array<Id,vocabularySize> slot{};
        std::array<Id,phonetic::shortBuckets> heads{};
        std::vector<Hit> hits;
        std::vector<Id> top,replies;
        std::vector<Route> routes;
        void reset() {
            for(auto& h:hits) slot[h.id]=0;
            hits.clear();top.clear();replies.clear();routes.clear();heads.fill(0);
        }
        Hit& get(Id id) {
            if(!slot[id]) {
                hits.push_back(Hit{id});
                slot[id]=Id(hits.size());
            }
            return hits[slot[id]-1];
        }
        const Hit& read(Id id) const {return hits[slot[id]-1];}
        // A valid path starts either with the first syllable's first
        // two letters, or with the first two initials. The full matcher
        // still checks every syllable before a candidate can be offered.
        void index(Id id,std::string_view parts) {
            auto n=parts.find('\'');
            if(!n || n==parts.npos || n+1>=parts.size()) return;
            auto add=[&](char b) {
                const char a=parts.front();
                if(a<'a' || a>'z' || b<'a' || b>'z') return;
                auto& head=heads[phonetic::shortKey(a,b)];
                routes.push_back({id,head});
                head=Id(routes.size());
            };
            add(parts[n+1]);
            if(n>1 && parts[1]!=parts[n+1]) add(parts[1]);
        }
    };
    static_assert(2*(vocabularySize-1)<65536);
    std::unique_ptr<Data> data_;
    const Table* model_{};
public:
    void clear() {model_=nullptr;data_.reset();}
    bool active() const {return model_ && data_ && !data_->routes.empty();}
    void reweight(const Trace& trace) {project(model_,trace);}
    void project(const Table* table,const Trace& trace) {
        if(!table || trace.count<2) {clear();return;}
        if(!data_) data_=std::make_unique<Data>();
        model_=table;
        data_->reset();
        const unsigned latest=trace.at(trace.count-1).turn;
        float fresh=0,strongest=0;
        for(unsigned i=trace.count-1;i-->0;) {
            const auto& left=trace.at(i);
            auto key=extend(seed,left.feature);
            for(unsigned end=i+1;end<trace.count && end<i+width;++end) {
                const auto& right=trace.at(end);
                if(right.clause!=left.clause) break;
                key=extend(key,right.feature);
                auto id=table->find(key);
                if(!id) continue;
                const auto& term=table->terms[id];
                if(term.size!=end+1-i) continue;
                const unsigned age=trace.count-1-end;
                const unsigned distance=uint16_t(trace.turn-right.turn);
                const unsigned offset=uint16_t(latest-right.turn);
                const bool clause=trace.clause!=right.clause;
                const float salience=term.salience/255.f;
                const float weight=.3f+.7f*salience;
                auto& origin=data_->get(id);
                const unsigned repeats=origin.occurrences++;
                if(!offset && !repeats) {fresh+=salience;origin.seenNow=true;}
                // Process recent cues first. Their votes tell us which
                // older words are still relevant. A short or generic turn
                // carries more history than a new, self-contained topic.
                const float same=origin.seenNow?1.f:std::min(1.f,origin.current/48.f);
                const float bridge=std::max(.55f*same,.15f+.90f/(1.f+fresh));
                const float carry=offset?std::min(1.f,bridge)/(1.f+.65f*(offset-1)):1.f;
                const float decay=130.f/(130.f+age);
                if(age>=2 || clause) {
                    float echo=weight*(105.f+20.f*std::min(repeats,2u));
                    origin.echo=std::max(origin.echo,echo*decay*carry);
                    const float exact=(.55f+.45f/(1.f+age/115.f+distance*.19f));
                    const float exactEcho=salience*exact*(112.f+20.f*std::min(repeats,2u));
                    origin.explicitWord=std::max(origin.explicitWord,exactEcho);
                    origin.recent=std::max(origin.recent,exactEcho*(distance>1?.6f:1.f));
                    origin.confirmed=std::max(origin.confirmed,exactEcho);
                }
                if(repeats>=2) continue;
                const float strength=weight*decay*carry*(repeats?.45f:1.f);
                const float next=strength*(distance?1.f:clause?.73f:.5f);
                const float local=strength*(distance?.16f:(clause?.8f:1.f)*14.f/(14.f+age));
                // Preserve the narrower horizon for phonetic disambiguation.
                const float specific=(.22f+.78f*salience)*(repeats?.45f:1.f);
                const float adjacent=specific*14.f/(14.f+age)*(distance?.37f:clause?.8f:1.f);
                const float across=specific*150.f/(150.f+age)*
                    (distance?1.f/(1.f+.32f*(distance-1)):clause?.73f:.5f);
                for(unsigned j=0;j<std::min<unsigned>(term.count(),fanout);++j) {
                    const auto& edge=table->links[id][j];
                    if(!edge.target || edge.target>table->info.terms || edge.target>=vocabularySize) continue;
                    const float score=std::max(edge.nearScore*local,edge.turnScore*next);
                    const float vote=std::max(edge.nearScore*adjacent,edge.turnScore*across);
                    if(score<4.f && vote<5.f) continue;
                    auto& hit=data_->get(edge.target);
                    if(vote>=5.f) {
                        const float old=vote*(distance>1?.22f:1.f);
                        hit.best=std::max(hit.best,old);
                        hit.accum+=old;
                        hit.confirmed=std::max(hit.confirmed,vote);
                    }
                    if(score<4.f) continue;
                    hit.peak=std::max(hit.peak,score);
                    hit.sum+=score;
                    if(!offset) {
                        hit.current=std::max(hit.current,score);
                        hit.currentSum+=score;
                        // Relative reply confidence is a comparison among
                        // approved replies. A new spelling-only association
                        // must not silently move this display threshold.
                        if(distance==1 && edge.turnScore && !repeats && table->terms[edge.target].reply()) {
                            const float direct=edge.turnScore*next;
                            strongest=std::max(strongest,direct);
                            if(age<=16) hit.reply=std::max(hit.reply,direct);
                            ++hit.replyCues;
                            if(age<=2) hit.atEnd=true;
                        }
                    }
                }
            }
        }
        // Short replies are separately approved vocabulary. A direct
        // cue must be near the end of the last turn. Weaker cues must
        // agree, including one right at the end, and clearly beat the
        // alternative approved replies. History cannot open a popup.
        float leading=0,runnerUp=0;
        Id leader=0;
        for(auto& h:data_->hits) {
            const auto& term=table->terms[h.id];
            h.finish(term.salience/255.f,fresh);
            if(h.prediction>=22.f) data_->top.push_back(h.id);
            if(h.matching>=22.f) data_->index(h.id,term.code());
            if(h.occurrences || !term.reply()) continue;
            if(h.reply>=std::max(142.f,.70f*strongest)) data_->replies.push_back(h.id);
            if(h.currentSum>leading) {
                runnerUp=leading;leading=h.currentSum;leader=h.id;
            } else runnerUp=std::max(runnerUp,h.currentSum);
        }
        if(leader && data_->replies.empty() && leading>=4.f*runnerUp) {
            const auto& h=data_->read(leader);
            if(h.atEnd && h.replyCues>=8 && h.reply>=std::max(48.f,.5f*strongest))
                data_->replies.push_back(leader);
        }
        auto shortlist=[&](std::vector<Id>& ids,size_t n,auto score) {
            const auto keep=std::min(ids.size(),n);
            std::partial_sort(ids.begin(),ids.begin()+keep,ids.end(),[&](Id a,Id b) {
                const float x=score(data_->read(a)),y=score(data_->read(b));
                return x!=y?x>y:a<b;
            });
            ids.resize(keep);
        };
        shortlist(data_->top,128,[](const Hit& h){return h.prediction;});
        shortlist(data_->replies,3,[](const Hit& h){return h.reply;});
    }
    float affinity(Text word) const {
        if(!active()) return 0;
        auto id=model_->lookup(word);
        return id && data_->slot[id]?data_->read(id).affinity:0.f;
    }
    float boost(Text word) const {
        if(!active()) return 0;
        auto id=model_->lookup(word);
        return id && data_->slot[id]?data_->read(id).bonus:0.f;
    }
    template<class Visitor>
    void each(std::string_view raw,Visitor visit) const {
        if(!active() || raw.size()>letters || raw.size()==1) return;
        if(raw.empty()) {
            for(auto id:data_->top) {
                const auto& h=data_->read(id);
                if(!visit(Suggestion{id,h.prediction,phonetic::Prefix,h.occurrences>0},model_->terms[id])) break;
            }
            return;
        }
        // Retrieve after checking the actual keys. A useful word outside
        // the untyped top 128 can still be the best match for its initials.
        const unsigned second=raw[1]=='\''?2:1;
        if(second>=raw.size() || raw[0]<'a' || raw[0]>'z' || raw[second]<'a' || raw[second]>'z') return;
        std::array<Suggestion,32> best;
        unsigned count=0;
        for(auto link=data_->heads[phonetic::shortKey(raw[0],raw[second])];link;) {
            auto [id,next]=data_->routes[link-1];
            link=next;
            const auto& row=model_->terms[id];
            if(row.size<2 || row.size>width || !row.length || row.length>letters) continue;
            auto kind=phonetic::match(raw,row.code());
            if(kind==phonetic::None) continue;
            const auto& h=data_->read(id);
            const float value=kind==phonetic::Prefix?std::max(h.current,h.seenNow?h.echo:0.f):h.matching;
            if(value<22.f) continue;
            unsigned index=count;
            while(index && (best[index-1].value<value || (best[index-1].value==value && id<best[index-1].id))) {
                if(index<best.size()) best[index]=best[index-1];
                --index;
            }
            if(index<best.size()) best[index]={id,value,kind,h.occurrences>0};
            if(count<best.size()) ++count;
        }
        for(unsigned i=0;i<count;++i) if(!visit(best[i],model_->terms[best[i].id])) break;
    }
    template<class Offer>
    void suggest(std::string_view raw,Offer offer) const {
        if(raw.empty()) {
            if(active()) for(auto id:data_->replies) {
                offer(model_->terms[id].text(),std::min(8.7f,4.f+.021f*data_->read(id).reply));
            }
            return;
        }
        unsigned n=0;
        each(raw,[&](Suggestion item,const Term& term){
            const bool prefix=item.kind==phonetic::Prefix;
            if(prefix && term.code().substr(0,term.code().find('\'')).starts_with(raw)) return true;
            float threshold=prefix?(raw.size()<=2?68.f:51.f):37.f;
            if(item.value<threshold) return true;
            const float base=prefix?3.3f:item.kind==phonetic::Full?6.2f:5.6f;
            offer(term.text(),std::min(11.f,base+item.value*.039f));
            return ++n<6;
        });
    }
};
} // namespace baizhi::forecast
