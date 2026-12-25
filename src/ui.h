#pragma once
#include "snip.h"
#include <string_view>

namespace js::ui {
constexpr Pixel tabs=0x121519, panel=0x1c2026, canvas=0x101216, line=0x30363e;
constexpr Pixel hover=0x2c323b, subtle=0x252b32, text=0xf1f4f7, muted=0xa4afbb;
constexpr Pixel dim=0x626d78, accent=0x60e3bc, tint=0x213e38, ink=0x0d2a22;
inline Color rgb(Pixel c, BYTE alpha=255) { return Color((Pixel(alpha)<<24)|c); }
inline PointF center(RECT r) { return {(r.left+r.right)*0.5f,(r.top+r.bottom)*0.5f}; }
inline RectF rect(RECT r) { return {float(r.left),float(r.top),float(width(r)),float(height(r))}; }
inline RECT inset(RECT r, int dx, int dy) { InflateRect(&r,-dx,-dy); return r; }
void fill(Graphics &g, RECT r, Pixel color, BYTE alpha=255);
void roundBox(Graphics &g, RECT r, float radius, Pixel color, BYTE alpha=255);
void label(Graphics &g, RECT r, std::wstring_view value, float px, Pixel color,
           bool bold=false, Gdiplus::StringAlignment align=Gdiplus::StringAlignmentCenter);
void circle(Graphics &g, PointF c, float radius, Pixel color, float stroke=0);
enum class Icon { Snip, Undo, Redo, Copy, Save, Plus, Close, Left, Right,
                  Image, Select, Check };
void icon(Graphics &g, Icon type, PointF position, float size, Pixel color);
} // namespace js::ui
