// Jointly train adjacent-character and three-character weights against
// plausible substitutions with the same pronunciation. Offline host tool.
#include "corpus.hpp"
#include "sequence.hpp"
#include "forecast_io.hpp"
#include "distribution_io.hpp"
#include "sparse_io.hpp"
#include "lexlinks_io.hpp"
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
    std::map<Key,unsigned> counts;
    void exportUsage(Usage& usage) {
        for(const auto& s:data) {
            for(size_t i=1;i<s.size();++i) {
                ++counts[Usage::gram(s[i-1],s[i])];
                if(i>=2) ++counts[Usage::gram(s[i-2],s[i-1],s[i])];
            }
        }
        for(auto [id,n]:counts) {
            auto q=std::min(127,int(std::lround(std::log2(1.+n)*8)));
            require(usage.insert(id,q) && usage.lookup(id)==q,"composition feature collision");
        }
        std::cout<<counts.size()<<" usage features, ";
    }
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
            // Count transitions before downsampling. A class of 30 possible
            // objects contributes one vote per pair, not 30 votes per verb.
            for(size_t i=0;i<fields.size();++i) for(auto& word:fields[i]) {
                auto id=Usage::token(word);
                ++counts[id];
                if(i) for(auto& left:fields[i-1]) ++counts[Usage::seam(Usage::token(left),id)];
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
// Interpolate lower-order probabilities as a Dirichlet prior. Factor
// log P(c|ab) into an unconditional log probability, two backoff costs
// and two non-negative gains. Unseen contexts cost no lookup allocation.
void trainSpoken(const char* path,Original& model) {
    std::map<std::wstring,unsigned,std::less<>> freq;
    double total=0;
    lines(path,[&](Code line) {
        auto s=utf16(take(line,'\t'));
        unsigned n=0;
        auto result=std::from_chars(line.data(),line.data()+line.size(),n);
        require(result.ec==std::errc{} && result.ptr==line.data()+line.size() && n &&
                s.size()<=3 && freq.emplace(s,n).second,"bad spoken count");
        if(s.size()==1) total+=n;
    });
    require(total>100000,"incomplete spoken corpus");
    auto count=[&](Text key) {
        auto it=freq.find(key);
        return it==freq.end()?0.:double(it->second);
    };
    auto prior=[&](Text key) {return (count(key)+8.)/(total+80000.);};
    auto quantize=[](double x) {return int(std::clamp(std::lround(x*Original::scale),-127l,127l));};
    constexpr double a=96.,b=12.;
    std::map<Key,int> values;
    for(auto& [s,n]:freq) {
        Text w=s;
        if(s.size()==1) {
            int q=quantize(std::log2(prior(w))+9.);
            model.unigram[s[0]]=int8_t(q?q:1);
            model.backoff[s[0]]=int8_t(quantize(std::log2(a/(n+a))));
        } else if(s.size()==2) {
            values[pair(s[0],s[1])]=quantize(std::log2(1.+n/(a*prior(w.substr(1)))));
            values[Original::history(s[0],s[1])]=quantize(std::log2(b/(n+b)));
        } else {
            double lower=(count(w.substr(1))+a*prior(w.substr(2)))/(count(w.substr(1,1))+a);
            values[triple(s[0],s[1],s[2])]=quantize(std::log2(1.+n/(b*lower)));
        }
    }
    unsigned active=0;
    for(auto [id,v]:values) if(v) {
        require(model.gains.insert(id,v) && model.gains.lookup(id)==v,"spoken coefficient collision");
        ++active;
    }
    std::cout<<active<<" spoken coefficients, ";
}
void importWriting(const char* path,Writing& model) {
    std::ifstream in(path,std::ios::binary);
    auto read=[&](auto& value) {
        require(bool(in.read(reinterpret_cast<char*>(&value),sizeof value)),"incomplete writing parameters");
    };
    read(model.info);
    require(model.info.valid(),"incompatible writing parameters");
    read(model.network);
    for(auto id:model.network.symbols) require(id<BZP_SYMBOLS,"invalid neural symbol");
    auto& stats=model.characters;
    read(stats.unigram);read(stats.backoff);
    for(unsigned i=0;i<model.info.entries;++i) {
        uint32_t id;int8_t gain;
        read(id);read(gain);
        require(gain && !stats.gains.lookup(id) && stats.gains.insert(id,gain),"invalid writing weight");
    }
    require(in.peek()==EOF && !in.bad(),"trailing writing parameters");
    std::cout<<model.info.entries<<" additional features from "<<model.info.characters<<" characters, ";
}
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
    void save(const char* path,const Phonetics& lex,Examples& samples,const char* spoken,
              const char* writing,const char* turns,const char* distribution,const char* conditional,const char* expanded,const char* reader,const char* listener,
              const char* continuations,const char* wordLinks) {
        auto bundle=std::make_unique<Bundle>();
        auto model=&bundle->weights;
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
        samples.exportUsage(bundle->usage);
        trainSpoken(spoken,bundle->spoken);
        importWriting(writing,bundle->writing);
        baizhi::forecast::import(turns,bundle->forecast);
        baizhi::distribution::import(distribution,bundle->distribution);
        baizhi::sparse::import(conditional,bundle->conditional);
        importWriting(expanded,bundle->expanded);
        auto& network=bundle->reader;
        std::ifstream src(reader,std::ios::binary);
        require(src.read(reinterpret_cast<char*>(&network),sizeof network) && src.peek()==EOF && network.valid(),
                "unexpected neural reader");
        auto& history=bundle->listener;
        std::ifstream context(listener,std::ios::binary);
        require(context.read(reinterpret_cast<char*>(&history),sizeof history) && context.peek()==EOF &&
                history.valid(network),"unexpected history model");
        auto& next=bundle->continuations;
        std::ifstream choices(continuations,std::ios::binary);
        require(choices.read(reinterpret_cast<char*>(&next),sizeof next) && choices.peek()==EOF &&
                next.valid(history.info.dictionary),"unexpected continuation model");
        baizhi::lexlinks::import(wordLinks,bundle->links);
        std::cout<<bundle->links.info.links<<" word links, ";
        std::cout<<next.header.count<<" short continuations, ";
        std::cout<<network.info.links<<" phonetic rows, ";
        std::cout<<bundle->conditional.info.rows<<" sparse weights, ";
        std::cout<<bundle->distribution.header.links<<" semantic links, ";
        std::cout<<bundle->forecast.info.edges<<" forecast links, ";
        std::ofstream out(path,std::ios::binary);
        out.write(reinterpret_cast<const char*>(bundle.get()),sizeof *bundle);
        out.close();
        require(bool(out),"write model");
        std::cout<<active<<" quantized coefficients from "<<known<<" distinct pairs/triples, "<<sizeof *bundle<<" bytes\n";
    }
};
}
int main(int argc,char** argv) try {
    require(argc==19,"usage: sequence phrasing topics conversation dialogues predictions lexicon composition spoken writing forecast distribution conditional expanded reader listener continuations links output");
    auto phonetics=std::make_unique<Phonetics>();
    phonetics->load(argv[6]);
    Examples examples;
    examples.load(argv);
    std::cout<<"Phrase ranking: "<<examples.data.size()<<" distinct training sequences, ";
    Trainer t;
    t.fit(examples,*phonetics);
    // The abbreviations training set has its own priors. Do not perturb
    // homophone weights or consume the validation corpus in either trainer.
    examples.templates(argv[7]);
    t.save(argv[18],*phonetics,examples,argv[8],argv[9],argv[10],argv[11],argv[12],argv[13],argv[14],argv[15],argv[16],argv[17]);
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"Sequence training: "<<e.what()<<'\n';
    return 1;
}
