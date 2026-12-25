#pragma once
// Test-only adapter. Use the project's real Windows mappings with UTF-16
// paths and never fall back to the installed desktop profile.
#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <vector>
#define baizhi baizhi_host
#include "win/storage.hpp"
#undef baizhi

namespace baizhi {
inline std::wstring hostPath(const std::u16string& path) {
    static_assert(sizeof(wchar_t)==sizeof(char16_t));
    return {path.begin(),path.end()};
}
inline std::u16string userFile(const char16_t*) {return {};}
struct Mapping {
    baizhi_host::Mapping storage;
    void* map(const std::u16string& path,uint32_t writable,uint32_t& size) {
        return storage.map(hostPath(path),writable,size);
    }
};
struct FileStamp : baizhi_host::FileStamp {
    static bool read(const std::u16string& path,FileStamp& stamp) {
        return baizhi_host::FileStamp::read(hostPath(path),stamp);
    }
};
using baizhi_host::uptimeMillis;
inline std::u16string decimal(unsigned n) {
    auto s=std::to_string(n);
    return {s.begin(),s.end()};
}
inline bool replaceFile(const std::u16string& path,std::string_view bytes) {
    return baizhi_host::replaceFile(hostPath(path),bytes);
}
}
