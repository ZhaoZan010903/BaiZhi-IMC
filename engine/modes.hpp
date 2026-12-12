#pragma once
#include "habits.hpp"

namespace qing {
struct Modes {
    struct Storage { LONG flags; LONG recent[15]; } local{};
    Storage* data=&local;
    Mapping mapping;
    bool chinese=true;
    void open(const std::wstring& profile) {
        data=&local; local={};
        if (profile==L":disabled:") return;
        auto path = profile.empty() ? userFile(L"modes-v1.bin") : profile+L".modes";
        uint32_t size{};
        if (!path.empty()) if(auto p=mapping.map(path,sizeof(Storage),size)) data=static_cast<Storage*>(p);
    }
    unsigned flags() const {return static_cast<const volatile Storage*>(data)->flags;}
    bool wide() const {return (flags()&4)!=0;}
    bool statusBarVisible() const {return !(flags()&8);}
    bool inlineMode() const {return (flags()&16)!=0;}
    void toggleInline() {InterlockedXor(&data->flags,16);}
    void toggleStatusBar() {InterlockedXor(&data->flags,8);}
    bool cnPunct() const {return chinese ? !(flags()&1) : bool(flags()&2);}
    void marks() {InterlockedXor(&data->flags,chinese ? 1 : 2);}
    void width() {InterlockedXor(&data->flags,4);}
    void used(unsigned icon) {
        if(!icon) return;
        for(auto& entry:data->recent) {
            auto n=static_cast<unsigned>(InterlockedExchange(&entry,LONG(icon)));
            if(!n || n==icon) break;
            icon=n;
        }
    }
};
inline wchar_t printable(unsigned vk,bool shift) {
    if(vk>='A' && vk<='Z') return wchar_t(shift ? vk : vk+32);
    if(vk>='0' && vk<='9') return shift ? L")!@#$%^&*("[vk-'0'] : wchar_t(vk);
    switch(vk) {
        case VK_SPACE:return L' ';
        case VK_OEM_1:return shift ? L':' : L';';
        case VK_OEM_2:return shift ? L'?' : L'/';
        case VK_OEM_3:return shift ? L'~' : wchar_t(96);
        case VK_OEM_4:return shift ? L'{' : L'[';
        case VK_OEM_5:return shift ? L'|' : L'\\';
        case VK_OEM_6:return shift ? L'}' : L']';
        case VK_OEM_7:return shift ? L'"' : L'\'';
        case VK_OEM_MINUS:return shift ? L'_' : L'-';
        case VK_OEM_PLUS:return shift ? L'+' : L'=';
        case VK_OEM_COMMA:return shift ? L'<' : L',';
        case VK_OEM_PERIOD:return shift ? L'>' : L'.';
        default:return 0;
    }
}
inline wchar_t widen(wchar_t ch) {
    return ch==L' ' ? L'　' : ch>=33 && ch<=126 ? wchar_t(ch+0xfee0) : ch;
}
}
