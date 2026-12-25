#ifndef WINVER
#define WINVER 0x0A00
#endif
#include "candidate_window.hpp"
#include "popup_menu.hpp"
#include "emoji_painter.hpp"
#include "../../engine/emoji_catalog.hpp"

#include <baizhi/session.hpp>
#include <windowsx.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <string_view>
#include <vector>

namespace baizhi {
namespace {
constexpr int prev = -1, next = -2, category = -7, closeEmoji = -8, more = -9, none = -10, editHere = -15;
constexpr UINT_PTR noticeTimer = 1, colorTimer = 2, releaseTimer = 3;
using Color = std::uint32_t; // 0xRRGGBB

bool emojiGlyph(std::wstring_view s) {
    if (s.empty()) return false;
    const auto first = s.front();
    return (first >= 0xd83c && first <= 0xd83e) || (first >= 0x2600 && first <= 0x27bf) ||
           (s.size() >= 2 && s[1] == 0xfe0f);
}

struct Colors {
    Color card, edge, ink, hint, accent, selected, hover, disabled;
    bool dark;
};

Color fromSystem(int index) {
    const auto c = GetSysColor(index);
    return RGB(GetBValue(c), GetGValue(c), GetRValue(c));
}

Colors palette(bool dark) {
    if (dark) {
        return {0x252528, 0x49494D, 0xF4F4F7, 0xB2B3BC, 0x93C8FF,
                0x1D416B, 0x36363B, 0x5D5D64, true};
    }
    return {0xFCFCFE, 0xDDDDE3, 0x18191E, 0x626570, 0x005DC8,
            0xE2EFFF, 0xEFF0F4, 0xC1C3CB, false};
}

Colors colors() {
    HIGHCONTRASTW hc{};
    hc.cbSize = sizeof hc;
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) &&
        (hc.dwFlags & HCF_HIGHCONTRASTON)) {
        return {fromSystem(COLOR_WINDOW), fromSystem(COLOR_WINDOWTEXT),
                fromSystem(COLOR_WINDOWTEXT), fromSystem(COLOR_WINDOWTEXT),
                fromSystem(COLOR_HIGHLIGHTTEXT), fromSystem(COLOR_HIGHLIGHT),
                fromSystem(COLOR_WINDOW), fromSystem(COLOR_GRAYTEXT), false};
    }
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return palette(!light);
}

Color blend(Color a, Color b, float t) {
    const auto k = static_cast<unsigned>(std::clamp(t, 0.f, 1.f) * 256.f);
    const auto mix = [&](Color mask) {
        return ((((a & mask) * (256 - k)) + ((b & mask) * k)) >> 8) & mask;
    };
    return mix(0xff00ff) | mix(0x00ff00);
}

// Keep one top-down DIB. Only the rounded ends of each scanline need per-pixel work.
struct Surface {
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap{};
    HGDIOBJ original{};
    Color* pixels{};
    int stride{}, rows{};
    std::vector<Color> corner;
    int extent{};
    Color cachedCard{}, cachedEdge{};
    bool cachedDark{};

    ~Surface() {
        if (original) SelectObject(dc, original);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
    }

    bool fit(int width, int height) {
        if (!dc) return false;
        if (width <= stride && height <= rows) return true;
        BITMAPINFO info{};
        auto& h = info.bmiHeader;
        h.biSize = sizeof h;
        // Keep the larger dimension when switching between the compact and
        // two-row presentations. Otherwise alternating shapes churn bitmaps.
        h.biWidth = std::max(stride, (width + 63) & ~63);
        h.biHeight = -std::max(rows,height);
        h.biPlanes = 1;
        h.biBitCount = 32;
        h.biCompression = BI_RGB;
        void* data{};
        auto replacement = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &data, nullptr, 0);
        if (!replacement) return false;
        auto old = SelectObject(dc, replacement);
        if (!old) {
            DeleteObject(replacement);
            return false;
        }
        if (bitmap) DeleteObject(bitmap);
        else original = old;
        bitmap = replacement;
        pixels = static_cast<Color*>(data);
        stride = h.biWidth;
        rows = -h.biHeight;
        return true;
    }

    template<class Paint>
    void rounded(RECT r, int radius, int spread, Paint paint) {
        radius = std::min<int>({radius, int(r.right - r.left) / 2, int(r.bottom - r.top) / 2});
        const int left = r.left + radius, right = r.right - radius;
        for (int y = r.top - spread; y < r.bottom + spread; ++y) {
            const float dy = std::max({0.f, r.top + radius - y - .5f,
                                       y + .5f - (r.bottom - radius)});
            Color* line = pixels + y * stride;
            std::fill(line + left, line + right, paint(dy - radius));
            for (int i = 0; i < radius + spread; ++i) {
                const float dx = i + .5f;
                line[left - i - 1] = line[right + i] = paint(std::sqrt(dx * dx + dy * dy) - radius);
            }
        }
    }

    void card(RECT r, int radius, int spread, float scale, const Colors& pal) {
        auto shade = [&](float d) {
            if (d <= -.5f) return 0xff000000u | blend(pal.card, pal.edge, d + scale + .5f);
            const float a = 1.f - std::max(0.f, d) / spread;
            const float shadow = a > 0 ? a * a * (pal.dark ? .42f : .125f) : 0.f;
            const float coverage = std::max(0.f, .5f - d);
            const auto alpha = static_cast<Color>(255 * (coverage + (1.f - coverage) * shadow));
            return (alpha << 24) | blend(0, pal.edge, coverage);
        };
        // All card sizes share one corner and straight edges. Reuse the small
        // corner tile when only the contents and the popup width change.
        if (extent != radius + spread || cachedCard != pal.card ||
            cachedEdge != pal.edge || cachedDark != pal.dark) {
            extent = radius + spread;
            cachedCard = pal.card;
            cachedEdge = pal.edge;
            cachedDark = pal.dark;
            corner.resize((extent+1)*(extent+1));
            for (int y=0; y<=extent; ++y) {
                const float dy = std::max(0.f, extent-y-.5f);
                for (int x=0; x<=extent; ++x) {
                    const float dx = std::max(0.f, extent-x-.5f);
                    corner[y*(extent+1)+x] = shade(std::sqrt(dx*dx+dy*dy)-radius);
                }
            }
        }
        const int w = r.right+spread, h = r.bottom+spread;
        for (int y=0; y<h; ++y) {
            auto* line = pixels + y*stride;
            auto* ends = corner.data() + std::min({y,h-1-y,extent})*(extent+1);
            std::copy_n(ends,extent,line);
            std::fill(line+extent,line+w-extent,ends[extent]);
            std::reverse_copy(ends,ends+extent,line+w-extent);
        }
    }

    void pill(RECT r, int radius, Color fill, Color background) {
        rounded(r, radius, 0, [&](float d) {
            return 0xff000000u | blend(background, fill, .5f - d);
        });
    }

    void label(std::wstring_view s, RECT r, HFONT font, Color color, UINT format = DT_CENTER) {
        if (s.empty() || IsRectEmpty(&r)) return;
        SelectObject(dc, font);
        SetTextColor(dc, RGB((color >> 16) & 255, (color >> 8) & 255, color & 255));
        DrawTextW(dc, s.data(), static_cast<int>(s.size()), &r,
                  DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | format);
    }

    int width(std::wstring_view s, HFONT font) {
        if (s.empty()) return 0;
        const auto previous = SelectObject(dc, font);
        SIZE size{};
        GetTextExtentPoint32W(dc, s.data(), static_cast<int>(s.size()), &size);
        SelectObject(dc, previous);
        return size.cx;
    }

    void text(std::wstring_view s, RECT r, int height, Color color, int x) {
        if (s.empty() || IsRectEmpty(&r)) return;
        SetTextColor(dc,RGB((color>>16)&255,(color>>8)&255,color&255));
        ExtTextOutW(dc,x,(r.top+r.bottom-height)/2,ETO_CLIPPED,&r,
                    s.data(),static_cast<UINT>(s.size()),nullptr);
    }

    void finishText(RECT r, int inset) {
        // GDI zeroes alpha in text runs. Restore just the fully opaque interior.
        GdiFlush();
        InflateRect(&r, -inset, -inset);
        for (int y = r.top; y < r.bottom; ++y) {
            Color* line = pixels + y * stride;
            for (int x = r.left; x < r.right; ++x) line[x] |= 0xff000000u;
        }
    }
};

