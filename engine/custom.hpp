#pragma once
#include "lexicon.hpp"
#include "phonetic.hpp"
#include <string>
#include <vector>
#include <utility>
namespace baizhi {
// Offsets also serve the offline phrase editor. No text parsing, tree building
// or disk scan in host applications during keystrokes.
class UserLexicon {
    struct Header { uint32_t magic, total, count, source; };
    struct Entry { uint32_t offset; uint16_t keySize, wordSize; };
    struct Posting {uint32_t key; Entry entry;};
    struct Footer {uint32_t magic,count;};
    static constexpr uint32_t mixedTag=0x01395a42;
    static uint32_t mixedKey(unsigned bucket,char tail) {return bucket*32u+unsigned(tail-'a');}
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
        if (!h_ || key.empty() || key.size()>format::maxInput) return;
        auto bytes=reinterpret_cast<const char*>(h_);
        auto entries=reinterpret_cast<const Entry*>(h_+1);
        const auto first=sizeof(Header)+h_->count*sizeof(Entry);
        auto read=[&](const Entry& e,unsigned limit=format::maxInput)->std::string_view {
            if ((e.offset&1) || e.offset<first || e.offset>=h_->source || !e.wordSize || !e.keySize ||
                e.wordSize>format::maxInput || e.keySize>limit ||
                e.offset+((e.keySize+1u)&~1u)+e.wordSize*2>h_->source) return {};
            return {bytes+e.offset,e.keySize};
        };
        unsigned place=0;
        auto insert=[&](const Entry& e) {
            auto w=reinterpret_cast<const wchar_t*>(bytes+e.offset+((e.keySize+1u)&~1u));
            std::wstring_view text(w,e.wordSize);
            auto same=std::find_if(choices.begin(),choices.end(),[&](const auto& c){return c.text==text;});
            if(same!=choices.end()) {
                if(unsigned(same-choices.begin())<place) return;
                choices.erase(same);
            }
            choices.insert(choices.begin()+place++,{std::wstring(text),unsigned(key.size()),50});
        };
        unsigned l=0,r=h_->count;
        while(l<r) {
            auto mid=l+(r-l)/2;
            if(read(entries[mid])<key) l=mid+1; else r=mid;
        }
        while(l<h_->count && place<32 && read(entries[l])==key) insert(entries[l++]);
        if(place || key.size()<3 || key.front()=='\'' || key.back()=='\'' ||
           (h_->source&3) || h_->source<first+sizeof(Footer)) return;

        // Version 1 files keep their original exact index and source offsets.
        // An optional footer before the source adds mixed syllable matches.
        auto footer=reinterpret_cast<const Footer*>(bytes+h_->source-sizeof(Footer));
        if(footer->magic!=mixedTag || footer->count>36*maxRows ||
           footer->count>(h_->source-first-sizeof(Footer))/sizeof(Posting)) return;
        const auto bucket=phonetic::bucket(key);
        if(bucket==phonetic::buckets) return;
        const auto target=mixedKey(bucket,key.back());
        auto end=reinterpret_cast<const Posting*>(footer);
        auto it=std::lower_bound(end-footer->count,end,target,
            [](const Posting& row,uint32_t id){return row.key<id;});
        // Each reading has at most one posting for a given bucket/tail.
        // A late match is still reachable in a large shared-prefix glossary.
        for(unsigned visited=0;it!=end && it->key==target && visited<maxRows && place<32;++visited,++it) {
            auto code=read(it->entry,2*format::maxInput);
            auto match=phonetic::match(key,code);
            if(match!=phonetic::Mixed && match!=phonetic::Full) continue;
            if(!place && match==phonetic::Mixed && !choices.empty() && choices.front().exact) place=1;
            insert(it->entry);
        }
    }

    // Accepted lines: pinyin<TAB>phrase or phrase<TAB>pinyin[<TAB>weight].
    // Use an apostrophe between sounds on a single-space-delimited line.
    // In tab-delimited imports both spaces and apostrophes can mark syllables.
    static bool save(const std::wstring& profile,std::wstring_view text,std::wstring& error) {
        using Row=std::pair<std::string,std::wstring>;
        std::vector<Row> rows,mixed;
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
            std::string key,abbr,parts;
            bool initial=true;
            if(valid(code)) for(auto c:code) {
                if(c==' ' || c=='\''){initial=true;continue;}
                key+=char(c|32);
                if(initial) {
                    if(!abbr.empty()) parts+='\'';
                    abbr+=key.back();
                }
                parts+=key.back();
                initial=false;
            }
            if (key.empty() || key.size()>96 || word.empty() || word.size()>96 ||
                word.find(L'\0')!=word.npos || word.find(L'\r')!=word.npos) {
                error=L"第 "+decimal(n)+L" 行格式有误。请用英文字母或拼音、空格、词语。单项最多 96 个字符。";return false;
            }
            if(++count>maxRows) {error=L"最多可保存 20,000 条短语。";return false;}
            rows.emplace_back(key,word);
            if(abbr.size()>1 && abbr!=key) {
                rows.emplace_back(abbr,word);
                mixed.emplace_back(std::move(parts),word);
            }
        }
        std::stable_sort(rows.begin(),rows.end(),[](auto& a,auto& b){return a.first<b.first;});
        rows.erase(std::unique(rows.begin(),rows.end()),rows.end());
        std::vector<char> bytes(sizeof(Header)+rows.size()*sizeof(Entry));
        auto append=[&](const Row& row) {
            const auto& [k,w]=row;
            Entry e{uint32_t(bytes.size()),uint16_t(k.size()),uint16_t(w.size())};
            bytes.insert(bytes.end(),k.begin(),k.end());
            if(bytes.size()&1) bytes.push_back(0);
            auto v=format::asBytes(w);bytes.insert(bytes.end(),v.begin(),v.end());
            return e;
        };
        for(size_t i=0;i<rows.size();++i) {
            auto e=append(rows[i]);
            std::memcpy(bytes.data()+sizeof(Header)+i*sizeof(Entry),&e,sizeof(e));
        }
        if(!mixed.empty()) {
            std::vector<Posting> index;
            for(const auto& row:mixed) {
                const auto& parts=row.first;
                const auto e=append(row);
                const auto initial=parts[parts.rfind('\'')+1];
                phonetic::indexReading(parts,[&](unsigned bucket) {
                    index.push_back({mixedKey(bucket,initial),e});
                    if(parts.back()!=initial) index.push_back({mixedKey(bucket,parts.back()),e});
                });
            }
            std::stable_sort(index.begin(),index.end(),[](const auto& a,const auto& b){return a.key<b.key;});
            auto start=(bytes.size()+3)&~size_t(3);
            Footer footer{mixedTag,uint32_t(index.size())};
            const auto size=index.size()*sizeof(Posting);
            bytes.resize(start+size+sizeof(Footer));
            if(size) std::memcpy(bytes.data()+start,index.data(),size);
            std::memcpy(bytes.data()+start+size,&footer,sizeof(Footer));
        }
        if(bytes.size()+text.size()*2>24*1024*1024u) {error=L"词库索引超出上限，请减少条目。";return false;}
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
