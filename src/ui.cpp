#include "ui.h"

namespace js::ui {
using namespace Gdiplus;
void fill(Graphics &g, RECT r, Pixel color, BYTE alpha) {
    SolidBrush b(rgb(color,alpha));
    g.FillRectangle(&b,rect(r));
}

void roundBox(Graphics &g, RECT r, float radius, Pixel color, BYTE alpha) {
    auto [x,y,w,h] = rect(r);
    const float d = std::min({2*radius,w,h});
    if (d <= 0) return;
    GraphicsPath path;
    path.AddArc(x,y,d,d,180,90);
    path.AddArc(x+w-d,y,d,d,270,90);
    path.AddArc(x+w-d,y+h-d,d,d,0,90);
    path.AddArc(x,y+h-d,d,d,90,90);
    path.CloseFigure();
    SolidBrush b(rgb(color,alpha));
    g.FillPath(&b,&path);
}

void label(Graphics &g, RECT r, std::wstring_view value, float px, Pixel color,
           bool bold, StringAlignment align) {
    if (width(r) < 1 || height(r) < 1 || value.empty()) return;
    Font font(L"Segoe UI",px,bold ? FontStyleBold : FontStyleRegular,UnitPixel);
    StringFormat format;
    format.SetAlignment(align);
    format.SetLineAlignment(StringAlignmentCenter);
    format.SetFormatFlags(StringFormatFlagsNoWrap);
    format.SetTrimming(StringTrimmingEllipsisCharacter);
    SolidBrush brush(rgb(color));
    g.DrawString(value.data(),static_cast<INT>(value.size()),&font,rect(r),&format,&brush);
}

void circle(Graphics &g, PointF c, float radius, Pixel color, float stroke) {
    const RectF r(c.X-radius,c.Y-radius,2*radius,2*radius);
    if (stroke>0) {
        Pen p(rgb(color),stroke);
        g.DrawEllipse(&p,r);
    } else {
        SolidBrush b(rgb(color));
        g.FillEllipse(&b,r);
    }
}

void icon(Graphics &g, Icon type, PointF position, float size, Pixel color) {
    const auto state = g.Save();
    g.TranslateTransform(position.X - size/2, position.Y - size/2);
    g.ScaleTransform(size/24.f,size/24.f);
    Pen pen(rgb(color),1.95f);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    auto path = [&](std::initializer_list<PointF> points) {
        g.DrawLines(&pen,points.begin(),static_cast<INT>(points.size()));
    };
    switch (type) {
    case Icon::Snip:
        path({{3,9},{3,4},{9,4}}); path({{15,4},{21,4},{21,9}});
        path({{3,15},{3,20},{9,20}}); path({{15,20},{21,20},{21,15}});
        path({{12,8},{12,16}}); path({{8,12},{16,12}}); break;
    case Icon::Redo:
    case Icon::Undo:
        if (type==Icon::Redo) { g.TranslateTransform(24,0); g.ScaleTransform(-1,1); }
        path({{9,4},{3,10},{9,16}});
        g.DrawBezier(&pen,3,10,13,10,19,8,21,19); break;
    case Icon::Copy:
        g.DrawRectangle(&pen,8,8,12,13); path({{4,16},{3,16},{3,3},{15,3},{15,4}}); break;
    case Icon::Save:
        path({{3,3},{16,3},{21,8},{21,21},{3,21},{3,3}});
        path({{7,3},{7,9},{15,9},{15,3}}); path({{7,21},{7,14},{17,14},{17,21}}); break;
    case Icon::Plus: path({{12,4},{12,20}}); path({{4,12},{20,12}}); break;
    case Icon::Close: path({{6,6},{18,18}}); path({{6,18},{18,6}}); break;
    case Icon::Left: path({{15,5},{8,12},{15,19}}); break;
    case Icon::Right: path({{9,5},{16,12},{9,19}}); break;
    case Icon::Image:
        g.DrawRectangle(&pen,2,4,20,16); g.DrawEllipse(&pen,6,7,3,3);
        path({{4,20},{9,14},{12,17},{17,11},{22,16}}); break;
    case Icon::Select:
        path({{3,8},{3,4},{7,4}}); path({{17,4},{21,4},{21,8}});
        path({{3,16},{3,20},{7,20}}); path({{17,20},{21,20},{21,16}});
        path({{11,4},{13,4}}); path({{11,20},{13,20}});
        circle(g,{3,12},1,color); circle(g,{21,12},1,color); break;
    case Icon::Check: path({{4,12},{10,18},{21,6}}); break;
    }
    g.Restore(state);
}
} // namespace js::ui
