#include "format.hpp"
#include "edit_filter.hpp"
#include "sequence.hpp"
#include <memory>
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace baizhi::format;
namespace {
struct Word {
    std::wstring text;
    std::vector<uint16_t> sounds;
    uint32_t freq;
};
struct Row {
    unsigned bin;
    std::string key;
    uint32_t word;
};
Header header;
std::map<std::string, uint16_t> syllables;
std::vector<Word> words;
std::vector<Row> rows;

std::wstring wide(std::string_view s) {
    std::wstring w(s.size(), 0);
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
    if (n < 1) throw std::runtime_error("Invalid UTF-8 in source");
    w.resize(n);
    return w;
}
void add(Table t, std::string_view k, unsigned id) {
    rows.push_back({bucket(t, k), std::string(k), id});
}
void complete(std::wstring_view head, std::wstring_view tail, uint32_t freq) {
    auto id = static_cast<uint32_t>(words.size());
    words.push_back({std::wstring(tail), {}, freq});
    add(Next, asBytes(head), id);
}
void load(const char* path, bool continuation) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error(std::string("Missing source: ") + path);
    std::string line;
    unsigned lineNo = 0;
    while (std::getline(f, line)) {
        ++lineNo;
        if (line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);
        if (line.empty() || line.front() == '#') continue;
        auto mid = line.find('\t'), last = line.rfind('\t');
        if (mid == std::string::npos || mid == last) throw std::runtime_error("Bad columns on line " + std::to_string(lineNo));
        auto code = line.substr(0, mid);
        auto text = wide(line.substr(mid + 1, last - mid - 1));
        uint32_t frequency = std::stoul(line.substr(last + 1));
        if (continuation) { complete(wide(code), text, frequency); continue; }
        std::istringstream ss(code);
        std::string part, full, initials;
        std::vector<uint16_t> ids;
        while (ss >> part) {
            if (part.size() > 7 || part.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos)
                throw std::runtime_error("Bad syllable " + part);
            auto [it, inserted] = syllables.emplace(part, static_cast<uint16_t>(syllables.size()));
            if (inserted) {
                if (it->second >= nSyl) throw std::runtime_error("Too many syllables");
                std::memcpy(header.syllable[it->second], part.data(), part.size());
            }
            ids.push_back(it->second);
            full += part;
            initials.push_back(part[0]);
        }
        if (ids.empty() || ids.size() > maxWord || full.size() > maxInput || text.size() > maxInput)
            throw std::runtime_error("Unsupported entry on line " + std::to_string(lineNo));
        auto id = static_cast<uint32_t>(words.size());
        words.push_back({text, ids, frequency});
        ++header.entries;
        add(Full, full, id);
        // Common abbreviated forms have their own index. Rare characters stay
        // out of it, but remain accessible with their full spelling.
        if (ids.size() <= 12 && frequency >= (ids.size() == 1 ? 1000u : 8u)) add(Short, initials, id);
        if (frequency >= 3500 && text.size() == ids.size() && text.size() <= 8) {
            for (size_t i = 1; i < text.size() && i <= 4; ++i) {
                if (i == 1 && text.size() > 4) continue;
                complete(text.substr(0, i), text.substr(i), frequency);
            }
        }
    }
}
void save(const char* path,const char* modelPath) {
    auto model=std::make_unique<baizhi::sequence::Weights>();
    auto edits=std::make_unique<baizhi::correction::EditFilter>();
    std::ifstream stream(modelPath,std::ios::binary);
    if(!stream.read(reinterpret_cast<char*>(model.get()),sizeof *model) || stream.peek()!=EOF)
        throw std::runtime_error("Unexpected phrase model size");
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        if (a.bin != b.bin) return a.bin < b.bin;
        if (a.key != b.key) return a.key < b.key;
        auto &wa = words[a.word], &wb = words[b.word];
        if (wa.freq != wb.freq) return wa.freq > wb.freq;
        return a.word < b.word;
    });
    for (size_t i = 0; i < rows.size(); ++i)
        if (!i || rows[i].key != rows[i-1].key || rows[i].bin != rows[i-1].bin) ++header.groups;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    if(header.groups>groupMask) throw std::runtime_error("too many groups for the lookup index");
    std::vector<uint32_t> offsets,index(lookupSlots);
    unsigned longest=0;
    uint32_t pos = sizeof(Header) + (header.groups + 1) * 4;
    out.seekp(pos);
    auto write = [&](const void* p, uint32_t bytes) {
        if (bytes) out.write(static_cast<const char*>(p), bytes);
        pos += bytes;
    };
    size_t i = 0;
    for (unsigned bin = 0; bin < buckets; ++bin) {
        header.start[bin] = static_cast<uint32_t>(offsets.size());
        while (i < rows.size() && rows[i].bin == bin) {
            auto& key = rows[i].key;
            size_t j = i + 1;
            while (j < rows.size() && rows[j].bin == bin && rows[j].key == key) ++j;
            bool next = bin >= fullBuckets + shortBuckets;
            size_t limit = next ? 12 : (bin >= fullBuckets ? 1024 : 65535);
            auto n = static_cast<uint16_t>(std::min(j-i, limit));
            const auto hashValue=baizhi::format::hash(next?Next:bin>=fullBuckets?Short:Full,key);
            unsigned slot=hashValue&groupMask,probes=1;
            while(index[slot]) {slot=(slot+probes)&groupMask;++probes;}
            longest=std::max(longest,probes);
            index[slot]=(hashValue&~groupMask)|uint32_t(offsets.size()+1);
            offsets.push_back(pos);
            Group g{static_cast<uint16_t>(key.size()), n};
            write(&g, sizeof g);
            write(key.data(), g.bytes);
            if (pos % 2) write("", 1);
            for (unsigned k = 0; k < n; ++k) {
                auto& word = words[rows[i+k].word];
                Record r{static_cast<uint16_t>(std::lround(std::log2(double(word.freq) + 1) * 1024)),
                         static_cast<uint8_t>(word.text.size()), static_cast<uint8_t>(word.sounds.size())};
                if(bin<fullBuckets) edits->add(key,r.weight,r.units);
                write(&r, sizeof r);
                write(word.text.data(), r.units * 2);
                write(word.sounds.data(), r.sounds * 2);
            }
            i = j;
        }
    }
    header.start[buckets] = header.groups;
    offsets.push_back(pos);
    header.bytes = pos;
    header.syllables = static_cast<uint32_t>(syllables.size());
    std::memcpy(header.signature, magic, sizeof magic);
    const auto offset=indexOffset(header.bytes);
    out.seekp(offset);
    Index extra{Index::signature,lookupSlots,sizeof *model,sizeof *edits};
    out.write(reinterpret_cast<const char*>(&extra),sizeof extra);
    out.write(reinterpret_cast<const char*>(index.data()),index.size()*sizeof(index[0]));
    out.write(reinterpret_cast<const char*>(model.get()),sizeof *model);
    out.write(reinterpret_cast<const char*>(edits.get()),sizeof *edits);
    out.seekp(0);
    write(&header, sizeof header);
    write(offsets.data(), static_cast<uint32_t>(offsets.size() * 4));
    out.close();
    std::cout << header.entries << " entries, " << header.syllables << " syllables, "
              << header.groups << " groups, " << header.bytes << " record bytes, "
              << index.size()*sizeof(index[0]) << " index bytes, " << sizeof *edits << " edit filter bytes, "
              << sizeof *model << " scoring bytes, max probes " << longest << "\n";
}
}
int main(int argc, char** argv) try {
    if (argc != 5) throw std::runtime_error("usage: compile lexicon.tsv predictions.tsv sequence.bin baizhi.lex");
    load(argv[1], false);
    load(argv[2], true);
    save(argv[4],argv[3]);
    return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
