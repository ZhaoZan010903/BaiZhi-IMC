// Replay the README topic animation with the actual quantized weights.
// No profile, disk dictionary, input service or user history is opened.
#include "topics.hpp"
#include <cstdio>
int main() {
    using namespace baizhi::topics;
    Trace trace;
    unsigned winner=0;
    for(auto ch:Text(L"会议纪要")) {
        trace.append(Text(&ch,1));
        unsigned high=0,second=1;
        for(unsigned i=1;i<count;++i) if(trace.logit(i)>trace.logit(high)) high=i;
        if(second==high) second=0;
        for(unsigned i=0;i<count;++i) {
            if(i!=high && trace.logit(i)>trace.logit(second)) second=i;
            if(trace.score(i)>trace.score(winner)) winner=i;
        }
        std::printf("U+%04x top=%u second=%u output=%.4f\n",unsigned(ch),high,second,trace.score(high));
        for(unsigned i=0;i<count;++i) std::printf("%s%.4f",i?",":"",trace.logit(i));
        std::puts("");
    }
    std::printf("closed turns, label %u\n",winner);
    for(unsigned age=0;age<=turns;++age) {
        if(age) trace.append(L"嗯");
        trace.close();
        std::printf("%s%.4f",age?",":"",trace.score(winner));
    }
    std::puts("");
}
