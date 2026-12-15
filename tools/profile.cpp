// Inspect the exact TSF/COM installation without switching the active keyboard.
// --enable adds just this profile for the current user, with no default flag.
#include "../win/tsf/module.hpp"
#include <cstdio>
#include <cwchar>

using namespace baizhi::tsf;
int run(bool add) {
    ComPtr<ITfTextInputProcessor> tip;
    HRESULT hr = CoCreateInstance(service_id, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(tip.GetAddressOf()));
    if (FAILED(hr)) { std::printf("COM activation failed: %08lx\n",hr); return 1; }
    ComPtr<ITfInputProcessorProfiles> profiles;
    hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(profiles.GetAddressOf()));
    if (FAILED(hr)) { std::printf("TSF error: %08lx\n",hr); return 2; }
    BSTR label{};
    hr = profiles->GetLanguageProfileDescription(service_id, language, profile_id, &label);
    const bool branded = SUCCEEDED(hr) && label && !std::wcscmp(label, display_name);
    SysFreeString(label);
    if (!branded) { std::puts("Unexpected TSF profile description"); return 8; }
    if (add) {
        HMODULE mod = LoadLibraryExW(L"input.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!mod) return 3;
        using Install = BOOL (WINAPI*)(LPCWSTR,DWORD);
        auto install = reinterpret_cast<Install>(GetProcAddress(mod,"InstallLayoutOrTip"));
        wchar_t clsid[40]{}, profile[40]{}, id[96]{};
        StringFromGUID2(service_id,clsid,40);
        StringFromGUID2(profile_id,profile,40);
        std::swprintf(id,96,L"0x%04X:%ls%ls",static_cast<unsigned>(language),clsid,profile);
        bool ok = install && install(id,0);
        BOOL active{};
        if (ok) ok = SUCCEEDED(profiles->IsEnabledLanguageProfile(service_id, language, profile_id, &active))
            && active;
        // Remove just the obsolete per-user keyboard entry after a successful
        // migration. Never set ILOT_DEFPROFILE or replace other layouts.
        if(ok) {
            const wchar_t legacy[]=L"0x0804:{B6347F88-3C77-4E61-B56D-15A3BC14B311}{AF69CA18-9991-4B62-B511-72AA0EC88E2E}";
            install(legacy,1);
        }
        FreeLibrary(mod);
        if (!ok) { std::puts("Windows did not accept the layout"); return 4; }
    }
    BOOL enabled{};
    hr = profiles->IsEnabledLanguageProfile(service_id, language, profile_id, &enabled);
    if (FAILED(hr)) { std::printf("Profile query failed: %08lx\n",hr); return 5; }
    std::printf("Registered COM service (%zu-bit), enabled for current user: %s\n",
                sizeof(void*)*8, enabled ? "yes" : "no");
    return enabled ? 0 : 6;
}
int wmain(int argc,wchar_t** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 7;
    auto result=run(argc==2 && !std::wcscmp(argv[1],L"--enable"));
    CoUninitialize();
    return result;
}
