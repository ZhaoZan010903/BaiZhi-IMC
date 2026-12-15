// Jointly train adjacent-character and three-character weights against
// plausible substitutions with the same pronunciation. Offline host tool.
#include "corpus.hpp"
#include "sequence.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <map>
#include <memory>
#include <numeric>
#include <random>
#include <set>
#include <vector>

namespace {
using namespace corpus;
using namespace baizhi::sequence;

struct Sound {
    struct Reading {wchar_t ch; unsigned count;};
    std::vector<Reading> chars;
};
struct Letter {
    const Sound* sound{};
    unsigned count{};
    float prior{};
};
struct Phonetics {
    // Accumulate in quarter-counts so a long compound does not dominate
    // the evidence for each of its individual two-character fragments.
    std::map<Key,uint64_t> counts;
    void accumulate(Code word,unsigned frequency) {
        if(frequency<500 || word.size()<6 || word.size()>24) return;
        wchar_t text[8];
        int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,word.data(),int(word.size()),text,8);
        if(size<2 || std::any_of(text,text+size,[](auto c){return c<0x3400 || c>0x9fff;})) return;
        for(int i=1;i<size;++i) {
            counts[pair(text[i-1],text[i])]+=uint64_t(frequency)*(size==2?4:1);
            if(i>=2) counts[triple(text[i-2],text[i-1],text[i])]+=4ull*frequency;
        }
    }
    void exportContext(Weights& model) const {
        unsigned active=0;
        for(auto [key,count]:counts) {
            if(count<=4096) continue;
            auto q=std::min(127,int(std::lround((std::log2(double(count))-12.)*lexicalScale)));
            if(q) ++active;
            require(model.lexical.insert(key,q) && model.lexical.lookup(key)==q,"lexical feature collision");
        }
        std::cout<<active<<" lexical coefficients, ";
    }
    std::map<std::string,Sound> sounds;
    std::array<Letter,65536> letters{};
    void load(const char* path) {
        lines(path,[&](Code line) {
            auto py=take(line,'\t');
            auto word=take(line,'\t');
            unsigned frequency{};
            require(std::from_chars(line.data(),line.data()+line.size(),frequency).ec==std::errc{},"invalid count");
            if(py.find(' ')!=py.npos) {accumulate(word,frequency);return;}
            if(word.size()!=3) return;
            wchar_t c{};
            if(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,word.data(),3,&c,1)!=1) return;
            auto& choices=sounds[std::string(py)];
            choices.chars.push_back({c,frequency});
            auto& a=letters[c];
            if(frequency>a.count) a={&choices,frequency,std::log2(float(frequency)+1)};
        });
        for(auto& [key,s]:sounds) {
            std::stable_sort(s.chars.begin(),s.chars.end(),[](auto a,auto b){return a.count>b.count;});
            if(s.chars.size()>8) s.chars.resize(8);
        }
    }
};

