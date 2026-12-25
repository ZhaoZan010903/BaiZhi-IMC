// Offline update of a full, fixed-size forecast graph. The second input
// must be trained on the first one's corpus plus the new conversations.
// Neither a client-side second model nor a new file format is needed.
#include "forecast_io.hpp"
#include <algorithm>
#include <filesystem>
#include <memory>
#include <vector>

namespace {
using namespace baizhi::forecast;
using corpus::require;
using Graph=std::unique_ptr<Table>;

Graph load(const char* path) {
    auto model=std::make_unique<Table>();
    baizhi::forecast::import(path,*model);
    std::vector<unsigned> row(vocabularySize);
    for(unsigned i=1;i<=model->info.terms;++i) {
        for(unsigned j=0;j<model->terms[i].count();++j) {
            auto id=model->links[i][j].target;
            require(row[id]!=i,"duplicate forecast edge");
            row[id]=i;
        }
    }
    return model;
}

bool replyContext(const Table& m,unsigned id) {
    if(m.terms[id].reply()) return true;
    for(unsigned j=0;j<m.terms[id].count();++j)
        if(m.terms[m.links[id][j].target].reply()) return true;
    return false;
}

void updateVocabulary(Table& base,const Table& expanded) {
    // An incoming edge also supports the lexical entry in a different
    // context. Retire only rare, absent, weakly connected entries. Keep
    // every approved response and every source of a response.
    std::vector<unsigned> incoming(vocabularySize);
    for(unsigned i=1;i<=base.info.terms;++i)
        for(unsigned j=0;j<base.terms[i].count();++j) ++incoming[base.links[i][j].target];

    std::vector<std::pair<unsigned,Id>> weak;
    for(unsigned i=1;i<=base.info.terms;++i) {
        const auto& t=base.terms[i];
        const unsigned support=t.count()+5*incoming[i];
        if(support<16 && t.salience==255 && !expanded.lookup(t.text()) && !replyContext(base,i))
            weak.emplace_back(support,Id(i));
    }
    std::sort(weak.begin(),weak.end());

    // The trainer emits terms in descending frequency/lexical priority.
    // Select replacements against the original index, before reusing IDs.
    std::vector<Id> insertions;
    for(unsigned i=1;i<=expanded.info.terms && insertions.size()<weak.size();++i) {
        const auto& t=expanded.terms[i];
        if(!t.reply() && t.count()>=24 && !base.find(t.tag)) insertions.push_back(Id(i));
    }
    std::vector<bool> replaced(vocabularySize);
    for(size_t k=0;k<insertions.size();++k) {
        const auto id=weak[k].second;
        base.terms[id]=expanded.terms[insertions[k]];
        base.terms[id].edges=0;
        replaced[id]=true;
    }
    std::fill(std::begin(base.index),std::end(base.index),Id{});
    for(unsigned i=1;i<=base.info.terms;++i) {
        auto& t=base.terms[i];
        auto* row=base.links[i];
        // Never direct an old association to the new occupant of an ID.
        auto last=std::remove_if(row,row+t.count(),[&](Link e){return replaced[e.target];});
        t.edges=uint8_t((t.reply()?128:0)|(last-row));
        require(base.insert(Id(i)),"cannot index updated terms");
    }
    std::cout<<insertions.size()<<" low-support entries replaced\n";
}

struct Pair {Link existing{},observed{};bool preserve{};};
struct Option {int priority;Link edge;};

void combine(Table& base,const Table& expanded) {
    std::vector<Id> map(vocabularySize);
    for(unsigned i=1;i<=expanded.info.terms;++i)
        map[i]=base.lookup(expanded.terms[i].text());

    std::vector<Pair> evidence(vocabularySize);
    std::vector<Id> touched;
    std::vector<Option> candidates;
    base.info.lines=expanded.info.lines;
    base.info.dialogs=expanded.info.dialogs;
    base.info.turns=expanded.info.turns;
    base.info.edges=0;
    for(unsigned i=1;i<=base.info.terms;++i) {
        auto& t=base.terms[i];
        const Id source=expanded.lookup(t.text());
        if(!source) {base.info.edges+=t.count();continue;}
        const auto& extra=expanded.terms[source];
        // Average the two priors, preserving the calibration of replies.
        if(!replyContext(base,i)) t.salience=uint8_t((t.salience+extra.salience+1)/2);
        touched.clear();candidates.clear();
        for(unsigned j=0;j<t.count();++j) {
            const auto e=base.links[i][j];
            evidence[e.target]={e,{},j<fanout/4 || base.terms[e.target].reply()};
            touched.push_back(e.target);
        }
        for(unsigned j=0;j<extra.count();++j) {
            const auto e=expanded.links[source][j];
            const auto id=map[e.target];
            // A new corpus may inform typed predictions. It cannot grant
            // permission for any additional automatic reply or cue.
            if(!id || base.terms[id].reply()) continue;
            if(!evidence[id].existing.target) touched.push_back(id);
            evidence[id].observed={id,e.nearScore,e.turnScore};
        }
        for(auto id:touched) {
            const auto [old,added,preserve]=evidence[id];
            evidence[id]={};
            // The training sets overlap. Take the stronger observation,
            // with a modest discount for the expanded domain, never a sum.
            auto strength=[](unsigned a,unsigned b){return uint8_t(std::max(a,(9*b+5)/10));};
            const auto nearScore=strength(old.nearScore,added.nearScore);
            const auto turnScore=strength(old.turnScore,added.turnScore);
            const int score=10*std::max(nearScore,turnScore)+3*std::min(nearScore,turnScore);
            if(score>=100 || preserve) candidates.push_back({score+(preserve?5000:0),{id,nearScore,turnScore}});
        }
        const auto n=std::min<size_t>(candidates.size(),fanout);
        std::partial_sort(candidates.begin(),candidates.begin()+n,candidates.end(),[](const Option& a,const Option& b) {
            return a.priority!=b.priority?a.priority>b.priority:a.edge.target<b.edge.target;
        });
        for(size_t j=0;j<n;++j) base.links[i][j]=candidates[j].edge;
        t.edges=uint8_t((t.reply()?128:0)|n);
        base.info.edges+=unsigned(n);
    }
}

void save(const Table& m,const char* path) {
    require(m.info.valid(),"invalid updated forecast metadata");
    std::ofstream out(path,std::ios::binary);
    auto put=[&](const auto& value){out.write(reinterpret_cast<const char*>(&value),sizeof value);};
    put(m.info);
    for(unsigned i=1;i<=m.info.terms;++i) {
        const auto& t=m.terms[i];
        put(t.tag);put(t.size);put(t.length);put(t.salience);put(t.edges);
        out.write(reinterpret_cast<const char*>(t.value),2*t.size);
        out.write(t.reading,t.length);
        for(unsigned j=0;j<t.count();++j) put(m.links[i][j]);
    }
    out.close();
    require(bool(out),"cannot write forecast update");
    std::cout<<m.info.terms<<" terms, "<<m.info.edges<<" directed associations\n";
}
}

int main(int argc,char** argv) try {
    require(argc==4,"usage: forecast-update original.bzf expanded.bzf output.bzf");
    namespace fs=std::filesystem;
    if(fs::exists(argv[3])) require(!fs::equivalent(argv[1],argv[3]) && !fs::equivalent(argv[2],argv[3]),
                                   "use a separate output path for the forecast update");
    const auto base=load(argv[1]),expanded=load(argv[2]);
    require(base->info.terms==vocabularySize-1 && expanded->info.terms==base->info.terms &&
            expanded->info.dialogs>base->info.dialogs && expanded->info.turns>base->info.turns &&
            expanded->info.lines>base->info.lines,"expected a full original graph and an expanded dialogue graph");
    updateVocabulary(*base,*expanded);
    combine(*base,*expanded);
    save(*base,argv[3]);
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"forecast-update: "<<e.what()<<"\n";
    return 1;
}
