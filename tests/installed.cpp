// Installed-service integration test. This program is a single disposable
// process. Only its own TSF thread owns the document and sees these key calls.
// No Windows input events, registry writes or changes to default language.
#include "../win/tsf/edit.hpp"
#include "../win/tsf/language_bar.hpp"
#include <cstdio>
#include <filesystem>
#include <system_error>

namespace fs = std::filesystem;
using namespace baizhi::tsf;
std::atomic<long> baizhi::tsf::locks{};

// SDK msctf.h. MinGW currently omits this particular flag.
#ifndef TF_IPPMF_FORPROCESS
#define TF_IPPMF_FORPROCESS 0x10000000
#endif
static_assert(TF_IPPMF_FORPROCESS == 0x10000000);

struct Failure {};
struct Background {};
static void require(bool ok, const char* expr, int line, HRESULT hr = E_FAIL) {
    if (ok) return;
    std::fprintf(stderr, "Line %d: %s (0x%08lX)\n", line, expr, (unsigned long)hr);
    throw Failure{};
}
#define CHECK(expr) require((expr), #expr, __LINE__)
#define OK(expr) do { const HRESULT value_ = (expr); require(value_ == S_OK, #expr, __LINE__, value_); } while (0)

struct LocalProfile {
    fs::path path;
    LocalProfile() {
        wchar_t exe[32768]{};
        const DWORD n = GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
        CHECK(n && n < ARRAYSIZE(exe));
        path = fs::path(exe).parent_path() / (L"installed-local-" + std::to_wstring(GetCurrentProcessId())
            + L"-" + std::to_wstring(GetTickCount64()));
        CHECK(fs::create_directory(path));
        CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", path.c_str()));
    }
    ~LocalProfile() {
        std::error_code ec;
        fs::remove(path / L"BaiZhi-IMC" / L"ranking-v1.bin", ec);
        fs::remove(path / L"BaiZhi-IMC" / L"habits-v1.bin", ec);
        fs::remove(path / L"BaiZhi-IMC" / L"links-v1.bin", ec);
        fs::remove(path / L"BaiZhi-IMC" / L"adaptive-v1.bin", ec);
        fs::remove(path / L"BaiZhi-IMC" / L"modes-v1.bin", ec);
        fs::remove(path / L"BaiZhi-IMC", ec);
        fs::remove(path, ec);
    }
};

struct Apartment {
    Apartment() { OK(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)); }
    ~Apartment() { CoUninitialize(); }
};

static std::wstring read_document(ITfContext* ctx, TfClientId client) {
    std::wstring result;
    OK(request(ctx, client, TF_ES_SYNC | TF_ES_READ, [&](TfEditCookie ec) -> HRESULT {
        ComPtr<ITfRange> start, end;
        OK(ctx->GetStart(ec, start.GetAddressOf()));
        OK(ctx->GetEnd(ec, end.GetAddressOf()));
        OK(start->ShiftEndToRange(ec, end.Get(), TF_ANCHOR_END));
        wchar_t text[100]{};
        ULONG count{};
        OK(start->GetText(ec, 0, text, ARRAYSIZE(text), &count));
        result.assign(text, count);
        return S_OK;
    }));
    return result;
}

static BOOL CALLBACK find_candidate(HWND wnd, LPARAM param) {
    wchar_t name[80]{};
    if (IsWindowVisible(wnd) && GetClassNameW(wnd, name, ARRAYSIZE(name)) &&
        std::wstring_view(name).starts_with(L"BaiZhi-IMC.Candidate.")) {
        *reinterpret_cast<bool*>(param) = true;
        return FALSE;
    }
    return TRUE;
}
static bool visible_candidate() {
    bool visible = false;
    EnumThreadWindows(GetCurrentThreadId(), find_candidate, reinterpret_cast<LPARAM>(&visible));
    return visible;
}

