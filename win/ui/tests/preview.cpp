// This standalone test builds the exact popup implementation in one translation unit.
// GDI+ is used only by the test to encode the DIB as a PNG.
#include "../candidate_window.cpp"
#include "../dictionary_launcher.hpp"
#include "../../../engine/emoji.hpp"
#include <gdiplus.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "UI check failed on line %d: %s\n", __LINE__, #expression); \
    std::exit(1); \
} } while (false)

namespace baizhi {
using menus::inCandidates;
using menus::inEditor;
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
        const auto original=p.view;
        CHECK(p.hit({p.header.left+2,p.header.top+4})==editHere);
        CHECK(p.rawOffset(p.header.left+p.canvas.width(L"ni'hao'",p.fonts.code))==5);
        p.view.editCaret=5;
        CHECK(!p.samePage(original,p.spelling));
        CHECK(p.layout(caret,144) && !p.compact() && p.reading()==L"nihaoshijie");
        CHECK(p.rawOffset(p.editGeometry().caret)==5);
        save(p,L"edit-150.png");
        p.view.inlineMode=true;
        p.view.preedit=std::wstring(96,L'w');
        for(auto pos:{0,18,47,95,96}) {
            p.view.editCaret=pos;
            CHECK(p.layout(caret,96) && !p.compact());
            const auto g=p.editGeometry();
            CHECK(g.caret>=g.afterLabel && g.caret<p.header.right && p.rawOffset(g.caret)==pos);
        }
        p.view=original;
        CHECK(p.layout(caret,144));
        CHECK(!p.emojiPainter);
        CHECK(p.hit({p.menu.left + 2, p.menu.top + 2}) == more);
        for (unsigned scheme : {1u,2u,3u}) {
            p.view.scheme=scheme;
            CHECK(p.layout(caret,144) && p.runCount==2 && p.runs[0].ink==Popup::schemeLabel);
            if (scheme==1) save(p,L"scheme.png");
        }
        p.view.scheme=0;
        CHECK(p.layout(caret,144) && p.runCount==1);
        HMENU list = p.makeMenu();
        CHECK(list && GetMenuItemCount(list) == 12);
        CHECK(GetMenuItemID(list, 7) == -CandidateWindow::statusCommand);
        CHECK(GetMenuItemID(list, 0) == 3 && GetMenuItemID(list, 1) == 4 &&
              GetMenuItemID(list, 2) == 5 && GetMenuItemID(list, 4) == 6);
        CHECK(GetMenuItemID(list, 6) == -CandidateWindow::dictionaryCommand);
        wchar_t caption[32]{};
        CHECK(GetMenuStringW(list, 6, caption, 32, MF_BYPOSITION) > 0);
        CHECK(std::wstring_view(caption) == L"个人词库…");
        CHECK(GetMenuStringW(list, 7, caption, 32, MF_BYPOSITION) > 0);
        CHECK(std::wstring_view(caption) == L"隐藏悬浮栏");
        CHECK(GetMenuItemID(list,10)==-Session::nameCommand);
        HMENU wordMenu=p.wordMenu(2);
        CHECK(wordMenu && p.commandFor(GetMenuItemID(wordMenu,0))==Session::pinCommand-2);
        CHECK(p.commandFor(GetMenuItemID(wordMenu,6))==Session::nameCommand);
        DestroyMenu(wordMenu);
        CHECK(GetMenuStringW(list, 11, caption, 32, MF_BYPOSITION) > 0);
        CHECK(std::wstring_view(caption)==L"输入设置…");
        CHECK(p.commandFor(GetMenuItemID(list,11))==CandidateWindow::settingsCommand);
        auto layouts=GetSubMenu(list,9);
        CHECK(layouts && GetMenuItemCount(layouts)==4);
        for (int i=0;i<4;++i) CHECK(p.commandFor(GetMenuItemID(layouts,i))==Session::schemeCommand-i);
        HMENU positions = GetSubMenu(list,8);
        CHECK(positions && GetMenuItemCount(positions)==2);
        CHECK((GetMenuState(positions,inCandidates,MF_BYCOMMAND)&MF_CHECKED)!=0);
        CHECK(p.commandFor(inCandidates)==0 && p.commandFor(inEditor)==-13);
        DestroyMenu(list);
        p.view.statusBarVisible = false;
        p.view.inlineMode = true;
        p.view.shiftEnabled = false;
        list = p.makeMenu();
        CHECK(GetMenuStringW(list,0,caption,32,MF_BYPOSITION)>0);
        CHECK(std::wstring_view(caption)==L"切换到英文");
        CHECK(GetMenuStringW(list, 7, caption, 32, MF_BYPOSITION) > 0);
        CHECK(std::wstring_view(caption) == L"显示悬浮栏");
        CHECK((GetMenuState(GetSubMenu(list,8),inEditor,MF_BYCOMMAND)&MF_CHECKED)!=0);
        CHECK(p.commandFor(inCandidates)==-13 && p.commandFor(inEditor)==0);
        p.view.statusBarVisible = true;
        DestroyMenu(list);
        CHECK(p.layout(caret,144) && p.compact() && p.reading().empty());
        CHECK(p.choices[4].right<p.back.left && p.choices[0].top<=p.menu.top);
        save(p,L"inline.png");
        p.spelling = CandidateWindow::Spelling::popup;
        CHECK(p.layout(caret,144) && !p.compact() && p.reading()==L"ni'hao'shi'jie");
        p.view.inlineMode = false;
        p.spelling = CandidateWindow::Spelling::inlineDraft;
        CHECK(p.layout(caret,144) && p.compact() && p.reading().empty());
        p.spelling = CandidateWindow::Spelling::preference;
        CHECK(p.layout(caret,144) && !p.compact());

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
        const LONG x=p.header.left+p.canvas.width(L"ni'hao",p.fonts.code);
        click({x-1,p.header.top,x+1,p.header.bottom},Session::caretCommand-5);
        for (int i = 0; i < 5; ++i) click(p.choices[i], i);
        click(p.back, none);
        click(p.forward, next);
        p.view.page = 1;
        click(p.back, prev);
        p.view = {L"", {L"😊", L"😂", L"😍", L"🥳", L"🤔"}, 0, 0, true, L"笑脸与心情", {}, {}};
        p.view.emoji = true;
        p.view.pageCount=3;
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
        p.scheduleColor(true);
        CHECK(!p.deferEmoji);
        p.view.emojiCommand=true;
        auto populate=[&](std::string_view query) {
            const auto icons=emoji_data::choose(query,0,nullptr);
            p.view.preedit=L"ve"+std::wstring(query.begin(),query.end());
            p.view.items.clear();
            for(auto& c:icons) {
                if(p.view.items.size()>=View::emojiSlots) break;
                p.view.items.push_back(c.text);
            }
            p.view.selected=0;
            p.view.pageCount=(int(icons.size())+View::emojiSlots-1)/View::emojiSlots;
            p.view.hasNext=p.view.pageCount>1;
            p.hover=none;
        };
        populate("");
        for(auto dpi:{96u,120u,144u,168u,192u,240u}) {
            CHECK(p.layout(caret,dpi) && p.count==View::emojiSlots);
            CHECK(p.choices.front().bottom<p.choices[View::columns].top);
            p.hover=6;
            CHECK(p.hoveredEmojiName()==L"比心");
            p.hover=none;
            CHECK(p.hoveredEmojiName().empty());
            for(int i=0;i<p.count;++i) click(p.choices[i],i);
            for(int i=0;i<View::emojiGroups;++i) click(p.tabs[i],Session::emojiGroupCommand-i);
            CHECK(p.paint());
            if(dpi==96) save(p,L"ve-100.png");
            if(dpi==144) save(p,L"ve.png");
        }
        action=none;
        SendMessageW(p.window,WM_MOUSEWHEEL,MAKEWPARAM(0,-60),0);
        CHECK(action==none);
        SendMessageW(p.window,WM_MOUSEWHEEL,MAKEWPARAM(0,-60),0);
        CHECK(action==next);
        p.pal=palette(true);
        p.view.selected=17;
        p.hover=11;
        CHECK(p.layout(caret,144));
        save(p,L"ve-dark.png");
        p.pal=palette(false);
        populate("heart");
        CHECK(p.layout(caret,144));
        save(p,L"ve-search.png");
        populate("xiaoku");
        CHECK(p.layout(caret,144) && p.count==1);
        p.hover=1;
        CHECK(p.hoveredEmojiName().empty());
        click(p.choices[1],none);
        populate("xxxxx");
        CHECK(p.layout(caret,144));
        click(p.choices[0],none);
        save(p,L"ve-empty.png");
        p.hover=none;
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
        // Long alternatives can share every character except a homophone
        // far beyond the part that fits in the old horizontal strip.
        p.view={};
        p.view.preedit=L"jintianxiawukaiwanhuiyihoumafannibahuiyijiyaofageiworanhouzaitongzhidajiamingtianjixukaihuideshijian";
        p.view.reading=L"jin'tian'xia'wu'kai'wan'hui'yi'hou'ma'fan'ni'ba'hui'yi'ji'yao'fa'gei'wo'ran'hou'zai'tong'zhi'da'jia'ming'tian'ji'xu'kai'hui'de'shi'jian";
        p.view.items={
            L"今天下午开完会以后麻烦你把会议纪要发给我然后再通知大家明天继续开会的时间",
            L"今天下午开完会以后麻烦你把会议纪要发给我然后再通知大家明天继续开会的实践",
            L"今天下午开完会以后麻烦你把会议纪要发给我然后再通知大家明天继续开会的事件",
            L"今天下午开完会以后麻烦你把会议纪要发给我然后再通知大家明天继续开会的十件",
            L"今天下午开完会以后麻烦你把会议纪要发给我然后再通知大家明天继续开会的世间"
        };
        p.view.hasNext=true;
        p.work={0,0,1280,800};
        for(auto dpi:{96u,120u,144u,168u,192u,240u}) {
            CHECK(p.arrange(caret,dpi) && p.stacked && p.sentenceMode && p.clipReading && p.readingTail);
            CHECK(p.rawOffset(p.header.right-1)==int(p.view.preedit.size()));
            for(int i=0;i<p.count;++i) {
                auto& line=p.excerpts[i];
                CHECK(line.last==int(p.view.items[i].size()));
                CHECK(!i || (line.end>line.begin && line.begin>=line.first));
                if(i) CHECK(p.choices[i-1].bottom<p.choices[i].top);
                click(p.choices[i],i);
            }
            click(p.forward,next);
            if(dpi==96) save(p,L"long-100.png");
            p.view.inlineMode=true;
            CHECK(p.arrange(caret,dpi) && p.compact() && p.choices[0].right<p.back.left);
            CHECK(p.hit({p.menu.left+2,p.menu.top+2})==more);
            if(dpi==96) {
                CHECK(!p.stacked);
                save(p,L"long-inline.png");
            }
            p.view.inlineMode=false;
        }
        p.pal=palette(true);
        p.view.selected=3;
        p.view.items[2][4]=L'看';
        p.work={0,0,480,720};
        CHECK(p.arrange(caret,120) && p.canScroll && p.stacked);
        save(p,L"long-narrow.png");
        CHECK(p.excerpts[2].first<=4 && p.excerpts[2].last>4);
        SendMessageW(p.window,WM_MOUSEWHEEL,MAKEWPARAM(0,WHEEL_DELTA),0);
        CHECK(p.scrollStart>=0);
        for(int i=0;i<16;++i) SendMessageW(p.window,WM_MOUSEWHEEL,MAKEWPARAM(0,WHEEL_DELTA),0);
        CHECK(p.excerpts[0].first==0);
        for(int i=0;i<16;++i) SendMessageW(p.window,WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),0);
        CHECK(p.excerpts[0].last==int(p.view.items[0].size()));
        p.view.preedit+=p.view.preedit;
        p.view.preedit.resize(192);
        for(int at:{0,9,94,146,190,192}) {
            p.view.editCaret=at;
            CHECK(p.arrange(caret,120));
            const auto g=p.editGeometry();
            CHECK(g.caret>=g.afterLabel && g.caret<p.header.right && p.rawOffset(g.caret)==at);
            if(at==146) save(p,L"long-edit.png");
        }
        p.view.editCaret=-1;
        for(bool compact:{false,true}) for(int width:{320,480,720}) for(unsigned dpi:{96u,144u,192u}) {
            p.view.inlineMode=compact;
            p.work={0,0,width,360};
            CHECK(p.arrange({width/2,165,width/2+1,190},dpi));
            CHECK(p.origin.x>=0 && p.origin.x+p.size.cx<=width &&
                  p.origin.y>=0 && p.origin.y+p.size.cy<=360);
            for(int i=0;i<p.count;++i) {
                RECT r=p.choices[i],overlap{};
                CHECK(r.right-r.left>=p.px(30)+p.fonts.hanWidth);
                CHECK(!IntersectRect(&overlap,&r,&p.menu));
                CHECK(!IntersectRect(&overlap,&r,&p.back));
                CHECK(!IntersectRect(&overlap,&r,&p.forward));
                for(int j=0;j<i;++j) CHECK(!IntersectRect(&overlap,&r,&p.choices[j]));
                click(r,i);
            }
            if(width==480 && !compact && dpi==144) save(p,L"long-small.png");
        }
        CHECK(!IsWindowVisible(p.window));
    }

    // Use the same window across repeated layout callbacks, caret changes,
    // transient missing caret information, page changes and emoji redraws.
    static void typing() {
        CandidateWindow host;
        RECT caret{160,120,161,146};
        int selected=none;
        auto receive=[](void* context,int command) { *static_cast<int*>(context)=command; };
        View v{L"nihao",{L"你好",L"你",L"拟",L"尼",L"泥"},0,0,true,L"ni'hao",{},{}};
        host.show(caret,v,receive,&selected);
        auto& p = *host.popup_;
        const HWND window = p.window;
        const auto bitmap = p.canvas.bitmap;
        const auto pos = MAKELPARAM(p.choices[1].left+3,p.choices[1].top+3);
        CHECK(IsWindowVisible(window) && GetForegroundWindow()!=window);
        SendMessageW(window,WM_MOUSEMOVE,0,pos);
        SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,pos);
        CHECK(p.hover==1 && p.pressed==1);
        const auto start=std::chrono::steady_clock::now();
        for (int i=0;i<1000;++i) host.show(caret,v,receive,&selected);
        std::printf("1000 unchanged candidate updates: %.3f ms\n",
                    std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
        CHECK(p.hover==1 && p.pressed==1 && p.canvas.bitmap==bitmap && p.hideCount==0);
        SendMessageW(window,WM_LBUTTONUP,0,pos);
        CHECK(selected==1);
        const auto before=p.origin;
        OffsetRect(&caret,10,0);
        host.show(caret,v,receive,&selected);
        CHECK(p.origin.x==before.x+10 && p.origin.y==before.y && p.canvas.bitmap==bitmap);
        host.show({},v,receive,&selected);
        CHECK(EqualRect(&p.anchor,&caret) && IsWindowVisible(window));
        const auto width=p.size.cx, height=p.size.cy;
        v.items[0]=L"你";
        host.show(caret,v,receive,&selected);
        CHECK(p.size.cx==width && p.size.cy==height && p.canvas.bitmap==bitmap);
        v.items.clear();
        host.show(caret,v,receive,&selected);
        CHECK(p.size.cy==height && !p.count && IsWindowVisible(window));
        v.emoji=true;
        v.items={L"😀",L"🥳",L"😅",L"😆",L"😂"};
        host.show(caret,v,receive,&selected);
        CHECK(p.deferEmoji);
        SendMessageW(window,WM_TIMER,colorTimer,0);
        CHECK(p.emojiPainter && !p.deferEmoji);
        auto painter=p.emojiPainter.get();
        v.selected=1;
        host.show(caret,v,receive,&selected);
        CHECK(p.emojiPainter.get()==painter && !p.deferEmoji);
        CHECK(p.window==window && IsWindowVisible(window) && p.hideCount==0);
        host.hide();
        host.hide();
        CHECK(!IsWindowVisible(window) && p.hideCount==1);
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
                for (int i=0;i<p.count;++i) {
                    auto r=p.choices[i];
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
        constexpr auto directory = LR"(C:\Program Files\BaiZhi-IMC\)";
        CHECK(dictionaryDirectory(LR"(C:\Program Files\BaiZhi-IMC\BaiZhi-IMC-Try.exe)", false) == directory);
        CHECK(dictionaryDirectory(LR"(C:\Program Files\BaiZhi-IMC\BaiZhi-IMC.dll)", false) == directory);
        CHECK(dictionaryDirectory(LR"(C:\Program Files\BaiZhi-IMC\x86\BaiZhi-IMC.dll)", true) == directory);
        CHECK(dictionaryDirectory(LR"(C:\Program Files\BaiZhi-IMC\other\BaiZhi-IMC.dll)", true).empty());
        CHECK(dictionaryDirectory(LR"(.\BaiZhi-IMC-Try.exe)", false).empty());
        previews();
        typing();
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
} // namespace baizhi

int main() {
    const auto name=L"BaiZhiPopup.Private."+std::to_wstring(GetCurrentProcessId());
    HDESK original=GetThreadDesktop(GetCurrentThreadId());
    HDESK desktop=CreateDesktopW(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
    CHECK(desktop && SetThreadDesktop(desktop));
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    CHECK(Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok);
    baizhi::CandidateWindowTest::run();
    Gdiplus::GdiplusShutdown(token);
    CHECK(SetThreadDesktop(original));
    CloseDesktop(desktop);
}
