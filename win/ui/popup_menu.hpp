#pragma once
#include "candidate_window.hpp"
#include <baizhi/session.hpp>
#include <algorithm>
#include <array>
#include <string_view>

namespace baizhi::menus {
inline constexpr UINT restore=1,hide=2,inCandidates=101,inEditor=102;
inline constexpr UINT firstScheme=-Session::schemeCommand;
inline void scheme(HMENU menu,unsigned current) {
    constexpr const wchar_t* names[]{L"全拼\tnihao",L"小鹤双拼\tnihc",L"自然码双拼\tnihk",L"五笔 86\twqvb"};
    constexpr const wchar_t* titles[]{L"输入方案\t全拼",L"输入方案\t小鹤双拼",L"输入方案\t自然码双拼",L"输入方案\t五笔 86"};
    if (current>=std::size(names)) return;
    HMENU sub=CreatePopupMenu();
    if (!sub) return;
    for (UINT i=0;i<std::size(names);++i) AppendMenuW(sub,MF_STRING,firstScheme+i,names[i]);
    CheckMenuRadioItem(sub,firstScheme,firstScheme+3,firstScheme+current,MF_BYCOMMAND);
    if (!AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(sub),titles[current])) DestroyMenu(sub);
}

inline void position(HMENU menu,bool inText) {
    HMENU sub=CreatePopupMenu();
    if (!sub) return;
    AppendMenuW(sub,MF_STRING,inCandidates,L"在候选栏显示");
    AppendMenuW(sub,MF_STRING,inEditor,L"在编辑框显示");
    CheckMenuRadioItem(sub,inCandidates,inEditor,inText ? inEditor : inCandidates,MF_BYCOMMAND);
    if (!AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(sub),
                     inText ? L"拼音位置\t编辑框" : L"拼音位置\t候选栏")) DestroyMenu(sub);
}
inline int command(UINT id,bool inText) {
    if (id==inCandidates || id==inEditor)
        return (id==inEditor)==inText ? 0 : CandidateWindow::preeditCommand;
    return -int(id);
}
inline bool highContrast() {
    HIGHCONTRASTW hc{};
    hc.cbSize=sizeof(hc);
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0) && (hc.dwFlags&HCF_HIGHCONTRASTON);
}

