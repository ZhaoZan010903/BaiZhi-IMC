// Fit a character n-gram softmax classifier to the project's own labelled
// examples. Also compile the small, independently versioned phrase index.
// This host executable never reads a user profile or samples keystrokes.
#include "topic_features.hpp"
#include "format.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace baizhi::topics;
using Text=std::wstring_view;
using Code=std::string_view;
using Checks=std::map<wchar_t,std::set<std::string,std::less<>>>;
void require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
std::wstring han(Code s) {
    std::wstring out(s.size(),0);
    auto n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),out.data(),int(out.size()));
    require(n>0 && n<=int(baizhi::format::maxWord),"invalid UTF-8 or text length");
    out.resize(n);
    for(auto c:out) require(c>=0x3400 && c<=0x9fff,"expected Chinese text");
    return out;
}
template<class F> void lines(const char* path,F f) {
    std::ifstream input(path);
    require(bool(input),"cannot open input");
    unsigned row=0;
    try {
        for(std::string line;std::getline(input,line);) {
            ++row;
            if(!line.empty() && (line[0]!='#' || line.starts_with("#@"))) f(Code(line));
        }
    } catch(...) { std::cerr<<path<<" line "<<row<<": "; throw; }
    require(!input.bad(),"incomplete input");
}
Code take(Code& s,char sep) {
    auto p=s.find(sep);
    auto part=s.substr(0,p);
    s=p==Code::npos ? Code{} : s.substr(p+1);
    require(!part.empty(),"empty field");
    return part;
}
Checks readings(const char* path) {
    // The base lexicon validates input only. None of its frequencies, words
    // or training examples are imported into the topic classifier.
    Checks keys;
    lines(path,[&](Code s) {
        auto spelling=take(s,'\t');
        if(spelling.find(' ')!=Code::npos) return;
        auto text=take(s,'\t');
        if(text.size()!=3) return;
        wchar_t unit{};
        if(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),3,&unit,1)==1)
            keys[unit].emplace(spelling);
    });
    return keys;
}
std::string validate(const Checks& keys,Code spelling,Text word) {
    require(!spelling.empty() && !spelling.ends_with(' '),"invalid spelling");
    std::string parts;
    for(auto unit:word) {
        auto part=take(spelling,' ');
        require(keys.contains(unit) && keys.at(unit).contains(part),"invalid character reading");
        if(!parts.empty()) parts+='\'';
        parts+=part;
    }
    require(spelling.empty() && parts.size()-word.size()+1<=baizhi::format::maxInput,"wrong syllable count");
    return parts;
}
template<class Array> void emit(std::ostream& out,const Array& array) {
    unsigned n=0;
    for(auto v:array) {
        if(n++%24==0) out<<'\n';
        out<<+v<<',';
    }
    out<<"\n};\n";
}
struct Corpus {
    struct Example {std::wstring text; unsigned target;};
    std::vector<Example> samples;
    std::set<std::wstring> labels,seen;
    std::vector<unsigned> labelKeys;
    std::wstring characters;
    std::string parts;
    std::vector<Word> words;
    std::array<std::vector<uint16_t>,buckets> index;

