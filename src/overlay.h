#pragma once
#include "snip.h"
#include <thread>

namespace js {
void renderSelection(Surface &preview, const Surface &frame, RECT area, RECT region, int edge);

class Overlay {
    HWND owner_ = nullptr, window_ = nullptr;
    Surface frame_, preview_, result_;
    std::thread capture_;
    static constexpr UINT frameReady=WM_APP+21;
    enum class Pending { None, Accept, Cancel };
    Pending pending_=Pending::None;
    POINT start_{};
    RECT region_{}, hint_{};
    bool dragging_ = false, primed_ = false;
    float dpi_ = 1;
    static LRESULT CALLBACK procedure(HWND,UINT,WPARAM,LPARAM);
    LRESULT message(UINT,WPARAM,LPARAM);
    RECT badgeRect(RECT r) const;
    void moveSelection(POINT mouse);
    void paint(RECT update);
    bool snapshot(RECT desktop, bool waitForEditor);
    void captured();
    void finish(bool accept);
public:
    ~Overlay() { if (capture_.joinable()) capture_.join(); }
    static constexpr UINT complete = WM_APP + 20;
    bool begin(HWND owner, bool waitForEditor);
    bool active() const { return window_ != nullptr; }
    Surface take() { return std::move(result_); }
};
} // namespace js