// Retain the real HMENU, captions, radio state and native navigation. All
// drawing data is scoped to TrackPopupMenuEx's nested message loop, so an
// owner being hidden/destroyed never leaves resources in a host process.
struct Skin {
    struct Row {
        UINT id{};
        bool separator{},submenu{},radio{},checked{},scheme{};
        wchar_t caption[80]{};
    };
    struct Palette { COLORREF paper,ink,muted,accent,hot,line,chip; };
    static constexpr Palette light{RGB(252,253,255),RGB(26,37,57),RGB(88,105,132),
        RGB(26,92,214),RGB(226,238,255),RGB(222,229,240),RGB(235,240,249)};
    static constexpr Palette dark{RGB(36,39,46),RGB(244,247,254),RGB(178,191,212),
        RGB(133,190,255),RGB(45,67,96),RGB(64,71,84),RGB(51,58,71)};
    int dpi;
    Palette colors;
    HBRUSH background;
    HFONT label,detail,icons;
    std::array<Row,24> rows{};
    unsigned count=0;
    int px(int n) const {return MulDiv(n,dpi,96);}
    HFONT font(int height,const wchar_t* face) const {
        return CreateFontW(-px(height),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,face);
    }
    Skin(int scale,bool night) : dpi(scale>0 ? scale : 96),colors(night?dark:light),
        background(CreateSolidBrush(colors.paper)),label(font(14,L"Microsoft YaHei UI")),
        detail(font(12,L"Microsoft YaHei UI")),icons(font(16,L"Segoe MDL2 Assets")) {}
    Skin(const Skin&)=delete;
    Skin& operator=(const Skin&)=delete;
    ~Skin() {
        DeleteObject(icons);DeleteObject(detail);DeleteObject(label);DeleteObject(background);
    }
    void apply(HMENU menu) {
        if (!label || !icons || !detail || !background) return;
        MENUINFO info{};
        info.cbSize=sizeof(info);info.fMask=MIM_BACKGROUND|MIM_STYLE;
        info.hbrBack=background;info.dwStyle=MNS_NOCHECK;
        SetMenuInfo(menu,&info);
        const int n=GetMenuItemCount(menu);
        for (int i=0;i<n && count<rows.size();++i) {
            auto& row=rows[count++];
            MENUITEMINFOW m{};
            m.cbSize=sizeof(m);m.fMask=MIIM_FTYPE|MIIM_ID|MIIM_STRING|MIIM_STATE|MIIM_SUBMENU;
            m.dwTypeData=row.caption;m.cch=UINT(std::size(row.caption));
            if (!GetMenuItemInfoW(menu,i,TRUE,&m)) continue;
            row.id=m.wID;
            row.separator=bool(m.fType&MFT_SEPARATOR);
            row.submenu=m.hSubMenu!=nullptr;
            row.scheme=row.submenu && GetMenuItemID(m.hSubMenu,0)==firstScheme;
            row.radio=row.id==inCandidates || row.id==inEditor ||
                      (row.id>=firstScheme && row.id<=firstScheme+3);
            row.checked=bool(m.fState&MFS_CHECKED);
            if (row.submenu) apply(m.hSubMenu);
            m.fMask=MIIM_FTYPE|MIIM_DATA;
            m.fType|=MFT_OWNERDRAW;
            m.dwItemData=reinterpret_cast<ULONG_PTR>(&row);
            SetMenuItemInfoW(menu,i,TRUE,&m);
        }
    }
    const Row* find(ULONG_PTR id) const {
        for (unsigned i=0;i<count;++i)
            if (id==reinterpret_cast<ULONG_PTR>(&rows[i])) return &rows[i];
        return nullptr;
    }
    int width(const Row& row) const {
        if (row.id==inCandidates || row.id==inEditor) return px(166);
        return px(std::wstring_view(row.caption).find(L"Ctrl+")!=std::wstring_view::npos ||
                  row.id==5 ? 246 : 208);
    }
    int height(const Row& row) const {return px(row.separator ? 9 : 36);}
    static wchar_t glyph(const Row& row) {
        if(row.id>=40 && row.id<=44) return 0xe718;
        if(row.id>=50 && row.id<=54) return 0xe77a;
        if(row.id==30 || (row.id>=60 && row.id<=64)) return 0xe77b;
        if(row.id>=70 && row.id<=74) return 0xed1a;
        if(row.id>=80 && row.id<=84) return 0xe74d;
        if(row.id>=110 && row.id<=114) return 0xe74a;
        if(row.id>=120 && row.id<=124) return 0xe74b;
        if (row.submenu) return row.scheme ? 0xe765 : 0xe8a7;
        if (row.radio) return row.checked ? 0xe73e : 0;
        switch (row.id) {
        case restore:return 0xe72c;
        case hide:case -CandidateWindow::statusCommand:
            return row.caption[0]==L'显' ? 0xe890 : 0xed1a;
        case 3:return 0xe774;
        case 4:return 0xe8d2;
        case 5:return 0xe8ba;
        case 6:return 0xe76e;
        case -CandidateWindow::dictionaryCommand:return 0xe82d;
        case -CandidateWindow::settingsCommand:return 0xe713;
        default:return 0;
        }
    }
    void draw(const Row& row,HDC dc,RECT area,bool hot) const {
        FillRect(dc,&area,background);
        int mid=(area.top+area.bottom)/2;
        int saved=SaveDC(dc);
        SelectObject(dc,GetStockObject(NULL_PEN));
        SelectObject(dc,GetStockObject(DC_BRUSH));
        SetBkMode(dc,TRANSPARENT);
        if (row.separator) {
            SetDCBrushColor(dc,colors.line);
            Rectangle(dc,area.left+px(12),mid,area.right-px(12),mid+px(1)+1);
            RestoreDC(dc,saved);
            return;
        }
        bool active=hot && row.submenu && colors.paper==light.paper;
        if (hot) {
            SetDCBrushColor(dc,active ? colors.accent : colors.hot);
            RoundRect(dc,area.left+px(4),area.top+px(1),area.right-px(row.submenu?1:4),area.bottom-px(1),px(13),px(13));
        }
        auto text=[&](std::wstring_view s,HFONT face,COLORREF color,int left,int right,UINT align) {
            SelectObject(dc,face);
            SetTextColor(dc,color);
            RECT rect{left,area.top,right,area.bottom};
            DrawTextW(dc,s.data(),int(s.size()),&rect,align|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        };
        const auto tone=active ? colors.paper : hot || row.checked ? colors.accent : colors.ink;
        auto icon=glyph(row);
        if (icon) text({&icon,1},icons,hot || row.checked ? tone : colors.muted,
                       area.left+px(10),area.left+px(38),DT_CENTER);
        std::wstring_view caption=row.caption;
        auto tab=caption.find(L'\t');
        int right=area.right-px(row.submenu ? 29 : 16);
        if (tab!=caption.npos) {
            auto hint=caption.substr(tab+1);
            SIZE size{};
            SelectObject(dc,detail);
            GetTextExtentPoint32W(dc,hint.data(),int(hint.size()),&size);
            int left=right-size.cx;
            if (row.submenu) {
                SetDCBrushColor(dc,hot ? colors.paper : colors.chip);
                RoundRect(dc,left-px(7),mid-px(10),right+px(7),mid+px(10),px(10),px(10));
            }
            text(hint,detail,row.submenu ? colors.accent : colors.muted,left-px(2),right,DT_RIGHT);
            right=left-px(10);
        }
        text(caption.substr(0,tab),label,tone,area.left+px(43),right,DT_LEFT);
        RestoreDC(dc,saved);
    }
};

// Never interpret an unrelated control's itemData as one of our rows.
inline constexpr wchar_t property[]=L"BaiZhi-IMC.MenuSkin";
inline bool handle(HWND owner,UINT message,LPARAM data) {
    if (message!=WM_MEASUREITEM && message!=WM_DRAWITEM) return false;
    auto skin=static_cast<const Skin*>(GetPropW(owner,property));
    if (!skin) return false;
    if (message==WM_MEASUREITEM) {
        auto m=reinterpret_cast<MEASUREITEMSTRUCT*>(data);
        if (!m || m->CtlType!=ODT_MENU || !m->itemData) return false;
        auto row=skin->find(m->itemData);
        if (!row) return false;
        m->itemWidth=skin->width(*row);
        m->itemHeight=skin->height(*row);
        return true;
    }
    if (message==WM_DRAWITEM) {
        auto d=reinterpret_cast<DRAWITEMSTRUCT*>(data);
        if (!d || d->CtlType!=ODT_MENU || !d->itemData) return false;
        auto row=skin->find(d->itemData);
        if (!row) return false;
        skin->draw(*row,d->hDC,d->rcItem,bool(d->itemState&ODS_SELECTED));
        return true;
    }
    return false;
}

inline UINT track(HMENU menu,HWND owner,POINT cursor,int dpi,bool darkMode,bool avoidOwner=true) {
    if (!menu) return 0;
    Skin skin(dpi,darkMode);
    if (!highContrast() && !GetPropW(owner,property) && SetPropW(owner,property,&skin)) skin.apply(menu);
    TPMPARAMS params{sizeof(params),{}};
    GetWindowRect(owner,&params.rcExclude);
    if (cursor.x==-1 && cursor.y==-1) cursor={params.rcExclude.left,params.rcExclude.bottom};
    const auto id=TrackPopupMenuEx(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON|TPM_VERTICAL,
        cursor.x,cursor.y,owner,avoidOwner?&params:nullptr);
    DestroyMenu(menu);
    if (GetPropW(owner,property)==&skin) RemovePropW(owner,property);
    return id;
}
}
