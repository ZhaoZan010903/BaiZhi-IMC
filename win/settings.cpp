#include <windows.h>
#include <windowsx.h>
#include "modes.hpp"
#include "adaptive.hpp"
#include "dictionary_launcher.hpp"
#include "paper.hpp"
#include "preview_profile.hpp"
#include "../build/trends-info.hpp"

namespace {
using namespace paper;
using qing::Modes;
constexpr int width=818,height=556;
constexpr const wchar_t* titles[]{L"输入方案",L"候选与学习",L"标点与显示",L"快捷键"};
constexpr const wchar_t* notes[]{
    L"选择熟悉的打字方式。切换方案会保留各自的选词习惯。",
    L"只在本机学习确认过的选词。翻页、取消或按 Enter 原样输入都不会训练。",
    L"中英文可以各用一套标点。输入数字时，保留小数点和时间分隔符。",
    L"切换中英文时，白纸仍然是当前输入法。"
};
enum Action { nav, choose, flip, editor, reset, clearWeights };
struct Control { RectF area; Action action; unsigned mask,value; };
struct Panel {
    HWND window{};
    Modes modes;
    int page=0,hot=-1,pressed=-1,focus=-1;
    std::vector<Control> controls;
    float scale=1;
    bool testing=false,preview=false;

    void render(Graphics& g) {
        g.Clear(Color::White);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        auto flags=modes.flags();
        controls.clear();
        const Color light(239,245,255),muted(95,114,145),hair(225,232,244);
        const Color active(220,233,255),bg(247,249,253);
        auto fill=[&](RectF r,float radius,Color color) {
            SolidBrush brush(color);
            box(g,r,radius,brush);
        };
        auto add=[&](RectF r,Action action,unsigned mask=0,unsigned value=0) {
            int id=int(controls.size());
            controls.push_back({r,action,mask,value});
            return id;
        };
        auto cue=[&](int id) {
            auto rect=controls[id].area;
            if (id==pressed || id==hot) fill(rect,9,id==pressed ? Color(40,31,89,235) : Color(16,31,89,235));
            if (id==focus) {
                Pen border(blue,1.4f);
                SolidBrush clear(Color(0,0,0,0));
                box(g,rect,9,clear,&border);
            }
        };
        SolidBrush side(Color(244,247,253));
        g.FillRectangle(&side,0,0,198,height);
        auto transform=g.Save();
        g.TranslateTransform(-31.f,13.f);
        g.ScaleTransform(.126f,.126f);
        plane(g);
        g.Restore(transform);
        text(g,L"白纸输入法",73,40,18,ink,true);
        const wchar_t* glyphs[]{L"拼",L"词",L"显",L"键"};
        for (int i=0;i<4;++i) {
            float y=92+54.f*i;
            RectF rect{15,y,168,44};
            int id=add(rect,nav,0,i);
            bool current=i==page;
            if (current) fill(rect,11,active);
            cue(id);
            Color shade=current?blue:gray;
            fill({30,y+10,24,24},6,current?blue:Color(226,233,245));
            text(g,glyphs[i],42,y+21,14,current?Color(Color::White):shade,true,true);
            text(g,titles[i],67,y+21,15,shade,current);
        }
        int clear=add({18,height-94,159,38},reset);
        cue(clear);
        text(g,L"恢复默认设置",31,height-76,14,gray);
        text(g,preview?L"离线试打   /   0.7.2":L"白纸   /   0.7.2",31,height-34,13,muted);
        text(g,titles[page],230,43,24,ink,true);
        text(g,notes[page],231,79,13,muted);
        auto row=[&](float y,const wchar_t* name,const wchar_t* desc) {
            fill({229,y,557,page==1 ? 46.f : 66.f},11,bg);
            text(g,name,248,y+(page==1 ? 13 : 21),15,ink,true);
            text(g,desc,248,y+(page==1 ? 32 : 45),13,muted);
        };
        auto options=[&](float y,unsigned mask,const wchar_t* a,const wchar_t* b) {
            fill({585,y+13,184,40},10,Color(231,237,247));
            for (int i=0;i<2;++i) {
                bool selected=!!(flags&mask)==bool(i);
                RectF r{588+i*89.f,y+16,89,34};
                int id=add(r,choose,mask,i ? mask : 0);
                if (selected) fill(r,8,Color::White);
                cue(id);
                text(g,i ? b : a,r.X+44,y+32,14,selected?blue:gray,selected,true);
            }
        };
        auto toggle=[&](float y,const wchar_t* name,const wchar_t* desc,unsigned inverted) {
            row(y,name,desc);
            bool model=inverted==Modes::NoAdaptive;
            bool paused=model && (flags&Modes::NoLearning);
            RectF rect=model ? RectF{694,y,92,46} : RectF{229,y,557,page==1 ? 46.f : 66.f};
            if (!paused) cue(add(rect,flip,inverted));
            if(page==1) y-=10;
            bool on=!paused && !(flags&inverted);
            fill({710,y+21,46,25},12.5f,on?blue:paused?Color(215,222,235):Color(166,181,204));
            SolidBrush white(Color::White);
            g.FillEllipse(&white,on?733.f:713.f,y+24,19.f,19.f);
        };
        switch(page) {
        case 0: {
            const wchar_t* names[]{L"全拼",L"小鹤双拼",L"自然码双拼",L"五笔 86"};
            const wchar_t* letters[]{L"nihao",L"nihc",L"nihk",L"wqvb"};
            text(g,L"打出「你好」",231,119,14,ink,true);
            for (int i=0;i<4;++i) {
                bool on=i==int(modes.scheme());
                RectF rect{229+i*141.f,141,134,83};
                int id=add(rect,choose,Modes::Scheme,i<<5);
                fill(rect,12,on?light:bg);
                if (on) {
                    Pen border(blue,1.5f);
                    SolidBrush transparent(Color(0,0,0,0));
                    box(g,rect,12,transparent,&border);
                }
                cue(id);
                text(g,names[i],rect.X+67,165,15,on?blue:ink,true,true);
                text(g,letters[i],rect.X+67,198,18,on?blue:gray,false,true,L"Consolas");
            }
            row(246,L"默认语言",L"输入时，点击「中 / A」可以切换语言。");
            options(246,Modes::StartEnglish,L"中文",L"English");
            row(321,L"输出字形",L"繁体使用 Windows 本地字形转换。");
            options(321,Modes::Traditional,L"简体",L"繁體");
            row(396,L"字符宽度",L"英文字母、数字和空格的宽度。");
            options(396,Modes::Wide,L"半角  Hi",L"全角  Ｈｉ");
            break;
        }
        case 1: {
            toggle(96,L"记住选词习惯",L"常选的词往前排。关闭后暂停所有个性化排序，保留已有记录。",Modes::NoLearning);
            toggle(146,L"边打边学",flags&Modes::NoLearning ? L"已暂停。开启「记住选词习惯」后可用。" :
                   L"根据改选和常见错键调整排序，权重固定为 64 KiB。",Modes::NoAdaptive);
            int clearModel=add({580,153,107,32},clearWeights);
            fill(controls[clearModel].area,8,light);
            cue(clearModel);
            text(g,L"重置权重",634,168,13,blue,true,true);
            toggle(196,L"根据上文联想",L"选完「邮」或「照」，再打 xiang，优先显示「箱」或「相」。",Modes::NoContext);
            toggle(246,L"长句联想",L"全拼和简拼混着打，结合句子里的词推测后半句。",Modes::NoLongSentences);
            toggle(296,L"全拼纠错",L"修正多打、漏打、邻键和颠倒的字母，保留原始按键。",Modes::NoCorrection);
            toggle(346,L"全拼模糊音",L"尝试 z / zh、an / ang、n / l、f / h 等读音。",Modes::NoFuzzy);
            const auto info=std::wstring(L"全拼可用，随版本离线更新。词表日期  ")+trendsReviewed;
            toggle(396,L"本地热梗词库",info.c_str(),Modes::NoTrends);
            row(446,L"个人词库",L"编辑全拼短语、缩写，或导入常用词。");
            int id=add({640,452,124,34},editor);
            fill(controls[id].area,9,light);
            cue(id);
            text(g,L"管理词库  ›",702,468,14,blue,true,true);
            break;
        }
        case 2:
            row(107,L"中文状态下的标点",L"输入句号时，使用「。」或「.」。");
            options(107,Modes::EnglishMarks,L"中文",L"英文");
            row(182,L"英文状态下的标点",L"可以独立使用中文标点。");
            options(182,Modes::ChineseMarks,L"英文",L"中文");
            row(257,L"拼音位置",L"只显示在一个地方，避免重复。");
            options(257,Modes::Inline,L"候选栏",L"编辑框");
            if (preview) row(332,L"悬浮工具栏",L"离线试打使用窗口下方的工具栏，不影响系统版悬浮栏。");
            else toggle(332,L"悬浮工具栏",L"显示中英文、标点、全半角和表情入口。",Modes::HideBar);
            toggle(407,L"候选中的 Emoji",L"输入 dianzan 时显示点赞表情。表情面板仍可单独打开。",Modes::NoEmoji);
            break;
        default: {
            toggle(107,L"轻按 Shift 切换中英文",L"关闭后仍可点击悬浮栏的「中 / A」。",Modes::NoShift);
            toggle(182,L"时间和日期快捷输入",L"sj 时间、rq 日期、xq 星期、dt 日期时间、ts 时间戳。",Modes::NoQuick);
            constexpr const wchar_t* labels[]{L"夹入大写字母",L"中英文标点",L"全角与半角",L"打开表情",L"换个位置显示拼音（组词中）",L"按原样输入字母"};
            constexpr const wchar_t* keys[]{L"Shift + A … Z",L"Ctrl + .",L"Shift + 空格",L"Ctrl + Shift + E",L"Ctrl + Shift + P",L"Enter"};
            for (int i=0;i<6;++i) {
                float y=281+i*36.f;
                text(g,labels[i],233,y,14,ink);
                fill({609,y-14,172,29},7,bg);
                text(g,keys[i],695,y,14,gray,true,true);
            }
        }}
        Pen line(hair,1);
        g.DrawLine(&line,230,500,785,500);
        SolidBrush dot(Color(16,157,116));
        g.FillEllipse(&dot,233,524,7,7);
        text(g,preview ? L"仅用于本机试打，设置和学习记录与系统版分开保存。" :
                         L"自动保存到本机，下次开始输入时生效。",250,527,13,muted);
    }

