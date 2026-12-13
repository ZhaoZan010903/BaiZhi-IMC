#pragma once

#include <algorithm>
#include <ctime>
#include <cwchar>

namespace qing::quick {
struct CivilTime {
    int wYear, wMonth, wDay, wDayOfWeek, wHour, wMinute, wSecond;
};
inline CivilTime civil(const std::tm& local) {
    return {local.tm_year+1900, local.tm_mon+1, local.tm_mday, local.tm_wday,
            local.tm_hour, local.tm_min, local.tm_sec};
}
inline CivilTime shifted(CivilTime now,int offset) {
    if (!offset) return now;
    // Normalize at local noon to avoid crossing a midnight DST transition.
    std::tm shifted{};
    shifted.tm_year=now.wYear-1900;
    shifted.tm_mon=now.wMonth-1;
    shifted.tm_mday=now.wDay+offset;
    shifted.tm_hour=12;
    shifted.tm_isdst=-1;
    if (std::mktime(&shifted)==std::time_t(-1)) return now;
    return civil(shifted);
}

// Bionic uses four-byte wchar_t. Only the fixed BMP calendar formats pass
// through swprintf. Candidate strings and mapped dictionary data stay UTF-16.
template<class... Args>
inline void formatTime(char16_t* output,size_t capacity,const wchar_t* format,Args... args) {
    wchar_t text[48]{};
    auto n=std::swprintf(text,48,format,args...);
    if (n<=0 || n>=48 || size_t(n)>=capacity) {
        *output=0;
        return;
    }
    std::copy_n(text,n+1,output);
}
} // namespace qing::quick
