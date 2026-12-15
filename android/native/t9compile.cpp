// Build on the host alongside tools/compile.cpp. The resulting t9.lex derives
// from data/lexicon.tsv and is distributed under GPL-3.0-only with that data.
#include "t9.hpp"
#include "sentence.hpp"
#include "terms.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace baizhi::t9_data;
struct Row {
    std::string digits,letters;
    unsigned bin;
    uint8_t score, flags;
};
std::vector<Row> rows;

// Scores are log2 occurrence counts in half-bit increments. Comparing one
// entry against two therefore includes a word break penalty in the decoder.
void add(std::string_view letters,float score,unsigned flags=0) {
    if (letters.empty()) return;
    if (letters.size()>limit) throw std::runtime_error("spelling too long");
    std::string key;
    for (char ch:letters) {
        if (ch<'a' || ch>'z') throw std::runtime_error("invalid spelling: "+std::string(letters));
        key+=groups[ch-'a'];
    }
    auto bin=bucket(key);
    rows.push_back({std::move(key),std::string(letters),bin,
                    uint8_t(std::clamp(int(std::lround(score*2)),1,60)),uint8_t(flags)});
}
void prefixes(std::string_view full,float score,size_t maxMissing,unsigned flags) {
    for (size_t missing=1;missing<full.size() && missing<=maxMissing;++missing)
        add(full.substr(0,full.size()-missing),score-3.5f-0.65f*missing,flags|finalOnly);
}

// Preserve the engine's contextual completions when keys are ambiguous.
// "chi" + "bql" and "jiu" + "bql", for example, are both viable while
// typing. Session still resolves 冰淇淋 vs 不去了 from the actual context.
void endings(std::wstring_view word,const std::string& pinyin,float weight) {
    for (const auto& ending:baizhi::sentence::endings) {
        float affinity=baizhi::sentence::relation(word,ending.word);
        if (affinity<5.f) continue;
        float score=std::clamp(weight+affinity*.5f-3.f,12.f,19.f);
        add(pinyin+std::string(ending.pinyin),score);
        add(pinyin+std::string(ending.initials),score-1);
        for (auto right:{ending.initials,ending.pinyin})
            for (size_t i=1;i<right.size();++i)
                add(pinyin+std::string(right.substr(0,i)),score-3,finalOnly);
    }
}

enum class Source { base,trends,topics };
void load(const char* path,Source source) {
    const bool supplemental=source!=Source::base;
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot read "+std::string(path));
    std::string line;
    while (std::getline(in,line)) {
        if (line.starts_with("\xef\xbb\xbf")) line.erase(0,3);
        if (line.empty() || line[0]=='#') continue;
        auto tab=line.find('\t');
        if (!tab || tab==line.npos || (!supplemental && tab==line.rfind('\t')))
            throw std::runtime_error("bad input row");
        unsigned frequency=supplemental ? 0 : std::stoul(line.substr(1+line.rfind('\t')));
        std::string full,initials;
        bool first=true;
        unsigned parts=0;
        for (char ch:std::string_view(line).substr(0,tab)) {
            if (ch==' ') {first=true;continue;}
            bool literal=ch>='A' && ch<='Z';
            if (literal) ch+=('a'-'A');
            full+=ch;
            if (first || literal) initials+=ch;
            if (first) ++parts;
            first=false;
        }
        if (source==Source::topics) {
            // Domain phrases should not hide a common two-syllable reading.
            if (parts>=3) {
                add(full,16.f);
                if (parts>=4) add(initials,13.f,finalOnly);
            }
            continue;
        }
        if (supplemental) {
            add(full,18.0f,trend);
            if (initials.size()>=3) add(initials,initials.size()>=5?15.f:13.f,trend|finalOnly);
            prefixes(full,18.f,3,trend);
            continue;
        }
        // All syllables remain available even if a particular infrequent
        // compound is assembled from shorter entries at runtime.
        if (parts>1 && frequency < (parts==2 ? 1024u : 2100u)) continue;
        float weight=std::log2(float(frequency)+1.f);
        if (parts<=3 && frequency>=3500) {
            wchar_t text[8];
            int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,line.data()+tab+1,
                                     int(line.rfind('\t')-tab-1),text,int(std::size(text)));
            if (n<=0) throw std::runtime_error("invalid phrase in lexicon");
            endings({text,size_t(n)},full,weight);
        }
        if (parts==1) {
            add(full,std::max(12.f,weight-2.75f));
            add(initials,weight-8.5f);
            prefixes(full,weight-3.f,6,0);
        } else {
            add(full,weight);
            if (frequency>=4000 && parts<=12) add(initials,weight-6.f);
            if (frequency>=24000) prefixes(full,weight,3,0);
        }
    }
    if (in.bad()) throw std::runtime_error("read failed");
}

