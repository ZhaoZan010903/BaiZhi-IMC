#include "language_bar.hpp"

#include <olectl.h>
#include <utility>

namespace baizhi::tsf {
namespace {
// GUID_LBI_INPUTMODE from ctffunc.h is missing from MinGW's libuuid.
constexpr GUID input_mode{0x2c77a81e, 0x41cc, 0x4178,
    {0xa3, 0xa7, 0x5f, 0x8a, 0x98, 0x75, 0x68, 0xe6}};

HRESULT copy_string(BSTR* out, const wchar_t* text) noexcept {
    if (!out) return E_POINTER;
    *out = SysAllocString(text);
    return *out ? S_OK : E_OUTOFMEMORY;
}
} // namespace

// TSF can keep this object after Deactivate. It owns no reference to Service;
// disconnect the callback before RemoveItem and keep the DLL pinned via Object.
class LanguageBar::Button final : public ITfLangBarItemButton, public ITfSource, private Object {
    ComPtr<ITfLangBarItemSink> sink_;
    DWORD cookie_ = 0;
    bool chinese_, hidden_ = false;
    void (*callback_)(void*, int);
    void* context_;

    void notify(DWORD flags) noexcept {
        if (!sink_) return;
        // OnUpdate may synchronously unadvise the sink or deactivate the TIP.
        ComPtr<ITfLangBarItem> keep_alive(this);
        auto sink = sink_;
        sink->OnUpdate(flags);
    }

public:
    Button(bool chinese, void (*callback)(void*, int), void* context) noexcept
        : chinese_(chinese), callback_(callback), context_(context) {}

    void update(bool chinese) noexcept {
        if (chinese_ == chinese) return;
        chinese_ = chinese;
        notify(TF_LBI_BTNALL);
    }
    void disconnect() noexcept {
        callback_ = nullptr;
        context_ = nullptr;
    }
    void release_sink() noexcept { sink_.Reset(); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown || iid == __uuidof(ITfLangBarItem) || iid == __uuidof(ITfLangBarItemButton))
            *out = static_cast<ITfLangBarItemButton*>(this);
        else if (iid == __uuidof(ITfSource))
            *out = static_cast<ITfSource*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return retain(); }
    ULONG STDMETHODCALLTYPE Release() override { return release(this); }

    HRESULT STDMETHODCALLTYPE GetInfo(TF_LANGBARITEMINFO* info) override {
        if (!info) return E_POINTER;
        // SHOWNINTRAY (not SHOWNINTRAYONLY) also permits the desktop language bar.
        *info = {service_id, input_mode, TF_LBI_STYLE_BTN_BUTTON | TF_LBI_STYLE_SHOWNINTRAY,
            0, L"白纸输入法"};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStatus(DWORD* status) override {
        if (!status) return E_POINTER;
        *status = (hidden_ ? TF_LBI_STATUS_HIDDEN : 0) | (callback_ ? 0 : TF_LBI_STATUS_DISABLED);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Show(BOOL show) override {
        if (hidden_ != !show) {
            hidden_ = !show;
            notify(TF_LBI_STATUS);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTooltipString(BSTR* text) override {
        return copy_string(text, chinese_ ? L"白纸输入法 · 中文输入（Shift 切换，右键显隐悬浮栏）"
            : L"白纸输入法 · 英文输入（Shift 切换，右键显隐悬浮栏）");
    }
    HRESULT STDMETHODCALLTYPE GetText(BSTR* text) override {
        return copy_string(text, chinese_ ? L"中" : L"A");
    }
    HRESULT STDMETHODCALLTYPE GetIcon(HICON* out) override {
        if (!out) return E_POINTER;
        // The caller owns each returned icon. Never return an LR_SHARED handle.
        *out = static_cast<HICON>(LoadImageW(module, MAKEINTRESOURCEW(chinese_ ? 102 : 103),
            IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
        return *out ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE OnClick(TfLBIClick click, POINT, const RECT*) override try {
        if (hidden_ || !callback_) return S_FALSE;
        if (click != TF_LBI_CLK_LEFT && click != TF_LBI_CLK_RIGHT) return E_INVALIDARG;
        ComPtr<ITfLangBarItem> keep_alive(this);
        callback_(context_, click == TF_LBI_CLK_LEFT ? -3 : -12);
        return S_OK;
    } catch (...) {
        return E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE InitMenu(ITfMenu*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE OnMenuSelect(UINT) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE AdviseSink(REFIID iid, IUnknown* source, DWORD* cookie) override {
        if (!cookie) return E_POINTER;
        *cookie = TF_INVALID_COOKIE;
        if (!source) return E_INVALIDARG;
        if (iid != __uuidof(ITfLangBarItemSink)) return CONNECT_E_CANNOTCONNECT;
        if (!callback_) return CONNECT_E_NOCONNECTION;
        if (sink_) return CONNECT_E_ADVISELIMIT;
        auto sink = query<ITfLangBarItemSink>(source);
        if (!sink) return CONNECT_E_CANNOTCONNECT;
        if (!callback_) return CONNECT_E_NOCONNECTION;
        if (sink_) return CONNECT_E_ADVISELIMIT;
        sink_ = std::move(sink);
        if (++cookie_ == TF_INVALID_COOKIE) cookie_ = 1;
        *cookie = cookie_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE UnadviseSink(DWORD cookie) override {
        if (!sink_ || cookie != cookie_) return CONNECT_E_NOCONNECTION;
        sink_.Reset();
        return S_OK;
    }
};

LanguageBar::LanguageBar() noexcept = default;
LanguageBar::~LanguageBar() { detach(); }

bool LanguageBar::attach(ITfThreadMgr* thread, void (*callback)(void*, int), void* context) noexcept {
    detach();
    if (!callback) return false;
    auto manager = query<ITfLangBarItemMgr>(thread);
    if (!manager) return false;
    ComPtr<Button> button;
    button.Attach(new (std::nothrow) Button(chinese_, callback, context));
    if (!button) return false;
    button_ = button;
    const HRESULT hr = manager->AddItem(button.Get());
    if (button_.Get() != button.Get()) {
        // The host deactivated or replaced the TIP from inside AddItem.
        if (hr == S_OK) manager->RemoveItem(button.Get());
        return false;
    }
    if (hr != S_OK) {
        detach();
        return false;
    }
    manager_ = std::move(manager);
    return true;
}

void LanguageBar::update(bool chinese) noexcept {
    chinese_ = chinese;
    if (button_) button_->update(chinese);
}

void LanguageBar::detach() noexcept {
    auto button = std::move(button_);
    auto manager = std::move(manager_);
    if (!button) return;
    button->disconnect();
    if (manager) manager->RemoveItem(button.Get());
    // Some hosts retain a stale button or fail to unadvise on removal.
    button->release_sink();
}
} // namespace baizhi::tsf
