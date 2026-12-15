// Optional post-install check. Exercise the registered COM class and TSF
// document in a private desktop. The keyboard sink is invoked locally, so this
// does not claim to test desktop-wide foreground keystroke dispatch.
#define BAIZHI_TSF_EMBEDDED
#include "../win/tsf/tests/smoke.cpp"
#include <exception>
#include <thread>

namespace {
struct Desktop {
    HDESK handle{};
    ~Desktop() { if (handle) CloseDesktop(handle); }
};

std::wstring desktop_name(HDESK desktop) {
    wchar_t name[512]{};
    DWORD bytes{};
    CHECK(desktop && GetUserObjectInformationW(desktop, UOI_NAME, name, sizeof(name), &bytes));
    return name;
}

std::wstring input_name() {
    Desktop input{OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS)};
    return desktop_name(input.handle);
}

void check_isolation(const std::wstring& name) {
    CHECK(desktop_name(GetThreadDesktop(GetCurrentThreadId())) == name);
    CHECK(input_name() != name);
}

struct Scratch {
    fs::path path;
    explicit Scratch(const std::wstring& name) : path(fs::temp_directory_path() / name) {
        CHECK(fs::create_directory(path));
    }
    ~Scratch() {
        std::error_code ec;
        for (auto leaf : {L"ranking-v1.bin", L"habits-v1.bin", L"modes-v1.bin", L"links-v1.bin",
                          L"adaptive-v1.bin", L"intelligence-v1.bin", L"game-chat-v1.txt"})
            fs::remove(path / L"BaiZhi-IMC" / leaf, ec);
        fs::remove(path / L"BaiZhi-IMC", ec);
        fs::remove(path, ec);
    }
};

fs::path installed_path() {
    // Both DLLs are installed below native Program Files. Never use the
    // redirected Program Files (x86) directory when running the WOW64 test.
    wchar_t root[32768]{};
    DWORD size = sizeof(root);
    CHECK(RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion",
        L"ProgramFilesDir", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, root, &size) == ERROR_SUCCESS);
    auto path = fs::path(root) / L"BaiZhi-IMC";
    if (sizeof(void*) == 4) path /= L"x86";
    return path / L"BaiZhi-IMC.dll";
}

void verify(const std::wstring& name, const fs::path& scratch, bool bench) {
    check_isolation(name);
    HR(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
    if (bench) memory("Before loading DLL");
    ComPtr<IClassFactory> factory;
    HR(CoGetClassObject(service_id, CLSCTX_INPROC_SERVER, nullptr, IID_PPV_ARGS(factory.GetAddressOf())));
    CHECK(factory != nullptr);
    HMODULE dll = GetModuleHandleW(L"BaiZhi-IMC.dll");
    CHECK(dll);
    wchar_t file[32768]{};
    const DWORD n = GetModuleFileNameW(dll, file, ARRAYSIZE(file));
    CHECK(n && n < ARRAYSIZE(file));
    CHECK(fs::equivalent(file, installed_path()));
    // A private desktop can be denied TSF profile enumeration. Read only this
    // service's machine registration and verify the label in the current view.
    auto check_label = [](const std::wstring& key, const wchar_t* value) {
        wchar_t label[64]{};
        DWORD bytes = sizeof(label);
        CHECK(RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), value,
            RRF_RT_REG_SZ, nullptr, label, &bytes) == ERROR_SUCCESS);
        CHECK(!wcscmp(label, display_name));
    };
    wchar_t service[40]{}, profile[40]{};
    CHECK(StringFromGUID2(service_id, service, ARRAYSIZE(service)));
    CHECK(StringFromGUID2(profile_id, profile, ARRAYSIZE(profile)));
    check_label(std::wstring(L"SOFTWARE\\Classes\\CLSID\\") + service, nullptr);
    check_label(std::wstring(L"SOFTWARE\\Microsoft\\CTF\\TIP\\") + service +
        L"\\LanguageProfile\\0x00000804\\" + profile, L"Description");
    wchar_t ui[40]{};
    CHECK(StringFromGUID2(ui_category,ui,ARRAYSIZE(ui)));
    auto key=std::wstring(L"SOFTWARE\\Microsoft\\CTF\\TIP\\")+service+L"\\Category\\Item\\"+service+L"\\"+ui;
    HKEY registered{};
    CHECK(RegOpenKeyExW(HKEY_LOCAL_MACHINE,key.c_str(),0,KEY_READ,&registered)==ERROR_SUCCESS);
    RegCloseKey(registered);
    std::printf("PASS %zu-bit COM activation by CLSID and installed BaiZhi-IMC.dll path\n", sizeof(void*)*8);
    check_isolation(name);
    exercise(factory.Get(), bench);
    game_chat_test(factory.Get(),Client::uiOnly,bench);
    game_chat_test(factory.Get(),Client::added);
    game_chat_test(factory.Get(),Client::ordinary);
    check_isolation(name);
    CHECK(fs::is_regular_file(scratch / L"BaiZhi-IMC" / L"ranking-v1.bin"));
    CHECK(fs::is_regular_file(scratch / L"BaiZhi-IMC" / L"modes-v1.bin"));
    std::puts("PASS private TSF document, composition, Tab, punctuation, selection, Shift, full-width, emoji");
}
} // namespace

int main(int argc, char** argv) try {
    const bool bench = argc==2 && std::string_view(argv[1])=="--bench";
    CHECK(argc==1 || bench);
    GUID id{};
    HR(CoCreateGuid(&id));
    wchar_t guid[42]{};
    CHECK(StringFromGUID2(id, guid, ARRAYSIZE(guid)));
    const std::wstring name = L"BaiZhi-IMC-Test-" + std::wstring(guid);
    Scratch scratch(name);
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", scratch.path.c_str()));
    const auto original = input_name();
    const HWND before = GetForegroundWindow();
    Desktop desktop;
    std::exception_ptr failure;
    // Use a fresh worker before it creates any windows or initializes COM.
    // The handle cannot switch desktops. No user input queue is attached.
    std::thread worker([&] {
        try {
            constexpr DWORD rights = DESKTOP_READOBJECTS | DESKTOP_CREATEWINDOW | DESKTOP_WRITEOBJECTS;
            static_assert((rights & DESKTOP_SWITCHDESKTOP) == 0);
            desktop.handle = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, rights, nullptr);
            CHECK(desktop.handle && SetThreadDesktop(desktop.handle));
            verify(name, scratch.path, bench);
        } catch (...) {
            failure = std::current_exception();
        }
    });
    worker.join();
    CHECK(input_name() == original);
    std::printf("Input desktop unchanged. Original foreground unchanged: %d\n", int(GetForegroundWindow() == before));
    if (failure) std::rethrow_exception(failure);
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "Isolated COM check failed: %s\n", e.what());
    return 1;
}
