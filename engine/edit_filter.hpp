#pragma once
#include <cstdint>
#include <string_view>

namespace baizhi::correction {
constexpr unsigned minFull=9,maxFull=22,minTail=4,maxTail=14;
constexpr unsigned minimumScore=8,tailScore=12,minimumPenalty=3;
enum class Scope { FullWord, Tail };

// Each mask describes possible edit starts for length changes -1, 0 and +1.
// Short words still use the ordinary search, including context exceptions.
struct Sites {
    uint32_t mask[3]{~0u,~0u,~0u};
    bool empty() const {return !(mask[0]|mask[1]|mask[2]);}
    bool allows(unsigned at,unsigned remove,unsigned add) const {
        return (mask[1+add-remove]>>at)&1u;
    }
};

// A one-key error changes at most two adjacent letters. Omit one quarter
// of the dictionary key and the next letter so even a transposition across
// two quarters fits in a window. The prefix and suffix outside that window
// must agree, whether the input has one letter too many or one too few.
// A Bloom hit still needs the original spelling, dictionary and score tests.
class EditFilter {
    static constexpr unsigned parts=4;
    static_assert(maxFull+2<32);
    struct Fingerprints {
        uint32_t before[maxFull+2],after[maxFull+2];
        Fingerprints(std::string_view key,Scope scope) {
            before[0]=scope==Scope::Tail?0x13734217u:2166136261u;
            after[0]=0xc2b2ae35u;
            for(unsigned i=0;i<key.size();++i) {
                before[i+1]=(before[i]^unsigned(key[i]))*16777619u;
                after[i+1]=(after[i]^unsigned(key[key.size()-1-i]))*16777619u;
            }
        }
    };
    struct Window {
        unsigned slot,bits,sites;
        Window(const Fingerprints& p,unsigned length,unsigned i) {
            auto left=i*length/parts;
            auto end=i+1==parts?length:(i+1)*length/parts+1;
            auto x=p.before[left] ^ (p.after[length-end]+(length*parts+i)*0x9e3779b9u);
            x=(x^(x>>16))*0x7feb352du;
            x=(x^(x>>15))*0x846ca68bu;
            x^=x>>16;
            slot=(x*0x85ebca6bu)>>14;
            bits=(1u<<(x&31)) | (1u<<((x>>5)&31)) | (1u<<((x>>10)&31));
            // Include the end itself for deletion of an extra typed letter.
            sites=(2u<<end)-(1u<<left);
        }
    };
    uint32_t cells[1u<<18];
    void insert(std::string_view key,Scope scope) {
        Fingerprints p(key,scope);
        for(unsigned i=0;i<parts;++i) {
            Window w(p,unsigned(key.size()),i);
            cells[w.slot]|=w.bits;
        }
    }
public:
    // Packed dictionary scores are in units of 1/1024. An edit can only
    // subtract points. Tails are only offered for multi-unit candidates.
    void add(std::string_view key,unsigned weight,unsigned units) {
        if(key.size()>=minFull-1 && key.size()<=maxFull+1 && weight>=(minimumScore+minimumPenalty)*1024)
            insert(key,Scope::FullWord);
        if(key.size()>=minTail-1 && key.size()<=maxTail+1 && units>1 && weight>=(tailScore+minimumPenalty)*1024)
            insert(key,Scope::Tail);
    }
    Sites match(std::string_view key,Scope scope) const {
        bool tail=scope==Scope::Tail;
        if(key.size()<(tail?minTail:minFull) || key.size()>(tail?maxTail:maxFull)) return {};
        Sites result{{0,0,0}};
        Fingerprints p(key,scope);
        for(unsigned delta=0;delta<3;++delta) for(unsigned i=0;i<parts;++i) {
            Window w(p,unsigned(key.size())+delta-1,i);
            if((cells[w.slot]&w.bits)==w.bits) result.mask[delta]|=w.sites;
        }
        return result;
    }
};
static_assert(sizeof(EditFilter)==1024*1024);
} // namespace baizhi::correction
