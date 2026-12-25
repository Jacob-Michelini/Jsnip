#pragma once
#include "editor.h"
#include "overlay.h"

namespace js {
inline constexpr wchar_t editorClass[] = L"Jsnip.Editor.1";
inline constexpr UINT openEditor = WM_APP+11;
class App {
    HWND window_ = nullptr;
    HICON icon_ = nullptr;
    int titleHeight_ = 0;
    UINT taskbarCreated_ = 0;
    bool registered_ = false, modal_ = false, capturing_ = false, restore_ = false;
    bool tracking_ = false;
    ULONGLONG widthFlashStart_ = 0;
    Target pressed_{};
    COLORREF customColors_[16]{};
    Surface buffer_;
    Editor editor_;
    Overlay overlay_;

    static LRESULT CALLBACK procedure(HWND,UINT,WPARAM,LPARAM);
    LRESULT message(UINT,WPARAM,LPARAM);
    bool addTray(bool notify);
    void registerShortcut();
    void menu(POINT point);
    void show();
    void capture();
    void captured(bool failed);
    void layout();
    void refresh(RECT *part=nullptr);
    void notice(Notice value);
    void action(Target t);
    void save();
    void copy();
    void chooseColor();
    void closeTab(int index);
    void prompt(const wchar_t *message);
    bool confirmDiscard(const Document *doc);
    void key(WPARAM vk);
    void pointer(POINT p);
    void releaseDrag(bool commit);
public:
    int run(HINSTANCE instance, bool startup);
};
} // namespace js
