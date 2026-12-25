#include "editor.h"

namespace js {
void Editor::resize(int w, int h, UINT dpi, int titleHeight) {
    client_ = box(0,0,w,h);
    titleHeight_ = titleHeight;
    dpi_ = dpi/96.f;
    layout();
}

std::wstring Editor::titleDetails() const {
    if (active_<0) return {};
    const auto &image=docs_[active_].image;
    return std::to_wstring(image.w())+L" \u00d7 "+std::to_wstring(image.h())+L" px  \u00b7  "+
           (format_==SaveFormat::Jpeg ? L"JPEG" : L"PNG");
}

void Editor::layout() {
    const int w = width(client_), h = height(client_);
    compact_ = w < d(875);
    const int gap=d(10), tabHeight=d(32);
    const int tabTop=titleHeight_+gap;
    bar_ = box(0,tabTop+tabHeight+gap,w,d(62.f*0.70f));
    canvas_ = {0,bar_.bottom,w,h};
    viewport_ = ui::inset(canvas_,d(22),d(22));
    buttons_.clear();
    auto add = [this](Action a, RECT r, int i=0) { buttons_.push_back({{a,i},r}); };
    auto capture=box(gap,tabTop,d(148),tabHeight);
    add(Action::New,capture);
    // Center the switch on the gap between Copy and Save.
    const int actionWidth=compact_ ? d(84) : d(103);
    const int mid=w-d(21)-actionWidth;
    const int halfTrack=d(21), labelWidth=d(54);
    const int formatLeft=mid-halfTrack-labelWidth;
    add(Action::Jpeg,box(formatLeft,tabTop,labelWidth,tabHeight));
    add(Action::ToggleFormat,box(mid-halfTrack,tabTop,2*halfTrack,tabHeight));
    add(Action::Png,box(mid+halfTrack,tabTop,labelWidth,tabHeight));
    const int tabGap=d(4);
    const int tabEnd=formatLeft-gap;
    int x = capture.right+gap, room = tabEnd-x+tabGap;
    bool overflow = count()*d(115) > room;
    if (overflow) room -= d(66);
    const int visible = std::max(1,std::min(count(),room/d(115)));
    const int tabWidth = std::min(d(164),room/visible);
    first_ = std::clamp(first_,0,std::max(0,count()-visible));
    if (active_>=0) first_ = std::clamp(first_,std::max(0,active_-visible+1),active_);
    for (int i=first_; i<std::min(count(),first_+visible); ++i, x+=tabWidth) {
        auto r = box(x,tabTop,tabWidth-tabGap,bar_.top-tabTop);
        add(Action::Tab,r,i);
        add(Action::Close,box(r.right-d(32),r.top+(height(r)-d(24))/2,d(24),d(24)),i);
    }
    if (overflow) {
        add(Action::Previous,box(tabEnd-d(61),tabTop,d(29),tabHeight));
        add(Action::Next,box(tabEnd-d(29),tabTop,d(29),tabHeight));
    }

    const int bh=d(36), y=bar_.top+(height(bar_)-bh)/2;
    x = gap;
    const int cell = compact_ ? d(28) : d(33);
    for (int i=0; i<int(palette_.size()); ++i, x+=cell)
        add(Action::Swatch,box(x,y,cell,bh),i);
    add(Action::Custom,box(x,y,cell,bh));
    x += cell + d(29);
    slider_ = box(x,bar_.top,compact_ ? d(92) : d(122),height(bar_));
    widthArea_ = {slider_.left-d(15),bar_.top,slider_.right+d(58)+d(1),bar_.bottom};
    add(Action::Size,widthArea_);
    x = slider_.right+d(67);
    add(Action::Undo,box(x,y,d(36),bh));
    add(Action::Redo,box(x+d(38),y,d(36),bh));
    add(Action::Copy,box(w-d(26)-2*actionWidth,bar_.top,actionWidth,height(bar_)));
    add(Action::Save,box(w-d(16)-actionWidth,bar_.top,actionWidth,height(bar_)));

    placeImage();
}

void Editor::placeImage() {
    if (auto doc=current()) doc->view.position(viewport_,doc->image.w(),doc->image.h());
}

void Editor::add(Surface image) {
    if (!image) return;
    Document doc;
    doc.image=std::move(image);
    doc.id=++serial_;
    docs_.push_back(std::move(doc));
    select(count()-1);
}

void Editor::select(int index) {
    endDrag(false);
    widthRemainder_=0;
    widthFlash_=0;
    active_ = count() ? (index%count()+count())%count() : -1;
    hover_ = {};
    notice_=Notice::None;
    layout();
}

void Editor::remove(int index) {
    if (!document(index)) return;
    endDrag(false);
    docs_.erase(docs_.begin()+index);
    select(std::min(active_-(index<active_),count()-1));
}

bool Editor::anyDirty() const {
    return std::any_of(docs_.begin(),docs_.end(),[](const Document &d){return d.dirty();});
}

bool Editor::enabled(Action a) const {
    switch (a) {
    case Action::None: return false;
    case Action::New: case Action::Jpeg: case Action::ToggleFormat: case Action::Png: return true;
    case Action::Undo: return active_>=0 && docs_[active_].ink.canUndo();
    case Action::Redo: return active_>=0 && docs_[active_].ink.canRedo();
    default: return active_>=0;
    }
}

Target Editor::hit(POINT point) const {
    for (auto it=buttons_.rbegin(); it!=buttons_.rend(); ++it)
        if (inside(it->r,point)) return it->target;
    return {};
}

bool Editor::hover(Target item) {
    if (item.action!=Action::Size) widthRemainder_=0;
    if (hover_==item) return false;
    hover_=item;
    return true;
}

bool Editor::overImage(POINT p) const {
    return active_>=0 && overCanvas(p) && docs_[active_].view.image.Contains(float(p.x),float(p.y));
}

RECT Editor::penTrack() const {
    // Leave room for the full 40 px indicator at the wide end.
    return {slider_.left+d(7),slider_.top,slider_.right-d(20),slider_.bottom};
}

void Editor::setSizeAt(int x) {
    const auto track=penTrack();
    float portion = float(x-track.left) / std::max(1,width(track));
    thickness_ = 1+int(std::lround(39*std::clamp(portion,0.f,1.f)));
}

bool Editor::beginDrag(POINT p, bool pan) {
    auto doc=current();
    if (!doc || dragging()) return false;
    last_=p;
    if (pan && overCanvas(p)) {
        drag_=Drag::Pan;
    } else if (!pan && inside(slider_,p)) {
        drag_=Drag::Size;
        setSizeAt(p.x);
    } else if (overImage(p)) {
        drag_=Drag::Draw;
        auto first=doc->view.toImage({p.x+0.5f,p.y+0.5f});
        pending_=Stroke{{first},color_,float(thickness_)};
    } else return false;
    return true;
}

RECT Editor::move(POINT p) {
    auto doc=current();
    const auto from=std::exchange(last_,p);
    if (!doc || (p.x==from.x && p.y==from.y)) return {};
    switch (drag_) {
    case Drag::Size:
        setSizeAt(p.x);
        return bar_;
    case Drag::Pan:
        doc->view.panX+=p.x-from.x;
        doc->view.panY+=p.y-from.y;
        placeImage();
        return canvas_;
    case Drag::Draw: {
        pending_.append(doc->view.toImage({p.x+0.5f,p.y+0.5f}));
        RECT dirty{std::min(from.x,p.x),std::min(from.y,p.y),
                   std::max(from.x,p.x)+1,std::max(from.y,p.y)+1};
        // Repaint the two corrected bends and their incoming tangent.
        int pad=4+int(std::ceil((thickness_*0.5f+52.f)*doc->view.scale));
        InflateRect(&dirty,pad,pad);
        RECT clipped{};
        IntersectRect(&clipped,&dirty,&canvas_);
        return clipped;
    }
    case Drag::None: return {};
    }
    return {};
}

void Editor::endDrag(bool commit) {
    if (drag_==Drag::Draw) {
        if (commit && current()) current()->ink.commit(std::move(pending_));
        pending_={};
    }
    drag_=Drag::None;
}

void Editor::zoom(float factor, POINT anchor) {
    if (auto doc=current(); doc && !dragging()) {
        auto p=overImage(anchor) ? PointF(float(anchor.x),float(anchor.y)) : ui::center(viewport_);
        doc->view.zoom(viewport_,doc->image.w(),doc->image.h(),factor,p);
    }
}

Action Editor::wheel(POINT p, int delta, bool control) {
    if (!current() || dragging() || !delta) return Action::None;
    if (hit(p).action==Action::Size) {
        // Precision wheels can send several smaller deltas per detent.
        widthRemainder_+=delta;
        const int steps=widthRemainder_/WHEEL_DELTA;
        widthRemainder_%=WHEEL_DELTA;
        if (!steps) return Action::None;
        thickness_=std::clamp(thickness_+steps,1,40);
        return Action::Size;
    }
    widthRemainder_=0;
    if (overImage(p) || control) {
        zoom(std::pow(1.2f,float(delta)/WHEEL_DELTA),p);
        return delta>0 ? Action::ZoomIn : Action::ZoomOut;
    }
    if (overTabs(p)) {
        const auto step=delta>0 ? Action::Previous : Action::Next;
        change({step});
        return step;
    }
    return Action::None;
}

RECT Editor::widthFeedback(float intensity) {
    widthFlash_=std::clamp(intensity,0.f,1.f);
    return widthArea_;
}

void Editor::change(Target t) {
    if (!enabled(t.action) || dragging()) return;
    auto doc=current();
    switch (t.action) {
    case Action::Tab: select(t.index); break;
    case Action::Previous: select(active_-1); break;
    case Action::Next: select(active_+1); break;
    case Action::Jpeg: format_=SaveFormat::Jpeg; break;
    case Action::Png: format_=SaveFormat::Png; break;
    case Action::ToggleFormat:
        format_=format_==SaveFormat::Jpeg ? SaveFormat::Png : SaveFormat::Jpeg;
        break;
    case Action::Swatch: color_=palette_.at(t.index); break;
    case Action::Undo: doc->ink.undo(); break;
    case Action::Redo: doc->ink.redo(); break;
    case Action::ZoomOut: zoom(0.8f,{}); break;
    case Action::Actual:
        doc->view={};
        doc->view.fit=false;
        placeImage();
        break;
    case Action::ZoomIn: zoom(1.25f,{}); break;
    case Action::Fit: doc->view.fit=true; placeImage(); break;
    default: break;
    }
}
} // namespace js
