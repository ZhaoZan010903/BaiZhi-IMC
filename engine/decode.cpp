#include "lexicon.hpp"
#include "context.hpp"
#include "adaptive.hpp"
#include "sentence.hpp"
#include <bit>

namespace qing {
using namespace format;
namespace {
constexpr float invalid = -10000;
struct Path { std::wstring text; float score = invalid; };
struct Code {
    std::string key;
    unsigned raw[maxInput+1]{};
    bool split[maxInput+1]{};
    unsigned exact[maxInput+1]{};
    int prefix[maxInput+1]{};
    unsigned n{};
    Code(const Lexicon& lex, std::string_view input) {
        for (unsigned j = 0; j < input.size(); ++j) {
            if (input[j] == '\'') split[n] = true;
            else { key += input[j]; ++n; }
            raw[n] = j+1;
        }
        for (unsigned i = 0; i < n; ++i) {
            unsigned limit = i+1;
            while (limit < n && !split[limit] && limit-i < 7) ++limit;
            prefix[i] = lex.prefixes(std::string_view(key).substr(i, limit-i), exact[i]);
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
struct Parse {
    uint8_t ends[sentence::limit]{};
    uint8_t count{};
    float cost{};
};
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
void join_mixed(const Lexicon& lex, const Code& c, const Parse& p, const char* key,
                std::vector<Candidate>& out) {
    Path suffix[13];
    suffix[p.count].score = 0;
    for (int i=p.count-1; i>=0; --i) {
        unsigned start = i ? p.ends[i-1] : 0;
        bool allFull = true;
        for (int j=i; j < p.count && j < i+7; ++j) {
            auto token = j ? p.ends[j-1] : 0;
            allFull &= (c.exact[token] & (1u << (p.ends[j]-token))) != 0;
            if (suffix[j+1].score == invalid || (i==0 && j+1==p.count)) continue;
            auto code = allFull ? std::string_view(c.key).substr(start,p.ends[j]-start)
                                : std::string_view(key+i,j-i+1);
            lex.visit(allFull ? Full : Short, code, [&](Hit h) {
                if (h.count != j-i+1) return true;
                unsigned a = start;
                for (int k = i; k<=j; ++k) {
                    auto part = lex.syllable(h.ids[k-i]);
                    auto size = p.ends[k]-a;
                    if (std::strncmp(part,c.key.data()+a,size)) return true;
                    if ((c.exact[a] & (1u << size)) && std::strlen(part)!=size) return true;
                    a = p.ends[k];
                }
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

// Search a limited number of alternative words at each syllable boundary.
// The key spans always refer to the actual input, including mixed initials.
void join_sentence(const Lexicon& lex,const Code& c,const Parse& p,const char* initials,
                   const Preferences& prefs,const Habits& habits,std::wstring_view previous,
                   std::vector<Candidate>& out) {
    sentence::Endings ends[sentence::limit+1]{};
    ends[0].offer({nullptr,previous,0});
    const std::string_view letters=c.key;
    for (int i=0;i<p.count;++i) {
        if (!ends[i].count) continue;
        unsigned start=i ? p.ends[i-1] : 0;
        bool allFull=true;
        for (int j=i;j<p.count && j<i+7;++j) {
            unsigned token=j ? p.ends[j-1] : 0;
            allFull &= bool(c.exact[token] & (1u << (p.ends[j]-token)));
            if (i==0 && j+1==p.count) continue;
            auto typed=letters.substr(start,p.ends[j]-start);
            auto code=allFull ? typed : std::string_view(initials+i,j-i+1);
            unsigned hits=0,visits=0;
            lex.visit(allFull ? Full : Short,code,[&](Hit h){
                if (++visits>128) return false;
                if (h.count!=j-i+1) return true;
                unsigned a=start;
                for (int k=i;k<=j;++k) {
                    const auto part=lex.syllable(h.ids[k-i]);
                    const auto size=p.ends[k]-a;
                    if (std::strncmp(part,c.key.data()+a,size)) return true;
                    if ((c.exact[a]&(1u<<size)) && std::strlen(part)!=size) return true;
                    a=p.ends[k];
                }
                float value=h.weight-(h.count==1 ? 31.f : 26.3f);
                if (h.text==L"吧" && j+1==p.count && typed=="ba") value+=3.f;
                // Avoid amplifying ordinary single-key frequency in a sentence.
                if (h.count>1) value+=prefs.bonus(typed,h.text)*0.65f;
                for (unsigned k=0;k<ends[i].count;++k) {
                    auto& base=ends[i].path[k];
                    auto score=base.score+value+sentence::relation(base.word,h.text);
                    if (!allFull && h.count>1)
                        score+=std::min(6.f,habits.boost(typed,h.text,base.word)*0.55f);
                    ends[j+1].offer({&base,h.text,score});
                }
                return ++hits < (allFull ? 2u : 10u);
            });
        }
    }
    const auto& last=ends[p.count];
    if (last.count) {
        const auto& best=last.path[0];
        const bool manual=c.raw[c.n]!=c.n;
        auto score=manual ? 8.1f : std::clamp(best.score+23.f,10.5f,16.f);
        out.push_back({sentence::materialize(best),c.raw[c.n],score});
        if (!manual && p.count>=7 && last.count>1 && last.path[1].score>=best.score-1.25f &&
            last.path[1].prev==best.prev && last.path[1].word.size()>1)
            out.push_back({sentence::materialize(last.path[1]),c.raw[c.n],score-1.6f});
    }
    if (c.raw[c.n]!=c.n || p.count<5) return;
    // Allow "线上k..." to offer "线上开会" as soon as the final word starts.
    // The caller de-duplicates this with any exact conversion. A short
    // completion stays below a fully spelt result.
    for (int i=p.count-1;i>=std::max(2,int(p.count)-3);--i) {
        if (!ends[i].count) continue;
        auto key=letters.substr(p.ends[i-1]);
        auto& base=ends[i].path[0];
        auto tail=sentence::complete(base.word,key);
        if (tail.empty()) continue;
        auto text=sentence::materialize(base);
        text+=tail;
        out.push_back({std::move(text),c.raw[c.n],10.7f});
        break;
    }
}

void mixed(const Lexicon& lex, const Code& c, std::vector<Candidate>& out,
           const Preferences& prefs,const Habits& habits,std::wstring_view previous,bool longSentences) {
    if (!longSentences && c.n>48) return;
    // No syllable in the dictionary exceeds seven letters. Recycle older
    // rows so the larger limit uses less stack than the 0.7.0 lattice.
    Beam states[8]{};
    states[0].offer({});
    for (unsigned i = 0; i < c.n; ++i) {
        auto& row=states[i%8];
        for (unsigned k=0; k<row.n; ++k) {
            auto path = row.paths[k];
            if (path.count == (longSentences ? sentence::limit : 12)) continue;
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
    for (unsigned i=0; i<final.n; ++i) {
        auto& p = final.paths[i];
        char key[sentence::limit]{};
        unsigned start=0;
        bool partial=false;
        for (unsigned k=0; k<p.count; ++k) {
            key[k] = c.key[start];
            partial |= !(c.exact[start] & (1u << (p.ends[k]-start)));
            start = p.ends[k];
        }
        if (!partial) continue;
        unsigned taken = 0;
        if (p.count<=12) lex.visit(Short, {key, p.count}, [&](Hit h) {
            if (h.count != p.count) return true;
            unsigned a = 0;
            for (int j=0; j<h.count; ++j) {
                if (std::strncmp(lex.syllable(h.ids[j]), c.key.data()+a, p.ends[j]-a)) return true;
                a = p.ends[j];
            }
            float score = h.weight - (h.count == 1 ? 5.f : 0.f) - p.cost * 0.6f - 2.8f;
            out.push_back({std::wstring(h.text), c.raw[c.n], score,h.record});
            return ++taken < (i ? 8u : 45u);
        });
        if (!taken && !i && p.count>=3) {
            if (longSentences && p.count>=4) join_sentence(lex,c,p,key,prefs,habits,previous,out);
            else join_mixed(lex,c,p,key,out);
        }
    }
}

// Only touch the mapped word index for edits which can still be split into
// whole syllables. The spelling trie is already resident in the Lexicon.
void corrections(const Lexicon& lex, const Code& c, const bool* reachable,
                 std::vector<Candidate>& out, bool typos, bool fuzzy,const Context* prior=nullptr) {
    if (c.n < 3 || c.n > 22 || c.split[0] || c.split[c.n] ||
        c.key.find_first_of("aeiouv") == std::string::npos) return;

    // At bit k, starts[i] denotes a reachable prefix ending k letters before i.
    unsigned starts[23]{1};
    for (unsigned i=1;i<=c.n;++i)
        starts[i]=((starts[i-1]<<1) | unsigned(reachable[i])) & 127u;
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
    std::string guess=c.key;
    unsigned budget=c.n<=13 ? 96 : 48;
    // Replace [at,at+remove) by 'added' letters. Any valid parse consists of
    // an untouched prefix, the affected syllable(s) and an untouched suffix.
    auto probe = [&](unsigned at, unsigned remove, unsigned added, float penalty) {
        const unsigned suffix=(ends >> (at+remove)) & 127u;
        if (!budget || !suffix) return;
        bool valid = !added && reachable[at] && (suffix & 1u);
        for (unsigned mask=starts[at]; !valid && mask; mask &= mask-1) {
            unsigned offset=std::countr_zero(mask), complete;
            lex.prefixes(std::string_view(guess).substr(at-offset),complete);
            valid = (complete & (suffix << (offset+added))) != 0;
            // A transposition can straddle two syllables, e.g. n(hi)ao → ni hao.
            if (!valid && added==2 && (complete & (1u << (offset+1)))) {
                lex.prefixes(std::string_view(guess).substr(at+1),complete);
                valid = (complete & (suffix << 1)) != 0;
            }
        }
        if (!valid) return;
        --budget;
        unsigned seen=0;
        const bool contextual=prior && !prior->empty() && guess.size()<=7;
        lex.visit(Full, guess, [&](Hit h) {
            if (separated && !respectsBreaks(h,at,remove,added)) return true;
            // Look past the top three homophones only to recover a known
            // continuation such as 邮 + xiamg -> 箱. Three-letter neighbours
            // require the same evidence; they are too noisy in isolation.
            float score=h.weight - (h.count==1 ? 5.f : 0.f) - penalty - seen*0.8f;
            ++seen;
            bool extra=seen>3 || score<8.f || (c.n==3 && remove==1 && added==1);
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
        if (repeated || c.n>=4) {
            bool sound = i && ((ch=='g' && c.key[i-1]=='n') ||
                (ch=='h' && (c.key[i-1]=='z' || c.key[i-1]=='c' || c.key[i-1]=='s')));
            if (!(sound && !repeated ? fuzzy : typos)) continue;
            guess.erase(i,1);
            probe(i,1,0,repeated ? 4.f : sound ? 4.8f : 5.f);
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
    static constexpr std::string_view nearby[] = {
        "qwsz","vghn","xdfv","serfcx","wrsd","drtgvc","ftyhbv",
        "gyujnb","uojk","huikmn","jiolm","kop","njk","bhjm",
        "ipkl","ol","wa","etdf","awedxz","ryfg","yihj","cfgb",
        "qeas","zsdc","tugh","asx"
    };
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
            if (!starts[i] || !((ends>>i)&127u)) continue;
            if (letters==initials && (!reachable[i] ||
                std::string_view("aeiouvh").find(c.key[i])==std::string_view::npos)) continue;
            guess.insert(i,1,'a');
            for (char ch:letters) {
                bool sound=i && ((ch=='g' && c.key[i-1]=='n' && ch!=c.key[i]) ||
                    (ch=='h' && (c.key[i-1]=='z'||c.key[i-1]=='c'||c.key[i-1]=='s')));
                if (!(sound ? fuzzy : typos)) continue;
                if (i && !c.split[i] && ch==c.key[i-1]) continue; // Same edit as before the run.
                guess[i]=ch;
                bool doubled = ch==c.key[i] && (ch=='g'||ch=='n');
                probe(i,0,1,doubled ? 3.f : 5.2f);
            }
            guess=c.key;
        }
    }
}
}

static std::wstring spaced(const Code&);

std::wstring correctedReading(const Lexicon& lex, const Candidate& candidate) {
    return candidate.corrected ? lex.pronunciation(candidate.record, candidate.text) : std::wstring{};
}

std::wstring candidateReading(const Lexicon& lex, const Candidate& candidate, std::string_view raw) {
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

std::vector<Candidate> decode(const Lexicon& lex, const Preferences& prefs, const Habits& habits,
                              std::string_view input, std::wstring_view previous, std::wstring* reading,
                              bool typoCorrections, bool fuzzy, bool longSentences,
                              std::string_view priorReading,const AdaptiveRanker* model) {
    if (!lex || input.empty() || input.size() > maxInput) {
        if (reading) reading->clear();
        return {};
    }
    Code c(lex, input);
    if (!c.n) {
        if (reading) *reading = spaced(c);
        return {};
    }
    auto key = std::string_view(c.key);
    Context prior(lex,previous);
    constexpr unsigned maxChoices=180;
    std::vector<Candidate> pool;
    pool.reserve(c.n<=7 && (c.exact[0] & (1u<<c.n)) ? maxChoices+18 : 64);
    // A path keeps references into the read-only mapping. Materialize only
    // the winning sentence, not a new string for each suffix improvement.
    struct Link { std::wstring_view text; unsigned end; float score; };
    Link best[maxInput+1];
    for (unsigned i=0; i<c.n; ++i) best[i].score=invalid;
    best[c.n].score = 0;
    bool reachable[maxInput+1]{true};
    for (unsigned i=0; i<c.n; ++i) if (reachable[i]) {
        for (unsigned lengths=c.exact[i]; lengths; lengths &= lengths-1)
            reachable[i + std::countr_zero(lengths)] = true;
    }
    // Viterbi over the spelling lattice. Word probabilities are logarithmic,
    // so extending a path is just one addition. Keep alternative first words
    // for corrections and partial commits without expanding every sentence.
    const bool explicitBreaks = c.n != input.size();
    bool strong = false;
    for (int i = int(c.n)-1; i >= 0; --i) {
        if (!reachable[i] || !c.exact[i] || (i && !reachable[c.n])) continue;
        for (unsigned j = i+1; j <= c.n; ++j) {
            if (!reachable[j] || (i && best[j].score == invalid)) continue;
            if (j-i > 30 && (i || j != c.n)) continue;
            const bool whole = !i && j==c.n;
            unsigned seen = 0;
            lex.visit(Full, key.substr(i, j-i), [&](Hit h) {
                // Full keys already match the recorded syllables. Only a
                // user-supplied apostrophe can rule out a matching reading.
                if (explicitBreaks && !c.allows(lex, h, i, j)) return true;
                ++seen;
                const bool single = h.count == 1;
                float value = h.weight - (single ? 4.6f : 0.f);
                if (longSentences && c.n>=10 && i>0 && j==c.n && h.text==L"吧") value+=3.f;
                // Prefer a single reading for ambiguous "xian", while an
                // explicit apostrophe above forces "xi'an".
                if (h.count > 1 && j-i <= 7 && (c.exact[i] & (1u << (j-i)))) value -= 4.2f;
                if (single && whole && seen == 1) value = std::max(value,14.f);
                if (whole && value >= 11.5f) strong = true;
                if (!i) pool.push_back({std::wstring(h.text), c.raw[j],
                    whole ? value : (value - 11.f + j * 0.32f - (seen-1) * 0.35f),h.record});
                if (best[j].score != invalid && seen <= 3) {
                    float tail = value - 26.3f + best[j].score;
                    if (i || !whole) tail += prefs.bonus(key.substr(i, j-i), h.text);
                    if (!i) tail += prior.bonus(h.text);
                    if (longSentences && j<c.n && c.n>=10)
                        tail+=sentence::relation(h.text,best[j].text);
                    if (tail > best[i].score) best[i]={h.text,j,tail};
                }
                return seen < (whole ? maxChoices : (i ? 3u : 9u));
            });
        }
    }
    if (best[0].score != invalid && !strong) {
        std::wstring sentence;
        for (unsigned i=0;i<c.n;i=best[i].end) sentence += best[i].text;
        pool.push_back({std::move(sentence), c.raw[c.n], std::max(11.f, best[0].score + 26.4f)});
    }
    if (!strong) {
        mixed(lex,c,pool,prefs,habits,previous,longSentences);
        if (typoCorrections || fuzzy) {
            // Try at most one edit search per keystroke. For longer sequences
            // with a reliable prefix, search the tail instead of probing the
            // dictionary for unlikely whole-sentence corrections.
            bool searched=false;
            if (!explicitBreaks && c.n>=11 && c.n<=32) {
                unsigned split=0;
                std::wstring_view prefix;
                for (const auto& item:pool) {
                    if (item.used>split && item.used+4<=c.n && item.used>=4 &&
                        item.text.size()>=2 && item.record && item.score>=6.5f) {
                        split=item.used;
                        prefix=item.text;
                    }
                }
                if (split && c.n-split<=14) {
                    searched=true;
                    Code tail(lex,key.substr(split));
                    bool possible[maxInput+1]{true};
                    for (unsigned i=0;i<tail.n;++i) if (possible[i])
                        for (auto mask=tail.exact[i];mask;mask&=mask-1) possible[i+std::countr_zero(mask)]=true;
                    if (tail.n<=7 || std::string_view("aeiouvngr").find(key.back())!=key.npos) {
                        std::vector<Candidate> fixes;
                        corrections(lex,tail,possible,fixes,typoCorrections,fuzzy);
                        const Candidate* bestFix=nullptr;
                        for (auto& fix:fixes) if (fix.corrected && fix.score>=12 && fix.text.size()>1 &&
                            (!bestFix || fix.score>bestFix->score)) bestFix=&fix;
                        if (bestFix) {
                            const auto& fix=*bestFix;
                            std::wstring text(prefix);
                            text+=fix.text;
                            const float score=fix.score-1.f+Context(lex,prefix).bonus(fix.text);
                            // Retain the whole dictionary record when it exists.
                            // A full record also remains eligible for phrase learning.
                            std::string corrected(key.substr(0,split));
                            for (auto ch:lex.pronunciation(fix.record,fix.text)) if (ch!=L'\'') corrected+=char(ch);
                            unsigned record=0;
                            lex.visit(Full,corrected,[&](Hit h) {
                                if (h.text!=text) return true;
                                record=h.record;
                                return false;
                            });
                            pool.push_back({std::move(text),c.n,score,record?record:fix.record,true,false,
                                            uint8_t(record ? 0 : tail.n)});
                        }
                    }
                }
            }
            if (!searched) corrections(lex,c,reachable,pool,typoCorrections,fuzzy,&prior);
        }
        if (c.n == input.size()) {
            lex.completions(key,[&](Hit h, size_t missing) {
                if (h.weight < 12 || h.count < 2) return;
                unsigned last = static_cast<unsigned>(std::strlen(lex.syllable(h.ids[h.count-1])));
                float penalty = missing < last ? 1.8f : 4.8f;
                pool.push_back({std::wstring(h.text), c.n, h.weight - penalty - 0.35f*missing,h.record});
            });
        }
    }
    continuations(lex,habits,previous,input,pool);
    prior.expand(lex,previous,priorReading,input,!reachable[c.n],pool);
    if (longSentences && !previous.empty() && !explicitBreaks && !strong && input.size()>=2) {
        auto next=sentence::complete(previous,input);
        if (!next.empty()) pool.push_back({std::wstring(next),c.n,19.5f});
    }
    unsigned learnedTail=0;
    uint32_t lastRecord=0;
    if (auto word=habits.recall(input,lex,&learnedTail,&lastRecord);
        !word.empty() && (!learnedTail || typoCorrections)) {
        static_assert(maxInput<=255);
        pool.push_back({std::move(word),unsigned(input.size()),18.5f,
                        learnedTail ? lastRecord : 0,learnedTail!=0,false,static_cast<uint8_t>(learnedTail)});
    }
    unsigned day=model ? Habits::today() : 0;
    for (auto& choice : pool) {
        if (choice.used==input.size() && !prior.empty()) {
            float floor=prior.floor(choice.text);
            if (floor && !explicitBreaks)
                choice.score=std::max(choice.score,floor-(choice.corrected ? 1.5f : 0.f));
            choice.score+=prior.bonus(choice.text);
        }
        float personal=prefs.bonus(input.substr(0, choice.used), choice.text);
        if (choice.used == input.size())
            personal+=habits.boost(input,choice.text,previous);
        choice.score+=model ? model->score(lex,0,previous,input,choice,day,personal) : personal;
    }
    // If only a prefix is valid, still offer its characters for manual input.
    // A complete conversion must outrank a prefix even on very long sentences.
    auto better = [&](const Candidate& a, const Candidate& b) {
        bool fullA = a.used == input.size() && a.score >= 8;
        bool fullB = b.used == input.size() && b.score >= 8;
        if (fullA != fullB) return fullA;
        return a.score > b.score;
    };
    if (!std::is_sorted(pool.begin(),pool.end(),better))
        std::stable_sort(pool.begin(),pool.end(),better);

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
    if (!lex || input.empty() || input.size() > maxInput) return {};
    return spaced(Code(lex,input));
}

static std::wstring spaced(const Code& c) {
    uint8_t lens[maxInput+1];
    float cost[maxInput+1];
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
