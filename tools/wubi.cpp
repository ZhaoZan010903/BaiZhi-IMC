// Build a deterministic Windows UTF-16 table from the upstream Rime snapshot.
// Input is never modified. The optional fourth column is a phrase-encoding
// stem, not another lookup code.
#include "schemes.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

using namespace baizhi::wubi_format;
namespace {
struct Entry {
    std::wstring text;
    double weight;
    uint32_t code;
};
using Groups=std::map<uint32_t,std::vector<uint32_t>>;

std::wstring convert(std::string_view text) {
    if (text.empty() || text.size()>4*baizhi::format::maxInput) throw std::runtime_error("bad text size");
    std::wstring result(text.size(),0);
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),result.data(),int(result.size()));
    if (!n || n>int(baizhi::format::maxInput)) throw std::runtime_error("bad UTF-8 or overlong text");
    result.resize(n);
    return result;
}

std::vector<Entry> read(const char* path) {
    std::ifstream source(path);
    if (!source) throw std::runtime_error("cannot open source");
    std::vector<Entry> rows;
    std::string line;
    bool data=false;
    unsigned number=0;
    while (std::getline(source,line)) {
        ++number;
        if (!line.empty() && line.back()=='\r') line.pop_back();
        if (!data) {data=line=="...";continue;}
        if (line.empty() || line.front()=='#') continue;
        auto tab=line.find('\t');
        auto next=line.find('\t',tab+1);
        auto code=tab==line.npos ? 0 : key(std::string_view(line).substr(tab+1,next-tab-1));
        if (!code) throw std::runtime_error("bad code at line "+std::to_string(number));
        double weight=0;
        if (next!=line.npos) {
            auto field=line.substr(next+1,line.find('\t',next+1)-next-1);
            size_t n=0;
            weight=std::stod(field,&n);
            if (n!=field.size() || !std::isfinite(weight) || weight<0)
                throw std::runtime_error("bad weight at line "+std::to_string(number));
        }
        rows.push_back({convert(std::string_view(line).substr(0,tab)),weight,code});
    }
    if (source.bad() || rows.empty()) throw std::runtime_error("missing dictionary data");
    return rows;
}

void write(const char* path,const std::vector<Entry>& rows) {
    // One global ordering makes equal weights stable in the original order.
    // Materialize at most five unique completions per prefix at build time;
    // a query in an application then reads just one group of mapped pages.
    std::vector<uint32_t> order;
    for (uint32_t i=0;i<rows.size();++i) order.push_back(i);
    std::stable_sort(order.begin(),order.end(),[&](uint32_t a,uint32_t b){
        return rows[a].weight>rows[b].weight;
    });
    Groups groups;
    for (auto i:order) groups[rows[i].code].push_back(i);
    auto exact=groups.size();
    for (auto i:order) {
        for (uint32_t p=rows[i].code/27;p;p/=27) {
            auto& ids=groups[p];
            if (ids.size()>=suggestions) continue;
            if (std::none_of(ids.begin(),ids.end(),[&](auto j){return rows[i].text==rows[j].text;}))
                ids.push_back(i);
        }
    }
    Header h{magic,0,uint32_t(groups.size()),uint32_t(rows.size())};
    std::vector<Index> index;
    std::vector<uint16_t> data;
    auto offset=[&] {
        auto bytes=sizeof(Header)+(groups.size()+1)*sizeof(Index)+2ull*data.size();
        if (bytes>=(1ull<<30)) throw std::runtime_error("table too large");
        return uint32_t(bytes);
    };
    for (auto& [value,ids]:groups) {
        if (ids.size()>maxGroup) throw std::runtime_error("too many candidates");
        index.push_back({value,offset()});
        for (auto i:ids) {
            auto& item=rows[i];
            data.push_back(uint16_t(item.text.size() | (item.code==value ? 0 : completion)));
            data.insert(data.end(),item.text.begin(),item.text.end());
        }
    }
    h.bytes=offset();
    index.push_back({0,h.bytes});
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out.exceptions(std::ios::badbit|std::ios::failbit);
    out.write(reinterpret_cast<const char*>(&h),sizeof(h));
    out.write(reinterpret_cast<const char*>(index.data()),index.size()*sizeof(Index));
    out.write(reinterpret_cast<const char*>(data.data()),data.size()*sizeof(uint16_t));
    out.close();
    std::cout<<"Wubi 86: "<<rows.size()<<" entries, "<<exact<<" exact keys, "
             <<groups.size()<<" total groups, "<<h.bytes<<" bytes\n";
}
}

int main(int argc,char** argv) {
    if (argc!=3) {
        std::cerr<<"usage: wubi.exe data/wubi/wubi86.txt build/wubi.lex\n";
        return 2;
    }
    try {
        auto rows=read(argv[1]);
        write(argv[2],rows);
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<"wubi: "<<e.what()<<'\n';
        return 1;
    }
}
