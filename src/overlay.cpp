#include "overlay.h"
#include "ui.h"
#include <windowsx.h>
#include <dwmapi.h>
#include <system_error>

namespace js {
using namespace Gdiplus;
// Both the live and frozen selectors use physical screen pixels.
static constexpr int selectionEdge=1;

static bool supportsExclusion() {
    // Older builds treat exclusion as a black rectangle. Keep the synchronous
    // path there so that our own temporary overlay can never obscure the snip.
    OSVERSIONINFOEXW version{};
    version.dwOSVersionInfoSize=sizeof(version);
    version.dwBuildNumber=19041;
    return VerifyVersionInfoW(&version,VER_BUILDNUMBER,
        VerSetConditionMask(0,VER_BUILDNUMBER,VER_GREATER_EQUAL))!=FALSE;
}

bool Overlay::snapshot(RECT desktop, bool waitForEditor) {
    if (waitForEditor) DwmFlush();
    auto screen=GetDC(nullptr);
    if (!screen) { frame_.reset(); return false; }
    const bool ok=frame_.snapshot(screen,desktop,SRCCOPY|CAPTUREBLT);
    ReleaseDC(nullptr,screen);
    return ok;
}

bool Overlay::begin(HWND owner, bool waitForEditor) {
    if (active()) return false;
    WNDCLASSW wc{};
    wc.lpfnWndProc = procedure;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr,IDC_CROSS);
    wc.lpszClassName = L"Jsnip.Freeze";
    if (!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return false;

    const auto desktop = box(GetSystemMetrics(SM_XVIRTUALSCREEN),GetSystemMetrics(SM_YVIRTUALSCREEN),
                             GetSystemMetrics(SM_CXVIRTUALSCREEN),GetSystemMetrics(SM_CYVIRTUALSCREEN));
    // Create both memory DCs on the UI thread so they outlive the worker.
    if (!frame_.resize(width(desktop),height(desktop)) || !preview_.resize(width(desktop),height(desktop))) {
        frame_.reset();
        return false;
    }
    owner_ = owner;
    pending_=Pending::None;
    region_ = {};
    dragging_ = false;
    primed_ = false;
    result_.reset();
    POINT cursor{};
    GetCursorPos(&cursor);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromPoint(cursor,MONITOR_DEFAULTTOPRIMARY),&mi);
    auto monitor = mi.rcMonitor;
    OffsetRect(&monitor,-desktop.left,-desktop.top);

    HWND popup = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW,wc.lpszClassName,L"Jsnip selection",
                         WS_POPUP,desktop.left,desktop.top,width(desktop),height(desktop),
                         nullptr,nullptr,wc.hInstance,this);
    if (!popup) {
        window_ = nullptr;
        frame_.reset();
        preview_.reset();
        return false;
    }
    dpi_ = GetDpiForWindow(popup)/96.f;
    hint_ = box((monitor.left+monitor.right)/2-int(158*dpi_),monitor.top+int(26*dpi_),
                int(316*dpi_),int(40*dpi_));
    // The temporary translucent selector can receive the first mouse press
    // while Windows is still copying the desktop underneath it.
    const auto style=GetWindowLongPtrW(popup,GWL_EXSTYLE);
    if (supportsExclusion() &&
        SetWindowLongPtrW(popup,GWL_EXSTYLE,style | WS_EX_LAYERED) &&
        SetLayeredWindowAttributes(popup,0,127,LWA_ALPHA) &&
        SetWindowDisplayAffinity(popup,0x11 /* WDA_EXCLUDEFROMCAPTURE */)) {
        try {
            capture_=std::thread([this,popup,desktop,waitForEditor] {
                if (snapshot(desktop,waitForEditor)) {
                    // Prepare the dim desktop off the input thread too. Neither
                    // bitmap is used for painting until the worker is joined.
                    const auto count=size_t(frame_.w())*frame_.h();
                    std::transform(frame_.pixels(),frame_.pixels()+count,preview_.pixels(),[](Pixel p){
                        return ((p&0xfefefeu)>>1)+(p&0x010101u);
                    });
                }
                PostMessageW(popup,frameReady,0,0);
            });
        } catch (const std::system_error &) {
            // Fall through to normal capture when a worker cannot be created.
        }
    }
    if (!capture_.joinable()) {
        SetWindowDisplayAffinity(popup,WDA_NONE);
        SetWindowLongPtrW(popup,GWL_EXSTYLE,style);
        if (!snapshot(desktop,waitForEditor)) {
            window_=nullptr;
            DestroyWindow(popup);
            preview_.reset();
            return false;
        }
    }
    if (!SetWindowPos(popup,HWND_TOPMOST,desktop.left,desktop.top,width(desktop),height(desktop),SWP_SHOWWINDOW)) {
        if (capture_.joinable()) capture_.join();
        window_=nullptr;
        DestroyWindow(popup);
        frame_.reset();
        preview_.reset();
        return false;
    }
    SetForegroundWindow(popup);
    SetFocus(popup);
    SetCursor(wc.hCursor);
    UpdateWindow(popup);
    return true;
}

