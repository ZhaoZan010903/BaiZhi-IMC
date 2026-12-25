#pragma once
#include "lexicon.hpp"
#include "reading_context.hpp"
#include "boundaries.hpp"
#include "rerank.hpp"

namespace baizhi::phoneme {
using Text=std::wstring_view;
using Spelling=std::string_view;
inline constexpr unsigned maxUnits=48;
struct Reading {
    uint16_t keys[maxUnits]{};
    uint16_t groups[maxUnits]{};
    unsigned n{},initials{};
    std::wstring display;
    bool append(const Model& m,Spelling part) {
        if(n==maxUnits) return false;
        // Two-letter initials share the trained phonetic embedding with
        // their first key, but have their own verified character inventory.
        int retro=part=="zh"?1:part=="ch"?2:part=="sh"?3:0;
        auto phone=code(m,retro?part.substr(0,1):part);
        auto row=retro?retro:phone;
        if(!phone || m.begin[row]==m.begin[row+1]) return false;
        groups[n]=uint16_t(row);
        keys[n++]=uint16_t(phone);
        initials+=retro || part.size()==1;
        if(!display.empty()) display+=L'\'';
        display.append(part.begin(),part.end());
        return true;
    }
    // A display string is only a proposal for syllable boundaries. Check
    // every key, including the suffix, against the literal input again.
    bool fromPath(const Model& m,Spelling raw,Text shown) {
        size_t start=0,used=0;
        for(auto ch:shown) {
            if(ch==L'\'') {
                if(!append(m,raw.substr(start,used-start))) return false;
                start=used;
            } else if(used>=raw.size() || ch!=raw[used++]) return false;
        }
        return used==raw.size() && append(m,raw.substr(start));
    }
};

struct HistoryCache {
    // One cache per composition. A prefix key is the exact sequence of
    // previous character IDs. Following syllables never enter this cache.
    struct Item {
        State left,projected;
        uint16_t symbols[maxUnits]{};
        unsigned count{},stamp{};
    };
    const Model* owner{};
    History previous;
    unsigned clock{};
    State root;
    static constexpr unsigned bits=7,ways=4,slots=1u<<bits;
    Item cells[slots];
    // Four disjoint slices of the prefix hash give each prefix a choice
    // of slots. A collision affects replacement only, never correctness.
    Item& probe(unsigned hash,unsigned i) {
        return cells[(hash>>(i*bits))&(slots-1)];
    }
    const State& start(const Model& m,const History& before) {
        if(owner!=&m || before.tokens!=previous.tokens) {
            owner=&m;
            for(auto& x:cells) x.count=0;
            previous=before;
            root=before.run(m);
        }
        return root;
    }
    bool restore(const uint16_t* ids,unsigned n,unsigned hash,State& current,State& projection) {
        for(unsigned i=0;i<ways;++i) {
            auto& entry=probe(hash,i);
            if(entry.count!=n || !std::equal(ids,ids+n,entry.symbols)) continue;
            entry.stamp=++clock;
            current=entry.left;
            projection=entry.projected;
            return true;
        }
        return false;
    }
    void remember(const uint16_t* ids,unsigned n,unsigned hash,const State& current,const State& projection) {
        auto* target=&probe(hash,0);
        for(unsigned i=1;i<ways && target->count;++i) {
            auto& other=probe(hash,i);
            if(!other.count || clock-other.stamp>clock-target->stamp) target=&other;
        }
        target->left=current;
        target->projected=projection;
        std::copy_n(ids,n,target->symbols);
        target->count=n;
        target->stamp=++clock;
    }
};
struct Hypothesis {
    State prefix,projected;
    unsigned hash{};
    uint16_t symbols[maxUnits]{};
    float value{};
};
struct Extension {
    float value;
    uint16_t symbol;
    uint16_t parent;
};
#if BZ_WIDE_MATH
__attribute__((always_inline))
#endif
inline float scoreRows(const Model& m,const State& x,const uint16_t* ids,unsigned n,float* logits,
                       const float* hints,float balance) {
    float best=-1e9f;
    for(unsigned i=0;i<n;++i) {
        auto value=score(m,x,ids[i]);
        if(hints) value=(1.f-balance)*value+balance*hints[i];
        logits[i]=value;best=std::max(best,value);
    }
    return best;
}
#if BZ_WIDE_MATH
__attribute__((target("avx2")))
inline float scoreRowsWide(const Model& m,const State& x,const uint16_t* ids,unsigned n,float* logits,
                           const float* hints,float balance) {
    return scoreRows(m,x,ids,n,logits,hints,balance);
}
#endif
inline float predictRows(const Model& m,const State& x,const uint16_t* ids,unsigned n,float* logits,
                         const float* hints,float balance) {
#if BZ_WIDE_MATH
    if(wideMath()) return scoreRowsWide(m,x,ids,n,logits,hints,balance);
#endif
    return scoreRows(m,x,ids,n,logits,hints,balance);
}

constexpr unsigned width=5, capacity=192;
struct Search {
    static constexpr unsigned spread=8;
    State conditions[maxUnits];
    Hypothesis buffer[2][spread];
    float logits[capacity],hints[capacity];
    listener::Frame frame;
    Extension top[spread];
    alignas(16) float hidden[spread][3*H],input[spread][H],projection[spread][H];

