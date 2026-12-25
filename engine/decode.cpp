#include "lexicon.hpp"
#include "context.hpp"
#include "correction_long.hpp"
#include "adaptive.hpp"
#include "sentence.hpp"
#include "rerank.hpp"
#include "phoneme_search.hpp"
#include <bit>

namespace baizhi {
using namespace format;
// Retain only complete internal lattice rows for this one composition.
// Any context, mode, or learning change drops the session-owned buffer.
struct DecodeCache {
    using Text=std::wstring_view;
    static constexpr unsigned width=12,span=7,finalWidth=24;
    struct Step {
        const Step* prev{};
        Text word;
        float score{};
        uint32_t id{},record{},hash=2166136261u;
        wchar_t penultimate{};
        uint8_t units{},abbreviated{},count{};
        bool connected{};
        std::array<uint8_t,span> ends{};
        uint8_t context{};
        distribution::Id term{};
    };
    struct Boundary {
        int weight,limit;
        char letter,first;
        uint8_t size;
        bool split,initial;
    } boundaries[maxComposition+1];
    std::unique_ptr<Step[]> cells;
    unsigned capacity{},length{};
    bool abbreviatedSentence{};
    std::unique_ptr<phoneme::HistoryCache> phonetics;
    void ensure(unsigned n) {
        if(capacity>=n) return;
        unsigned next=std::min(maxComposition,std::bit_ceil(n));
        auto newCells=std::make_unique<Step[]>(next*width+finalWidth);
        // Move a growing composition without dropping its stable prefix.
        for(unsigned i=1;i<length;++i) {
            for(unsigned k=0;k<boundaries[i].size;++k) {
                auto& old=cells[i*width+k];
                auto& copy=newCells[i*width+k];
                copy=old;
                copy.prev=newCells.get()+(old.prev-cells.get());
            }
        }
        cells=std::move(newCells);
        capacity=next;
    }
};
namespace {
constexpr float invalid = -10000;
struct Path { std::wstring text; float score = invalid; };
struct Code {
    char letters[maxComposition];
    std::string_view key;
    unsigned raw[maxComposition+1]{};
    bool split[maxComposition+1]{};
    bool initial[maxComposition]{};
    unsigned exact[maxComposition+1]{};
    int prefix[maxComposition+1]{};
    unsigned n{};
    Code(const Code&)=delete;
    Code& operator=(const Code&)=delete;
    Code(const Lexicon& lex, std::string_view input) {
        for (unsigned j = 0; j < input.size(); ++j) {
            if (input[j] == '\'') split[n] = true;
            else letters[n++]=input[j];
            raw[n] = j+1;
        }
        key={letters,n};
        for (unsigned i = 0; i < n; ++i) {
            unsigned limit = i+1;
            while (limit < n && !split[limit] && limit-i < 7) ++limit;
            prefix[i] = lex.prefixes(key.substr(i, limit-i), exact[i]);
            // A vowel can be a full syllable and an initial at once.
            // Doubled keys and consecutive vowels are more likely finals
            // or slips. Keep them with the normal spelling / repair paths.
            constexpr std::string_view vowels="aeo";
            initial[i]=vowels.find(key[i])!=vowels.npos && (!i || key[i-1]!=key[i]) &&
                       (i+1==n || vowels.find(key[i+1])==vowels.npos);
        }
    }
    bool allows(const Lexicon& lex, Hit h, unsigned start, unsigned end) const {
        unsigned p = start;
        for (int j=0; j<h.count; ++j) {
            auto len = std::strlen(lex.syllable(h.ids[j]));
            if (p + len > end || !(exact[p] & (1u << len))) return false;
            p += static_cast<unsigned>(len);
        }
        return p == end;
    }
};

// One token per syllable, with an optional incomplete spelling. Keep the
// search small on ambiguous streams like "xian" and long runs of initials.
// This beam is only for the dictionary's short index and its legacy
// twelve-syllable fallback. Longer compositions go to Lattice directly.
constexpr unsigned shortLimit=12;
constexpr unsigned finalWidth=DecodeCache::finalWidth;
struct Parse {
    uint8_t ends[shortLimit]{};
    uint8_t count{};
    float cost{};
};
// Each lexicon syllable is stored as eight bytes with a terminating zero.
// Prepare one mask per typed segment, reused across all candidate readings.
struct Reading {
    uint64_t part,prefix,full;
    void set(std::string_view s,bool exact) {
        static_assert(std::endian::native==std::endian::little);
        // The validated spelling trie limits segments to one through seven bytes.
        const auto bits=unsigned(8*s.size());
        part=0;
        std::memcpy(&part,s.data(),s.size());
        prefix=~uint64_t{}>>(64-bits);
        full=exact?~uint64_t{}>>(56-bits):prefix;
    }
    bool matches(const char* syllable,bool strict) const {
        uint64_t bytes;
        std::memcpy(&bytes,syllable,sizeof bytes);
        return (bytes&(strict?full:prefix))==part;
    }
};
bool fits(const Lexicon& lex,Hit h,const Reading* readings,int count,bool strict=true) {
    if(h.count!=count) return false;
    for(int i=0;i<count;++i) if(!readings[i].matches(lex.syllable(h.ids[i]),strict)) return false;
    return true;
}
struct Beam {
    Parse paths[6]{};
    unsigned n{};
    void offer(Parse p) {
        unsigned i=n;
        while (i && paths[i-1].cost > p.cost) --i;
        if (i >= std::size(paths)) return;
        if (n < std::size(paths)) ++n;
        for (unsigned j=n-1; j>i; --j) paths[j] = paths[j-1];
        paths[i] = p;
    }
};

// When a complete word cannot be found for the abbreviation, join shorter
// words. Only expand the cheapest spelling parse, up to twelve syllables.
void join_mixed(const Lexicon& lex, const Code& c, const Parse& p, const char* key,const Reading* match,
                std::vector<Candidate>& out) {
    Path suffix[shortLimit+1];
    suffix[p.count].score = 0;
    for (int i=p.count-1; i>=0; --i) {
        unsigned start = i ? p.ends[i-1] : 0;
        bool allFull = true;
        for (int j=i; j < p.count && j < i+7; ++j) {
            auto token = j ? p.ends[j-1] : 0;
            allFull &= (c.exact[token] & (1u << (p.ends[j]-token))) != 0;
            if (suffix[j+1].score == invalid || (i==0 && j+1==p.count)) continue;
            auto code = allFull ? c.key.substr(start,p.ends[j]-start)
                                : std::string_view(key+i,j-i+1);
            lex.visit(allFull ? Full : Short, code, [&](Hit h) {
                if (!fits(lex,h,match+i,j-i+1)) return true;
                auto score = suffix[j+1].score + h.weight - (h.count==1 ? 31.f : 26.3f);
                if (score > suffix[i].score) {
                    suffix[i].text = h.text;
                    suffix[i].text += suffix[j+1].text;
                    suffix[i].score = score;
                }
                return false;
            });
        }
    }
    if (suffix[0].score != invalid)
        out.push_back({suffix[0].text,c.raw[c.n],std::max(8.1f,suffix[0].score+23.f)});
}


// When only the last syllable is unfinished, the mixed decoder can supply
// a real dictionary word to the same sentence search used for full spelling.
// Copy positions only: the lattice's working rows may disappear on return.
struct PendingWord {
    std::wstring_view text;
    size_t index{};
    uint32_t record{};
    uint8_t begin{},count{};
    std::array<uint8_t,DecodeCache::span> ends{};
};

// A word lattice over raw letter positions. Each arc can contain whole
// syllables, initials, a digraph, or a final unfinished syllable. We pay
// spelling costs once per letter span, independently of dictionary splits.
// All back-pointers refer to earlier, already sealed rows.
class Lattice {
    using Text=std::wstring_view;
    using Usage=sequence::Usage;
    static constexpr unsigned width=DecodeCache::width,span=DecodeCache::span;
    using Step=DecodeCache::Step;
    struct Row {
        Step* steps{};
        unsigned size{},capacity=width;
        // A transition depends on the preceding word and at most two
        // final characters. Score an identical context just once, even
        // when its paths are separated by other hypotheses in the beam.
        void indexContexts() {
            for(unsigned i=0;i<size;++i) {
                auto& current=steps[i];
                unsigned j=0;
                while(j<i && (steps[j].id!=current.id || steps[j].penultimate!=current.penultimate ||
                               steps[j].word!=current.word)) ++j;
                current.context=uint8_t(j);
            }
        }
        void offer(const Step& item) {
            if(size==capacity && steps[capacity-1].score>=item.score) return;
            unsigned at=size;
            for(unsigned i=0;i<size;++i) if(steps[i].hash==item.hash) {
                if(steps[i].score>=item.score) return;
                at=i; break;
            }
            if(at==size) {
                if(size==capacity) --at;
                else ++size;
            }
            while(at && steps[at-1].score<item.score) {
                steps[at]=steps[at-1];
                --at;
            }
            steps[at]=item;
        }
    };
    struct Arc {
        char initials[span];
        Reading readings[span];
        std::array<uint8_t,span> ends{};
    };
    const Lexicon& lex;
    const Code& c;
    const Preferences& prefs;
    const Habits& habits;
    const sequence::Weights* model;
    const Usage* usage;
    const sequence::Spoken* speech;
    const sequence::Writing* expanded{};
    const distribution::Model* relations{};
    const size_t firstVowel=c.key.find_first_of("aeiouv");
    DecodeContext live;
    static constexpr int impossible=100000;
    int from[maxComposition+1],to[maxComposition+1];
    Row rows[maxComposition+1];
    // The visible endpoint has extra sentence-final evidence. In parallel
    // retain a normal row for the next keystroke, with that evidence omitted.
    Row interior;
    uint8_t visitsPerEnd[span*7+1];
    unsigned kept{};
    int slack=10;
    // Estimate the input style from a minimum-cost spelling alone. An
    // isolated typo often looks like several adjacent initials split by a
    // stray vowel. Require a real syllable between two abbreviated regions
    // unless initials already make up at least half the sentence.
    bool abbreviatedSentence(const uint8_t* parent) const {
        if(c.n<span) return false;
        unsigned units=0,shorts=0;
        bool anchor=false,separated=false;
        for(unsigned end=c.n;end;end=parent[end]) {
            const unsigned begin=parent[end],len=end-begin;
            if(c.exact[begin]&(1u<<len)) {
                if(shorts && len>1) anchor=true;
            } else {
                ++shorts;
                separated|=anchor;
            }
            ++units;
        }
        return units>=span && (separated || shorts*2>=units);
    }
    // Small integral costs make the forward/backward bound deterministic.
    // A full syllable can occasionally hide two initials (sh, zh, ch),
    // or a one-letter abbreviation followed by a vowel.
    static constexpr int splitOnset=4;
    int cost(unsigned i,unsigned len) const {
        if(c.exact[i]&(1u<<len)) return 2;
        if(len==1) {
            // "shou" can also mean s + hou. Keep both readings when a
            // complete retroflex onset coincides with two syllables.
            if(i+2<c.n && c.key[i+1]=='h' && c.exact[i+1] &&
               (c.key[i]=='s' || c.key[i]=='z' || c.key[i]=='c')) return splitOnset;
            return 8;
        }
        if(len==2 && c.key[i+1]=='h') return 12;
        return i+len==c.n ? 5:impossible;
    }
    float internal(Text word) const {
        float result=model ? model->inside(word)*(.34f/sequence::quant):0.f;
        if(usage) for(size_t i=1;i<word.size();++i) {
            result+=.075f*usage->evidence(Usage::gram(word[i-1],word[i]));
            if(i>1) result+=.12f*usage->evidence(Usage::gram(word[i-2],word[i-1],word[i]));
        }
        return result;
    }
    float bridge(const Step& left,Text word,uint32_t id) const {
        if(left.word.empty()) return 0;
        auto a=left.penultimate,b=left.word.back(),d=word[0],e=word.size()>1?word[1]:wchar_t{};
        float result=sentence::relation(left.word,word);
        if(model) {
            int learned=model->phrasing.lookup(sequence::pair(b,d));
            if(a) learned+=model->phrasing.lookup(sequence::triple(a,b,d));
            if(e) learned+=model->phrasing.lookup(sequence::triple(b,d,e));
            result+=learned*(1.15f/sequence::quant);
        }
        if(usage) {
            float pairing=usage->evidence(Usage::seam(left.id,id));
            if(pairing) {
                result+=1.85f+1.5f*pairing;
                if(left.word.size()>=2 && word.size()>=2) result+=.82f*pairing;
            }
            result+=.15f*usage->evidence(Usage::gram(b,d));
            if(a) result+=.25f*usage->evidence(Usage::gram(a,b,d));
            if(e) result+=.25f*usage->evidence(Usage::gram(b,d,e));
        }
        return result;
    }
    // Use the most likely left context as a cheap filter on the tail of
    // a short-code bucket. A zero log gain is the model's neutral point.
    // Once admitted, a word competes against every retained prefix.
    bool supported(const Step& left,Text word) const {
        const auto& lm=expanded->characters;
        const auto b=left.word.empty()?L'^':left.word.back();
        float gain=lm.next(left.penultimate,b,word.front());
        if(word.size()>1) gain+=lm.next(b,word.front(),word[1]);
        return gain>=0.f;
    }
    void extend(unsigned begin,unsigned end,const Arc& arc,unsigned count,unsigned shorts,int penalty) {
        const auto typed=c.key.substr(begin,end-begin);
        const auto lookup=shorts?std::string_view(arc.initials,count):typed;
        auto& src=rows[begin];
        auto& dst=rows[end];
        const bool keep=end==c.n && interior.steps;
        // Very short acronyms are dominated by common words. After enough
        // initials, let sentence likelihood disambiguate longer runs. Use
        // only letters through this row so a later vowel cannot change it.
        float fluency=speech && speech->writing && end<=firstVowel && end>8 ?
            .64f+.075f*std::min(4u,end-8):.64f;
        auto adjusted=speech?speech->at(end):sequence::Spoken{};
        if(expanded) {
            // Use the broad character model before pruning a prefix.
            // Keep a share of the conversational model at every position.
            adjusted.writing=expanded;
            adjusted.amount=.87f;
            fluency*=1.2f;
        }
        const auto* spoken=speech?&adjusted:nullptr;
        const unsigned head=shorts?(expanded?16u:20u):5u;
        const unsigned limit=shorts?(count>1?384u:96u):12u;
        // Preserve both readings of sh/zh/ch during spelling search. The
        // word scores must justify a split unless the user marked it.
        float splitCost=0;
        if(expanded && shorts) {
            unsigned start=begin;
            for(unsigned j=0;j<count;++j) {
                if(arc.ends[j]==start+1 && !c.split[start+1] && cost(start,1)==splitOnset) splitCost+=3.f;
                start=arc.ends[j];
            }
        }
        unsigned hits=0,visits=0;
        lex.visit(shorts?Short:Full,lookup,[&](Hit h) {
            if(++visits>(shorts?384u:32u)) return false;
            if(!fits(lex,h,arc.readings,count)) return true;
            const auto word=h.text;
            uint32_t id=Usage::token(word);
            float prior=usage?usage->evidence(id):0.f;
            ++hits;
            if(hits>head && !prior) {
                // Preserve personal choices even if they are uncommon in
                // the public text. Bound broad scoring to 96 matching hits.
                if(!expanded || !shorts || hits>96 ||
                   (!supported(src.steps[0],word) && prefs.bonus(typed,word)<3.f &&
                    habits.boost(typed,word,src.steps[0].word)<5.f)) return hits<limit;
            }
            float freq=h.weight;
            // Cap the rarity penalty for terms attested by the domain model.
            // Their general-purpose frequencies may predate the terminology.
            if(prior && count>1) freq=std::max(freq,17.6f);
            // Unrelated common words share initials. Lower the contribution
            // of isolated frequencies and short templates, leaving the
            // spelling constraints and personal evidence at full strength.
            float value=(freq-(count==1?31.4f:26.3f))*(expanded?.60f:1.f)
                        -penalty*1.08f-splitCost+internal(word)*(expanded?.80f:1.f);
            if(prior) value+=std::min(1.6f,.17f*prior+.32f);
            value+=live(word,!begin);
            if(spoken) value+=fluency*spoken->rest(word);
            float internalValue=value;
            if(expanded && shorts && count==1 && end==c.n && sentence::particle(word)) value+=2.f;
            if(end==c.n && (word==L"了" || (word==L"吧" && typed=="ba"))) value+=3.f;
            if(count>1) {
                auto learned=.65f*prefs.bonus(typed,word);
                value+=learned;
                internalValue+=learned;
            }
            // A word of at least two characters already contains the
            // complete history needed for the sentence-ending trigram.
            const bool final=spoken && end==c.n;
            const float ending=final && word.size()>1 ?
                fluency*.5f*spoken->next(word[word.size()-2],word.back(),L'$'):0.f;
            // Only the final row can be wider and it has no outgoing arcs.
            float cached[width],provisional[width];
            static_assert(sentence::limit>=maxComposition); // At least one key per syllable.
            for(unsigned k=0;k<src.size;++k) {
                auto& left=src.steps[k];
                wchar_t last=left.word.empty()?L'^':left.word.back();
                wchar_t penult=word.size()>1?word[word.size()-2]:last;
                if(left.context==k) {
                    float cachedTransition=bridge(left,word,id)*(expanded?.45f:1.f);
                    if(spoken) {
                        float probability=spoken->enter(left.penultimate,last,word);
                        // Domain words may be rare in ordinary conversation.
                        if(!expanded && prior && count>1) probability=std::max(probability,-3.f);
                        cachedTransition+=fluency*probability;
                    }
                    float learned=shorts && count>1?std::min(6.f,.55f*habits.boost(typed,word,left.word)):0.f;
                    if(keep) provisional[k]=cachedTransition+learned;
                    if(final) cachedTransition+=word.size()>1 ? ending :
                        fluency*.5f*spoken->next(last,word.back(),L'$');
                    cached[k]=cachedTransition+learned;
                }
                const float transition=cached[left.context],score=left.score+value+transition;
                const float regular=keep?left.score+internalValue+provisional[left.context]:0.f;
                const bool save=keep && (interior.size<width || interior.steps[width-1].score<regular);
                if(!save && dst.size==dst.capacity && dst.steps[dst.capacity-1].score>=score) continue;
                uint32_t hash=left.hash;
                for(auto ch:word) hash=(hash^uint32_t(ch))*16777619u;
                Step item{&left,word,score,id,h.record,hash,penult,uint8_t(left.units+count),
                          uint8_t(left.abbreviated+shorts),uint8_t(count),left.connected || (begin && transition>2.f),arc.ends};
                dst.offer(item);
                if(save) {
                    item.score=regular;
                    item.connected=left.connected || (begin && provisional[left.context]>2.f);
                    interior.offer(item);
                }
            }
            return hits<limit;
        });
    }
    distribution::Id term(Text word) const {
        return relations && !word.empty() && word.size()<=4 ?
            relations->find(forecast::token(word),unsigned(word.size())):0;
    }
    // Use one strongest word association within eight characters. Repeated
    // occurrences cannot inflate a candidate, and no prediction is committed.
    float association(const Step& step) const {
        if(!step.term) return 0;
        const auto& source=relations->terms[step.term];
        const auto total=relations->header.links;
        if(!source.degree || source.degree>72 || source.start>total ||
           source.degree>total-source.start) return 0;
        unsigned gap=0;
        float strongest=0;
        for(auto p=step.prev;p && gap<=8;p=p->prev) {
            gap+=unsigned(p->word.size());
            if(!p->term || p->term==step.term) continue;
            for(unsigned i=0;i<source.degree;++i) {
                const auto& edge=relations->links[source.start+i];
                if(edge.to!=p->term) continue;
                const float scale=step.word.size()==1 || p->word.size()==1?.65f:1.f;
                strongest=std::max(strongest,scale*edge.confidence);
                break;
            }
        }
        return strongest*(4.f/255.f);
    }
    // Once a row is complete, score only its survivors, before they become
    // parents of the next row. A six-character span needs at most five
    // characters from earlier words. Subtract their existing evidence so
    // different splits of the same prefix do not collect it twice.
    void refine(Row& row,const sequence::Extended* data) const {
        for(unsigned i=0;i<row.size;++i) {
            auto& step=row.steps[i];
            if(relations) step.term=term(step.word);
            if(step.units<4 || step.word.size()>span) continue;
            float evidence=association(step);
            if(data) {
                wchar_t buffer[5+span];
                unsigned start=5;
                for(auto p=step.prev;p && start;p=p->prev) {
                    const unsigned take=std::min(start,unsigned(p->word.size()));
                    start-=take;
                    if(take) std::copy_n(p->word.end()-take,take,buffer+start);
                }
                std::copy(step.word.begin(),step.word.end(),buffer+5);
                const Text before(buffer+start,5-start),after(buffer+start,5-start+step.word.size());
                evidence+=(expanded?.5f:.75f)*(ranking::phrases(*data,after)-ranking::phrases(*data,before));
            }
            if(evidence<=0.f) continue;
            step.score+=evidence;
            auto item=step;
            unsigned pos=i;
            while(pos && row.steps[pos-1].score<item.score) {
                row.steps[pos]=row.steps[pos-1];
                --pos;
            }
            row.steps[pos]=item;
        }
    }
    void walk(Arc& arc,unsigned begin,unsigned i,unsigned count,unsigned shorts,int penalty) {
        for(int len=c.prefix[i];len;--len) {
            unsigned end=i+len;
            int price=penalty+cost(i,len);
            if(from[begin]+price+to[end]>to[0]+slack || from[begin]+price>from[end]+slack) continue;
            // Budget competing segmentations at their own endpoint. A
            // future extension cannot then exhaust an earlier endpoint's
            // search budget and invalidate an otherwise reusable prefix.
            auto& seen=visitsPerEnd[end-begin];
            if(seen==5) continue;
            ++seen;
            bool full=c.exact[i]&(1u<<len);
            arc.readings[count].set(c.key.substr(i,len),full);
            arc.initials[count]=c.key[i];
            arc.ends[count]=uint8_t(end);
            if(end>kept) extend(begin,end,arc,count+1,shorts+!full,price);
            if(end<c.n && count+1<span) walk(arc,begin,end,count+1,shorts+!full,price);
            if(len==1 && full && c.initial[i]) {
                // Keep the literal vowel first. A longer reading must
                // justify the abbreviation via word and context evidence.
                // In a run of full spellings, splitting a valid two-key
                // syllable into two initials needs stronger evidence. Pure
                // initial streams can still use the same two letters freely.
                const unsigned prior=count>1?arc.ends[count-2]:begin;
                const bool split=count && prior+1==i && (c.exact[prior]&4u) &&
                                 rows[begin].steps[0].units<begin;
                const int alternative=price+(split?6:2);
                if(from[begin]+alternative+to[end]>to[0]+slack ||
                   from[begin]+alternative>from[end]+slack) continue;
                arc.readings[count].set(c.key.substr(i,1),false);
                if(end>kept) extend(begin,end,arc,count+1,shorts+1,alternative);
                if(end<c.n && count+1<span) walk(arc,begin,end,count+1,shorts+1,alternative);
            }
        }
    }
    Candidate materialize(const Step& last,float score) const {
        const Step* chain[sentence::limit];
        unsigned n=0;
        for(auto p=&last;p->prev;p=p->prev) chain[n++]=p;
        Candidate item{{},c.raw[c.n],score};
        auto path=std::make_shared<WordPath>();
        unsigned at=0;
        for(unsigned j=0;j<n;++j) {
            auto& step=*chain[n-1-j];
            item.text+=step.word;
            if(n<=path->records.size()) path->records[j]=step.record;
            for(unsigned i=0;i<step.count;++i) {
                if(at) path->display+=L'\'';
                path->display.append(c.key.begin()+at,c.key.begin()+step.ends[i]);
                at=step.ends[i];
            }
        }
        if(c.split[c.n]) path->display+=L'\'';
        if(n==1) item.record=last.record;
        item.path=std::move(path);
        return item;
    }
public:
    Lattice(const Lexicon& l,const Code& code,const Preferences& p,const Habits& h,DecodeContext context):
        lex(l),c(code),prefs(p),habits(h),model(l.model()),usage(l.usage()),speech(l.spoken()),live(context) {}
    void search(Text previous,std::vector<Candidate>& out,size_t fallback,
                const DecodeOptions& options,PendingWord* pending=nullptr) {
        std::fill_n(from,c.n+1,impossible);
        uint8_t parent[maxComposition+1];
        from[0]=0;
        for(unsigned i=0;i<c.n;++i) for(int len=1;len<=c.prefix[i];++len) {
            auto value=from[i]+cost(i,len);
            if(value<from[i+len]) {
                from[i+len]=value;
                parent[i+len]=uint8_t(i);
            }
        }
        if(from[c.n]>=impossible) return;
        if(options.contextModel && lex.expandedWriting() && abbreviatedSentence(parent)) {
            expanded=lex.expandedWriting();
            relations=lex.wordRelations();
        }
        to[c.n]=0;
        for(int i=int(c.n)-1;i>=0;--i) {
            to[i]=impossible;
            for(int len=1;len<=c.prefix[i];++len) to[i]=std::min(to[i],to[i+len]+cost(i,len));
        }
        // Avoid reinterpreting *every* complete syllable as two initials
        // while the only unfinished syllable is at the caret.
        if(to[0]<=int(c.n)*2) {
            bool literal[maxComposition+1]{true};
            for(unsigned i=0;i<c.n;++i) if(literal[i]) {
                for(auto bits=c.exact[i];bits;bits&=bits-1)
                    literal[i+std::countr_zero(bits)]=true;
                if(i+unsigned(c.prefix[i])==c.n && from[i]+cost(i,c.n-i)==to[0]) slack=4;
            }
        }
        // Reuse a prefix only when each previously admitted arc still meets
        // both spelling bounds. A valid new final, a manual separator, or a
        // retroflex onset can invalidate rows to the left of the edited key.
        std::shared_ptr<DecodeCache> local;
        auto& holder=options.cache?*options.cache:local;
        if(!holder) holder=std::make_shared<DecodeCache>();
        auto& memo=*holder;
        // A newly typed vowel can turn an acronym into a literal spelling.
        // The two searches use different priors even for the same first key.
        if(memo.abbreviatedSentence!=bool(expanded)) {
            memo.length=0;
            memo.abbreviatedSentence=bool(expanded);
        }
        memo.ensure(c.n);
        auto bound=[&](unsigned end) {
            const int limit=std::min(from[end],to[0]-to[end])+slack;
            return limit<from[end]?-1:limit;
        };
        while(kept+1<std::min(c.n,memo.length)) {
            auto& here=memo.boundaries[kept];
            auto& next=memo.boundaries[kept+1];
            if(here.letter!=c.key[kept] || here.split!=c.split[kept] || here.initial!=c.initial[kept] ||
               here.first!=cost(kept,1) || next.limit!=bound(kept+1) || next.weight!=from[kept+1]) break;
            ++kept;
        }
        memo.length=0;
        for(unsigned i=0;i<=c.n;++i) {
            auto& row=rows[i];
            row.steps=memo.cells.get()+i*width;
            if(i<=kept && i) row.size=memo.boundaries[i].size;
        }
        // Multi-letter incomplete finals are legal only at the caret. If
        // any such split was possible, rebuilding the entire endpoint is
        // cheaper and safer than replaying the segmentation budget here.
        bool reusable=options.cache && c.n<maxComposition;
        for(unsigned len=2;reusable && len<=std::min(7u,c.n);++len) {
            const unsigned i=c.n-len;
            if(unsigned(c.prefix[i])>=len && !(c.exact[i]&(1u<<len)) &&
               !(len==2 && c.key[i+1]=='h')) reusable=false;
        }
        std::array<Step,finalWidth> visible;
        if(reusable) {
            interior.steps=rows[c.n].steps;
            rows[c.n].steps=visible.data();
        }
        rows[c.n].capacity=finalWidth;
        auto& root=rows[0].steps[0];
        root={};
        root.word=previous;
        root.id=Usage::token(previous);
        root.term=term(previous);
        if(previous.size()>=2) root.penultimate=previous[previous.size()-2];
        rows[0].size=1;
        // No arc can consume more than seven seven-letter syllables.
        const auto start=kept>span*7?kept-span*7:0;
        for(unsigned i=start;i<c.n;++i) {
            if(rows[i].size && from[i]+to[i]<=to[0]+slack) {
                // Cached rows already include their span score. The last
                // row is ranked separately with the full right context.
                if(i>kept && expanded) refine(rows[i],&expanded->characters);
                else if(i>kept && i>=9 && options.contextModel && speech && speech->writing)
                    refine(rows[i],&speech->writing->characters);
                std::fill_n(visitsPerEnd,std::size(visitsPerEnd),0);
                if(i>kept) rows[i].indexContexts();
                Arc arc;
                walk(arc,i,i,0,0,0);
            }
            memo.boundaries[i]={from[i],bound(i),c.key[i],char(cost(i,1)),
                                uint8_t(rows[i].size),c.split[i],c.initial[i]};
        }
        memo.length=c.n;
        if(interior.size) {
            if(expanded) refine(interior,&expanded->characters);
            else if(c.n>=9 && options.contextModel && speech && speech->writing)
                refine(interior,&speech->writing->characters);
            interior.indexContexts();
            // No key is read from this sentinel. Only its bounds and size
            // are checked if the next input extends the whole prefix.
            memo.boundaries[c.n]={from[c.n],bound(c.n),0,0,uint8_t(interior.size),false,false};
            ++memo.length;
        }

        auto& last=rows[c.n];
        if(!last.size) return;
        if(relations) refine(last,nullptr); // The final reranker handles phrase evidence.
        if(options.contextModel && last.size>1 && last.steps[0].units>=4) {
            rerank(lex,last.steps,last.size,[](const Step& path) {
                std::wstring text;
                text.reserve(path.units);
                for(auto p=&path;p->prev;p=p->prev)
                    text.append(p->word.rbegin(),p->word.rend());
                std::reverse(text.begin(),text.end());
                return text;
            },true,previous,c.n);
        }
        auto& best=last.steps[0];
        if(best.units<3) return;
        const bool manual=c.raw[c.n]!=c.n;
        // Compress scores into the range of the global candidate ranker.
        // Never add a per-character advantage to long conversions.
        float base=manual?9.f:std::clamp(17.f+(best.score+to[0]*1.08f)/best.units,10.5f,14.5f);
        if(!best.abbreviated) base=std::min(base,10.45f);
        if(!best.connected && !manual) {
            base=std::min(base,11.6f);
            if(fallback<out.size()) out[fallback].score=11.7f;
        }
        if(pending && !manual && c.n>=24 && best.abbreviated==1 && best.prev && best.prev->count) {
            const auto begin=best.prev->ends[best.prev->count-1];
            const auto start=best.count>1?best.ends[best.count-2]:begin;
            if(!(c.exact[start]&(1u<<(c.n-start))))
                *pending={best.word,out.size(),best.record,begin,best.count,best.ends};
        }
        for(unsigned k=0;k<last.size;++k) {
            auto& path=last.steps[k];
            if(path.units<3 || !path.abbreviated) continue;
            float gap=best.score-path.score;
            if(gap>19.f) break;
            float score=std::max(8.05f,base-.32f*gap-.21f*k);
            if(k>=2 && best.units<=5) score=std::min(score,9.f-.06f*k);
            out.push_back(materialize(path,score));
        }
        if(manual || best.units<5 || !best.abbreviated) return;
        for(unsigned n=1;n<=10 && n<c.n;++n) {
            auto& r=rows[c.n-n];
            if(!r.size) continue;
            auto tail=sentence::complete(r.steps[0].word,c.key.substr(c.n-n));
            if(tail.empty()) continue;
            auto item=materialize(r.steps[0],base+.2f);
            item.text+=tail;
            item.path.reset();
            item.record=0;
            out.push_back(std::move(item));
            break;
        }
    }
};

void mixed(const Lexicon& lex, const Code& c, std::vector<Candidate>& out,
           const Preferences& prefs,const Habits& habits,std::wstring_view previous,
           const DecodeOptions& options,bool complete,bool alternate,PendingWord& pending) {
    const bool longSentences=options.longSentences;
    if (!longSentences && c.n>48) return;
    // A short probe cannot reach the last row beyond this bound. Keep
    // the same sentence fallback as an empty final row, without probing.
    if(c.n>shortLimit*7) {
        if(longSentences && (alternate || !complete))
            Lattice(lex,c,prefs,habits,options.live).search(previous,out,SIZE_MAX,options,complete?nullptr:&pending);
        return;
    }
    // No syllable in the dictionary exceeds seven letters. Recycle older
    // rows so the larger limit uses less stack than the 0.7.0 lattice.
    Beam states[8]{};
    states[0].offer({});
    for (unsigned i = 0; i < c.n; ++i) {
        auto& row=states[i%8];
        for (unsigned k=0; k<row.n; ++k) {
            auto path = row.paths[k];
            if (path.count == shortLimit) continue;
            for (int len = c.prefix[i]; len > 0; --len) {
                bool exact = c.exact[i] & (1u << len);
                if (!exact && len > 1 && i+len != c.n &&
                    !(len == 2 && c.key[i+1] == 'h')) continue;
                auto b = path;
                b.ends[b.count++] = static_cast<uint8_t>(i+len);
                b.cost += exact ? 0.3f : (len == 1 ? 1.2f : 0.75f);
                states[(i+len)%8].offer(b);
            }
        }
        row.n=0;
    }
    auto& final = states[c.n%8];
    bool compose=longSentences && (alternate || (!complete && !final.n && c.n>shortLimit));
    size_t fallback=SIZE_MAX;
    for (unsigned i=0; i<final.n; ++i) {
        auto& p = final.paths[i];
        char key[shortLimit]{};
        Reading match[shortLimit];
        unsigned start=0;
        bool partial=false;
        for (unsigned k=0; k<p.count; ++k) {
            const auto len=p.ends[k]-start;
            const bool whole=(c.exact[start]&(1u<<len))!=0;
            key[k] = c.key[start];
            match[k].set(c.key.substr(start,len),whole);
            partial |= !whole;
            start = p.ends[k];
        }
        if (!partial) continue;
        unsigned taken = 0;
        lex.visit(Short, {key, p.count}, [&](Hit h) {
            if (!fits(lex,h,match,p.count,false)) return true;
            float score = h.weight - (h.count == 1 ? 5.f : 0.f) - p.cost * 0.6f - 2.8f;
            if(longSentences && !i && h.count>=4 && h.weight>=13.5f)
                score=std::max(score,14.6f+.28f*(h.weight-13.5f));
            out.push_back({std::wstring(h.text), c.raw[c.n], score,h.record});
            return ++taken < (i ? 8u : 45u);
        });
        if (longSentences && p.count>=4 && !i) {
            compose=true;
            // Keep the standard frequency ordering as a fallback for
            // unrelated words with no known collocation.
            if(!taken) {
                auto n=out.size();
                join_mixed(lex,c,p,key,match,out);
                if(n<out.size()) {
                    fallback=n;
                    out[n].score=8.1f;
                }
            }
        }
        else if (!taken && !i && p.count>=3) join_mixed(lex,c,p,key,match,out);
    }
    if(compose) Lattice(lex,c,prefs,habits,options.live).search(previous,out,fallback,options,complete?nullptr:&pending);
}

using correction::nearby;

// Only touch the mapped word index for edits which can still be split into
// whole syllables. The spelling trie is already resident in the Lexicon.
void corrections(const Lexicon& lex, const Code& c, const bool* reachable,
                 std::vector<Candidate>& out, bool typos, bool fuzzy,correction::Scope scope,const Context* prior=nullptr,
                 bool fallback=false) {
    if (c.n < 3 || c.n > correction::maxFull || c.split[0] || c.split[c.n] ||
        c.key.find_first_of("aeiouv") == std::string::npos) return;

    const auto edits=lex.edits(c.key,scope);
    if (edits.empty()) return;

    // Save valid trie states once per position. A substitution or insertion
    // follows a single new edge instead of reparsing every possible prefix.
    struct Starts { uint16_t nodes[7]; unsigned count,letters; };
    Starts starts[correction::maxFull+1]{};
    const std::string_view typed=c.key;
    for (unsigned i=0;i<=c.n;++i) if (reachable[i]) {
        unsigned pos=i;
        lex.spellingEdges(typed.substr(i,std::min(c.prefix[i],6)),[&](uint16_t node,unsigned letters) {
            auto& start=starts[pos++];
            start.nodes[start.count++]=node;
            start.letters|=letters;
        });
    }
    unsigned ends = 1u << c.n;
    for (int i=int(c.n)-1; i>=0; --i)
        if ((ends >> i) & c.exact[i]) ends |= 1u << i;

    // User-supplied boundaries survive the edit. A letter inserted at a
    // boundary can finish the preceding syllable or start the next one.
    const bool separated=c.raw[c.n]!=c.n;
    // Explicit segmentation is a strong hint. Do not override a matching
    // dictionary word or abbreviation, even one with a low corpus frequency.
    if (separated && std::any_of(out.begin(),out.end(),[&](const Candidate& candidate) {
            return candidate.record && candidate.used==c.raw[c.n];
        })) return;
    auto respectsBreaks = [&](Hit h, unsigned at, unsigned remove, unsigned added) {
        unsigned edge=0, previous=0;
        int syllable=0;
        for (unsigned i=1; i<c.n; ++i) if (c.split[i]) {
            unsigned target = i<=at ? i : i+added-remove;
            unsigned last = target + unsigned(!remove && i==at);
            while (edge<target && syllable+1<h.count)
                edge+=unsigned(std::strlen(lex.syllable(h.ids[syllable++])));
            if (edge<target || edge>last || edge<=previous) return false;
            previous=edge;
        }
        return true;
    };
    std::string guess(c.key);
    unsigned budget=c.n<=13 ? 96 : 48;
    // Replace [at,at+remove) by 'added' letters. Any valid parse consists of
    // an untouched prefix, the affected syllable(s) and an untouched suffix.
    auto probe = [&](unsigned at, unsigned remove, unsigned added, float penalty) {
        const unsigned suffix=(ends >> (at+remove)) & 127u;
        if (!budget || !suffix) return;
        bool valid = !added && reachable[at] && (suffix & 1u);
        const auto& start=starts[at];
        if (added==1 && !(start.letters & (1u<<(guess[at]-'a')))) return;
        for (unsigned k=0; !valid && k<start.count; ++k) {
            unsigned complete;
            lex.prefixes(std::string_view(guess).substr(at),complete,start.nodes[k]);
            valid = (complete & (suffix << added)) != 0;
            // A transposition can straddle two syllables, e.g. n(hi)ao → ni hao.
            if (!valid && added==2 && (complete & 2u)) {
                lex.prefixes(std::string_view(guess).substr(at+1),complete);
                valid = (complete & (suffix << 1)) != 0;
            }
        }
        if (!valid) return;
        // Preserve the search order and its budget even when the filter
        // rules out this lookup. Later matches cannot steal extra probes.
        --budget;
        if (!edits.allows(at,remove,added)) return;
        unsigned seen=0;
        const bool contextual=prior && !prior->empty() && guess.size()<=7;
        lex.visit(Full, guess, [&](Hit h) {
            if (separated && !respectsBreaks(h,at,remove,added)) return true;
            // Look past the top three homophones only to recover a known
            // continuation such as 邮 + xiamg -> 箱. Three-letter neighbours
            // require the same evidence; they are too noisy in isolation.
            float score=h.weight - (h.count==1 ? 5.f : 0.f) - penalty - seen*0.8f;
            ++seen;
            bool extra=seen>3 || score<correction::minimumScore || (c.n==3 && remove==1 && added==1);
            if (extra && (!contextual || h.count!=1 || prior->floor(h.text)<16.f))
                return contextual && seen<32;
            out.push_back({std::wstring(h.text),c.raw[c.n],score,h.record,!guess.starts_with(c.key)});
            return seen<(contextual ? 32u : 3u);
        });
    };
    for (unsigned i=0; i<c.n; ++i) {
        if (typos && i+1 < c.n && !c.split[i+1] && guess[i]!=guess[i+1]) {
            std::swap(guess[i],guess[i+1]);
            probe(i,2,2,4.5f);
            std::swap(guess[i],guess[i+1]);
        }
        char ch=c.key[i];
        // n/l and f/h are often confused even though their keys are far
        // apart. Only try them at an actual syllable boundary.
        if (fuzzy && reachable[i] && c.n>=4) {
            char alt=ch=='n' ? 'l' : ch=='l' ? 'n' : ch=='f' ? 'h' : ch=='h' ? 'f' : 0;
            if (alt) {
                guess[i]=alt;
                probe(i,1,1,4.8f);
                guess[i]=ch;
            }
        }
        if (i && !c.split[i] && ch==c.key[i-1]) continue;
        bool repeated = i+1<c.n && ch==c.key[i+1];
        // A fallback may not remove the onset of a valid spelling. A real
        // extra key before a word (e.g. opinyin) can still be recovered.
        if (!i && !repeated && fallback) continue;
        if (repeated || c.n>=4) {
            bool sound = i && ((ch=='g' && c.key[i-1]=='n') ||
                (ch=='h' && (c.key[i-1]=='z' || c.key[i-1]=='c' || c.key[i-1]=='s')));
            if (!(sound && !repeated ? fuzzy : typos)) continue;
            guess.erase(i,1);
            probe(i,1,0,repeated ? 4.f : sound ? 4.8f : !i ? 6.f : 5.f);
            guess=c.key;
        }
    }
    // A final missing g also matters when no multi-character completion exists.
    if (fuzzy && c.key.back()=='n') {
        guess.push_back('g');
        probe(c.n,0,1,4.8f);
        guess.pop_back();
    }
    if (c.n<4 && (!prior || prior->empty() || separated || reachable[c.n])) return;

    // Direct QWERTY neighbours only. Do not recursively correct a correction.
    for (unsigned i=0; typos && i<c.n && budget; ++i) {
        char typed=c.key[i];
        if (typed<'a' || typed>'z') continue;
        for (char ch:nearby[typed-'a']) {
            guess[i]=ch;
            probe(i,1,1,5.f);
        }
        guess[i]=typed;
    }

    if (c.n<4) return;
    // Prefer missing vowels and common finals before considering initials.
    constexpr std::string_view inside="aeiouvnghr", initials="bcdfjklmpqstwxyz";
    for (auto letters : {inside,initials}) {
        for (int i=int(c.n)-1; i>=0 && budget; --i) {
            if (!starts[i].letters || !((ends>>i)&127u)) continue;
            if (letters==initials && (!reachable[i] ||
                std::string_view("aeiouvh").find(c.key[i])==std::string_view::npos)) continue;
            guess.insert(i,1,'a');
            for (char ch:letters) {
                if (!(starts[i].letters & (1u<<(ch-'a')))) continue;
                bool sound=i && ((ch=='g' && c.key[i-1]=='n' && ch!=c.key[i]) ||
                    (ch=='h' && (c.key[i-1]=='z'||c.key[i-1]=='c'||c.key[i-1]=='s')));
                if (!(sound ? fuzzy : typos)) continue;
                if (i && !c.split[i] && ch==c.key[i-1]) continue; // Same edit as before the run.
                guess[i]=ch;
                bool doubled = ch==c.key[i] && (ch=='g'||ch=='n');
                probe(i,0,1,doubled ? float(correction::minimumPenalty) : 5.2f);
            }
            guess=c.key;
        }
    }
}

// A complete word and a partial commit consume different amounts of input,
// but use the same pronunciation and explicit-boundary checks.
constexpr unsigned maxChoices=180;
constexpr float singleCost=4.6f;
float weight(const Code& c,Hit h,unsigned start,unsigned len) {
    if (h.count==1) return h.weight-singleCost;
    // Prefer the single syllable in "xian". An explicit "xi'an" excludes it.
    return h.weight-((len<=7 && (c.exact[start] & (1u<<len))) ? 4.2f : 0.f);
}

void exactWords(const Lexicon& lex,const Code& c,std::vector<Candidate>& pool) {
    lex.visit(Full,c.key,[&](Hit h) {
        if (c.raw[c.n]!=c.n && !c.allows(lex,h,0,c.n)) return true;
        float value=weight(c,h,0,c.n);
        if (h.count==1 && pool.empty()) value=std::max(value,14.f);
        pool.push_back({std::wstring(h.text),c.raw[c.n],value,h.record});
        pool.back().exact=true;
        return pool.size()<maxChoices;
    });
}

// Keep a small set of suffix alternatives at each valid spelling boundary.
// Every pointer leads to a longer already-finalized prefix of the input.
// A different word on the left can therefore change the selected suffix.
struct Tail {
    const wchar_t* text;
    const Tail* next;
    float score,base;
    uint32_t fingerprint;
    wchar_t second;
    uint8_t units;
    bool allWords,particle;
    uint32_t record{};
    const uint16_t* syllables{};
    uint8_t sounds{},context{};
    uint32_t token{};
    std::wstring_view word() const {return {text,units};}
    wchar_t first() const {return units?*text:0;}
};
struct Alternatives {
    Tail* paths;
    unsigned count;
    // Suffixes beginning with the same mapped word and next character
    // share boundary scores, even when their later words differ.
    void indexContexts() {
        for(unsigned i=1;i<count;++i) {
            auto& p=paths[i];
            unsigned k=0;
            while(k<i && (paths[k].text!=p.text || paths[k].units!=p.units || paths[k].second!=p.second)) ++k;
            p.context=uint8_t(k);
        }
    }
    void add(Tail item,unsigned limit) {
        if(count==limit && paths[count-1].score>=item.score) return;
        unsigned pos=count;
        // Collapse the same string reached through different word splits.
        // Distinct later words can still appear as full-sentence alternatives.
        for(unsigned i=0;i<count;++i)
            if(paths[i].fingerprint==item.fingerprint) {
                if(paths[i].score>=item.score) return;
                pos=i;break;
            }
        if(pos==count) {
            if(count<limit) ++count;
            else --pos;
        }
        while(pos && paths[pos-1].score<item.score) {
            paths[pos]=paths[pos-1];
            --pos;
        }
        paths[pos]=item;
    }
};

bool conversions(const Lexicon& lex,const Code& c,const bool* reachable,const Context& prior,
                 const Preferences& prefs,bool longSentences,std::vector<Candidate>& pool,
                 bool contextModel=false,std::wstring_view previous={},const PendingWord* pending=nullptr) {
    const bool sentence=pending || (pool.empty() && reachable[c.n]);
    const unsigned stop=pending?pending->begin:c.n;
    const bool separated=c.raw[c.n]!=c.n;
    const std::string_view key=c.key;
    const auto lm=sentence && longSentences && c.n>=10?lex.model():nullptr;
    if(pending && (!lm || !reachable[stop] || pending->index>=pool.size())) return false;
    const auto spoken=lm && c.n>=14?lex.spoken():nullptr;
    const auto* usage=spoken?lex.usage():nullptr;
    // Use the larger suffix beam for real sentence input with the new
    // model. Keep correction probes cheap, and do not let an ambiguous
    // doubled vowel crowd out a possible repeated-key repair.
    bool rescore=contextModel && spoken && spoken->writing && c.n>=20;
    for(unsigned i=1;rescore && i<c.n;++i)
        if(!c.split[i] && key[i]==key[i-1] && std::string_view("aeo").find(key[i])!=key.npos)
            rescore=false;
    constexpr float scale=1.15f/sequence::quant;
    Alternatives best[maxComposition+1];
    // The full beam can be called from a correction probe. Keep its stack
    // usage small even when a host process has only a small worker stack.
    constexpr unsigned stride=8,localLimit=24;
    Tail local[localLimit*stride+finalWidth];
    std::unique_ptr<Tail[]> large;
    if(sentence) {
        if(c.n>localLimit) large=std::make_unique_for_overwrite<Tail[]>(c.n*stride+finalWidth);
        auto storage=large?large.get():local;
        best[0]={storage,0};
        for(unsigned i=1;i<=c.n;++i) best[i]={storage+finalWidth+(i-1)*stride,0};
        best[c.n].count=1;
        best[c.n].paths[0]={L"",nullptr,0,0,2166136261u,0,0,true,false};
        // Preserve the selected last word. This gives earlier full syllables
        // the same right context whether the user typed its last vowel yet
        // or not. The fixed word contributes equally to every prefix.
        if(pending) {
            const auto word=pending->text;
            best[stop].count=1;
            best[stop].paths[0]={word.data(),best[c.n].paths,0,0,2166136261u,
                                 word.size()>1?word[1]:wchar_t{},uint8_t(word.size()),false,false,pending->record};
            if(usage) best[stop].paths[0].token=sequence::Usage::token(word);
        }
    }
    for (int i=sentence ? int(stop)-1 : 0;i>=0;--i) {
        if (!reachable[i] || !c.exact[i]) continue;
        // A final sound has no right context. Retain more homophones until
        // its left neighbour is visible. The last expansion at i==0 has
        // no dependants and retains extra alternatives for final scoring.
        const bool lastSound=c.n-i<=7 && (c.exact[i]&(1u<<(c.n-i)));
        const unsigned width=lm?(!i?finalWidth:(rescore || lastSound)?stride:5):1;
        const auto end=std::min<unsigned>(stop-(!pending && i==0),i+30);
        for (unsigned j=i+1;j<=end;++j) {
            if (!reachable[j] || (i && !best[j].count)) continue;
            const auto spelling=key.substr(i,j-i);
            unsigned seen=0;
            float high=0;
            lex.visit(Full,spelling,[&](Hit h) {
                if (separated && !c.allows(lex,h,i,j)) return true;
                if(!seen) high=h.weight;
                float value=weight(c,h,i,j-i);
                if (longSentences && c.n>=10 && i && j==c.n && h.text==L"吧") value+=3.f;
                if (!i && !pending) pool.push_back({std::wstring(h.text),c.raw[j],value-11.f+j*.32f-seen*.35f,h.record});
                bool eligible=seen<3 || (lm && seen<8 && high-h.weight<=6.5f);
                if (sentence && eligible && best[j].count) {
                    float local=value-26.3f+prefs.bonus(spelling,h.text);
                    if (!i) local+=prior.bonus(h.text);
                    const float internal=lm?scale*lm->inside(h.text):0.f;
                    const bool finalParticle=i && j==c.n && sentence::particle(h.text);
                    // These contributions belong to this word alone. Keep
                    // boundary additions in the original floating-point order.
                    const auto word=h.text;
                    const auto rest=spoken?spoken->rest(word):0.f;
                    const auto enter=spoken && !i?spoken->enter(0,L'^',word):0.f;
                    const auto token=usage?sequence::Usage::token(word):0u;
                    const auto evidence=usage && h.count>1?usage->evidence(token):0.f;
                    float parts[stride],gains[stride];
                    for(unsigned k=0;k<best[j].count;++k) {
                        const auto& next=best[j].paths[k];
                        if(next.context==k) {
                            auto part=local;
                            if(longSentences && j<c.n && c.n>=10) part+=sentence::relation(h.text,next.word());
                            auto gain=internal+(lm?scale*lm->join(h.text,next.first(),next.second):0.f);
                            if(spoken) {
                                // Right-to-left search: charge a trigram as soon as
                                // its leftmost character becomes available.
                                float z=rest;
                                if(word.size()>1 && next.first())
                                    z+=spoken->next(word[word.size()-2],word.back(),next.first());
                                if(next.second) z+=spoken->next(word.back(),next.first(),next.second);
                                if(!i) {
                                    z+=enter;
                                    if(word.size()==1 && next.first()) z+=spoken->next(L'^',word.back(),next.first());
                                }
                                gain+=.46f*z;
                                if(usage) {
                                    if(h.count>1) gain+=.18f*evidence;
                                    if(next.first()) gain+=.72f*usage->evidence(sequence::Usage::seam(token,next.token));
                                }
                            }
                            // In long text the character model already rewards
                            // cohesive words. Neutralize the short-input bias
                            // against singletons without changing base scores.
                            if(rescore && h.count>1) gain-=singleCost;
                            parts[k]=part;
                            gains[k]=gain;
                        }
                        const auto part=parts[next.context],gain=gains[next.context];
                        auto score=next.score+part+gain;
                        if(best[i].count==width && score<=best[i].paths[width-1].score) continue;
                        auto tag=next.fingerprint;
                        for(size_t t=h.text.size();t;--t) tag=(tag^unsigned(h.text[t-1]))*16777619u;
                        best[i].add({h.text.data(),&next,score,next.base+part,tag,
                            h.text.size()>1?h.text[1]:next.first(),uint8_t(h.text.size()),
                            next.allWords && (h.count>1 || finalParticle),finalParticle || next.particle,h.record,h.ids,uint8_t(h.count),0,token},width);
                    }
                }
                return ++seen<(i?(lm?8u:3u):9u) && (!i || eligible);
            });
        }
        if(i && best[i].count>1) best[i].indexContexts();
    }
    if(!sentence || !best[0].count) return false;
    if(contextModel && lm && best[0].count>1) {
        rerank(lex,best[0].paths,best[0].count,[](const Tail& path) {
            std::wstring text;
            for(auto* step=&path;step->next;step=step->next) text+=step->word();
            return text;
        },false,previous);
    }
    const auto& winner=best[0].paths[0];
    // The model arbitrates among genuine spellings. Do not accumulate a
    // length-dependent advantage over the correction or personal rankers.
    float score=std::max(11.f,winner.base+26.4f);
    for(unsigned k=0;k<(pending?1u:best[0].count);++k) {
        const auto& path=best[0].paths[k];
        std::wstring text;
        if(k && winner.score-path.score>9.f) break;
        auto pieces=std::make_shared<WordPath>();
        size_t used=0;
        if(lm) pieces->display.reserve(c.n*2);
        for(auto* step=&path;step->next;step=step->next) {
            text+=step->word();
            // Show the exact path selected by the model; the cheapest
            // spelling-only split can disagree with the chosen words.
            if(lm) for(unsigned i=0;i<step->sounds;++i) {
                if(!pieces->display.empty()) pieces->display+=L'\'';
                for(auto ch=lex.syllable(step->syllables[i]);*ch;++ch)
                    pieces->display+=wchar_t(*ch);
            }
            if(used<pieces->records.size()) pieces->records[used]=step->record;
            ++used;
        }
        if(used>pieces->records.size()) pieces->records={};
        if(pending) {
            const auto& mixed=pool[pending->index];
            if(text.size()!=mixed.text.size() || text==mixed.text) break;
            unsigned at=stop;
            for(unsigned j=0;j<pending->count;++j) {
                pieces->display+=L'\'';
                pieces->display.append(c.key.begin()+at,c.key.begin()+pending->ends[j]);
                at=pending->ends[j];
            }
            pool.push_back({std::move(text),c.raw[c.n],mixed.score+.12f});
            pool.back().path=std::move(pieces);
            break;
        }
        float penalty=k ? std::max(.5f*k,winner.score-path.score):0.f;
        pool.push_back({std::move(text),c.raw[c.n],std::max(8.1f,score-penalty)});
        // Keep lower-ranked sentence variants available without letting a
        // wide beam of possible particles bury legitimate repairs.
        if(k>=3) pool.back().score=std::min(pool.back().score,9.8f);
        pool.back().exact=path.allWords && (separated || (path.particle && k<3));
        if(lm && c.split[c.n]) pieces->display+=L'\'';
        if(lm || used<=pieces->records.size()) pool.back().path=std::move(pieces);
    }
    return winner.allWords;
}

// Mark positions that can end a sequence of whole syllables. Each bit
// in exact[i] describes an edge to i + length in the spelling trie.
void markReachable(const Code& c,bool* reachable) {
    reachable[0]=true;
    for (unsigned i=0;i<c.n;++i) if (reachable[i])
        for (auto mask=c.exact[i];mask;mask&=mask-1)
            reachable[i+std::countr_zero(mask)]=true;
}


// Sentence edits use the same conversion routine as unedited input. A
// candidate is offered only when its complete pronunciation is verified.
void interior(const Lexicon& lex,const Code& c,const bool* reachable,const Context& prior,
              const Preferences& prefs,std::vector<Candidate>& pool) {
    correction::sentenceRepairs(lex,c,reachable,pool,nearby,[&](const std::string& guess,std::vector<Candidate>& paths){
        Code edited(lex,guess);
        bool possible[maxComposition+1]{};
        markReachable(edited,possible);
        if(possible[edited.n])conversions(lex,edited,possible,prior,prefs,true,paths);
    });
}

void repair(const Lexicon& lex,const Code& c,const bool* reachable,const Context& prior,
            bool typoCorrections,bool fuzzy,bool fallback,std::vector<Candidate>& pool) {
    // One dictionary edit search per keystroke. Independent sentence
    // repairs below must also explain all the remaining full syllables.
    unsigned split=0;
    std::wstring prefix;
    if (!fallback && c.raw[c.n]==c.n && c.n>=11 && c.n<=32) {
        for (const auto& item:pool) {
            if (item.used>split && item.used+4<=c.n && item.used>=4 &&
                item.text.size()>=2 && item.record && item.score>=6.5f) {
                split=item.used;
                prefix=item.text;
            }
        }
    }
    const auto begin=pool.size();
    corrections(lex,c,reachable,pool,typoCorrections,fuzzy,correction::Scope::FullWord,&prior,fallback);
    if(c.n==c.raw[c.n])correction::balance(lex,c.key,pool,begin,fallback);
    if(!split || c.n-split>correction::maxTail)return;

    const std::string_view key=c.key;
    if (c.n-split>7 && std::string_view("aeiouvngr").find(key.back())==key.npos) return;
    Code tail(lex,key.substr(split));
    bool possible[maxComposition+1]{};
    markReachable(tail,possible);
    std::vector<Candidate> fixes;
    corrections(lex,tail,possible,fixes,typoCorrections,fuzzy,correction::Scope::Tail);
    const Candidate* best=nullptr;
    for (const auto& fix:fixes) {
        if (fix.corrected && fix.score>=correction::tailScore && fix.text.size()>1 && (!best || fix.score>best->score))
            best=&fix;
    }
    if (!best) return;
    std::wstring text(prefix);
    text+=best->text;
    float score=best->score-1.f+Context(lex,prefix).bonus(best->text);
    // A prefix may have several valid word splits. The winning sentence
    // can contain single characters even when both sides of this proposed
    // repair are complete dictionary words. Protect that literal reading.
    if(possible[tail.n]) lex.visit(Full,tail.key,[&](Hit hit) {
        if(hit.weight<11.f) return false;
        if(hit.count<2) return true;
        for(const auto& literal:pool) {
            if(literal.corrected || literal.used!=c.n || literal.score<10.f ||
               literal.text.size()!=prefix.size()+hit.text.size()) continue;
            if(literal.text.starts_with(prefix) && literal.text.ends_with(hit.text))
                score=std::min(score,literal.score-.8f);
        }
        return true;
    });
    // Retain the whole record for pronunciation and learning if available.
    std::string corrected(key.substr(0,split));
    for (auto ch:lex.pronunciation(best->record,best->text)) if (ch!=L'\'') corrected+=char(ch);
    // Deleting the first key of a tail can silently erase a whole initial.
    // Protect only a literal, well-supported path with a boundary on BOTH
    // sides of that key. Do not disable actual repeated-letter corrections.
    if(corrected.size()+1==c.n && corrected.substr(split)==key.substr(split+1) &&
       key[split]!=key[split+1]) {
        for(auto& item:pool) if(item.path && item.score>=12 && !item.corrected && item.used==c.n) {
            auto& shown=item.path->display;
            unsigned pos=0;
            for(size_t i=0;i<shown.size();++i) {
                if(shown[i]==L'\'') continue;
                if(pos++!=split) continue;
                if(i && i+1<shown.size() && shown[i-1]==L'\'' && shown[i+1]==L'\'')
                    score=std::min(score,item.score-1.5f);
                break;
            }
        }
    }
    unsigned record=0;
    lex.visit(Full,corrected,[&](Hit h) {
        if (h.text!=text) return true;
        record=h.record;
        return false;
    });
    pool.push_back({std::move(text),c.n,score,record ? record : best->record,true,false,uint8_t(record ? 0 : tail.n)});
}
}

static std::wstring spaced(const Code&);

std::wstring correctedReading(const Lexicon& lex, const Candidate& candidate) {
    return candidate.corrected ? lex.pronunciation(candidate.record, candidate.text) : std::wstring{};
}

std::wstring candidateReading(const Lexicon& lex, const Candidate& candidate, std::string_view raw) {
    if(candidate.path && candidate.used==raw.size()) return candidate.path->display;
    if (!candidate.record || raw.empty() || candidate.used!=raw.size() || candidate.transient) return {};
    if (candidate.correctedTail) {
        if (candidate.correctedTail>=raw.size()) return {};
        auto tail=lex.recover(candidate.record);
        if (tail.empty() || !candidate.text.ends_with(tail)) return {};
        auto fixed=lex.pronunciation(candidate.record,tail);
        if (fixed.empty()) return {};
        auto result=spaced(lex,raw.substr(0,raw.size()-candidate.correctedTail));
        if (!result.empty() && result.back()!=L'\'') result+=L'\'';
        result+=fixed;
        return result;
    }
    if (candidate.corrected) return correctedReading(lex,candidate);

    // Match the visible prefix against this particular dictionary reading.
    // Abbreviations that skip letters keep their typed form via spaced().
    auto actual=lex.pronunciation(candidate.record,candidate.text);
    if (actual.empty()) return {};
    bool trailing=raw.back()=='\'';
    if (trailing) raw.remove_suffix(1);
    size_t pos=0;
    for (char ch : raw) {
        if (ch!='\'' && pos<actual.size() && actual[pos]==L'\'') ++pos;
        if (pos>=actual.size() || actual[pos]!=wchar_t(ch)) return {};
        ++pos;
    }
    actual.resize(pos);
    if (trailing) actual+=L'\'';
    return actual;
}

// Keep the stable order of equal scores without allocating a merge buffer
// or moving strings on every comparison. A cycle moves each changed item once.
static void order(std::vector<Candidate>& pool,bool lockReading,unsigned length) {
    auto tier=[&](const Candidate& item) {
        return ((lockReading && item.exact) ? 2u:0u) + (item.used==length && item.score>=8);
    };
    auto better=[&](const Candidate& a,const Candidate& b) {
        auto x=tier(a),y=tier(b);
        return x==y ? a.score>b.score : x>y;
    };
    if(std::is_sorted(pool.begin(),pool.end(),better)) return;
    struct Key {float score;uint16_t tier,from;};
    Key keys[256];
    if(pool.size()>std::size(keys)) {
        std::stable_sort(pool.begin(),pool.end(),better);
        return;
    }
    for(uint16_t i=0;i<pool.size();++i)
        keys[i]={pool[i].score,uint16_t(tier(pool[i])),i};
    std::sort(keys,keys+pool.size(),[](Key a,Key b) {
        if(a.tier!=b.tier) return a.tier>b.tier;
        if(a.score!=b.score) return a.score>b.score;
        return a.from<b.from;
    });
    for(uint16_t i=0;i<pool.size();++i) {
        if(keys[i].from==i) continue;
        auto saved=std::move(pool[i]);
        auto dest=i;
        for(;;) {
            auto src=std::exchange(keys[dest].from,dest);
            if(src==i) break;
            pool[dest]=std::move(pool[src]);
            dest=src;
        }
        pool[dest]=std::move(saved);
    }
}

std::vector<Candidate> decode(const Lexicon& lex, const Preferences& prefs, const Habits& habits,
                              std::string_view input, std::wstring_view previous, std::wstring* reading,
                              const DecodeOptions& options,std::vector<Candidate> pool) {
    const bool typoCorrections=options.typoCorrections,fuzzy=options.fuzzy;
    const bool longSentences=options.longSentences,contextModel=options.contextModel;
    const auto priorReading=options.priorReading;
    const auto* model=options.model;
    const auto live=options.live;
    if (!lex || input.empty() || input.size() > maxComposition) {
        if (reading) reading->clear();
        return {};
    }
    Code c(lex, input);
    if (!c.n) {
        if (reading) *reading = spaced(c);
        return {};
    }
    auto key = c.key;
    Context prior(lex,previous);
    // Reuse the active composition's allocation, never its text or scores.
    pool.clear();
    pool.reserve(c.n<=7 && (c.exact[0] & (1u<<c.n)) ? maxChoices+18 : 64);
    bool reachable[maxComposition+1]{};
    markReachable(c,reachable);
    const bool explicitBreaks=c.n!=input.size();
    const bool syllable=c.n<=7 && (c.exact[0] & (1u<<c.n));
    if (reachable[c.n]) exactWords(lex,c,pool);
    const auto whole=pool.size();
    const bool phrase=conversions(lex,c,reachable,prior,prefs,longSentences,pool,contextModel,previous);
    const bool covered=whole || phrase;
    const bool alternate=!whole && reachable[c.n] && longSentences && c.n>=14 && !explicitBreaks &&
       (key.find("sh")!=key.npos || key.find("zh")!=key.npos || key.find("ch")!=key.npos);
    const auto fullEnd=pool.size();
    if(!covered) {
        PendingWord pending;
        mixed(lex,c,pool,prefs,habits,previous,options,reachable[c.n],alternate,pending);
        if(!pending.text.empty())
            conversions(lex,c,reachable,prior,prefs,true,pool,contextModel,previous,&pending);
    } else if(alternate)
        Lattice(lex,c,prefs,habits,live).search(previous,pool,SIZE_MAX,options);

    // A complete spelling may also be parsed as initials (e.g. zhou
    // becomes z + hou). A frequent suffix must not, on its own, make
    // that split win. Compare the leading paths on the same character
    // scale and require support for each extra syllable. The mixed beam
    // keeps its order and remains selectable. Personal scoring comes later.
    if(alternate && contextModel && pool.size()>fullEnd && lex.writing() && lex.spoken()) {
        auto middle=pool.begin()+fullEnd;
        auto lower=[](const Candidate& a,const Candidate& b){return a.score<b.score;};
        auto literal=std::find_if(pool.begin(),middle,[&](const Candidate& x){
            return x.path && x.used==c.n && x.score>=11.f;
        });
        if(literal!=middle) {
            const auto& expanded=*std::max_element(middle,pool.end(),lower);
            if(expanded.score>literal->score && expanded.path && expanded.text.size()>literal->text.size()) {
                const auto& speech=*lex.spoken();
                const float extra=float(expanded.text.size()-literal->text.size());
                if(speech.score(expanded.text)-speech.score(literal->text)<7.f*extra) {
                    const float penalty=expanded.score-literal->score+.25f;
                    for(auto it=middle;it!=pool.end();++it)
                        if(it->path) it->score=std::max(8.05f,it->score-penalty);
                }
            }
        }
    }
    // Re-read the current raw spelling without polluting cached prefixes.
    if(!covered && !reachable[c.n] && !explicitBreaks && contextModel && longSentences)
        phoneme::suggest(lex,input,previous,pool,
                         options.cache && *options.cache?&(*options.cache)->phonetics:nullptr,options.trace);

    // Spend the edit budget on unmatched input. If there are very few
    // homophones for a rare word, keep a plausible typo as a fallback only.
    // No score, context boost or past correction can outrank an exact word.
    const bool alternatives=whole && whole<5 && !explicitBreaks && !syllable && pool[0].score<12.f;
    if ((!whole || alternatives) && (typoCorrections || fuzzy))
        repair(lex,c,reachable,prior,typoCorrections,fuzzy,covered,pool);
    if(!whole && typoCorrections && longSentences && !explicitBreaks)
        interior(lex,c,reachable,prior,prefs,pool);
    if ((!covered || alternatives) && !explicitBreaks) {
        lex.completions(key,[&](Hit h,size_t missing) {
            if (h.weight<12 || h.count<2) return;
            unsigned last=static_cast<unsigned>(std::strlen(lex.syllable(h.ids[h.count-1])));
            float penalty=missing<last ? 1.8f : 4.8f;
            pool.push_back({std::wstring(h.text),c.n,h.weight-penalty-.35f*missing,h.record});
        });
    }
    continuations(lex,habits,previous,input,pool);
    prior.expand(lex,previous,priorReading,input,!reachable[c.n],pool);
    if (longSentences && !previous.empty() && !explicitBreaks && !covered && input.size()>=2) {
        auto next=sentence::complete(previous,input);
        if (!next.empty()) pool.push_back({std::wstring(next),c.n,19.5f});
    }
    unsigned learnedTail=0;
    uint32_t lastRecord=0;
    if (auto word=habits.recall(input,lex,&learnedTail,&lastRecord);
        !word.empty() && (!learnedTail || typoCorrections)) {
        static_assert(maxComposition<=255);
        pool.push_back({std::move(word),unsigned(input.size()),18.5f,
                        learnedTail ? lastRecord : 0,learnedTail!=0,false,static_cast<uint8_t>(learnedTail)});
    }
    // Only compare ordinary homophones with the same number of characters.
    // Keep corrections, partial matches and deliberate primary preferences
    // out of this decision. Up to 32 records use the shared read-only model.
    if(contextModel && whole>1 && !previous.empty() && lex.model() &&
       prefs.bonus(input,pool.front().text)<3.f) {
        auto units=pool.front().text.size();
        for(size_t i=0;i<std::min<size_t>(whole,32);++i) {
            auto& c=pool[i];
            if(c.text.size()!=units) continue;
            c.score+=lex.model()->continuation(previous,c.text);
            // A common pair at the seam may belong to a completely
            // different word. Check the second character before letting
            // that pair alone displace the ordinary first choice.
            if(i && units>=2 && lex.spoken() && c.score>pool.front().score) {
                const auto a=previous.size()>1?previous[previous.size()-2]:wchar_t{};
                const auto b=previous.back();
                const auto key=sequence::triple(b,c.text[0],c.text[1]);
                if(lex.model()->phrasing.lookup(key)<=0 && lex.model()->lexical.lookup(key)<=0 &&
                   lex.spoken()->enter(a,b,c.text)+1.f<lex.spoken()->enter(a,b,pool.front().text))
                    c.score=pool.front().score;
            }
        }
    }
    unsigned day=model ? Habits::today() : 0;
    auto learned=prefs.forReading(habits,input,previous);
    for (auto& choice : pool) {
        if(live.evaluate && choice.used==input.size() && !choice.corrected && choice.record &&
           !choice.exact && choice.text.size()>=2)
            choice.score+=live(choice.text,false);
        if (choice.used==input.size() && !prior.empty()) {
            float floor=prior.floor(choice.text);
            if (floor && !explicitBreaks)
                choice.score=std::max(choice.score,floor-(choice.corrected ? 1.5f : 0.f));
            choice.score+=prior.bonus(choice.text);
        }
        float personal=choice.used==input.size() ? learned(choice.text) :
                       prefs.bonus(input.substr(0,choice.used),choice.text);
        choice.score+=model ? model->score(lex,0,previous,input,choice,day,personal) : personal;
    }
    // If only a prefix is valid, still offer its characters for manual input.
    // A complete conversion must outrank a prefix even on very long sentences.
    // Single-letter completions such as 意 + wa → 外 can still compete.
    order(pool,covered && !syllable,unsigned(input.size()));
    // A stronger exact spelling may replace the completion while the user
    // types. Keep the established continuation visible in the second slot.
    if(longSentences && !previous.empty() && !explicitBreaks && input.size()>=2 && pool.size()>2) {
        auto next=sentence::complete(previous,input);
        if(!next.empty() && pool[0].text!=next && pool[1].text!=next) {
            auto found=std::find_if(pool.begin()+2,pool.end(),[&](auto& item) {
                return !item.corrected && item.used==input.size() && item.text==next;
            });
            if(found!=pool.end()) std::rotate(pool.begin()+1,found,found+1);
        }
    }

    // The result is capped at 180. A small stack table replaces the quadratic
    // duplicate scan without allocating a hash node or a second result vector.
    static_assert(maxChoices<=255);
    uint8_t seen[512]{};
    unsigned count=0;
    for (auto& item : pool) {
        uint32_t hash=0;
        for (auto unit : item.text) hash=hash*16777619u ^ unit;
        unsigned slot=hash & (std::size(seen)-1);
        while (seen[slot] && pool[seen[slot]-1].text!=item.text)
            slot=(slot+1) & (std::size(seen)-1);
        if (seen[slot]) {
            // A word may be reachable both as a valid abbreviation/completion
            // and as a one-key edit. Preserve the user's valid spelling.
            auto& kept=pool[seen[slot]-1];
            if (kept.used==item.used && !item.corrected && !kept.correctedTail) kept.corrected=false;
            if(kept.used==item.used && !kept.path && !kept.record && item.path && !item.corrected)
                kept.path=item.path;
            continue;
        }
        if (&item!=&pool[count]) pool[count]=std::move(item);
        seen[slot]=static_cast<uint8_t>(++count);
        if (count==maxChoices) break;
    }
    pool.resize(count);
    if (reading) {
        auto fixed = pool.empty() ? std::wstring{} : candidateReading(lex,pool.front(),input);
        *reading = fixed.empty() ? spaced(c) : std::move(fixed);
    }
    return pool;
}

std::wstring spaced(const Lexicon& lex, std::string_view input) {
    if (!lex || input.empty() || input.size() > maxComposition) return {};
    return spaced(Code(lex,input));
}

static std::wstring spaced(const Code& c) {
    uint8_t lens[maxComposition+1];
    float cost[maxComposition+1];
    cost[c.n]=0;
    for (int i=int(c.n)-1; i>=0; --i) {
        lens[i] = 1;
        cost[i] = 5 + cost[i+1];
        for (int len=c.prefix[i]; len; --len) {
            float next = (c.exact[i] & (1u << len) ? 1.f : 3.5f) + cost[i+len];
            if (next < cost[i]) { cost[i]=next; lens[i]=len; }
        }
    }
    std::wstring result;
    for (unsigned i=0; i<c.n; i+=lens[i]) {
        if (i) result += L'\'';
        result.append(c.key.begin()+i, c.key.begin()+i+lens[i]);
    }
    if (c.split[c.n]) result += L'\'';
    return result;
}
}