RECT Overlay::badgeRect(RECT r) const {
    const int gap = int(10*dpi_), bw = int(136*dpi_), bh = int(32*dpi_);
    int x = std::clamp<int>((r.left+r.right-bw)/2,0,std::max(0,preview_.w()-bw));
    int y = r.top - gap - bh;
    if (y<0) y = std::min<int>(r.bottom+gap,preview_.h()-bh);
    return box(x,y,bw,bh);
}

// A drag may span millions of pixels. Only repaint the changed edges and
// dimension badges, keeping the common interior of consecutive boxes intact.
void Overlay::moveSelection(POINT mouse) {
    const RECT old=region_;
    region_=selection(start_,mouse,preview_.w(),preview_.h());
    if (EqualRect(&old,&region_)) return;
    auto invalidate=[&](RECT part) {
        if (!IsRectEmpty(&part)) InvalidateRect(window_,&part,FALSE);
    };
    if (!IsRectEmpty(&old)) invalidate(badgeRect(old));
    if (!IsRectEmpty(&region_)) invalidate(badgeRect(region_));
    RECT bounds{}, common{};
    if (!UnionRect(&bounds,&old,&region_)) return;
    const int pad=int(3*dpi_)+2;
    InflateRect(&bounds,pad,pad);
    IntersectRect(&common,&old,&region_);
    InflateRect(&common,-pad,-pad);
    if (IsRectEmpty(&common)) {
        invalidate(bounds);
    } else {
        invalidate({bounds.left,bounds.top,bounds.right,common.top});
        invalidate({bounds.left,common.bottom,bounds.right,bounds.bottom});
        invalidate({bounds.left,common.top,common.left,common.bottom});
        invalidate({common.right,common.top,bounds.right,common.bottom});
    }
}

static void outline(HDC target, RECT bounds, RECT r, int edge) {
    if (IsRectEmpty(&r)) return;

    // Solid strips use half-open, physical-pixel bounds. Keep the full stroke
    // visible even when the drag meets an edge of the virtual desktop.
    RECT outer{};
    InflateRect(&r,edge,edge);
    if (!IntersectRect(&outer,&r,&bounds)) return;
    const auto brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    const auto old=SetDCBrushColor(target,RGB(ui::accent>>16,ui::accent>>8,ui::accent));
    const auto inner=ui::inset(outer,edge,edge);
    if (IsRectEmpty(&inner)) FillRect(target,&outer,brush);
    else {
        const RECT strips[]={
            {outer.left,outer.top,outer.right,inner.top},
            {outer.left,inner.bottom,outer.right,outer.bottom},
            {outer.left,inner.top,inner.left,inner.bottom},
            {inner.right,inner.top,outer.right,inner.bottom}
        };
        for (const auto &strip:strips) FillRect(target,&strip,brush);
    }
    SetDCBrushColor(target,old);
}

void renderSelection(Surface &preview, const Surface &frame, RECT area, RECT r, int edge) {
    auto target=preview.dc();
    const int state=SaveDC(target);
    if (state && !IsRectEmpty(&r)) ExcludeClipRect(target,r.left,r.top,r.right,r.bottom);
    PatBlt(target,area.left,area.top,width(area),height(area),BLACKNESS);
    BLENDFUNCTION dim{AC_SRC_OVER,0,128,0};
    if (!GdiAlphaBlend(target,area.left,area.top,width(area),height(area),frame.dc(),
                       area.left,area.top,width(area),height(area),dim))
        BitBlt(target,area.left,area.top,width(area),height(area),frame.dc(),area.left,area.top,SRCCOPY);
    if (state) RestoreDC(target,state);
    if (IsRectEmpty(&r)) return;
    BitBlt(target,r.left,r.top,width(r),height(r),frame.dc(),r.left,r.top,SRCCOPY);
    outline(target,frame.bounds(),r,edge);
}

