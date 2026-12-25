#pragma once
#include "corpus.hpp"
#include "distribution_table.hpp"

namespace baizhi::distribution {
// Expand only in the host builder. Each input row is validated before its
// offset or identifier is allowed into the memory-mapped runtime graph.
inline void import(const char* path,Model& m) {
    using corpus::require;
    std::ifstream input(path,std::ios::binary);
    auto read=[&](auto* p,size_t count) {
        require(bool(input.read(reinterpret_cast<char*>(p),sizeof(*p)*count)),"truncated distribution");
    };
    read(&m.header,1);
    require(m.header.valid(),"bad distribution dimensions");
    read(m.terms,m.header.terms);read(m.links,m.header.links);
    require(input.peek()==EOF && !input.bad(),"trailing distribution bytes");
    unsigned next=0;
    for(unsigned i=1;i<m.header.terms;++i) {
        const auto& t=m.terms[i];
        require(t.length && t.length<=4 && t.start==next && t.degree<=72 &&
                next<=m.header.links && t.degree<=m.header.links-next && m.insert(Id(i)),
                "invalid distribution term");
        next+=t.degree;
    }
    require(next==m.header.links,"unreferenced semantic links");
    for(unsigned i=0;i<m.header.links;++i) {
        auto& e=m.links[i];
        require(e.to && e.to<m.header.terms && e.confidence,"invalid distribution link");
    }
}
} // namespace baizhi::distribution
