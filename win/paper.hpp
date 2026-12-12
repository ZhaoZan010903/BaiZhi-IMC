#pragma once
#include <gdiplus.h>
#include <cmath>
#include <string>
#include <string_view>
#include <initializer_list>
#include <vector>

namespace paper {
using namespace Gdiplus;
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
}
