#pragma once
#include "lexicon.hpp"
#include <cwchar>

namespace qing::quick {
// A value is sampled once on entry of the trigger. It stays fixed while the
// user pages or chooses, so the displayed and committed strings always agree.
enum class Kind { none, time, date, weekday, dateTime, unixTime, today, tomorrow, yesterday, after, before };
inline Kind classify(std::string_view key) {
    switch (key.size()) {
    case 2:
        if (key=="sj") return Kind::time;
        if (key=="rq") return Kind::date;
        if (key=="xq") return Kind::weekday;
        if (key=="dt") return Kind::dateTime;
        if (key=="ts") return Kind::unixTime;
        break;
    case 3:
        if (key=="sjc") return Kind::unixTime;
        break;
    case 4:
        if (key=="rqsj") return Kind::dateTime;
        if (key=="riqi") return Kind::date;
        break;
    case 6:
        if (key=="xingqi") return Kind::weekday;
        break;
    case 7:
        if (key=="shijian" || key=="xianzai") return Kind::time;
        if (key=="jintian") return Kind::today;
        if (key=="zuotian") return Kind::yesterday;
        if (key=="houtian") return Kind::after;
        break;
    case 8:
        if (key=="mingtian") return Kind::tomorrow;
        if (key=="qiantian") return Kind::before;
        break;
    }
    return Kind::none;
}

// Move the calendar date in local civil time, independent of DST changes.
inline SYSTEMTIME shifted(SYSTEMTIME now, int offset) {
    if (!offset) return now;
    FILETIME time{};
    if (!SystemTimeToFileTime(&now,&time)) return now;
    ULARGE_INTEGER ticks{};
    ticks.LowPart=time.dwLowDateTime;
    ticks.HighPart=time.dwHighDateTime;
    ticks.QuadPart += offset*864000000000LL;
    time.dwLowDateTime=ticks.LowPart;
    time.dwHighDateTime=ticks.HighPart;
    SYSTEMTIME result{};
    return FileTimeToSystemTime(&time,&result) ? result : now;
}

inline void addAt(Kind kind, SYSTEMTIME date, unsigned used, std::vector<Candidate>& out,
                  unsigned long long unixSeconds=0) {
    if (kind==Kind::none) return;
    wchar_t text[48]{};
    auto append = [&](size_t slot, const wchar_t* value) {
        if (!*value || std::any_of(out.begin(),out.end(),[&](auto& c){return c.text==value;})) return;
        out.insert(out.begin()+std::min(slot,out.size()),{value,used,0,0,false,true});
    };
    constexpr wchar_t days[]=L"日一二三四五六";
    int h=date.wHour, m=date.wMinute, s=date.wSecond;
    int year=date.wYear, month=date.wMonth, day=date.wDay;
    switch(kind) {
    case Kind::time:
        std::swprintf(text,48,L"%02d:%02d",h,m);
        append(1,text);
        std::swprintf(text,48,L"%02d:%02d:%02d",h,m,s);
        append(4,text);
        break;
    case Kind::date:
        std::swprintf(text,48,L"%04d-%02d-%02d",year,month,day);
        append(1,text);
        std::swprintf(text,48,L"%d年%d月%d日",year,month,day);
        append(4,text);
        break;
    case Kind::weekday:
        std::swprintf(text,48,L"星期%lc",days[date.wDayOfWeek%7]);
        append(1,text);
        std::swprintf(text,48,L"周%lc",days[date.wDayOfWeek%7]);
        append(4,text);
        break;
    case Kind::dateTime:
        std::swprintf(text,48,L"%04d-%02d-%02d %02d:%02d:%02d",year,month,day,h,m,s);
        append(1,text);
        break;
    case Kind::unixTime:
        std::swprintf(text,48,L"%llu",unixSeconds);
        append(1,text);
        break;
    default: {
        const int offset=kind==Kind::yesterday ? -1 : kind==Kind::tomorrow ? 1 :
                         kind==Kind::before ? -2 : kind==Kind::after ? 2 : 0;
        auto d=shifted(date,offset);
        std::swprintf(text,48,L"%d月%d日 周%lc",int(d.wMonth),int(d.wDay),days[d.wDayOfWeek%7]);
        append(1,text);
        break;
    }
    }
}

inline void add(std::string_view key,std::vector<Candidate>& out) {
    const auto kind=classify(key);
    if (kind==Kind::none) return;
    SYSTEMTIME local{};
    unsigned long long seconds{};
    if (kind==Kind::unixTime) {
        FILETIME utc{};
        GetSystemTimeAsFileTime(&utc);
        seconds=((uint64_t(utc.dwHighDateTime)<<32)+utc.dwLowDateTime)/10000000ull-11644473600ull;
    } else GetLocalTime(&local);
    addAt(kind,local,unsigned(key.size()),out,seconds);
}

// Only extract from a complete multi-character Chinese candidate. Leave
// brackets untouched for Latin strings, emoji, punctuation and partial words.
inline std::wstring_view character(std::wstring_view text,bool last) {
    size_t start=0,firstEnd=0;
    for (size_t i=0;i<text.size();) {
        start=i;
        unsigned cp=text[i++];
        if (cp>=0xd800 && cp<=0xdbff && i<text.size() && text[i]>=0xdc00 && text[i]<=0xdfff)
            cp=0x10000+((cp-0xd800)<<10)+(text[i++]-0xdc00);
        if (!((cp>=0x3400 && cp<=0x4dbf) || (cp>=0x4e00 && cp<=0x9fff) ||
              (cp>=0x20000 && cp<=0x2ee5f) || (cp>=0x30000 && cp<=0x3347f))) return {};
        if (!start) firstEnd=i;
    }
    if (!start) return {};
    return last ? text.substr(start) : text.substr(0,firstEnd);
}
} // namespace qing::quick