struct Fonts {
    HFONT word{}, code{}, number{}, arrow{}, emoji{}, tab{};
    int dpi{}, wordHeight{}, numberHeight{}, digitWidth{}, hanWidth{}, codeHeight{}, arrowHeight{};
    int leftArrow{},rightArrow{};
    int px(int n) const { return MulDiv(n, dpi, 96); }
    void clear() {
        for (auto f : {word, code, number, arrow, emoji, tab}) if (f) DeleteObject(f);
        emoji = tab = nullptr;
    }
    ~Fonts() { clear(); }
    void update(int resolution, HDC dc) {
        if (dpi == resolution) return;
        clear();
        dpi = resolution;
        auto make = [&](int size, int weight, const wchar_t* face) {
            return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_DONTCARE, face);
        };
        word = make(18, FW_NORMAL, L"Microsoft YaHei UI");
        code = make(16, FW_MEDIUM, L"Segoe UI");
        number = make(12, FW_MEDIUM, L"Segoe UI");
        arrow = make(24, FW_NORMAL, L"Segoe UI");
        auto measure = [&](HFONT f, wchar_t c, int& w, int& h) {
            auto old = SelectObject(dc, f);
            SIZE size{};
            GetTextExtentPoint32W(dc,&c,1,&size);
            SelectObject(dc,old);
            w = size.cx;
            h = size.cy;
        };
        measure(word,L'中',hanWidth,wordHeight);
        measure(number,L'1',digitWidth,numberHeight);
        int unused{};
        measure(code,L'a',unused,codeHeight);
        measure(arrow,L'‹',leftArrow,arrowHeight);
        measure(arrow,L'›',rightArrow,arrowHeight);
    }
    HFONT emojiFont() {
        if (!emoji) emoji = CreateFontW(-px(22), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
            DEFAULT_PITCH, L"Segoe UI Emoji");
        return emoji;
    }
    HFONT tabFont() {
        if (!tab) tab=CreateFontW(-px(13),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
            DEFAULT_PITCH,L"Microsoft YaHei UI");
        return tab;
    }
};
} // namespace

struct CandidateWindow::Popup {
    HWND window{};
    HINSTANCE module{};
    ATOM atom{};
    Fonts fonts;
    Surface canvas;
    std::unique_ptr<EmojiPainter> emojiPainter;
    Colors pal = colors();
    RECT panel{}, header{}, back{}, forward{}, menu{}, close{}, group{}, anchor{}, work{};
    std::array<RECT, View::emojiSlots> choices{};
    std::array<RECT, View::emojiGroups> tabs{};
    RECT grid{}, pages{};
    int wheel{};
    std::array<int, 5> wordWidths{};
    std::array<bool, 5> glyph{};
    POINT origin{};
    SIZE size{};
    View view;
    int count{}, hover = none, pressed = none;
    bool clipReading{}, notice{}, deferEmoji{}, releasePending{};
    bool stacked{},sentenceMode{},canScroll{};
    int scrollStart=-1,tailX{};
    size_t readingTail{};
    // The committed strings and their slots stay untouched. Only the part
    // shown in the popup can move when a line is too wide for this monitor.
    struct Excerpt {
        int first{},last{},begin{},end{};
        bool han{};
    };
    std::array<Excerpt,View::columns> excerpts{};
    Spelling spelling{};
    int hintWidth{};
    unsigned hideCount{};
    void (*callback)(void*, int){};
    void* context{};

    ~Popup() {
        if (window) DestroyWindow(window);
        if (atom) UnregisterClassW(MAKEINTATOM(atom), module);
    }

