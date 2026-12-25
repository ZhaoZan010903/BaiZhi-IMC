// Structural tests use real exported tables, synthetic edge cases and
// known links. See tests/generalization.js for held-out text accuracy.
#include "phoneme_search.hpp"
#include "sense.hpp"
#include "lexlinks.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace baizhi;
using namespace baizhi::phoneme;
void check(bool condition,const char* msg) {
    if(!condition) throw std::runtime_error(msg);
}
void continuationChecks(const Lexicon& lex) {
    namespace ct=baizhi::continuation;
    const auto* model=lex.continuations();
    const auto* reader=lex.reader();
    const auto* listener=lex.listenerModel();
    check(model && listener && reader && model->valid(listener->info.dictionary),"continuation dictionary");
    // Inspect all slots here instead of faulting in 10 MB at every app's launch.
    unsigned examined=0;
    for(unsigned b=0;b<ct::buckets;++b) {
        const auto first=model->begin[b],end=model->begin[b+1];
        check(first<=end && end<=model->header.count,"invalid continuation bucket");
        for(unsigned i=first;i<end;++i) {
            const auto [key,value]=model->items[i];
            const auto addr=b+((key>>26)<<ct::bits);
            const auto lead=(value>>13)&8191,tail=value&8191;
            auto two=(key>>13)&8191,three=key&8191;
            check(i==first || model->items[i-1].key<key,"unsorted continuation bucket");
            check(addr/C<27*26 && addr%C>=5 && two<C && three<C && (!three || two>=5),
                  "continuation context IDs");
            check(lead>=5 && lead<C && tail<C && (tail>=5)==(addr/C>=26),"continuation output IDs");
            check(model->find(addr,key)==value,"continuation search");
            ++examined;
        }
    }
    check(examined==model->header.count && examined>100000,"too few continuation groups");
    auto fixture=std::make_unique<ct::Table>();
    fixture->header={ct::Header::signature,1,listener->info.dictionary,3};
    const auto a=reader->id(L'你'),b=reader->id(L'好'),c=reader->id(L'我');
    const auto route=ct::route(c,12,0);
    const auto bucket=route&(ct::buckets-1);
    std::fill(fixture->begin+bucket+1,fixture->begin+ct::buckets+1,3);
    fixture->items[0]={ct::tag(route,0,0),a<<13};
    fixture->items[1]={ct::tag(route,b,0),b<<13};
    fixture->items[2]={ct::tag(route,b,a),c<<13};
    forecast::Trace history;
    auto vote=[&](std::string_view code) {
        return baizhi::listener::continuationVote(fixture.get(),history,*reader,*listener,code);
    };
    check(!vote("l"),"empty history");
    history.append(L"你好我");
    check(vote("l")==c<<13 && !vote("x") && !vote("L") && !vote("ll"),"exact keys, longest suffix");
    history.pause(false);
    check(!vote("l"),"suffix across punctuation");
    history.append(L"好我");
    check(vote("l")==b<<13,"shorter suffix");
    history.pause(true);history.append(L"我");
    check(vote("l")==a<<13,"single suffix after boundary");
    fixture->begin[bucket+1]=ct::capacity+1;
    check(!vote("l"),"corrupt continuation bucket");
    const auto* directed=lex.lexlinksModel();
    check(directed && directed->info.valid(),"word association model");
    lexlinks::Context links;
    history={};history.append(L"会议");
    links.read(directed,history);
    check(links.match(L"纪要")>0,"directed word association");
    history.append(L"先说一下");links.read(directed,history);
    check(links.match(L"纪要")>0,"non-adjacent association");
    history.pause(true);links.read(directed,history);
    check(!links.active(),"local word links must stop at a turn");
    std::cout<<"PASS "<<examined<<" short-code contexts, suffix backoff and turn boundaries\n";
}
void verify(const Lexicon& lex) {
    auto r=lex.reader();
    auto m=lex.listenerModel();
    check(r && m && r->valid() && m->valid(*r),"bundled neural models");
    unsigned populated=0;
    for(unsigned id=5;id<C;++id) {
        auto c=r->codepoint[id];
        if(!c) continue;
        check(m->lookup(*r,forecast::symbol(c))==id,"context symbol lookup");
        ++populated;
    }
    check(populated>5900,"incomplete context alphabet");
    for(auto p:{"ch","zh","sh"}) {
        Reading reading;
        check(reading.append(*r,p) && reading.n==1 && reading.initials==1 &&
              reading.keys[0]==code(*r,std::string_view(p,1)) && reading.groups[0]<4,
              "retroflex initials");
    }
    Reading reading;
    check(!reading.fromPath(*r,"woxianzbuyong",L"wo'xian'bu'yong"),"deleted input not allowed");
    reading={};
    check(reading.fromPath(*r,"woxianzbuyong",L"wo'xian'z'bu'yong") && reading.n==5,
          "literal mixed spelling");
    check(!reading.append(*r,"!"),"reject non-pinyin");
    auto frame=std::make_unique<listener::Frame>();
    check(!frame->predict(*m,*r,nullptr,reading.keys,0),"empty input");
    check(!frame->predict(*m,*r,nullptr,reading.keys,maxUnits+1),"oversized input");
    uint16_t invalid[]={0,P,P+1};
    for(auto& x:invalid) check(!frame->predict(*m,*r,nullptr,&x,1),"invalid input row");

    forecast::Trace a,b;
    a.append(L"项目");
    auto same=context(*r,m,&a,L"");
    check(same.tokens[0]==r->id(L'目') && same.tokens[1]==r->id(L'项') && !same.tokens[2],
          "no artificial separator after an accepted word");
    a.pause(true);
    auto next=context(*r,m,&a,L"");
    check(next.tokens[0]==3 && next.tokens[1]==r->id(L'目'),"actual end of turn");
    a.append(L"新");
    auto mixed=context(*r,m,&a,L"");
    check(mixed.tokens[0]==r->id(L'新') && mixed.tokens[1]==3 && mixed.tokens[2]==r->id(L'目'),
          "boundary inside GRU history");
    auto cache=std::make_unique<HistoryCache>();
    auto fromCache=cache->start(*r,same);
    auto other=cache->start(*r,next);
    check(!std::equal(fromCache.v,fromCache.v+H,other.v),"cache respected a new turn");
    auto fresh=next.run(*r);
    check(std::equal(other.v,other.v+H,fresh.v),"fresh and cached prefix differ");
    const auto aa=uint16_t(r->id(L'项')),bb=uint16_t(r->id(L'目'));
    const uint16_t prefix[]={aa,bb},different[]={bb,aa};
    State reuse,projection;
    cache->remember(prefix,2,0,fresh,fresh);
    check(!cache->restore(different,2,0,reuse,projection),"colliding prefix was accepted");
    check(!cache->restore(prefix,1,0,reuse,projection),"colliding length was accepted");
    check(cache->restore(prefix,2,0,reuse,projection) &&
          std::equal(reuse.v,reuse.v+H,fresh.v),"correct cached prefix lost");
    cache->start(*r,mixed);
    check(!cache->restore(prefix,2,0,reuse,projection),"prefix survived turn replacement");

    a={};
    a.append(L"火锅"); b.append(L"通知");
    const std::wstring tail(498,L'你');
    // Shared-prefix short-code scoring must be identical to rebuilding
    // both histories for each reading. Include a return to an old prefix,
    // a repeated word, an empty history and a rejected symbol.
    const uint16_t shortCode[]={uint16_t(code(*r,"g")),uint16_t(code(*r,"z")),uint16_t(code(*r,"z"))};
    auto common=std::make_unique<Following>(*r);
    check(!common->start(shortCode,3,*m,forecast::Trace{}),"short scores need a history");
    check(!common->start(invalid,3,*m,a),"out-of-range short score");
    check(common->start(shortCode,3,*m,a),"short reading model");
    for(std::wstring_view term:{L"工作中",L"工作者",L"工作站",L"工作站",L"跟着走",L"工作中"}) {
        uint16_t ids[3]{};
        for(unsigned k=0;k<3;++k) {
            ids[k]=uint16_t(r->id(term[k]));
            check(ids[k]>=5,"short reading test alphabet");
        }
        auto ref=std::make_unique<Following>(*r);
        check(ref->start(shortCode,3,*m,a),"fresh short reading model");
        for(bool conditioned:{true,false}) {
            auto value=common->read(ids,conditioned);
            check(std::isfinite(value) && value==ref->read(ids,conditioned),"stale short-code prefix");
        }
    }

    a.append(tail); b.append(tail);
    auto prediction=[&](const forecast::Trace* past) {
        check(frame->predict(*m,*r,past,reading.keys,reading.n),"predict valid keys");
        std::array<float,listener::dims> result;
        std::copy_n(frame->tmp[1],result.size(),result.data());
        for(float v:result) check(std::isfinite(v),"nonfinite feature");
        return result;
    };
    check(prediction(&a)!=prediction(&b),"oldest band is inactive");
    a.append(L"的"); b.append(L"的");
    check(prediction(&a)!=prediction(&b),"499th character lost early");
    a.append(L"了"); b.append(L"了");
    check(prediction(&a)==prediction(&b),"out-of-window character or bigram leaked");
    check(prediction(&a)!=prediction(nullptr),"empty context not distinguished");
    a={};b={};
    a.append(L"开会");
    b.append(L"开"); b.pause(true); b.append(L"会");
    check(prediction(&a)!=prediction(&b),"bigram crossed a turn boundary");
    a={}; b={};
    check(prediction(&a)==prediction(nullptr),"previous frame contaminated empty history");
    std::cout<<"PASS "<<populated<<" neural character mappings, 500-character windows and turn boundaries\n";
}
}
int wmain(int argc,wchar_t** argv) try {
    if(argc!=2) return 2;
    baizhi::Lexicon lex;
    check(lex.open(argv[1]),"dictionary");
    verify(lex);
    continuationChecks(lex);
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"neural: "<<e.what()<<"\n";
    return 1;
}
