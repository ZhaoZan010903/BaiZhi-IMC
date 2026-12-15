#pragma once
#include "lexicon.hpp"
#include <ctime>
#include <charconv>

namespace baizhi::quick {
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

struct CivilTime { int year, month, day, weekday, hour, minute, second; };

inline CivilTime shifted(CivilTime t, int offset) {
    // Calendar arithmetic in days, independent of DST and local midnights.
    using namespace std::chrono;
    const auto date=sys_days(year(t.year)/unsigned(t.month)/unsigned(t.day))+days(offset);
    const year_month_day result(date);
    return {int(result.year()),int(unsigned(result.month())),int(unsigned(result.day())),
            int(weekday(date).c_encoding()),t.hour,t.minute,t.second};
}

inline void addAt(Kind kind, CivilTime date, unsigned used, std::vector<Candidate>& out,
                  unsigned long long unixSeconds=0) {
    auto append = [&](size_t slot, std::wstring text) {
        if (std::any_of(out.begin(),out.end(),[&](auto& c){return c.text==text;})) return;
        out.insert(out.begin()+std::min(slot,out.size()),{std::move(text),used,0,0,false,true});
    };
    auto number=[](uint64_t value,size_t digits=1) {
        char buffer[24];
        const auto end=std::to_chars(buffer,buffer+sizeof(buffer),value).ptr;
        const size_t n=end-buffer;
        std::wstring result(digits>n?digits-n:0,L'0');
        return result.append(buffer,end);
    };
    auto clock=[&] {return number(date.hour,2)+L":"+number(date.minute,2);};
    auto iso=[&] {return number(date.year,4)+L"-"+number(date.month,2)+L"-"+number(date.day,2);};
    constexpr wchar_t weekdays[]=L"日一二三四五六";
    switch(kind) {
    case Kind::none: return;
    case Kind::time:
        append(1,clock());
        append(4,clock()+L":"+number(date.second,2));
        break;
    case Kind::date:
        append(1,iso());
        append(4,number(date.year)+L"年"+number(date.month)+L"月"+number(date.day)+L"日");
        break;
    case Kind::weekday:
        append(1,std::wstring(L"星期")+weekdays[date.weekday%7]);
        append(4,std::wstring(L"周")+weekdays[date.weekday%7]);
        break;
    case Kind::dateTime:
        append(1,iso()+L" "+clock()+L":"+number(date.second,2));
        break;
    case Kind::unixTime: append(1,number(unixSeconds)); break;
    default: {
        const int offset=kind==Kind::yesterday ? -1 : kind==Kind::tomorrow ? 1 :
                         kind==Kind::before ? -2 : kind==Kind::after ? 2 : 0;
        auto d=shifted(date,offset);
        append(1,number(d.month)+L"月"+number(d.day)+L"日 周"+weekdays[d.weekday]);
        break;
    }
    }
}

inline void add(std::string_view key,std::vector<Candidate>& out) {
    const auto kind=classify(key);
    if (kind==Kind::none) return;
    const auto seconds=std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local,&seconds)) return;
#else
    if (!localtime_r(&seconds,&local)) return;
#endif
    addAt(kind,{local.tm_year+1900,local.tm_mon+1,local.tm_mday,local.tm_wday,
                local.tm_hour,local.tm_min,local.tm_sec},unsigned(key.size()),out,seconds);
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
} // namespace baizhi::quick
