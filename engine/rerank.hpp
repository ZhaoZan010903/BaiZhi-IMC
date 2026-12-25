#pragma once
#include "lexicon.hpp"

namespace baizhi {
namespace ranking {
// Select one neural network for the whole beam. Probe only the sparse
// character statistics of the leading text. A short or uncertain prefix
// defaults to the dialogue model. Never advance the personal GRU here.
inline const sequence::Writing* route(const Lexicon& lex,std::wstring_view text) {
    const auto* general=lex.writing();
    const auto* extended=lex.expandedWriting();
    if(!general || !extended) return general;
    if(text.size()<6) return general;
    float gap=0;
    for(size_t i=1;i<text.size();++i) {
        auto a=i>1?text[i-2]:L'^',b=text[i-1],c=text[i];
        gap+=std::clamp(extended->characters.next(a,b,c)-general->characters.next(a,b,c),-1.5f,1.5f);
    }
    return gap>.05f*text.size()?extended:general;
}
// A supported 4–6 character span is evidence for a phrase even when
// different candidates split it into different dictionary entries.
// Count only the strongest overlapping length at each start position.
inline float phrases(const sequence::Extended& model,std::wstring_view text) {
    float score=0;
    for(size_t start=0;start+4<=text.size();++start) {
        float strongest=0;
        for(unsigned n=4;n<=6 && start+n<=text.size();++n) {
            const auto key=sequence::Usage::phrase(text.substr(start,n));
            strongest=std::max(strongest,model.gains.lookup(key)*(1.f+.1f*(n-4))/12.f);
        }
        score+=strongest;
    }
    return score;
}
// A candidate is a hypothesis, never a new input to the user's recurrent
// network. Only differences and their immediate neighbours need a pass.
struct Proposal {
    using Text=std::wstring_view;
    const BzpNet& net;
    size_t length;
    uint16_t tokens[format::maxComposition+2*BZP_RADIUS]{};
    float logits[format::maxComposition];
    bool ready[format::maxComposition]{};
    Proposal(const BzpNet& table,Text text,Text previous):net(table),length(text.size()) {
        auto* chars=tokens+BZP_RADIUS;
        const auto n=std::min<size_t>(previous.size(),BZP_RADIUS);
        for(size_t i=0;i<n;++i) chars[-1-int(i)]=bzp_id(&net,previous[previous.size()-1-i]);
        if(n<BZP_RADIUS) chars[-1-int(n)]=BZP_START;
        for(size_t i=0;i<length;++i) chars[i]=bzp_id(&net,text[i]);
        chars[length]=BZP_STOP;
    }
    float logit(size_t pos) {
        if(!ready[pos]) {
            auto p=tokens+BZP_RADIUS+pos;
            BzpHidden h;
            bzp_hidden(&net,p,&h);
            logits[pos]=*p?std::clamp(bzp_logit(&net,&h,*p)-2.75f,-5.f,4.f):0.f;
            ready[pos]=true;
        }
        return logits[pos];
    }
};
inline float compare(Proposal& best,Proposal& other,std::wstring_view a,std::wstring_view b) {
    size_t start=0,na=a.size(),nb=b.size();
    while(start<na && start<nb && a[start]==b[start]) ++start;
    while(start<na && start<nb && a[na-1]==b[nb-1]) {--na;--nb;}
    if(start==na && start==nb) return 0;
    float delta=0;
    if(start) delta+=.22f*(other.logit(start-1)-best.logit(start-1));
    if(na<a.size()) delta+=.22f*(other.logit(nb)-best.logit(na));
    if(na==nb) {
        for(size_t j=start;j<na;++j) {
            float scale=a[j]==b[j]?.14f:1.f;
            delta+=scale*(other.logit(j)-best.logit(j));
        }
        return std::clamp(delta,-12.f,12.f);
    }
    // Different syllable splits can yield different lengths. Keep the
    // length of a proposed conversion from becoming a reward on its own.
    for(size_t j=start;j<na;++j) delta-=best.logit(j);
    for(size_t j=start;j<nb;++j) delta+=other.logit(j);
    return .45f*std::clamp(delta,-6.f,6.f);
}
}
template<typename Path,typename Render>
inline void rerank(const Lexicon& lex, Path* paths, unsigned count, Render getText,
                   bool mixed, std::wstring_view previous={},unsigned keys=0) {
    auto* model=lex.writing();
    if(!model || count<2) return;
    auto original=getText(paths[0]);
    if(original.size()<4 || original.size()>format::maxComposition) return;
    model=ranking::route(lex,original);
    // Short acronyms offer very little context. Keep their established
    // phrase and user priors dominant until enough of the sentence exists.
    const float influence=keys==original.size() && keys<=12?.10f:
                          mixed?(original.size()<=5?.10f:original.size()<=10?.39f:.54f):
                                 (original.size()<=5?.24f:original.size()<=10?.52f:.72f);
    const auto prior=ranking::phrases(model->characters,original);
    const float spanWeight=keys==original.size() && keys<=8?.25f:1.f;
    ranking::Proposal best(model->network,original,previous);
    const auto reference=paths[0].score;
    for(unsigned i=1;i<count && i<24;++i) {
        if(paths[i].score<reference-12.f) break;
        auto candidate=getText(paths[i]);
        if(candidate.size()<3 || candidate.size()>format::maxComposition) continue;
        ranking::Proposal other(model->network,candidate,previous);
        auto delta=ranking::phrases(model->characters,candidate)-prior;
        paths[i].score+=std::clamp(spanWeight*delta,-5.f,5.f)+
                        influence*ranking::compare(best,other,original,candidate);
    }
    // Stable insertion sort is allocation-free for the short final beam.
    for(unsigned i=1;i<count;++i) {
        auto item=paths[i];unsigned j=i;
        while(j && paths[j-1].score<item.score) {paths[j]=paths[j-1];--j;}
        paths[j]=item;
    }
}
}
