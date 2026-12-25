#pragma once
#include "lexicon.hpp"

namespace baizhi::correction {
inline constexpr std::string_view nearby[] = {
    "qwsz","vghn","xdfv","serfcx","wrsd","drtgvc","ftyhbv",
    "gyujnb","uojk","huikmn","jiolm","kop","njk","bhjm",
    "ipkl","ol","wa","etdf","awedxz","ryfg","yihj","cfgb",
    "qeas","zsdc","tugh","asx"
};
// A single initial among complete syllables is common in intentional
// abbreviations. A word merely sharing several short prefixes is weaker.
inline bool oneInitial(const Lexicon& lex,const Candidate& item,std::string_view raw) {
    if(!item.record || item.text.size()<2 || item.text.size()>12)return false;
    const auto py=lex.pronunciation(item.record,item.text);
    const auto letters=py.size()-std::count(py.begin(),py.end(),L'\'');
    if(letters<=raw.size())return false;
    const size_t gap=letters-raw.size();
    size_t pos=0;
    bool prefix=true,shortened=false;
    for(size_t i=0;i<py.size();) {
        auto end=py.find(L'\'',i);
        if(end==py.npos)end=py.size();
        auto matches=[&](size_t offset) {
            return offset+end-i<=raw.size() && std::equal(py.begin()+i,py.begin()+end,raw.begin()+offset);
        };
        // Keep both possibilities when a full syllable coincides with
        // an initial followed by the start of the next syllable.
        shortened=(shortened && matches(pos-gap)) ||
            (prefix && end-i==gap+1 && pos<raw.size() && py[i]==raw[pos]);
        prefix=prefix && matches(pos);
        if(!prefix && !shortened)return false;
        pos+=end-i;
        i=end+1;
    }
    return shortened;
}

inline void balance(const Lexicon& lex,std::string_view raw,std::vector<Candidate>& pool,
                    size_t begin,bool fallback) {
    if(fallback || raw.size()<3 || begin==pool.size())return;
    const Candidate* literal=nullptr,*composed=nullptr;
    Candidate* fix=nullptr;
    for(size_t i=0;i<pool.size();++i) {
        auto& item=pool[i];
        if(item.used!=raw.size()) continue;
        if(item.exact)return;
        if(item.corrected) {
            if(i>=begin && (!fix || item.score>fix->score)) fix=&item;
            continue;
        }
        if(item.record) {
            if(!literal || item.score>literal->score) literal=&item;
        } else if(item.path && (!composed || item.score>composed->score)) composed=&item;
    }
    if(!fix || !fix->record)return;
    const auto* spoken=lex.spoken();
    // A bounded prior for competing edit hypotheses. Reuse the winning
    // score to avoid changing the threshold against genuine spellings.
    if(spoken && fix->text.size()>=2) {
        auto evidence=[&](const Candidate& item) {
            return item.score+.15f*(spoken->score(item.text)-2.f*item.text.size());
        };
        Candidate* preferred=fix;
        float best=evidence(*fix)+.2f;
        for(size_t i=begin;i<pool.size();++i) {
            auto& item=pool[i];
            if(!item.corrected || item.text.size()<fix->text.size() || item.score<fix->score-1.4f) continue;
            auto quality=evidence(item);
            if(quality>best) {
                preferred=&item;
                best=quality;
            }
        }
        if(preferred!=fix) {
            std::swap(preferred->score,fix->score);
            if(preferred->score==fix->score)preferred->score+=.01f;
            fix=preferred;
        }
    }
    // A common mixed-spelling dictionary word shouldn't lose a syllable
    // just because the shorter code happens to map to a frequent word.
    if(literal && literal->score>=11.0f && fix->score>literal->score &&
       fix->score-literal->score<2.f && literal->text.size()>=fix->text.size() &&
       oneInitial(lex,*literal,raw)){
        for(size_t i=begin;i<pool.size();++i)
            if(pool[i].corrected)pool[i].score=std::min(pool[i].score,literal->score-.4f);
        return;
    }
    // A single edit should compete with a long run of unrelated initials,
    // especially when the typo causes spurious new syllables in the result.
    if(fix->score<10.5f || fix->text.size()<2)return;
    if(literal && literal->score>=fix->score){
        if(!spoken || literal->text.size()<=fix->text.size()+1 || literal->score>fix->score+1.f ||
           spoken->score(literal->text)+8>spoken->score(fix->text))return;
        fix->score=literal->score+.4f;
    }
    if(!composed || fix->score>=composed->score)return;
    const auto& shown=composed->path->display;
    unsigned shortCount=0;
    for(size_t i=0;i<shown.size();) {
        auto end=shown.find(L'\'',i);if(end==shown.npos) end=shown.size();
        if(end==i+1) ++shortCount;
        i=end+1;
    }
    if(!shortCount)return;
    const float support=spoken?spoken->score(fix->text)-spoken->score(composed->text):0.f;
    if(shortCount==1 && support<4.f)return;
    float gain=(shortCount>=2?2.8f:1.5f)+std::clamp(.15f*support,-.7f,2.f);
    if(fix->score+gain>composed->score)fix->score=composed->score+.4f;
}
} // namespace baizhi::correction
