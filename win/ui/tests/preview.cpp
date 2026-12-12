// This standalone test builds the exact popup implementation in one translation unit.
// GDI+ is used only by the test to encode the DIB as a PNG.
#include "../candidate_window.cpp"
#include "../dictionary_launcher.hpp"
#include <gdiplus.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "UI check failed on line %d: %s\n", __LINE__, #expression); \
    std::exit(1); \
} } while (false)

namespace qing {
struct CandidateWindowTest {
    using Popup = CandidateWindow::Popup;

    static void save(Popup& p, const wchar_t* filename) {
        CHECK(p.paint());
        Gdiplus::Bitmap image(p.size.cx, p.size.cy, p.canvas.stride * 4, PixelFormat32bppPARGB,
                              reinterpret_cast<BYTE*>(p.canvas.pixels));
        const CLSID png{0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0, 0, 0xf8, 0x1e, 0xf3, 0x2e}};
        CHECK(image.Save(filename, &png, nullptr) == Gdiplus::Ok);
    }

    static void previews() {
        Popup p;
        CHECK(p.create());
        RECT caret{100, 100, 101, 124};
        p.pal = palette(false);
        p.view = {L"nihaoshijie", {L"你好世界", L"你好", L"你", L"拟", L"尼"},
                  0, 0, true, L"ni'hao'shi'jie", {}, {}};
        CHECK(p.reading() == L"ni'hao'shi'jie");
        CHECK(p.layout(caret, 96));
        save(p, L"light-100.png");
        constexpr int iterations = 1000;
        auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < iterations; ++i) {
            CHECK(p.layout(caret, 96));
            CHECK(p.paint());
        }
        auto delta = std::chrono::steady_clock::now() - start;
        std::printf("Hidden popup, 96 DPI, layout + paint: %.1f us per redraw (%d samples)\n",
                    std::chrono::duration<double, std::micro>(delta).count() / iterations, iterations);
        CHECK(p.layout(caret, 144));
        save(p, L"light.png");
        CHECK(!p.emojiPainter);
        CHECK(p.hit({p.menu.left + 2, p.menu.top + 2}) == more);
        HMENU list = p.makeMenu();
        CHECK(list && GetMenuItemCount(list) == 9);
        CHECK(GetMenuItemID(list, 7) == -CandidateWindow::statusCommand);
        CHECK(GetMenuItemID(list, 0) == 3 && GetMenuItemID(list, 1) == 4 &&
              GetMenuItemID(list, 2) == 5 && GetMenuItemID(list, 4) == 6);
        CHECK(GetMenuItemID(list, 6) == -CandidateWindow::dictionaryCommand);
        wchar_t caption[32]{};
        CHECK(GetMenuStringW(list, 6, caption, 32, MF_BYPOSITION) > 0);
        CHECK(std::wstring_view(caption) == L"个人词库…");
        CHECK(GetMenuStringW(list, 7, caption, 32, MF_BYPOSITION) > 0);
        CHECK(std::wstring_view(caption) == L"隐藏悬浮栏");
        HMENU positions = GetSubMenu(list,8);
        CHECK(positions && GetMenuItemCount(positions)==2);
        CHECK((GetMenuState(positions,inCandidates,MF_BYCOMMAND)&MF_CHECKED)!=0);
        CHECK(p.commandFor(inCandidates)==0 && p.commandFor(inEditor)==-13);
        DestroyMenu(list);
        p.view.statusBarVisible = false;
        p.view.inlineMode = true;
        list = p.makeMenu();
        CHECK(GetMenuStringW(list, 7, caption, 32, MF_BYPOSITION) > 0);
        CHECK(std::wstring_view(caption) == L"显示悬浮栏");
        CHECK((GetMenuState(GetSubMenu(list,8),inEditor,MF_BYCOMMAND)&MF_CHECKED)!=0);
        CHECK(p.commandFor(inCandidates)==-13 && p.commandFor(inEditor)==0);
        p.view.statusBarVisible = true;
        DestroyMenu(list);
        CHECK(p.layout(caret,144) && p.compact() && p.reading().empty());
        CHECK(p.choices[4].right<p.back.left && p.choices[0].top<=p.menu.top);
        save(p,L"inline.png");
        p.forceReading = true;
        CHECK(p.layout(caret,144) && !p.compact() && p.reading()==L"ni'hao'shi'jie");
        p.forceReading = false;
        p.view.inlineMode = false;
        CHECK(p.layout(caret,144));