    const listener::Model* heard{};

    // Compare only complete paths with identical syllable boundaries.
    // A strong first path carries at least twice the mass of all other
    // surviving paths combined. A close race needs support from the listener
    // across a longer span. This keeps 1-3 character local alternatives
    // in lexical order when the first path is uncertain.
    bool supports(const Model& m,Text prior,const Hypothesis* beam,unsigned count,
                  bool initials,bool extended,bool localized) const {
        if(!heard || count<2) return false;
        float others=0;
        for(unsigned i=1;i<count;++i) others+=std::exp(beam[i].value-beam[0].value);
        // An unambiguous abbreviation can have little phrase coverage.
        // Mixed input has more literal evidence. Avoid a promotion if the
        // beam's own contextual score is weak or the listener disagrees.
        if(initials && !localized && others<=.5f) return true;
        if(!initials && beam[0].value<0) return false;
        float contrast=0;
        unsigned changed=0;
        for(unsigned i=0;i<prior.size();++i) {
            auto chosen=beam[0].symbols[i];
            if(m.codepoint[chosen]==uint16_t(prior[i])) continue;
            auto old=m.id(prior[i]);
            if(old<5) return false;
            contrast+=frame.score(*heard,i,chosen)-frame.score(*heard,i,old);
            ++changed;
        }
        if(!changed) return false;
        const float floor=initials?(localized && beam[0].value<0?1.f:0.f):extended?3.f:1.f;
        if(contrast<floor*changed) return false;
        return others<=.5f || (changed>=4 && contrast>=1.5f*changed);
    }