void Overlay::paint(RECT area) {
    const RECT r=region_;
    if (std::exchange(primed_,false)) {
        if (!IsRectEmpty(&r)) {
            BitBlt(preview_.dc(),r.left,r.top,width(r),height(r),frame_.dc(),r.left,r.top,SRCCOPY);
            outline(preview_.dc(),preview_.bounds(),r,selectionEdge);
        }
    } else renderSelection(preview_,frame_,area,r,selectionEdge);
    if (dragging_ && IsRectEmpty(&r)) return;
    Graphics g(preview_.dc());
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    if (!dragging_) {
        ui::roundBox(g,hint_,10*dpi_,ui::tabs,250);
        ui::icon(g,ui::Icon::Select,{hint_.left+23*dpi_,ui::center(hint_).Y},19*dpi_,ui::accent);
        RECT text = hint_;
        text.left += int(36*dpi_);
        text.right -= int(8*dpi_);
        ui::label(g,text,L"Drag to capture    \u00b7    Esc to cancel",14*dpi_,ui::text);
        return;
    }
    auto badge = badgeRect(r);
    ui::roundBox(g,badge,7*dpi_,ui::tabs,250);
    ui::label(g,badge,std::to_wstring(width(r))+L" \u00d7 "+std::to_wstring(height(r)),
              13*dpi_,ui::text,true);
}

void Overlay::captured() {
    if (!capture_.joinable()) return;
    capture_.join();
    auto pending=std::exchange(pending_,Pending::None);
    if (!frame_ || pending!=Pending::None) {
        finish(pending==Pending::Accept);
        return;
    }
    // Switch the same window to the frozen bitmap without losing a drag.
    primed_=true;
    auto style=GetWindowLongPtrW(window_,GWL_EXSTYLE);
    SetWindowLongPtrW(window_,GWL_EXSTYLE,style & ~WS_EX_LAYERED);
    SetWindowDisplayAffinity(window_,WDA_NONE);
    RedrawWindow(window_,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
}

void Overlay::finish(bool accept) {
    if (!window_) return;
    if (capture_.joinable()) {
        if (pending_==Pending::Cancel) return;
        pending_=accept && !IsRectEmpty(&region_) ? Pending::Accept : Pending::Cancel;
        dragging_=false;
        if (GetCapture()==window_) ReleaseCapture();
        if (pending_==Pending::Cancel) ShowWindow(window_,SW_HIDE);
        return;
    }
    HWND popup = std::exchange(window_,nullptr);
    if (GetCapture() == popup) ReleaseCapture();
    bool failed = !frame_;
    if (!failed && accept && !IsRectEmpty(&region_)) {
        failed = !result_.snapshot(frame_.dc(),region_);
    }
    DestroyWindow(popup);
    preview_.reset();
    frame_.reset();
    PostMessageW(owner_,complete,failed,0);
}

LRESULT CALLBACK Overlay::procedure(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto self = reinterpret_cast<Overlay *>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        self = static_cast<Overlay *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        self->window_ = hwnd;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
    }
    if (!self || self->window_ != hwnd) return DefWindowProcW(hwnd,msg,wp,lp);
    return self->message(msg,wp,lp);
}

LRESULT Overlay::message(UINT msg, WPARAM wp, LPARAM lp) {
    const POINT mouse{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
    switch (msg) {
    case frameReady: captured(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        if (capture_.joinable()) {
            PAINTSTRUCT ps{};
            auto dc=BeginPaint(window_,&ps);
            FillRect(dc,&ps.rcPaint,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            outline(dc,preview_.bounds(),region_,selectionEdge);
            EndPaint(window_,&ps);
            return 0;
        }
        // Preserve the disjoint edge strips when composing offscreen. Windows
        // sees only the completed frame, never a clear or a partially drawn box.
        HRGN damage=CreateRectRgn(0,0,0,0);
        const bool clipped=damage && GetUpdateRgn(window_,damage,FALSE)>NULLREGION;
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window_,&ps);
        const RECT area=ps.rcPaint;
        if (!IsRectEmpty(&area)) {
            if (clipped) SelectClipRgn(preview_.dc(),damage);
            paint(area);
            if (clipped) SelectClipRgn(preview_.dc(),nullptr);
            BitBlt(dc,area.left,area.top,width(area),height(area),preview_.dc(),area.left,area.top,SRCCOPY);
        }
        if (damage) DeleteObject(damage);
        EndPaint(window_,&ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        if (pending_!=Pending::None) return 0;
        start_ = mouse;
        dragging_ = true;
        SetCapture(window_);
        InvalidateRect(window_,&hint_,FALSE);
        return 0;
    case WM_MOUSEMOVE:
        if (dragging_) moveSelection(mouse);
        return 0;
    case WM_LBUTTONUP:
        if (dragging_) {
            region_ = selection(start_,mouse,preview_.w(),preview_.h());
            finish(true);
        }
        return 0;
    case WM_KEYDOWN:
        if (wp==VK_ESCAPE) finish(false);
        return 0;
    case WM_ACTIVATEAPP: if (!wp) finish(false); return 0;
    case WM_CAPTURECHANGED: if (dragging_) finish(false); return 0;
    case WM_DISPLAYCHANGE:
    case WM_CLOSE:
    case WM_RBUTTONDOWN: finish(false); return 0;
    }
    return DefWindowProcW(window_,msg,wp,lp);
}
} // namespace js
