#include "ui_api.hpp"

namespace baizhi::tsf {
HINSTANCE module = nullptr;
std::atomic<long> locks{};

std::wstring module_path() {
    std::wstring path(MAX_PATH, L'\0');
    while (path.size() < 65536) {
        const auto n = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
        if (!n) break;
        if (n < path.size()) {
            path.resize(n);
            return path;
        }
        path.resize(path.size() * 2);
    }
    return {};
}

class Factory final : public IClassFactory, private Object {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IClassFactory) return E_NOINTERFACE;
        *out = static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return retain(); }
    ULONG STDMETHODCALLTYPE Release() override { return release(this); }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        return make_service(iid, out);
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        locks += lock ? 1 : -1;
        return S_OK;
    }
};

namespace {
// GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT is absent from MinGW's libuuid.
// The same in-process TIP uses TSF ranges in modern and classic hosts.
constexpr GUID immersive{0x13a016df, 0x560b, 0x46cd,
    {0x94, 0x7a, 0x4c, 0x3a, 0xf1, 0xe0, 0xe3, 0x5d}};
// GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT lets Explorer request GUID_LBI_INPUTMODE.
constexpr GUID tray{0x25504fb4, 0x7bab, 0x4bc1,
    {0x9c, 0x69, 0xcf, 0x81, 0x89, 0x0f, 0x0e, 0xf5}};

// Use the bitness of the running regsvr32. Windows keeps distinct InprocServer32
// keys for the two architectures, but both use the same TSF profile identifiers.
std::wstring guid_text(REFGUID guid) {
    wchar_t id[40]{};
    StringFromGUID2(guid, id, ARRAYSIZE(id));
    return id;
}

bool absent(const std::wstring& key) {
    HKEY h{};
    const auto err = RegOpenKeyExW(HKEY_LOCAL_MACHINE, key.c_str(), 0, KEY_READ, &h);
    if (err == ERROR_SUCCESS) RegCloseKey(h);
    return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND;
}

LSTATUS set_string(HKEY key, const wchar_t* subkey, const wchar_t* value, const wchar_t* data) {
    return RegSetKeyValueW(key, subkey, value, REG_SZ, data,
        static_cast<DWORD>((wcslen(data) + 1) * sizeof(wchar_t)));
}

HRESULT register_class(const std::wstring& key, const std::wstring& path, bool& created) {
    HKEY h{};
    DWORD disposition{};
    auto err = RegCreateKeyExW(HKEY_LOCAL_MACHINE, key.c_str(), 0, nullptr, 0,
        KEY_WRITE, nullptr, &h, &disposition);
    if (err != ERROR_SUCCESS) return HRESULT_FROM_WIN32(err);
    created = disposition == REG_CREATED_NEW_KEY;
    err = set_string(h, nullptr, nullptr, display_name);
    if (err == ERROR_SUCCESS) err = set_string(h, L"InprocServer32", L"ThreadingModel", L"Apartment");
    if (err == ERROR_SUCCESS) err = set_string(h, L"InprocServer32", nullptr, path.c_str());
    RegCloseKey(h);
    return HRESULT_FROM_WIN32(err);
}

HRESULT remove_class(const std::wstring& key) {
    const auto err = RegDeleteTreeW(HKEY_LOCAL_MACHINE, key.c_str());
    return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(err);
}

struct Apartment {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

enum class Scope { all, addedSince03, uiOnly };
HRESULT registration(bool install, Scope scope=Scope::all) noexcept try {
    Apartment apartment;
    if (FAILED(apartment.hr) && apartment.hr != RPC_E_CHANGED_MODE) return apartment.hr;

    const auto key = L"Software\\Classes\\CLSID\\" + guid_text(service_id);
    ComPtr<ITfInputProcessorProfileMgr> profiles;
    ComPtr<ITfCategoryMgr> categories;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(profiles.GetAddressOf()));
    if (FAILED(hr)) return hr;
    hr = CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(categories.GetAddressOf()));
    if (FAILED(hr)) return hr;

