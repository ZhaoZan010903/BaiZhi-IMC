#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <string_view>

namespace baizhi {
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

namespace profiles {
inline bool directory(const std::wstring& path) {
    auto flags=GetFileAttributesW(path.c_str());
    return flags!=INVALID_FILE_ATTRIBUTES && (flags&FILE_ATTRIBUTE_DIRECTORY) && !(flags&FILE_ATTRIBUTE_REPARSE_POINT);
}
inline bool ensure(const std::wstring& path) {
    return CreateDirectoryW(path.c_str(),nullptr) || (GetLastError()==ERROR_ALREADY_EXISTS && directory(path));
}

// Publish a complete first-run snapshot in one rename. A concurrent process
// either wins that rename or uses the winner's profile. Do not merge later:
// resetting preferences must never make an old selection come back.
inline std::wstring openDirectory(const std::wstring& parent) {
    const auto target=parent+L"\\BaiZhi-IMC";
    const auto attributes=GetFileAttributesW(target.c_str());
    if(attributes!=INVALID_FILE_ATTRIBUTES)
        return (attributes&FILE_ATTRIBUTE_DIRECTORY) && !(attributes&FILE_ATTRIBUTE_REPARSE_POINT) ? target : std::wstring{};
    if(GetLastError()!=ERROR_FILE_NOT_FOUND) return {};
    const auto legacy=parent+L"\\QingIME";
    if (!directory(legacy)) return ensure(target) ? target : std::wstring{};
    const auto stage=target+L".import-"+std::to_wstring(GetCurrentProcessId())+L"-"+
                     std::to_wstring(GetCurrentThreadId())+L"-"+std::to_wstring(GetTickCount64());
    if (!CreateDirectoryW(stage.c_str(),nullptr)) return {};
    struct Entry {const wchar_t* name; DWORD bytes; bool variable=false;};
    constexpr Entry files[]{
        {L"modes-v1.bin",64}, {L"ranking-v1.bin",16384}, {L"adaptive-v1.bin",65536},
        {L"habits-v1.bin",16384}, {L"links-v1.bin",12288}, {L"intelligence-v1.bin",27263040},
        {L"phrases-v1.bin",24*1024*1024,true}, {L"game-chat-v1.txt",4096,true}
    };
    bool ok=true;
    for (const auto& entry:files) {
        const auto from=legacy+L"\\"+entry.name;
        WIN32_FILE_ATTRIBUTE_DATA meta{};
        if(!GetFileAttributesExW(from.c_str(),GetFileExInfoStandard,&meta)) {
            if(GetLastError()==ERROR_FILE_NOT_FOUND) continue;
            ok=false;break;
        }
        if((meta.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) ||
           meta.nFileSizeHigh || !meta.nFileSizeLow || meta.nFileSizeLow>entry.bytes ||
           (!entry.variable && meta.nFileSizeLow!=entry.bytes)) continue;
        const auto dest=stage+L"\\"+entry.name;
        if(!CopyFileW(from.c_str(),dest.c_str(),TRUE) || !SetFileAttributesW(dest.c_str(),FILE_ATTRIBUTE_NORMAL)) {
            ok=false;break;
        }
    }
    if (ok && MoveFileExW(stage.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH)) return target;
    for (const auto& entry:files) DeleteFileW((stage+L"\\"+entry.name).c_str());
    RemoveDirectoryW(stage.c_str());
    return directory(target) ? target : std::wstring{};
}
} // namespace profiles

inline std::wstring userFile(const wchar_t* leaf) {
    wchar_t dir[1024];
    auto size = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, 1024);
    if (!size || size >= 1024) return {};
    const auto path=profiles::openDirectory(dir);
    return path.empty() ? path : path + L"\\" + leaf;
}

struct FileStamp {
    uint64_t date{};
    bool operator==(const FileStamp&) const = default;
    static bool read(const std::wstring& path,FileStamp& stamp) {
        WIN32_FILE_ATTRIBUTE_DATA meta{};
        if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&meta) ||
           (meta.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))) return false;
        const auto& time=meta.ftLastWriteTime;
        stamp.date=(uint64_t(time.dwHighDateTime)<<32)|time.dwLowDateTime;
        return true;
    }
};
inline uint64_t uptimeMillis() {return GetTickCount64();}
inline std::wstring decimal(unsigned n) {return std::to_wstring(n);}
inline bool replaceFile(const std::wstring& path,std::string_view bytes) {
    const auto tmp=path+L"."+decimal(GetCurrentProcessId())+L"."+decimal(GetCurrentThreadId())+L".tmp";
    auto file=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) return false;
    DWORD done=0;
    bool ok=WriteFile(file,bytes.data(),DWORD(bytes.size()),&done,nullptr) && done==bytes.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if(ok && MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(tmp.c_str());
    return false;
}
} // namespace baizhi
