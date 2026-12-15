#ifndef WINVER
#define WINVER 0x0A00
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "status_bar.hpp"
#include "candidate_window.hpp"
#include "popup_menu.hpp"
#include "brand.hpp"
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellscalingapi.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cwchar>

namespace baizhi {
namespace {
constexpr wchar_t profileKey[] = L"Software\\BaiZhi-IMC";
constexpr wchar_t positionValue[] = L"StatusPosition";
constexpr int wide = 221, high = 50, centerY = 23;
constexpr int handle = 0, language = 1, marks = 2, width = 3, faces = 4, book = 5;
constexpr int centers[]{26, 63, 95, 127, 159, 191};
constexpr int commands[]{0, -3, -4, -5, -6, CandidateWindow::dictionaryCommand};

bool readPosition(POINT& point) {
    DWORD bytes = sizeof point;
    auto result=RegGetValueW(HKEY_CURRENT_USER,profileKey,positionValue,RRF_RT_REG_BINARY,nullptr,&point,&bytes);
    if (result!=ERROR_FILE_NOT_FOUND) return result==ERROR_SUCCESS && bytes==sizeof point;
    bytes=sizeof point;
    if (RegGetValueW(HKEY_CURRENT_USER,L"Software\\QingIME",positionValue,RRF_RT_REG_BINARY,
                     nullptr,&point,&bytes)!=ERROR_SUCCESS || bytes!=sizeof point) return false;
    RegSetKeyValueW(HKEY_CURRENT_USER,profileKey,positionValue,REG_BINARY,&point,sizeof point);
    return true;
}
void writePosition(const POINT* point) {
    if (point) RegSetKeyValueW(HKEY_CURRENT_USER, profileKey, positionValue, REG_BINARY,
                               point, sizeof *point);
    // A zero-length value marks an intentional reset. Never re-import an old position.
    else RegSetKeyValueW(HKEY_CURRENT_USER,profileKey,positionValue,REG_BINARY,nullptr,0);
}

// Always store physical coordinates, including in a DPI-unaware host.
struct DpiScope {
    DPI_AWARENESS_CONTEXT previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ~DpiScope() { if (previous) SetThreadDpiAwarenessContext(previous); }
};

using Color = std::uint32_t;
struct Style {
    Color card, edge, ink, divider, blue, hover, pressed;
    bool dark;
};
Style styleFor(bool dark) {
    if (dark) return {0x26262A, 0x54545B, 0xF6F6FB, 0x515157, 0x88C5FF, 0x314866, 0x385681, true};
    return {0xFFFFFF, 0xCDD0D9, 0x23252B, 0xDBDDE4, 0x0066D8, 0xE8F2FF, 0xD6E9FF, false};
}
Style currentStyle() {
    DWORD light = 1, bytes = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &bytes);
    return styleFor(!light);
}
struct Modes {
    bool chinese, punctuation, full, emoji;
    bool shiftEnabled = true;
    bool inlineMode = false;
    unsigned scheme = 0;
    bool operator==(const Modes&) const = default;
};

Color mix(Color a, Color b, float t) {
    const auto w = static_cast<unsigned>(std::clamp(t, 0.f, 1.f) * 256);
    auto part = [&](Color mask) {
        return ((((a & mask) * (256 - w)) + (b & mask) * w) >> 8) & mask;
    };
    return part(0xff00ff) | part(0x00ff00);
}

// Signed distances in DIPs. Each outline gets a one-physical-pixel antialiasing ramp.
float radius(float x, float y) { return std::sqrt(x*x + y*y); }
float box(float x, float y, float w, float h, float r) {
    x = std::abs(x) - w + r;
    y = std::abs(y) - h + r;
    return radius(std::max(x, 0.f), std::max(y, 0.f)) + std::min(0.f, std::max(x,y)) - r;
}
struct Pen {
    float x, y;
    float distance = 100.f;
    void ink(float d) { distance = std::min(distance, d); }
    void dot(float a, float b, float r) { ink(radius(x-a, y-b) - r); }
    void line(float a, float b, float c, float d, float pen = 1.55f) {
        const float vx = c-a, vy = d-b;
        float t = std::clamp(((x-a)*vx + (y-b)*vy) / (vx*vx + vy*vy), 0.f, 1.f);
        ink(radius(x-a - t*vx, y-b - t*vy) - pen/2);
    }
};

float symbol(int which, float x, float y, Modes mode) {
    Pen p{x,y};
    switch (which) {
    case language:
        if (mode.chinese) {
            p.ink(std::abs(box(x, y-.05f, 6.1f, 3.8f, .52f)) - .81f);
            p.line(0,-7.1f,0,7.1f,1.7f);
        } else {
            p.line(-7,-5.5f,7,-5.5f,1.4f);
            for (float s : {-1.f,1.f}) {
                p.line(3.35f*s,-7.25f,3.35f*s,-3.85f,1.5f);
                p.line(5.1f*s,-2.05f,5.1f*s,1.65f,1.45f);
                p.line(0,1.7f,2.45f*s,4.55f,1.45f);
                p.line(2.45f*s,4.55f,6.8f*s,6.9f,1.45f);
            }
            p.line(-5.1f,-2.05f,5.1f,-2.05f,1.4f);
            p.line(0,-3.35f,0,1.8f);
            p.line(-7,1.7f,7,1.7f,1.4f);
        }
        break;
    case marks:
        if (mode.punctuation) p.ink(std::abs(radius(x+3.65f, y+3.6f) - 2.12f) - .85f);
        else p.dot(-3.65f, 2.75f, 1.52f);
        p.dot(3.3f, 2.4f, 1.7f);
        p.line(4.1f,2.45f,3.9f,4.45f,1.55f);
        p.line(3.9f,4.45f,2.15f,6.35f,1.45f);
        break;
    case width:
        if (mode.full) {
            p.line(-7.2f,-1.8f,-2.85f,-4.65f);
            p.line(-2.85f,-4.65f,0,-7.1f);
            p.line(0,-7.1f,2.85f,-4.65f);
            p.line(2.85f,-4.65f,7.2f,-1.8f);
            p.line(-4.45f,-1.4f,4.45f,-1.4f,1.45f);
            p.line(-5.1f,2.4f,5.1f,2.4f,1.45f);
            p.line(-6.6f,6.35f,6.6f,6.35f);
            p.line(0,-1.25f,0,6.25f);
        } else {
            p.line(-5.4f,-6.3f,-3.55f,-3.7f);
            p.line(5.45f,-6.3f,3.6f,-3.7f);
            p.line(-6,-1.25f,6,-1.25f);
            p.line(-7,2.8f,7,2.8f);
            p.line(0,-7.25f,0,7.25f,1.65f);
        }
        break;
    case faces:
        p.ink(std::abs(radius(x,y) - 7.2f) - .77f);
        p.dot(-2.5f,-1.8f,1.f);
        p.dot(2.5f,-1.8f,1.f);
        if (y > 1.75f) p.ink(std::abs(radius(x,y+.25f) - 3.82f) - .72f);
        p.dot(-3.25f,1.75f,.72f);
        p.dot(3.25f,1.75f,.72f);
        break;
    case book: {
        // Two open pages with a shared spine.
        p.x = std::abs(p.x);
        p.line(0,-4.7f,3,-5.9f,1.42f);
        p.line(3,-5.9f,7.45f,-5.9f,1.42f);
        p.line(7.45f,-5.9f,7.45f,5.1f,1.5f);
        p.line(7.45f,5.1f,3,5.1f,1.45f);
        p.line(3,5.1f,0,6.35f,1.45f);
        p.line(0,-4.7f,0,6.35f,1.45f);
        break;
    }
    }
    return p.distance;
}

// One tiny premultiplied bitmap, reused across hover and mode changes.
struct Bitmap {
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP dib{};
    HGDIOBJ old{};
    Color* pixels{};
    SIZE size{};
    ~Bitmap() {
        if (old) SelectObject(dc, old);
        if (dib) DeleteObject(dib);
        if (dc) DeleteDC(dc);
    }
    bool resize(int dpi) {
        SIZE wanted{MulDiv(wide,dpi,96), MulDiv(high,dpi,96)};
        if (dib && size.cx == wanted.cx && size.cy == wanted.cy) return true;
        if (!dc) return false;
        BITMAPINFO info{};
        auto& h = info.bmiHeader;
        h.biSize = sizeof h;
        h.biWidth = wanted.cx;
        h.biHeight = -wanted.cy;
        h.biPlanes = 1;
        h.biBitCount = 32;
        h.biCompression = BI_RGB;
        void* bits{};
        auto next = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!next) return false;
        auto previous = SelectObject(dc, next);
        if (!previous) { DeleteObject(next); return false; }
        if (dib) DeleteObject(dib);
        else old = previous;
        dib = next;
        pixels = static_cast<Color*>(bits);
        size = wanted;
        return true;
    }
    void render(int dpi, const Style& s, Modes modes, int hover, int pressed) {
        const float scale = dpi / 96.f;
        auto coverage = [&](float d) { return std::clamp(.5f - d * scale, 0.f, 1.f); };
        Color* dst = pixels;
        for (int row = 0; row < size.cy; ++row) {
            const float y = (row + .5f) / scale - centerY;
            for (int col = 0; col < size.cx; ++col) {
                const float u = (col + .5f) / scale;
                const float d = box(u - 110.5f, y, 102.5f, 17, 9);
                if (d > -.5f / scale) {
                    const float shadow = std::max(0.f, 1.f - std::max(0.f, box(u-110.5f,y-2,102.5f,17,9)) / 8);
                    const float a = coverage(d);
                    const auto alpha = 255 * (a + (1-a) * shadow*shadow * (s.dark ? .45f : .165f));
                    *dst++ = (static_cast<Color>(alpha) << 24) | mix(0, s.edge, a);
                    continue;
                }
                Color fill = mix(s.card, s.edge, .5f + (d + .7f) * scale);
                if (u > 42 && u < 47) {
                    fill = mix(fill, s.divider, coverage(box(u-44.5f,y,.5f,9,.5f)));
                } else if (std::abs(y) <= 14) {
                    const int i = u < 44 ? handle : std::clamp(1 + int((u-47)/32), 1, 5);
                    const float x = u - centers[i];
                    const bool hot = i == hover || (i == faces && modes.emoji);
                    if (hot) fill = mix(fill, pressed == i ? s.pressed : s.hover,
                                       coverage(box(x,y,14,13,6.8f)));
                    if (i == handle) {
                        if (std::abs(x)<11.5f && std::abs(y)<11.5f) {
                            const auto logo = brand::pixel(.5f+x/22, .5f+y/22, 1/(22*scale), 4);
                            fill = mix(fill,logo,(logo>>24)/255.f);
                        }
                    } else if (std::abs(x) <= 10 && std::abs(y) <= 10) {
                        fill = mix(fill, hot ? s.blue : s.ink, coverage(symbol(i,x,y,modes)));
                    }
                }
                *dst++ = 0xff000000u | fill;
            }
        }
    }
};
} // namespace