    void changed() { InvalidateRect(window,nullptr,FALSE); }
    void activate(int id) {
        if (id<0 || size_t(id)>=controls.size()) return;
        auto item=controls[id];
        switch (item.action) {
            case nav: page=item.value; hot=-1; break;
            case choose: modes.set(item.mask,item.value); break;
            case flip: InterlockedXor(&modes.data->flags,item.mask); break;
            case editor:
                if (!testing && !qing::launchDictionary(nullptr))
                    MessageBoxW(window,L"无法打开个人词库，请检查安装文件。",L"白纸输入法",MB_ICONERROR);
                break;
            case clearWeights:
                if (!testing && MessageBoxW(window,L"重置「边打边学」的排序权重？\n\n"
                    L"这会清除新模型的学习结果，无法撤销。个人词库、词频和原有搭配记录会保留。",
                    L"白纸输入法",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES) {
                    qing::AdaptiveRanker model;
                    if (model.open({})) model.clear();
                    else MessageBoxW(window,L"无法访问学习文件，未重置权重。",L"白纸输入法",MB_ICONERROR);
                }
                break;
            case reset:
                if (testing || MessageBoxW(window,L"恢复默认输入设置？个人词库和选词记录会保留。",
                    L"白纸输入法",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES) modes.set(Modes::Known,0);
                break;
        }
        changed();
    }
    int hit(LPARAM l) const {
        for (int i=0;i<int(controls.size());++i)
            if (controls[i].area.Contains(GET_X_LPARAM(l)/scale,GET_Y_LPARAM(l)/scale)) return i;
        return -1;
    }
    void paint() {
        PAINTSTRUCT ps{};
        auto dc=BeginPaint(window,&ps);
        RECT r{}; GetClientRect(window,&r);
        if (r.right>0 && r.bottom>0) {
            Bitmap frame(r.right,r.bottom,PixelFormat32bppRGB);
            scale=std::min(r.right/float(width),r.bottom/float(height));
            {Graphics g(&frame);g.ScaleTransform(scale,scale);render(g);}
            Graphics target(dc);target.DrawImage(&frame,0,0,r.right,r.bottom);
        }
        EndPaint(window,&ps);
    }
    LRESULT message(UINT msg,WPARAM w,LPARAM l) {
        switch(msg) {
            case WM_ERASEBKGND: return 1;
            case WM_PAINT: paint();return 0;
            case WM_ACTIVATE: if (LOWORD(w)!=WA_INACTIVE) changed(); return 0;
            case WM_DPICHANGED: {
                auto r=reinterpret_cast<RECT*>(l);
                SetWindowPos(window,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
                changed(); return 0;
            }
            case WM_MOUSEMOVE: {
                int id=hit(l);
                if (id!=hot) {hot=id;changed();}
                if (id>=0) {
                    TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,window,0};TrackMouseEvent(&t);
                    SetCursor(LoadCursorW(nullptr,IDC_HAND));
                }
                return 0;
            }
            case WM_MOUSELEAVE: hot=-1;changed();return 0;
            case WM_LBUTTONDOWN:
                focus=-1;pressed=hit(l);if (pressed>=0) SetCapture(window); changed();return 0;
            case WM_LBUTTONUP: {
                int old=pressed;pressed=-1;
                if (GetCapture()==window) ReleaseCapture();
                if (old>=0 && old==hit(l)) activate(old);
                changed();return 0;
            }
            case WM_CAPTURECHANGED: pressed=-1; changed();return 0;
            case WM_KEYDOWN:
                if (w==VK_ESCAPE) {DestroyWindow(window);return 0;}
                if ((w==VK_SPACE || w==VK_RETURN) && !(l&(1<<30))) activate(focus);
                if ((w==VK_TAB || w==VK_RIGHT || w==VK_LEFT || w==VK_UP || w==VK_DOWN) && !controls.empty()) {
                    auto n=int(controls.size());
                    bool back=(w==VK_TAB && GetKeyState(VK_SHIFT)<0) || w==VK_LEFT || w==VK_UP;
                    focus=(std::max(back?0:-1,focus)+(back?-1:1)+n)%n;
                    changed();
                }
                return 0;
            case WM_DESTROY: PostQuitMessage(0);return 0;
        }
        return DefWindowProcW(window,msg,w,l);
    }
    static LRESULT CALLBACK dispatch(HWND h,UINT msg,WPARAM w,LPARAM l) {
        auto p=reinterpret_cast<Panel*>(GetWindowLongPtrW(h,GWLP_USERDATA));
        if (msg==WM_NCCREATE) {
            p=static_cast<Panel*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            p->window=h;SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));
        }
        return p ? p->message(msg,w,l) : DefWindowProcW(h,msg,w,l);
    }
    int smoke(bool preview) {
        const CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
        for (page=0;page<4;++page) {
            for (int dpi:{96,120,144,192}) {
                Bitmap image(width*dpi/96,height*dpi/96,PixelFormat32bppRGB);
                {Graphics g(&image);g.ScaleTransform(dpi/96.f,dpi/96.f);render(g);}
                if (preview) {
                    auto name=L"settings-"+std::to_wstring(page)+L"-"+std::to_wstring(dpi)+L".png";
                    if (image.Save(name.c_str(),&png,nullptr)!=Ok) return 5;
                }
            }
            if (controls.size()<7) return 6;
            for (int j=5;j<int(controls.size());++j) {
                auto c=controls[j];
                auto flags=modes.flags();
                activate(j);
                const auto expected=c.action==flip ? flags^c.mask : (flags&~c.mask)|c.value;
                if (modes.flags()!=expected) return 7;
            }
            activate(4);
            if (modes.flags()) return 8;
        }
        return 0;
    }
};

int run(HINSTANCE app,int show,std::wstring_view arg) {
    Panel panel;
    panel.preview=qing::previewFlag();
    const auto className=panel.preview ? L"BaiZhi.Input.Preview.072" : L"BaiZhi.Input.Settings.07";
    panel.testing=arg==L"--smoke" || arg==L"--preview";
    if (!panel.testing) {
        if (panel.preview && !qing::preparePreview()) return 1;
        if (HWND other=FindWindowW(className,nullptr)) {
            ShowWindow(other,SW_RESTORE); SetForegroundWindow(other); return 0;
        }
        panel.modes.open({});
        if (panel.modes.data==&panel.modes.local) {
            MessageBoxW(nullptr,L"无法保存设置，请检查本机的用户目录权限。",L"白纸输入法",MB_ICONERROR);
            return 1;
        }
    }
    WNDCLASSW type{};
    type.hInstance=app;type.lpszClassName=className;
    type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    type.hIcon=LoadIconW(app,MAKEINTRESOURCEW(101));
    type.lpfnWndProc=Panel::dispatch;
    if (!RegisterClassW(&type)) return 2;
    constexpr DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    RECT work{}; SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    UINT dpi=GetDpiForSystem();
    float scale=std::min({dpi/96.f,(work.right-work.left-24)/float(width),(work.bottom-work.top-56)/float(height)});
    RECT r{0,0,LONG(width*scale),LONG(height*scale)};
    AdjustWindowRectExForDpi(&r,style,FALSE,0,dpi);
    int cx=r.right-r.left,cy=r.bottom-r.top;
    auto win=CreateWindowExW(0,className,panel.preview ? L"白纸 0.7.2 · 试打设置" : L"白纸输入法 · 设置",style,
        (work.left+work.right-cx)/2,(work.top+work.bottom-cy)/2,cx,cy,nullptr,nullptr,app,&panel);
    if (!win) return 3;
    if (panel.testing) {
        int result=panel.smoke(arg==L"--preview");
        DestroyWindow(win);return result;
    }
    ShowWindow(win,show);UpdateWindow(win);
    MSG msg{};
    while (GetMessageW(&msg,nullptr,0,0)>0) {TranslateMessage(&msg); DispatchMessageW(&msg);}
    return 0;
}
}
int WINAPI wWinMain(HINSTANCE app,HINSTANCE,PWSTR arg,int show) {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok) return 1;
    int result=run(app,show,arg);
    Gdiplus::GdiplusShutdown(token);
    return result;
}
