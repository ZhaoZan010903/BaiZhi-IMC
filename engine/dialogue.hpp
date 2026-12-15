#pragma once
#include "personal.hpp"
#include "topics.hpp"

namespace baizhi {
// Per-session cross-sentence state. Closed turns keep only dictionary keys,
// a short list of matching reply IDs and the topic scores in topics::Trace.
// All strings here are the static project vocabulary or the current input.
class DialogueWindow {
    struct Reply {uint16_t id;float strength;};
    struct Turn {
        unsigned full{},tail{};
        std::vector<Reply> replies;
    };
    std::array<Turn,topics::turns> history_{};
    unsigned size_{},head_{};
    const Turn& previous(unsigned n) const {return history_[(head_+history_.size()-n)%history_.size()];}
    unsigned combined() const {
        // Distinguish the same last turn in two different conversations.
        auto x=previous(1).full;
        x=(x^0x90ba1u)*16777619u;
        x=(x^previous(0).full)*16777619u;
        return (x^(x>>16))|0x80000000u;
    }
    unsigned topic_{};
public:
    topics::Trace trace;
    bool empty() const {return !size_;}
    void reset() {
        size_=head_=topic_=0;
        trace={};
    }
    void close(std::wstring_view sentence) {
        if(sentence.empty()) return;
        head_=(head_+1)%history_.size();
        size_=std::min(size_+1,topics::turns);
        auto& turn=history_[head_];
        turn.full=fingerprint(sentence,0xb3020u);
        turn.tail=fingerprint(sentence.substr(sentence.size()>4?sentence.size()-4:0),0xc32403u);
        turn.replies.clear();
        // Match on commit once. Keystrokes only check the relevant readings.
        for(unsigned i=0;i<std::size(topics::conversations);++i) {
            const auto cue=topics::conversations[i].cue;
            const auto base=sentence.ends_with(cue) ? 12.f+.3f*cue.size() :
                            sentence.find(cue)!=sentence.npos ? 9.f : 0.f;
            if(base) turn.replies.push_back({uint16_t(i),base});
        }
        trace.close();
        topic_=trace.label();
    }
    template<class F> void learn(bool useTopic,F associate) const {
        if(!size_) return;
        associate(previous(0).full);
        associate(previous(0).tail);
        if(size_>=2) associate(combined());
        if(useTopic && topic_) associate(topic_);
    }
    template<class Recall,class Offer> void suggest(std::string_view raw,bool personal,bool useTopic,
                                                    Recall recall,Offer offer) const {
        if(!size_) return;
        if(personal) {
            if(size_>=2) recall(combined(),30.f,2u);
            recall(previous(0).full,24.f,2u);
            recall(previous(0).tail,18.f,2u);
            if(useTopic && raw.size()>=2 && topic_) recall(topic_,12.f,3u);
        }
        // Older turns never open a popup on their own. They need a typed
        // prefix and lose to the most recent matching response.
        unsigned depth=raw.size()<2?1:size_;
        for(unsigned n=0;n<depth;++n) {
            const auto& turn=previous(n);
            if(personal && n) recall(turn.full,12.f-1.2f*n,2u);
            for(auto& item:turn.replies) {
                const auto& d=topics::conversations[item.id];
                if(!phonetic::match(raw,d.spelling)) continue;
                offer(d.reply,n ? item.strength*.55f-.65f*(n-1) : item.strength);
            }
        }
    }
};
} // namespace baizhi