struct StatusBar::Bar {
    HWND window{}, tips{};
    HINSTANCE module{};
    ATOM atom{};
    int dpi = 96, hover = -1, pressed = -1;
    bool moving{};
    POINT origin{}, grab{}, dragStart{};
    Modes modes{};
    Style style = currentStyle();
    Bitmap image;
    void (*callback)(void*,int){};
    void* context{};
    bool (*read)(POINT&) = readPosition;
    void (*write)(const POINT*) = writePosition;
    unsigned hidden{};

    ~Bar() {
        if (window) DestroyWindow(window);
        if (atom) UnregisterClassW(MAKEINTATOM(atom), module);
    }
    int px(int n) const { return MulDiv(n,dpi,96); }
    RECT zone(int i) const {
        if (i == handle) return {px(8), px(6), px(45), px(40)};
        return {px(centers[i]-16), px(6), px(centers[i]+16), px(40)};
    }
    int hit(POINT point) const {
        for (int i=0; i<=book; ++i) {
            const auto r = zone(i);
            if (PtInRect(&r,point)) return i;
        }
        return -1;
    }
    const wchar_t* hint(int i) const {
        switch (i) {
        case handle: return L"白纸输入法 · 拖动调整位置，右键显示菜单";
        case language:
            if (!modes.shiftEnabled) return modes.chinese ? L"切换到英文" : L"切换到中文";
            return modes.chinese ? L"切换到英文  Shift" : L"切换到中文  Shift";
        case marks: return modes.punctuation ? L"切换为英文标点  Ctrl+." : L"切换为中文标点  Ctrl+.";
        case width: return modes.full ? L"切换为半角  Shift+Space" : L"切换为全角  Shift+Space";
        case faces: return modes.emoji ? L"关闭表情  Ctrl+Shift+E" : L"打开表情  Ctrl+Shift+E";
        default: return L"个人词库";
        }
    }
    void updateTips(bool initial = false) {
        if (!tips) return;
        for (int i=0; i<=book; ++i) {
            TOOLINFOW item{};
            item.cbSize = sizeof item;
            item.hwnd = window;
            item.uId = i+1;
            item.rect = zone(i);
            item.lpszText = const_cast<wchar_t*>(hint(i));
            SendMessageW(tips, initial ? TTM_ADDTOOLW : TTM_SETTOOLINFOW, 0, reinterpret_cast<LPARAM>(&item));
        }
    }
    void createTips() {
        INITCOMMONCONTROLSEX init{sizeof init, ICC_WIN95_CLASSES};
        InitCommonControlsEx(&init);
        tips = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                               WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0,0,0,0,
                               window, nullptr, module, nullptr);
        if (tips) {
            SendMessageW(tips, TTM_SETDELAYTIME, TTDT_INITIAL, 425);
            updateTips(true);
        }
    }
    bool create() {
        if (window) return true;
        if (!atom) {
            static constexpr wchar_t prefix[] = L"BaiZhi-IMC.Status.";
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, prefix, &module)) return false;
            wchar_t name[64];
            std::swprintf(name,std::size(name),L"%ls%p",prefix,static_cast<void*>(this));
            WNDCLASSW wc{};
            wc.hInstance = module;
            wc.lpszClassName = name;
            wc.lpfnWndProc = proc;
            wc.hCursor = LoadCursorW(nullptr,IDC_ARROW);
            atom = RegisterClassW(&wc);
            if (!atom) return false;
        }
        window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE,
                                 MAKEINTATOM(atom), L"白纸输入法", WS_POPUP, 0,0,0,0,
                                 nullptr,nullptr,module,this);
        return window != nullptr;
    }
    bool paint() {
        if (!image.resize(dpi)) return false;
        image.render(dpi,style,modes,hover,pressed);
        POINT zero{};
        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        return UpdateLayeredWindow(window,nullptr,&origin,&image.size,image.dc,&zero,0,&blend,ULW_ALPHA) != 0;
    }
    static POINT constrained(POINT p, RECT work, SIZE extent) {
        return {std::clamp(p.x,work.left,std::max(work.left,work.right-extent.cx)),
                std::clamp(p.y,work.top,std::max(work.top,work.bottom-extent.cy))};
    }
    void position(POINT point, bool home, bool drag) {
        if (moving) return;
        HMONITOR monitor = home ? MonitorFromWindow(GetForegroundWindow(),MONITOR_DEFAULTTOPRIMARY)
                                : MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{};
        info.cbSize = sizeof info;
        if (!GetMonitorInfoW(monitor,&info)) return;
        UINT x = 96, y = 96;
        if (FAILED(GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&x,&y))) x = GetDpiForWindow(window);
        const int prior = dpi;
        dpi = x ? static_cast<int>(x) : 96;
        const auto& work = info.rcWork;
        if (home) point = {work.right-px(wide+12), work.bottom-px(high+8)};
        if (drag) { point.x -= px(grab.x); point.y -= px(grab.y); }
        origin = constrained(point,work,{px(wide),px(high)});
        moving = true;
        if (!drag || prior != dpi) {
            updateTips();
            paint();
        } else {
            SetWindowPos(window,nullptr,origin.x,origin.y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        }
        moving = false;
    }
    void restore() {
        POINT saved{};
        const bool home = !read(saved);
        position(saved,home,false);
    }
    void reset() {
        write(nullptr);
        if (window && IsWindowVisible(window)) position({},true,false);
    }
    void hide() {
        if (!callback && (!window || !IsWindowVisible(window))) return;
        ++hidden;
        callback = nullptr;
        context = nullptr;
        hover = pressed = -1;
        if (!window) return;
        if (GetCapture() == window) ReleaseCapture();
        if (tips) SendMessageW(tips,TTM_POP,0,0);
        if (IsWindowVisible(window)) ShowWindow(window,SW_HIDE);
    }
    HMENU makeMenu() const {
        HMENU list = CreatePopupMenu();
        if (!list) return nullptr;
        AppendMenuW(list,MF_STRING,menus::restore,L"恢复默认位置");
        AppendMenuW(list,MF_STRING,menus::hide,L"隐藏悬浮栏");
        AppendMenuW(list,MF_SEPARATOR,0,nullptr);
        menus::scheme(list,modes.scheme);
        menus::position(list,modes.inlineMode);
        AppendMenuW(list,MF_SEPARATOR,0,nullptr);
        AppendMenuW(list,MF_STRING,-CandidateWindow::dictionaryCommand,L"个人词库…");
        AppendMenuW(list,MF_STRING,-CandidateWindow::settingsCommand,L"输入设置…");
        return list;
    }
    void menu(POINT p) {
        if (tips) SendMessageW(tips,TTM_POP,0,0);
        const HWND owner = window;
        const auto generation = hidden;
        const auto action=menus::track(makeMenu(),owner,p,dpi,style.dark);
        if (reinterpret_cast<Bar*>(GetWindowLongPtrW(owner,GWLP_USERDATA)) != this ||
            hidden != generation || !IsWindowVisible(owner)) return;
        if (action==menus::restore) return reset();
        if (action==menus::hide) {
            auto send = callback;
            auto data = context;
            hide();
            if (send) send(data,CandidateWindow::statusCommand);
            return;
        }
        if (auto cmd=menus::command(action,modes.inlineMode);cmd && callback) callback(context,cmd);
    }
    static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        }
        auto a = reinterpret_cast<Bar*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if (!a) return DefWindowProcW(hwnd,msg,wp,lp);
        if (menus::handle(hwnd,msg,lp)) return TRUE;
        const POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        switch (msg) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_NCHITTEST: {
            POINT client = p;
            ScreenToClient(hwnd,&client);
            const float x = client.x*96.f/a->dpi, y = client.y*96.f/a->dpi;
            return box(x-110.5f,y-centerY,102.5f,17,9) <= 0 ? HTCLIENT : HTTRANSPARENT;
        }
        case WM_MOUSEMOVE: {
            if (a->pressed == handle && GetCapture() == hwnd) {
                POINT cursor = p;
                ClientToScreen(hwnd,&cursor);
                a->position(cursor,false,true);
                SetCursor(LoadCursorW(nullptr,IDC_SIZEALL));
                return 0;
            }
            const int item = a->hit(p);
            if (item != a->hover) {
                TRACKMOUSEEVENT track{sizeof track,TME_LEAVE,hwnd,0};
                TrackMouseEvent(&track);
                a->hover = item;
                a->paint();
            }
            if (item >= 0 && a->pressed == -1) {
                if (!a->tips) a->createTips();
                if (a->tips) {
                    MSG event{};
                    event.hwnd = hwnd;
                    event.message = msg;
                    event.wParam = wp;
                    event.lParam = lp;
                    event.time = GetMessageTime();
                    event.pt = p;
                    ClientToScreen(hwnd,&event.pt);
                    SendMessageW(a->tips,TTM_RELAYEVENT,0,reinterpret_cast<LPARAM>(&event));
                }
            }
            if (item >= 0) SetCursor(LoadCursorW(nullptr,item == handle ? IDC_SIZEALL : IDC_HAND));
            return 0;
        }
        case WM_MOUSELEAVE:
            if (a->tips) SendMessageW(a->tips,TTM_POP,0,0);
            if (a->hover != -1) { a->hover = -1; a->paint(); }
            return 0;
        case WM_LBUTTONDOWN:
            if (a->tips) SendMessageW(a->tips,TTM_POP,0,0);
            a->pressed = a->hit(p);
            if (a->pressed >= 0) {
                a->hover = a->pressed;
                a->dragStart = a->origin;
                a->grab = {MulDiv(p.x,96,a->dpi),MulDiv(p.y,96,a->dpi)};
                SetCapture(hwnd);
                a->paint();
            }
            return 0;
        case WM_LBUTTONUP: {
            const int down = a->pressed;
            a->pressed = -1;
            if (GetCapture() == hwnd) ReleaseCapture();
            if (down == handle && (a->origin.x != a->dragStart.x || a->origin.y != a->dragStart.y))
                a->write(&a->origin);
            const int item = a->hit(p);
            a->hover = item;
            a->paint();
            if (down > 0 && item == down && a->callback) a->callback(a->context,commands[down]);
            return 0;
        }
        case WM_CANCELMODE:
        case WM_CAPTURECHANGED:
            if (a->pressed >= 0) {
                a->pressed = -1;
                if (IsWindowVisible(hwnd)) a->paint();
            }
            break;
        case WM_CONTEXTMENU:
            a->menu(p);
            return 0;
        case WM_DPICHANGED:
        case WM_DISPLAYCHANGE:
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
            if (a->window && !a->moving) {
                if (msg == WM_THEMECHANGED || msg == WM_SETTINGCHANGE) a->style = currentStyle();
                if (IsWindowVisible(hwnd)) a->position(a->origin,false,false);
            }
            return 0;
        case WM_CLOSE:
            a->hide();
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);
            a->window = a->tips = nullptr;
            break;
        }
        return DefWindowProcW(hwnd,msg,wp,lp);
    }
};