void supplementalWords() {
    for (const auto& t:baizhi::terms) {
        if(!t.direct) continue;
        add(t.code,17.5f);
        add(t.initials,13.5f);
        endings(t.word,std::string(t.code),17.5f);
    }
    // Common shortcuts and high-frequency conversational chunks. These are
    // spelling priors, never a hard-coded Chinese commit.
    for (auto key:{"sj","rq","xq","ts","dt","sjc","rqsj"}) add(key,17.5f,finalOnly);
    for (auto key:{"nh","wm","zg","bj","sh","zh","hy","jt","mt","kh","tq","wsm","srf","srkl","wxqbj"})
        add(key,16.5f);
    for (auto key:{"nihao","zaijian","zhongguo","shoudao","woaini","women","jintian","mingtian",
                   "xiexie","beijing","shanghai","chifan","kaihui","shenme","yinhang","shijie",
                   "shijian","shouji","tianqi","zenmeyang","xiawu","wanshang","yihui","yiqi","xiangqu",
                   "shurufa","zhidao","zaiqu","pinyin","dianzan","xiaoku","baizhi","ruguo","danshi"})
        add(key,20.f);
    for (auto key:{"jintianwanshang","mingtianwanshang","mingtianxiawu","womenyiqi","yiqiqu",
                   "quchifan","chifanba","qukaihui","qubeijing","woxiang","woxiangqu","woxiangzhidao",
                   "woxiangchi","beijingde","tianqizenmeyang","huiyijiyao","shoudaoxiexie",
                   "jintiantianqi","mingtiantianqi","shengrikuaile","shangbanle","xiabanle",
                   "shijieshang","zaijianle","pinyinshurufa","zhongguoren","zhongguorenmin",
                   "mingtianxiayu","meiyouxiayu","gongyuansanbu","shijiandehua","womenjiu"})
        add(key,19.f);
    for (auto key:{"jtws","mtws","mtxw","jtzw","wmyq","yqq","qcfb","tqzmy","yqkh","qkh",
                   "wmj","zhongwen"})
        add(key,16.f);
    for (char ch='a';ch<='z';++ch) add(std::string_view(&ch,1),6.f);
}

void save(const char* path) {
    std::sort(rows.begin(),rows.end(),[](const Row& a,const Row& b){
        if (a.bin!=b.bin) return a.bin<b.bin;
        if (a.digits!=b.digits) return a.digits<b.digits;
        if (a.score!=b.score) return a.score>b.score;
        if (a.flags!=b.flags) return a.flags<b.flags;
        return a.letters<b.letters;
    });
    Header h{};
    std::memcpy(h.signature,magic,sizeof magic);
    std::ofstream out(path,std::ios::binary);
    out.exceptions(std::ios::failbit|std::ios::badbit);
    out.seekp(sizeof(Header));
    unsigned bytes=sizeof(Header),kept=0;
    size_t pos=0;
    for (unsigned bin=0;bin<bins;++bin) {
        h.offsets[bin]=bytes;
        while (pos<rows.size() && rows[pos].bin==bin) {
            auto& digits=rows[pos].digits;
            const Row* accepted[maxRows*2]{};
            unsigned count=0;
            while (pos<rows.size() && rows[pos].digits==digits) {
                const Row& r=rows[pos++];
                if (count==std::size(accepted)) continue;
                // Keep an unflagged version when a completion or trend has a
                // better score but may be disabled by the user or a boundary.
                if (std::any_of(accepted,accepted+count,[&](const Row* old){
                    return old->letters==r.letters && (old->flags&r.flags)==old->flags;
                })) continue;
                accepted[count++]=&r;
                unsigned n=unsigned(digits.size()),k=suffixBytes(n);
                uint8_t record[rowBytes(limit)]{};
                suffix(digits,record);
                record[k]=r.flags|r.score;
                for (unsigned i=0;i<n;++i) {
                    unsigned choice=r.letters[i]-bases[digits[i]-'2'];
                    record[k+1+i/4]|=uint8_t(choice<<(2*(i%4)));
                }
                out.write(reinterpret_cast<char*>(record),rowBytes(n));
                bytes+=rowBytes(n);
                ++kept;
            }
        }
    }
    h.offsets[bins]=h.bytes=bytes;
    out.seekp(0);
    out.write(reinterpret_cast<const char*>(&h),sizeof h);
    out.close();
    std::cout<<"Nine-key: "<<kept<<" readings, "<<bytes<<" mapped bytes\n";
}
}
int main(int argc,char** argv) try {
    if (argc!=5) throw std::runtime_error("usage: t9compile lexicon.tsv trends.tsv topics.tsv t9.lex");
    load(argv[1],Source::base);
    load(argv[2],Source::trends);
    load(argv[3],Source::topics);
    supplementalWords();
    save(argv[4]);
    return 0;
} catch (const std::exception& e) {
    std::cerr<<"T9: "<<e.what()<<"\n";
    return 1;
}
