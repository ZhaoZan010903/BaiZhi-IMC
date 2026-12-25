// Learn sparse topic likelihoods from partially labelled sentences. Markers
// never contain input keys or a mapping to a winner for any spelling.
#include "forecast_table.hpp"
#include "writing_data.hpp"
#include <cmath>
#include <map>
#include <unordered_map>

namespace {
using namespace writing_data;
using namespace baizhi::forecast;
constexpr unsigned domainLimit=192;
struct Word {
    uint32_t key;
    unsigned size;
    bool operator<(const Word& r) const {return key!=r.key?key<r.key:size<r.size;}
};
struct Row {Word word; unsigned domain,input,output;};
struct Sample {
    unsigned frequency{};
    std::vector<unsigned> labels,outputs;
    // One value per topic is created only for attested word/label pairs.
    std::vector<std::pair<unsigned,unsigned>> counts;
    void observe(unsigned domain,unsigned weight) {
        for(auto& e:counts) if(e.first==domain) {e.second+=weight;return;}
        counts.emplace_back(domain,weight);
    }
};
struct Learner {
    std::unordered_map<uint64_t,Sample> samples;
    std::map<uint64_t,std::wstring> labels;
    std::array<uint64_t,domainLimit> support{};
    size_t total{},labelled{},examples{};
    unsigned domains{};
    static uint64_t id(Text word) {return (uint64_t(token(word))<<8)|word.size();}
    void open(const char* profile) {
        samples.reserve(280000);
        lines("data/lexicon.tsv",[&](Code line) {
            take(line,'\t');auto value=take(line,'\t');
            if(number(line)<6) return;
            auto word=utf16(value);
            if(word.size()<2 || word.size()>4) return;
            auto key=id(word);
            if(!samples.try_emplace(key).second) return;
            labels.emplace(key,std::move(word));
        });
        lines(profile,[&](Code line) {
            take(line,'\t');
            require(domains<domainLimit,"too many domains");
            auto seed=[&](Code part,bool input) {
                while(!part.empty()) {
                    auto word=han(take(part,' '));
                    require(word.size()>=2 && word.size()<=6,"invalid cue size");
                    auto key=id(word);
                    auto& s=samples[key];
                    auto [it,added]=labels.try_emplace(key,word);
                    require(added || it->second==word,"ambiguous marker hash");
                    auto& list=input?s.labels:s.outputs;
                    if(list.empty() || list.back()!=domains) list.push_back(domains);
                }
            };
            seed(take(line,'\t'),true);seed(line,false);
            ++domains;
        });
        require(domains>0,"missing domains");
    }
    void read(Text text,unsigned weight) {
        std::vector<Sample*> words;
        std::vector<unsigned> active;
        for(size_t i=0;i+1<text.size();++i) {
            uint32_t h=extend(seed,symbol(text[i]));
            for(size_t j=i+1;j<text.size() && j<i+6;++j) {
                h=extend(h,symbol(text[j]));
                const uint64_t key=(uint64_t(h)<<8)|(j+1-i);
                auto p=samples.find(key);
                if(p==samples.end() || labels.at(key)!=text.substr(i,j+1-i)) continue;
                auto& s=p->second;
                if(std::find(words.begin(),words.end(),&s)!=words.end()) continue;
                words.push_back(&s);
                for(auto d:s.labels) if(std::find(active.begin(),active.end(),d)==active.end()) active.push_back(d);
            }
        }
        total+=weight;
        for(auto w:words) w->frequency+=weight;
        ++examples;
        if(active.empty() || active.size()>6) return;
        ++labelled;
        unsigned share=std::max(1u,weight/unsigned(active.size()));
        for(auto d:active) {
            support[d]+=share;
            for(auto w:words) w->observe(d,share);
        }
    }
    void write(const char* path) {
        std::vector<Row> rows;
        for(auto& [key,s]:samples) {
            Word word{uint32_t(key>>8),unsigned(key&255)};
            std::map<unsigned,std::pair<unsigned,unsigned>> scores;
            // A declared marker is strong evidence. Unmarked words must
            // repeatedly occur in the domain above their background rate.
            for(auto d:s.labels) {
                scores[d].first=unsigned(246./std::sqrt(double(s.labels.size())));
                scores[d].second=186;
            }
            for(auto d:s.outputs) scores[d].second=248;
            for(auto [d,count]:s.counts) {
                if(count<32 || s.frequency<48) continue;
                const double background=double(support[d]+32)/(total+64.);
                const double probability=(count+12.*background)/(s.frequency+12.);
                const double lift=std::log2(probability/background);
                const double confidence=count/(count+52.);
                if(lift<1.75) continue;
                auto& score=scores[d];
                const auto strength=std::min(1.,(lift-1.3)/4.)*confidence*std::min(1.,std::sqrt(probability*12.));
                if(strength<.20) continue;
                score.first=std::max(score.first,unsigned(std::lround(187*strength)));
                score.second=std::max(score.second,unsigned(std::lround(224*strength)));
            }
            for(auto [d,io]:scores) {
                if(!io.first && !io.second) continue;
                rows.push_back({word,d,io.first,io.second});
            }
        }
        std::sort(rows.begin(),rows.end(),[](auto& a,auto& b) {
            unsigned x=std::max(a.input,a.output),y=std::max(b.input,b.output);
            if(x!=y) return x>y;
            if(a.word.key!=b.word.key || a.word.size!=b.word.size) return a.word<b.word;
            return a.domain<b.domain;
        });
        if(rows.size()>62000) rows.resize(62000);
        std::sort(rows.begin(),rows.end(),[](auto& a,auto& b) {
            if(a.word.key!=b.word.key || a.word.size!=b.word.size) return a.word<b.word;
            return a.domain<b.domain;
        });
        unsigned starts[4097]{};
        for(auto& r:rows) ++starts[1+(r.word.key>>20)];
        for(size_t i=1;i<std::size(starts);++i) starts[i]+=starts[i-1];
        std::ofstream out(path,std::ios::binary);
        out<<"// Generated by tools/sense-train.cpp. Do not edit.\n"
           <<"inline constexpr unsigned domains="<<domains<<";\n"
           <<"inline constexpr uint16_t offsets[]={\n";
        for(auto p:starts) out<<p<<',';
        out<<"\n};\ninline constexpr Association weights[]={\n";
        size_t n=0;
        for(auto& r:rows) {
            out<<'{'<<r.word.key<<"u,"<<r.word.size<<','<<r.domain<<','<<r.input<<','<<r.output<<"},";
            if((++n%5)==0) out<<'\n';
        }
        out<<"\n};\n";
        out.close();require(bool(out),"cannot write sense table");
        std::cout<<domains<<" domains, "<<examples<<" training spans, "<<labelled
                 <<" weakly labelled, "<<rows.size()<<" domain weights\n";
    }
};
}
int main(int argc,char** argv) try {
    require(argc==5,"usage: sense-train prepared_dir sources.tsv contexts.tsv output.inc");
    Learner learner;
    learner.open(argv[3]);
    for(auto& src:sources(argv[2]))
        sentences(argv[1],src,[&](Text s){learner.read(s,src.weight);});
    learner.write(argv[4]);
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"sense-train: "<<e.what()<<"\n";
    return 1;
}
