#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <string_view>
#include <algorithm>
#include <vector>

namespace qing {
// A mapping is owned by one text service. Windows shares the backing pages
// between processes. Never read or verify the whole dictionary on activation.
class Mapping {
    void* base_{};
public:
    Mapping() = default;
    Mapping(const Mapping&) = delete;
    Mapping& operator=(const Mapping&) = delete;
    ~Mapping() { if (base_) UnmapViewOfFile(base_); }
    void* map(const std::wstring& file, uint32_t writableBytes, uint32_t& size) {
        if (base_) { UnmapViewOfFile(base_); base_ = nullptr; }
        HANDLE f = CreateFileW(file.c_str(), GENERIC_READ | (writableBytes ? GENERIC_WRITE : 0),
            FILE_SHARE_READ | FILE_SHARE_DELETE | (writableBytes ? FILE_SHARE_WRITE : 0),
            nullptr, writableBytes ? OPEN_ALWAYS : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return nullptr;
        LARGE_INTEGER n{};
        bool ok = GetFileSizeEx(f, &n) && n.QuadPart < (1LL << 30);
        if (writableBytes && n.QuadPart!=0 && n.QuadPart!=writableBytes) ok=false;
        size = n.LowPart;
        HANDLE fileMap = ok ? CreateFileMappingW(f, nullptr, writableBytes ? PAGE_READWRITE : PAGE_READONLY,
                                                 0, writableBytes, nullptr) : nullptr;
        CloseHandle(f);
        if (fileMap) {
            base_ = MapViewOfFile(fileMap, writableBytes ? FILE_MAP_WRITE : FILE_MAP_READ, 0, 0, writableBytes);
            CloseHandle(fileMap);
        }
        return base_;
    }
};

inline std::wstring userFile(const wchar_t* leaf) {
    wchar_t dir[1024];
    auto size = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, 1024);
    if (!size || size >= 1024) return {};
    std::wstring path = std::wstring(dir) + L"\\QingIME";
    if (!CreateDirectoryW(path.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return {};
    return path + L"\\" + leaf;
}

// No sentence or keystroke log. Each completed selection replaces a bounded
// recent/context slot. Manually composed phrases refer to dictionary records.
class Habits {
    struct Phrase {
        LONG signature, checksum, size, dictionaryBytes;
        LONG records[12];
    };
    struct Data {
        LONG recent[1024], pairs[1024];
        Phrase phrases[128];
    };
    static_assert(sizeof(Data)==16384);
    Mapping mapping_;
    Data* data_{};
    // Four competing continuations per bucket. Keep only references to
    // dictionary records, never text from an application or literal input.
    struct Link { LONG tag, record, ageCount; };
    struct Links { Link groups[256][4]; };
    static_assert(sizeof(Links)==12288);
    Mapping linkMapping_;
    Links* links_{};
    static uint32_t hash(std::string_view code, std::wstring_view text={}) {
        uint32_t h=2166136261u;
        for (char c : code) h=(h ^ c)*16777619u;
        for (wchar_t c : text) h=(h ^ c)*16777619u;
        return (h ^ (h>>16)) | 0x80000000u;
    }
public:
    static uint32_t today() {
        FILETIME f{};
        GetSystemTimeAsFileTime(&f);
        return static_cast<uint32_t>(((uint64_t(f.dwHighDateTime)<<32) + f.dwLowDateTime) / 864000000000ull) & 4095;
    }
private:
    static uint32_t pairKey(std::string_view code, std::wstring_view previous) {
        if (previous.size()>2) previous.remove_prefix(previous.size()-2);
        return hash(code,previous);
    }
    static unsigned load(const LONG* word) { return *static_cast<const volatile LONG*>(word); }
public:
    void open(const std::wstring& profile) {
        data_=nullptr;
        links_=nullptr;
        if (profile==L":disabled:") return;
        auto file=profile.empty() ? userFile(L"habits-v1.bin") : profile+L".habits";
        uint32_t unused{};
        if (!file.empty()) data_=static_cast<Data*>(mapping_.map(file,sizeof(Data),unused));
        auto links=profile.empty() ? userFile(L"links-v1.bin") : profile+L".links";
        if (!links.empty()) links_=static_cast<Links*>(linkMapping_.map(links,sizeof(Links),unused));
    }
    void clear() {
        if(data_) {
            for(auto& w:data_->recent) InterlockedExchange(&w,0);
            for(auto& w:data_->pairs) InterlockedExchange(&w,0);
            for(auto& p:data_->phrases) {
                InterlockedExchange(&p.signature,0);InterlockedExchange(&p.checksum,0);
                InterlockedExchange(&p.size,0);InterlockedExchange(&p.dictionaryBytes,0);
                for(auto& r:p.records) InterlockedExchange(&r,0);
            }
        }
        if(links_) for(auto& group:links_->groups) for(auto& l:group) {
            InterlockedExchange(&l.tag,0);InterlockedExchange(&l.record,0);InterlockedExchange(&l.ageCount,0);
        }
    }
    void forget(std::string_view code,std::wstring_view word,std::wstring_view previous) {
        if(!data_) return;
        auto h=hash(code,word);
        LONG *p=&data_->recent[hash(code)&1023];
        auto n=load(p);
        if((n&~4095u)==(h&~4095u)) InterlockedCompareExchange(p,0,LONG(n));
        auto key=pairKey(code,previous);
        InterlockedCompareExchange(&data_->pairs[key&1023],0,LONG(h^(key*0x9e3779b1u)));
    }
    void connect(std::wstring_view prior, unsigned dictSize, unsigned record, bool deliberate) {
        if (!links_ || prior.empty() || !record) return;
        const unsigned key=pairKey({},prior)^dictSize;
        auto& group=links_->groups[key&255];
        auto* slot=&group[0];
        unsigned low=256,count=0,now=today();
        for (auto& row:group) {
            const auto r=load(&row.record), tag=load(&row.tag), stamp=load(&row.ageCount);
            const auto age=(now-(stamp>>8))&4095u;
            const unsigned weight=tag && age<56 ? (stamp&255) >> (age/14) : 0;
            if (r==record && tag==((key^(r*0x9e3779b1u))|1u)) {
                count=weight; slot=&row; break;
            }
            if (weight<low) { low=weight; slot=&row; }
        }
        InterlockedExchange(&slot->tag,0);
        InterlockedExchange(&slot->record,LONG(record));
        InterlockedExchange(&slot->ageCount,LONG((now<<8)|std::min(255u,count+(deliberate ? 4u : 1u))));
        InterlockedExchange(&slot->tag,LONG((key^(record*0x9e3779b1u))|1u));
    }
    template<class Visitor>
    void continuations(std::wstring_view prior,unsigned dictSize,Visitor&& visit) const {
        if (!links_ || prior.empty()) return;
        const unsigned key=pairKey({},prior)^dictSize,now=today();
        for (auto& row:links_->groups[key&255]) {
            const auto tag=load(&row.tag), r=load(&row.record), stamp=load(&row.ageCount);
            const auto age=(now-(stamp>>8))&4095u;
            if (age>=56 || !r || tag!=((key^(r*0x9e3779b1u))|1u) || tag!=load(&row.tag)) continue;
            const auto strength=(stamp&255) >> (age/14);
            if (strength) visit(r,strength);
        }
    }
    void selected(std::string_view code, std::wstring_view word, std::wstring_view previous, bool manual) {
        if (!data_ || code.empty()) return;
        unsigned printed = hash(code,word);
        // The time boost is for corrections. Typing a default repeatedly
        // contributes to frequency without continually reinforcing a mistake.
        if (manual)
            InterlockedExchange(data_->recent+(hash(code)&1023),LONG((printed&~4095u) | today()));
        if (!previous.empty()) {
            auto pair=pairKey(code,previous);
            InterlockedExchange(data_->pairs+(pair&1023),LONG(printed ^ (pair*0x9e3779b1u)));
        }
    }
    float boost(std::string_view code,std::wstring_view word,std::wstring_view previous) const {
        if (!data_) return 0;
        auto stored=load(data_->recent+(hash(code)&1023));
        unsigned printed=hash(code,word);
        float score=0;
        if ((stored&~4095u)==(printed&~4095u)) {
            unsigned days=(today()-stored)&4095;
            if (days<28) score=5.5f * (28-days) / 28.f;
        }
        if (!previous.empty()) {
            auto pair=pairKey(code,previous);
            auto entry=load(data_->pairs+(pair&1023));
            if (entry && entry==(printed^(pair*0x9e3779b1u))) score+=13.5f;
        }
        return score;
    }
    void remember(std::string_view code,std::wstring_view text,const std::vector<uint32_t>& ids,
                  uint32_t size,unsigned correctedTail=0) {
        if (!data_ || ids.size()<2 || ids.size()>12 || code.size()<2 ||
            correctedTail>=code.size() || correctedTail>96 ||
            std::find(ids.begin(),ids.end(),0u)!=ids.end()) return;
        auto signature=hash(code);
        auto& p = data_->phrases[signature&127];
        InterlockedExchange(&p.signature,0);
        // A correction consumes the entire remaining input. Store its length
        // with the piece count, without storing any keys or growing the file.
        // Older builds skip annotated entries because the count exceeds 12.
        p.size=static_cast<LONG>(ids.size() | (correctedTail<<8));
        p.dictionaryBytes=LONG(size);
        for (size_t i=0;i<12;++i) p.records[i] = i<ids.size() ? LONG(ids[i]) : 0;
        p.checksum=LONG(hash(code,text) ^ (correctedTail*0x9e3779b1u));
        InterlockedExchange(&p.signature,LONG(signature));
    }
    template<class Dict>
    std::wstring recall(std::string_view code,const Dict& lex,unsigned* correctedTail=nullptr,
                        uint32_t* lastRecord=nullptr) const {
        if (correctedTail) *correctedTail=0;
        if (lastRecord) *lastRecord=0;
        if (!data_) return {};
        auto signature=hash(code);
        auto& p=data_->phrases[signature&127];
        if (load(&p.signature)!=signature || load(&p.dictionaryBytes)!=lex.size()) return {};
        const auto packed=load(&p.size);
        const auto n=packed&255u, tail=packed>>8;
        if (n<2 || n>12 || tail>=code.size() || tail>96) return {};
        std::wstring text;
        uint32_t record=0;
        for (unsigned i=0;i<n;++i) {
            record=load(&p.records[i]);
            auto piece=lex.recover(record);
            if (piece.empty() || text.size()+piece.size()>96) return {};
            text+=piece;
        }
        if (load(&p.signature)!=signature || load(&p.checksum)!=(hash(code,text) ^ (tail*0x9e3779b1u))) return {};
        if (correctedTail) *correctedTail=tail;
        if (lastRecord && tail) *lastRecord=record;
        return text;
    }
};
}
