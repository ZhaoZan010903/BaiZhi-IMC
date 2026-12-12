#pragma once
#include <gdiplus.h>
#include <cmath>
#include <string>
#include <string_view>
#include <initializer_list>
#include <vector>

namespace paper {
using namespace Gdiplus;
constexpr int width=800,height=486;
enum Button {primary=1, trial, source, minimize, closeBtn};
enum class Page {welcome,busy,success,error,testing};
struct State {
    Page page=Page::welcome;
    bool upgrade=false;
    int step=0, error=0;
    float phase=0;
    int hot=0,pressed=0,focus=0;
    bool locked() const {return page==Page::busy || page==Page::testing;}
    const wchar_t* action() const {
        if(page==Page::success) return L"完成";
        if(page==Page::error) return L"重新尝试";
        return upgrade ? L"立即升级" : L"立即安装";
    }
};
inline RectF bounds(int id) {
    switch(id) {
        case primary: return {48,322,194,54};
        case trial: return {254,322,118,54};
        case source: return {642,428,126,42};
        case minimize: return {699,16,36,36};
        default: return {743,16,36,36};
    }
}
const Color ink(19,31,58), blue(31,89,235), gray(80,100,134);
inline void box(Graphics& g,const RectF& r,REAL radius,const Brush& fill,const Pen* pen=nullptr) {
    GraphicsPath path;
    auto d=2*radius;
    path.AddArc(r.X,r.Y,d,d,180,90);
    path.AddArc(r.GetRight()-d,r.Y,d,d,270,90);
    path.AddArc(r.GetRight()-d,r.GetBottom()-d,d,d,0,90);
    path.AddArc(r.X,r.GetBottom()-d,d,d,90,90);
    path.CloseFigure();
    g.FillPath(&fill,&path);
    if(pen) g.DrawPath(pen,&path);
}
inline void text(Graphics& g,std::wstring_view s,float x,float y,float size,Color color,
                 bool bold=false,bool centered=false,LPCWSTR family=L"Microsoft YaHei UI") {
    Font font(family,size,bold ? FontStyleBold : FontStyleRegular,UnitPixel);
    SolidBrush brush(color);
    StringFormat style(StringFormat::GenericTypographic());
    style.SetAlignment(centered ? StringAlignmentCenter : StringAlignmentNear);
    style.SetLineAlignment(StringAlignmentCenter);
    style.SetFormatFlags(StringFormatFlagsNoWrap|StringFormatFlagsNoClip);
    g.DrawString(s.data(),INT(s.size()),&font,PointF(x,y),&style,&brush);
}
inline void fold(Graphics& g,std::initializer_list<PointF> points,PointF from,PointF to,Color c1,Color c2) {
    LinearGradientBrush fill(from,to,c1,c2);
    fill.SetWrapMode(WrapModeTileFlipXY);
    g.FillPolygon(&fill,points.begin(),INT(points.size()));
}
inline void plane(Graphics& g) {
    // One shared nose, paper creases and a darker underside.
    const PointF tip{747,94}, left{431,196}, mid{530,242}, bottom{547,335},
                 seam{564,260}, tail{668,314}, inner{604,291};
    fold(g,{mid,bottom,inner,tip},{530,236},bottom,Color(78,131,242),Color(15,65,190));
    fold(g,{bottom,seam,inner},bottom,seam,Color(27,77,200),Color(20,43,139));
    fold(g,{mid,bottom,seam,tip},mid,{572,261},Color(107,171,255),Color(205,229,255));
    fold(g,{left,mid,tip},left,tip,Color(107,180,255),Color(27,86,245));
    fold(g,{mid,tip,{524,239}},mid,tip,Color(244,251,255),Color(168,209,255));
    fold(g,{seam,tail,tip},seam,{686,264},Color(38,112,255),Color(24,72,221));
    Pen edge(Color(180,255,255,255),1.2f);
    g.DrawLine(&edge,seam,tip);
}
inline void sketch(Graphics& g,float phase) {
    // A dotted construction grid and hand-drawn loop, behind the folded paper.
    SolidBrush grid(Color(63,93,143,225));
    for(int i=0;i<15;i++) for(int j=0;j<12;j++) {
        float x=409+27*i,y=74+27*j;
        grid.SetColor(Color(BYTE(54*std::min(1.f,(x-390)/125.f)),85,130,213));
        g.FillEllipse(&grid,x,y,1.7f,1.7f);
    }
    Pen rings(Color(47,84,143,229),1.f);
    g.DrawEllipse(&rings,438.f,67.f,345.f,345.f);
    g.DrawArc(&rings,395.f,24.f,431.f,431.f,194.f,42.f);
    g.DrawArc(&rings,395.f,24.f,431.f,431.f,12.f,42.f);
    SolidBrush dot(Color(110,161,249));
    g.FillEllipse(&dot,473.f,128.f,7.f,7.f);
    g.FillEllipse(&dot,712.f,374.f,6.f,6.f);
    GraphicsPath route;
    route.AddBezier(396.f,409.f,490.f,411.f,533.f,354.f,484.f,336.f);
    route.AddBezier(484.f,336.f,433.f,318.f,447.f,396.f,510.f,373.f);
    route.AddBezier(510.f,373.f,536.f,363.f,551.f,340.f,562.f,318.f);
    Pen path(Color(179,63,127,239),2.1f);
    REAL dash[]{2.7f,4.2f};
    path.SetDashPattern(dash,2);
    path.SetDashCap(DashCapRound);
    path.SetDashOffset(-phase*4.f);
    g.DrawPath(&path,&route);
    GraphicsState old=g.Save();
    g.TranslateTransform(0,3.4f*std::sin(phase));
    plane(g);
    g.Restore(old);
}
inline const wchar_t* explain(int code) {
    switch(code) {
        case 4: case 22: return L"Windows 未授权。可以重试，或先体验试打。";
        case 5: case 6: case 10: return L"现有安装文件不匹配，请先用原版卸载。";
        case 8: case 9: case 11: return L"请保存工作，关闭正在用输入法的程序后重试。";
        case 12: return L"旧版恢复未完成，请保留安装目录内的备份。";
        case 13: case 14: case 15: return L"请在 Windows 中文语言选项中检查键盘列表。";
        case 20: case 3: return L"文件校验失败，请重新下载安装包并检查磁盘。";
        case 23: return L"试打程序未正常启动，请重新下载或重试。";
        default: return L"请检查系统权限和可用空间后重试。";
    }
}
inline void drawButton(Graphics& g,const State& s,int id) {
    const bool hot=s.hot==id, down=s.pressed==id;
    auto r=bounds(id);
    float mx=r.X+r.Width/2,my=r.Y+r.Height/2;
    if(s.focus==id) {
        Pen focus(Color(138,178,251),1.5f);
        RectF rect=r; rect.Inflate(3.f,3.f);
        SolidBrush none(Color(0,0,0,0));
        box(g,rect,12,none,&focus);
    }
    if(id==primary) {
        auto base=down ? Color(16,62,188) : hot ? Color(17,81,243) : Color(34,102,249);
        LinearGradientBrush fill(PointF(r.X,r.Y),PointF(r.GetRight(),r.GetBottom()),base,
            down ? Color(6,44,162) : Color(31,73,216));
        box(g,r,12,fill);
        const bool shield=s.page!=Page::success;
        text(g,s.action(),mx+(shield ? 12:0),my,18,Color::White,true,true);
        if(shield) {
            Pen border(Color::White,1.65f);
            GraphicsPath p;
            p.AddLine(89.f,my-6,97.f,my-9); p.AddLine(97.f,my-9,105.f,my-6);
            p.AddBezier(105.f,my-6,105.f,my+4,102.f,my+6,97.f,my+9);
            p.AddBezier(97.f,my+9,92.f,my+6,89.f,my+4,89.f,my-6);
            g.DrawPath(&border,&p);
            g.DrawLine(&border,94.f,my,96.5f,my+2.5f);
            g.DrawLine(&border,96.5f,my+2.5f,100.5f,my-2.f);
        }
    } else if(id==trial) {
        SolidBrush fill(down ? Color(213,228,255) : hot ? Color(238,245,255) : Color::White);
        Pen edge(hot ? blue : Color(196,211,236),1.2f);
        box(g,r,12,fill,&edge);
        text(g,L"先试打",mx,my,16,ink,true,true);
    } else if(id==source) {
        auto col=hot ? blue : gray;
        text(g,L"源码与许可",mx-8,my,13,col,false,true);
        Pen arrow(col,1.4f);
        g.DrawLine(&arrow,mx+35,my+4,mx+43,my-4);
        g.DrawLine(&arrow,mx+36,my-4,mx+43,my-4);
        g.DrawLine(&arrow,mx+43,my-4,mx+43,my+3);
    } else {
        if(hot) {
            SolidBrush hover(id==closeBtn?Color(218,65,73):Color(32,36,79,150));
            box(g,r,8,hover);
        }
        Pen line(hot&&id==closeBtn ? Color(255,255,255) : gray,1.6f);
        if(id==closeBtn) {
            g.DrawLine(&line,mx-5,my-5,mx+5,my+5);
            g.DrawLine(&line,mx+5,my-5,mx-5,my+5);
        } else g.DrawLine(&line,mx-6,my,mx+6,my);
    }
}
inline void render(Graphics& g,const State& s) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    LinearGradientBrush paper(PointF(193,174),PointF(790,352),Color(254,254,253),Color(228,239,255));
    paper.SetWrapMode(WrapModeTileFlipXY);
    g.FillRectangle(&paper,0,0,width,height);
    sketch(g,s.phase);
    LinearGradientBrush logo(PointF(48,31),PointF(74,63),Color(44,135,255),Color(20,68,232));
    box(g,{48,31,34,34},9,logo);
    GraphicsState old=g.Save();
    g.TranslateTransform(49.5f,32.f);
    g.ScaleTransform(.026f,.026f);
    PointF white[]{{58,520},{1100,107},{843,994},{546,802},{422,1050},{346,684}};
    SolidBrush sheet(Color::White); g.FillPolygon(&sheet,white,6);
    fold(g,{{346,684},{422,1050},{470,746},{1100,107}},{346,684},{492,710},Color(159,205,255),Color(218,235,255));
    fold(g,{{422,1050},{470,746},{546,802}},{423,912},{495,798},Color(107,164,255),Color(79,137,246));
    g.Restore(old);
    text(g,L"白纸输入法",94,48,19,ink,true);
    text(g,L"v0.6.0",205,49,14,gray,false,false,L"Segoe UI");
    const wchar_t *first=L"让输入，", *second=L"轻一点。", *sub=L"离线拼音   ·   本机学习   ·   无广告";
    if(s.page==Page::busy) {
        first=s.upgrade ? L"正在升级" : L"正在安装"; second=L"白纸输入法";
        sub=s.step==0 ? L"正在等待 Windows 管理员授权…" :
            s.step==1 ? L"校验文件，注册输入服务…" : L"正在为当前账户启用键盘…";
    } else if(s.page==Page::testing) {
        first=L"试着打出"; second=L"第一行字。"; sub=L"试打只在独立窗口生效，关闭后可继续安装。";
    } else if(s.page==Page::success) {
        first=s.upgrade ? L"升级完成。" : L"安装完成。"; second=L"开始输入吧";
        sub=L"按 Win + 空格，选择「白纸输入法」。";
    } else if(s.page==Page::error) {
        first=s.error==22 ? L"已取消授权" : (s.error>=13 && s.error<=15 ? L"键盘待启用" : L"未能完成");
        second=L"可以重试。"; sub=explain(s.error);
    }
    text(g,first,46,142,43,ink,true);
    text(g,second,46,202,43,blue,true);
    text(g,sub,49,271,s.page==Page::welcome ? 16.f:14.f,gray);
    if(s.locked()) {
        SolidBrush track(Color(224,234,254)), bar(blue);
        box(g,{48,342,320,6},3,track);
        const auto x=48+112*(1.f+std::sin(s.phase*2.5f));
        box(g,{x,342,94,6},3,bar);
    } else {
        drawButton(g,s,primary);
        if(s.page!=Page::success) drawButton(g,s,trial);
    }
    Pen rule(Color(79,144,167,205),1.f); g.DrawLine(&rule,48.f,420.f,752.f,420.f);
    if(s.page==Page::error) {
        text(g,L"错误码 "+std::to_wstring(s.error),48,449,13,gray);
    } else {
        text(g,s.page==Page::success ? L"已经打开的应用可能需要完全退出后重开。" :
               L"保留当前默认输入法和个人词库",48,449,13,gray);
    }
    drawButton(g,s,source); drawButton(g,s,minimize);
    if(!s.locked()) drawButton(g,s,closeBtn);
}
}
