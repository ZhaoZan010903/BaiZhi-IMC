#pragma once

#include <windows.h>
#include <msctf.h>
#include <wrl/client.h>

#include <atomic>
#include <new>
#include <string>

namespace baizhi::tsf {
using Microsoft::WRL::ComPtr;

inline constexpr CLSID service_id{0x9da19392, 0xef8a, 0x4c09,
    {0xaa, 0xbb, 0xf9, 0xa3, 0xeb, 0xcf, 0x55, 0xda}};
inline constexpr GUID profile_id{0x4d5a329f, 0x0b9b, 0x4da7,
    {0x8b, 0xaf, 0xf5, 0x87, 0xc3, 0x2e, 0xa3, 0x6a}};
inline constexpr LANGID language = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
inline constexpr wchar_t display_name[] = L"白纸输入法";

extern HINSTANCE module;
extern std::atomic<long> locks;
std::wstring module_path();
HRESULT make_service(REFIID iid, void** out) noexcept;

// Every pending session, factory and service keeps this in-process server alive.
class Object {
    std::atomic<ULONG> refs_{1};
protected:
    Object() { ++locks; }
    ~Object() { --locks; }
    ULONG retain() noexcept { return ++refs_; }
    template<class T> ULONG release(T* self) noexcept {
        const ULONG n = --refs_;
        if (!n) delete self;
        return n;
    }
};

template<class T> ComPtr<T> query(IUnknown* source) noexcept {
    ComPtr<T> result;
    if (source) source->QueryInterface(IID_PPV_ARGS(result.GetAddressOf()));
    return result;
}
} // namespace baizhi::tsf