static void test(const fs::path& scratch) {
    ComPtr<ITfThreadMgrEx> manager;
    OK(CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER,
                        IID_PPV_ARGS(manager.GetAddressOf())));
    TfClientId app{};
    const HRESULT activated = manager->ActivateEx(&app, 0);
    require(SUCCEEDED(activated), "thread manager activation", __LINE__, activated);
    // Even a repeated successful activation must be balanced by Deactivate.
    struct End {
        ITfThreadMgr* manager;
        ~End() { manager->SetFocus(nullptr); manager->Deactivate(); }
    } end{manager.Get()};
    if (activated != S_OK) {
        DWORD flags{};
        OK(manager->GetActiveFlags(&flags));
        std::printf("ActivateEx returned 0x%08lx, thread flags=0x%lx, client=%lu\n",
            static_cast<unsigned long>(activated), flags, static_cast<unsigned long>(app));
        CHECK(app && (flags & TF_TMF_ACTIVATED));
    }
    ComPtr<ITfInputProcessorProfileMgr> profiles;
    OK(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                        IID_PPV_ARGS(profiles.GetAddressOf())));
    TF_INPUTPROCESSORPROFILE found{};
    OK(profiles->GetProfile(TF_PROFILETYPE_INPUTPROCESSOR, language, service_id, profile_id, nullptr, &found));
    CHECK(found.clsid == service_id && found.guidProfile == profile_id && found.langid == language);
    auto older = query<ITfInputProcessorProfiles>(profiles.Get());
    CHECK(older != nullptr);
    BSTR label{};
    OK(older->GetLanguageProfileDescription(service_id, language, profile_id, &label));
    const bool branded = label && std::wstring_view(label) == display_name;
    SysFreeString(label);
    CHECK(branded);
    LANGID current{};
    OK(older->GetCurrentLanguage(&current));
    std::printf("TSF %zu-bit: registered profile flags=0x%lx current language=%04x\n",
        sizeof(void*) * 8, found.dwFlags, current);
    ComPtr<ITfDocumentMgr> doc;
    ComPtr<ITfContext> context;
    TfEditCookie owner{};
    OK(manager->CreateDocumentMgr(doc.GetAddressOf()));
    OK(doc->CreateContext(app, 0, nullptr, context.GetAddressOf(), &owner));
    OK(doc->Push(context.Get()));
    OK(manager->SetFocus(doc.Get()));
    // TF_IPPMF_FORPROCESS is the only activation flag. Never enable a profile,
    // switch the desktop/session, change languages, or take OS foreground focus.
    OK(profiles->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, language, service_id,
                                 profile_id, nullptr, TF_IPPMF_FORPROCESS));
    auto keys = query<ITfKeystrokeMgr>(manager.Get());
    CHECK(keys != nullptr);
    auto active = [&]() {
        CLSID foreground{};
        OK(keys->GetForeground(&foreground));
        CHECK(foreground == service_id);
        ComPtr<ITfDocumentMgr> focused;
        OK(manager->GetFocus(focused.GetAddressOf()));
        CHECK(focused.Get() == doc.Get());
    };
    active();
    HMODULE moduleHandle = GetModuleHandleW(L"BaiZhi-IMC.dll");
    CHECK(moduleHandle != nullptr);
    wchar_t file[32768]{};
    const DWORD n = GetModuleFileNameW(moduleHandle, file, ARRAYSIZE(file));
    CHECK(n && n < ARRAYSIZE(file));
    fs::path expected = L"C:\\Program Files\\BaiZhi-IMC";
    if (sizeof(void*) == 4) expected /= L"x86";
    CHECK(fs::equivalent(file, expected / L"BaiZhi-IMC.dll"));

    std::puts("PASS registered profile, foreground TIP CLSID and installed DLL path");
    // Ask the real TSF language-bar manager in this disposable process for
    // the mode item. Only click after checking that it belongs to BaiZhi-IMC.
    {
        constexpr GUID mode{0x2c77a81e,0x41cc,0x4178,{0xa3,0xa7,0x5f,0x8a,0x98,0x75,0x68,0xe6}};
        auto bar = query<ITfLangBarItemMgr>(manager.Get());
        CHECK(bar != nullptr);
        ComPtr<ITfLangBarItem> item;
        OK(bar->GetItem(mode,item.GetAddressOf()));
        CHECK(item != nullptr);
        TF_LANGBARITEMINFO info{};
        OK(item->GetInfo(&info));
        CHECK(info.clsidService == service_id && info.guidItem == mode);
        CHECK(!wcscmp(info.szDescription, display_name));
        auto button = query<ITfLangBarItemButton>(item.Get());
        CHECK(button != nullptr);
        auto indicator = [&](std::wstring_view expected) {
            BSTR text{};
            OK(button->GetText(&text));
            CHECK(text && std::wstring_view(text) == expected);
            SysFreeString(text);
            HICON icon{};
            OK(button->GetIcon(&icon));
            CHECK(icon && DestroyIcon(icon));
        };
        indicator(L"中");
        OK(button->OnClick(TF_LBI_CLK_LEFT,{},nullptr));
        indicator(L"A");
        OK(button->OnClick(TF_LBI_CLK_LEFT,{},nullptr));
        indicator(L"中");
        std::puts("PASS installed TSF input mode icon and label: Chinese -> English -> Chinese");
    }
    auto press = [&](WPARAM key, bool expectedEaten = true) {
        active();
        const auto scan = MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_VSC);
        const LPARAM down = static_cast<LPARAM>((scan << 16) | 1u);
        const LPARAM up = static_cast<LPARAM>(down | 0xc0000000u);
        BOOL eat{};
        OK(keys->TestKeyDown(key, down, &eat));
        if (expectedEaten && !eat) {
            BOOL focused = FALSE;
            OK(manager->IsThreadFocus(&focused));
            if (!focused) {
                std::printf("SKIP native dispatch: TSF TestKeyDown(%u) returned S_OK, eaten=0, "
                            "thread focus=0, disabled=%d. No foreground switch attempted.\n",
                            static_cast<unsigned>(key), disabled(context.Get()));
                throw Background{};
            }
        }
        CHECK(bool(eat) == expectedEaten);
        if (!eat) return;
        OK(keys->KeyDown(key, down, &eat));
        CHECK(eat);
        OK(keys->TestKeyUp(key, up, &eat));
        CHECK(eat);
        OK(keys->KeyUp(key, up, &eat));
        CHECK(eat);
    };
    auto text = [&] { return read_document(context.Get(), app); };
    CHECK(text().empty());
    press('N');
    CHECK(text().empty() && visible_candidate());
    press('I');
    press(VK_BACK);
    CHECK(text().empty() && visible_candidate());
    press(VK_ESCAPE);
    CHECK(text().empty() && !visible_candidate());
    for (char c : std::string("SHOUDUAO")) press(c);
    CHECK(text().empty() && visible_candidate());
    press(VK_TAB, false);
    CHECK(text().empty() && !visible_candidate());
    for (char c : std::string("NIHAO")) press(c);
    CHECK(text().empty() && visible_candidate());
    press(VK_SPACE);
    CHECK(text() == L"你好");
    CHECK(!visible_candidate());
    press(VK_TAB, false);
    CHECK(text() == L"你好");
    for (char c : std::string("SHIJIE")) press(c);
    press(VK_SPACE);
    CHECK(!visible_candidate());
    CHECK(text() == L"你好世界");
    press(VK_OEM_PERIOD);
    CHECK(text() == L"你好世界。");
    CHECK(fs::is_regular_file(scratch / L"BaiZhi-IMC" / L"ranking-v1.bin"));
    OK(manager->SetFocus(nullptr));
    OK(doc->Pop(TF_POPF_ALL));
    std::puts("PASS installed DLL, native TSF keystroke manager, popup-only spelling, cancel, backspace, commit, Tab passthrough, punctuation, isolated ranking");
}

int main() try {
    LocalProfile scratch;
    Apartment apartment;
    test(scratch.path);
    return 0;
} catch (Background&) {
    return 77;
} catch (Failure&) {
    return 1;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 2;
}
