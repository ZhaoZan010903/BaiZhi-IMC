#include "lexicon.hpp"
#include "rerank.hpp"
#include "fixture.hpp"
#include <fstream>
#include <iostream>
#include <set>

namespace {
using namespace baizhi;
using namespace baizhi::format;
namespace fs=std::filesystem;
void check(bool ok,const char* what) {if(!ok) throw std::runtime_error(what);}

// At every edit site of every eligible reading, change the affected letters
// and verify the original dictionary key is still reachable. An omitted
// window is independent of its contents, so one substitution per site is
// sufficient to exercise both sides of all window boundaries.
unsigned edits(const Lexicon& lex,std::string_view key,correction::Scope scope) {
    using namespace correction;
    const bool tail=scope==Scope::Tail;
    const unsigned first=tail?minTail:minFull,last=tail?maxTail:maxFull;
    if(key.size()+1<first || key.size()>last+1) return 0;
    unsigned count=0;
    std::string input;
    input.reserve(key.size()+1);
    auto probe=[&](unsigned pos,unsigned removed,unsigned added) {
        if(input.size()<first || input.size()>last) return;
        check(lex.edits(input,scope).allows(pos,removed,added),"spelling filter lost a valid edit");
        ++count;
    };
    for(unsigned p=0;p<=key.size();++p) {
        input=key;
        input.insert(p,1,'a');
        probe(p,1,0);
        if(p==key.size()) break;
        input=key;
        input.erase(p,1);
        probe(p,0,1);
        input=key;
        input[p]=input[p]=='x'?'b':'x';
        probe(p,1,1);
        if(p+1<key.size()) {
            input=key;
            std::swap(input[p],input[p+1]);
            probe(p,2,2);
        }
    }
    return count;
}

// Compare actual lookup results for every key, including the unaligned
// UTF-16 byte keys used for suggestions. Test the sorted fallback separately.
void index(const wchar_t* path,const Lexicon& indexed) {
    Mapping m;
    uint32_t size{};
    auto data=static_cast<const char*>(m.map(path,0,size));
    check(data && size>=sizeof(Header),"dictionary mapping");
    const auto& h=*reinterpret_cast<const Header*>(data);
    const auto extra=indexOffset(h.bytes);
    check(size==extra+sizeof(Index)+4*lookupSlots+sizeof(sequence::Bundle)+sizeof(correction::EditFilter),
          "exact model and spelling index extent");
    check(h.start[buckets]==h.groups && h.groups>600000 && h.bytes==indexed.size(),"record identity");
    fixture::Profile sample;
    auto filename=sample.stem+L".lex";
    auto write=[&](uint32_t n,bool corrupt=false) {
        std::ofstream out(fs::path(filename),std::ios::binary);
        out.write(data,n);
        if(corrupt) {out.seekp(extra);out.put('\0');}
        out.close();
        check(bool(out),"isolated test dictionary");
    };
    write(h.bytes);
    {
        Lexicon sorted;
        check(sorted.open(filename) && !sorted.model() && sorted.size()==indexed.size(),"sorted dictionary");
        auto offsets=reinterpret_cast<const uint32_t*>(&h+1);
        unsigned long long total=0,fullSites=0,tailSites=0;
        for(unsigned b=0;b<buckets;++b) {
            auto table=b<fullBuckets ? Full:b<fullBuckets+shortBuckets ? Short:Next;
            for(uint32_t i=h.start[b];i<h.start[b+1];++i) {
                check(offsets[i]+sizeof(Group)<=offsets[i+1] && offsets[i+1]<=h.bytes,"group bounds");
                auto& g=*reinterpret_cast<const Group*>(data+offsets[i]);
                auto begin=reinterpret_cast<const char*>(&g+1);
                check(begin+g.bytes<=data+offsets[i+1],"key length");
                std::string_view key(begin,g.bytes);
                check(bucket(table,key)==b,"bucket");
                bool full=false,tail=false;
                auto visit=[&](const Lexicon& lex) {
                    unsigned n=0;
                    auto pos=offsets[i]+sizeof(Group)+((g.bytes+1u)&~1u);
                    lex.visit(table,key,[&](Hit hit) {
                        check(hit.record==pos && !hit.text.empty(),"ordered record parity");
                        if(table==Full) {
                            full|=hit.weight>=11;
                            tail|=hit.weight>=15 && hit.text.size()>1;
                        }
                        pos+=sizeof(Record)+2*(hit.text.size()+hit.count);
                        ++n;
                        return true;
                    });
                    check(n==g.count && pos==offsets[i+1],"all records reached");
                };
                visit(sorted);visit(indexed);
                if(full) fullSites+=edits(indexed,key,correction::Scope::FullWord);
                if(tail) tailSites+=edits(indexed,key,correction::Scope::Tail);
                total+=g.count;
            }
        }
        std::cout<<"PASS "<<h.groups<<" indexed and sorted groups, "<<total<<" ordered records\n";
        check(fullSites>1000000 && tailSites>100000,"missing spelling filter coverage");
        unsigned skipped=0;
        for(char c='a';c<='z';++c)
            skipped+=indexed.edits(std::string(20,c),correction::Scope::FullWord).empty();
        check(skipped>0,"spelling filter has no effect");
        std::cout<<"PASS spelling filter retained "<<fullSites<<" word and "<<tailSites<<" tail edits\n";
    }
    auto reject=[&](uint32_t n,const char* why,bool corrupt=false) {
        write(n,corrupt);
        Lexicon broken;
        check(!broken.open(filename),why);
        check(!broken && !broken.model(),"failed open keeps no active model");
    };
    reject(h.bytes-1,"truncated records");
    reject(extra+sizeof(Index),"missing index");
    reject(size-sizeof(correction::EditFilter)-1,"truncated network");
    reject(size-1,"truncated spelling index");
    reject(size,"corrupt index signature",true);
    const uint32_t start=extra+sizeof(Index)+4*lookupSlots;
    // V0.9.0 through V0.9.2 end with the same spelling filter
    // but have shorter parameter blocks. Exercise each length with the
    // current dictionary's original record and index bytes.
    for(uint32_t legacy:{uint32_t(sizeof(sequence::Weights)),uint32_t(sizeof(sequence::LegacyBundle)),
                         sequence::bundle092,sequence::readerBundle,sequence::listenerBundle,sequence::continuationBundle}) {
        std::ofstream out(fs::path(filename),std::ios::binary);
        out.write(data,start+legacy);
        out.write(data+size-sizeof(correction::EditFilter),sizeof(correction::EditFilter));
        out.seekp(extra+offsetof(Index,modelBytes));
        out.write(reinterpret_cast<const char*>(&legacy),sizeof(legacy));
        out.close();
        check(bool(out),"legacy test dictionary");
        Lexicon old;
        const bool context=legacy>=sequence::bundle092;
        check(old.open(filename) && old.model() && !old.lexlinksModel() &&
              bool(old.continuations())==(legacy==sequence::continuationBundle) &&
              bool(old.listenerModel())==(legacy>=sequence::listenerBundle) &&
              bool(old.reader())==(legacy>=sequence::readerBundle) && bool(old.writing())==context &&
              bool(old.forecastModel())==context && bool(old.wordRelations())==context &&
              bool(old.conditionalModel())==context && bool(old.expandedWriting())==context,"read legacy dictionary");
        check(old.size()==indexed.size(),"legacy record offsets");
        const bool spoken=legacy>=sizeof(sequence::LegacyBundle);
        check(bool(old.usage())==spoken && bool(old.spoken())==spoken,"legacy feature selection");
        if(spoken && !context) check(old.spoken()->score(L"你好")==sequence::Spoken{indexed.spoken()->base}.score(L"你好"),
                         "legacy spoken weights");
    }
    for(size_t offset:{offsetof(sequence::Bundle,forecast),offsetof(sequence::Bundle,distribution),
                       offsetof(sequence::Bundle,conditional),offsetof(sequence::Bundle,expanded),
                       offsetof(sequence::Bundle,reader),offsetof(sequence::Bundle,listener),
                       offsetof(sequence::Bundle,listener)+offsetof(listener::Header,dictionary),
                       offsetof(sequence::Bundle,continuations),
                       offsetof(sequence::Bundle,continuations)+offsetof(continuation::Header,dictionary),
                       offsetof(sequence::Bundle,links)}) {
        write(size);
        std::fstream corrupt(fs::path(filename),std::ios::in|std::ios::out|std::ios::binary);
        corrupt.seekp(start+offset);corrupt.put(char(data[start+offset]^1));corrupt.close();
        Lexicon invalid;
        check(corrupt && !invalid.open(filename) && !invalid.forecastModel() && !invalid.wordRelations() &&
              !invalid.conditionalModel() && !invalid.continuations() && !invalid.lexlinksModel(),
              "reject incompatible context model");
    }
    write(size);
    std::fstream out(fs::path(filename),std::ios::in|std::ios::out|std::ios::binary);
    out.seekp(start+sizeof(sequence::LegacyBundle)+offsetof(sequence::ModelInfo,dimensions));
    out.put(0);
    out.close();
    Lexicon broken;
    check(out && !broken.open(filename) && !broken.writing() && !broken.spoken(),
          "reject incompatible writing dimensions");
}

void neural(const BzpNet& net) {
    check(bzp_id(&net,L'我')>=BZP_FIRST && bzp_id(&net,L'的')>=BZP_FIRST,"missing frequent symbols");
    for(auto x:net.symbols) check(x<BZP_SYMBOLS,"invalid symbol table");
    auto invalid=std::make_unique<BzpNet>();
    invalid->symbols[L'人']=65535;
    check(bzp_id(invalid.get(),L'人')==0,"damaged symbol fallback");
    constexpr std::wstring_view text=L"我们明天下午一起讨论新产品的需求和项目进度";
    uint16_t tokens[2*BZP_RADIUS+1]{};
    static_assert(text.size()>=std::size(tokens));
    for(size_t i=0;i<std::size(tokens);++i) tokens[i]=bzp_id(&net,text[i]);
    auto center=tokens+BZP_RADIUS;
    BzpHidden hidden{},masked{};
    bzp_hidden(&net,center,&hidden);
    auto target=*center;
    *center=0;
    bzp_hidden(&net,center,&masked);
    int sum=0,nonzero=0;
    for(int k=0;k<BZP_H;++k) {
        int close=0,distant=0;
        for(int i=-BZP_RADIUS;i<=BZP_RADIUS;++i) if(i && center[i]) {
            int index=2*std::min(3,std::abs(i)-1)+(i>0);
            auto value=net.context[index][center[i]][k];
            if(std::abs(i)<=3) close+=value; else distant+=value;
        }
        const int value=std::clamp<int>(close+distant/3,-BZP_INPUT_SCALE,BZP_INPUT_SCALE);
        check(value==hidden.h[k] && value==masked.h[k],"integer inference and masking");
        nonzero+=value!=0;
        sum+=value*net.output[target][k];
    }
    check(nonzero && sum && bzp_logit(&net,&hidden,target)==float(sum)/(BZP_INPUT_SCALE*BZP_OUTPUT_SCALE),
          "quantized projection");
    check(bzp_logit(&net,&hidden,0)==0 && bzp_logit(&net,&hidden,65535)==0,"invalid projection targets");
}

void scores(const Lexicon& lex) {
    auto model=lex.model();
    check(model!=nullptr,"missing sentence model");
    auto verify=[](const auto& bank) {
        unsigned n=0;
        for(unsigned i=0;i<std::size(bank.cells);++i) {
            auto cell=bank.cells[i];
            if(!cell) continue;
            auto id=(cell&~255u)|(i&255u);
            check(int8_t(cell)!=0 && bank.lookup(id)==int8_t(cell),"bounded weight lookup");
            ++n;
        }
        return n;
    };
    auto active=verify(model->phrasing),lexical=verify(model->lexical);
    check(lex.usage() && verify(*lex.usage())>40000,"missing composition priors");
    auto speech=lex.spoken();
    check(speech && speech->base && verify(speech->base->gains)>300000,"missing spoken backoff coefficients");
    check(lex.reader() && lex.reader()->valid() && lex.reader()->info.targets>1000000,"missing phonetic reader");
    check(lex.listenerModel() && lex.listenerModel()->valid(*lex.reader()) &&
          lex.listenerModel()->info.targets>1000000,"missing history model");
    auto writing=lex.writing();
    check(writing && writing==speech->writing && writing->info.valid(),"missing writing model");
    check(verify(writing->characters.gains)==writing->info.entries && writing->info.entries>500000,
          "writing coefficient count");
    neural(writing->network);
    auto expanded=lex.expandedWriting();
    check(expanded && expanded!=writing && expanded->info.valid() &&
          verify(expanded->characters.gains)==expanded->info.entries,"expanded writing model");
    neural(expanded->network);
    check(ranking::route(lex,L"明天见")==writing,"short text uses general weights");
    unsigned alternatives=0;
    for(auto text:{L"本季度公司实现营业收入增长",L"证券市场的交易量有所下降",
                   L"上市公司的股东大会",L"中国经济的发展速度",L"请问如何解决这个问题",
                   L"近日举行的新闻发布会上",L"我们公司今年的净利润同比增长"})
        alternatives+=ranking::route(lex,text)==expanded;
    check(alternatives>0,"expanded model reachable");
    std::cout<<"PASS "<<writing->info.characters<<" Chinese training characters, "<<writing->info.dictionary
             <<" terms, "<<writing->info.entries<<" new coefficients and masked inference\n";
    check(speech->score(L"你什么时候回来")>speech->score(L"来回候时么什你"),"spoken order");
    check(active>40000 && lexical>300000,"missing learned features");
    int covered=0;
    for(std::wstring_view text:{L"我们一起去吃饭",L"大家明天早上好",L"你什么时候有空",L"妈妈刚回家",L"出门记得关灯"}) {
        auto total=model->inside(text);
        covered+=total>0;
        for(size_t i=0;i<=text.size();++i) {
            auto left=text.substr(0,i),right=text.substr(i);
            auto bridge=model->join(left,right.empty()?0:right[0],right.size()<2?0:right[1]);
            check(total==model->inside(left)+bridge+model->inside(right),"segmentation invariant");
        }
    }
    check(covered>=4,"unexpected score polarity");
    Preferences prefs;
    Habits habits;
    auto paths=[&](std::string_view keys,bool on) {
        auto pool=decode(lex,prefs,habits,keys,{},nullptr,{.typoCorrections=false,.fuzzy=false,.longSentences=on,.priorReading={}});
        std::set<std::wstring> seen;
        for(auto& row:pool) {
            check(row.used<=keys.size() && !row.corrected,"literal spelling only");
            check(seen.insert(row.text).second,"duplicate full path");
        }
        return pool;
    };
    auto key=std::string_view("woganggangzaikaishipinhuiyi");
    auto ranked=paths(key,true),single=paths(key,false);
    auto count=[&](const auto& rows) {
        return std::count_if(rows.begin(),rows.end(),[&](const auto& c){return c.used==key.size() && c.text.size()==9;});
    };
    check(count(ranked)>=2 && count(single)==1,"alternative sentence paths and switch");
    auto complete=[&](std::wstring_view previous,bool enabled) {
        DecodeOptions options;
        options.contextModel=enabled;
        auto choices=decode(lex,prefs,habits,"gui",previous,nullptr,options);
        check(!choices.empty() && choices.front().exact && !choices.front().corrected,"unexpected repair");
        return choices.front().text;
    };
    check(complete(L"价格比较",true)==L"贵" && complete(L"价格比较",false)!=L"贵","cross-commit homophone model");
    check(complete({},true)==complete({},false),"no evidence at start");
    auto literal=paths("haodi",true);
    check(!literal.empty() && literal.front().text==L"好滴" && literal.front().exact,"exact word protection");
    std::cout<<"PASS "<<active<<" phrasing + "<<lexical<<" context weights, word boundaries, alternatives, switches and corruption checks\n";
}
}
int wmain(int argc,wchar_t** argv) try {
    if(argc!=2) return 2;
    Lexicon lex;
    check(lex.open(argv[1]),"open current dictionary");
    index(argv[1],lex);
    scores(lex);
    return 0;
} catch(const std::exception& ex) {
    std::cerr<<"Sequence test: "<<ex.what()<<'\n';
    return 1;
}
