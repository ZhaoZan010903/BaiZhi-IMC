#pragma once
#include "modes.hpp"
#include <array>
#include <vector>

namespace qing::game_chat {
// Check the current TSF client only. A launcher, unrelated desktop app or
// another running game must not change the active application's input mode.
inline std::wstring_view basename(std::wstring_view path) {
    const auto cut=path.find_last_of(L"\\/");
    return cut==path.npos ? path : path.substr(cut+1);
}
inline bool same(std::wstring_view a,std::wstring_view b) {
    return a.size()==b.size() &&
        CompareStringOrdinal(a.data(),int(a.size()),b.data(),int(b.size()),TRUE)==CSTR_EQUAL;
}
inline bool builtIn(std::wstring_view name) {
    for (auto known:{L"DeltaForceClient-Win64-Shipping.exe",L"DeltaForceClient.exe",
                     L"Wow.exe",L"WowClassic.exe",L"WowT.exe",L"WowClassicT.exe",
                     L"League of Legends.exe"})
        if (same(name,known)) return true;
    return false;
}

struct Programs {
    static constexpr size_t limit=4;
    std::vector<std::wstring> names;
    bool contains(std::wstring_view name) const {
        for (auto& entry:names) if (same(name,entry)) return true;
        return false;
    }
    bool append(std::wstring_view name) {
        if (names.size()>=limit || name.size()<5 || name.size()>255 ||
            !same(name.substr(name.size()-4),L".exe") || builtIn(name) || contains(name)) return false;
        for (auto ch:name) if (ch<32 || std::wstring_view(L"<>:\"/\\|?*").find(ch)!=name.npos) return false;
        names.emplace_back(name);
        return true;
    }
    // The list contains basenames only. No executable is opened or run.
    void load() {
        names.clear();
        const auto path=userFile(L"game-chat-v1.txt");
        if (path.empty()) return;
        HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,
                                OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if (file==INVALID_HANDLE_VALUE) return;
        std::array<wchar_t,1+limit*257> buffer{};
        DWORD n{};
        const bool ok=GetFileSize(file,nullptr)<=sizeof(buffer) &&
                      ReadFile(file,buffer.data(),DWORD(sizeof(buffer)),&n,nullptr);
        CloseHandle(file);
        if (!ok || n<2 || n%2 || buffer[0]!=0xfeff) return;
        std::wstring_view lines(buffer.data()+1,n/2-1);
        while (!lines.empty()) {
            const auto end=lines.find_first_of(L"\r\n");
            if (end) append(lines.substr(0,end));
            if (end==lines.npos) break;
            lines.remove_prefix(end+1);
        }
    }
    bool save() const {
        const auto path=userFile(L"game-chat-v1.txt");
        if (path.empty()) return false;
        const auto tmp=path+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        std::wstring content(1,wchar_t(0xfeff));
        for (const auto& entry:names) content+=entry+L"\r\n";
        HANDLE file=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (file==INVALID_HANDLE_VALUE) return false;
        DWORD n{};
        const auto bytes=DWORD(content.size()*sizeof(wchar_t));
        const bool ok=WriteFile(file,content.data(),bytes,&n,nullptr) && n==bytes;
        CloseHandle(file);
        if (ok && MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
        DeleteFileW(tmp.c_str());
        return false;
    }
};

inline bool currentClient() noexcept try {
    wchar_t path[1024];
    const auto n=GetModuleFileNameW(nullptr,path,ARRAYSIZE(path));
    if (!n || n>=ARRAYSIZE(path)) return false;
    const auto name=basename({path,n});
    if (builtIn(name)) return true;
    Programs added;
    added.load();
    return added.contains(name);
} catch (...) {return false;}

inline RECT chatAnchor(RECT client) {
    const auto x=client.left+(client.right-client.left)/5;
    const auto y=client.top+(client.bottom-client.top)*3/4;
    return {x,y,x+1,y+1};
}
} // namespace qing::game_chat
