#ifndef WINVER
#define WINVER 0x0A00
#endif
#include <baizhi/version.h>
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <imm.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <string_view>
#include <baizhi/session.hpp>
#include "../preview_profile.hpp"
#include "candidate_window.hpp"
#include "popup_menu.hpp"
#include "dictionary_launcher.hpp"
#include "status_bar.hpp"

namespace {
constexpr wchar_t title[] = L"白纸输入法";
constexpr wchar_t previewTitle[] = L"白纸输入法 · " BAIZHI_VERSION_W L" 离线预览";
constexpr int chinese = 20, english = 21, clear = 22, copy = 23;
constexpr int faces = 24, marks = 25, width = 26, dictionary = 27, settings = 28;
constexpr UINT_PTR copiedTimer = 1;
constexpr int firstSample = 40;
enum class Example { normal, name, chat };
struct Sample { const wchar_t *name, *keys, *caption; Example kind=Example::normal; };
// Examples supply keystrokes only. The visible suggestions must come from
// the same dictionary, user profile and session as ordinary typed letters.
constexpr Sample samples[]{
    {L"全拼 · 好滴", L"haodi", L"haodi"},
    {L"表情 · 点选", L"ve", L"ve → 鼠标选择"},
    {L"跨句 · 开会", L"kaihui", L"空格 → 句号 → jd"},
    {L"人名 · 张薇", L"zhangwei", L"zhangwei", Example::name},
    {L"游戏 · 聊天", L"nihao", L"回车选词", Example::chat}
};
constexpr int lastSample=firstSample+int(std::size(samples))-1;

std::wstring lexPath() {
    std::wstring path(32768, L'\0');
    auto size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!size || size >= path.size()) return {};
    path.resize(size);
    auto slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return {};
    path.resize(slash + 1);
    return path.append(L"baizhi.lex");
}

void rect(HDC dc, RECT r, COLORREF color, int radius = 0) {
    auto oldBrush = SelectObject(dc, GetStockObject(DC_BRUSH));
    auto oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    SetDCBrushColor(dc, color);
    if (radius) RoundRect(dc, r.left, r.top, r.right + 1, r.bottom + 1, radius * 2, radius * 2);
    else FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
}

void label(HDC dc, RECT r, const wchar_t* text, HFONT font, COLORREF color, UINT align = DT_CENTER) {
    auto old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &r, DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | align);
    SelectObject(dc, old);
}

struct Palette {
    COLORREF background, card, line, text, muted, hint, blue, primary, rail, tab, selected;
};

struct App {
    baizhi::Session session;
    baizhi::CandidateWindow popup;
    baizhi::StatusBar status;
    bool active{};
    int iconId{}, shownModes = -1;
    unsigned scheme{};
    HWND window{}, edit{};
    HWND tips{};
    std::array<HWND, 9> buttons{};
    std::array<HWND, std::size(samples)> sampleButtons{};
    bool preview{};
    int previewSample=-1;
    bool chatDraft{},chatEnterHeld{};
    int dpi = 96;
    HFONT heading{}, body{}, small{}, keycap{};
    HBRUSH paper{};
    RECT card{}, segment{}, footer{};
    Palette pal{};
    bool copied{}, showingEmoji{};
    ULONGLONG shiftTime{};
    POINT lastCaret{};
    bool haveCaret{};
    // Only an inline draft owns an editable range. Selected text is left intact until commit.
    DWORD start{};
    std::wstring draft;
    bool suppressHint{};