        int action = none;
        p.callback = [](void* arg, int i) { *static_cast<int*>(arg) = i; };
        p.context = &action;
        auto click = [&](RECT r, int expected) {
            const auto pos = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
            action = none;
            SendMessageW(p.window, WM_LBUTTONDOWN, 0, pos);
            SendMessageW(p.window, WM_LBUTTONUP, 0, pos);
            CHECK(action == expected);
        };
        for (int i = 0; i < 5; ++i) click(p.choices[i], i);
        click(p.back, none);
        click(p.forward, next);
        p.view.page = 1;
        click(p.back, prev);
        p.view = {L"", {L"😊", L"😂", L"😍", L"🥳", L"🤔"}, 0, 0, true, L"笑脸与心情", {}, {}};
        p.view.emoji = true;
        p.view.inlineMode = true;
        CHECK(p.layout(caret, 144) && !p.compact() && p.reading()==L"笑脸与心情");
        p.scheduleColor(true);
        CHECK(p.paint() && p.deferEmoji && !p.emojiPainter);
        p.scheduleColor(false);
        save(p, L"emoji.png");
        click(p.group, category);
        click(p.close, closeEmoji);
        click(p.choices[2], 2);
        CHECK(p.emojiPainter);
        p.view = {L"nihao", {L"你好", L"拟好", L"你", L"尼", L"👋"}, 0, 0, true, L"ni'hao", {}, {}};
        CHECK(p.layout(caret, 144));
        CHECK(!p.glyph[0] && p.glyph[4]);
        save(p, L"mixed.png");
        Popup message;
        message.notice = true;
        CHECK(message.create());
        message.view.preedit = L"中文标点";
        CHECK(message.layout(caret, 144));
        save(message, L"notice.png");
        CHECK(SendMessageW(message.window, WM_NCHITTEST, 0, 0) == HTTRANSPARENT);
        p.pal = palette(true);
        p.view = {L"zi", {L"字", L"自", L"紫", L"子", L"资"}, 1, 1, true, {}, {}, {}};
        CHECK(p.reading() == L"zi");
        CHECK(p.layout(caret, 144));
        p.scheduleColor(false);
        SendMessageW(p.window, WM_TIMER, releaseTimer, 0);
        CHECK(!p.emojiPainter);
        save(p, L"dark.png");
        p.pal = palette(false);
        p.view = {L"wojintianshangbandeshihouluguoleyijiahuadian",
                  {L"我今天上班的时候路过了一家花店", L"我今天上班", L"我今天", L"我", L"窝"},
                  0, 0, true, L"wo'jin'tian'shang'ban'de'shi'hou'lu'guo'le'yi'jia'hua'dian",{},{}};
        CHECK(p.layout(caret, 144));
        save(p, L"sentence.png");
        CHECK(!IsWindowVisible(p.window));
    }

    static void cycle() {
        MONITORINFO info{};
        info.cbSize = sizeof info;
        CHECK(GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTONEAREST), &info));
        const auto b = info.rcWork;
        CandidateWindow host;
        host.popup_ = std::make_unique<Popup>();
        auto& p = *host.popup_;
        CHECK(p.create());
        p.view = {std::wstring(200, L'a'), {std::wstring(120, L'中'), L"你好", L"你", L"拟", L"尼"},
                  0, 0, true, {}, {}, {}};
        for (auto dpi : {96u, 120u, 144u, 168u, 192u, 240u}) {
            for (auto x : {b.left, b.right - 1}) for (auto y : {b.top, b.bottom - 24}) {
                CHECK(p.layout({x, y, x + 1, y + 24}, dpi));
                CHECK(p.origin.x >= b.left && p.origin.x + p.size.cx <= b.right);
                CHECK(p.origin.y >= b.top && p.origin.y + p.size.cy <= b.bottom);
                if (y == b.top) CHECK(p.origin.y + p.panel.top > y + 24);
                else CHECK(p.origin.y + p.panel.bottom < y);
                CHECK(p.clipReading);
                for (auto r : p.choices) {
                    CHECK(r.left >= p.panel.left && r.right <= p.panel.right);
                    CHECK(!IsRectEmpty(&r));
                }
            }
        }
        // Exercise real window visibility without drawing on any active display.
        p.origin.x = GetSystemMetrics(SM_XVIRTUALSCREEN) - p.size.cx - 100;
        CHECK(p.paint());
        CHECK(SetWindowPos(p.window, HWND_TOPMOST, 0, 0, 0, 0,
                           SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW));
        CHECK(IsWindowVisible(p.window) && GetForegroundWindow() != p.window);
        CHECK(SendMessageW(p.window, WM_MOUSEACTIVATE, 0, 0) == MA_NOACTIVATE);
        host.show({}, {}, nullptr, nullptr);
        CHECK(!IsWindowVisible(p.window));
    }

    static void run() {
        constexpr auto directory = LR"(C:\Program Files\QingIME\)";
        CHECK(dictionaryDirectory(LR"(C:\Program Files\QingIME\QingTry.exe)", false) == directory);
        CHECK(dictionaryDirectory(LR"(C:\Program Files\QingIME\QingIME03.dll)", false) == directory);
        CHECK(dictionaryDirectory(LR"(C:\Program Files\QingIME\x86\QingIME03.dll)", true) == directory);
        CHECK(dictionaryDirectory(LR"(C:\Program Files\QingIME\other\QingIME03.dll)", true).empty());
        CHECK(dictionaryDirectory(LR"(.\QingTry.exe)", false).empty());
        previews();
        cycle();
        const auto user = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        const auto gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        for (int i = 0; i < 40; ++i) cycle();
        CHECK(user == GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS));
        CHECK(gdi == GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS));
        std::puts("PASS: candidate clicks, paging, six DPI levels, clipping, placement, "
                  "non-activation, stable GDI and USER handle counts after 40 cycles.");
    }
};
} // namespace qing

int main() {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    CHECK(Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok);
    qing::CandidateWindowTest::run();
    Gdiplus::GdiplusShutdown(token);
}