    void load(const char* path,const Checks& keys) {
        unsigned label=0;
        lines(path,[&](Code s) {
            if(s.starts_with("#@")) {
                s.remove_prefix(2);
                label=unsigned(labels.size());
                auto name=han(take(s,'\t'));
                require(label<128 && labels.emplace(name).second,"invalid or duplicate label");
                // Stable over edits and reordering of the training file.
                unsigned token=0x425a0900u;
                for(auto ch:name) token=(token^unsigned(ch))*16777619u;
                token=(token^(token>>16))|0x80000000u;
                require(std::find(labelKeys.begin(),labelKeys.end(),token)==labelKeys.end(),"duplicate label key");
                labelKeys.push_back(token);
                require(!s.empty() && !s.ends_with(' '),"missing training text");
                std::set<std::wstring> distinct;
                while(!s.empty()) {
                    auto text=han(take(s,' '));
                    require(text.size()>1 && distinct.insert(text).second,"short or duplicate cue");
                    samples.push_back({std::move(text),label});
                }
                return;
            }
            auto code=take(s,'\t');
            auto word=han(s);
            require(!labels.empty() && word.size()>=2 && seen.emplace(word).second,"missing label or duplicate phrase");
            auto reading=validate(keys,code,word);
            require(characters.size()+word.size()<65536 && parts.size()+reading.size()<65536 &&
                    words.size()<65535,"local phrase index exceeds its offset range");
            samples.push_back({word,label});
            auto id=uint16_t(words.size());
            // The second typed letter can continue the first syllable, or
            // start the second syllable in a mixed spelling.
            auto a=reading[0],b=reading[reading.find('\'')+1];
            index[bucket(a,b)].push_back(id);
            if(reading[1]!='\'' && reading[1]!=b) index[bucket(a,reading[1])].push_back(id);
            words.push_back({uint16_t(characters.size()),uint16_t(parts.size()),
                uint8_t(label),uint8_t(word.size()),uint8_t(reading.size())});
            characters+=word;
            parts+=reading;
        });
        require(labels.size()>=2 && !words.empty(),"empty topic corpus");
    }
    void save(std::ostream& out) const {
        out<<"inline constexpr uint32_t labelKeys[]={";
        for(auto id:labelKeys) out<<id<<"u,";
        out<<"};\n";
        out<<"inline constexpr wchar_t characters[]={";
        emit(out,characters);
        out<<"inline constexpr char parts[]=\n";
        for(size_t i=0;i<parts.size();i+=96) out<<" \""<<parts.substr(i,96)<<"\"\n";
        out<<";\ninline constexpr Word words[]={\n";
        for(auto& w:words)
            out<<" {"<<w.text<<','<<w.reading<<','<<+w.label<<','<<+w.units<<','<<+w.letters<<"},\n";
        out<<"};\ninline constexpr uint16_t offsets[]={";
        std::vector<uint16_t> ids;
        for(auto& group:index) {
            out<<ids.size()<<",";
            ids.insert(ids.end(),group.begin(),group.end());
        }
        require(ids.size()<65536,"too many index entries");
        out<<ids.size()<<"};\ninline constexpr uint16_t ids[]={";
        emit(out,ids);
    }
};
// Full softmax cross-entropy over a sparse bag of characters and adjacent
// pairs. Normalize each training sequence to avoid overweighting long cues.
void fit(std::ostream& out,const Corpus& corpus) {
    std::map<uint32_t,unsigned> vocab;
    for(auto& sample:corpus.samples) {
        wchar_t last=0;
        for(auto c:sample.text) {
            vocab[c]=0;
            if(last) vocab[gram(last,c)]=0;
            last=c;
        }
    }
    const unsigned k=unsigned(corpus.labels.size());
    out<<"inline constexpr unsigned count="<<k<<";\ninline constexpr uint32_t features[]={\n";
    unsigned n=0;
    for(auto& [key,id]:vocab) {id=n++;out<<key<<"u,"<<(n%12==0?"\n":"");}
    out<<"\n};\n";
    struct Term {unsigned offset;float weight;};
    struct Row {std::vector<Term> x; unsigned y;};
    std::vector<Row> rows;
    for(auto& sample:corpus.samples) {
        Row row{{},sample.target};
        float scale=1.f/std::sqrt(float(sample.text.size()-1)+sample.text.size()*singleWeight*singleWeight);
        wchar_t last=0;
        for(auto c:sample.text) {
            row.x.push_back({k*vocab.at(c),singleWeight*scale});
            if(last) row.x.push_back({k*vocab.at(gram(last,c)),scale});
            last=c;
        }
        rows.push_back(std::move(row));
    }
    std::minstd_rand rng(900);
    std::vector<float> matrix(n*k),logits(k);
    constexpr unsigned rounds=32;
    for(unsigned epoch=0;epoch<rounds;++epoch) {
        for(unsigned i=unsigned(rows.size());i>1;--i) std::swap(rows[i-1],rows[rng()%i]);
        float lr=.74f-.55f*epoch/float(rounds-1);
        for(auto& row:rows) {
            std::fill(logits.begin(),logits.end(),0);
            for(auto term:row.x) for(unsigned j=0;j<k;++j)
                logits[j]+=matrix[term.offset+j]*term.weight;
            float high=*std::max_element(logits.begin(),logits.end()),sum=0;
            for(float& v:logits) sum+=(v=std::exp(v-high));
            for(unsigned j=0;j<k;++j)
                logits[j]=lr*((j==row.y?.98f:0.f)+.02f/k-logits[j]/sum);
            for(auto term:row.x) for(unsigned j=0;j<k;++j)
                matrix[term.offset+j]+=term.weight*logits[j];
        }
    }
    out<<"inline constexpr int8_t weights[]={";
    std::vector<int8_t> packed;
    for(auto v:matrix) packed.push_back(int8_t(std::clamp(std::lround(v*quantization),-127L,127L)));
    emit(out,packed);
    std::cout<<"Topic softmax: "<<k<<" labels, "<<rows.size()<<" samples, "<<n<<" features, "
             <<matrix.size()<<" INT8 parameters, "<<corpus.words.size()<<" indexed phrases\n";
}

void prompts(std::ostream& out,const char* path,const Checks& keys) {
    std::set<std::pair<std::string,std::string>> seen;
    out<<"inline constexpr Dialogue conversations[]={\n";
    lines(path,[&](Code s) {
        auto cue=take(s,'\t'),reply=take(s,'\t');
        require(seen.emplace(cue,reply).second && han(cue).size()>=2,"duplicate or short cue");
        auto parts=validate(keys,s,han(reply));
        out<<" {L\""<<cue<<"\",L\""<<reply<<"\",\""<<parts<<"\"},\n";
    });
    require(seen.size()>=30 && seen.size()<65536,"wrong number of replies");
    out<<"};\n";
}
}
int main(int argc,char** argv) try {
    require(argc==5,"usage: topics topics.tsv dialogues.tsv lexicon.tsv topics.inc");
    auto keys=readings(argv[3]);
    Corpus corpus;
    corpus.load(argv[1],keys);
    std::ofstream output(argv[4],std::ios::binary);
    output.exceptions(std::ios::badbit|std::ios::failbit);
    output<<"// Generated from the BaiZhi-IMC topic and dialogue tables. See data/README.md.\n";
    corpus.save(output);
    fit(output,corpus);
    prompts(output,argv[2],keys);
    output.close();
    return 0;
} catch(const std::exception& error) {
    std::cerr<<"Topic model: "<<error.what()<<'\n';
    return 1;
}