    unsigned run(HistoryCache* cache,const Model& m,const Reading& r,Text previous,const sequence::Spoken& speech,
                 Hypothesis*& beam,const listener::Model* model,const forecast::Trace* past) {
        const History before=context(m,model,past,previous);
        const bool mostlyFull=r.initials*3<r.n;
        const float localWeight=mostlyFull?0.3f:0.16f;
        const bool assisted=model && frame.predict(*model,m,past,r.keys,r.n);
        heard=assisted?model:nullptr;
        State right;
        for(unsigned i=r.n;i--;) conditions[i]=condition(m,right,r.keys[i]);
        beam=buffer[0];
        beam[0].prefix=cache?cache->start(m,before):before.run(m);
        beam[0].projected={};
        add(beam[0].projected.v,beam[0].prefix,m.a);
        beam[0].hash=2166136261u;
        beam[0].value=0;
        unsigned size=1;
        for(unsigned pos=0;pos<r.n;++pos) {
            auto next=buffer[1-(pos&1)];
            // Give ambiguous prefixes room to branch. Completed
            // suggestions still expose at most the original five paths.
            const bool fullPair=r.groups[pos]>=32 && (!pos || r.groups[pos-1]>=32);
            const unsigned limit=pos+1==r.n || (mostlyFull && fullPair)?width:spread;
            unsigned used=0;
            auto label=r.groups[pos];
            auto ids=m.indices+m.begin[label];
            unsigned count=std::min<unsigned>(m.begin[label+1]-m.begin[label],label<32?capacity:80);
            if(assisted)
                for(unsigned i=0;i<count;++i) hints[i]=frame.score(*model,pos,ids[i]);
            for(unsigned j=0;j<size;++j) {
                const auto& parent=beam[j];
                State output;
                for(int k=0;k<H;++k)
                    output.v[k]=squash(parent.projected.v[k]+conditions[pos].v[k]);
                float best=predictRows(m,output,ids,count,logits,assisted?hints:nullptr,.38f);
                if(!std::isfinite(best) || best<=-1e9f) return 0;
                float sum=0;
                for(unsigned i=0;i<count;++i)
                    if(logits[i]>best-12.f) sum+=std::exp(logits[i]-best);
                float base=parent.value-best-std::log(sum);
                wchar_t a=pos<2?(pos?L'^':0):wchar_t(m.codepoint[parent.symbols[pos-2]]);
                wchar_t b=pos<1?L'^':wchar_t(m.codepoint[parent.symbols[pos-1]]);
                for(unsigned i=0;i<count;++i) {
                    if(logits[i]<best-7.5f) continue;
                    // Each character model clamps its score to [-7,8].
                    // Skip sparse lookups only when even the upper bound loses.
                    if(used==limit && base+logits[i]+localWeight*8.f<=top[limit-1].value) continue;
                    auto c=wchar_t(m.codepoint[ids[i]]);
                    float v=base+logits[i]+localWeight*speech.next(a,b,c);
                    if(!std::isfinite(v) || (used==limit && v<=top[limit-1].value)) continue;
                    unsigned k=std::min(used,limit-1);
                    while(k && top[k-1].value<v) {top[k]=top[k-1];--k;}
                    top[k]={v,ids[i],uint16_t(j)};
                    if(used<limit) ++used;
                }
            }
            if(!used) return 0;
            if(pos+1<r.n) while(used>1) {
                const float gap=4.6f-0.75f*std::max(0,int(used)-int(width));
                if(top[used-1].value>=top[0].value-gap) break;
                --used;
            }
            unsigned rows=0,staged=0,row[spread]{},indices[spread];
            for(unsigned k=0;k<used;++k) {
                const auto& selected=top[k];
                auto& out=next[k];
                auto& src=beam[selected.parent];
                out.value=selected.value;
                std::copy_n(src.symbols,pos,out.symbols);
                out.symbols[pos]=selected.symbol;
                if(pos+1<r.n) {
                    out.hash=(src.hash^selected.symbol)*16777619u;
                    if(cache && cache->restore(out.symbols,pos+1,out.hash,out.prefix,out.projected)) continue;
                    if(!row[selected.parent]) {
                        std::copy_n(src.prefix.v,H,input[rows]);
                        row[selected.parent]=++rows;
                    }
                    indices[staged++]=k;
                }
            }
            // The recurrent matrix is shared by siblings and read once per
            // tile of four parents. Do not recalculate cached prefixes.
            if(rows) listener::Frame::linear<false>(rows,input,m.left,hidden);
            for(unsigned i=0;i<staged;++i) {
                auto k=indices[i];
                const auto& selected=top[k];
                auto& out=next[k];
                out.prefix=beam[selected.parent].prefix;
                advancePrepared(out.prefix,m.past[selected.symbol],hidden[row[selected.parent]-1]);
                std::copy_n(out.prefix.v,H,input[i]);
            }
            if(staged) listener::Frame::linear<false>(staged,input,m.a,projection);
            for(unsigned i=0;i<staged;++i) {
                auto& out=next[indices[i]];
                std::copy_n(projection[i],H,out.projected.v);
                if(cache) cache->remember(out.symbols,pos+1,out.hash,out.prefix,out.projected);
            }
            size=used;
            beam=next;
        }
        return size;
    }
};

inline void suggest(const Lexicon& lex,Spelling raw,Text previous,std::vector<Candidate>& pool,
                    std::unique_ptr<HistoryCache>* memo,const forecast::Trace* past) {
    auto reader=lex.reader();
    auto speech=lex.spoken();
    if(!reader || !speech || !speech->writing || raw.size()<5 || raw.size()>format::maxComposition) return;
    const auto& m=*reader;
    const Candidate* anchor=nullptr;
    for(const auto& option:pool) {
        if(option.used!=raw.size() || option.corrected || !option.path) continue;
        if(!anchor || option.score>anchor->score) anchor=&option;
    }
    Reading keys;
    auto cuts=boundaries::parse(raw);
    bool uniform=raw.size()<=maxUnits && raw.find_first_of("iuv")==Spelling::npos &&
        std::count_if(raw.begin(),raw.end(),[](char c){return c=='a'||c=='e'||c=='o';})<=int(raw.size()/6);
    if(cuts.count && !cuts.paths[0].partial && cuts.paths[0].units<=maxUnits) {
        auto& cut=cuts.paths[0];
        auto marked=std::wstring(cut.spelling.begin(),cut.spelling.end());
        if(!keys.fromPath(m,raw,marked)) keys={};
    }
    if(!keys.n) {
        if(uniform) {
            for(unsigned i=0;i<raw.size();++i) if(!keys.append(m,raw.substr(i,1))) return;
        } else if(!anchor || !keys.fromPath(m,raw,anchor->path->display)) return;
    }
    const bool mostlyInitials=keys.n==keys.initials;
    if(keys.n<5 || keys.initials<2 || (keys.n!=keys.initials && keys.n<6)) return;
    auto table=speech->at(unsigned(raw.size()));
    const float base=anchor?std::clamp(anchor->score,9.2f,14.5f):10.9f;
    std::wstring text0=anchor?anchor->text:std::wstring{};
    const auto original=table.score(text0);
    const auto* joint=ranking::route(lex,text0);
    const float coverage=ranking::phrases(joint->characters,text0);
    ranking::Proposal previousPath(joint->network,text0,previous);
    const bool aligned=anchor && !anchor->exact && !anchor->record && text0.size()==keys.n &&
                       anchor->path->display==keys.display;
    auto search=std::make_unique<Search>();
    Hypothesis* beam=nullptr;
    if(memo && !*memo) *memo=std::make_unique<HistoryCache>();
    const unsigned n=search->run(memo?memo->get():nullptr,m,keys,previous,table,beam,lex.listenerModel(),past);
    for(unsigned i=0;i<n;++i) {
        std::wstring text;
        text.reserve(keys.n);
        for(unsigned j=0;j<keys.n;++j) text+=wchar_t(m.codepoint[beam[i].symbols[j]]);
        if(text==text0) continue;
        auto delta=table.score(text)-original;
        float fill=ranking::phrases(joint->characters,text)-coverage;
        ranking::Proposal alternative(joint->network,text,previous);
        auto fit=ranking::compare(previousPath,alternative,text0,text);
        float evidence=.095f*delta+.25f*fill+.14f*fit;
        float hurdle=mostlyInitials?.15f:keys.initials*3>=keys.n?.70f:1.1f;
        if(joint==lex.expandedWriting()) hurdle+=.65f;
        auto margin=std::clamp(evidence-hurdle-.64f*(beam[0].value-beam[i].value)-.24f*i,-2.1f,1.4f);
        // Retain a strongly supported lexical span (names, fixed terms)
        // even when a more conversational reading scores well in the beam.
        if(i==0 && aligned) {
            // Most of a well supported phrase may agree. Replacing a single
            // term between unchanged neighbours, or guessing its last letter,
            // then needs support from the actual differing positions. The
            // frequency of an unrelated but common substring is not enough.
            bool localized=false;
            if(base>=14.5f) {
                unsigned left=0,right=keys.n;
                while(left<right && text[left]==text0[left]) ++left;
                while(right>left && text[right-1]==text0[right-1]) --right;
                localized=right-left==1 ||
                    (left && right<keys.n && right-left<=3 && coverage>=keys.n);
            }
            if(localized || (fill>=-5.f && margin<.18f)) {
                if(search->supports(m,text0,beam,n,mostlyInitials,joint==lex.expandedWriting(),localized)) {
                    if(fill>=-5.f) margin=std::max(margin,.18f);
                } else if(localized) margin=std::min(margin,-.36f);
            }
        }
        float value=base+(i==0?std::max(margin,-.48f):std::min(-.36f,margin));
        const auto matched=std::find_if(pool.begin(),pool.end(),[&](const auto& e) {
            return e.used==raw.size() && !e.corrected && e.text==text;
        });
        if(matched!=pool.end()) {
            matched->score=std::max(matched->score,value+.12f);
            continue;
        }
        if(value<8.05f) continue;
        Candidate item{std::move(text),unsigned(raw.size()),value};
        auto path=std::make_shared<WordPath>();
        path->display=keys.display;
        item.path=std::move(path);
        pool.push_back(std::move(item));
    }
}
} // namespace baizhi::phoneme