    bool create() {
        if (window) return true;
        if (!atom) {
            const wchar_t* prefix = notice ? L"BaiZhi-IMC.Notice." : L"BaiZhi-IMC.Candidate.";
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                    prefix, &module)) return false;
            // Each instance owns its class so a DLL unload never leaves a stale wndproc.
            wchar_t name[64];
            std::swprintf(name, std::size(name), L"%ls%p", prefix, static_cast<void*>(this));
            WNDCLASSW wc{};
            wc.lpfnWndProc = proc;
            wc.hInstance = module;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = name;
            atom = RegisterClassW(&wc);
            if (!atom) return false;
        }
        window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TOPMOST |
                                 (notice ? WS_EX_TRANSPARENT : 0),
                                 MAKEINTATOM(atom), L"", WS_POPUP, 0, 0, 0, 0, nullptr,
                                 nullptr, module, this);
        return window != nullptr;
    }

    int px(int n) const { return fonts.px(n); }

    bool compact() const {
        return !notice && !view.emoji && view.editCaret<0 && (spelling==Spelling::inlineDraft ||
               (spelling==Spelling::preference && view.inlineMode));
    }
    std::wstring_view reading() const {
        if (compact()) return {};
        if(view.editCaret>=0) return view.preedit;
        if (!view.emoji && !view.markedReading.empty()) return view.markedReading;
        return view.reading.empty() ? view.preedit : view.reading;
    }
    bool samePage(const View& next, Spelling location) const {
        return spelling == location && view.editCaret==next.editCaret && view.emoji == next.emoji && view.inlineMode == next.inlineMode &&
            view.scheme == next.scheme && view.page == next.page && view.hasNext == next.hasNext &&
            view.pageCount==next.pageCount && view.emojiGroup==next.emojiGroup &&
            view.emojiCommand==next.emojiCommand &&
            view.selected == next.selected && view.preedit == next.preedit && view.reading == next.reading &&
            view.items == next.items && view.markedReading == next.markedReading &&
            view.tools==next.tools && view.temporary==next.temporary &&
            view.suggestion==next.suggestion && view.names==next.names && view.continuation==next.continuation &&
            view.strikeStart == next.strikeStart && view.strikeLength == next.strikeLength &&
            view.insertStart == next.insertStart && view.insertLength == next.insertLength;
    }

    enum Ink { normal, removed, added, schemeLabel };
    struct Run { std::wstring_view text; Ink ink; int width; };
    std::array<Run, 6> runs{};
    int runCount{}, runWidth{};

    void layoutReading() {
        runCount = runWidth = 0;
        auto append = [&](std::wstring_view s, Ink ink) {
            if (s.empty() || runCount >= int(runs.size())) return;
            const int width = ink==schemeLabel ? canvas.width(s,fonts.number) + px(10)
                : canvas.width(s, fonts.code) + (ink==removed ? 2*px(1) : 0);
            runs[runCount++] = {s,ink,width};
            runWidth += width;
        };
        if (!notice && view.editCaret>=0 && view.editable()) {
            append(L"编辑  F2",schemeLabel);
            append(view.preedit,normal);
            runWidth+=px(10);
            return;
        }
        if (!notice && !view.emoji) {
            switch (view.scheme) {
                case 1: append(L"小鹤",schemeLabel); break;
                case 2: append(L"自然码",schemeLabel); break;
                case 3: append(L"五笔",schemeLabel); break;
            }
        }
        const int prefix = runCount;
        if (view.emoji || view.markedReading.empty()) {
            append(reading(),normal);
        } else {
            const std::wstring_view marked = view.markedReading;
            auto span = [&](int start, int length) -> std::wstring_view {
                return start >= 0 && length > 0 && size_t(start) < marked.size()
                    ? marked.substr(start,length) : std::wstring_view{};
            };
            auto old = span(view.strikeStart,view.strikeLength);
            auto replacement = span(view.insertStart,view.insertLength);
            if (compact()) {
                // The editor already shows the corrected spelling, so show only the edit.
                append(old,removed);
                if (replacement.empty() && !old.empty()) append(L" 多按",normal);
                else {
                    append(old.empty() ? L"补入 " : L" → ",normal);
                    append(replacement,added);
                }
            } else {
                size_t i = 0;
                while (i < marked.size()) {
                    auto ink = [&](size_t j) {
                        if (!old.empty() && j-size_t(view.strikeStart) < old.size()) return removed;
                        if (!replacement.empty() && j-size_t(view.insertStart) < replacement.size()) return added;
                        return normal;
                    };
                    const auto kind = ink(i);
                    size_t first = i++;
                    while (i < marked.size() && ink(i)==kind) ++i;
                    append(marked.substr(first,i-first),kind);
                }
            }
        }
        if (compact() && !count && runCount==prefix) append(L"暂无候选",normal);
    }

    struct EditGeometry {int afterLabel,origin,caret;};
    void fitReading() {
        readingTail=0;
        if(!clipReading || view.editCaret>=0 || !view.editable() || view.names ||
            runCount!=1 || runs[0].ink!=normal || compact()) return;
        auto text=reading();
        const int room=header.right-header.left-canvas.width(L"…",fonts.code)-px(4);
        if(room<px(40)) return;
        size_t a=0,b=text.size();
        while(a<b) {
            const auto mid=a+(b-a)/2;
            if(canvas.width(text.substr(mid),fonts.code)>room) a=mid+1;
            else b=mid;
        }
        if(a && text[a-1]!=L'\'') {
            auto cut=text.find(L'\'',a);
            if(cut!=text.npos && cut+5<text.size()) a=cut+1;
        }
        readingTail=a;
        tailX=header.right-canvas.width(text.substr(a),fonts.code);
    }
    EditGeometry editGeometry() {
        int mid=header.left+std::min<int>(runs[0].width,std::max(0L,(header.right-header.left)/2));
        int area=std::max(0L,header.right-mid-2*px(3));
        int before=canvas.width(std::wstring_view(view.preedit).substr(0,view.editCaret),fonts.code);
        int shift=std::clamp(before-area/2,0,std::max(0,runs[1].width-area));
        int origin=mid+px(3)-shift;
        return {mid,origin,origin+before};
    }

    void drawEditing() {
        auto g=editGeometry();
        const int y=(header.top+header.bottom)/2;
        RECT badge{header.left,y-px(10),g.afterLabel-px(3),y+px(10)};
        canvas.pill(badge,px(5),pal.selected,pal.card);
        canvas.label(runs[0].text,badge,fonts.number,pal.accent);
        RECT line{g.afterLabel,header.top,header.right,header.bottom};
        SelectObject(canvas.dc,fonts.code);
        canvas.text(view.preedit,line,fonts.codeHeight,pal.ink,g.origin);
        RECT bar{g.caret,y-px(10),g.caret+std::max(1,px(2)),y+px(10)};
        SetBkColor(canvas.dc,RGB((pal.accent>>16)&255,(pal.accent>>8)&255,pal.accent&255));
        ExtTextOutW(canvas.dc,0,0,ETO_OPAQUE,&bar,nullptr,0,nullptr);
    }

    // Translate a click in the rendered spelling back to a raw input offset.
    // Auto-inserted separators and correction hints are display-only.
    int rawOffset(int x) {
        auto shown=reading();
        if(view.editCaret>=0) x-=editGeometry().origin;
        else if(readingTail) x-=tailX;
        else x-=clipReading ? header.right-runWidth:header.left;
        size_t left=readingTail,right=shown.size();
        while(left<right) {
            auto mid=left+(right-left)/2;
            auto a=canvas.width(shown.substr(readingTail,mid-readingTail),fonts.code);
            auto b=canvas.width(shown.substr(readingTail,mid-readingTail+1),fonts.code);
            if(x<(a+b)/2) right=mid;else left=mid+1;
        }
        if(view.editCaret>=0) return int(left);
        size_t raw=0;
        for(size_t i=0;i<left && raw<view.preedit.size();++i) {
            if(view.insertStart>=0 && i>=size_t(view.insertStart) &&
                  i<size_t(view.insertStart+view.insertLength)) continue;
            if(view.preedit[raw]==shown[i]) ++raw;
        }
        return int(raw);
    }

    void drawReading() {
        if (!runCount) return;
        if (notice) return canvas.label(reading(),header,fonts.code,pal.accent);
        if (view.editCaret>=0 && view.editable()) return drawEditing();
        if(readingTail) {
            SelectObject(canvas.dc,fonts.code);
            canvas.text(L"…",header,fonts.codeHeight,pal.hint,tailX-canvas.width(L"…",fonts.code)-px(4));
            return canvas.text(reading().substr(readingTail),header,fonts.codeHeight,pal.hint,tailX);
        }
        // Ordinary pinyin already has a measured width and no formatting.
        // Avoid a second DrawText layout on every keystroke.
        if (runCount==1 && !clipReading && runs[0].ink==normal && fonts.codeHeight &&
            std::all_of(runs[0].text.begin(),runs[0].text.end(),[](wchar_t c){return c<128;})) {
            SelectObject(canvas.dc,fonts.code);
            return canvas.text(runs[0].text,header,fonts.codeHeight,pal.hint,header.left);
        }
        int left = clipReading ? header.right-runWidth : header.left;
        const int saved = clipReading ? SaveDC(canvas.dc) : 0;
        if (saved) IntersectClipRect(canvas.dc,header.left,header.top,header.right,header.bottom);
        for (int i=0; i<runCount; ++i) {
            const auto& part = runs[i];
            const int inset = part.ink==removed ? px(1) : 0;
            RECT r{left+inset,header.top,left+part.width-inset+px(1),header.bottom};
            const Color color = part.ink == removed ? (pal.dark ? 0xFFA098 : 0xD5645D) :
                                part.ink == added ? pal.accent : pal.hint;
            canvas.label(part.text,r,part.ink==schemeLabel ? fonts.number : fonts.code,color,DT_LEFT);
            if (part.ink == removed) {
                const int y = (r.top+r.bottom)/2 + px(1);
                RECT line{left+inset,y,left+part.width-inset,y+std::max(1,px(1))};
                SetBkColor(canvas.dc,pal.dark ? RGB(255,144,136) : RGB(193,52,48));
                ExtTextOutW(canvas.dc,0,0,ETO_OPAQUE,&line,nullptr,0,nullptr);
            }
            left += part.width;
        }
        if (saved) RestoreDC(canvas.dc,saved);
    }

    static bool workArea(RECT caret, RECT& bounds) {
        const auto monitor = MonitorFromRect(&caret, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{};
        info.cbSize = sizeof info;
        if (!GetMonitorInfoW(monitor, &info)) return false;
        bounds = info.rcWork;
        return true;
    }

    // Keep the card in the work area and flip above the caret near the taskbar.
    POINT position(RECT caret) const {
        const auto x = std::clamp<LONG>(caret.left - panel.left - px(15), work.left,
                                        std::max(work.left, work.right - size.cx));
        const LONG below = caret.bottom + px(6) - panel.top;
        const LONG above = caret.top - px(6) - size.cy + panel.top;
        const bool preferAbove = notice ? above >= work.top : below + size.cy > work.bottom;
        return {x,std::clamp(preferAbove ? above : below, work.top,
                             std::max(work.top,work.bottom-size.cy))};
    }

    bool layoutEmoji() {
        // Keep the same grid and pointer targets on sparse last pages and
        // while searching. Only a real cell can commit text.
        const int margin=px(12),w=px(392),h=px(278),pad=px(8);
        count=std::min(View::emojiSlots,int(view.items.size()));
        size={w+2*margin,h+2*margin};
        panel={margin,margin,margin+w,margin+h};
        int right=panel.right-pad;
        auto button=[&](int width) {
            const int end=right;
            right-=px(width);
            return RECT{right,panel.top+px(6),end,panel.top+px(34)};
        };
        close=button(28);
        menu=button(28);
        forward=button(26);
        pages=button(44);
        back=button(26);
        group={panel.left+pad,close.top,panel.left+px(46),close.bottom};
        header={group.right+px(6),close.top,back.left-px(4),close.bottom};
        grid={panel.left+pad,panel.top+px(40),panel.right-pad,panel.bottom-px(42)};
        auto column=[&](int col,int n){return grid.left+(grid.right-grid.left)*col/n;};
        auto row=[&](int n){return grid.top+(grid.bottom-grid.top)*n/View::emojiRows;};
        for(int i=0;i<View::emojiSlots;++i) {
            int x=i%View::columns,y=i/View::columns;
            choices[i]={column(x,View::columns)+px(1),row(y)+px(1),
                        column(x+1,View::columns)-px(1),row(y+1)-px(1)};
        }
        for(int i=0;i<View::emojiGroups;++i)
            tabs[i]={column(i,View::emojiGroups)+px(1),grid.bottom+px(7),
                     column(i+1,View::emojiGroups)-px(1),panel.bottom-px(7)};
        origin=position(anchor);
        return canvas.fit(size.cx,size.cy);
    }

    // Prefer the first point that distinguishes a candidate from its
    // neighbours. A shared window keeps nearby changes vertically aligned.
    void fitSentences() {
        if(!sentenceMode) return;
        const auto& base=view.items[0];
        int from=int(base.size()),to=0;
        for(int i=0;i<count;++i) {
            auto& line=excerpts[i];
            const auto& word=view.items[i];
            line.first=line.begin=0;
            line.last=int(word.size());
            line.end=0;
            if(!i || !line.han || !excerpts[0].han || word.size()*2<base.size()) continue;
            int a=0,b=line.last,c=int(base.size());
            while(a<b && a<c && word[a]==base[a]) ++a;
            while(b>a && c>a && word[b-1]==base[c-1]) {--b;--c;}
            // For a deletion, mark the adjoining character too.
            line.begin=std::min(a,line.last-1);
            line.end=std::max(b,line.begin+1);
            from=std::min(from,line.begin);
            to=std::max(to,line.end);
        }
        int dots=canvas.width(L"…",fonts.word);
        for(int i=0;i<count;++i) {
            auto& line=excerpts[i];
            const int room=choices[i].right-choices[i].left-px(23)-px(7);
            if(!line.han || wordWidths[i]<=room) continue;
            canScroll=true;
            int n=line.last,columns=std::max(1,(room-2*dots)/fonts.hanWidth);
            int focus=n;
            if(to>from && to-from<=columns) focus=(from+to)/2;
            else if(line.end) {
                focus=(line.begin+line.end)/2;
                if(line.end-line.begin>columns) {
                    // If the changes are far apart, show the one shared by
                    // the fewest competing words instead of an unchanged gap.
                    int matches=count;
                    for(int j=line.begin;j<line.end;++j) {
                        int same=0;
                        for(int k=0;k<count;++k)
                            same+=j<int(view.items[k].size()) && view.items[k][j]==view.items[i][j];
                        if(same<matches) {matches=same;focus=j;}
                    }
                }
            }
            int start=scrollStart>=0 ? scrollStart : focus-columns/2;
            line.first=std::clamp(start,0,std::max(0,n-columns));
            line.last=line.first+columns;
            const int edge=std::max(1,(room-dots)/fonts.hanWidth);
            if(!line.first) line.last=std::min(n,edge);
            else if(line.last>=n) line.first=std::max(0,n-edge);
            line.last=std::min(line.last,n);
        }
    }

    void drawSentence(int i,RECT box) {
        if(IsRectEmpty(&box)) return;
        auto& line=excerpts[i];
        const std::wstring_view word=view.items[i],base=view.items.front();
        const auto paper=i==view.selected?pal.selected:i==hover?pal.hover:pal.card;
        const auto ink=i==view.selected || i==view.suggestion?pal.accent:pal.ink;
        const int cell=fonts.hanWidth;
        int x=box.left;
        auto ellipsis=[&] {
            canvas.text(L"…",box,fonts.wordHeight,i==view.selected?pal.accent:pal.hint,x);
            x+=canvas.width(L"…",fonts.word);
        };
        if(line.first && box.right-x>=3*cell) ellipsis();
        auto different=[&](int j) {
            return j>=line.begin && j<line.end && (word.size()!=base.size() || word[j]!=base[j]);
        };
        for(int j=line.first;j<line.last;) {
            const bool changed=different(j);
            int first=j++;
            while(j<line.last && different(j)==changed) ++j;
            const int right=x+cell*(j-first);
            const bool highContrast=pal.hint==pal.ink;
            if(changed && highContrast) {
                RECT mark{x,box.bottom-px(4),std::min<LONG>(right,box.right),box.bottom-px(2)};
                canvas.pill(mark,0,ink,paper);
            } else if(changed) {
                RECT mark{x,box.top+px(3),std::min<LONG>(right,box.right),box.bottom-px(3)};
                canvas.pill(mark,px(4),blend(paper,pal.accent,.13f),paper);
            }
            canvas.text(word.substr(first,j-first),box,fonts.wordHeight,changed && !highContrast?pal.accent:ink,x);
            x=right;
        }
        if(line.last<int(word.size()) && box.right-x>=cell) ellipsis();
    }

    bool layout(RECT caret, UINT dpi, int priorWidth = 0) {
        if (!workArea(caret,work) && IsRectEmpty(&work)) return false;
        return arrange(caret,dpi,priorWidth);
    }
    bool arrange(RECT caret,UINT dpi,int priorWidth=0) {
        anchor = caret;
        sentenceMode=stacked=canScroll=false;
        scrollStart=-1;
        readingTail=0;
        excerpts={};
        if (view.emoji) {
            const int fit=std::min((work.right-work.left)*96/416,(work.bottom-work.top)*96/302);
            if (fit<48) return false;
            dpi=std::min<unsigned>(dpi ? dpi : 96,fit);
        } else wheel=0;
        if (int(dpi) != fonts.dpi) emojiPainter.reset();
        if (!canvas.dc) return false;
        fonts.update(dpi ? static_cast<int>(dpi) : 96, canvas.dc);
        if (view.emoji) return layoutEmoji();

        count = std::min(View::columns, int(view.items.size()));
        const bool pages = view.page > 0 || view.hasNext;
        const int margin = px(12), pad = px(6), gap = px(2);
        const int maxWidth = std::min<int>(work.right - work.left - 2 * margin, px(730));
        layoutReading();
        const int head = compact() ? 0 : px(notice ? 24 : 32);
        const int actions = notice ? 0 : px(28)*(1 + (pages ? 2 : 0));
        const int reserved = compact() ? actions + px(8) : 0;
        hintWidth = compact() && runWidth ? std::min({px(136), runWidth+px(20), maxWidth/4}) : 0;
        const int spacing = pad * 2 + gap * std::max(0, count - 1) + reserved + hintWidth;
        if (maxWidth < px(112)) return false;
        int rowWidth = spacing;
        int phrases=0;
        std::array<int, 5> widths{};
        glyph.fill(false);
        for (int i = 0; i < count; ++i) {
            glyph[i] = emojiGlyph(view.items[i]);
            const auto& item = view.items[i];
            const bool han = !glyph[i] && std::all_of(item.begin(),item.end(),
                [](wchar_t c) { return c >= 0x4e00 && c <= 0x9fff; });
            excerpts[i].han=han && fonts.hanWidth && !item.empty();
            if(excerpts[i].han && item.size()>=8) ++phrases;
            wordWidths[i] = glyph[i] ? 0 : han && fonts.hanWidth ? fonts.hanWidth*int(item.size())
                                                                 : canvas.width(item,fonts.word);
            widths[i] = glyph[i] ? px(62) : wordWidths[i] + px(view.arithmetic?22:33);
            rowWidth += widths[i];
        }
        // Give long alternatives a row each only when they cannot fit in
        // one row. Preserve the normal compact strip unless it is very narrow.
        const int rowHeight=px(34);
        const auto room=std::max(work.bottom-caret.bottom,caret.top-work.top)-px(6)-2*margin;
        sentenceMode=phrases && rowWidth>maxWidth && !view.tools && !notice;
        const int available=std::max<int>(1,(room-head-2*pad+gap)/(rowHeight+gap));
        stacked=sentenceMode && count>1 && available>1 && (phrases>1 || maxWidth<spacing+count*px(52)) &&
               (!compact() || maxWidth<spacing+count*px(96));
        const int columns=stacked?(count+available-1)/available:std::max(1,count);
        const int lines=(count+columns-1)/columns;
        const int rows=lines*rowHeight+(lines-1)*gap;
        // A constrained desktop can have room for only two or three rows.
        // Reduce the scale as a last resort, never hide a selectable slot.
        const int minimum=pad*2+reserved+hintWidth+columns*px(84)+(columns-1)*gap;
        if(sentenceMode && maxWidth<minimum && dpi>72)
            return arrange(caret,std::max(72u,dpi*3/4));
        if(stacked) {
            const int widest=*std::max_element(widths.begin(),widths.end());
            rowWidth=pad*2+reserved+hintWidth+columns*widest+(columns-1)*gap;
            if(maxWidth<pad*2+reserved+hintWidth+px(52)) return false;
        } else if(maxWidth<spacing+count*px(18)) return false;
        // Trim only long phrases, preserving short candidates and the number keys.
        else if (rowWidth > maxWidth) {
            int left = maxWidth - spacing;
            auto ordered = widths;
            std::sort(ordered.begin(), ordered.begin() + count);
            for (int i = 0; i < count; ++i) {
                const int limit = left / (count - i);
                if (ordered[i] <= limit) {
                    left -= ordered[i];
                    continue;
                }
                for (auto& w : widths) w = std::min(w, limit);
                break;
            }
            rowWidth = maxWidth;
        }
        const int text = compact() ? spacing : runWidth + px(30) + actions;
        int w = std::min(maxWidth, std::max({px(notice ? 64 : 112), text, rowWidth}));
        // Hold modest width changes within a composition, especially against
        // the right screen edge. A long sentence can still shrink back down.
        if (priorWidth>w && priorWidth-w<=px(128)) w=std::min(priorWidth,maxWidth);
        const int h = pad * 2 + head + (notice ? 0 : stacked?rows:px(36));
        size = {w + 2 * margin, h + 2 * margin};
        panel = {margin, margin, margin + w, margin + h};
        header = {panel.left + px(15), panel.top + px(3),
                  panel.right - actions - px(10), panel.top + head + px(4)};
        forward = back = close = group = menu = {};
        if (notice) {
            header = panel;
        } else {
            if (compact()) {
                header = {panel.left+pad+px(6),panel.top+pad,panel.left+pad+hintWidth-px(5),
                          panel.top+pad+(stacked?rowHeight:px(36))};
            }
            int right = panel.right - pad;
            auto button = [&] {
                const int y = panel.top + px(compact() ? 10 : 5);
                RECT r{right - px(28), y, right, y + px(28)};
                right = r.left;
                return r;
            };
            menu = button();
            if (pages) {
                forward = button();
                back = button();
            }
        }
        clipReading = runWidth > std::max(0L,header.right-header.left);
        fitReading();
        int x = panel.left + pad + hintWidth;
        for (int i = 0; i < count; ++i) {
            if(stacked) {
                int line=i/columns,col=i%columns;
                int cells=std::min(columns,count-line*columns);
                int span=panel.right-pad-reserved-x+gap;
                int y=panel.top+head+pad+line*(rowHeight+gap);
                choices[i]={x+span*col/cells,y,x+span*(col+1)/cells-gap,y+rowHeight};
                continue;
            }
            const int extra = (w - rowWidth) / (count - i);
            rowWidth += extra;
            choices[i] = {x, panel.top + head + pad, x + widths[i] + extra, panel.bottom - pad};
            x = choices[i].right + gap;
        }
        fitSentences();
        origin = position(caret);
        return canvas.fit(size.cx, size.cy);
    }

    // Never put the first load of DirectWrite on a keystroke's critical path.
    // After the first load keep drawing in color. Deferring every page change
    // would briefly replace all color glyphs with monochrome ones on each key.
    void scheduleColor(bool visible) {
        if (visible && (view.emoji ? count>0 :
            std::any_of(glyph.begin(), glyph.end(), [](bool on) { return on; }))) {
            if (releasePending) KillTimer(window,releaseTimer);
            releasePending = false;
            if (!emojiPainter && (!deferEmoji || view.emoji))
                deferEmoji = SetTimer(window,colorTimer,view.emoji ? 32 : 220,nullptr)!=0;
        } else {
            if (deferEmoji) KillTimer(window,colorTimer);
            deferEmoji = false;
            if (emojiPainter && !releasePending) {
                releasePending = SetTimer(window,releaseTimer,2500,nullptr)!=0;
                if (!releasePending) emojiPainter.reset();
            }
        }
    }

    std::wstring_view hoveredEmojiName() const {
        if (!view.emoji || hover<0 || hover>=count) return {};
        return emoji_data::nameOf(view.items[hover]);
    }

    void paintEmoji() {
        constexpr std::wstring_view labels[]{L"常用",L"表情",L"手势",L"自然",L"美食",
                                             L"旅行",L"活动",L"物品",L"符号",L"旗帜"};
        static_assert(std::size(labels)==View::emojiGroups);
        auto tab=fonts.tabFont();
        canvas.label(view.emojiCommand?L"ve":L"表情",group,view.emojiCommand?fonts.code:tab,pal.accent);
        auto query=std::wstring_view(view.preedit);
        if (view.emojiCommand && query.size()>=2) query.remove_prefix(2);
        if (view.emojiCommand && (query==L"moji" || query==L"mjio")) query={};
        auto name=hoveredEmojiName();
        if (!name.empty()) canvas.label(name,header,tab,pal.ink,DT_LEFT|DT_END_ELLIPSIS);
        else canvas.label(query.empty()?L"输入拼音或英文搜索":query,header,query.empty()?tab:fonts.code,
                          query.empty()?pal.hint:pal.ink,DT_LEFT|DT_END_ELLIPSIS);
        canvas.label(L"×",close,fonts.word,pal.hint);
        wchar_t page[24]{};
        std::swprintf(page,std::size(page),L"%d / %d",count ? view.page+1 : 0,view.pageCount);
        canvas.label(page,pages,fonts.number,pal.hint);
        const int y=grid.bottom+px(2);
        canvas.pill({grid.left+px(4),y,grid.right-px(4),y+px(1)},0,pal.edge,pal.card);
        for(int i=0;i<View::emojiGroups;++i) {
            const bool active=query.empty() && unsigned(i)==view.emojiGroup;
            if(active || hover==Session::emojiGroupCommand-i)
                canvas.pill(tabs[i],px(7),active ? pal.selected : pal.hover,pal.card);
            canvas.label(labels[i],tabs[i],tab,active ? pal.accent : pal.hint);
        }
        if(!count) {
            canvas.label(L"没有匹配的表情",grid,fonts.code,pal.hint);
            return;
        }
        if(!deferEmoji && !emojiPainter) emojiPainter=std::make_unique<EmojiPainter>(px(22));
        if(deferEmoji || !emojiPainter->grid(canvas.dc,grid,choices.data(),view.items.data(),count,
                                            view.selected,hover,float(px(9)),pal.card,pal.ink,pal.selected,pal.hover)) {
            for(int i=0;i<count;++i) {
                if(i==view.selected || i==hover)
                    canvas.pill(choices[i],px(9),i==view.selected ? pal.selected : pal.hover,pal.card);
                canvas.label(view.items[i],choices[i],fonts.emojiFont(),pal.ink);
            }
        }
        for(int i=0;i<std::min(count,View::columns);++i) {
            auto number=choices[i];
            number.left+=px(4);
            number.right=number.left+px(13);
            canvas.label(std::wstring_view(&L"12345"[i],1),number,fonts.number,
                         i==view.selected ? pal.accent : pal.hint);
        }
    }

    bool paint() {
        canvas.card(panel, px(14), panel.left, fonts.dpi / 96.f, pal);
        for (int i = 0; !view.emoji && i < count; ++i) {
            if (i == view.selected || i == hover)
                canvas.pill(choices[i], px(9), i == view.selected ? pal.selected : pal.hover, pal.card);
        }
        if (hover == prev || hover == next)
            canvas.pill(hover == prev ? back : forward, px(8), pal.hover, pal.card);
        if (hover == more || hover == closeEmoji || hover == category)
            canvas.pill(hover == more ? menu : hover == category ? group : close, px(8), pal.hover, pal.card);
        if (!notice) {
            const int cx = (menu.left + menu.right) / 2, cy = (menu.top + menu.bottom) / 2;
            const int d = px(3);
            for (int i = -1; i <= 1; ++i) {
                const int x = cx + i * px(5) - d / 2, y = cy - d / 2;
                canvas.pill({x, y, x + d, y + d}, d / 2, pal.hint, hover == more ? pal.hover : pal.card);
            }
        }
        if (compact()) {
            auto divider = [&](int x) {
                canvas.pill({x,panel.top+px(14),x+px(1),panel.bottom-px(14)},0,pal.edge,pal.card);
            };
            if (count) divider((IsRectEmpty(&back) ? menu.left : back.left) - px(4));
            if (count && hintWidth) divider(choices[0].left - px(2));
        }

        SetBkMode(canvas.dc, TRANSPARENT);
        if (view.emoji) paintEmoji();
        else drawReading();
        if (!notice && !view.emoji && !compact() && !count)
            canvas.label(L"暂无候选",{header.left,header.bottom,panel.right-px(6),panel.bottom-px(6)},
                         fonts.number,pal.hint,DT_LEFT);
        if (!IsRectEmpty(&back)) {
            SelectObject(canvas.dc,fonts.arrow);
            auto drawArrow = [&](RECT box, const wchar_t* s, int width, bool enabled) {
                OffsetRect(&box, 0, -px(2));
                canvas.text(s,box,fonts.arrowHeight,enabled ? pal.hint : pal.disabled,
                            (box.left+box.right-width)/2);
            };
            drawArrow(back, L"‹", fonts.leftArrow, view.page > 0);
            drawArrow(forward, L"›", fonts.rightArrow, view.hasNext);
        }
        // Paint each font in one batch. Text that fits needs no second layout pass.
        SelectObject(canvas.dc,fonts.number);
        for (int i = 0; !view.emoji && !view.arithmetic && i < count; ++i) {
            RECT number = choices[i];
            number.left += px(6);
            number.right = std::min<LONG>(number.right, number.left + px(12));
            canvas.text(std::wstring_view(&L"12345"[i], 1),number,fonts.numberHeight,
                        i==view.selected || i==view.suggestion ? pal.accent : pal.hint,
                        (number.left+number.right-fonts.digitWidth)/2);
        }
        SelectObject(canvas.dc,fonts.word);
        for (int i = 0; !view.emoji && i < count; ++i) {
            const bool selected = i == view.selected;
            RECT word = choices[i];
            word.left += px(view.arithmetic?10:23);
            word.right -= px(7);
            if (glyph[i]) {
                if (!deferEmoji && !emojiPainter) emojiPainter = std::make_unique<EmojiPainter>(px(22));
                InflateRect(&word, 0, -px(2));
                const auto fill = selected ? pal.selected : i == hover ? pal.hover : pal.card;
                if (deferEmoji || !emojiPainter->draw(canvas.dc, word, view.items[i], fill, pal.ink))
                    canvas.label(view.items[i], word, fonts.emojiFont(), pal.ink);
                SelectObject(canvas.dc,fonts.word);
            } else if (sentenceMode && excerpts[i].han) {
                drawSentence(i,word);
            } else if (wordWidths[i] <= word.right-word.left) {
                canvas.text(view.items[i],word,fonts.wordHeight,selected || i==view.suggestion ? pal.accent : pal.ink,word.left);
            } else {
                canvas.label(view.items[i], word, fonts.word, selected ? pal.accent : pal.ink,
                             DT_LEFT | DT_END_ELLIPSIS);
            }
        }
        SelectObject(canvas.dc, GetStockObject(DEFAULT_GUI_FONT));
        canvas.finishText(panel, px(5));
        POINT zero{};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        return UpdateLayeredWindow(window, nullptr, &origin, &size, canvas.dc,
                                   &zero, 0, &blend, ULW_ALPHA) != 0;
    }

    int hit(POINT p) const {
        for (int i = 0; i < count; ++i) if (PtInRect(&choices[i], p)) return i;
        if (view.emoji) for(int i=0;i<View::emojiGroups;++i)
            if(PtInRect(&tabs[i],p)) return Session::emojiGroupCommand-i;
        if (view.page > 0 && PtInRect(&back, p)) return prev;
        if (view.hasNext && PtInRect(&forward, p)) return next;
        if (PtInRect(&menu, p)) return more;
        if (PtInRect(&group, p)) return category;
        if (PtInRect(&close, p)) return closeEmoji;
        if(!notice && !compact() && view.editable() && PtInRect(&header,p)) return editHere;
        return none;
    }

    HMENU makeMenu() const {
        HMENU list = CreatePopupMenu();
        if (!list) return nullptr;
        const auto lang = view.shiftEnabled ? (view.chinese ? L"切换到英文\tShift" : L"切换到中文\tShift")
                                            : (view.chinese ? L"切换到英文" : L"切换到中文");
        AppendMenuW(list, MF_STRING, 3, lang);
        AppendMenuW(list, MF_STRING, 4, view.chinesePunctuation ?
                    L"使用英文标点\tCtrl+." : L"使用中文标点\tCtrl+.");
        AppendMenuW(list, MF_STRING, 5, view.fullWidth ?
                    L"切换到半角\tShift+Space" : L"切换到全角\tShift+Space");
        AppendMenuW(list, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(list, MF_STRING, 6, view.emoji ?
                    L"退出表情\tCtrl+Shift+E" : L"打开表情\tCtrl+Shift+E");
        AppendMenuW(list, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(list, MF_STRING, -CandidateWindow::dictionaryCommand, L"个人词库…");
        AppendMenuW(list, MF_STRING, -CandidateWindow::statusCommand,
                    view.statusBarVisible ? L"隐藏悬浮栏" : L"显示悬浮栏");
        menus::position(list,view.inlineMode);
        menus::scheme(list,view.preferredScheme);
        if(!view.scheme && !view.emoji && !view.continuation && !view.tools)
            AppendMenuW(list,MF_STRING,-Session::nameCommand,view.names?L"退出人名模式\tCtrl+Shift+N":L"人名模式\tCtrl+Shift+N");
        AppendMenuW(list, MF_STRING, -CandidateWindow::settingsCommand, L"输入设置…");
        return list;
    }
    int commandFor(UINT result) const {
        return menus::command(result,view.inlineMode);
    }
    HMENU wordMenu(int slot) const {
        HMENU list=CreatePopupMenu();
        if(!list) return nullptr;
        auto add=[&](int base,const wchar_t* label) {AppendMenuW(list,MF_STRING,UINT(slot-base),label);};
        add(Session::pinCommand,L"固定为此编码首选");
        add(Session::unpinCommand,L"取消固定或手动调整");
        add(Session::promoteCommand,L"优先推荐");
        add(Session::demoteCommand,L"移到候选末尾");
        AppendMenuW(list,MF_SEPARATOR,0,nullptr);
        if(!view.scheme) {
            add(Session::rememberName,L"记为常用人名");
            add(Session::nameCommand+slot,view.names?L"退出人名模式":L"人名模式");
        }
        add(Session::forgetCommand,L"忘记这个词的偏好");
        add(Session::suppressCommand,L"此编码不再显示");
        return list;
    }
    void contextMenu(POINT screen,bool item=false) {
        if (notice || !callback) return;
        const HWND owner = window;
        const auto generation = hideCount;
        const auto receiver = callback;
        const auto target = context;
        POINT local=screen;
        ScreenToClient(owner,&local);
        int slot=hit(local);
        const auto snapshot=view.items;
        const auto spelling=view.preedit;
        HMENU list = item && slot>=0 && slot<count && !view.emoji && !view.continuation &&
            !view.tools && !(view.temporary & (1u<<slot)) ? wordMenu(slot):makeMenu();
        if (!list) return;
        const int result=menus::track(list,owner,screen,fonts.dpi,pal.dark);
        // TrackPopupMenu runs a nested message loop. The host may have released its text service.
        if (result && reinterpret_cast<Popup*>(GetWindowLongPtrW(owner, GWLP_USERDATA)) == this &&
            generation == hideCount && receiver == callback && target == context &&
            IsWindowVisible(owner) && view.items==snapshot && spelling==view.preedit) {
            if (const int code = commandFor(result)) receiver(target,code);
        }
    }

    void hide() {
        if (!callback && (!window || !IsWindowVisible(window))) return;
        ++hideCount;
        if (notice && window) KillTimer(window, noticeTimer);
        callback = nullptr;
        context = nullptr;
        hover = pressed = none;
        wheel = 0;
        if (window && IsWindowVisible(window)) {
            scheduleColor(false);
            ShowWindow(window, SW_HIDE);
        }
    }

    static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        }
        auto* self = reinterpret_cast<Popup*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        if (menus::handle(hwnd,msg,lp)) return TRUE;
        switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_TIMER:
            if (self->notice && wp == noticeTimer) self->hide();
            if (wp == colorTimer && self->deferEmoji && IsWindowVisible(hwnd)) {
                KillTimer(hwnd, colorTimer);
                self->deferEmoji = false;
                self->paint();
            }
            if (wp == releaseTimer && self->releasePending) {
                KillTimer(hwnd, releaseTimer);
                self->releasePending = false;
                self->emojiPainter.reset();
            }
            return 0;
        case WM_NCHITTEST: {
            if (self->notice) return HTTRANSPARENT;
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &p);
            return PtInRect(&self->panel, p) ? HTCLIENT : HTTRANSPARENT;
        }
        case WM_MOUSEMOVE:
        case WM_MOUSELEAVE: {
            const bool leave = msg == WM_MOUSELEAVE;
            const int item = leave ? none : self->hit({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            if (leave) self->pressed = none;
            if (self->hover != item) {
                if (!leave) {
                    TRACKMOUSEEVENT event{sizeof event, TME_LEAVE, hwnd, 0};
                    TrackMouseEvent(&event);
                }
                self->hover = item;
                self->paint();
            }
            if (item != none) SetCursor(LoadCursorW(nullptr,item==editHere?IDC_IBEAM:IDC_HAND));
            return 0;
        }
        case WM_LBUTTONDOWN:
            self->pressed = self->hit({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            return 0;
        case WM_MOUSEWHEEL:
            if(self->canScroll) {
                self->wheel+=GET_WHEEL_DELTA_WPARAM(wp);
                if(std::abs(self->wheel)>=WHEEL_DELTA) {
                    int widest=0;
                    for(int i=1;i<self->count;++i)
                        if(self->excerpts[i].han && (!self->excerpts[widest].han ||
                           self->wordWidths[i]>self->wordWidths[widest])) widest=i;
                    const auto& part=self->excerpts[widest];
                    const int step=std::max(1,(part.last-part.first)/2);
                    self->scrollStart=std::max(0,part.first-step*(self->wheel/WHEEL_DELTA));
                    self->wheel%=WHEEL_DELTA;
                    self->pressed=none;
                    self->fitSentences();
                    self->paint();
                }
                return 0;
            }
            if (self->view.emoji && self->callback) {
                self->wheel+=GET_WHEEL_DELTA_WPARAM(wp);
                if (std::abs(self->wheel)>=WHEEL_DELTA) {
                    const int command=self->wheel>0 ? prev : next;
                    self->wheel%=WHEEL_DELTA;
                    self->pressed=none;
                    if (command==prev ? self->view.page>0 : self->view.hasNext)
                        self->callback(self->context,command);
                }
                return 0;
            }
            break;
        case WM_LBUTTONUP: {
            const int item = self->hit({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            const int pressed = self->pressed;
            self->pressed = none;
            if (item == more && item == pressed) {
                POINT pt{self->menu.left, self->menu.bottom};
                ClientToScreen(hwnd, &pt);
                self->contextMenu(pt);
            } else if (item != none && item == pressed && self->callback) {
                int action=item==editHere ? Session::caretCommand-self->rawOffset(GET_X_LPARAM(lp)):item;
                self->callback(self->context,action);
            }
            return 0;
        }
        case WM_CONTEXTMENU:
            self->contextMenu({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)},true);
            return 0;
        case WM_THEMECHANGED:
        case WM_SETTINGCHANGE:
        case WM_SYSCOLORCHANGE:
            self->pal = colors();
            if (IsWindowVisible(hwnd)) self->paint();
            break;
        case WM_CLOSE:
            self->hide();
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            self->window = nullptr;
            break;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

CandidateWindow::CandidateWindow() = default;
CandidateWindow::~CandidateWindow() = default;

void CandidateWindow::show(RECT caret, const View& view, void (*callback)(void*, int), void* context,
                           Spelling spelling) {
    if (!view.emoji && view.preedit.empty() && view.reading.empty() && view.items.empty()) {
        if (popup_) popup_->hide();
        return;
    }
    if (!popup_) popup_ = std::make_unique<Popup>();
    auto& p = *popup_;
    if (!p.create()) return hide();
    const bool visible = IsWindowVisible(p.window);
    if (visible && !caret.left && !caret.top && !caret.right && !caret.bottom) caret=p.anchor;
    auto dpi = GetDpiForWindow(GetForegroundWindow());
    if (!dpi) dpi = p.fonts.dpi ? p.fonts.dpi : 96;
    const bool consistent = visible && int(dpi)==p.fonts.dpi && p.callback==callback && p.context==context;
    if (consistent && p.samePage(view,spelling)) {
        // Menu state can change without changing the painted page. In particular
        // do not cancel an in-flight candidate click on a TSF layout callback.
        p.view.chinese = view.chinese;
        p.view.shiftEnabled = view.shiftEnabled;
        p.view.preferredScheme = view.preferredScheme;
        p.view.chinesePunctuation = view.chinesePunctuation;
        p.view.fullWidth = view.fullWidth;
        p.view.statusBarVisible = view.statusBarVisible;
        if (EqualRect(&p.anchor,&caret)) return;
        RECT work{};
        if (!Popup::workArea(caret,work)) return;
        if (EqualRect(&work,&p.work)) {
            const auto dest=p.position(caret);
            if (dest.x==p.origin.x && dest.y==p.origin.y) { p.anchor=caret; return; }
            if (SetWindowPos(p.window,nullptr,dest.x,dest.y,0,0,
                             SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER)) {
                p.origin=dest;
                p.anchor=caret;
            }
            return;
        }
    }
    if (notice_) notice_->hide();
    const int priorWidth = consistent && p.view.emoji==view.emoji && p.view.inlineMode==view.inlineMode &&
        p.spelling==spelling ? p.panel.right-p.panel.left : 0;
    p.view = view;
    p.spelling = spelling;
    p.hover = p.pressed = none;
    p.callback = callback;
    p.context = context;
    if (!p.layout(caret,dpi,priorWidth)) return hide();
    p.scheduleColor(true);
    if (!p.paint()) return hide();
    if (!visible)
        SetWindowPos(p.window, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void CandidateWindow::notify(RECT caret, std::wstring_view text) {
    if (text.empty()) return;
    if (!notice_) notice_ = std::make_unique<Popup>();
    auto& p = *notice_;
    p.notice = true;
    if (!p.create()) return;
    p.view.preedit = text;
    if (!p.layout(caret, GetDpiForWindow(GetForegroundWindow()))) return p.hide();
    if (popup_ && IsWindowVisible(popup_->window)) {
        // Put the notice on the other side of the caret, including near screen edges.
        RECT overlap{};
        RECT area{p.origin.x, p.origin.y, p.origin.x + p.size.cx, p.origin.y + p.size.cy};
        RECT suggestions{};
        GetWindowRect(popup_->window, &suggestions);
        if (IntersectRect(&overlap, &area, &suggestions)) {
            p.origin.y = suggestions.top >= caret.top ? suggestions.bottom : suggestions.top - p.size.cy;
        }
    }
    if (!p.paint() || !SetTimer(p.window, noticeTimer, 850, nullptr)) return p.hide();
    if (!IsWindowVisible(p.window))
        SetWindowPos(p.window, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

bool CandidateWindow::visible() const {
    return popup_ && popup_->window && IsWindowVisible(popup_->window);
}

void CandidateWindow::hide() {
    if (popup_) popup_->hide();
    if (notice_) notice_->hide();
}
} // namespace baizhi