    ~App() {
        if (window && IsWindow(window)) DestroyWindow(window);
        freeFonts();
        if (paper) DeleteObject(paper);
    }
    int px(int n) const { return MulDiv(n, dpi, 96); }
    void freeFonts() {
        for (auto font : {heading, body, small, keycap}) if (font) DeleteObject(font);
    }
    void fonts() {
        auto make = [&](int size, int weight, const wchar_t* face = L"Microsoft YaHei UI") {
            return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH, face);
        };
        if (body) SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), 0);
        freeFonts();
        heading = make(24, FW_SEMIBOLD);
        body = make(20, FW_NORMAL);
        small = make(14, FW_NORMAL);
        keycap = make(13, FW_MEDIUM, L"Segoe UI");
        SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(body), TRUE);
        SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
    }
    void theme() {
        DWORD light = 1, bytes = sizeof light;
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &bytes);
        const BOOL dark = !light;
        pal = dark
            ? Palette{RGB(24,24,27), RGB(36,36,40), RGB(54,54,60), RGB(246,246,249),
                      RGB(178,178,188), RGB(142,142,153), RGB(106,177,255), RGB(13,111,225),
                      RGB(49,49,54), RGB(75,75,82), RGB(241,245,251)}
            : Palette{RGB(245,245,248), RGB(255,255,255), RGB(228,228,234), RGB(26,26,30),
                      RGB(99,99,110), RGB(148,148,160), RGB(0,99,213), RGB(0,108,229),
                      RGB(229,229,235), RGB(255,255,255), RGB(21,21,26)};
        if (paper) DeleteObject(paper);
        paper = CreateSolidBrush(pal.card);
        DwmSetWindowAttribute(window, 20 /* immersive dark mode */, &dark, sizeof dark);
        DwmSetWindowAttribute(window, 35 /* caption color */, &pal.background, sizeof pal.background);
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    void layout() {
        RECT client{};
        GetClientRect(window, &client);
        int right = client.right - px(26), bottom = client.bottom - px(64);
        card = {px(26), px(156), right, bottom};
        segment = {right - px(132), px(22), right, px(60)};
        footer = {card.left + px(20), bottom - px(59), right - px(16), bottom - px(1)};
        const int x = card.left + px(22), y = card.top + px(20);
        MoveWindow(edit, x, y, std::max(1, right - px(22) - x),
                   std::max(1L, footer.top - y - px(12)), TRUE);
        MoveWindow(buttons[0], segment.left + px(3), segment.top + px(3), px(63), px(32), TRUE);
        MoveWindow(buttons[1], segment.left + px(66), segment.top + px(3), px(63), px(32), TRUE);
        MoveWindow(buttons[2], right - px(152), bottom - px(47), px(57), px(34), TRUE);
        MoveWindow(buttons[3], right - px(88), bottom - px(47), px(72), px(34), TRUE);
        const int left = card.left + px(12);
        MoveWindow(buttons[4], left, bottom - px(47), px(72), px(34), TRUE);
        MoveWindow(buttons[5], left + px(76), bottom - px(47), px(82), px(34), TRUE);
        MoveWindow(buttons[6], left + px(160), bottom - px(47), px(56), px(34), TRUE);
        MoveWindow(buttons[7], left + px(220), bottom - px(47), px(56), px(34), TRUE);
        MoveWindow(buttons[8], segment.left - px(108), segment.top + px(2), px(96), px(34), TRUE);
        {
            const int cellWidth=right-card.left+px(8);
            const int count=int(sampleButtons.size());
            for (int i=0;i<count;++i) {
                const int x0=MulDiv(cellWidth,i,count);
                const int x1=MulDiv(cellWidth,i+1,count);
                MoveWindow(sampleButtons[i],card.left+x0,px(78),x1-x0-px(8),px(62),TRUE);
            }
        }
        InvalidateRect(window, nullptr, FALSE);
        present();
    }
    bool canEdit() const {return !chatDraft && session.view().editable();}
    void paint(HDC dc) {
        RECT client{};
        GetClientRect(window, &client);
        rect(dc, client, pal.background);
        label(dc, {card.left, segment.top, segment.left, segment.bottom},
              scheme==3 ? L"五笔试打" : scheme ? L"双拼试打" : L"拼音试打", heading, pal.text, DT_LEFT);
        label(dc, {card.left + px(112), segment.top + px(5), segment.left-px(108), segment.bottom},
              chatDraft ? L"游戏试打 · 回车选词" : (scheme || !session.chinese()) ? L"试填需要中文全拼" :
                  preview ? BAIZHI_VERSION_W L" · 离线预览" : BAIZHI_VERSION_W L" · 仅在此窗口生效", small, pal.muted, DT_LEFT);
        rect(dc, segment, pal.rail, px(11));
        rect(dc, card, pal.line, px(17));
        RECT inner = card;
        InflateRect(&inner, -1, -1);
        rect(dc, inner, pal.card, px(16));
        rect(dc, {footer.left, footer.top, footer.right - px(4), footer.top + 1}, pal.line);

        struct Hint { const wchar_t* key; const wchar_t* name; int width; };
        const bool math=session.view().arithmetic;
        const bool editing=session.view().editCaret>=0;
        const Hint hints[]{{chatDraft?L"Enter":L"Space", L"确认", 52},
                           {math||editing?L"← →":L"1–5", editing?L"移动":L"选词", 39},
                           {editing?L"Del":math?L"=":L"− / =", editing?L"删除":math?L"上屏":L"翻页", 43},
                           {L"Esc", L"取消", 38},
                           {canEdit()?L"F2":L"Shift", editing?L"退出编辑":canEdit()?L"编辑拼音":L"切换中英文",44}};
        const int gap = std::clamp<int>((card.right - card.left - px(441)) / 4, px(8), px(30));
        int x = card.left + px(2), y = card.bottom + px(18);
        const size_t hintCount=std::size(hints)-(canEdit() || session.shiftEnabled() ? 0 : 1);
        for (size_t i=0;i<hintCount;++i) {
            const auto& h=hints[i];
            RECT cap{x, y, x + px(h.width), y + px(25)};
            rect(dc, cap, pal.rail, px(6));
            label(dc, cap, h.key, keycap, pal.text);
            x = cap.right + px(7);
            label(dc, {x, cap.top, x + px(84), cap.bottom}, h.name, small, pal.muted, DT_LEFT);
            x += px(30) + gap;
        }
    }
    void drawButton(HDC dc, RECT r, int id, UINT state) {
        const bool pressed = state & ODS_SELECTED;
        const bool disabled = state & ODS_DISABLED;
        if (id>=firstSample && id<=lastSample) {
            auto& sample=samples[id-firstSample];
            const bool highlighted=pressed || previewSample==id-firstSample || (chatDraft && sample.kind==Example::chat);
            rect(dc,r,pal.background);
            rect(dc,r,highlighted ? pal.blue : pal.line,px(12));
            RECT inside=r;
            InflateRect(&inside,-1,-1);
            rect(dc,inside,pressed || (disabled && !highlighted) ? pal.rail : pal.card,px(11));
            label(dc,{r.left,r.top+px(5),r.right,r.top+px(33)},sample.name,small,
                  disabled && !highlighted ? pal.muted : pal.blue);
            const auto* caption=sample.kind==Example::chat && !session.gameChatEnabled() ? L"模式已关闭" :
                id==firstSample+2 && r.right-r.left<px(122) ? L"空格 → 。→ jd" : sample.caption;
            label(dc,{r.left,r.top+px(30),r.right,r.bottom-px(5)},caption,keycap,pal.muted);
        } else if (id == chinese || id == english) {
            const bool active = (id == chinese) == session.chinese();
            rect(dc, r, pal.rail);
            if (active || pressed) rect(dc, r, pal.tab, px(9));
            label(dc, r, id == chinese ? L"中文" : L"英文", small, active ? pal.selected : pal.muted);
        } else if (id==settings) {
            rect(dc,r,pal.background);
            if (pressed) rect(dc,r,pal.rail,px(9));
            label(dc,r,L"输入设置…",small,pal.blue);
        } else {
            rect(dc, r, pal.card);
            if (id >= faces) {
                const bool active = id == faces && session.emoji();
                if (active || pressed) rect(dc, r, pal.rail, px(9));
                const wchar_t* caption = id == faces ? L"☺ 表情" :
                    id == marks ? (session.chinesePunctuation() ? L"中文标点" : L"英文标点") :
                    id == width ? (session.fullWidth() ? L"全角" : L"半角") : L"词库";
                label(dc, r, caption, small, id == faces || id == dictionary ? pal.blue : pal.text);
            } else if (id == copy) {
                rect(dc, r, disabled ? pal.rail : pressed ? pal.blue : pal.primary, px(9));
                label(dc, r, copied ? L"已复制" : L"复制", small, disabled ? pal.hint : RGB(255,255,255));
            } else {
                if (pressed) rect(dc, r, pal.rail, px(9));
                label(dc, r, L"清空", small, disabled ? pal.hint : pal.muted);
            }
        }
        if ((state & ODS_FOCUS) && !(state & ODS_NOFOCUSRECT)) {
            InflateRect(&r, -px(4), -px(4));
            DrawFocusRect(dc, &r);
        }
    }

    std::wstring text() const {
        std::wstring result(GetWindowTextLengthW(edit) + 1, L'\0');
        result.resize(GetWindowTextW(edit, result.data(), static_cast<int>(result.size())));
        return result;
    }
    void replace(const std::wstring& value, bool undo) {
        SendMessageW(edit, EM_REPLACESEL, undo, reinterpret_cast<LPARAM>(value.c_str()));
    }
    void finish(bool deleting=false) {
        shiftTime = 0;
        haveCaret = false;
        if (chatDraft && !draft.empty()) {
            const auto current=text();
            if (start<=current.size() && current.compare(start,draft.size(),draft)==0) {
                SendMessageW(edit,EM_SETSEL,start,start+draft.size());
                replace({},false);
            }
        }
        chatEnterHeld=false;
        draft.clear();
        if(!deleting) session.reset();
        popup.hide();
        refreshEmoji();
        reflectModes();
    }
    void reflectModes() {
        if (!window) return;
        if (sampleButtons[0]) {
            if (!session.composing() && !session.emoji()) chatDraft=false;
            if (previewSample>=0 && session.view().preedit!=samples[previewSample].keys) {
                InvalidateRect(sampleButtons[previewSample],nullptr,FALSE);
                previewSample=-1;
            }
            // Never let a demonstration replace a user's unfinished input.
            const bool enabled=session.chinese() && !session.view().scheme &&
                               !session.composing() && !session.emoji();
            for (size_t i=0;i<sampleButtons.size();++i) {
                const bool allow=enabled && (samples[i].kind!=Example::chat || session.gameChatEnabled());
                const auto button=sampleButtons[i];
                if (allow!=bool(IsWindowEnabled(button))) {
                    EnableWindow(button,allow);
                    InvalidateRect(button,nullptr,FALSE);
                }
            }
        }
        const int modes = session.chinese() | (session.chinesePunctuation()<<1) |
                          (session.fullWidth()<<2) | (session.shiftEnabled()<<3) |
                          (session.view().arithmetic<<4) | (chatDraft<<5) | (canEdit()<<6) |
                          ((session.view().editCaret>=0)<<7);
        if (modes!=shownModes || scheme!=session.view().scheme) {
            const int delta=modes^shownModes;
            if (delta&1) for (int i:{0,1}) InvalidateRect(buttons[i],nullptr,FALSE);
            if (delta&2) InvalidateRect(buttons[5],nullptr,FALSE);
            if (delta&4) InvalidateRect(buttons[6],nullptr,FALSE);
            if ((delta&8) && tips) {
                for (int i:{0,1}) {
                    TOOLINFOW tip{};
                    tip.cbSize=sizeof tip;
                    tip.hwnd=window;
                    tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
                    tip.uId=reinterpret_cast<UINT_PTR>(buttons[i]);
                    const auto text=session.shiftEnabled() ? (i ? L"英文输入  Shift" : L"中文输入  Shift")
                                                           : (i ? L"英文输入" : L"中文输入");
                    tip.lpszText=const_cast<wchar_t*>(text);
                    SendMessageW(tips,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tip));
                }
            }
            if (((delta&1) || scheme!=session.view().scheme) && !GetWindowTextLengthW(edit))
                InvalidateRect(edit,nullptr,FALSE);
            if (delta&192) {
                RECT hints{card.left,card.bottom,card.right,card.bottom+px(46)};
                InvalidateRect(window,&hints,FALSE);
            }
            if ((delta&56) || scheme!=session.view().scheme) InvalidateRect(window,nullptr,FALSE);
            else if (delta&1) {
                RECT hint{card.left+px(112),segment.top,segment.left-px(108),segment.bottom};
                InvalidateRect(window,&hint,FALSE);
            }
            shownModes=modes;
            scheme=session.view().scheme;
        }
        const int id = session.chinese() ? 102 : 103;
        if (id != iconId) {
            iconId = id;
            for (int which : {ICON_SMALL,ICON_BIG}) {
                const int size = GetSystemMetricsForDpi(which == ICON_SMALL ? SM_CXSMICON : SM_CXICON, dpi);
                auto icon = LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(id),IMAGE_ICON,
                                       size,size,LR_SHARED);
                if (icon) SendMessageW(window,WM_SETICON,which,reinterpret_cast<LPARAM>(icon));
            }
        }
        // Preview controls live entirely in this window. In particular, don't
        // read or move the installed service's registry-backed floating bar.
        if (preview || chatDraft || !active || !session.statusBarVisible() || !IsWindowVisible(window) || IsIconic(window))
            return status.hide();
        status.show(session.chinese(),session.chinesePunctuation(),session.fullWidth(),session.emoji(),
            [](void* p,int index) { static_cast<App*>(p)->action(index); },this,session.shiftEnabled(),session.inlineMode(),
            session.view().preferredScheme);
    }
    void refreshEmoji() {
        const bool typing = session.composing() || session.emoji();
        if (suppressHint != typing) {
            suppressHint = typing;
            if (edit && !GetWindowTextLengthW(edit)) InvalidateRect(edit,nullptr,FALSE);
        }
        if (showingEmoji == session.emoji()) return;
        showingEmoji = session.emoji();
        InvalidateRect(buttons[4], nullptr, FALSE);
    }
    RECT anchor() {
        POINT p{};
        if (!active || !IsWindowVisible(window) || IsIconic(window) || GetFocus()!=edit) return {};
        if (GetCaretPos(&p)) { lastCaret=p; haveCaret=true; }
        else if (haveCaret) p=lastCaret;
        else return {};
        if (!draft.empty()) {
            // Keep the popup at the start of the draft while keys extend it.
            // If wrapping puts the caret on another line follow the new line.
            const auto pos=SendMessageW(edit,EM_POSFROMCHAR,start,0);
            if (pos!=-1 && GET_Y_LPARAM(pos)==p.y) p.x=GET_X_LPARAM(pos);
        }
        if (!ClientToScreen(edit, &p)) return {};
        return {p.x, p.y, p.x + 1, p.y + px(27)};
    }
    baizhi::CandidateWindow::Spelling spelling() const {
        using Spelling=baizhi::CandidateWindow::Spelling;
        if (chatDraft && !draft.empty() && !session.view().items.empty()) return Spelling::inlineDraft;
        return draft.empty() && !session.view().inlinePreedit.empty() ? Spelling::popup : Spelling::preference;
    }
    void present() {
        refreshEmoji();
        reflectModes();
        auto r = anchor();
        if (IsRectEmpty(&r)) {
            if (!active || IsIconic(window) || (!session.composing() && !session.emoji())) popup.hide();
            return;
        }
        popup.show(r, session.view(), [](void* ctx, int index) {
            static_cast<App*>(ctx)->action(index);
        }, this, spelling());
    }
    void apply(const std::wstring& commit) {
        const auto& target = chatDraft && !session.emoji() ? session.view().preedit : session.view().inlinePreedit;
        if (commit.empty() && draft == target) return present();
        if (!draft.empty() && commit.empty() && !target.empty()) {
            // A normal letter appends to the draft. Do not select and repaint
            // the entire spelling, or flash the selection on every keystroke.
            size_t prefix=0;
            while (prefix<draft.size() && prefix<target.size() && draft[prefix]==target[prefix]) ++prefix;
            if (prefix<draft.size()) SendMessageW(edit,EM_SETSEL,start+prefix,start+draft.size());
            SendMessageW(edit,EM_REPLACESEL,FALSE,reinterpret_cast<LPARAM>(target.c_str()+prefix));
            draft=target;
            SendMessageW(edit,EM_SCROLLCARET,0,0);
            return present();
        }
        if (!draft.empty()) {
            SendMessageW(edit, EM_SETSEL, start, start + draft.size());
            // The undo record for a final commit must never contain temporary spelling.
            replace({}, false);
            draft.clear();
        }
        if (!commit.empty()) replace(commit, true);
        if (!target.empty()) {
            DWORD end{};
            SendMessageW(edit,EM_GETSEL,reinterpret_cast<WPARAM>(&start),reinterpret_cast<LPARAM>(&end));
            if (start != end) return present();
            replace(target, false);
            draft = target;
        }
        SendMessageW(edit, EM_SCROLLCARET, 0, 0);
        present();
    }
    void action(int index) {
        shiftTime = 0;
        if (index == baizhi::CandidateWindow::dictionaryCommand) return command(dictionary);
        if (index == baizhi::CandidateWindow::settingsCommand) return command(settings);
        if (index == baizhi::CandidateWindow::statusCommand) {
            if (preview) {
                const auto r=anchor();
                if (!IsRectEmpty(&r)) popup.notify(r,L"离线预览使用窗口内工具栏");
                return;
            }
            session.toggleStatusBar();
            return present();
        }
        apply(session.click(index));
        if (index<=baizhi::Session::schemeCommand && index>=baizhi::Session::schemeCommand-3) {
            const auto r=anchor();
            if (!IsRectEmpty(&r)) popup.notify(r,session.view().scheme==session.view().preferredScheme ?
                                                L"已切换输入方案" : L"下次输入时切换方案");
            return;
        }
        if (index == baizhi::CandidateWindow::preeditCommand) {
            const auto r = anchor();
            if (!IsRectEmpty(&r)) popup.notify(r,session.inlineMode() ? L"拼音显示在编辑框" : L"拼音显示在候选栏");
            return;
        }
        if (index < -5 || index > -3) return;
        const auto r = anchor();
        if (!IsRectEmpty(&r)) {
            popup.notify(r, index == -3 ? (session.chinese() ? L"中文" : L"英文") :
                            index == -4 ? (session.chinesePunctuation() ? L"中文标点" : L"英文标点") :
                                          (session.fullWidth() ? L"全角" : L"半角"));
        }
    }
    bool key(UINT vk, bool up, bool shift, bool shortcut, bool caps, bool repeated, bool ctrlOnly = false) {
        if (vk==VK_RETURN) {
            if (up || !repeated) chatEnterHeld=false;
            if (chatEnterHeld) return true;
            if (!up && chatDraft && !shift && !shortcut) {
                chatEnterHeld=true;
                apply(session.key(session.candidateCount()?VK_SPACE:VK_RETURN,false));
                return true;
            }
        }
        if (!up && !repeated && !session.composing() && !session.emoji()) {
            session.refreshModes();
            reflectModes();
        }
        if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT) {
            if (!up && !repeated) shiftTime = shortcut || !session.shiftEnabled() ? 0 : GetTickCount64();
            if (up) {
                if (shiftTime && !shortcut && session.shiftEnabled() && GetTickCount64()-shiftTime<600)
                    action(-3);
                shiftTime = 0;
            }
            return false;
        }
        if (up) return false;
        shiftTime = 0;
        // Preserve the current spelling while Ctrl is down, e.g. to look up an emoji.
        if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL) return false;
        const int mode = !shortcut && !shift && vk==VK_F2 && canEdit()
                             ? baizhi::Session::editCommand :
                         ctrlOnly && !shift && vk == VK_OEM_PERIOD ? -4 :
                         !shortcut && shift && vk == VK_SPACE ? -5 :
                         ctrlOnly && shift && vk == 'E' ? -6 :
                         ctrlOnly && shift && vk=='N' && session.composing() && !session.view().scheme &&
                         !session.emoji() ? baizhi::Session::nameCommand :
                         ctrlOnly && shift && vk == 'P' && session.composing() && !session.emoji()
                             ? baizhi::CandidateWindow::preeditCommand : 0;
        if (mode) {
            if (!repeated) action(mode);
            return true;
        }
        if (!shortcut && !caps && session.wants(vk, shift)) {
            apply(session.key(vk, shift));
            return true;
        }
        finish(vk==VK_BACK && !shortcut && !session.composing() && !session.emoji());
        session.passed(vk);
        return false;
    }
    bool route(const MSG& m) {
        if (m.message < WM_KEYFIRST || m.message > WM_KEYLAST) return false;
        auto down = [](int vk) { return (GetKeyState(vk) & 0x8000) != 0; };
        bool shift = down(VK_SHIFT);
        if (m.hwnd == edit && (m.message == WM_KEYDOWN || m.message == WM_KEYUP ||
                               m.message == WM_SYSKEYDOWN || m.message == WM_SYSKEYUP)) {
            const bool other = down(VK_MENU) || down(VK_LWIN) || down(VK_RWIN);
            const bool ctrl = down(VK_CONTROL);
            if (key(static_cast<UINT>(m.wParam), m.message == WM_KEYUP || m.message == WM_SYSKEYUP,
                    shift, ctrl || other, (GetKeyState(VK_CAPITAL) & 1) != 0,
                    m.lParam & (1L << 30), ctrl && !other)) return true;
            if (m.message == WM_KEYDOWN && m.wParam == 'A' && down(VK_CONTROL) && !down(VK_MENU)) {
                SendMessageW(edit, EM_SETSEL, 0, -1);
                return true;
            }
        }
        return false;
    }
    bool copyAll() {
        auto content = text();
        if (content.empty()) return false;
        const auto bytes = (content.size() + 1) * sizeof(wchar_t);
        auto data = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (!data) return false;
        void* dest = GlobalLock(data);
        if (!dest) { GlobalFree(data); return false; }
        std::memcpy(dest, content.c_str(), bytes);
        GlobalUnlock(data);
        bool ok = false;
        if (OpenClipboard(window)) {
            ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, data);
            CloseClipboard();
        }
        if (!ok) GlobalFree(data);
        return ok;
    }
    void command(int id) {
        if (active && GetFocus()!=edit) SetFocus(edit);
        if (id>=firstSample && id<=lastSample) {
            session.refreshModes();
            if (samples[id-firstSample].kind==Example::chat && !session.gameChatEnabled()) return reflectModes();
            if (!session.chinese() || session.view().scheme || session.composing() || session.emoji())
                return reflectModes();
            DWORD begin{},end{};
            SendMessageW(edit,EM_GETSEL,reinterpret_cast<WPARAM>(&begin),reinterpret_cast<LPARAM>(&end));
            if (begin!=end) {
                const auto r=anchor();
                if (!IsRectEmpty(&r)) popup.notify(r,L"请先将光标放到要插入的位置");
                return;
            }
            shiftTime=0;
            previewSample=id-firstSample;
            const auto& sample=samples[previewSample];
            chatDraft=sample.kind==Example::chat && session.gameChatEnabled();
            for (wchar_t ch:std::wstring_view(sample.keys))
                session.key(ch-L'a'+L'A',false);
            if(sample.kind==Example::name && !session.view().names) session.click(baizhi::Session::nameCommand);
            // Present only the finished draft to avoid intermediate flashes.
            apply({});
            return;
        }
        if (id == chinese || id == english) {
            if ((id == chinese) != session.chinese()) action(-3);
            else present();
            return;
        }
        if (id == marks || id == width || id == faces) {
            action(id == marks ? -4 : id == width ? -5 : -6);
            return;
        }
        finish();
        if (id == copy) {
            copied = copyAll();
            if (copied) SetTimer(window, copiedTimer, 1400, nullptr);
            else MessageBeep(MB_ICONEXCLAMATION);
            InvalidateRect(buttons[3], nullptr, FALSE);
        } else if (id == clear) {
            SendMessageW(edit, EM_SETSEL, 0, -1);
            replace({}, true);
        } else if (id == dictionary && !baizhi::launchDictionary(nullptr)) {
            MessageBoxW(window, L"无法打开个人词库。请检查 BaiZhi-IMC-Dict.exe。", title, MB_ICONERROR);
        } else if (id == settings && !baizhi::launchSettings(nullptr)) {
            MessageBoxW(window, L"无法打开输入设置。请检查 BaiZhi-IMC-Settings.exe。", title, MB_ICONERROR);
        }
    }
    HMENU makeMenu() const {
        HMENU menu=CreatePopupMenu();
        if (!menu) return nullptr;
        baizhi::menus::scheme(menu,session.view().preferredScheme);
        baizhi::menus::position(menu,session.inlineMode());
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_STRING,-baizhi::CandidateWindow::dictionaryCommand,L"个人词库…");
        if (!preview) AppendMenuW(menu,MF_STRING,-baizhi::CandidateWindow::statusCommand,
                                  session.statusBarVisible() ? L"隐藏悬浮栏" : L"显示悬浮栏");
        AppendMenuW(menu,MF_STRING,-baizhi::CandidateWindow::settingsCommand,L"输入设置…");
        return menu;
    }
    void contextMenu(POINT pt) {
        HMENU menu=makeMenu();
        if (!menu) return;
        if (pt.x==-1 && pt.y==-1) {
            pt={segment.left,segment.bottom};
            ClientToScreen(window,&pt);
        }
        const auto selected=baizhi::menus::track(menu,window,pt,dpi,GetRValue(pal.card)<128,false);
        if (selected && window && active) {
            if (auto cmd=baizhi::menus::command(selected,session.inlineMode())) action(cmd);
        }
    }
    // Native buttons normally take focus on mouse-down. Keep the edit and
    // caret active throughout a mode click, including a drag out to cancel.
    static LRESULT CALLBACK buttonProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ref) {
        auto& a=*reinterpret_cast<App*>(ref);
        if ((msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK) && a.active && GetFocus()==a.edit) {
            a.shiftTime=0;
            SetCapture(hwnd);
            SendMessageW(hwnd,BM_SETSTATE,TRUE,0);
            return 0;
        }
        if ((msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP) && GetCapture()==hwnd && GetFocus()==a.edit) {
            RECT bounds{};
            GetClientRect(hwnd,&bounds);
            const bool inside=PtInRect(&bounds,{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
            if (msg==WM_MOUSEMOVE) SendMessageW(hwnd,BM_SETSTATE,inside,0);
            else {
                ReleaseCapture();
                if (inside) SendMessageW(a.window,WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(hwnd),BN_CLICKED),
                                         reinterpret_cast<LPARAM>(hwnd));
            }
            return 0;
        }
        if (msg==WM_CAPTURECHANGED) SendMessageW(hwnd,BM_SETSTATE,FALSE,0);
        return DefSubclassProc(hwnd,msg,wp,lp);
    }
    static LRESULT CALLBACK editProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ref) {
        auto& a = *reinterpret_cast<App*>(ref);
        if (msg==WM_SETFOCUS) {
            a.session.refreshModes();
            a.reflectModes();
        }
        if (msg == WM_KILLFOCUS) {
            HWND to = reinterpret_cast<HWND>(wp);
            const bool mode = to && (to==a.buttons[0] || to==a.buttons[1] || to==a.buttons[4] ||
                                     to==a.buttons[5] || to==a.buttons[6]);
            if (!mode) a.finish();
        }
        if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN ||
            msg == WM_MOUSEWHEEL || msg == WM_PASTE || msg == WM_CUT || msg == WM_UNDO)
            a.finish();
        LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
        if ((msg == WM_PAINT || msg == WM_PRINTCLIENT) && !a.suppressHint && !GetWindowTextLengthW(hwnd)) {
            RECT r{};
            GetClientRect(hwnd, &r);
            r.left += a.px(2);
            r.bottom = a.px(26);
            HDC dc = msg == WM_PRINTCLIENT ? reinterpret_cast<HDC>(wp) : GetDC(hwnd);
            const auto hint=!a.session.chinese() ? L"在这里输入英文" :
                a.scheme==1 ? L"小鹤双拼 · 试试输入 nihc，再按空格" :
                a.scheme==2 ? L"自然码双拼 · 试试输入 nihk，再按空格" :
                a.scheme==3 ? L"五笔 86 · 试试输入 wqvb，再按空格" :
                L"直接打字，或点击上方示例试填拼音";
            label(dc,r,hint,a.body,a.pal.hint,DT_LEFT);
            if (msg != WM_PRINTCLIENT) ReleaseDC(hwnd, dc);
        }
        return result;
    }
    bool controls(HINSTANCE instance) {
        edit = CreateWindowExW(0, L"EDIT", nullptr, WS_VISIBLE | WS_CHILD | WS_TABSTOP |
                              ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL, 0,0,0,0,
                              window, nullptr, instance, nullptr);
        if (!edit || !SetWindowSubclass(edit, editProc, 1, reinterpret_cast<DWORD_PTR>(this))) return false;
        // Keep the active system IME untouched in every other application.
        ImmAssociateContextEx(window, nullptr, 0);
        ImmAssociateContextEx(edit, nullptr, 0);
        SendMessageW(edit, EM_SETLIMITTEXT, 0, 0);
        constexpr const wchar_t* labels[]{L"中文", L"英文", L"清空", L"复制", L"表情", L"标点", L"全半角", L"词库", L"输入设置…"};
        static_assert(std::size(labels)==std::tuple_size_v<decltype(buttons)>);
        for (int i = 0; i < static_cast<int>(buttons.size()); ++i) {
            buttons[i] = CreateWindowExW(0, L"BUTTON", labels[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                                         BS_OWNERDRAW, 0,0,0,0, window,
                                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(chinese + i)), instance, nullptr);
            if (!buttons[i] || !SetWindowSubclass(buttons[i],buttonProc,1,reinterpret_cast<DWORD_PTR>(this)))
                return false;
            if (i == 2 || i == 3) EnableWindow(buttons[i], FALSE);
        }
        for (size_t i=0;i<sampleButtons.size();++i) {
            auto& button=sampleButtons[i];
            button=CreateWindowExW(0,L"BUTTON",samples[i].name,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
                0,0,0,0,window,reinterpret_cast<HMENU>(INT_PTR(firstSample+i)),instance,nullptr);
            if (!button || !SetWindowSubclass(button,buttonProc,1,reinterpret_cast<DWORD_PTR>(this)))
                return false;
        }
        tips = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                                    WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                                    0, 0, 0, 0, window, nullptr, instance, nullptr);
        if (tips) {
            constexpr const wchar_t* hints[]{L"中文输入  Shift", L"英文输入  Shift", L"清空文本", L"复制全部",
                L"打开或关闭表情  Ctrl+Shift+E", L"切换中英文标点  Ctrl+.", L"切换全角与半角  Shift+Space",
                L"管理本地自定义词库",L"输入设置…"};
            static_assert(std::size(hints)==std::size(labels));
            auto addTip=[&](HWND button,const wchar_t* text) {
                TOOLINFOW tip{};
                tip.cbSize = sizeof tip;
                tip.hwnd = window;
                tip.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
                tip.uId = reinterpret_cast<UINT_PTR>(button);
                tip.lpszText = const_cast<wchar_t*>(text);
                SendMessageW(tips, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tip));
            };
            for (size_t i=0;i<buttons.size();++i) addTip(buttons[i],hints[i]);
            for (size_t i=0;i<sampleButtons.size();++i) addTip(sampleButtons[i],samples[i].keys);
        }
        dpi = static_cast<int>(GetDpiForWindow(window));
        fonts();
        theme();
        layout();
        return true;
    }
    static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* self = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->window = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* a = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!a) return DefWindowProcW(hwnd, msg, wp, lp);
        if (baizhi::menus::handle(hwnd,msg,lp)) return TRUE;
        switch (msg) {
        case WM_CREATE:
            return a->controls(reinterpret_cast<CREATESTRUCTW*>(lp)->hInstance) ? 0 : -1;
        case WM_GETMINMAXINFO: {
            auto& track = reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize;
            track = {a->px(570), a->px(448)};
            return 0;
        }
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED && a->edit) a->layout();
            if (wp == SIZE_MINIMIZED) { a->status.hide(); a->popup.hide(); }
            break;
        case WM_MOVE:
            if (a->edit) a->present();
            break;
        case WM_DPICHANGED: {
            auto r = *reinterpret_cast<RECT*>(lp);
            a->dpi = HIWORD(wp);
            a->iconId = 0;
            a->reflectModes();
            a->fonts();
            SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                         SWP_NOACTIVATE | SWP_NOZORDER);
            return 0;
        }
        case WM_THEMECHANGED: case WM_SETTINGCHANGE:
            a->theme();
            return 0;
        case WM_ACTIVATE:
            a->active = LOWORD(wp) != WA_INACTIVE && !HIWORD(wp);
            if (a->active) a->session.refreshModes();
            else { a->shiftTime=0; a->popup.hide(); }
            a->reflectModes();
            break;
        case WM_SETFOCUS:
            SetFocus(a->edit);
            a->reflectModes();
            return 0;
        case WM_CTLCOLOREDIT: {
            auto dc = reinterpret_cast<HDC>(wp);
            SetTextColor(dc, a->pal.text);
            SetBkColor(dc, a->pal.card);
            return reinterpret_cast<LRESULT>(a->paper);
        }
        case WM_CONTEXTMENU:
            if (reinterpret_cast<HWND>(wp)==a->edit) break;
            a->contextMenu({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
            return 0;
        case WM_COMMAND:
            if (reinterpret_cast<HWND>(lp) == a->edit && HIWORD(wp) == EN_CHANGE) {
                const bool any = GetWindowTextLengthW(a->edit) > 0;
                if (any != static_cast<bool>(IsWindowEnabled(a->buttons[2]))) {
                    // The native edit normally repaints only the changed glyphs.
                    // Repaint all of it when our empty-state hint appears or disappears.
                    InvalidateRect(a->edit, nullptr, FALSE);
                    for (auto b : {a->buttons[2], a->buttons[3]}) {
                        EnableWindow(b, any);
                        InvalidateRect(b, nullptr, FALSE);
                    }
                }
                if (a->copied) {
                    a->copied = false;
                    InvalidateRect(a->buttons[3], nullptr, FALSE);
                }
            } else if (HIWORD(wp)==BN_CLICKED && LOWORD(wp)>=firstSample && LOWORD(wp)<=lastSample) {
                a->command(LOWORD(wp));
            } else if (HIWORD(wp) == BN_CLICKED && LOWORD(wp) >= chinese && LOWORD(wp) <= settings) {
                if (LOWORD(wp)==settings) a->action(baizhi::CandidateWindow::settingsCommand);
                else a->command(LOWORD(wp));
            }
            return 0;
        case WM_TIMER:
            if (wp == copiedTimer) {
                KillTimer(hwnd, copiedTimer);
                a->copied = false;
                InvalidateRect(a->buttons[3], nullptr, FALSE);
            }
            return 0;
        case WM_SETCURSOR:
            if (IsWindowEnabled(reinterpret_cast<HWND>(wp)) &&
                std::find(a->sampleButtons.begin(),a->sampleButtons.end(),reinterpret_cast<HWND>(wp))!=a->sampleButtons.end()) {
                SetCursor(LoadCursorW(nullptr,IDC_HAND));
                return TRUE;
            }
            for (auto button : a->buttons) if (reinterpret_cast<HWND>(wp) == button && IsWindowEnabled(button)) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        case WM_DRAWITEM: {
            auto& d = *reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (d.CtlType!=ODT_BUTTON) break;
            a->drawButton(d.hDC, d.rcItem, d.CtlID, d.itemState);
            return TRUE;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            auto dc = BeginPaint(hwnd, &ps);
            a->paint(dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            a->active = false;
            a->status.hide();
            a->popup.hide();
            PostQuitMessage(0);
            return 0;
        case WM_NCDESTROY:
            a->window = nullptr;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            break;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    bool create(HINSTANCE instance) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = proc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
        wc.lpszClassName = preview ? L"BaiZhi-IMC.Try.Preview090" : L"BaiZhi-IMC.Try";
        if (!RegisterClassW(&wc)) return false;
        dpi = static_cast<int>(GetDpiForSystem());
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        int w = std::min<int>(px(752), work.right - work.left);
        int h = std::min<int>(px(563), work.bottom - work.top);
        return CreateWindowExW(0, wc.lpszClassName, preview ? previewTitle : title, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                               (work.left + work.right - w) / 2, (work.top + work.bottom - h) / 2,
                               w, h, nullptr, nullptr, instance, this) != nullptr;
    }

    // Drive actual preview buttons with an isolated session. Assert that the
    // raw input can still be edited and no demonstration commits by itself.
    int previewSmoke() {
        wchar_t name[64]{};
        if (!GetWindowTextW(window,name,64) || std::wstring_view(name)!=(preview ? previewTitle : title)) return 85;
        for (size_t i=0;i<sampleButtons.size();++i) {
            HWND b=sampleButtons[i];
            if (!b || !IsWindowEnabled(b)) return 86;
            SendMessageW(b,BM_CLICK,0,0);
            if (text()!=(samples[i].kind==Example::chat ? samples[i].keys : L"") || session.view().preedit!=samples[i].keys ||
                previewSample!=int(i) || session.view().items.empty() || IsWindowEnabled(b)) return 87;
            auto original=session.view().preedit;
            command(firstSample+int((i+1)%sampleButtons.size()));
            if (session.view().preedit!=original || !key(VK_BACK,false,false,false,false,false) ||
                previewSample>=0 || session.view().preedit!=original.substr(0,original.size()-1)) return 88;
            if ((session.composing() && !key(VK_ESCAPE,false,false,false,false,false)) || session.composing() || !IsWindowEnabled(b))
                return 89;
        }
        command(lastSample);
        if (!chatDraft || text()!=L"nihao" || !key(VK_RETURN,false,false,false,false,false) || text()!=L"你好" ||
            !key(VK_RETURN,false,false,false,false,true) || text()!=L"你好" || chatDraft ||
            key(VK_RETURN,false,false,false,false,false)) return 94;
        command(clear);
        command(english);
        if (IsWindowEnabled(sampleButtons[0])) return 90;
        command(chinese);
        command(faces);
        if (IsWindowEnabled(sampleButtons[0])) return 91;
        command(faces);
        if (!IsWindowEnabled(sampleButtons[0])) return 92;
        replace(L"保留",false);
        SendMessageW(edit,EM_SETSEL,0,2);
        command(firstSample);
        if (text()!=L"保留" || session.composing()) return 93;
        command(clear);
        return 0;
    }

    // Hidden-window integration check. No clipboard access or personal ranking updates.
    int smoke() {
        wchar_t name[32]{};
        if (!GetWindowTextW(window,name,32) || std::wstring_view(name)!=L"白纸输入法") return 63;
        if (int error=previewSmoke()) return error;
        if (auto context = ImmGetContext(edit)) {
            ImmReleaseContext(edit, context);
            return 10;
        }
        auto press = [&](UINT vk) { return key(vk, false, false, false, false, false); };
        auto positionKey = [&]() { return key('P',false,true,true,false,false,true); };
        if (session.inlineMode() || positionKey()) return 35;
        for (char c : std::string("NIHOO")) if (!press(c)) return 11;
        if(!press(VK_F2) || !press(VK_LEFT) || !press(VK_BACK) || !press('A') ||
           session.view().editCaret!=4 || !press(VK_F2) || session.view().editCaret!=-1) return 92;
        if (!text().empty() || session.view().preedit != L"nihao") return 36;
        if (!positionKey() || text()!=L"nihao" || !session.inlineMode()) return 37;
        if (!positionKey() || !text().empty() || session.inlineMode()) return 38;
        if (!press(VK_SPACE) || text() != L"你好") return 12;
        if (!session.view().items.empty() || press(VK_TAB) || text() != L"你好") return 13;
        if (!press(VK_OEM_PERIOD) || text() != L"你好。") return 14;
        SendMessageW(edit, EM_SETSEL, 0, 2);
        press('W');
        if (!positionKey() || spelling()!=baizhi::CandidateWindow::Spelling::popup || text()!=L"你好。") return 39;
        if (!press(VK_ESCAPE) || text() != L"你好。") return 15;
        DWORD begin{},end{};
        SendMessageW(edit,EM_GETSEL,reinterpret_cast<WPARAM>(&begin),reinterpret_cast<LPARAM>(&end));
        if (begin!=0 || end!=2) return 40;
        action(baizhi::CandidateWindow::preeditCommand);
        SendMessageW(edit, EM_SETSEL, text().size(), -1);
        SendMessageW(edit, WM_CHAR, VK_RETURN, 0);
        if (SendMessageW(edit, EM_GETLINECOUNT, 0, 0) != 2) return 16;
        const auto chineseIcon = SendMessageW(window,WM_GETICON,ICON_BIG,0);
        const auto brandIcon = GetClassLongPtrW(window,GCLP_HICON);
        if (brandIcon && (!chineseIcon || brandIcon==ULONG_PTR(chineseIcon))) return 64;
        press(VK_SHIFT);
        key(VK_SHIFT, true, false, false, false, false);
        if (session.chinese() || press('A')) return 17;
        if (iconId != 103 || (chineseIcon && SendMessageW(window,WM_GETICON,ICON_BIG,0)==chineseIcon)) return 33;
        SendMessageW(edit, WM_CHAR, 'a', 0);
        if (text().find(L'a') == std::wstring::npos) return 18;
        SendMessageW(buttons[0], BM_CLICK, 0, 0);
        if (!session.chinese()) return 19;
        if (iconId != 102 || SendMessageW(window,WM_GETICON,ICON_BIG,0)!=chineseIcon) return 34;
        SendMessageW(buttons[2], BM_CLICK, 0, 0);
        if (!text().empty()) return 20;
        press('N');
        press('I');
        apply(session.click(0));
        if (text() != L"你") return 21;
        command(clear);
        press('N');
        press('I');
        if (session.wants(VK_TAB, false)) return 24;
        if (!press(VK_NEXT) || session.view().page != 1 ||
            !press(VK_PRIOR) || session.view().page != 0) return 22;
        if (!press(VK_BACK) || !text().empty() || !press(VK_RETURN) ||
            text() != L"n" || session.composing()) return 23;
        command(clear);
        const bool punctuation = session.chinesePunctuation(), full = session.fullWidth();
        if (!key(VK_OEM_PERIOD, false, false, true, false, false, true) ||
            session.chinesePunctuation() == punctuation) return 25;
        command(marks);
        if (!key(VK_SPACE, false, true, false, false, false) || session.fullWidth() == full) return 26;
        command(width);
        command(faces);
        if (!session.emoji() || session.view().items.empty()) return 27;
        const auto label = session.view().reading;
        action(-7);
        if (!session.emoji() || session.view().reading == label) return 28;
        action(-8);
        if (session.emoji()) return 29;
        for (char c : std::string("XIAOKU")) if (!press(c)) return 30;
        key(VK_CONTROL, false, false, true, false, false, true);
        if (!key('E', false, true, true, false, false, true) || !session.emoji() ||
            !press(VK_SPACE) || text() != L"😂") return 31;
        command(clear);
        if (!IsWindowEnabled(buttons[7])) return 32;
        for (char c : std::string("SHOUDUAO")) if (!press(c)) return 41;
        if (!text().empty() || session.view().reading!=L"shou'dao") return 42;
        if (!positionKey() || text()!=L"shoudao") return 43;
        command(faces);
        if (!text().empty() || !session.emoji()) return 44;
        action(-8);
        if (text()!=L"shoudao" || session.view().preedit!=L"shouduao") return 45;
        press(VK_SHIFT);
        key(VK_SHIFT,true,false,false,false,false);
        if (session.chinese() || text()!=L"shouduao") return 46;
        command(chinese);
        command(clear);
        for (char c : std::string("NIHAO")) if (!press(c)) return 47;
        const auto& choices = session.view().items;
        auto first = std::find(choices.begin(),choices.end(),L"你");
        if (first==choices.end()) return 48;
        action(int(first-choices.begin()));
        if (text()!=L"你hao" || !session.composing()) return 49;
        if (!positionKey() || text()!=L"你" || session.view().preedit!=L"hao") return 50;
        if (!press(VK_SPACE) || text()!=L"你好") return 51;
        command(clear);
        if (!GetWindowTextW(buttons[8],name,32) || std::wstring_view(name)!=L"输入设置…") return 65;
        auto menu=makeMenu();
        const bool valid=menu && GetSubMenu(menu,0) &&
            GetMenuItemID(menu,GetMenuItemCount(menu)-1)==-baizhi::CandidateWindow::settingsCommand;
        if (menu) DestroyMenu(menu);
        if (!valid) return 66;
        for (char c : std::string("NIHAO")) if (!press(c)) return 67;
        press(VK_SHIFT);
        if (!key('A',false,true,false,false,false)) return 68;
        key(VK_SHIFT,true,false,false,false,false);
        if (!session.chinese() || session.composing() || text()!=L"你好A") return 69;
        command(clear);
        for (char c : std::string("NIHAO")) if (!press(c)) return 70;
        press(VK_SHIFT);
        key(VK_SHIFT,true,false,false,false,false);
        if (session.chinese() || session.composing() || text()!=L"你好") return 71;
        command(chinese);
        command(clear);
        if (!press('N') || !press('I') || session.view().items.size()<2) return 72;
        const auto second=session.view().items[1];
        if (!press('2') || text()!=second || session.composing()) return 73;
        command(clear);
        return 0;
    }
};
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int show) {
    const std::wstring_view mode(args);
    const bool previewTest=mode==L"--smoke-preview" || mode==L"--smoke-071";
    const bool test=mode==L"--smoke" || previewTest;
    App app;
    app.preview=previewTest || (!test && (mode==L"--preview" || mode==L"--preview-071" || baizhi::previewFlag()));
    if (app.preview && !test && !baizhi::preparePreview()) {
        MessageBoxW(nullptr,L"无法创建独立的试打目录，请将预览版放在可写入的文件夹中。",previewTitle,MB_ICONERROR);
        return 4;
    }
    if (!app.session.open(lexPath(), test ? L":disabled:" : L"")) {
        if (!test) MessageBoxW(nullptr, L"无法读取词库。请将 baizhi.lex 放在试打程序旁边。", title, MB_ICONERROR);
        return 2;
    }
    if (!app.create(instance)) return 3;
    if (test) return previewTest ? app.previewSmoke() : app.smoke();
    ShowWindow(app.window, show);
    SetFocus(app.edit);
    app.reflectModes();
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        // Consume IME keystrokes before TranslateMessage can post a duplicate WM_CHAR.
        if (app.route(msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
