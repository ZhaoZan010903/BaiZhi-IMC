// Compile a small local phrase list without changing any baizhi.lex offsets.
// The output contains integer offsets only, no pointers or static constructors.
#include "emoji.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

namespace {
using namespace baizhi;
struct Row {
    std::string code;
    unsigned word, prefix;
    bool hasEmoji;
    std::vector<unsigned> starts;
};
struct Table {
    std::wstring words;
    std::vector<Row> rows;
    std::map<std::wstring,unsigned> offsets;
    void add(const Lexicon& lex, std::string_view line) {
        auto tab=line.find('\t');
        if (!tab || tab==line.npos || tab>format::maxInput*2) throw std::runtime_error("expected spelling and tab");
        auto spelling=line.substr(0,tab);
        auto text=line.substr(tab+1);
        if (text.empty() || text.size()>4*format::maxWord) throw std::runtime_error("invalid phrase size");
        std::wstring word(format::maxWord,0);
        auto n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),word.data(),int(word.size()));
        if (!n) throw std::runtime_error("invalid UTF-8 or overlong phrase");
        word.resize(n);
        for (auto ch:word) if (ch<0x20 || (ch>=0x7f && ch<=0x9f)) throw std::runtime_error("control character");
        std::string code, initials;
        std::vector<unsigned> fullStarts, shortStarts;
        unsigned prefix=0, parts=0;
        bool hasPinyin=false;
        for (;;) {
            auto space=spelling.find(' ');
            auto part=spelling.substr(0,space);
            if (part.empty() || part.size()>7) throw std::runtime_error("bad token: "+std::string(part));
            fullStarts.push_back(unsigned(code.size()));
            shortStarts.push_back(unsigned(initials.size()));
            // Uppercase ASCII marks a literal block. Both full spelling and
            // initials retain every letter, e.g. shou cuo PPT -> scppt.
            if (std::all_of(part.begin(),part.end(),[](char ch){return ch>='A' && ch<='Z';})) {
                for (char ch:part) {
                    code+=char(ch-'A'+'a');
                    initials+=code.back();
                }
            } else {
                unsigned valid=0;
                if (lex.prefixes(part,valid)!=int(part.size()) || !(valid & (1u<<part.size())))
                    throw std::runtime_error("bad syllable: "+std::string(part));
                hasPinyin=true;
                code+=part;
                initials+=part.front();
            }
            if (++parts==2) prefix=std::max(6u, unsigned(code.size()));
            if (space==spelling.npos) break;
            spelling.remove_prefix(space+1);
        }
        if (!hasPinyin || parts<2 || parts>format::maxWord || code.size()>format::maxInput)
            throw std::runtime_error("bad spelling length");
        auto [it,added]=offsets.emplace(word,unsigned(words.size()));
        if (added) { words+=word; words+=L'\0'; }
        if (words.size()>65535) throw std::runtime_error("phrase pool too large");
        // Match the bundled glyphs once at build time. A surrogate pair could
        // also be an ordinary CJK character, and some emoji fit in one unit.
        const bool hasEmoji=std::any_of(std::begin(emoji_data::icons),std::end(emoji_data::icons),
            [&](const auto& icon){return word.find(icon.glyph)!=word.npos;});
        rows.push_back({code,it->second,prefix,hasEmoji,std::move(fullStarts)});
        if (initials.size()>=3 && initials!=code)
            rows.push_back({initials,it->second,0,hasEmoji,std::move(shortStarts)});
    }
    void write(const char* dest) {
        std::stable_sort(rows.begin(),rows.end(),[](const Row& a,const Row& b) {
            if (a.code!=b.code) return a.code<b.code;
            if (a.word!=b.word) return a.word<b.word;
            return bool(a.prefix)>bool(b.prefix);
        });
        // Two accepted readings (shui / shei) can yield the same initials.
        rows.erase(std::unique(rows.begin(),rows.end(),[](const Row& a,const Row& b) {
            if (a.code!=b.code || a.word!=b.word) return false;
            if (a.prefix && b.prefix) throw std::runtime_error("duplicate code/word pair: "+a.code);
            return true;
        }),rows.end());
        std::string codes,entries;
        std::vector<uint8_t> starts;
        for (size_t i=0, begin=0;i<rows.size();++i) {
            auto& r=rows[i];
            if (r.code!=rows[begin].code) begin=i;
            if (i-begin>=2) throw std::runtime_error("more than two offline phrases for "+r.code);
            // One bit per key keeps exact syllable and acronym boundaries.
            starts.resize((codes.size()+r.code.size()+7)/8);
            for (auto start:r.starts) {
                auto bit=codes.size()+start;
                starts[bit/8]|=uint8_t(1u<<(bit%8));
            }
            entries+="    {"+std::to_string(codes.size())+","+std::to_string(r.word)+","+
                std::to_string(r.code.size())+","+std::to_string(r.prefix)+","+
                std::to_string(r.hasEmoji)+"},\n";
            codes+=r.code;
        }
        if (codes.size()>65535) throw std::runtime_error("code pool too large");
        std::ofstream out(dest,std::ios::binary);
        out<<"// Generated by tools/trends.cpp from data/trends.tsv.\n"
           <<"inline constexpr char codes[] =\n";
        for (size_t i=0;i<codes.size();i+=96) out<<"    \""<<codes.substr(i,96)<<"\"\n";
        out<<";\ninline constexpr uint8_t starts[] = {\n";
        for (size_t i=0;i<starts.size();++i)
            out<<unsigned(starts[i])<<","<<((i+1)%16 ? "" : "\n");
        out<<"\n};\ninline constexpr wchar_t words[] = {\n";
        // Numeric UTF-16 units keep punctuation and supplementary characters
        // independent of C++ string literal escaping and source encodings.
        for(size_t i=0;i<words.size();++i)
            out<<unsigned(words[i])<<","<<((i+1)%16 ? "" : "\n");
        out<<"\n};\ninline constexpr Entry index[] = {\n"<<entries<<"};\n";
        out.close();
        if (!out) throw std::runtime_error("cannot write output");
        std::cout<<"Offline phrases: "<<offsets.size()<<" words, "<<rows.size()<<" indexed forms\n";
    }
};
}
int main(int argc,char** argv) try {
    if (argc!=4) throw std::runtime_error("usage: trends data/trends.tsv build/baizhi.lex build/trends.inc");
    Lexicon lex;
    if (!lex.open(std::filesystem::path(argv[2]).wstring())) throw std::runtime_error("invalid baizhi.lex");
    std::ifstream in(argv[1],std::ios::binary);
    if (!in) throw std::runtime_error("cannot open trends.tsv");
    std::string line;
    Table table;
    unsigned number=0;
    while (std::getline(in,line)) {
        ++number;
        if (number==1 && line.starts_with("\xef\xbb\xbf")) line.erase(0,3);
        if (!line.empty() && line.back()=='\r') line.pop_back();
        if (line.empty() || line.front()=='#') continue;
        try { table.add(lex,line); }
        catch (const std::exception& err) {
            throw std::runtime_error("line "+std::to_string(number)+": "+err.what());
        }
    }
    if (in.bad() || table.rows.empty()) throw std::runtime_error("empty or unreadable list");
    table.write(argv[3]);
    return 0;
} catch(const std::exception& err) {
    std::cerr<<"trends: "<<err.what()<<'\n';
    return 1;
}
