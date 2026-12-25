// Offline position-aware character network. The deployed kernel is
// engine/phrase_network.h. The original GRU and its user adapters stay
// unchanged: embeddings learned for this job use an independent alphabet.
#include "phrase_network.h"
#include "writing_data.hpp"
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <numeric>
#include <chrono>
namespace {
using namespace writing_data;
using Token=uint16_t;
constexpr int dim=BZP_H, symbols=BZP_SYMBOLS, radius=BZP_RADIUS;
struct Span {unsigned start;uint16_t count;uint8_t rate;};
struct Data {
    std::vector<Span> spans;
    std::vector<Token> chars;
    void add(Text text,unsigned rate,bool edges) {
        require(text.size()<65535 && chars.size()+text.size()+2*radius<UINT32_MAX,"training input too large");
        size_t at=chars.size();
        chars.resize(at+radius,0);
        if(edges) chars.back()=BZP_START;
        spans.push_back({unsigned(chars.size()),uint16_t(text.size()),uint8_t(rate)});
        chars.insert(chars.end(),text.begin(),text.end());
        chars.resize(chars.size()+radius,0);
        if(edges) chars[chars.size()-radius]=BZP_STOP;
    }
    void encode(const BzpNet& net) {
        for(auto& t:chars) if(t>=BZP_FIRST) t=bzp_id(&net,t);
    }
};
// Position-specific embeddings followed by a clipped linear activation.
// Four hard and random negatives approximate the relative order needed
// for homophones and syllables compressed to the same initial.
struct alignas(64) Row {float v[dim];};
struct Trainer {
    BzpNet net{};
    Row inputs[BZP_SLOTS][symbols]{},outputs[symbols]{};
    std::vector<Token> any;
    std::map<std::string,std::vector<Token>> sounds;
    std::array<std::vector<Token>,26> initials;
    const std::vector<Token>* syllable[symbols]{},*initial[symbols]{};
    Generator rng;
    void prepare(const fs::path& root,const Data& data) {
        std::vector<uint64_t> counts(65536);
        for(auto span:data.spans)
            for(unsigned i=0;i<span.count;++i)
                counts[data.chars[span.start+i]]+=span.rate;
        std::vector<Token> letters;
        for(int i=0x3400;i<=0x9fff;++i) if(counts[i]) letters.push_back(Token(i));
        std::sort(letters.begin(),letters.end(),[&](Token a,Token b){
            return counts[a]>counts[b] || (counts[a]==counts[b] && a<b);
        });
        letters.resize(std::min<size_t>(letters.size(),symbols-BZP_FIRST));
        std::vector<unsigned> weight(65536);
        std::vector<std::string> pronunciation(65536);
        auto path=(root/"dictionaries"/"han.tsv").string();
        lines(path.c_str(),[&](Code s) {
            auto ch=han(take(s,'\t'));
            auto code=take(s,'\t');
            unsigned strength=number(s);
            if(ch.size()!=1 || code.empty() || code.front()<'a' || code.front()>'z') return;
            auto c=ch[0];
            if(pronunciation[c].empty() || weight[c]<strength) {
                weight[c]=strength;
                pronunciation[c]=code;
            }
        });
        int next=BZP_FIRST;
        uint64_t covered=0;
        for(auto c:letters) {
            const auto id=Token(next++);
            net.symbols[c]=id;
            covered+=counts[c];
            auto& key=pronunciation[c];
            auto* s=key.empty()?nullptr:&sounds[key];
            auto* init=key.empty()?nullptr:&initials[key.front()-'a'];
            syllable[id]=s;initial[id]=init;
            // Sampling proportional to a sublinear function of character
            // frequency avoids selecting only function words as negatives.
            unsigned n=1+unsigned(std::pow(counts[c]/100.,.65));
            any.insert(any.end(),n,id);
            if(s) s->insert(s->end(),n,id);
            if(init) init->insert(init->end(),n,id);
        }
        require(letters.size()>1000 && sounds.size()>200,"insufficient character coverage");
        std::cout<<letters.size()<<" symbols, weighted coverage "<<100.*covered/
                 std::accumulate(counts.begin(),counts.end(),uint64_t(0))<<"%"<<std::endl;
        for(auto& group:inputs) for(int i=1;i<next;++i)
            for(float& x:group[i].v) x=(int(rng.pick(65536))-32768)*(.115f/32768);
        for(int i=BZP_FIRST;i<next;++i)
            for(float& x:outputs[i].v) x=(int(rng.pick(65536))-32768)*(.08f/32768);
    }
    Token contrast(Token truth,unsigned which,Generator& gen) const {
        auto* sample=which==0?syllable[truth]:which==1?initial[truth]:&any;
        if(sample && !sample->empty()) {
            for(int k=0;k<5;++k) {
                Token other=(*sample)[gen.pick(unsigned(sample->size()))];
                if(other!=truth) return other;
            }
        }
        for(;;) {Token other=any[gen.pick(unsigned(any.size()))]; if(other!=truth) return other;}
    }
    void update(const Token* center,float rate) {
        auto truth=*center;
        if(!truth) return;
        Row* rows[radius*2];unsigned nearCount=0,n=0;
        // Include incomplete contexts so a word still in progress does not
        // need an artificial sentence-end prediction to score well.
        const int end=rng.pick(5)?radius:int(rng.pick(3));
        for(int d=1;d<=radius;++d) {
            int slot=d<=3?2*(d-1):6;
            if(center[-d]) rows[n++]=&inputs[slot][center[-d]];
            if(d<=end && center[d]) rows[n++]=&inputs[slot+1][center[d]];
            if(d==3) nearCount=n;
        }
        if(!n) return;
        Row sum{},h{},grad{};
        for(unsigned r=nearCount;r<n;++r) for(int j=0;j<dim;++j) sum.v[j]+=rows[r]->v[j];
        for(int j=0;j<dim;++j) sum.v[j]*=(1.f/3);
        for(unsigned r=0;r<nearCount;++r) for(int j=0;j<dim;++j) sum.v[j]+=rows[r]->v[j];
        for(int j=0;j<dim;++j) h.v[j]=std::clamp(sum.v[j],-1.f,1.f);
        auto& a=outputs[truth];
        for(int k=0;k<4;++k) {
            auto& b=outputs[contrast(truth,k,rng)];
            float margin=0;
            for(int j=0;j<dim;++j) margin+=h.v[j]*(a.v[j]-b.v[j]);
            const float step=rate/(1.f+std::exp(std::clamp(margin,-14.f,14.f)));
            for(int j=0;j<dim;++j) {
                grad.v[j]+=step*(a.v[j]-b.v[j]);
                a.v[j]=std::clamp(a.v[j]+step*h.v[j],-3.95f,3.95f);
                b.v[j]=std::clamp(b.v[j]-step*h.v[j],-3.95f,3.95f);
            }
        }
        for(int j=0;j<dim;++j) if(std::abs(sum.v[j])>=1.f) grad.v[j]=0;
        for(unsigned r=0;r<n;++r) {
            const float f=r<nearCount?1.f:1.f/3;
            for(int j=0;j<dim;++j)
                rows[r]->v[j]=std::clamp(rows[r]->v[j]+grad.v[j]*f,-1.95f,1.95f);
        }
    }
    void quantize() {
        for(unsigned c=0;c<symbols;++c) for(int j=0;j<dim;++j) {
            for(int slot=0;slot<BZP_SLOTS;++slot)
                net.context[slot][c][j]=int8_t(std::lround(inputs[slot][c].v[j]*float(BZP_INPUT_SCALE)));
            net.output[c][j]=int8_t(std::lround(outputs[c].v[j]*float(BZP_OUTPUT_SCALE)));
        }
    }
    void measure(const Data& sample) const {
        // Fixed negatives independent of the training generator. Floor ties
        // to half a win and evaluate the exact quantized inference kernel.
        Generator gen{41792};unsigned wins[3]{},n=0;
        double loss=0;
        for(auto span:sample.spans) for(int i=0;i<span.count;++i) {
            auto p=&sample.chars[span.start+i];
            if(!*p) continue;
            BzpHidden hidden;
            bzp_hidden(&net,p,&hidden);
            float s=bzp_logit(&net,&hidden,*p);
            for(unsigned k=0;k<3;++k) {
                float delta=s-bzp_logit(&net,&hidden,contrast(*p,k,gen));
                wins[k]+=delta>0 ? 2:delta==0?1:0;
                loss+=std::log1p(std::exp(-double(delta)));
            }
            ++n;
        }
        if(n) std::cout<<" evalPairs="<<3*n<<" loss="<<loss/(3*n)
               <<" soundPool="<<wins[0]*50./n<<" initialPool="<<wins[1]*50./n
               <<" commonPool="<<wins[2]*50./n;
    }
};
}
int main(int argc,char** argv) try {
    require(argc==5,"usage: phrase-train <prepared root> <sources.tsv> <epochs> <output>");
    fs::path root(argv[1]);const unsigned epochs=number(argv[3]);
    require(epochs && epochs<=50,"invalid epoch count");
    Data train,eval;
    for(auto& src:sources(argv[2])) {
        sentences(root,src,[&](Text text){train.add(text,src.rate,true);});
        sentences(root,src,[&](Text text){eval.add(text,100,true);},true);
    }
    auto chars=train.chars.size()-2*radius*train.spans.size();
    size_t terms=0;
    words(root,[&](Text word,unsigned frequency,Code source){
        // No synthetic boundaries on reference words. Restrict domain
        // dictionaries to common terms and avoid memorising name lists.
        if(word.size()>6 || source=="thu-lishimingren" || source=="thu-diming") return;
        if(source=="jieba-dict" && frequency<5) return;
        train.add(word,source=="jieba-dict"?45:25,false);
        ++terms;
    });
    std::cout<<chars<<" text characters, "<<terms<<" dictionary terms"<<std::endl;
    auto trainer=std::make_unique<Trainer>();
    trainer->prepare(root,train);
    train.encode(trainer->net);eval.encode(trainer->net);
    std::vector<unsigned> order(train.spans.size());
    std::iota(order.begin(),order.end(),0u);
    uint64_t steps=0;
    auto begin=std::chrono::steady_clock::now();
    for(unsigned epoch=0;epoch<epochs;++epoch) {
        trainer->rng.shuffle(order);
        float lr=.029f*(1.f-.83f*epoch/std::max(1u,epochs-1));
        for(unsigned i:order) {
            auto span=train.spans[i];
            if(trainer->rng.pick(100)>=span.rate) continue;
            for(int j=0;j<span.count;++j) {
                auto p=&train.chars[span.start+j];
                if(*p) {trainer->update(p,lr);++steps;}
            }
        }
        trainer->quantize();
        std::cout<<"epoch="<<epoch+1<<" updates="<<steps<<" lr="<<lr;
        trainer->measure(eval);
        std::cout<<" elapsed="<<std::chrono::duration<double>(std::chrono::steady_clock::now()-begin).count()
                 <<"s"<<std::endl;
        std::ofstream out(argv[4],std::ios::binary);
        out.write(reinterpret_cast<const char*>(&trainer->net),sizeof(BzpNet));
        out.close();
        require(bool(out),"network output failed");
    }
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"phrase-train: "<<e.what()<<'\n';
    return 1;
}
