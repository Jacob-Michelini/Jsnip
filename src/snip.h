#pragma once
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace js {
using Gdiplus::PointF;
using Gdiplus::RectF;
using Gdiplus::Graphics;
using Gdiplus::Color;
using Pixel = std::uint32_t;

inline int width(RECT r) { return r.right - r.left; }
inline int height(RECT r) { return r.bottom - r.top; }
inline RECT box(int x, int y, int w, int h) { return {x,y,x+w,y+h}; }
inline bool inside(RECT r, POINT p) { return PtInRect(&r, p) != FALSE; }
RECT selection(POINT a, POINT b, int w, int h);

// A top-down, 32-bit DIB. Alpha from a display DC is unspecified, so all
// rendering and file formats treat desktop pixels as opaque BGRX.
class Surface {
    HDC dc_ = nullptr;
    HBITMAP handle_ = nullptr;
    HGDIOBJ original_ = nullptr;
    Pixel *data_ = nullptr;
    int w_ = 0, h_ = 0;
    void swap(Surface &other) noexcept;
public:
    Surface() = default;
    ~Surface() { reset(); }
    Surface(const Surface &) = delete;
    Surface &operator=(const Surface &) = delete;
    Surface(Surface &&other) noexcept { swap(other); }
    Surface &operator=(Surface &&other) noexcept {
        if (this != &other) { reset(); swap(other); }
        return *this;
    }
    explicit operator bool() const { return data_ != nullptr; }
    int w() const { return w_; }
    int h() const { return h_; }
    HDC dc() const { return dc_; }
    Pixel *pixels() const { return data_; }
    RECT bounds() const { return {0,0,w_,h_}; }
    void reset();
    bool resize(int w, int h);
    bool snapshot(HDC source, RECT area, DWORD flags = SRCCOPY);
    Surface crop(RECT r) const;
};

struct Stroke {
    Stroke() = default;
    Stroke(std::initializer_list<PointF> samples, Pixel color, float thickness);
    void append(PointF next);
    // Cubic segments share endpoints. Only the live end changes as samples arrive.
    std::vector<PointF> path;
    Pixel color = 0;
    float thickness = 1;
    std::uint64_t revision = 0;
private:
    void bend(PointF prior, PointF tip, PointF next);
    PointF anchor_{}, previousSample_{}, older_{}, filtered_{};
    size_t stable_=1;
    bool hasBend_=false;
};

class History {
    std::vector<Stroke> strokes_;
    size_t count_ = 0;
    std::uint64_t sequence_ = 0;
public:
    bool canUndo() const { return count_ > 0; }
    bool canRedo() const { return count_ < strokes_.size(); }
    void undo() { if (canUndo()) --count_; }
    void redo() { if (canRedo()) ++count_; }
    void commit(Stroke stroke);
    std::uint64_t revision() const { return count_ ? strokes_[count_-1].revision : 0; }
    void draw(Graphics &g) const;
};

struct View {
    bool fit = true;
    float scale = 1;
    float panX = 0, panY = 0;
    RectF image{};
    void position(RECT area, int w, int h);
    void zoom(RECT area, int w, int h, float factor, PointF anchor);
    PointF toImage(PointF p) const { return {(p.X-image.X)/scale, (p.Y-image.Y)/scale}; }
};
struct Document {
    Surface image;
    History ink;
    View view;
    int id = 0;
    std::uint64_t exported = UINT64_MAX;
    bool dirty() const { return exported != ink.revision(); }
    void markExported() { exported = ink.revision(); }
    Surface flatten() const;
};
void drawStroke(Graphics &g, const Stroke &stroke);
enum class SaveFormat { Jpeg, Png };
bool saveImage(const Surface &image, const std::wstring &path, SaveFormat format);
struct ClipboardImage {
    UINT format=0;
    HGLOBAL encoded=nullptr, dib=nullptr;
    ClipboardImage(const Surface &image, SaveFormat choice);
    ClipboardImage(const ClipboardImage &)=delete;
    ClipboardImage &operator=(const ClipboardImage &)=delete;
    ~ClipboardImage();
};
bool copyImage(HWND owner, const Surface &image, SaveFormat format);
} // namespace js
