// Host-only A/B test helper. Never write the supplied dictionary, create a
// file outside the test directory, or replace an existing file.
#include "lexicon.hpp"
#include "../tools/forecast_io.hpp"
#include "../tools/distribution_io.hpp"
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>

namespace fs=std::filesystem;
using namespace baizhi;
using corpus::require;

int main(int argc,char** argv) try {
    require(argc==5,"expected dictionary test-copy.lex forecast.bzf relations.bzd");
    const fs::path original(argv[1]),copy(argv[2]);
    const auto inside=fs::canonical(copy.parent_path()).lexically_relative(fs::canonical("build"));
    require(!inside.empty() && inside!="." && *inside.begin()!="..","choose a test directory under build/");
    require((copy.filename()=="control.lex" || copy.filename()=="updated.lex") && !fs::exists(copy),
            "test copy must be a new control.lex or updated.lex");

    Lexicon input;
    require(input.open(original.wstring()) && input.forecastModel() && input.wordRelations(),"invalid source dictionary");
    auto turns=std::make_unique<forecast::Table>();
    auto relations=std::make_unique<distribution::Model>();
    forecast::import(argv[3],*turns);
    distribution::import(argv[4],*relations);

    // The current and previous bundle have the same fixed offsets here.
    const size_t start=format::indexOffset(input.size())+sizeof(format::Index)+format::lookupSlots*4;
    require(fs::copy_file(original,copy),"cannot create dictionary copy");
    std::fstream out(copy,std::ios::binary|std::ios::out|std::ios::in);
    auto put=[&](size_t offset,const auto& value) {
        out.seekp(start+offset);
        require(bool(out.write(reinterpret_cast<const char*>(&value),sizeof(value))),"table write failed");
    };
    put(offsetof(sequence::Bundle,forecast),*turns);
    put(offsetof(sequence::Bundle,distribution),*relations);
    out.close();
    require(bool(out) && fs::file_size(original)==fs::file_size(copy),"dictionary size changed");
    Lexicon check;
    require(check.open(copy.wstring()) && check.forecastModel() && check.wordRelations() &&
            std::memcmp(check.forecastModel(),turns.get(),sizeof(*turns))==0 &&
            std::memcmp(check.wordRelations(),relations.get(),sizeof(*relations))==0,
            "cannot verify test dictionary");
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"topic-lexicon: "<<e.what()<<"\n";
    return 1;
}
