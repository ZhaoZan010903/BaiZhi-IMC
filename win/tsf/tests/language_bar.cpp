// Link the production language_bar.cpp and tip.res. The process-local TSF
// manager activates no installed TIP, opens no editor and sends no key events.
#include "../language_bar.hpp"
#include <olectl.h>

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace baizhi::tsf {
HINSTANCE module = GetModuleHandleW(nullptr);
std::atomic<long> locks{};
} // namespace baizhi::tsf

namespace {
using namespace baizhi::tsf;
constexpr GUID mode{0x2c77a81e, 0x41cc, 0x4178, {0xa3, 0xa7, 0x5f, 0x8a, 0x98, 0x75, 0x68, 0xe6}};
#define CHECK(test) do { if (!(test)) { \
    std::fprintf(stderr, "FAIL language bar line %d: %s\n", __LINE__, #test); std::exit(1); \
} } while (0)

struct Host final : ITfThreadMgr, ITfLangBarItemMgr, ITfLangBarItemSink {
    ULONG refs = 1;
    ComPtr<ITfLangBarItem> item;
    DWORD flags = 0;
    unsigned updates = 0, removed = 0;
    bool refuse = false, fail_remove = false;
    LanguageBar* stop_on_add = nullptr;
    LanguageBar* stop_on_update = nullptr;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown || iid == __uuidof(ITfThreadMgr)) *out = static_cast<ITfThreadMgr*>(this);
        else if (iid == __uuidof(ITfLangBarItemMgr)) *out = static_cast<ITfLangBarItemMgr*>(this);
        else if (iid == __uuidof(ITfLangBarItemSink)) *out = static_cast<ITfLangBarItemSink*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { CHECK(refs > 1); return --refs; }
    HRESULT STDMETHODCALLTYPE AddItem(ITfLangBarItem* next) override {
        CHECK(next && !item);
        if (refuse) return E_FAIL;
        item = next;
        if (stop_on_add) stop_on_add->detach();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE RemoveItem(ITfLangBarItem* previous) override {
        CHECK(item.Get() == previous);
        auto button = query<ITfLangBarItemButton>(previous);
        CHECK(button && button->OnClick(TF_LBI_CLK_LEFT, {}, nullptr) == S_FALSE);
        ++removed;
        if (fail_remove) return E_FAIL;
        item.Reset();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnUpdate(DWORD f) override {
        flags = f;
        ++updates;
        if (stop_on_update) stop_on_update->detach();
        return S_OK;
    }

#define STUB(method, ...) HRESULT STDMETHODCALLTYPE method(__VA_ARGS__) override { return E_NOTIMPL; }
    STUB(Activate, TfClientId*)
    STUB(Deactivate)
    STUB(CreateDocumentMgr, ITfDocumentMgr**)
    STUB(EnumDocumentMgrs, IEnumTfDocumentMgrs**)
    STUB(GetFocus, ITfDocumentMgr**)
    STUB(SetFocus, ITfDocumentMgr*)
    STUB(AssociateFocus, HWND, ITfDocumentMgr*, ITfDocumentMgr**)
    STUB(IsThreadFocus, BOOL*)
    STUB(GetFunctionProvider, REFCLSID, ITfFunctionProvider**)
    STUB(EnumFunctionProviders, IEnumTfFunctionProviders**)
    STUB(GetGlobalCompartment, ITfCompartmentMgr**)
    STUB(EnumItems, IEnumTfLangBarItems**)
    STUB(GetItem, REFGUID, ITfLangBarItem**)
    STUB(AdviseItemSink, ITfLangBarItemSink*, DWORD*, REFGUID)
    STUB(UnadviseItemSink, DWORD)
    STUB(GetItemFloatingRect, DWORD, REFGUID, RECT*)
    STUB(GetItemsStatus, ULONG, const GUID*, DWORD*)
    STUB(GetItemNum, ULONG*)
    STUB(GetItems, ULONG, ITfLangBarItem**, TF_LANGBARITEMINFO*, DWORD*, ULONG*)
    STUB(AdviseItemsSink, ULONG, ITfLangBarItemSink**, const GUID*, DWORD*)
    STUB(UnadviseItemsSink, ULONG, DWORD*)
#undef STUB
};

std::vector<BYTE> pixels(HICON icon) {
    ICONINFO info{};
    CHECK(GetIconInfo(icon, &info) && info.hbmColor);
    BITMAP bmp{};
    CHECK(GetObjectW(info.hbmColor, sizeof(bmp), &bmp));
    CHECK(bmp.bmWidth == GetSystemMetrics(SM_CXSMICON) && bmp.bmHeight == GetSystemMetrics(SM_CYSMICON));
    const LONG size = bmp.bmHeight * bmp.bmWidthBytes;
    std::vector<BYTE> bytes(size);
    CHECK(GetBitmapBits(info.hbmColor, size, bytes.data()) == size);
    DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    CHECK(DestroyIcon(icon));
    return bytes;
}

std::vector<BYTE> verify_mode(ITfLangBarItemButton* button, bool chinese) {
    BSTR text = nullptr, tooltip = nullptr;
    CHECK(button->GetText(&text) == S_OK && !wcscmp(text, chinese ? L"中" : L"A"));
    CHECK(button->GetTooltipString(&tooltip) == S_OK && wcsstr(tooltip, chinese ? L"中文" : L"英文"));
    CHECK(wcsstr(tooltip, display_name));
    SysFreeString(text);
    SysFreeString(tooltip);
    HICON a{}, b{};
    CHECK(button->GetIcon(&a) == S_OK && a);
    CHECK(button->GetIcon(&b) == S_OK && b && a != b);
    auto expected = static_cast<HICON>(LoadImageW(module, MAKEINTRESOURCEW(chinese ? 102 : 103),
        IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    const auto image = pixels(a);
    CHECK(pixels(b) == image && pixels(expected) == image);
    return image;
}

void clicked(void* context, int command) { *static_cast<int*>(context) = command; }

void check_thread_manager() {
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    {
        ComPtr<ITfThreadMgrEx> thread;
        CHECK(SUCCEEDED(CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(thread.GetAddressOf()))));
        TfClientId client{};
        CHECK(SUCCEEDED(thread->ActivateEx(&client, TF_TMAE_NOACTIVATETIP)));
        auto items = query<ITfLangBarItemMgr>(thread.Get());
        CHECK(items);
        LanguageBar bar;
        int command{};
        CHECK(bar.attach(thread.Get(), clicked, &command));
        ComPtr<ITfLangBarItem> item;
        CHECK(items->GetItem(mode, item.GetAddressOf()) == S_OK && item);
        auto button = query<ITfLangBarItemButton>(item.Get());
        CHECK(button);
        const auto chinese = verify_mode(button.Get(), true);
        CHECK(button->OnClick(TF_LBI_CLK_LEFT, {}, nullptr) == S_OK && command == -3);
        bar.update(false);
        CHECK(verify_mode(button.Get(), false) != chinese);
        bar.detach();
        item.Reset();
        CHECK(items->GetItem(mode, item.GetAddressOf()) != S_OK && !item);
        CHECK(button->OnClick(TF_LBI_CLK_RIGHT, {}, nullptr) == S_FALSE && command == -3);
        button.Reset();
        CHECK(SUCCEEDED(thread->Deactivate()));
    }
    CoUninitialize();
    CHECK(!locks);
}
} // namespace

int main() {
    Host host;
    int command = 0;
    {
        LanguageBar bar;
        bar.update(false);
        CHECK(!bar.attach(nullptr, clicked, &command));
        host.refuse = true;
        CHECK(!bar.attach(&host, clicked, &command) && !locks && !host.removed);
        host.refuse = false;
        CHECK(bar.attach(&host, clicked, &command) && locks == 1);
        auto button = query<ITfLangBarItemButton>(host.item.Get());
        auto source = query<ITfSource>(host.item.Get());
        CHECK(button && source);
        CHECK(query<IUnknown>(source.Get()).Get() == query<IUnknown>(button.Get()).Get());
        TF_LANGBARITEMINFO info{};
        CHECK(button->GetInfo(&info) == S_OK && info.clsidService == service_id && info.guidItem == mode);
        CHECK(!wcscmp(info.szDescription, display_name));
        CHECK(info.dwStyle == (TF_LBI_STYLE_BTN_BUTTON | TF_LBI_STYLE_SHOWNINTRAY));
        CHECK(button->GetIcon(nullptr) == E_POINTER);
        const auto english = verify_mode(button.Get(), false);

        DWORD cookie{}, other{}, status{};
        auto* sink = static_cast<ITfLangBarItemSink*>(&host);
        const IID iid = __uuidof(ITfLangBarItemSink);
        CHECK(FAILED(source->AdviseSink(IID_IUnknown, sink, &other)));
        CHECK(source->AdviseSink(iid, sink, &cookie) == S_OK && cookie != TF_INVALID_COOKIE);
        CHECK(source->AdviseSink(iid, sink, &other) == CONNECT_E_ADVISELIMIT);
        bar.update(false);
        CHECK(host.updates == 0);
        bar.update(true);
        CHECK(host.updates == 1 && host.flags == TF_LBI_BTNALL);
        CHECK(verify_mode(button.Get(), true) != english);
        CHECK(button->OnClick(TF_LBI_CLK_LEFT, {}, nullptr) == S_OK && command == -3);
        CHECK(button->OnClick(TF_LBI_CLK_RIGHT, {}, nullptr) == S_OK && command == -12);
        CHECK(button->Show(FALSE) == S_OK && host.updates == 2 && host.flags == TF_LBI_STATUS);
        CHECK(button->GetStatus(&status) == S_OK && status == TF_LBI_STATUS_HIDDEN);
        CHECK(button->Show(TRUE) == S_OK && host.updates == 3);
        CHECK(source->UnadviseSink(cookie) == S_OK);
        bar.update(false);
        CHECK(host.updates == 3);
        CHECK(source->AdviseSink(iid, sink, &other) == S_OK && other != cookie);
        CHECK(source->UnadviseSink(cookie) == CONNECT_E_NOCONNECTION);
        host.fail_remove = true;
        bar.detach();
        bar.detach();
        CHECK(host.removed == 1 && locks == 1 && host.refs == 1);
        CHECK(button->GetStatus(&status) == S_OK && status == TF_LBI_STATUS_DISABLED);
        CHECK(button->OnClick(TF_LBI_CLK_LEFT, {}, nullptr) == S_FALSE && command == -12);
        CHECK(FAILED(source->AdviseSink(iid, sink, &cookie)));
        host.item.Reset();
        host.fail_remove = false;
    }
    CHECK(!locks);
    {
        LanguageBar bar;
        host.stop_on_add = &bar;
        CHECK(!bar.attach(&host, clicked, &command) && !host.item && !locks);
        host.stop_on_add = nullptr;
        CHECK(bar.attach(&host, clicked, &command));
        DWORD cookie{};
        CHECK(query<ITfSource>(host.item.Get())->AdviseSink(__uuidof(ITfLangBarItemSink),
            static_cast<ITfLangBarItemSink*>(&host), &cookie) == S_OK);
        host.stop_on_update = &bar;
        bar.update(false);
        CHECK(!host.item && !locks && host.refs == 1);
        host.stop_on_update = nullptr;
        CHECK(bar.attach(&host, clicked, &command));
    }
    CHECK(!host.item && !locks && host.refs == 1 && host.removed == 4);
    std::printf("PASS %zu-bit language bar: icons, text, clicks, sink updates, reentry, unload\n",
        sizeof(void*) * 8);
    check_thread_manager();
    std::puts("PASS real TSF thread manager: add, query GUID_LBI_INPUTMODE, switch, remove");
}
