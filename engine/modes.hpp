#pragma once
#include "habits.hpp"

namespace baizhi {
inline std::string scopedCode(unsigned scheme, std::string_view raw) {
    std::string code;
    if (scheme) code+=char('0'+scheme);
    code+=raw;
    return code;
}
struct Modes {
    enum : unsigned {
        EnglishMarks=1, ChineseMarks=2, Wide=4, HideBar=8, Inline=16,
        Scheme=3u<<5, NoCorrection=1u<<7, NoFuzzy=1u<<8, NoLearning=1u<<9,
        NoContext=1u<<10, NoQuick=1u<<11, NoEmoji=1u<<12,
        StartEnglish=1u<<13, Traditional=1u<<14, NoShift=1u<<15,
        NoLongSentences=1u<<16, NoTrends=1u<<17,
        NoAdaptive=1u<<18, NoNeural=1u<<19, NoShortcuts=1u<<20,
        NoDialogue=1u<<21, NoNames=1u<<22, NoEnglish=1u<<23,
        Cautious=1u<<24, Eager=1u<<25, Placement=Cautious|Eager,
        Continuous=1u<<26, AutoSpace=1u<<27, NoTypos=1u<<28,
        NoGameChat=1u<<29, NoTopics=1u<<30, Known=(1u<<31)-1
    };
    static constexpr unsigned protection=NoContext|NoLearning|NoAdaptive|NoNeural|
        NoTopics|NoDialogue|NoNames|NoShortcuts;
    struct Storage { LONG flags; LONG recent[15]; } local{};
    Storage* data=&local;
    // On desktop a settings panel owns the shared flags. Android sends the
    // current editor's flags to each session, even without a usable mapping.
    // Recent Emoji can still use the shared part of Storage.
    LONG* flagWord=&local.flags;
    Mapping mapping;
    bool chinese=true;
    void open(const std::wstring& profile) {
        local={};
        data=profileMap<Storage>(mapping,profile,L"modes-v1.bin",L".modes");
        if(!data) data=&local;
        flagWord=&data->flags;
    }
    void setEditorFlags(unsigned value) {
        flagWord=&local.flags;
        InterlockedExchange(flagWord,LONG(value&Known));
    }
    unsigned flags() const {return sharedRead(*flagWord);}
    unsigned scheme() const {return (flags()&Scheme)>>5;}
    // A settings panel can switch a feature off and back on while another
    // editor is asleep. Signal the transition, not just its final value.
    bool flip(unsigned mask) {
        auto before=unsigned(InterlockedXor(flagWord,LONG(mask)));
        return (mask & protection & ~before)!=0;
    }
    void set(unsigned mask, unsigned value) {
        for (;;) {
            const LONG before=LONG(flags());
            const LONG after=LONG((before&~mask)|(value&mask));
            if (InterlockedCompareExchange(flagWord,after,before)==before) return;
        }
    }
    bool wide() const {return (flags()&4)!=0;}
    bool statusBarVisible() const {return !(flags()&8);}
    bool inlineMode() const {return (flags()&16)!=0;}
    void toggleInline() {InterlockedXor(flagWord,16);}
    void toggleStatusBar() {InterlockedXor(flagWord,8);}
    bool cnPunct() const {return chinese ? !(flags()&1) : bool(flags()&2);}
    void marks() {InterlockedXor(flagWord,chinese ? 1 : 2);}
    void width() {InterlockedXor(flagWord,4);}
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
