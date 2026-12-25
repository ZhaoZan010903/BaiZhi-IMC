#pragma once
#include "corpus.hpp"
#include "sparse_table.hpp"

namespace baizhi::sparse {
// Reject malformed input before expanding the compact source into the
// shared read-only dictionary. The hot path needs only the selected group.
inline void import(const char* path,Table& m) {
    using corpus::require;
    std::ifstream in(path,std::ios::binary);
    auto read=[&](auto* p,size_t n) {
        require(bool(in.read(reinterpret_cast<char*>(p),sizeof(*p)*n)),"truncated sparse model");
    };
    read(&m.info,1);require(m.info.valid(),"sparse dimensions");
    read(m.groups,m.info.groups);read(m.terms,m.info.terms);read(m.rows,m.info.rows);
    require(in.peek()==EOF && !in.bad(),"trailing sparse bytes");
    unsigned nextTerm=0,nextRow=0,last=0;
    for(unsigned i=0;i<m.info.groups;++i) {
        const auto& g=m.groups[i];
        require(g.key>last && g.base==nextTerm && g.first==nextRow && g.words>=2 &&
                g.words<=maxRivals && g.words<=m.info.terms-nextTerm &&
                g.count && g.count<=m.info.rows-nextRow,"sparse group");
        last=g.key;
        for(unsigned j=0;j<g.words;++j) for(unsigned k=0;k<j;++k)
            require(m.terms[g.base+j].tag!=m.terms[g.base+k].tag,"sparse duplicate class");
        for(unsigned j=0;j<g.count;++j) {
            const auto& r=m.rows[nextRow++];
            require((!j || r.key>m.rows[nextRow-2].key) && r.winner<g.words &&
                    r.share>=128 && r.support>=4,"sparse rule");
        }
        nextTerm+=g.words;
    }
    require(nextTerm==m.info.terms && nextRow==m.info.rows,"unreferenced sparse weights");
}
} // namespace baizhi::sparse
