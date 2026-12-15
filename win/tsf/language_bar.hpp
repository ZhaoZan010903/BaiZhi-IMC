#pragma once

#include "module.hpp"

// MinGW's ctfutb.h defines ITfLangBarItem, but omits the SDK's button
// interface and its flags. Match the SDK ABI on both x86 and x64.
#ifndef __ITfLangBarItemButton_INTERFACE_DEFINED__
#define __ITfLangBarItemButton_INTERFACE_DEFINED__
enum TfLBIClick { TF_LBI_CLK_RIGHT = 1, TF_LBI_CLK_LEFT = 2 };
struct ITfMenu;
struct ITfLangBarItemButton : ITfLangBarItem {
    virtual HRESULT STDMETHODCALLTYPE OnClick(TfLBIClick, POINT, const RECT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE InitMenu(ITfMenu*) = 0;
    virtual HRESULT STDMETHODCALLTYPE OnMenuSelect(UINT) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetIcon(HICON*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetText(BSTR*) = 0;
};
__CRT_UUID_DECL(ITfLangBarItemButton, 0x28c7f1d0, 0xde25, 0x11d2,
    0xaf, 0xdd, 0x00, 0x10, 0x5a, 0x27, 0x99, 0xb5)
#define TF_LBI_ICON               0x00000001
#define TF_LBI_TEXT               0x00000002
#define TF_LBI_TOOLTIP            0x00000004
#define TF_LBI_BTNALL             (TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP)
#define TF_LBI_STATUS             0x00010000
#define TF_LBI_STYLE_SHOWNINTRAY  0x00000002
#define TF_LBI_STYLE_BTN_BUTTON   0x00010000
#define TF_LBI_STATUS_HIDDEN      0x00000001
#define TF_LBI_STATUS_DISABLED    0x00000002
#endif

namespace baizhi::tsf {
class LanguageBar {
    class Button;
    ComPtr<ITfLangBarItemMgr> manager_;
    ComPtr<Button> button_;
    bool chinese_ = true;

public:
    LanguageBar() noexcept;
    ~LanguageBar();
    LanguageBar(const LanguageBar&) = delete;
    LanguageBar& operator=(const LanguageBar&) = delete;

    bool attach(ITfThreadMgr*, void (*callback)(void*, int), void* context) noexcept;
    void update(bool chinese) noexcept;
    void detach() noexcept;
};
} // namespace baizhi::tsf
