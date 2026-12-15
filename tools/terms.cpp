// Compile handwritten phrases, mixed text and English casing from one table.
// Neither target opens source files or builds a dictionary when typing.
#include "readings.hpp"
#include <algorithm>

namespace {
using namespace corpus;
constexpr auto maximum=baizhi::format::maxInput;
struct Index {
    std::set<std::string> full,latin;
    unsigned total=0,both=0;
    void append(std::ostream& out,const Checks& keys,Code line) {
        auto mode=take(line,'\t');
        auto spelling=take(line,'\t');
        bool phrase=mode=="phrase",complete=mode=="english" || mode=="both";
        bool exact=phrase || mode=="exact" || mode=="both";
        require(exact || complete,"invalid index");
        auto word=utf16(line);
        std::wstring hanzi;
        for(auto unit:word) {
            if(unit>=0x3400 && unit<=0x9fff) hanzi+=unit;
            else require(unit>=32 && unit<127 && unit!='"' && unit!='\\',"invalid term character");
        }
        require(!line.starts_with(' ') && !line.ends_with(' ') && !spelling.ends_with(' '),"extra space");
        require(!complete || (word.front()<128 && word.front()!=' '),"expected English prefix");
        std::string code,abbr;
        size_t pos=0;
        while(!spelling.empty()) {
            auto part=take(spelling,' ');
            if(std::all_of(part.begin(),part.end(),[](char ch){return ch>='A' && ch<='Z';})) {
                for(char ch:part) {
                    code+=char(ch-'A'+'a');
                    if(phrase) abbr+=code.back();
                }
            } else {
                require(pos<hanzi.size() && keys.contains(hanzi[pos]) &&
                        keys.at(hanzi[pos]).contains(part),"invalid character reading");
                ++pos;
                code+=part;
                if(phrase) abbr+=part[0];
            }
        }
        // All-uppercase exact keys allow explicit aliases for old input habits.
        require(pos==hanzi.size() || (!pos && mode=="exact"),"missing reading");
        require(code.size()>=3 || (code=="qq" && !exact),"term too short");
        require(code.size()<=maximum && (!phrase || (abbr.size()>=3 && abbr!=code)),"invalid code or initials");
        if(exact) require(full.insert(code).second,"duplicate exact spelling");
        if(complete) require(latin.insert(code).second,"duplicate English spelling");
        if(complete && exact) ++both;
        ++total;
        out<<"    {\""<<code<<"\",\""<<abbr<<"\",L\""<<line<<"\","<<exact<<","<<complete<<"},\n";
    }
};
}
int main(int argc,char** argv) try {
    require(argc==4,"usage: terms terms.tsv lexicon.tsv terms.inc");
    auto keys=readings(argv[2]);
    Index index;
    std::ofstream out(argv[3],std::ios::binary);
    lines(argv[1],[&](Code line){index.append(out,keys,line);});
    out.close();
    require(out && index.total>0 && index.total*2<65536,"cannot write terms or invalid index size");
    std::cout<<"Project terms: "<<index.total<<" rows, "<<index.full.size()<<" direct, "
             <<index.latin.size()<<" English, "<<index.both<<" shared\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<"terms: "<<error.what()<<'\n';
    return 1;
}
