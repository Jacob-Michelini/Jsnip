#include "editor.h"

namespace js {
using namespace Gdiplus;
using namespace ui;

void Editor::drawButton(Graphics &g, const Button &b) const {
    const auto [t,r] = b;
    const auto [action,index] = t;
    const bool on=enabled(action), hot=on && t==hover_;
    const PointF c=center(r);
    auto glyph=[&](Icon image, float size=19, Pixel fg=text) {
        if (hot) roundBox(g,r,d(6),ui::hover);
        icon(g,image,c,d(size),on ? fg : dim);
    };
    auto named=[&](Icon image, std::wstring_view name, Pixel bg, Pixel fg) {
        fill(g,r,on ? bg : subtle);
        const float gap=compact_ ? (image==Icon::Check ? 6.f : 10.f) : 13.f;
        icon(g,image,{float(r.left+d(gap+9)),c.Y},d(18),on ? fg : dim);
        auto caption=r;
        caption.left+=d(gap+20);
        caption.right-=d(gap*0.7f);
        label(g,caption,name,d(13),on ? fg : dim,true);
    };
    switch (action) {
    case Action::New: {
        fill(g,r,hot ? 0x2a5549 : tint);
        icon(g,Icon::Snip,{float(r.left+d(20)),c.Y},d(18),accent);
        label(g,box(r.left+d(33),r.top,d(73),height(r)),L"New snip",d(13),accent,true);
        auto key=box(r.right-d(37),r.top+(height(r)-d(20))/2,d(27),d(20));
        roundBox(g,key,d(4),accent,42);
        label(g,key,L"F1",d(11),text,true);
        break;
    }
    case Action::Tab: {
        const bool chosen=index==active_;
        const bool hovered=hot || hover_==Target{Action::Close,index};
        // The toolbar paints over the lower curves, leaving square tab bases.
        auto body=r;
        body.bottom+=d(8);
        roundBox(g,body,d(8),chosen ? panel : (hovered ? 0x39434f : 0x292f38));
        if (chosen) {
            // Inset the stroke by half its width so its outside follows the tab.
            const float stroke=float(d(2)), radius=float(d(8));
            const float diameter=2*radius-stroke;
            const float top=r.top+stroke/2;
            GraphicsPath edge;
            edge.AddArc(r.left+stroke/2,top,diameter,diameter,180.f,90.f);
            edge.AddArc(r.right-2*radius+stroke/2,top,diameter,diameter,270.f,90.f);
            Pen pen(rgb(accent),stroke);
            g.DrawPath(&pen,&edge);
        }
        const Pixel fg=chosen || hovered ? text : 0xc4cdd7;
        const bool roomy=width(r)>=d(134);
        if (roomy) icon(g,Icon::Image,{r.left+float(d(20)),c.Y},d(16),chosen ? accent : fg);
        auto caption=r;
        caption.left+=d(roomy ? 32 : 10);
        caption.right-=d(31);
        label(g,caption,L"Snip "+std::to_wstring(docs_[index].id),d(13),fg,
              chosen,StringAlignmentNear);
        break;
    }
    case Action::Close:
        if (hot) roundBox(g,r,d(5),0x414853);
        icon(g,Icon::Close,c,d(17),hot ? text : muted); break;
    case Action::Previous: glyph(Icon::Left); break;
    case Action::Next: glyph(Icon::Right); break;
    case Action::Jpeg:
    case Action::Png: {
        const bool jpeg=action==Action::Jpeg;
        const bool selected=jpeg==(format_==SaveFormat::Jpeg);
        label(g,r,jpeg ? L"JPEG" : L"PNG",d(13),selected ? accent : (hot ? text : muted),true);
        break;
    }
    case Action::ToggleFormat: {
        auto track=box(r.left,int(c.Y)-d(10),width(r),2*d(10));
        roundBox(g,track,d(10),hot ? 0x35594f : 0x303b43);
        const float x=format_==SaveFormat::Jpeg ? track.left+d(10) : track.right-d(10);
        circle(g,{x,center(track).Y},7*dpi_,accent);
        break;
    }
    case Action::Swatch: {
        Pixel swatch=palette_[index];
        if (color_==swatch) circle(g,c,d(12),on ? text : dim,1.7f*dpi_);
        else if (hot) circle(g,c,d(12),muted,1.3f*dpi_);
        circle(g,c,d(9),on ? swatch : dim);
        if (swatch==0x0a0c0f) circle(g,c,d(9),dim,dpi_);
        break;
    }
    case Action::Custom: {
        const bool custom=std::find(palette_.begin(),palette_.end(),color_)==palette_.end();
        if (custom) {
            circle(g,c,d(12),text,1.7f*dpi_);
            circle(g,c,d(9),color_);
        } else {
            circle(g,c,d(10),hot ? text : dim,1.35f*dpi_);
            icon(g,Icon::Plus,c,d(13),hot ? text : muted);
        }
        break;
    }
    case Action::Size: {
        const auto track=penTrack();
        const int x0=track.left, x1=track.right;
        const int x=x0+MulDiv(x1-x0,thickness_-1,39);
        const int y=int(c.Y);
        roundBox(g,box(x0,y-d(2),x1-x0,d(4)),d(2),0x414954);
        roundBox(g,box(x0,y-d(2),x-x0,d(4)),d(2),on ? accent : dim);
        const float radius=thickness_*dpi_*0.5f;
        const auto value=box(slider_.right+d(4),y-d(14),d(50),d(28));
        if (on && (hot || drag_==Drag::Size || thickness_<=3))
            circle(g,{float(x),c.Y},std::clamp(radius+2*dpi_,6*dpi_,20.5f*dpi_),hot ? accent : muted,dpi_);
        if (widthFlash_>0) {
            auto alpha=BYTE(155*widthFlash_);
            SolidBrush halo(rgb(accent,alpha));
            const float flash=std::min(21.f*dpi_,std::max(radius,5*dpi_)+(8-4*widthFlash_)*dpi_);
            g.FillEllipse(&halo,x-flash,c.Y-flash,2*flash,2*flash);
            roundBox(g,value,d(6),accent,BYTE(98*widthFlash_));
        }
        if (radius<=0.5f) {
            auto state=g.Save();
            g.SetSmoothingMode(SmoothingModeNone);
            fill(g,box(x,y,1,1),on ? 0xffffff : dim);
            g.Restore(state);
        } else circle(g,{float(x),c.Y},radius,on ? 0xffffff : dim);
        label(g,value,std::to_wstring(thickness_)+L" px",d(13),on ? text : dim); break;
    }
    case Action::Undo: glyph(Icon::Undo,21); break;
    case Action::Redo: glyph(Icon::Redo,21); break;
    case Action::Copy:
        if (notice_==Notice::Copied) named(Icon::Check,L"Copied",0x22574b,accent);
        else named(Icon::Copy,L"Copy",hot ? 0x414b58 : 0x323a45,text);
        break;
    case Action::Save:
        if (notice_==Notice::Saved) named(Icon::Check,L"Saved",0x22574b,accent);
        else named(Icon::Save,L"Save",hot ? 0x89f3d2 : accent,ink);
        break;
    default: break;
    }
}

void Editor::drawTools(Graphics &g) const {
    fill(g,box(0,0,width(client_),bar_.top),tabs);
    if (titleHeight_) {
        label(g,box(d(28),0,d(38),titleHeight_),L"Jsnip",d(12),text,false,StringAlignmentNear);
        label(g,box(d(70),0,d(250),titleHeight_),titleDetails(),d(12),0x939ba5,false,StringAlignmentNear);
    }
    for (const auto &b:buttons_) if (b.r.top<bar_.top) drawButton(g,b);
    fill(g,bar_,panel);
    const auto y=center(bar_).Y;
    for (int x:{int(widthArea_.left),int(widthArea_.right)-d(1)})
        fill(g,box(x,int(y)-d(12),std::max(d(1),1),d(24)),line);
    fill(g,box(0,bar_.bottom-1,width(bar_),1),line);
    for (const auto &b:buttons_) if (inside(bar_,{b.r.left,b.r.top})) drawButton(g,b);
}

void Editor::drawCanvas(Graphics &g) const {
    auto saved=g.Save();
    g.SetClip(rect(canvas_),CombineModeIntersect);
    g.SetSmoothingMode(SmoothingModeNone);
    fill(g,canvas_,canvas);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    if (active_<0) {
        auto c=center(canvas_);
        const int x=int(c.X), y=int(c.Y);
        roundBox(g,box(x-d(34),y-d(68),d(68),d(68)),d(18),tint);
        icon(g,Icon::Snip,{c.X,c.Y-d(34)},d(35),accent);
        label(g,box(0,y+d(13),width(canvas_),d(34)),L"Ready to snip",d(22),text,true);
        label(g,box(0,y+d(49),width(canvas_),d(28)),L"Press F1 or choose New snip to capture a region.",
              d(14),muted);
    } else {
        auto &doc=docs_[active_];
        auto &image=doc.image;
        const auto r=doc.view.image;
        g.SetClip(r,CombineModeIntersect);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        g.SetInterpolationMode(doc.view.scale>=1.f ? InterpolationModeNearestNeighbor : InterpolationModeBilinear);
        Bitmap surface(image.w(),image.h(),image.w()*4,PixelFormat32bppRGB,
                       reinterpret_cast<BYTE *>(image.pixels()));
        ImageAttributes attributes;
        attributes.SetWrapMode(WrapModeTileFlipXY);
        g.DrawImage(&surface,r,0.f,0.f,float(image.w()),float(image.h()),UnitPixel,&attributes);
        g.TranslateTransform(r.X,r.Y);
        g.ScaleTransform(doc.view.scale,doc.view.scale);
        g.SetSmoothingMode(SmoothingModeAntiAlias8x8);
        doc.ink.draw(g);
        if (drag_==Drag::Draw) drawStroke(g,pending_);
    }
    g.Restore(saved);
}

void Editor::paint(HDC target, RECT dirty) const {
    Graphics g(target);
    g.SetClip(rect(dirty));
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    if (dirty.top<canvas_.top) drawTools(g);
    RECT intersection{};
    if (IntersectRect(&intersection,&dirty,&canvas_)) drawCanvas(g);
}
} // namespace js
