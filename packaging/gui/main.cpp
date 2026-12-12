#include "install.hpp"
#include <commctrl.h>
#include <dwmapi.h>
#include <thread>
#include "design.hpp"

namespace paper {
int preview() {
    const CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    State s;
    for(auto page:{Page::welcome,Page::busy,Page::error,Page::success,Page::testing}) {
        s.page=page; s.step=1; s.error=22;
        for(auto dpi:{96,120,144,192}) {
            Bitmap image(width*dpi/96,height*dpi/96,PixelFormat32bppRGB);
            {Graphics g(&image);g.ScaleTransform(dpi/96.f,dpi/96.f);render(g,s);}
            const auto name=L"installer-"+std::to_wstring(int(page))+L"-"+std::to_wstring(dpi)+L".png";
            if(image.Save(name.c_str(),&png,nullptr)!=Ok) return 1;
        }
    }
    return 0;
}
struct Window {
    HWND window{}, buttons[6]{};
    State state;
    std::thread task;
    std::unique_ptr<Bitmap> frame;
    float scale=1;
    ULONGLONG started{};
    bool motion=true;
    bool visible(int id) const {
        if(id==primary || id==closeBtn) return !state.locked();
        if(id==trial) return !state.locked() && state.page!=Page::success;
        return true;
    }
    static LRESULT CALLBACK buttonProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR ctx) {
        auto self=reinterpret_cast<Window*>(ctx);
        auto& s=self->state;
        auto mark=[&](int& value,int next){
            if(value!=next) {value=next; self->paint();}
        };
        switch(msg) {
        case WM_MOUSEMOVE:
            if(s.hot!=int(id)) {
                TRACKMOUSEEVENT hover{sizeof(TRACKMOUSEEVENT),TME_LEAVE,h,0};
                TrackMouseEvent(&hover);
                mark(s.hot,int(id));
            }
            break;
        case WM_MOUSELEAVE: if(s.hot==int(id)) mark(s.hot,0); break;
        case WM_SETFOCUS: if(GetKeyState(VK_LBUTTON)>=0) mark(s.focus,int(id)); break;
        case WM_KILLFOCUS: if(s.focus==int(id)) mark(s.focus,0); break;
        case WM_LBUTTONDOWN: s.focus=0; mark(s.pressed,int(id)); break;
        case WM_LBUTTONUP: case WM_CAPTURECHANGED: mark(s.pressed,0); break;
        case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr,IDC_HAND)); return TRUE;
        }
        return DefSubclassProc(h,msg,wp,lp);
    }
    void buttonsForPage() {
        state.hot=state.pressed=state.focus=0;
        SetWindowTextW(buttons[primary],state.action());
        for(int i=1;i<=5;++i) ShowWindow(buttons[i],visible(i)?SW_SHOWNOACTIVATE:SW_HIDE);
        if(!state.locked()) SetFocus(window);
        started=GetTickCount64();
        SetTimer(window,1,40,nullptr);
        paint();
    }
    void resize(int dpi, RECT* suggested=nullptr) {
        MONITORINFO m{};
        m.cbSize=sizeof(m);
        GetMonitorInfoW(suggested ? MonitorFromRect(suggested,MONITOR_DEFAULTTONEAREST) :
            MonitorFromWindow(window,MONITOR_DEFAULTTOPRIMARY),&m);
        const int w=m.rcWork.right-m.rcWork.left, h=m.rcWork.bottom-m.rcWork.top;
        scale=std::min({dpi/96.f,(w-10.f)/width,(h-10.f)/height});
        auto scaled=[&](float n){return int(n*scale+.5f);};
        int cx=scaled(width),cy=scaled(height);
        frame=std::make_unique<Bitmap>(cx,cy,PixelFormat32bppRGB);
        SetWindowPos(window,nullptr,suggested?suggested->left:m.rcWork.left+(w-cx)/2,
                     suggested?suggested->top:m.rcWork.top+(h-cy)/2,cx,cy,SWP_NOZORDER|SWP_NOACTIVATE);
        for(int i=1;i<=5;i++) {
            auto b=bounds(i);
            SetWindowPos(buttons[i],nullptr,scaled(b.X),scaled(b.Y),scaled(b.Width),scaled(b.Height),
                       SWP_NOACTIVATE|SWP_NOZORDER);
        }
        paint();
    }
    void paint() {
        if(!frame) return;
        {Graphics g(frame.get());g.ScaleTransform(scale,scale);render(g,state);}
        RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
    }
    void start(bool testing) {
        if(state.locked()) return;
        state.page=testing?Page::testing:Page::busy;
        state.step=0;
        buttonsForPage();
        task=std::thread([h=window,testing]{
            HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
            int result=testing?tryIt(false):install(h);
            if(SUCCEEDED(hr)) CoUninitialize();
            PostMessageW(h,finished,result,testing);
        });
    }
    LRESULT handle(UINT msg,WPARAM wp,LPARAM lp) {
        switch(msg) {
        case WM_CREATE: {
            const wchar_t* names[]={L"",state.action(),L"先试打",L"源码与许可",L"最小化",L"关闭"};
            for(int i=1;i<=5;i++) {
                buttons[i]=CreateWindowExW(0,L"BUTTON",names[i],WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
                    0,0,1,1,window,reinterpret_cast<HMENU>(INT_PTR(i)),GetModuleHandleW(nullptr),nullptr);
                if(!buttons[i]) return -1;
                SetWindowSubclass(buttons[i],buttonProc,i,reinterpret_cast<DWORD_PTR>(this));
            }
            BOOL animation=TRUE;
            SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animation,0);
            motion=animation;
            DWORD rounding=2;
            DwmSetWindowAttribute(window,33,&rounding,sizeof(rounding));
            const MARGINS border{1,1,1,1};
            DwmExtendFrameIntoClientArea(window,&border);
            resize(GetDpiForWindow(window));
            buttonsForPage();
            return 0;
        }
        case WM_TIMER: {
            if(IsIconic(window)) return 0;
            const float seconds=(GetTickCount64()-started)/1000.f;
            if(!motion || (state.page!=Page::busy && seconds>2.5f)) {
                KillTimer(window,1); state.phase=0;
            } else state.phase=seconds*2.513274f;
            paint(); return 0;
        }
        case WM_DPICHANGED: resize(HIWORD(wp),reinterpret_cast<RECT*>(lp)); return 0;
        case WM_LBUTTONDOWN:
            ReleaseCapture(); SendMessageW(window,WM_NCLBUTTONDOWN,HTCAPTION,lp); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_DRAWITEM: {
            auto d=reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if(frame) {
                auto b=bounds(d->CtlID);
                Graphics g(d->hDC);
                g.DrawImage(frame.get(),0,0,INT(b.X*scale+.5f),INT(b.Y*scale+.5f),
                            int(d->rcItem.right),int(d->rcItem.bottom),UnitPixel);
            }
            return TRUE;
        }
        case WM_PAINT: {
            PAINTSTRUCT p{};
            HDC dc=BeginPaint(window,&p);
            if(frame) {Graphics g(dc);g.DrawImage(frame.get(),0,0,int(frame->GetWidth()),int(frame->GetHeight()));}
            EndPaint(window,&p);return 0;
        }
        case WM_COMMAND:
            if(HIWORD(wp)!=BN_CLICKED) break;
            switch(LOWORD(wp)) {
            case primary: if(state.page==Page::success) SendMessageW(window,WM_CLOSE,0,0);
                          else start(false);
                          break;
            case trial: start(true); break;
            case source: ShellExecuteW(window,L"open",L"https://github.com/ZhaoZan010903/BaiZhi-IMC/blob/v0.6.0/NOTICE.md",
                                       nullptr,nullptr,SW_SHOWNORMAL); break;
            case minimize: ShowWindow(window,SW_MINIMIZE); break;
            case closeBtn: SendMessageW(window,WM_CLOSE,0,0); break;
            }
            return 0;
        case progress: state.step=static_cast<int>(wp);paint();return 0;
        case finished:
            if(task.joinable()) task.join();
            state.error=static_cast<int>(wp);
            state.page=wp ? Page::error : lp ? Page::welcome : Page::success;
            buttonsForPage();
            if(IsIconic(window)) FlashWindow(window,TRUE);
            return 0;
        case WM_CLOSE: if(!state.locked()) DestroyWindow(window);return 0;
        case WM_DESTROY: PostQuitMessage(0);return 0;
        }
        return DefWindowProcW(window,msg,wp,lp);
    }
    static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
        auto p=reinterpret_cast<Window*>(GetWindowLongPtrW(h,GWLP_USERDATA));
        if(msg==WM_NCCREATE) {
            p=static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            p->window=h;
            SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));
        }
        return p ? p->handle(msg,wp,lp) : DefWindowProcW(h,msg,wp,lp);
    }
    int show(HINSTANCE instance,bool smoke) {
        WNDCLASSW c{};
        c.lpfnWndProc=proc; c.hInstance=instance; c.lpszClassName=L"BaiZhiIME.Install";
        c.hCursor=LoadCursorW(nullptr,IDC_ARROW); c.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));
        if(!RegisterClassW(&c)) return 2;
        state.upgrade=fs::is_regular_file(programs()/L"QingIME"/L".qingime-files");
        if(!CreateWindowExW(WS_EX_APPWINDOW,c.lpszClassName,L"白纸输入法 · 安装",
            WS_POPUP|WS_MINIMIZEBOX|WS_SYSMENU|WS_CLIPCHILDREN,0,0,width,height,
            nullptr,nullptr,instance,this)) return 3;
        if(smoke) {
            for(int dpi:{96,120,144,192}) {
                resize(dpi);
                for(int id=1;id<=5;id++) {
                    RECT b{};GetClientRect(buttons[id],&b);
                    if(b.right<=0 || b.bottom<=0) return 5;
                }
            }
            // Navigate actual window controls without touching the desktop
            // keyboard, starting a trial or requesting elevation.
            for(int i=1;i<=5;++i)
                if(!(GetWindowLongPtrW(buttons[i],GWL_STYLE)&WS_TABSTOP)) return 6;
            for(auto page:{Page::busy,Page::error,Page::testing,Page::success,Page::welcome}) {
                state.page=page;
                buttonsForPage();
                for(int i=1;i<=5;++i)
                    if(bool(GetWindowLongPtrW(buttons[i],GWL_STYLE)&WS_VISIBLE)!=visible(i)) return 7;
            }
            DestroyWindow(window);return 0;
        }
        ShowWindow(window,SW_SHOWNORMAL);
        UpdateWindow(window);
        MSG msg{};
        while(GetMessageW(&msg,nullptr,0,0)>0) {
            if(msg.message==WM_KEYDOWN) {
                if(msg.wParam==VK_ESCAPE) {SendMessageW(window,WM_CLOSE,0,0);continue;}
                if(msg.wParam==VK_RETURN && !(msg.lParam&(1<<30))) {
                    HWND button=GetFocus();
                    if(IsChild(window,button)) SendMessageW(button,BM_CLICK,0,0);
                    else if(!state.locked()) SendMessageW(buttons[primary],BM_CLICK,0,0);
                    continue;
                }
                if(msg.wParam==VK_TAB) {
                    SetFocus(GetNextDlgTabItem(window,IsChild(window,GetFocus())?GetFocus():nullptr,
                        GetKeyState(VK_SHIFT)<0));continue;
                }
            }
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        if(task.joinable()) task.join();
        return 0;
    }
};
} // namespace paper

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR command,int) try {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    std::wstring_view mode(command);
    if(mode==L"--install-machine") return paper::machine();
    bool check=mode==L"--check";
    if(check) {if(int result=paper::tryIt(true)) return result;}
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok) return 1;
    int result=mode==L"--preview" ? paper::preview() : paper::Window().show(instance,check);
    Gdiplus::GdiplusShutdown(token);
    return result;
} catch(...) {return 1;}
