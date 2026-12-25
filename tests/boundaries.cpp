// Standalone checks of segmentation only. Whole-sentence candidate rank
// and editing behavior are tested separately through the real Session.
#include "boundaries.hpp"
#include <bitset>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <random>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {
using namespace baizhi::boundaries;
using Text=std::string_view;
constexpr unsigned limit=baizhi::format::maxComposition;
void check(bool value,const char* error) {
    if(!value) throw std::runtime_error(error);
}
unsigned checked{};
unsigned inspect(const Result& b,Text raw,Text goal) {
    check(b.count && b.count<=3,"expected one to three segmentations");
    check(std::isfinite(b.gap) && b.gap>=0.f,"invalid score gap");
    check(b.count==1 || b.gap==b.paths[0].score-b.paths[1].score,"inconsistent score gap");
    unsigned found=0;
    for(unsigned i=0;i<b.count;++i) {
        const auto& path=b.paths[i];
        check(std::isfinite(path.score) && (!i || path.score<=b.paths[i-1].score),"unstable ranking");
        for(unsigned j=0;j<i;++j) check(b.paths[j].spelling!=path.spelling,"duplicate path");
        unsigned at=0,units=0,len=0;
        for(char ch:path.spelling) {
            if(ch=='\'') {
                check(len!=0,"empty syllable");
                ++units;len=0;
                if(at<raw.size() && raw[at]=='\'') ++at;
            } else {
                check(at<raw.size() && raw[at++]==ch,"deleted or changed a typed key");
                check(++len<=7,"overlong syllable");
            }
        }
        if(len) ++units;
        check(at==raw.size() && units==path.units,"incomplete spelling");
        check((path.spelling.back()=='\'')==(raw.back()=='\''),"changed trailing apostrophe");
        if(path.spelling==goal) found=i+1;
    }
    ++checked;
    return found;
}
unsigned rank(Text raw,Text goal={}) {
    return inspect(parse(raw),raw,goal);
}
std::vector<std::string> syllables;
void collect(unsigned node,std::string prefix) {
    const auto& item=detail::nodes[node];
    check(item.favorite>=32 && item.favorite<std::size(detail::cost),"bad spelling trie");
    if(item.full) {
        check(item.full<std::size(detail::cost),"out-of-range syllable");
        check(rank(prefix,prefix)==1,"lost an exact syllable");
        syllables.push_back(prefix);
    }
    unsigned next=item.start;
    for(unsigned k=0;k<26;++k) if(item.children&(1u<<k)) {
        check(next>node && next<std::size(detail::nodes) && prefix.size()<7,"invalid child");
        collect(next++,prefix+char('a'+k));
    }
}
void ambiguity() {
    check(rank("xian","xian")==1 && rank("xian","xi'an"),"ambiguous final");
    check(rank("xiang","xiang")==1 && rank("xiang","xian'g"),"appended initial");
    check(rank("xi'an","xi'an")==1 && rank("xian'g","xian'g")==1,"manual boundary");
    check(rank("xi'an'","xi'an'")==1,"unfinished separator");
    check(rank("woyzbj","wo'y'z'b'j")==1,"mixed initials");
    check(rank("woxianzbuyong","wo'xian'z'bu'yong")==1,"preserve z");
    check(rank("zhchsh","zh'ch'sh")==1 && rank("zhichi","zhi'chi")==1,"retroflex initials");
    check(rank("zhchsh","z'h'c'h's'h") && rank("zhchshzhchsh","z'h'c'h's'h'z'h'c'h's'h"),
          "literal initials lost to adjacent retroflex onsets");
    auto unfinished=parse("xio");
    check(unfinished.count && unfinished.paths[0].partial && rank("xio","xio"),"unfinished syllable");
    for(Text code:{"","'","'an","w''o","a1","ai!","i","u","v"})
        check(!parse(code).count,"malformed input");
    std::string longest(limit,'s');
    check(parse(longest).paths[0].units==limit,"unit count overflow");
    rank(longest);
    check(!parse(longest+'s').count,"key limit");
    for(Text s:{"woxianzbuyong","zhichishorthand","xi'an","xiang","woyzbj"})
        for(size_t i=1;i<=s.size();++i) rank(s.substr(0,i));
}
void mixed() {
    unsigned n=0,first=0,three=0;
    // Try every combination, including full spelling and all initials.
    for(const std::vector<Text>& line:std::vector<std::vector<Text>>{
        {"wo","xian","zai","bu","yong"},{"wo","yi","zai","bei","jing"},
        {"zhi","chi","shou","ji"},{"hui","yi","ji","yao"},
        {"yi","jing","gen","tong","shi","shuo","guo","le"},
        {"ming","tian","shang","wu"},{"qing","ba","dian","zi","you","jian","fa","gei","wo"}}) {
        for(unsigned bits=0;bits<(1u<<line.size());++bits) {
            std::string code,goal;
            for(unsigned i=0;i<line.size();++i) {
                auto part=line[i].substr(0,(bits>>i)&1?1:Text::npos);
                if(i) goal+='\'';
                code+=part;goal+=part;
            }
            auto r=rank(code,goal);
            ++n;first+=r==1;three+=r>0;
        }
    }
    std::cout<<"Boundary masks "<<n<<" first="<<first<<" top3="<<three<<'\n';
    check(first*100>=n*80 && three*100>=n*95,"lost mixed segmentations");
}
void stress() {
    std::mt19937 random(0x512794);
    for(unsigned round=0;round<1000;++round) {
        std::string raw;
        const unsigned units=1+random()%64;
        for(unsigned i=0;i<units;++i) {
            Text s=syllables[random()%syllables.size()];
            if(random()&1) s=s.substr(0,s.size()>1 && s[1]=='h' && (random()&1)?2:1);
            const bool cut=i && random()%5==0;
            if(raw.size()+s.size()+cut>limit) break;
            if(cut) raw+='\'';
            raw+=s;
        }
        rank(raw);
    }
}
// Optional replay against tests/generalization.js. Measure the production
// parser in isolation. Every syllable boundary must match for a sentence hit.
using Mask=std::bitset<limit+1>;
Mask boundaries(Text spelling) {
    Mask cuts;
    unsigned at=0;
    for(char c:spelling) {
        if(c=='\'') {
            check(at && !cuts[at],"malformed reference");
            cuts.set(at);
        } else {
            check(c>='a' && c<='z' && ++at<=limit,"invalid reference spelling");
        }
    }
    return cuts;
}
struct Score {
    unsigned first{},three{},hit{},wanted{},proposed{};
    std::vector<double> samples;
    void add(unsigned found,const Mask& goal,const Mask& actual,double duration) {
        first+=found==1;
        three+=found!=0;
        hit+=unsigned((goal&actual).count());
        wanted+=unsigned(goal.count());
        proposed+=unsigned(actual.count());
        samples.push_back(duration);
    }
    void report(Text name) {
        std::sort(samples.begin(),samples.end());
        auto p=[&](unsigned n){return samples[samples.size()*n/100];};
        std::cout<<name<<" n="<<samples.size()<<" first="<<first<<" top3="<<three
                 <<std::fixed<<std::setprecision(2)<<" boundaryF1="
                 <<(wanted+proposed?200.*hit/(wanted+proposed):100.)<<"%"
                 <<std::setprecision(1)<<" us p50="<<p(50)<<" p95="<<p(95)<<" p99="<<p(99)<<'\n';
    }
};
int evaluate(const wchar_t* file) {
    using namespace std::chrono;
    std::ifstream input{std::filesystem::path(file)};
    std::map<std::string,Score> scores;
    Score total;
    for(std::string line;std::getline(input,line);) {
        if(line.empty() || line[0]=='#') continue;
        std::istringstream row(line);
        std::string mode,raw,expected;
        check(bool(row>>mode>>raw>>expected),"expected group, keys and reference");
        const auto start=steady_clock::now();
        const auto result=parse(raw);
        const auto elapsed=duration<double,std::micro>(steady_clock::now()-start).count();
        const auto found=inspect(result,raw,expected);
        auto letters=[](std::string s){std::erase(s,'\'');return s;};
        const auto gold=boundaries(expected),actual=boundaries(result.paths[0].spelling);
        check(letters(raw)==letters(expected) && (boundaries(raw)&~gold).none(),"mismatched reference");
        scores[mode].add(found,gold,actual,elapsed);
        total.add(found,gold,actual,elapsed);
    }
    check(!input.bad() && !scores.empty(),"unreadable segmentation input");
    for(auto& [name,score]:scores) score.report(name);
    total.report("all");
    return 0;
}
} // namespace
int wmain(int argc,wchar_t** argv) try {
    if(argc>1 && std::wstring_view(argv[1])==L"--cuts") {
        check(argc==3,"usage: test-boundaries --cuts dev-cuts.tsv");
        return evaluate(argv[2]);
    }
    collect(0,{});
    check(syllables.size()+32==std::size(detail::cost),"incomplete syllable inventory");
    ambiguity();
    mixed();
    stress();
    std::cout<<"PASS "<<syllables.size()<<" syllables, "<<checked<<" literal boundary checks\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"FAIL boundaries: "<<e.what()<<'\n';
    return 1;
}
