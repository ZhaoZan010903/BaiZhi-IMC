#pragma once
#include "lexlinks_table.hpp"
#include "corpus.hpp"

namespace baizhi::lexlinks {
inline void import(const char* name,Table& table) {
    using corpus::require;
    std::ifstream file(name,std::ios::binary);
    auto read=[&](auto* data,unsigned size) {
        require(bool(file.read(reinterpret_cast<char*>(data),size*sizeof(*data))),"short link table");
    };
    read(&table.info,1);
    require(table.info.valid(),"invalid link table header");
    read(table.terms+1,table.info.rows);
    read(table.edges,table.info.links);
    require(file.peek()==EOF && !file.bad(),"surplus bytes in link table");
    unsigned first=0;
    std::fill(std::begin(table.slots),std::end(table.slots),0);
    for(unsigned i=1;i<=table.info.rows;i++) {
        const auto& row=table.terms[i];
        require(row.tag && !row.reserved && row.start==first && row.count && row.count<=64 &&
                first+row.count<=table.info.links && table.insert(i),"invalid link row");
        uint32_t previous=0;
        for(unsigned j=0;j<row.count;++j) {
            const auto& e=table.edges[first++];
            require(e.target && e.target>previous && e.target!=row.tag &&
                    (e.adjacent || e.nearby || e.distant) && e.support>=2,"invalid direction");
            previous=e.target;
        }
    }
    require(first==table.info.links,"unreferenced edges");
}
}