    // Updating an existing service must not recreate the user's keyboard profile.
    if (install && scope!=Scope::all) {
        if (scope==Scope::addedSince03) {
            hr = categories->RegisterCategory(service_id, tray, service_id);
            if (FAILED(hr)) return hr;
        }
        return categories->RegisterCategory(service_id, ui_category, service_id);
    }
    if (!install) {
        // Unregistration can be retried after an interrupted installation. Some
        // versions of TSF return E_FAIL for previously removed registrations.
        const auto tip = L"Software\\Microsoft\\CTF\\TIP\\" + guid_text(service_id);
        const auto profile = tip + L"\\LanguageProfile\\0x00000804\\" + guid_text(profile_id);
        const auto category_key = tip + L"\\Category\\Item\\" + guid_text(service_id) + L"\\";
        const auto ui = categories->UnregisterCategory(service_id, ui_category, service_id);
        if (FAILED(ui) && !absent(category_key + guid_text(ui_category))) return ui;
        if (scope==Scope::uiOnly) return S_OK;
        const auto status = categories->UnregisterCategory(service_id, tray, service_id);
        if (FAILED(status) && !absent(category_key + guid_text(tray))) return status;
        if (scope==Scope::addedSince03) return S_OK;
        hr = profiles->UnregisterProfile(service_id, language, profile_id, 0);
        const auto modern = categories->UnregisterCategory(service_id, immersive, service_id);
        const auto category = categories->UnregisterCategory(service_id, GUID_TFCAT_TIP_KEYBOARD, service_id);
        if (FAILED(hr) && !absent(profile)) return hr;
        if (FAILED(modern) && !absent(category_key + guid_text(immersive))) return modern;
        if (FAILED(category) && !absent(category_key + guid_text(GUID_TFCAT_TIP_KEYBOARD))) return category;
        return remove_class(key);
    }

    const auto path = module_path();
    if (path.empty()) return HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
    bool created = false;
    hr = register_class(key, path, created);
    if (SUCCEEDED(hr)) {
        hr = categories->RegisterCategory(service_id, GUID_TFCAT_TIP_KEYBOARD, service_id);
        if (SUCCEEDED(hr)) hr = categories->RegisterCategory(service_id, immersive, service_id);
        if (SUCCEEDED(hr)) hr = categories->RegisterCategory(service_id, tray, service_id);
        if (SUCCEEDED(hr)) hr = categories->RegisterCategory(service_id, ui_category, service_id);
        if (SUCCEEDED(hr)) {
            hr = profiles->RegisterProfile(service_id, language, profile_id,
                display_name, ARRAYSIZE(display_name) - 1, path.c_str(), static_cast<ULONG>(path.size()),
                0, nullptr, 0, TRUE, 0);
        }
        if (FAILED(hr) && created) {
            categories->UnregisterCategory(service_id, ui_category, service_id);
            categories->UnregisterCategory(service_id, tray, service_id);
            categories->UnregisterCategory(service_id, immersive, service_id);
            categories->UnregisterCategory(service_id, GUID_TFCAT_TIP_KEYBOARD, service_id);
        }
    }
    if (FAILED(hr) && created) remove_class(key);
    return hr;
} catch (...) {
    return E_OUTOFMEMORY;
}
} // namespace
} // namespace baizhi::tsf

extern "C" BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) baizhi::tsf::module = instance;
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (clsid != baizhi::tsf::service_id) return CLASS_E_CLASSNOTAVAILABLE;
    auto* factory = new (std::nothrow) baizhi::tsf::Factory;
    if (!factory) return E_OUTOFMEMORY;
    const HRESULT hr = factory->QueryInterface(iid, out);
    factory->Release();
    return hr;
}

STDAPI DllCanUnloadNow() { return baizhi::tsf::locks.load() == 0 ? S_OK : S_FALSE; }
STDAPI DllRegisterServer() { return baizhi::tsf::registration(true); }
STDAPI DllUnregisterServer() { return baizhi::tsf::registration(false); }

// /n /i:ui changes only UIElement support. A rollback from 0.3.x also
// removes the new tray capability, preserving the old keyboard registration.
extern "C" HRESULT WINAPI DllInstall(BOOL install, LPCWSTR command) {
    using namespace baizhi::tsf;
    if (command && !_wcsicmp(command, L"ui")) return registration(!!install, Scope::uiOnly);
    if (command && !_wcsicmp(command, L"tray")) return registration(!!install, Scope::addedSince03);
    return E_INVALIDARG;
}
