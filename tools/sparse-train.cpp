// Build a separate sparse conditional table for each ambiguous reading.
// No client dictionaries, example prompts, evaluation labels or personal
// records are accepted here. Observations are discarded after aggregation.
#include "writing_data.hpp"
#include "sparse_table.hpp"
#include <cmath>
#include <map>
#include <unordered_map>
#include <array>
#include <memory>

namespace {
using namespace writing_data;
using namespace baizhi::sparse;
namespace fc=baizhi::forecast;

struct Observation {uint32_t context;uint8_t target,weight;};
struct Cluster;
struct Word {
    std::wstring text;
    std::string reading;
    unsigned frequency{};
    float cost{};
    Cluster* group{};
    uint32_t count{};
    uint8_t id{};
};
struct Cluster {
    std::vector<Word*> words;
    std::vector<Observation> examples;
    std::string reading;
};
struct Item {const Word* word;unsigned start,end;};
struct Trainer {
    std::unordered_map<uint32_t,Word> vocabulary;
    std::map<uint32_t,Cluster> groups;
    uint64_t phrases{},tokens{},cases{},observations{},turnObservations{};
    void dictionary(const char* filename) {
        vocabulary.reserve(500000);
        std::unordered_map<uint32_t,bool> collisions;
        lines(filename,[&](Code row){
            auto pinyin=take(row,'\t');
            auto text=utf16(take(row,'\t'));
            auto frequency=number(row);
            if(text.size()>8 || !frequency ||
               size_t(std::count(pinyin.begin(),pinyin.end(),' '))+1!=text.size()) return;
            for(auto c:text) if(c<0x3400 || c>0x9fff) return;
            auto id=fc::token(text);
            auto& w=vocabulary[id];
            if(!w.text.empty() && w.text!=text) {collisions[id]=true;return;}
            if(w.frequency>=frequency) return;
            w.text=text;w.reading=pinyin;w.frequency=frequency;
            w.cost=float(std::log((1.+frequency)/1.e8));
        });
        for(const auto& pair:collisions) vocabulary.erase(pair.first);
        for(auto& [id,w]:vocabulary) {
            if(w.text.size()<2 || w.text.size()>6 || w.frequency<20) continue;
            auto key=spelling(w.reading,unsigned(w.text.size()));
            if(!key) continue;
            auto& g=groups[key];
            auto canonical=w.reading;
            std::erase(canonical,' ');
            if(!g.reading.empty() && canonical!=g.reading) g.reading="!";
            else g.reading=canonical;
            g.words.push_back(&w);
        }
        std::erase_if(groups,[](auto& kv){
            return kv.second.words.size()<2 || kv.second.words.size()>maxRivals || kv.second.reading=="!";
        });
        for(auto& [key,g]:groups) {
            std::sort(g.words.begin(),g.words.end(),[](auto a,auto b){
                return a->frequency!=b->frequency?a->frequency>b->frequency:a->text<b->text;
            });
            for(unsigned i=0;i<g.words.size();++i) {g.words[i]->group=&g;g.words[i]->id=uint8_t(i);}
        }
        std::cout<<groups.size()<<" pronunciation groups, "<<collisions.size()<<" word collisions excluded\n";
    }
    struct Path {float score;Word* word;unsigned start;};
    std::vector<Path> best;
    std::vector<Item> items;
    // Viterbi segmentation uses dictionary frequencies only. An unknown
    // character may end a path, but never gets an invented pronunciation.
    void segment(Text text) {
        best.resize(text.size()+1);
        std::fill(best.begin(),best.end(),Path{-1e30f,nullptr,0});
        best[0].score=0;
        for(unsigned i=0;i<text.size();++i) {
            if(best[i+1].score<best[i].score-21) best[i+1]={best[i].score-21,nullptr,i};
            auto key=fc::seed;
            for(unsigned j=i;j<text.size() && j<i+8;++j) {
                key=fc::extend(key,fc::symbol(text[j]));
                auto it=vocabulary.find(key);
                if(it==vocabulary.end()) continue;
                auto& w=it->second;
                auto score=best[i].score+w.cost;
                if(score>best[j+1].score && w.text==text.substr(i,j-i+1)) best[j+1]={score,&w,i};
            }
        }
        items.clear();
        for(unsigned i=unsigned(text.size());i;i=best[i].start)
            if(best[i].word) items.push_back({best[i].word,best[i].start,i});
        std::reverse(items.begin(),items.end());
    }
    using Cues=std::vector<uint32_t>;
    static void remember(Cues& past,Text phrase) {
        if(phrase.size()==2) {
            auto c=cue(fc::symbol(phrase[0]),fc::symbol(phrase[1]));
            if(past.empty() || past.back()!=c) past.push_back(c);
        }
    }
    void observe(Text text,unsigned scale,Cues* past=nullptr) {
        segment(text);
        if(!past) {++phrases;tokens+=text.size();}
        Cues local;
        for(const auto& item:items) {
            auto w=item.word;
            if(w->group) {
                auto& g=*w->group;
                auto record=[&](uint32_t h) {
                    g.examples.push_back({h,w->id,uint8_t(scale)});
                    ++observations;
                };
                if(!past) {
                    ++cases;
                    g.words[w->id]->count+=scale;
                    auto h=suffixSeed;
                    for(unsigned n=1;n<=span && n<=item.start;++n) {
                        h=fc::extend(h,fc::symbol(text[item.start-n]));
                        record(suffix(h));
                    }
                }
                // One vote per distinct contextual cue per observation.
                const auto& history=past?*past:local;
                unsigned examined=0;
                auto self=w->text.size()==2 ? cue(fc::symbol(w->text[0]),fc::symbol(w->text[1])):0;
                for(auto it=history.rbegin();it!=history.rend() && examined<12;++it,++examined) {
                    if(*it==self || std::find(history.rbegin(),it,*it)!=it) continue;
                    record(*it);
                    if(past) ++turnObservations;
                }
            }
            remember(local,w->text);
        }
        if(past) past->insert(past->end(),local.begin(),local.end());
    }
    void dialogs(const fs::path& path,unsigned weight) {
        auto filename=path.string();
        lines(filename.c_str(),[&](Code row) {
            take(row,'\t');
            Cues history;
            std::array<size_t,4> sizes{};
            unsigned turn=0;
            while(!row.empty()) {
                auto part=take(row,'\t');
                std::wstring text(part.size(),0);
                auto n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,part.data(),int(part.size()),text.data(),int(text.size()));
                require(n>0 && n<=512,"invalid dialogue length");
                text.resize(n);
                for(auto c:text) require(c>=0x3400 && c<=0x9fff,"invalid dialogue text");
                auto old=history.size();
                observe(text,weight,&history);
                auto& size=sizes[turn++%4];
                history.erase(history.begin(),history.begin()+size);
                size=history.size()+size-old;
            }
        });
    }
    void save(const char* path) {
        std::vector<Group> index;std::vector<Term> terms;std::vector<Row> rows;
        unsigned distant=0;
        for(auto& [key,g]:groups) {
            if(g.examples.empty()) continue;
            auto& examples=g.examples;
            std::sort(examples.begin(),examples.end(),[](const auto& a,const auto& b){return a.context<b.context;});
            auto start=unsigned(rows.size());
            for(size_t begin=0,end;begin<examples.size();begin=end) {
                std::array<uint32_t,maxRivals> counts{};
                unsigned sum=0,largest=0,winner=0;
                auto h=examples[begin].context;
                for(end=begin;end<examples.size() && examples[end].context==h;++end) {
                    const auto& obs=examples[end];
                    counts[obs.target]+=obs.weight;
                    sum+=obs.weight;
                }
                if(end-begin<2u+(h&1u)) continue;
                for(unsigned i=0;i<g.words.size();++i) if(counts[i]>largest) {largest=counts[i];winner=i;}
                // Suppress noisy singletons and ambiguous winners. The
                // remaining support and purity are calibrated at inference.
                if(2ull*largest<=sum || largest<4) continue;
                auto purity=uint8_t((255ull*largest+sum/2)/sum);
                rows.push_back({h,uint16_t(std::min(65535u,sum)),uint8_t(winner),purity});
                distant+=h&1u;
            }
            if(start<rows.size()) {
                index.push_back({key,uint32_t(terms.size()),start,uint32_t(rows.size()-start),uint32_t(g.words.size())});
                for(auto w:g.words) terms.push_back({fc::token(w->text),w->count});
            }
            std::vector<Observation>().swap(g.examples);
        }
        std::cout<<phrases<<" spans, "<<tokens<<" Han, "<<cases<<" ambiguous word observations\n"
                 <<observations<<" feature events, "<<turnObservations<<" cross-turn\n"
                 <<index.size()<<" active readings, "<<terms.size()<<" terms, "<<rows.size()
                 <<" sparse weights ("<<distant<<" topical)"<<std::endl;
        Header header{magic,unsigned(index.size()),unsigned(terms.size()),unsigned(rows.size())};
        require(header.valid(),"sparse capacity exceeded");
        std::ofstream output(path,std::ios::binary);
        auto write=[&](auto* p,size_t count){output.write(reinterpret_cast<const char*>(p),sizeof(*p)*count);};
        write(&header,1);write(index.data(),index.size());write(terms.data(),terms.size());write(rows.data(),rows.size());
        output.close();
        require(bool(output),"writing sparse model");
    }
};
}
int main(int argc,char** argv) try {
    require(argc==5 || argc==6,"usage: sparse-train prepared profile lexicon output [extra-train.txt]");
    Trainer trainer;
    trainer.dictionary(argv[3]);
    const fs::path root=argv[1];
    for(const auto& source:sources(argv[2])) {
        auto weight=std::max(3u,source.weight);
        sentences(root,source,[&](Text line){trainer.observe(line,weight);});
    }
    if(argc==6) lines(argv[5],[&](Code line){
        std::wstring text(line.size(),0);
        int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,line.data(),int(line.size()),text.data(),int(text.size()));
        require(n>=3 && n<=96,"unexpected extra sentence");
        text.resize(n);
        for(auto c:text) require(c>=0x3400 && c<=0x9fff,"invalid extra sentence");
        trainer.observe(text,12);
    });
    trainer.dialogs(root/"dialogs"/"train.tsv",14);
    trainer.dialogs(root/"dialogs"/"meetings-train.tsv",3);
    trainer.save(argv[4]);
    return 0;
} catch(const std::exception& error) {
    std::cerr<<"Sparse training: "<<error.what()<<"\n";return 1;
}
