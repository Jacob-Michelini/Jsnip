#pragma once
#include "ui.h"
#include <array>

namespace js {
enum class Notice { None, Copied, Saved };
enum class Action {
    None, New, Tab, Close, Previous, Next, Jpeg, ToggleFormat, Png, Swatch, Custom, Size,
    Undo, Redo, Copy, Save, ZoomOut, Actual, ZoomIn, Fit
};
struct Target {
    Action action = Action::None;
    int index = 0;
    bool operator==(const Target &) const = default;
};
struct Button {
    Target target;
    RECT r;
};

class Editor {
    enum class Drag { None, Draw, Pan, Size };
    Drag drag_ = Drag::None;
    POINT last_{};
    Stroke pending_{};
    int active_ = -1, first_ = 0, serial_ = 0;
    std::vector<Document> docs_;
    std::vector<Button> buttons_;
    RECT client_{}, bar_{}, canvas_{}, viewport_{}, slider_{}, widthArea_{};
    int titleHeight_ = 0;
    bool compact_ = false;
    float dpi_ = 1;
    int thickness_ = 5, widthRemainder_ = 0;
    float widthFlash_ = 0;
    static constexpr std::array<Pixel,7> palette_ = {
        0xff5c69,0xffbd45,0x45dfa9,0x55a8ff,0xb58cff,0xffffff,0x0a0c0f
    };
    Pixel color_ = palette_[0];
    Target hover_{};
    Notice notice_=Notice::None;
    SaveFormat format_=SaveFormat::Jpeg;
    int d(float value) const { return int(std::lround(value*dpi_)); }
    void layout();
    void placeImage();
    RECT penTrack() const;
    void setSizeAt(int x);
    void drawTools(Graphics &g) const;
    void drawButton(Graphics &g, const Button &b) const;
    void drawCanvas(Graphics &g) const;
public:
    void resize(int w, int h, UINT dpi, int titleHeight=0);
    SaveFormat format() const { return format_; }
    std::wstring titleDetails() const;
    void add(Surface image);
    void select(int index);
    void remove(int index);
    Document *document(int index) {
        return index>=0 && index<count() ? &docs_[index] : nullptr;
    }
    Document *current() { return document(active_); }
    int active() const { return active_; }
    int count() const { return static_cast<int>(docs_.size()); }
    bool anyDirty() const;
    bool enabled(Action action) const;
    Target hit(POINT point) const;
    bool hover(Target item);
    bool overImage(POINT p) const;
    bool overCanvas(POINT p) const { return inside(canvas_,p); }
    bool overTabs(POINT p) const { return inside(client_,p) && p.y>=titleHeight_ && p.y<bar_.top; }
    bool dragging() const { return drag_!=Drag::None; }
    bool panning() const { return drag_==Drag::Pan; }
    bool beginDrag(POINT p, bool pan);
    RECT move(POINT p);
    void endDrag(bool commit);
    void change(Target target);
    void zoom(float factor, POINT anchor);
    Action wheel(POINT point, int delta, bool control);
    int thickness() const { return thickness_; }
    RECT widthFeedback(float intensity);
    Pixel color() const { return color_; }
    void setColor(Pixel value) { color_ = value; }
    void notice(Notice value) { notice_=value; }
    void paint(HDC target, RECT dirty) const;
};
} // namespace js
