// Retain compound-word evidence and the strongest independently supported
// directional associations. This command never reads evaluation fixtures.
#include "lexlinks_io.hpp"
#include "writing_data.hpp"
#include <cmath>
#include <memory>
#include <unordered_map>
#include <unordered_set>
using namespace baizhi;
using namespace baizhi::lexlinks;
using namespace writing_data;

namespace {
struct Item {uint32_t cue;Edge edge;uint32_t rank;};
struct Compound {std::wstring word; unsigned frequency;};
bool stronger(const Item& a,const Item& b) {
    if(a.rank!=b.rank)return a.rank>b.rank;
    if(a.cue!=b.cue)return a.cue<b.cue;
    return a.edge.target<b.edge.target;
}
uint64_t key(Text s) {
    uint64_t value=0;
    for(auto c:s)value=(value<<16)|uint16_t(c);
    return value;
}
struct Model {
    std::vector<Item> pool;
    void load(const char* name) {
        auto base=std::make_unique<Table>();
        lexlinks::import(name,*base);
        for(unsigned i=1;i<=base->info.rows;++i) {
            auto& row=base->terms[i];
            for(unsigned j=0;j<row.count;++j)
                pool.push_back({row.tag,base->edges[row.start+j],0});
        }
    }
    void compounds(const char* file) {
        std::unordered_map<uint32_t,uint64_t> verified;
        std::unordered_set<uint32_t> collisions;
        std::vector<Compound> longForms;
        verified.reserve(500000);
        lines(file,[&](Code line){
            auto input=take(line,'\t'),value=take(line,'\t');
            if(value.size()<6 || value.size()>21 || input.find_first_not_of("abcdefghijklmnopqrstuvwxyz ")!=input.npos)return;
            auto s=utf16(value);
            if(s.size()<2 || s.size()>7 || size_t(std::count(input.begin(),input.end(),' '))+1!=s.size())return;
            for(auto c:s)if(c<0x3400 || c>0x9fff)return;
            if(s.size()<=4) {
                uint32_t tag=forecast::token(s);
                auto [i,ok]=verified.try_emplace(tag,key(s));
                if(!ok && i->second!=key(s))collisions.insert(tag);
            }
            if(s.size()>=4 && number(line)>=16)longForms.push_back({std::move(s),number(line)});
        });
        auto verifiedTag=[&](Text s) -> uint32_t {
            auto tag=forecast::token(s);
            auto it=verified.find(tag);
            return it!=verified.end() && it->second==key(s) && !collisions.contains(tag)?tag:0u;
        };
        size_t before=pool.size();
        for(auto& c:longForms) {
            Text text=c.word;
            for(unsigned n=2;n<=3;n++){
                const auto len=text.size()-n;
                if(len<2 || len>4)continue;
                const auto x=verifiedTag(text.substr(0,n)),y=verifiedTag(text.substr(n));
                if(!x || !y || x==y)continue;
                // Preserve the relative order among very frequent compounds.
                // Premature saturation would turn the cap on a common cue
                // into a hash-order tie break among unrelated endings.
                const double evidence=std::min(.98,std::log1p(c.frequency/8.)/11.25);
                auto confidence=[&](double scale){return uint8_t(255*evidence*scale+.5);};
                // A whole phrase strongly supports the adjacent split.
                // Give it less weight when other words intervene.
                pool.push_back({x,{y,confidence(1),confidence(.67),confidence(.32),
                                   uint8_t(std::min(255u,c.frequency))},c.frequency});
            }
        }
        std::cout<<pool.size()-before<<" dictionary splits from "<<longForms.size()<<" compounds\n";
    }
    void compress(unsigned cap,const char* output) {
        std::sort(pool.begin(),pool.end(),[](auto& a,auto& b){
            return a.cue!=b.cue?a.cue<b.cue:a.edge.target<b.edge.target;
        });
        std::vector<Item> merged,row;
        merged.reserve(std::min<size_t>(2*cap,pool.size())+64);
        auto trim=[&](){
            if(merged.size()<=cap)return;
            std::nth_element(merged.begin(),merged.begin()+cap,merged.end(),stronger);
            merged.resize(cap);
        };
        for(size_t i=0;i<pool.size();) {
            row.clear();
            auto cue=pool[i].cue;
            while(i<pool.size() && pool[i].cue==cue) {
                Edge statistical{},lexical{};
                uint32_t lexicalCount=0;
                auto target=pool[i].edge.target;
                do {
                    const auto& item=pool[i++];
                    lexicalCount=std::max(lexicalCount,item.rank);
                    auto& left=item.rank?lexical:statistical;
                    const auto& right=item.edge;
                    left.adjacent=std::max(left.adjacent,right.adjacent);
                    left.nearby=std::max(left.nearby,right.nearby);
                    left.distant=std::max(left.distant,right.distant);
                    left.support=std::max(left.support,right.support);
                }while(i<pool.size() && pool[i].cue==cue && pool[i].edge.target==target);
                auto combine=[](unsigned a,unsigned b){
                    auto peak=std::max(a,b),other=std::min(a,b);
                    return uint8_t(peak+(255-peak)*other/640);
                };
                Edge e{target,combine(statistical.adjacent,lexical.adjacent),
                        combine(statistical.nearby,lexical.nearby),
                        combine(statistical.distant,lexical.distant),
                        std::max(statistical.support,lexical.support)};
                auto peak=std::max({e.adjacent,e.nearby,e.distant});
                unsigned priority=peak*100+e.adjacent*20+e.nearby*13+e.distant*8+
                                  unsigned(std::log2(1.+e.support)*275.)+lexical.adjacent*13+
                                  unsigned(std::log2(1.+lexicalCount)*125.);
                row.push_back({cue,e,priority});
            }
            if(row.size()>64) {
                std::nth_element(row.begin(),row.begin()+64,row.end(),stronger);
                row.resize(64);
            }
            merged.insert(merged.end(),row.begin(),row.end());
            if(merged.size()>=2*cap)trim();
        }
        trim();
        std::sort(merged.begin(),merged.end(),[](auto& a,auto& b){
            return a.cue!=b.cue?a.cue<b.cue:a.edge.target<b.edge.target;
        });
        struct Group {unsigned first,last,rank;};
        std::vector<Group> groups;
        for(unsigned i=0;i<merged.size();) {
            unsigned start=i,rank=0;
            do{rank=std::max(rank,merged[i++].rank);}while(i<merged.size() && merged[i].cue==merged[start].cue);
            groups.push_back({start,i,rank});
        }
        std::sort(groups.begin(),groups.end(),[](auto& a,auto& b){
            return a.rank!=b.rank?a.rank>b.rank:a.first<b.first;
        });
        if(groups.size()>maxRows)groups.resize(maxRows);
        auto m=std::make_unique<Table>();
        m->info.magic=signature;m->info.version=1;
        for(auto g:groups) {
            auto& r=m->terms[++m->info.rows];
            r={merged[g.first].cue,m->info.links,uint16_t(g.last-g.first),0};
            for(auto j=g.first;j<g.last;j++)m->edges[m->info.links++]=merged[j].edge;
        }
        require(m->info.valid(),"invalid final table");
        std::ofstream out(output,std::ios::binary);
        auto put=[&](auto* p,unsigned n){out.write(reinterpret_cast<const char*>(p),sizeof(*p)*n);};
        put(&m->info,1);put(m->terms+1,m->info.rows);put(m->edges,m->info.links);
        out.close();require(bool(out),"output failed");
        lexlinks::import(output,*m);
        std::cout<<m->info.rows<<" cues, "<<m->info.links<<" directed links, "<<fs::file_size(output)<<" bytes\n";
    }
};
}
int main(int argc,char** argv)try {
    require(argc>=4,"expected lexicon.tsv maximum-links output.bzk [corpus.bzk...]");
    Model model;
    auto cap=number(argv[2]);require(cap && cap<=maxLinks,"invalid edge cap");
    for(int i=4;i<argc;++i)model.load(argv[i]);
    model.compounds(argv[1]);
    model.compress(cap,argv[3]);
} catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
