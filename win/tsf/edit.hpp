#pragma once

#include "module.hpp"
#include "../game_chat.hpp"

#include <inputscope.h>
#include <utility>

namespace baizhi::tsf {

template<class F> class Edit final : public ITfEditSession, private Object {
    F task_;
public:
    explicit Edit(F task) : task_(std::move(task)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != __uuidof(ITfEditSession)) return E_NOINTERFACE;
        *out = static_cast<ITfEditSession*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return retain(); }
    ULONG STDMETHODCALLTYPE Release() override { return release(this); }
    HRESULT STDMETHODCALLTYPE DoEditSession(TfEditCookie cookie) override try {
        return task_(cookie);
    } catch (...) {
        return E_FAIL; // Never throw through a host application's COM stack.
    }
};

template<class F>
HRESULT request(ITfContext* ctx, TfClientId id, DWORD flags, F task) {
    auto* edit = new (std::nothrow) Edit<F>(std::move(task));
    if (!edit) return E_OUTOFMEMORY;
    HRESULT result = E_FAIL;
    const HRESULT hr = ctx->RequestEditSession(id, edit, flags, &result);
    edit->Release();
    return FAILED(hr) ? hr : result;
}

inline ComPtr<ITfRange> selection(ITfContext* ctx, TfEditCookie cookie) {
    TF_SELECTION sel{};
    ULONG count = 0;
    ComPtr<ITfRange> result;
    if (SUCCEEDED(ctx->GetSelection(cookie, TF_DEFAULT_SELECTION, 1, &sel, &count)) && count)
        result.Attach(sel.range);
    return result;
}

inline bool same_selection(TfEditCookie cookie, ITfRange* a, ITfRange* b) {
    BOOL start = FALSE, end = FALSE;
    return a && b && SUCCEEDED(a->IsEqualStart(cookie, b, TF_ANCHOR_START, &start)) && start &&
        SUCCEEDED(a->IsEqualEnd(cookie, b, TF_ANCHOR_END, &end)) && end;
}

inline bool compartment_on(ITfCompartmentMgr* manager, REFGUID id) {
    ComPtr<ITfCompartment> compartment;
    if (FAILED(manager->GetCompartment(id, compartment.GetAddressOf())) || !compartment) return false;
    VARIANT value{};
    const bool enabled = SUCCEEDED(compartment->GetValue(&value)) &&
        ((value.vt == VT_I4 && value.lVal) || (value.vt == VT_BOOL && value.boolVal));
    VariantClear(&value);
    return enabled;
}

inline bool disabled(ITfContext* ctx) {
    if (!ctx) return true;
    TF_STATUS status{};
    if (FAILED(ctx->GetStatus(&status)) ||
        (status.dwDynamicFlags & (TF_SD_READONLY | TF_SD_LOADING))) return true;
    auto manager = query<ITfCompartmentMgr>(ctx);
    if (manager && (compartment_on(manager.Get(), GUID_COMPARTMENT_KEYBOARD_DISABLED) ||
                    compartment_on(manager.Get(), GUID_COMPARTMENT_EMPTYCONTEXT))) return true;

    // Older edit controls may set only the Win32 password character/style.
    const HWND focus = GetFocus();
    wchar_t cls[32]{};
    if (focus && GetWindowThreadProcessId(focus, nullptr) == GetCurrentThreadId() &&
        GetClassNameW(focus, cls, ARRAYSIZE(cls)) &&
        (_wcsicmp(cls, L"Edit") == 0 || _wcsnicmp(cls, L"RichEdit", 8) == 0)) {
        if ((GetWindowLongPtrW(focus, GWL_STYLE) & ES_PASSWORD) ||
            SendMessageW(focus, EM_GETPASSWORDCHAR, 0, 0)) return true;
    }
    return false;
}

inline bool sensitive(ITfContext* ctx, TfEditCookie cookie, ITfRange* sel) {
    // GUID_PROP_INPUTSCOPE isn't exported from MinGW's libuuid. Ask for metadata
    // on the selected range only. There is no need to read surrounding text.
    constexpr GUID input_scope{0x1713dd5a, 0x68e7, 0x4a5b, {0x9a, 0xf6, 0x59, 0x2a, 0x59, 0x5c, 0x77, 0x8d}};
    ComPtr<ITfReadOnlyProperty> property;
    if (FAILED(ctx->GetAppProperty(input_scope, property.GetAddressOf())) || !property) return false;
    VARIANT value{};
    bool blocked = false;
    if (SUCCEEDED(property->GetValue(cookie, sel, &value)) && value.vt == VT_UNKNOWN) {
        auto scopes = query<ITfInputScope>(value.punkVal);
        InputScope* list{};
        UINT count{};
        blocked = !scopes || FAILED(scopes->GetInputScopes(&list, &count)) || (count && !list);
        for (UINT i = 0; !blocked && i < count; ++i) {
            // IS_PRIVATE, IS_NUMERIC_PASSWORD and PIN scopes on recent SDKs.
            const int type = list[i];
            blocked = type == IS_PASSWORD || type == 61 || (type >= 63 && type <= 66);
        }
        CoTaskMemFree(list);
    }
    VariantClear(&value);
    return blocked;
}

inline RECT caret_rect(ITfContext* ctx, TfEditCookie cookie, ITfRange* sel, const RECT* last=nullptr,
                       bool game=false) {
    RECT bounds{};
    BOOL clipped{};
    ComPtr<ITfContextView> view;
    if (sel && SUCCEEDED(ctx->GetActiveView(view.GetAddressOf())) && view &&
        SUCCEEDED(view->GetTextExt(cookie, sel, &bounds, &clipped)) &&
        bounds.bottom > bounds.top && (!game || !clipped)) return bounds;

    // Some hosts report TF_E_NOLAYOUT until after the write lock is released.
    GUITHREADINFO info{};
    info.cbSize = sizeof(info);
    if (GetGUIThreadInfo(GetCurrentThreadId(), &info) && info.hwndCaret) {
        bounds = info.rcCaret;
        MapWindowPoints(info.hwndCaret, nullptr, reinterpret_cast<POINT*>(&bounds), 2);
        if (bounds.bottom > bounds.top) return bounds;
    }
    // A pending layout must not make the candidate strip jump to the mouse.
    if (last) return *last;
    // A locked game cursor often sits over the crosshair. Prefer the
    // focused chat client's own coordinates even on a secondary monitor.
    if (game) {
        HWND window{};
        if (view) view->GetWnd(&window);
        if (!window) window=GetFocus();
        if (window && GetWindowThreadProcessId(window,nullptr)==GetCurrentThreadId() &&
            GetClientRect(window,&bounds) && !IsRectEmpty(&bounds)) {
            MapWindowPoints(window,nullptr,reinterpret_cast<POINT*>(&bounds),2);
            return game_chat::chatAnchor(bounds);
        }
        if (view && SUCCEEDED(view->GetScreenExt(&bounds)) && !IsRectEmpty(&bounds))
            return game_chat::chatAnchor(bounds);
    }
    POINT cursor{};
    GetCursorPos(&cursor);
    return {cursor.x, cursor.y, cursor.x + 1, cursor.y + 1};
}

} // namespace baizhi::tsf
