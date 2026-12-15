#pragma once
#include "lexicon.hpp"
#include <string>
#include <vector>
#include <utility>
namespace baizhi {
// Offsets also serve the offline phrase editor. No text parsing, tree building
// or disk scan in host applications during keystrokes.
class UserLexicon {
    struct Header { uint32_t magic, total, count, source; };
    struct Entry { uint32_t offset; uint16_t keySize, wordSize; };
    static constexpr uint32_t signature=0x31435551;
    Mapping map_;
    const Header* h_{};
    std::wstring path_;
    FileStamp version_{};
    uint64_t nextCheck_{};
public:
    static constexpr size_t limit=500000;
    static constexpr size_t maxRows=20000;
    void open(const std::wstring& profile={}) {
        h_=nullptr; version_={}; nextCheck_=0;
        path_=profileFile(profile,L"phrases-v1.bin",L".words");
        refresh();
    }
    void refresh() {
        if (path_.empty()) return;
        auto now=uptimeMillis();
        if (now<nextCheck_) return;
        nextCheck_=now+1500;
        FileStamp stamp{};
        if(!FileStamp::read(path_,stamp)) {h_=nullptr; version_={};return;}
        if(h_ && version_==stamp) return;
        uint32_t size=0;
        h_=nullptr;
        auto head=static_cast<const Header*>(map_.map(path_,0,size));
        if (!head || size<sizeof(Header) || size>24*1024*1024u || head->magic!=signature ||
            head->total!=size || (size&1) || head->source>size || (head->source&1) ||
            size-head->source > 2*limit || head->count>maxRows*2 ||
            sizeof(Header)+head->count*sizeof(Entry)>head->source) return;
        h_=head; version_=stamp;
    }
    std::wstring_view source() const {
        if(!h_) return {};
        return {reinterpret_cast<const wchar_t*>(reinterpret_cast<const char*>(h_)+h_->source),
                (h_->total-h_->source)/2};
    }
    void add(std::vector<Candidate>& choices,std::string_view key) const {
        if (!h_ || key.empty()) return;
        auto bytes=reinterpret_cast<const char*>(h_);
        auto entries=reinterpret_cast<const Entry*>(h_+1);
        auto read=[&](const Entry& e)->std::string_view {
            if ((e.offset&1) || e.offset >= h_->source || e.wordSize>96 || e.keySize>96 ||
                e.offset+((e.keySize+1u)&~1u)+e.wordSize*2>h_->source) return {};
            return {bytes+e.offset,e.keySize};
        };
        unsigned l=0,r=h_->count;
        while(l<r) {
            auto mid=l+(r-l)/2;
            if(read(entries[mid])<key) l=mid+1; else r=mid;
        }
        unsigned place=0;
        while(l<h_->count && place<32 && read(entries[l])==key) {
            auto& e=entries[l++];
            auto w=reinterpret_cast<const wchar_t*>(bytes+e.offset+((e.keySize+1u)&~1u));
            if (!e.wordSize) continue;
            std::wstring text(w,e.wordSize);
            if (std::any_of(choices.begin(),choices.begin()+place,[&](auto& c){return c.text==text;})) continue;
            std::erase_if(choices,[&](auto& c){return c.text==text;});
            choices.insert(choices.begin()+place++,{std::move(text),unsigned(key.size()),50});
        }
    }

    // Accepted lines: pinyin<TAB>phrase or phrase<TAB>pinyin[<TAB>weight].
    // Syllables separated by spaces also generate an initials index.
    static bool save(const std::wstring& profile,std::wstring_view text,std::wstring& error) {
        using Row=std::pair<std::string,std::wstring>;
        std::vector<Row> rows;
        size_t count=0;
        if (text.size()>limit) {error=L"词库超过 50 万字符。";return false;}
        auto trim=[](std::wstring_view s) {
            auto i=s.find_first_not_of(L" \t\r\n");
            if (i==s.npos) return std::wstring_view{};
            return s.substr(i,s.find_last_not_of(L" \t\r\n")-i+1);
        };
        auto valid=[](std::wstring_view code) {
            return !code.empty() && code.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ '")==code.npos;
        };
        auto remain=text;
        for (unsigned n=1;!remain.empty();++n) {
            auto end=remain.find(L'\n');
            auto line=trim(remain.substr(0,end));
            remain.remove_prefix(end==remain.npos ? remain.size() : end+1);
            if (line.empty() || line.front()==L'#') continue;
            auto sep=line.find(L'\t');
            if (sep==line.npos) sep=line.find(L' ');
            auto code=trim(line.substr(0,sep));
            auto word=sep==line.npos ? std::wstring_view{} : trim(line.substr(sep+1));
            if (auto tail=word.find(L'\t');tail!=word.npos) word=trim(word.substr(0,tail));
            if (!valid(code) && valid(word)) std::swap(code,word);
            std::string key,abbr;
            bool initial=true;
            if(valid(code)) for(auto c:code) {
                if(c==' ' || c=='\''){initial=true;continue;}
                key+=char(c|32); if(initial) abbr+=key.back(); initial=false;
            }
            if (key.empty() || key.size()>96 || word.empty() || word.size()>96 ||
                word.find(L'\0')!=word.npos || word.find(L'\r')!=word.npos) {
                error=L"第 "+decimal(n)+L" 行格式有误。请用英文字母或拼音、空格、词语。单项最多 96 个字符。";return false;
            }
            if(++count>maxRows) {error=L"最多可保存 20,000 条短语。";return false;}
            rows.emplace_back(key,word);
            if(abbr.size()>1 && abbr!=key) rows.emplace_back(abbr,word);
        }
        std::stable_sort(rows.begin(),rows.end(),[](auto& a,auto& b){return a.first<b.first;});
        std::vector<char> bytes(sizeof(Header)+rows.size()*sizeof(Entry));
        for(size_t i=0;i<rows.size();++i) {
            auto& [k,w]=rows[i];
            Entry e{uint32_t(bytes.size()),uint16_t(k.size()),uint16_t(w.size())};
            std::memcpy(bytes.data()+sizeof(Header)+i*sizeof(Entry),&e,sizeof(e));
            bytes.insert(bytes.end(),k.begin(),k.end());
            if (bytes.size()&1) bytes.push_back(0);
            auto v=format::asBytes(w); bytes.insert(bytes.end(),v.begin(),v.end());
        }
        Header header{signature,uint32_t(bytes.size()+2*text.size()),uint32_t(rows.size()),uint32_t(bytes.size())};
        std::memcpy(bytes.data(),&header,sizeof(header));
        if(!text.empty()) {auto v=format::asBytes(text); bytes.insert(bytes.end(),v.begin(),v.end());}
        auto path=profileFile(profile,L"phrases-v1.bin",L".words");
        if (path.empty() || profile==L":disabled:") {error=L"个人词库路径不可用。";return false;}
        if(!replaceFile(path,{bytes.data(),bytes.size()})) {
            error=L"未能写入词库，原文件保持不变。";return false;
        }
        return true;
    }
};
}