StatusBar::StatusBar() = default;
StatusBar::~StatusBar() = default;

void StatusBar::show(bool chinese, bool chinesePunctuation, bool fullWidth, bool emoji,
                     void (*callback)(void*,int), void* context, bool shiftEnabled, bool inlineMode,unsigned scheme) {
    Modes modes{chinese,chinesePunctuation,fullWidth,emoji,shiftEnabled,inlineMode,scheme};
    if (!bar_) bar_ = std::make_unique<Bar>();
    auto& b = *bar_;
    b.callback = callback;
    b.context = context;
    if (b.window && IsWindowVisible(b.window)) {
        if (b.modes != modes) {
            DpiScope aware;
            const bool redraw=b.modes.chinese!=modes.chinese || b.modes.punctuation!=modes.punctuation ||
                              b.modes.full!=modes.full || b.modes.emoji!=modes.emoji;
            b.modes = modes;
            b.updateTips();
            if (redraw) b.paint();
        }
        return;
    }
    DpiScope aware;
    if (!b.create()) return;
    b.modes = modes;
    b.restore();
    SetWindowPos(b.window,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
}

void StatusBar::hide() { if (bar_) bar_->hide(); }
void StatusBar::resetPosition() {
    DpiScope aware;
    if (bar_) bar_->reset();
    else writePosition(nullptr);
}
} // namespace baizhi
