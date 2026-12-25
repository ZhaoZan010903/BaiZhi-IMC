#pragma once
#include <bit>
#include "correction.hpp"

namespace baizhi::correction {

// One-edit lattice. A proposed edit must span two verified runs of complete
// syllables. The prefix and suffix costs are built once, and only a small
// shortlist of edits can enter the ordinary sentence decoder.
template<class Spelling,class Decode>
void sentenceRepairs(const Lexicon& lex,const Spelling& c,const bool* reachable,
                     std::vector<Candidate>& pool,const std::string_view* neighbours,Decode decode) {
    constexpr unsigned limit=format::maxComposition;
    if(c.n<12 || c.n>limit || c.n!=c.raw[c.n] || !lex.spoken())return;
    const Candidate* literal=nullptr;
    float direct=0;
    for(auto& item:pool) {
        if(item.used!=c.n)continue;
        if(item.corrected) {
            if(item.record && !item.correctedTail && item.score>=10.5f)return;
            if(item.record)direct=std::max(direct,item.score);
            continue;
        }
        if(!literal || item.score>literal->score)literal=&item;
    }
    if(literal && literal->record && literal->score>=11 && oneInitial(lex,*literal,c.key))return;
    const bool intact=reachable[c.n];
    unsigned first=c.n;
    while(first && !reachable[first]) --first;
    if(!intact && first+2>=c.n && c.prefix[first]==int(c.n-first))return;
    constexpr unsigned inf=0xffff;
    unsigned left[limit+1],right[limit+1];
    uint8_t before[limit+1]{},after[limit+1]{};
    std::fill_n(left,c.n+1,inf);
    std::fill_n(right,c.n+1,inf);
    left[0]=right[c.n]=0;
    auto cost=[](unsigned len){ return 4u+unsigned(len==1)*2u; };
    for(unsigned i=0;i<c.n;++i)if(reachable[i])
        for(auto bits=c.exact[i];bits;bits&=bits-1) {
            unsigned len=std::countr_zero(bits);
            if(left[i+len]>left[i]+cost(len)) {
                left[i+len]=left[i]+cost(len);
                before[i+len]=uint8_t(len);
            }
        }
    for(int i=int(c.n)-1;i>=0;--i)
        for(auto bits=c.exact[i];bits;bits&=bits-1) {
            unsigned len=std::countr_zero(bits);
            if(right[i]>right[i+len]+cost(len)) {
                right[i]=right[i+len]+cost(len);
                after[i]=uint8_t(len);
            }
        }
    unsigned last=0;
    while(last<c.n && right[last]==inf)++last;
    if(!intact && last>first+15)return;
    // A typo can accidentally form a valid but very sparse syllable.
    // Consider only internal sounds in a weak, fully spelled sentence.
    // Their repairs need independent word and language-model evidence,
    // and are offered strictly below the literal reading.
    std::array<bool,limit> sparse{};
    if(intact && literal && !literal->exact && literal->score<=11.5f && literal->path) {
        auto& reading=literal->path->display;
        unsigned offset=0;
        for(size_t p=0;p<reading.size();) {
            auto end=reading.find(L'\'',p);
            if(end==reading.npos)break;
            const auto width=unsigned(end-p);
            if(!width || width>6 || offset+width>=c.n)break;
            if(offset && width>=2 && (c.exact[offset]&(1u<<width))) {
                unsigned count=0;
                float high=0;
                lex.visit(format::Full,c.key.substr(offset,width),[&](Hit hit){
                    if(hit.count==1){++count;high=std::max(high,hit.weight);}
                    return count<5 && high<17.f;
                });
                if(count && count<5 && high<17.f)
                    std::fill_n(sparse.begin()+offset,width,true);
            }
            offset+=width;
            p=end+1;
        }
    }
    enum Kind { Repeat, Swap, Neighbour, Extra, Missing, Kinds };
    struct Choice {
        float merit;
        unsigned at,removed,added;
        char ch;
    };
    constexpr unsigned beam=6;
    Choice best[Kinds][beam];
    unsigned counts[Kinds]{};
    std::string guess(c.key);
    guess.reserve(c.n+1);
    auto propose=[&](Kind k,unsigned at,unsigned removed,unsigned added,char ch) {
        if(c.n+added-removed>limit)return;
        unsigned shape=inf,head=at,tail=at+removed;
        auto span=[&](unsigned i,unsigned j,unsigned price) {
            if(price<shape) {shape=price;head=i;tail=j;}
        };
        auto endEdit=at+removed;
        if(!added && reachable[at] && right[endEdit]!=inf)shape=left[at]+right[endEdit];
        const unsigned start=at>6?at-6:0;
        for(unsigned begin=start;begin<=at;++begin) {
            if(!reachable[begin] || begin>=guess.size())continue;
            unsigned bits;
            lex.prefixes(std::string_view(guess).substr(begin),bits);
            for(;bits;bits&=bits-1) {
                unsigned len=std::countr_zero(bits),end=begin+len;
                if(end>=at+added) {
                    auto next=end+removed-added;
                    span(begin,next,left[begin]+cost(len)+right[next]);
                } else if(added==2 && end==at+1) {
                    // The two swapped letters may belong to different sounds.
                    unsigned next;
                    lex.prefixes(std::string_view(guess).substr(end),next);
                    for(;next;next&=next-1) {
                        unsigned step=std::countr_zero(next);
                        span(begin,end+step,left[begin]+cost(len)+cost(step)+right[end+step]);
                    }
                }
            }
        }
        if(shape==inf)return;
        if(intact && k!=Repeat && (shape>left[c.n] || (shape==left[c.n] && k!=Neighbour)))return;
        float merit=-.5f*shape;
        if(k==Extra && reachable[at] && right[endEdit]!=inf)merit-=1.f;
        if(k==Missing && (ch=='a'||ch=='e'||ch=='i'||ch=='o'||ch=='u'))merit+=.4f;
        if(k==Missing && ch==c.key[at])merit+=.8f;
        // Prefer repairs that join neighbouring sounds into a known
        // multi-character word. Only the words touching the edit matter.
        const std::string_view text=guess;
        float value=0;
        auto phrase=[&](unsigned begin,unsigned end) {
            const auto key=text.substr(begin,end+added-removed-begin);
            if(key.size()<3)return;
            lex.visit(format::Full,key,[&](Hit hit) {
                if(hit.count>1)value=std::max(value,hit.weight-8.f);
                return false;
            });
        };
        const auto prev=head-before[head],next=tail+after[tail];
        if(prev<head)phrase(prev,tail);
        if(next>tail)phrase(head,next);
        if(next>tail && prev<head)phrase(prev,next);
        if(intact && k==Neighbour && value<6.f)return;
        merit+=.4f*std::min(value,8.f);
        auto& row=best[k];
        auto& size=counts[k];
        if(size==beam && row[size-1].merit>=merit)return;
        auto pos=std::min(size,beam-1);
        while(pos && row[pos-1].merit<merit){row[pos]=row[pos-1];--pos;}
        row[pos]={merit,at,removed,added,ch};
        if(size<beam)++size;
    };
    const unsigned low=!intact && last>7?last-7:0;
    const unsigned high=std::min(c.n-1,first+6);
    for(unsigned i=low;i<=high;++i) {
        char ch=c.key[i];
        if(ch<'a'||ch>'z')return;
        if(i && ch==c.key[i-1]) {
            guess.erase(i,1);propose(Repeat,i,1,0,0);guess=c.key;
        }
        if(i+1<c.n && ch!=c.key[i+1]) {
            std::swap(guess[i],guess[i+1]);
            propose(Swap,i,2,2,0);
            std::swap(guess[i],guess[i+1]);
        }
        bool adjacent=(i && neighbours[ch-'a'].find(c.key[i-1])!=std::string_view::npos) ||
            (i+1<c.n && neighbours[ch-'a'].find(c.key[i+1])!=std::string_view::npos);
        if(adjacent && (!i || ch!=c.key[i-1]) && (i+1==c.n || ch!=c.key[i+1])) {
            guess.erase(i,1);propose(Extra,i,1,0,0);guess=c.key;
        }
        if(intact && !sparse[i])continue;
        if(intact || !(reachable[i] && right[i+1]!=inf)) {
            for(char n:neighbours[ch-'a']) {
                guess[i]=n;
                propose(Neighbour,i,1,1,n);
            }
            guess[i]=ch;
        }
        if(!intact && c.n<limit) {
            guess.insert(i,1,'a');
            for(char n:std::string_view("aeiouvnghrbcdfjklmpqstwxyz")) {
                if(i && n==c.key[i-1])continue;
                guess[i]=n;
                propose(Missing,i,0,1,n);
            }
            guess=c.key;
        }
    }
    auto evidence=[&](std::wstring_view text) {
        return lex.spoken()->score(text)+.4f*lex.model()->inside(text)/sequence::quant-2.5f*text.size();
    };
    struct Hypothesis {std::string key;float score=-10000;Kind kind{};unsigned at{};Candidate candidate;};
    Hypothesis chosen,alternate;
    constexpr float prior[Kinds]={8.f,2.6f,3.4f,.9f,.2f};
    unsigned attempts=0;
    std::vector<Candidate> paths;
    constexpr unsigned maximum[Kinds]={4,2,5,3,2};
    const unsigned budget=c.n>72?2:c.n>48?3:6;
    unsigned offset[Kinds]{};
    for(;;) {
        if(attempts>=budget)break;
        Kind winner=Kinds;
        float top=-10000;
        for(unsigned k=0;k<Kinds;++k)if(offset[k]<counts[k] && offset[k]<maximum[k]) {
            float price=best[k][offset[k]].merit+prior[k]-.9f*offset[k];
            if(price>top){winner=Kind(k);top=price;}
        }
        if(winner==Kinds)break;
        const auto& edit=best[winner][offset[winner]++];
        guess=c.key;
        if(edit.added==2)std::swap(guess[edit.at],guess[edit.at+1]);
        else guess.replace(edit.at,edit.removed,edit.added,edit.ch);
        ++attempts;
        paths.clear();
        decode(guess,paths);
        for(auto& item:paths) {
            if(item.used!=guess.size() || item.text.size()<4)continue;
            auto quality=evidence(item.text)+prior[winner]+.35f*std::min(15.f,item.score)+.6f*edit.merit;
            if(quality>chosen.score) {
                alternate=std::move(chosen);
                chosen={guess,quality,winner,edit.at,std::move(item)};
            } else if(quality>alternate.score && chosen.candidate.text!=item.text)
                alternate={guess,quality,winner,edit.at,std::move(item)};
            break;
        }
        if(!intact && !chosen.key.empty() && winner==Repeat && counts[Repeat]==1 &&
           (!literal || evidence(chosen.candidate.text)>evidence(literal->text)+4))break;
    }
    if(chosen.key.empty())return;
    // Check whether shortening restored a familiar word across the
    // affected boundary. This distinguishes e.g. two initials for a
    // common term from the spurious initials produced by a mistyped vowel.
    unsigned initial=c.n,sounds=0;
    std::array<unsigned,limit+1> positions{};
    std::array<char,limit> initials{};
    std::array<bool,limit> brief{};
    if(!intact && literal) {
        // The light mixed-spelling decoder can return text without a
        // WordPath. Preserve initials in that path as well.
        std::wstring fallback;
        std::wstring_view read;
        if(literal->path)read=literal->path->display;
        if(read.empty()){fallback=spaced(lex,c.key);read=fallback;}
        unsigned pos=0;
        for(size_t i=0;i<read.size() && sounds<limit;) {
            auto end=read.find(L'\'',i);
            if(end==read.npos)end=read.size();
            auto part=read.substr(i,end-i);
            if(part.empty() || pos+part.size()>c.n)break;
            initials[sounds]=c.key[pos];
            brief[sounds]=(part.size()==1 && part.find_first_of(L"aeo")==part.npos) ||
                part==L"zh" || part==L"ch" || part==L"sh";
            if(brief[sounds] && reachable[pos] && right[pos+part.size()]!=inf)initial=pos;
            pos+=unsigned(end-i);
            positions[++sounds]=pos;
            i=end+1;
        }
    }
    const float original=literal?evidence(literal->text):0;
    const float base=literal?literal->score:0;
    const bool exact=literal && literal->exact;
    const std::wstring existing=literal?literal->text:std::wstring{};
    auto support=[&](unsigned at,bool consecutive) {
        float result=0;
        if(sounds!=existing.size())return result;
        for(unsigned i=0;i+1<sounds;++i) {
            if(!brief[i] && !brief[i+1])continue;
            if(consecutive && !(brief[i] && brief[i+1]))continue;
            if(at<positions[i] || at>positions[i+2])continue;
            auto word=std::wstring_view(existing).substr(i,2);
            unsigned seen=0;
            lex.visit(format::Short,{initials.data()+i,2},[&](Hit h){
                if(h.text==word) {
                    result=std::max(result,h.weight);
                    return false;
                }
                return ++seen<20;
            });
        }
        return result;
    };
    auto suggest=[&](Hypothesis& h,bool second) {
        auto& item=h.candidate;
        if(h.key.empty() || item.text==existing)return;
        const float quality=evidence(item.text);
        const float gain=base?quality-original:100.f;
        bool strong=!exact && !second;
        if(intact) {
            if(gain<4 && h.kind!=Repeat)return;
            if(h.kind==Repeat && gain<4.f) {
                // In a doubled syllable the repeated consonant belongs
                // to both words (e.g. gang'gang), not to a typing error.
                for(unsigned len=2;len<=6 && len<=h.at && h.at+len<=c.n;++len) {
                    if((c.exact[h.at-len] & c.exact[h.at] & (1u<<len)) &&
                        c.key.substr(h.at-len,len)==c.key.substr(h.at,len))return;
                }
            }
            strong&=h.kind!=Neighbour && gain>(h.kind==Repeat?7.f:14.f);
        } else if(base) {
            strong&=gain+prior[h.kind]>4.f;
            if(strong && base>=12.f && item.text.size()<existing.size()) {
                auto weight=support(h.at,h.kind==Neighbour);
                if(h.kind==Repeat && (weight>=17.f || (base>=14.f && gain<1.f)))
                    strong&=lex.spoken()->score(item.text)>lex.spoken()->score(existing);
                if(h.kind==Neighbour && weight>=18.f)strong=false;
                if(h.kind==Extra && weight>=16.f)strong&=gain>=13.f;
                if(h.kind==Extra && reachable[h.at] && right[h.at+1]!=inf)strong=false;
            }
            if(initial!=c.n && h.kind!=Repeat) {
                if(gain < -5.f || (h.kind==Extra && gain<2.f))return;
                if(h.at==initial || (h.kind==Missing && h.at==initial+1))strong&=gain>=9.f;
            }
        }
        auto path=std::make_shared<WordPath>();
        if(item.path && !item.path->display.empty())path->display=item.path->display;
        else path->display=spaced(lex,h.key);
        item.path=std::move(path);
        item.used=c.n;
        item.record=0;
        item.corrected=true;
        item.exact=false;
        if(second)item.score=base?std::clamp(base-1.25f,8.05f,12.9f):11.f;
        else if(base) {
            item.score=std::clamp(base+(strong?.7f:-.8f),8.05f,15.7f);
            if(!strong && initial!=c.n && h.kind!=Neighbour && h.kind!=Repeat)item.score=std::min(item.score,9.75f);
        }
        else item.score=std::clamp(13.f+.6f*quality/item.text.size(),10.f,16.f);
        if(intact && base>=12.f && gain<0.f)item.score=std::min(item.score,9.75f);
        if(!strong && base && h.kind==Neighbour && !intact && gain>3.f)
            item.score=std::max(item.score,base-.6f);
        if(!strong && direct>0)item.score=std::min(item.score,direct-.5f);
        pool.push_back(std::move(item));
    };
    suggest(chosen,false);
    suggest(alternate,true);
}

} // namespace baizhi::correction
