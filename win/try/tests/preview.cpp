// Standalone render test. GDI+ and AlphaBlend are not part of the shipped app.
#include "../main.cpp"
#include "../../ui/candidate_window.cpp"
#include <gdiplus.h>
#include <cstdio>

namespace baizhi {
struct CandidateWindowTest {
    static bool saveCandidates(App& app, std::wstring_view raw) {
        CandidateWindow::Popup popup;
        if (!popup.create() || !app.session.composing()) return false;
        popup.view = app.session.view();
        popup.spelling = app.spelling();
        popup.pal = palette(false);
        if (popup.view.preedit != raw || popup.view.items.empty() || popup.compact() ||
            !popup.layout({100, 100, 101, 124}, 144) || !popup.paint() || popup.clipReading)
            return false;
        Gdiplus::Bitmap image(popup.size.cx, popup.size.cy, popup.canvas.stride * 4,
                              PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(popup.canvas.pixels));
        const CLSID png{0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0, 0, 0xf8, 0x1e, 0xf3, 0x2e}};
        const auto name = L"candidate-" + std::wstring(raw) + L".png";
        return image.Save(name.c_str(), &png, nullptr) == Gdiplus::Ok;
    }

    static bool save(App& app, const wchar_t* filename) {
        RECT bounds{};
        GetClientRect(app.window, &bounds);
        Surface image;
        if (!image.fit(bounds.right, bounds.bottom)) return false;
        HDC dc = image.dc;
        app.paint(dc);
        auto position = [&](HWND hwnd) {
            RECT r{};
            GetWindowRect(hwnd, &r);
            MapWindowPoints(nullptr, app.window, reinterpret_cast<POINT*>(&r), 2);
            return r;
        };
        for (auto button : app.buttons) {
            app.drawButton(dc, position(button), GetDlgCtrlID(button),
                           IsWindowEnabled(button) ? 0 : ODS_DISABLED);
        }
        for (auto button:app.sampleButtons)
            app.drawButton(dc,position(button),GetDlgCtrlID(button),IsWindowEnabled(button) ? 0 : ODS_DISABLED);
        auto editor = position(app.edit);
        const int saved = SaveDC(dc);
        IntersectClipRect(dc, editor.left, editor.top, editor.right, editor.bottom);
        SetViewportOrgEx(dc, editor.left, editor.top, nullptr);
        SendMessageW(app.edit, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
        RestoreDC(dc, saved);

        if (app.session.composing() || app.session.emoji()) {
            CandidateWindow::Popup p;
            if (!p.create()) return false;
            p.view = app.session.view();
            p.spelling = app.spelling();
            const int left = editor.left + image.width(app.text(), app.body);
            const int bottom = editor.top + app.px(27);
            rect(dc, {left, editor.top, left + app.px(1), bottom}, app.pal.blue);
            if (!p.layout({left, editor.top, left + 1, bottom}, app.dpi) || !p.paint()) return false;
            BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            if (!AlphaBlend(dc, p.origin.x, p.origin.y, p.size.cx, p.size.cy, p.canvas.dc,
                            0, 0, p.size.cx, p.size.cy, blend)) return false;
        }
        GdiFlush();
        Gdiplus::Bitmap png(bounds.right, bounds.bottom, image.stride * 4, PixelFormat32bppRGB,
                            reinterpret_cast<BYTE*>(image.pixels));
        const CLSID encoder{0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0, 0, 0xf8, 0x1e, 0xf3, 0x2e}};
        return png.Save(filename, &encoder, nullptr) == Gdiplus::Ok;
    }
    // Exercise real native focus and button messages on an inactive desktop.
    static int interact(App& app) {
        app.command(clear);
        ShowWindow(app.window,SW_SHOW);
        SetActiveWindow(app.window);
        SetFocus(app.edit);
        if (GetFocus()!=app.edit || !app.active) return 74;
        auto press=[&](UINT key){ return app.key(key,false,false,false,false,false); };
        if (!press('N') || !app.popup.popup_) return 75;
        auto& p=*app.popup.popup_;
        const auto window=p.window;
        const auto hides=p.hideCount;
        auto stable=[&] {
            return GetFocus()==app.edit && p.window==window && IsWindowVisible(window) && p.hideCount==hides;
        };
        auto click=[&](int button) {
            auto control=app.buttons[button];
            SendMessageW(control,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(8,8));
            if (!stable()) return false;
            SendMessageW(control,WM_LBUTTONUP,0,MAKELPARAM(8,8));
            return stable();
        };
        if (!stable()) return 76;
        const auto punctuation=app.session.chinesePunctuation();
        if (!click(5) || app.session.chinesePunctuation()==punctuation || !click(5)) return 77;
        app.action(CandidateWindow::preeditCommand);
        const auto left=p.origin.x;
        for (char c : std::string("IHAO")) {
            if (!press(c) || !stable() || p.origin.x!=left) return 78;
            for (int i=0;i<10;++i) app.present();
        }
        if (!click(4) || !app.session.emoji() || !click(4) || app.session.emoji()) return 79;
        if (!press(VK_SPACE) || app.text()!=L"你好" || IsWindowVisible(window)) return 80;
        if (!press('N') || p.window!=window || !IsWindowVisible(window) || p.hideCount!=hides+1) return 81;
        if (!press(VK_ESCAPE) || IsWindowVisible(window) || app.text()!=L"你好") return 82;
        return 0;
    }
    static int examples(App& app) {
        app.command(clear);
        if (app.session.inlineMode()) app.action(CandidateWindow::preeditCommand);
        if (int result=app.previewSmoke()) return result;
        if (!save(app,L"preview-090.png")) return 95;
        ShowWindow(app.window,SW_SHOW);
        SetActiveWindow(app.window);
        SetFocus(app.edit);
        if (!app.active || GetFocus()!=app.edit) return 96;
        const wchar_t* expected[]{L"好滴",L"😂",L"开会",L"张薇",L"你好"};
        constexpr unsigned selected[]{0,0,0,3,0};
        static_assert(std::size(expected)==std::size(samples));
        for (size_t i=0;i<std::size(samples);++i) {
            auto button=app.sampleButtons[i];
            SendMessageW(button,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(8,8));
            SendMessageW(button,WM_LBUTTONUP,0,MAKELPARAM(8,8));
            if (GetFocus()!=app.edit || !app.popup.popup_ || !IsWindowVisible(app.popup.popup_->window) ||
                app.text()!=(samples[i].kind==Example::chat?samples[i].keys:L"") || app.session.view().preedit!=samples[i].keys ||
                app.session.view().items.size()<=selected[i] ||
                app.session.view().items[selected[i]]!=expected[i]) return int(97+i);
            if (i==0 && !save(app,L"haodi-090.png")) return 101;
            if (i==1 && (!app.session.emoji() || !save(app,L"ve-090.png"))) return 102;
            if (app.chatDraft && !save(app,L"game-090.png")) return 117;
            if (!app.key(app.chatDraft ? VK_RETURN : '1'+selected[i],false,false,false,false,false) || app.session.composing() ||
                app.text()!=expected[i] || IsWindowVisible(app.popup.popup_->window)) return 103;
            app.command(clear);
        }
        if (!app.key('N',false,false,false,false,false)) return 104;
        app.command(firstSample);
        if (app.session.view().preedit!=L"n" || !app.key(VK_ESCAPE,false,false,false,false,false)) return 105;
        app.command(firstSample);
        app.action(CandidateWindow::preeditCommand);
        if (app.text()!=samples[0].keys || !app.key(VK_ESCAPE,false,false,false,false,false) ||
            !app.text().empty()) return 106;
        app.action(CandidateWindow::preeditCommand);
        for (auto code:{"YI4WAI","YI4WSI"}) {
            app.command(clear);
            for (auto key:std::string_view(code))
                if (!app.key(key,false,false,false,false,false)) return 107;
            const auto& v=app.session.view();
            if (app.text()!=L"意" || v.items.empty() || v.items.front()!=L"外" ||
                v.reading!=L"wai" || v.strikeLength!=(code[4]=='S')) return 108;
            if (!save(app,code[4]=='S' ? L"context-typo.png" : L"context.png")) return 109;
            if (!app.key(VK_SPACE,false,false,false,false,false) || app.text()!=L"意外") return 110;
        }
        auto enter=[&](std::string_view s) {
            for(auto key:s) if(!app.key(key,false,false,false,false,false)) return false;
            return true;
        };
        app.command(clear);
        if(!enter("NIHOSHIJIE") || !app.canEdit() || !app.key(VK_F2,false,false,false,false,false) ||
           !app.key(VK_HOME,false,false,false,false,false)) return 118;
        for(int i=0;i<3;++i) if(!app.key(VK_RIGHT,false,false,false,false,false)) return 119;
        if(!enter("A") || app.session.view().editCaret!=4 || !save(app,L"edit-090.png") ||
           !enter(" ") || app.text()!=L"你好世界" || app.canEdit()) return 120;
        app.command(clear);
        if(!enter("KAIHUI ") || !app.key(VK_OEM_PERIOD,false,false,false,false,false) ||
           !enter("JD") || app.session.view().items.size()<2 ||
           app.session.view().items[1]!=L"记得准时参加" || !save(app,L"dialogue-080.png")) return 111;
        if(!enter("2") || app.text()!=L"开会。记得准时参加") return 112;
        app.command(clear);
        if(!enter("GITH") || !save(app,L"english-080.png") || !enter("2") || app.text()!=L"GitHub") return 113;
        app.command(clear);
        if(!enter("ZHANGWEI")) return 114;
        app.action(Session::nameCommand);
        if(!app.session.view().names || !save(app,L"names-080.png")) return 115;
        app.command(clear);
        struct Example {const char *keys;const wchar_t *shot,*word;unsigned slot;};
        for(const auto& example:std::initializer_list<Example>{
                {"YI",L"ordinal-081.png",L"①",4},
                {"JIAHAO",L"plus-081.png",L"+",1},
                {"DEERTA",L"greek-081.png",L"Δ",1},
                {"VXHEART",L"emoji-081.png",L"❤️",0},
                {"VYXIAO",L"faces-081.png",L"(^_^)",0}}) {
            if(!enter(example.keys) || !save(app,example.shot) ||
               !app.key('1'+example.slot,false,false,false,false,false) ||
               app.text()!=example.word || app.session.composing()) return 116;
            app.command(clear);
        }
        if(!enter("V12") || !app.key(VK_OEM_PLUS,false,true,false,false,false) ||
           !enter("3") || !app.key('8',false,true,false,false,false) || !enter("2") ||
           !save(app,L"math-081.png") || !app.key(VK_RIGHT,false,false,false,false,false) ||
           !enter(" ") || app.text()!=L"12+3×2=18") return 117;
        app.command(clear);
        return 0;
    }
    static int run() {
        App app;
        if (!app.session.open(L"..\\baizhi.lex", L":disabled:") ||
            !app.create(GetModuleHandleW(nullptr))) return 1;
        if (int result = app.smoke()) return result;
        if (!save(app, L"empty.png")) return 2;
        auto press = [&](UINT key) {
            MSG m{};
            m.hwnd = app.edit;
            m.message = WM_KEYDOWN;
            m.wParam = key;
            return app.route(m);
        };
        for (char c : std::string("NIHAO")) if (!press(c)) return 3;
        if (!app.text().empty() || !save(app, L"typing.png")) return 4;
        if (!press(VK_SPACE) || !app.session.view().items.empty() || press(VK_TAB) ||
            !press(VK_OEM_PERIOD) || app.text() != L"你好。")
            return 5;
        if (!save(app, L"committed.png")) return 6;
        app.command(faces);
        if (!app.session.emoji() || !save(app, L"emoji.png")) return 7;
        app.command(clear);
        for (char c : std::string("SHOUDUAO")) if (!press(c)) return 52;
        if (!app.text().empty() || app.session.view().reading!=L"shou'dao" ||
            !save(app,L"shouduao-candidate.png")) return 53;
        app.action(CandidateWindow::preeditCommand);
        if (app.text()!=L"shoudao" || !save(app,L"shouduao-inline.png")) return 54;
        app.action(CandidateWindow::preeditCommand);
        if (!press(VK_ESCAPE)) return 55;
        for (char c : std::string("SJ")) if (!press(c)) return 56;
        if (!save(app,L"sj.png") || !press(VK_ESCAPE)) return 57;
        for (char c : std::string("LEISIZHEY")) if (!press(c)) return 58;
        if (!save(app,L"leisizhey.png")) return 59;
        for (std::wstring_view raw : {L"shouduao", L"leisizhey", L"nihap", L"beijng", L"nihoa"}) {
            if (!press(VK_ESCAPE)) return 60;
            for (wchar_t c : raw) if (!press('A' + c - 'a')) return 61;
            if (!saveCandidates(app,raw)) return 62;
        }
        if (int result=interact(app)) return result;
        if (int result=examples(app)) return result;
        App isolated;
        isolated.preview=true;
        if (!isolated.session.open(L"..\\baizhi.lex", L":disabled:") ||
            !isolated.create(GetModuleHandleW(nullptr))) return 94;
        return isolated.previewSmoke();
    }
};
} // namespace baizhi

int main() {
    const auto name=L"BaiZhi-IMC-Try.Private."+std::to_wstring(GetCurrentProcessId());
    HDESK original=GetThreadDesktop(GetCurrentThreadId());
    HDESK isolated=CreateDesktopW(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
    if (!isolated || !SetThreadDesktop(isolated)) return 83;
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return 8;
    const int result = baizhi::CandidateWindowTest::run();
    Gdiplus::GdiplusShutdown(token);
    if (!SetThreadDesktop(original)) return 84;
    CloseDesktop(isolated);
    std::printf("Trial preview result: %d\n", result);
    return result;
}
