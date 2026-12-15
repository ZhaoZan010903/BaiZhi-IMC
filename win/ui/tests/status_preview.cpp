// The real status-bar rasterizer and window, tested on an inactive desktop.
// Position I/O is redirected to process memory, never to the user's registry.
#include "../status_bar.cpp"
#include <gdiplus.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "Status check failed at %d: %s (Win32 %lu)\n", \
                 __LINE__, #expression, GetLastError()); \
    std::exit(1); \
} } while (false)

namespace baizhi {
struct StatusBarTest {
    using Bar = StatusBar::Bar;
    static inline bool remembered{};
    static inline POINT saved{};
    static inline unsigned reads{}, writes{};

    static void snapshot(Bar& bar, const wchar_t* name, int dpi, bool dark, bool cn,
                         int hover = -1, bool full = false) {
        bar.style = styleFor(dark);
        bar.dpi = dpi;
        bar.hover = hover;
        bar.modes = {cn, cn, full, false};
        CHECK(bar.paint());
        auto& b = bar.image;
        Gdiplus::Bitmap img(b.size.cx,b.size.cy,b.size.cx*4,PixelFormat32bppPARGB,
                            reinterpret_cast<BYTE*>(b.pixels));
        CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
        CHECK(img.Save(name,&png,nullptr) == Gdiplus::Ok);
    }
    static void previews() {
        Bar bar;
        CHECK(bar.create());
        wchar_t title[32]{};
        CHECK(GetWindowTextW(bar.window,title,32) && !std::wcscmp(title,L"白纸输入法"));
        CHECK(std::wstring_view(bar.hint(handle)).starts_with(L"白纸输入法"));
        snapshot(bar,L"light.png",192,false,true);
        snapshot(bar,L"dark.png",192,true,true);
        snapshot(bar,L"english.png",192,false,false,-1,true);
        snapshot(bar,L"english-dark.png",192,true,false,-1,true);
        snapshot(bar,L"english-half.png",192,false,false);
        snapshot(bar,L"english-half-dark.png",192,true,false);
        snapshot(bar,L"hover.png",192,false,true,faces);
        snapshot(bar,L"handle.png",192,false,true,handle);
        snapshot(bar,L"light-100.png",96,false,true);
        snapshot(bar,L"english-100.png",96,false,false,-1,true);
        snapshot(bar,L"light-150.png",144,false,true);
        for (int dpi : {96,120,144,168,192,240}) {
            bar.dpi = dpi;
            CHECK(bar.paint());
            for (int i=0; i<=book; ++i) {
                CHECK(bar.hit({bar.px(centers[i]),bar.px(centerY)}) == i);
                CHECK(*bar.hint(i));
            }
            CHECK(bar.hit({1,1}) == -1);
        }
        CHECK(!IsWindowVisible(bar.window));
    }
    static inline HWND menuOwner{};
    static inline int desired{}, ticks{};
    static inline bool expanded{},darkMenu{};
    static void capture(HWND popup,const wchar_t* path) {
        RECT r{};
        CHECK(GetClientRect(popup,&r));
        Gdiplus::Bitmap image(r.right,r.bottom,PixelFormat32bppRGB);
        {
            Gdiplus::Graphics g(&image);
            auto dc=g.GetHDC();
            PrintWindow(popup,dc,PW_CLIENTONLY);
            g.ReleaseHDC(dc);
        }
        CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
        CHECK(image.Save(path,&png,nullptr)==Gdiplus::Ok);
    }
    static BOOL CALLBACK choose(HWND w, LPARAM) {
        wchar_t cls[32]{};
        if (!IsWindowVisible(w) || !GetClassNameW(w, cls, 32) || std::wcscmp(cls,L"#32768")) return TRUE;
        MENUBARINFO info{};
        info.cbSize = sizeof info;
        if (!GetMenuBarInfo(w,OBJID_CLIENT,0,&info) || !info.hMenu) return TRUE;
        bool sub=GetMenuItemCount(info.hMenu)!=8;
        if (expanded!=sub) return TRUE;
        if (sub) {
            CHECK(GetMenuItemID(info.hMenu,1)==(desired==3 ? menus::firstScheme+1 : menus::inEditor));
            CHECK(GetMenuState(info.hMenu,0,MF_BYPOSITION)&MF_CHECKED);
        } else {
            CHECK(GetMenuItemCount(info.hMenu)==8 && GetSubMenu(info.hMenu,3) && GetSubMenu(info.hMenu,4));
            CHECK(GetMenuItemID(info.hMenu,0)==menus::restore && GetMenuItemID(info.hMenu,1)==menus::hide);
            CHECK(GetMenuItemID(info.hMenu,6)==-CandidateWindow::dictionaryCommand);
            CHECK(GetMenuItemID(info.hMenu,7)==-CandidateWindow::settingsCommand);
        }
        // Directed only to the private test thread. No input enters the shared keyboard queue.
        const bool hot = GetMenuState(info.hMenu,sub ? 1 : desired,MF_BYPOSITION) & MF_HILITE;
        if (hot && (desired==3 || desired==4)) {
            if (desired==4) capture(w,darkMenu ? (sub ? L"menu-position-dark.png" : L"menu-dark.png")
                                                : (sub ? L"menu-position.png" : L"menu.png"));
            else if (sub) capture(w,darkMenu ? L"menu-scheme-dark.png" : L"menu-scheme.png");
            if (!sub) expanded=true;
        }
        PostMessageW(menuOwner,WM_KEYDOWN,hot ? (expanded && !sub ? VK_RIGHT : VK_RETURN) : VK_DOWN,1);
        return FALSE;
    }
    static void CALLBACK advance(HWND,UINT,UINT_PTR,DWORD) {
        if (++ticks > 12) EndMenu();
        else EnumThreadWindows(GetCurrentThreadId(),choose,0);
    }
    static void contextMenu(Bar& bar, int item) {
        ticks = 0;
        expanded=false;
        desired = item;
        menuOwner = bar.window;
        auto timer = SetTimer(nullptr,0,30,advance);
        CHECK(timer);
        SendMessageW(bar.window,WM_CONTEXTMENU,reinterpret_cast<WPARAM>(bar.window),
                     MAKELPARAM(bar.origin.x+bar.px(26),bar.origin.y+bar.px(centerY)));
        KillTimer(nullptr,timer);
        CHECK(ticks>0 && ticks<12);
    }
    static void interaction() {
        StatusBar status;
        status.bar_ = std::make_unique<Bar>();
        auto& bar = *status.bar_;
        bar.read = [](POINT& value) { ++reads; value=saved; return remembered; };
        bar.write = [](const POINT* p) { ++writes; remembered=p!=nullptr; if (p) saved=*p; };
        int action{};
        auto show = [&](bool chinese) {
            status.show(chinese,chinese,!chinese,false,
                        [](void* ctx, int i) { *static_cast<int*>(ctx)=i; }, &action);
        };
        show(true);
        CHECK(IsWindowVisible(bar.window));
        CHECK(GetForegroundWindow()!=bar.window);
        CHECK(SendMessageW(bar.window,WM_MOUSEACTIVATE,0,0)==MA_NOACTIVATE);
        constexpr LONG styles=WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_LAYERED;
        CHECK((GetWindowLongW(bar.window,GWL_EXSTYLE)&styles)==styles);
        CHECK(reads==1 && writes==0);
        status.show(true,true,false,false,bar.callback,bar.context,false);
        CHECK(!std::wcscmp(bar.hint(language),L"切换到英文"));
        show(true);
        CHECK(std::wcsstr(bar.hint(language),L"Shift"));
        const auto handleBefore=bar.window;
        const auto bitmapBefore=bar.image.dib;
        const auto start = std::chrono::steady_clock::now();
        for (int i=0; i<1000; ++i) show(true);
        const auto elapsed = std::chrono::steady_clock::now()-start;
        std::printf("1000 unchanged show calls %.3f ms\n",
                    std::chrono::duration<double,std::milli>(elapsed).count());
        CHECK(reads==1 && writes==0);
        show(false);
        CHECK(bar.window==handleBefore && bar.image.dib==bitmapBefore && bar.hidden==0);
        CHECK(!bar.modes.chinese && !bar.modes.punctuation && bar.modes.full);
        auto point = [&](int i) { return MAKELPARAM(bar.px(centers[i]),bar.px(centerY)); };
        for (int i=1;i<=book;++i) {
            SendMessageW(bar.window,WM_MOUSEMOVE,0,point(i));
            CHECK(bar.hover==i && bar.tips);
            SendMessageW(bar.window,WM_LBUTTONDOWN,MK_LBUTTON,point(i));
            SendMessageW(bar.window,WM_LBUTTONUP,0,point(i));
            CHECK(action==commands[i]);
        }
        const auto home=bar.origin;
        SendMessageW(bar.window,WM_LBUTTONDOWN,MK_LBUTTON,point(handle));
        CHECK(GetCapture()==bar.window);
        SendMessageW(bar.window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(-90,-64));
        SendMessageW(bar.window,WM_LBUTTONUP,0,point(handle));
        CHECK(remembered && writes==1 && saved.x<home.x && saved.y<home.y);
        status.hide();
        CHECK(!IsWindowVisible(bar.window));
        show(true);
        CHECK(bar.origin.x==saved.x && bar.origin.y==saved.y);
        contextMenu(bar,0);
        CHECK(!remembered && writes==2);
        CHECK(bar.origin.x==home.x && bar.origin.y==home.y);
        CHECK(GetForegroundWindow()!=bar.window);
        const auto clamped=Bar::constrained({-2500,1079},{-1920,-250,0,1020},{221,50});
        CHECK(clamped.x==-1920 && clamped.y==970);
        auto originalDpi=bar.dpi;
        bar.style=styleFor(false);bar.dpi=144;
        contextMenu(bar,3);
        CHECK(action==Session::schemeCommand-1 && IsWindowVisible(bar.window));
        contextMenu(bar,4);
        CHECK(action==-13 && IsWindowVisible(bar.window));
        darkMenu=true;bar.style=styleFor(true);bar.dpi=192;
        contextMenu(bar,3);
        CHECK(action==Session::schemeCommand-1 && IsWindowVisible(bar.window));
        contextMenu(bar,4);
        CHECK(action==-13 && IsWindowVisible(bar.window));
        bar.dpi=originalDpi;
        contextMenu(bar,6);
        CHECK(action==CandidateWindow::dictionaryCommand && IsWindowVisible(bar.window));
        contextMenu(bar,7);
        CHECK(action==CandidateWindow::settingsCommand && IsWindowVisible(bar.window));
        contextMenu(bar,1);
        CHECK(action==-12 && !IsWindowVisible(bar.window));
        const auto hidden=bar.hidden;
        status.hide();
        CHECK(hidden==bar.hidden);
        status.resetPosition();
        CHECK(writes==3 && !remembered && !IsWindowVisible(bar.window));
    }
};
} // namespace baizhi

int main() {
    const auto name = L"BaiZhiStatus.Private." + std::to_wstring(GetCurrentProcessId());
    HDESK original=GetThreadDesktop(GetCurrentThreadId());
    HDESK isolated=CreateDesktopW(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
    CHECK(isolated && SetThreadDesktop(isolated));
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    CHECK(Gdiplus::GdiplusStartup(&token,&input,nullptr)==Gdiplus::Ok);
    {
        baizhi::DpiScope scope;
        baizhi::StatusBarTest::previews();
        baizhi::StatusBarTest::interaction();
    }
    Gdiplus::GdiplusShutdown(token);
    CHECK(SetThreadDesktop(original));
    CloseDesktop(isolated);
    std::puts("PASS status bar: inactive desktop, six DPI levels, nonactivation, five callbacks, "
              "tooltips, dragging, isolated position restore, context menu reset and hide.");
}
