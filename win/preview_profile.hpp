#pragma once
#include <windows.h>
#include <string>

// Standalone trials and their companion tools share a disposable profile.
// No process-global change to the machine/user environment or registry.
namespace qing {
inline std::wstring previewDirectory() {
    std::wstring path(32768,L'\0');
    auto size=GetModuleFileNameW(nullptr,path.data(),DWORD(path.size()));
    if (!size || size>=path.size()) return {};
    path.resize(size);
    path.resize(path.find_last_of(L"\\/")+1);
    return path;
}
inline bool previewFlag() {
#ifdef LOCAL_PREVIEW
    return true;
#else
    if (GetEnvironmentVariableW(L"BAIZHI_LOCAL_PREVIEW",nullptr,0) ||
        GetEnvironmentVariableW(L"BAIZHI_LOCAL_PREVIEW_071",nullptr,0)) return true;
    auto path=previewDirectory();
    if (path.empty()) return false;
    auto attr=GetFileAttributesW((path+L"preview.flag").c_str());
    if (attr==INVALID_FILE_ATTRIBUTES) attr=GetFileAttributesW((path+L"preview-071.flag").c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr&FILE_ATTRIBUTE_DIRECTORY);
#endif
}
inline bool preparePreview() {
    auto dir=previewDirectory();
    if (dir.empty()) return false;
    dir+=L"PreviewData";
    auto ensure=[](const std::wstring& path) {
        if (!CreateDirectoryW(path.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return false;
        DWORD attr=GetFileAttributesW(path.c_str());
        return attr!=INVALID_FILE_ATTRIBUTES && (attr&FILE_ATTRIBUTE_DIRECTORY) && !(attr&FILE_ATTRIBUTE_REPARSE_POINT);
    };
    if (dir.size()+32>=1024 || !ensure(dir) || !ensure(dir+L"\\QingIME")) return false;
    return SetEnvironmentVariableW(L"LOCALAPPDATA",dir.c_str()) &&
           SetEnvironmentVariableW(L"BAIZHI_LOCAL_PREVIEW",L"1");
}
}