struct Examples {
    std::vector<std::wstring> data;
    std::set<std::wstring> unique;
    void push(std::wstring s) {
        if(s.size()<2) return;
        require(s.size()<=baizhi::format::maxWord,"training phrase exceeds limit");
        if(unique.insert(s).second) data.emplace_back(std::move(s));
    }
    void templates(const char* source) {
        using List=std::vector<std::wstring>;
        std::map<std::string,List,std::less<>> sets;
        std::set<std::string> unused;
        std::minstd_rand rng(0x900);
        lines(source,[&](Code line) {
            if(line.front()=='@' && line.find('\t')!=line.npos) {
                auto name=std::string(take(line,'\t'));
                require(!sets.count(name) && !line.empty(),"duplicate or empty set");
                auto& group=sets[name];
                while(!line.empty()) group.push_back(han(take(line,' ')));
                unused.insert(name);
                return;
            }
            std::vector<List> fields;
            uint64_t total=1;
            while(!line.empty()) {
                auto token=take(line,' ');
                if(token.starts_with('@')) {
                    auto group=sets.find(token);
                    require(group!=sets.end(),"unknown training set");
                    fields.push_back(group->second);
                    unused.erase(group->first);
                } else fields.push_back({han(token)});
                require(total<=100000000/fields.back().size(),"template too large");
                total*=fields.back().size();
            }
            // Visit a deterministic subset without constructing a Cartesian
            // product or letting large lists dominate the training objective.
            uint64_t step=1,id=0;
            if(total>192) {
                do {step=1u+rng()%(total-1);} while(std::gcd(step,total)!=1);
                id=rng()%total;
            }
            for(uint64_t i=0;i<std::min<uint64_t>(192,total);++i,id=(id+step)%total) {
                std::wstring sentence;
                auto index=id;
                for(auto& set:fields) {sentence+=set[index%set.size()];index/=set.size();}
                push(std::move(sentence));
            }
        });
        if(!unused.empty()) std::cerr<<"Unused: "<<*unused.begin()<<'\n';
        require(unused.empty(),"unused training group");
    }
    void load(char** files) {
        templates(files[1]);
        lines(files[2],[&](Code s) {
            bool cues=s.starts_with("#@");
            take(s,'\t');
            if(cues) {while(!s.empty()) push(han(take(s,' ')));}
            else push(han(s));
        });
        for(auto f:{3,4,5}) lines(files[f],[&](Code s) {
            auto left=take(s,'\t'),right=take(s,'\t');
            if(f==5) push(han(left)+han(right));
            else push(han(right));
        });
        require(data.size()>=2000,"insufficient training text");
    }
};
struct Cell {
    Key key{};
    float value{},variance=1.f;
    bool used{};
    void update(float gradient) {
        variance+=gradient*gradient;
        value=std::clamp(value+.55f*(gradient-.001f*value)/std::sqrt(variance),-4.5f,4.5f);
    }
};
struct Features {
    Cell* cells[5]{};
    size_t n{};
    float score{};
    void add(Cell* cell) {
        if(!cell) return;
        score+=cell->value;
        cells[n++]=cell;
    }
    void update(float gradient) {
        for(size_t i=0;i<n;++i) cells[i]->update(gradient);
    }
};
struct Trainer {
    std::vector<Cell> table{slots};
    std::minstd_rand rng{0x900};
    unsigned known=0;
    Cell* find(Key key,bool create=false) {
        auto pos=Phrasing::initial(key);
        for(unsigned step=0;step<maxSteps;++step) {
            auto& cell=table[pos];
            if(!cell.used) {
                if(!create) return nullptr;
                cell.key=key;
                cell.used=true;
                ++known;
            }
            if(cell.key==key) return &cell;
            pos=Phrasing::next(pos,step+1);
        }
        require(!create,"feature collision chain too long");
        return nullptr;
    }
    Features extract(Text phrase,size_t i,wchar_t c) {
        Features f;
        if(i) f.add(find(pair(phrase[i-1],c)));
        if(i+1<phrase.size()) f.add(find(pair(c,phrase[i+1])));
        if(i>=2) f.add(find(triple(phrase[i-2],phrase[i-1],c)));
        if(i && i+1<phrase.size()) f.add(find(triple(phrase[i-1],c,phrase[i+1])));
        if(i+2<phrase.size()) f.add(find(triple(c,phrase[i+1],phrase[i+2])));
        return f;
    }
    void fit(Examples& examples,const Phonetics& lex) {
        for(auto& s:examples.data) for(size_t i=1;i<s.size();++i) {
            find(pair(s[i-1],s[i]),true);
            if(i>=2) find(triple(s[i-2],s[i-1],s[i]),true);
        }
        // Pairwise logistic loss. Sample one high-frequency competitor and
        // one alternative from the other common readings. Absent features
        // stay neutral, even when a sentence contains an unknown proper noun.
        for(unsigned epoch=0;epoch<4;++epoch) {
            for(size_t i=examples.data.size();i>1;--i) std::swap(examples.data[i-1],examples.data[rng()%i]);
            for(const auto& s:examples.data) for(size_t i=0;i<s.size();++i) {
                const auto& a=lex.letters[s[i]];
                if(!a.sound || a.sound->chars.size()<2) continue;
                auto& rivals=a.sound->chars;
                auto strongest=rivals[0].ch==s[i]?1u:0u;
                for(size_t j:{size_t(strongest),size_t(rng()%rivals.size())}) {
                    auto other=rivals[j].ch;
                    if(other==s[i]) continue;
                    auto good=extract(s,i,s[i]),bad=extract(s,i,other);
                    float prior=std::clamp(a.prior-lex.letters[other].prior,-4.f,4.f);
                    float margin=good.score-bad.score+prior;
                    float gradient=1.f/(1.f+std::exp(margin));
                    good.update(gradient);
                    bad.update(-gradient);
                }
            }
        }
    }
    void save(const char* path,const Phonetics& lex) {
        auto model=std::make_unique<Weights>();
        unsigned active=0;
        // Reinsert non-zero weights to avoid holes in probe chains.
        for(auto& cell:table) if(cell.used) {
            auto q=int(std::lround(cell.value*quant));
            if(!q) continue;
            require(model->phrasing.insert(cell.key,q),"packed chain too long");
            ++active;
        }
        for(auto& cell:table) if(cell.used)
            require(model->phrasing.lookup(cell.key)==int(std::lround(cell.value*quant)),"quantized weight mismatch");
        lex.exportContext(*model);
        std::ofstream out(path,std::ios::binary);
        out.write(reinterpret_cast<const char*>(model.get()),sizeof *model);
        out.close();
        require(bool(out),"write model");
        std::cout<<active<<" quantized coefficients from "<<known<<" distinct pairs/triples, "<<sizeof *model<<" bytes\n";
    }
};
}
int main(int argc,char** argv) try {
    require(argc==8,"usage: sequence phrasing topics conversation dialogues predictions lexicon output");
    auto phonetics=std::make_unique<Phonetics>();
    phonetics->load(argv[6]);
    Examples examples;
    examples.load(argv);
    std::cout<<"Phrase ranking: "<<examples.data.size()<<" distinct training sequences, ";
    Trainer t;
    t.fit(examples,*phonetics);
    t.save(argv[7],*phonetics);
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"Sequence training: "<<e.what()<<'\n';
    return 1;
}
