#include <baizhi/version.h>
#include "custom.hpp"
#include "preview_profile.hpp"
#include <commdlg.h>
#include <filesystem>
#include <vector>

namespace {
constexpr int body=201, importButton=202, exportButton=203, saving=204, title=206, counter=207;
constexpr wchar_t caption[]=L"白纸输入法 · 个人词库";
using namespace baizhi;

std::wstring readEdit(HWND dlg) {
    HWND edit=GetDlgItem(dlg,body);
    std::wstring s(GetWindowTextLengthW(edit)+1,0);
    s.resize(GetWindowTextW(edit,s.data(),int(s.size())));
    return s;
}
std::wstring normal(std::wstring_view text) {
    std::wstring s;
    for(wchar_t c:text) {
        if (c==L'\r') continue;
        if(c==L'\n') s+=L'\r';
        s+=c;
    }
    return s;
}
bool transfer(HWND dlg,bool save) {
    wchar_t file[32768]{};
    OPENFILENAMEW o{};
    o.lStructSize=sizeof o;
    o.hwndOwner=dlg; o.lpstrFile=file; o.nMaxFile=32768; o.lpstrDefExt=L"txt";
    o.lpstrFilter=L"UTF-8 词库 (*.txt, *.tsv)\0*.txt;*.tsv\0所有文件\0*.*\0\0";
    o.Flags=OFN_NOCHANGEDIR|OFN_EXPLORER|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if (!(save?GetSaveFileNameW(&o):GetOpenFileNameW(&o))) return true;
    if (save) {
        auto s=readEdit(dlg);
        std::string u(3+s.size()*4,0);
        u[0]=char(0xef);u[1]=char(0xbb);u[2]=char(0xbf);
        auto n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),u.data()+3,int(u.size()-3),nullptr,nullptr);
        if(!n && !s.empty()) return false;
        auto f=CreateFileW(file,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(f==INVALID_HANDLE_VALUE) return false;
        DWORD written{};
        bool ok=WriteFile(f,u.data(),n+3,&written,nullptr) && written==DWORD(n+3);
        CloseHandle(f);
        return ok;
    }
    auto f=CreateFileW(file,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok=GetFileSizeEx(f,&size) && size.QuadPart>0 && size.QuadPart<=2000003;
    std::string u(ok?size.LowPart:0,0);
    DWORD got{};
    ok=ok && ReadFile(f,u.data(),DWORD(u.size()),&got,nullptr) && got==u.size();
    CloseHandle(f);
    if(!ok || u.find('\0')!=std::string::npos) return false;
    if(u.starts_with("\xef\xbb\xbf")) u.erase(0,3);
    std::wstring s(u.size(),0);
    s.resize(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,u.data(),int(u.size()),s.data(),int(s.size())));
    if(s.empty()) return false;
    auto text=readEdit(dlg);
    if(!text.empty() && text.back()!=L'\n') text+=L"\r\n";
    text+=normal(s);
    if(text.size()>UserLexicon::limit) return false;
    SetDlgItemTextW(dlg,body,text.c_str());
    SendDlgItemMessageW(dlg,body,EM_SETMODIFY,TRUE,0);
    return true;
}
struct Editor {
    UserLexicon lex;
    HFONT heading{};
    bool test{},preview{};
    ~Editor(){if(heading) DeleteObject(heading);}
    static INT_PTR CALLBACK dialog(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
        auto self=reinterpret_cast<Editor*>(GetWindowLongPtrW(dlg,DWLP_USER));
        if(msg==WM_INITDIALOG) {
            self=reinterpret_cast<Editor*>(l);
            SetWindowLongPtrW(dlg,DWLP_USER,l);
            if (self->preview) SetWindowTextW(dlg,L"白纸 " BAIZHI_VERSION_W L" · 试打专用词库");
            SendMessageW(dlg,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCE(101))));
            self->heading=CreateFontW(-MulDiv(21,int(GetDpiForWindow(dlg)),96),0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
            SendDlgItemMessageW(dlg,title,WM_SETFONT,reinterpret_cast<WPARAM>(self->heading),TRUE);
            SendDlgItemMessageW(dlg,body,EM_SETLIMITTEXT,UserLexicon::limit,0);
            SendDlgItemMessageW(dlg,body,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(8,8));
            self->lex.open(self->test ? L":disabled:" : L"");
            SetDlgItemTextW(dlg,body,std::wstring(self->lex.source()).c_str());
            SendDlgItemMessageW(dlg,body,EM_SETMODIFY,FALSE,0);
            if(self->test) {
                wchar_t label[32]{}, name[32]{};
                GetDlgItemTextW(dlg,title,label,32);
                GetWindowTextW(dlg,name,32);
                const bool valid=GetDlgItem(dlg,body) && std::wstring_view(label)==L"个人词库" &&
                    std::wstring_view(name)==L"白纸输入法" && SendMessageW(dlg,WM_GETICON,ICON_SMALL,0);
                EndDialog(dlg,valid ? 0 : 1);
                return TRUE;
            }
            return TRUE;
        }
        if (msg==WM_CTLCOLORSTATIC || msg==WM_CTLCOLORDLG) {
            if(msg==WM_CTLCOLORSTATIC) {
                auto dc=reinterpret_cast<HDC>(w);
                SetBkColor(dc,RGB(255,255,255));
                SetTextColor(dc,GetDlgCtrlID(reinterpret_cast<HWND>(l))==title ? RGB(22,29,39):RGB(77,91,111));
            }
            return reinterpret_cast<INT_PTR>(GetStockObject(WHITE_BRUSH));
        }
        if(!self) return FALSE;
        if(msg==WM_CLOSE) {msg=WM_COMMAND;w=IDCANCEL;}
        if(msg==WM_COMMAND) {
            auto id=LOWORD(w);
            if(id==body && HIWORD(w)==EN_CHANGE) {
                auto label=std::to_wstring(GetWindowTextLengthW(GetDlgItem(dlg,body)))+L" / 500,000 字符";
                SetDlgItemTextW(dlg,counter,label.c_str());return TRUE;
            }
            if(id==importButton || id==exportButton) {
                if(!transfer(dlg,id==exportButton)) MessageBoxW(dlg,L"读写失败。请检查文件权限、UTF-8 编码和词库大小。",caption,MB_ICONWARNING);
                return TRUE;
            }
            if(id==saving || id==IDOK) {
                std::wstring error;
                if(!UserLexicon::save({},readEdit(dlg),error)) {
                    MessageBoxW(dlg,error.c_str(),caption,MB_ICONWARNING);return TRUE;
                }
                EndDialog(dlg,0);return TRUE;
            }
            if(id==IDCANCEL) {
                if(SendDlgItemMessageW(dlg,body,EM_GETMODIFY,0,0) &&
                   MessageBoxW(dlg,L"放弃还没保存的修改？",caption,MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES)
                    return TRUE;
                EndDialog(dlg,0);return TRUE;
            }
        }
        return FALSE;
    }
};
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,PWSTR args,int) {
    Editor app;
    app.test=std::wstring_view(args)==L"--smoke";
    app.preview=!app.test && baizhi::previewFlag();
    if (app.preview && !baizhi::preparePreview()) return 2;
    return int(DialogBoxParamW(h,MAKEINTRESOURCEW(200),nullptr,Editor::dialog,reinterpret_cast<LPARAM>(&app)));
}
