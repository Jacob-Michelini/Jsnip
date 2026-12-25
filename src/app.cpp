#include "app.h"
#include <commdlg.h>
#include <dwmapi.h>
#include <ole2.h>
#include <shellapi.h>
#include <windowsx.h>

namespace js {
namespace {
constexpr UINT trayEvent=WM_APP+10, hotkeyId=1, trayId=1, noticeTimer=1, widthTimer=2;
constexpr wchar_t runKey[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t settingsKey[]=L"Software\\Jsnip";

std::wstring startupCommand() {
    wchar_t path[MAX_PATH]{};
    auto n=GetModuleFileNameW(nullptr,path,MAX_PATH);
    if (!n || n==MAX_PATH) return {};
    return L"\""+std::wstring(path)+L"\" --startup";
}

bool startsWithWindows() {
    wchar_t value[MAX_PATH+32]{};
    DWORD bytes=sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER,runKey,L"Jsnip",RRF_RT_REG_SZ,nullptr,value,&bytes)==ERROR_SUCCESS
           && _wcsicmp(value,startupCommand().c_str())==0;
}

bool toggleStartup() {
    if (startsWithWindows())
        return RegDeleteKeyValueW(HKEY_CURRENT_USER,runKey,L"Jsnip")==ERROR_SUCCESS;
    const auto line=startupCommand();
    return !line.empty() && RegSetKeyValueW(HKEY_CURRENT_USER,runKey,L"Jsnip",REG_SZ,line.c_str(),
                  DWORD((line.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
}

NOTIFYICONDATAW trayData(HWND hwnd) {
    NOTIFYICONDATAW data{};
    data.cbSize=sizeof(data);
    data.hWnd=hwnd;
    data.uID=trayId;
    return data;
}

bool down(int key) { return (GetKeyState(key) & 0x8000)!=0; }
} // namespace

int App::run(HINSTANCE instance, bool startup) {
    DWORD usePng=0, bytes=sizeof(usePng);
    if (RegGetValueW(HKEY_CURRENT_USER,settingsKey,L"UsePng",RRF_RT_REG_DWORD,
                     nullptr,&usePng,&bytes)==ERROR_SUCCESS && usePng==1)
        editor_.change({Action::Png});
    taskbarCreated_=RegisterWindowMessageW(L"TaskbarCreated");
    icon_=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,
                                GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED));
    WNDCLASSEXW wc{};
    wc.cbSize=sizeof(wc);
    wc.style=CS_DBLCLKS;
    wc.lpfnWndProc=procedure;
    wc.lpszClassName=editorClass;
    wc.hInstance=instance;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));
    wc.hIconSm=icon_;
    if (!RegisterClassExW(&wc)) return 1;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    const int dpi=GetDpiForSystem();
    int w=std::min(width(work),MulDiv(1080,dpi,96)), h=std::min(height(work),MulDiv(742,dpi,96));
    if (!CreateWindowExW(0,editorClass,L"Jsnip",WS_OVERLAPPEDWINDOW,
                         work.left+(width(work)-w)/2,work.top+(height(work)-h)/2,
                         w,h,nullptr,nullptr,instance,this)) {
        MessageBoxW(nullptr,L"Could not create the editor window.",L"Jsnip",MB_ICONERROR);
        return 1;
    }
    const BOOL dark=TRUE;
    const COLORREF title=RGB(18,21,25);
    DwmSetWindowAttribute(window_,20,&dark,sizeof(dark));  // DWMWA_USE_IMMERSIVE_DARK_MODE
    DwmSetWindowAttribute(window_,35,&title,sizeof(title)); // DWMWA_CAPTION_COLOR
    SetWindowPos(window_,nullptr,0,0,0,0,SWP_FRAMECHANGED|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    layout();
    registerShortcut();
    if (!addTray(!startup && registered_)) {
        prompt(L"Windows could not add Jsnip to the notification area. Relaunch Jsnip when Explorer is ready.");
        DestroyWindow(window_);
        return 1;
    }
    MSG msg{};
    while (GetMessageW(&msg,nullptr,0,0)>0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (IsWindow(window_)) DestroyWindow(window_);
    return static_cast<int>(msg.wParam);
}

bool App::addTray(bool notify) {
    auto data=trayData(window_);
    data.uFlags=NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage=trayEvent;
    data.hIcon=icon_;
    lstrcpyW(data.szTip,registered_ ? L"Jsnip  \u00b7  F1 to capture" : L"Jsnip  \u00b7  F1 unavailable");
    if (notify) {
        data.uFlags|=NIF_INFO;
        data.dwInfoFlags=NIIF_INFO | NIIF_NOSOUND;
        lstrcpyW(data.szInfoTitle,L"Jsnip is ready");
        lstrcpyW(data.szInfo,L"Press F1 to capture a region. Click the tray icon to open your snips.");
    }
    if (!Shell_NotifyIconW(NIM_ADD,&data)) return false;
    data.uVersion=NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION,&data);
    return true;
}

void App::registerShortcut() {
    registered_=RegisterHotKey(window_,hotkeyId,MOD_NOREPEAT,VK_F1)!=FALSE;
    if (!registered_) prompt(L"Another app may already use F1. Use New snip from the tray menu, "
                             L"or free F1 and choose Retry F1 in that menu.");
}

void App::menu(POINT point) {
    enum : UINT { New=1,Open,Close,Startup,Retry,Quit };
    HMENU popup=CreatePopupMenu();
    if (!popup) return;
    AppendMenuW(popup,MF_STRING,New,registered_ ? L"&New snip\tF1" : L"&New snip");
    AppendMenuW(popup,MF_STRING,Open,L"&Open editor");
    if (editor_.current()) AppendMenuW(popup,MF_STRING,Close,L"&Close tab\tCtrl+W");
    AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
    if (!registered_) AppendMenuW(popup,MF_STRING,Retry,L"&Retry F1");
    AppendMenuW(popup,MF_STRING | (startsWithWindows() ? MF_CHECKED : 0),Startup,L"Start with &Windows");
    AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
    AppendMenuW(popup,MF_STRING,Quit,L"E&xit Jsnip");
    SetForegroundWindow(window_);
    modal_=true;
    const auto choice=TrackPopupMenu(popup,TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_RIGHTALIGN,
                                    point.x,point.y,0,window_,nullptr);
    modal_=false;
    DestroyMenu(popup);
    PostMessageW(window_,WM_NULL,0,0);
    switch (choice) {
    case New: capture(); break;
    case Open: show(); break;
    case Close: closeTab(editor_.active()); break;
    case Startup: if (!toggleStartup()) prompt(L"Could not update the Windows startup setting."); break;
    case Retry: {
        registerShortcut();
        auto data=trayData(window_);
        data.uFlags=NIF_TIP | NIF_SHOWTIP;
        lstrcpyW(data.szTip,registered_ ? L"Jsnip  \u00b7  F1 to capture" : L"Jsnip  \u00b7  F1 unavailable");
        Shell_NotifyIconW(NIM_MODIFY,&data);
        break;
    }
    case Quit:
        if (!editor_.anyDirty() || confirmDiscard(nullptr))
            DestroyWindow(window_);
        break;
    }
}

void App::show() {
    if (capturing_ || modal_) return;
    ShowWindow(window_,IsIconic(window_) ? SW_RESTORE : SW_SHOW);
    // A parent process may have supplied SW_HIDE for our first ShowWindow.
    if (!IsWindowVisible(window_)) ShowWindow(window_,SW_SHOW);
    SetForegroundWindow(window_);
    layout();
    refresh();
    UpdateWindow(window_);
}

void App::capture() {
    if (capturing_ || modal_ || editor_.dragging() || GetCapture()==window_) return;
    capturing_=true;
    restore_=IsWindowVisible(window_) && !IsIconic(window_);
    if (restore_) ShowWindow(window_,SW_HIDE);
    if (!overlay_.begin(window_,restore_)) captured(true);
}

void App::captured(bool failed) {
    capturing_=false;
    auto image=overlay_.take();
    const bool open=restore_ || bool(image);
    if (image) editor_.add(std::move(image));
    if (open) show();
    if (failed) prompt(L"Windows could not capture this area. Check the display and available memory, then try again.");
}

void App::layout() {
    RECT r{};
    GetClientRect(window_,&r);
    const auto dpi=GetDpiForWindow(window_);
    const int title=MulDiv(30,dpi,96);
    if (title!=titleHeight_) {
        titleHeight_=title;
        MARGINS margins{0,0,title,0};
        DwmExtendFrameIntoClientArea(window_,&margins);
    }
    editor_.resize(width(r),height(r),dpi,titleHeight_);
}

void App::refresh(RECT *part) {
    InvalidateRect(window_,part,FALSE);
}

void App::notice(Notice value) {
    editor_.notice(value);
    SetTimer(window_,noticeTimer,value==Notice::Copied ? 1600 : 2200,nullptr);
    refresh();
}

void App::prompt(const wchar_t *message) {
    modal_=true;
    MessageBoxW(window_,message,L"Jsnip",MB_OK|MB_ICONWARNING);
    modal_=false;
}

void App::closeTab(int index) {
    auto doc=editor_.document(index);
    if (!doc) return;
    if (doc->dirty() && !confirmDiscard(doc)) return;
    editor_.remove(index);
    refresh();
}

void App::save() {
    auto doc=editor_.current();
    if (!doc) return;
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t file[4096]{};
    const auto format=editor_.format();
    const bool jpeg=format==SaveFormat::Jpeg;
    const auto extension=jpeg ? L"jpg" : L"png";
    swprintf_s(file,L"Snip_%04u-%02u-%02u_%02u-%02u-%02u_%d.%ls",time.wYear,time.wMonth,
               time.wDay,time.wHour,time.wMinute,time.wSecond,doc->id,extension);
    OPENFILENAMEW dialog{};
    dialog.lStructSize=sizeof(dialog);
    dialog.hwndOwner=window_;
    dialog.lpstrFile=file;
    dialog.nMaxFile=static_cast<DWORD>(std::size(file));
    dialog.lpstrFilter=jpeg ? L"JPEG image (*.jpg, *.jpeg)\0*.jpg;*.jpeg\0" : L"PNG image (*.png)\0*.png\0";
    dialog.lpstrDefExt=extension;
    dialog.lpstrTitle=L"Save snip";
    dialog.Flags=OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    modal_=true;
    const auto ole=OleInitialize(nullptr);
    const auto chosen=GetSaveFileNameW(&dialog);
    const auto error=CommDlgExtendedError();
    if (SUCCEEDED(ole)) OleUninitialize();
    modal_=false;
    if (!chosen) {
        if (error) prompt(L"Windows could not open the save dialog.");
        return;
    }
    const auto ext=file+dialog.nFileExtension;
    if (!dialog.nFileExtension || (_wcsicmp(ext,extension)!=0 && !(jpeg && _wcsicmp(ext,L"jpeg")==0))) {
        prompt(jpeg ? L"Please choose a file name ending in .jpg or .jpeg."
                    : L"Please choose a file name ending in .png.");
        return;
    }
    if (saveImage(doc->flatten(),file,format)) {
        doc->markExported();
        notice(Notice::Saved);
    } else prompt(L"Could not write this image. Check the file name and folder permissions.");
}

void App::copy() {
    auto doc=editor_.current();
    if (!doc) return;
    if (copyImage(window_,doc->flatten(),editor_.format())) {
        doc->markExported();
        notice(Notice::Copied);
    } else {
        editor_.notice(Notice::None);
        refresh();
        prompt(L"Could not copy this snip. The clipboard may be busy. Try again.");
    }
}

void App::chooseColor() {
    CHOOSECOLORW picker{};
    picker.lStructSize=sizeof(picker);
    picker.hwndOwner=window_;
    picker.lpCustColors=customColors_;
    picker.Flags=CC_FULLOPEN | CC_RGBINIT;
    auto c=editor_.color();
    picker.rgbResult=RGB(c>>16,c>>8,c);
    modal_=true;
    const auto chosen=ChooseColorW(&picker);
    modal_=false;
    if (chosen) editor_.setColor(RGB(GetBValue(picker.rgbResult),GetGValue(picker.rgbResult),
                                     GetRValue(picker.rgbResult)));
}

void App::action(Target t) {
    if (modal_ || capturing_ || editor_.dragging() || !editor_.enabled(t.action)) return;
    switch (t.action) {
    case Action::New: capture(); break;
    case Action::Close: closeTab(t.index); break;
    case Action::Copy: copy(); break;
    case Action::Save: save(); break;
    case Action::Jpeg: case Action::ToggleFormat: case Action::Png: {
        const auto before=editor_.format();
        editor_.change(t);
        if (editor_.format()!=before) {
            const DWORD usePng=editor_.format()==SaveFormat::Png;
            RegSetKeyValueW(HKEY_CURRENT_USER,settingsKey,L"UsePng",REG_DWORD,&usePng,sizeof(usePng));
        }
        break;
    }
    case Action::Custom: chooseColor(); break;
    default: editor_.change(t); break;
    }
    refresh();
}

void App::key(WPARAM key) {
    if (key==VK_ESCAPE) {
        if (GetCapture()==window_) releaseDrag(false);
        else ShowWindow(window_,SW_HIDE);
        return;
    }
    if (!down(VK_CONTROL) || GetCapture()==window_) return;
    switch (key) {
    case 'C': action({Action::Copy}); break;
    case 'S': action({Action::Save}); break;
    case 'W': action({Action::Close,editor_.active()}); break;
    case 'N': action({Action::New}); break;
    case 'Z': action({down(VK_SHIFT) ? Action::Redo : Action::Undo}); break;
    case 'Y': action({Action::Redo}); break;
    case VK_TAB: action({down(VK_SHIFT) ? Action::Previous : Action::Next}); break;
    case '0': action({Action::Fit}); break;
    case '1': action({Action::Actual}); break;
    case VK_ADD: case VK_OEM_PLUS: action({Action::ZoomIn}); break;
    case VK_SUBTRACT: case VK_OEM_MINUS: action({Action::ZoomOut}); break;
    }
}

void App::pointer(POINT p) {
    LPCWSTR type=IDC_ARROW;
    if (editor_.panning() || (down(VK_SPACE) && editor_.overCanvas(p))) type=IDC_SIZEALL;
    else if (editor_.overImage(p)) type=IDC_CROSS;
    else if (auto t=editor_.hit(p); editor_.enabled(t.action))
        type=t.action==Action::Size ? IDC_SIZEWE : IDC_HAND;
    SetCursor(LoadCursorW(nullptr,type));
}

void App::releaseDrag(bool commit) {
    editor_.endDrag(commit);
    pressed_={};
    if (GetCapture()==window_) ReleaseCapture();
    refresh();
}

LRESULT CALLBACK App::procedure(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto self=reinterpret_cast<App *>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (msg==WM_NCCREATE) {
        self=static_cast<App *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        self->window_=hwnd;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) return DefWindowProcW(hwnd,msg,wp,lp);
    return self->message(msg,wp,lp);
}

LRESULT App::message(UINT msg, WPARAM wp, LPARAM lp) {
    if (msg==taskbarCreated_) { addTray(false); return 0; }
    POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
    switch (msg) {
    case WM_NCCALCSIZE:
        if (wp) {
            // Keep the system frame on three sides and reclaim just the caption.
            auto &r=reinterpret_cast<NCCALCSIZE_PARAMS *>(lp)->rgrc[0];
            const auto top=r.top;
            DefWindowProcW(window_,msg,wp,lp);
            const auto dpi=GetDpiForWindow(window_);
            r.top=top+(IsZoomed(window_) ? GetSystemMetricsForDpi(SM_CYSIZEFRAME,dpi)
                         +GetSystemMetricsForDpi(SM_CXPADDEDBORDER,dpi) : 0);
            return 0;
        }
        break;
    case WM_NCHITTEST: {
        LRESULT hit{};
        if (DwmDefWindowProc(window_,msg,wp,lp,&hit)) return hit;
        ScreenToClient(window_,&p);
        RECT r{};
        GetClientRect(window_,&r);
        if (!inside(r,p) || p.y>=titleHeight_) break;
        auto dpi=GetDpiForWindow(window_);
        if (!IsZoomed(window_) && p.y<MulDiv(5,dpi,96)) {
            const int corner=MulDiv(10,dpi,96);
            return p.x<corner ? HTTOPLEFT : (p.x>=r.right-corner ? HTTOPRIGHT : HTTOP);
        }
        return p.x<MulDiv(27,dpi,96) ? HTSYSMENU : HTCAPTION;
    }
    case WM_NCMOUSELEAVE: {
        LRESULT result{};
        DwmDefWindowProc(window_,msg,wp,lp,&result);
        break;
    }
    case WM_HOTKEY:
        if (wp==hotkeyId) capture();
        return 0;
    case Overlay::complete:
        if (capturing_ && !overlay_.active()) captured(wp!=0);
        return 0;
    case openEditor: show(); return 0;
    case trayEvent:
        if (modal_ || capturing_) return 0;
        switch (LOWORD(lp)) {
        case NIN_SELECT: case NIN_KEYSELECT: case NIN_BALLOONUSERCLICK: show(); break;
        case WM_CONTEXTMENU:
            GetCursorPos(&p);
            menu(p);
            break;
        }
        return 0;
    case WM_GETMINMAXINFO: {
        int dpi=GetDpiForWindow(window_);
        auto size=reinterpret_cast<MINMAXINFO *>(lp);
        size->ptMinTrackSize={MulDiv(756,dpi,96),MulDiv(430,dpi,96)};
        return 0;
    }
    case WM_DPICHANGED: {
        auto rect=*reinterpret_cast<RECT *>(lp);
        SetWindowPos(window_,nullptr,rect.left,rect.top,width(rect),height(rect),SWP_NOZORDER | SWP_NOACTIVATE);
        layout();
        refresh();
        return 0;
    }
    case WM_SIZE:
        if (wp==SIZE_MINIMIZED) buffer_.reset();
        else { layout(); refresh(); }
        return 0;
    case WM_SHOWWINDOW:
        if (!wp) buffer_.reset();
        break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto dc=BeginPaint(window_,&ps);
        RECT r{};
        GetClientRect(window_,&r);
        const auto dirty=ps.rcPaint;
        if (IsWindowVisible(window_) && !IsIconic(window_) && !IsRectEmpty(&dirty)) {
            const bool buffered=buffer_.resize(width(r),height(r));
            auto target=buffered ? buffer_.dc() : dc;
            editor_.paint(target,dirty);
            if (dirty.top<titleHeight_) {
                auto dpi=GetDpiForWindow(window_);
                int side=MulDiv(16,dpi,96);
                // Clear the alpha in the extended frame so DWM's native
                // minimize, maximize and close buttons show through the DIB.
                RECT buttons{r.right-MulDiv(150,dpi,96),0,r.right,titleHeight_};
                FillRect(target,&buttons,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
                DrawIconEx(target,MulDiv(8,dpi,96),(titleHeight_-side)/2,icon_,side,side,0,nullptr,DI_NORMAL);
            }
            if (buffered) {
                BitBlt(dc,dirty.left,dirty.top,width(dirty),height(dirty),
                       buffer_.dc(),dirty.left,dirty.top,SRCCOPY);
            }
        }
        EndPaint(window_,&ps);
        return 0;
    }
    case WM_KEYDOWN:
        if (!capturing_ && !modal_) key(wp);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp)==HTCLIENT) {
            GetCursorPos(&p);
            ScreenToClient(window_,&p);
            pointer(p);
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:
        if (!tracking_) {
            TRACKMOUSEEVENT info{sizeof(info),TME_LEAVE,window_,0};
            tracking_=TrackMouseEvent(&info)!=FALSE;
        }
        if (editor_.dragging()) {
            auto dirty=editor_.move(p);
            if (!IsRectEmpty(&dirty)) refresh(&dirty);
        } else if (editor_.hover(editor_.hit(p))) refresh();
        return 0;
    case WM_MOUSELEAVE:
        tracking_=false;
        if (editor_.hover({})) refresh();
        return 0;
    case WM_MBUTTONDBLCLK:
        if (editor_.overImage(p)) {
            action({Action::Actual});
            pointer(p);
            return 0;
        }
        [[fallthrough]];
    case WM_MBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN: {
        if (GetCapture()==window_ || modal_ || capturing_) return 0;
        const bool middle=msg==WM_MBUTTONDOWN || msg==WM_MBUTTONDBLCLK;
        if (editor_.beginDrag(p,middle || (down(VK_SPACE) && editor_.overCanvas(p)))) {
            SetCapture(window_);
            pointer(p);
            refresh();
        } else if (!middle) {
            pressed_=editor_.hit(p);
            if (editor_.enabled(pressed_.action)) SetCapture(window_);
        }
        return 0;
    }
    case WM_MBUTTONUP:
    case WM_LBUTTONUP:
        if (GetCapture()==window_) {
            const auto t=pressed_;
            if (editor_.dragging()) editor_.move(p);
            releaseDrag(true);
            if (t==editor_.hit(p)) action(t);
            pointer(p);
        }
        return 0;
    case WM_CANCELMODE: releaseDrag(false); break;
    case WM_CAPTURECHANGED:
        if (editor_.dragging() || pressed_.action!=Action::None) releaseDrag(false);
        return 0;
    case WM_MOUSEWHEEL: {
        if (modal_ || capturing_ || GetCapture()==window_) return 0;
        ScreenToClient(window_,&p);
        auto change=editor_.wheel(p,GET_WHEEL_DELTA_WPARAM(wp),(GET_KEYSTATE_WPARAM(wp)&MK_CONTROL)!=0);
        if (change==Action::Size) {
            widthFlashStart_=GetTickCount64();
            auto part=editor_.widthFeedback(SetTimer(window_,widthTimer,16,nullptr) ? 1.f : 0.f);
            refresh(&part);
        } else if (change!=Action::None) refresh();
        return 0;
    }
    case WM_TIMER:
        if (wp==noticeTimer) {
            KillTimer(window_,noticeTimer);
            editor_.notice(Notice::None);
            refresh();
        } else if (wp==widthTimer) {
            const auto elapsed=GetTickCount64()-widthFlashStart_;
            const bool finished=elapsed>=240 || !IsWindowVisible(window_) || !editor_.current();
            if (finished) KillTimer(window_,widthTimer);
            auto part=editor_.widthFeedback(finished ? 0.f : 1.f-float(elapsed)/240.f);
            refresh(&part);
        }
        return 0;
    case WM_CLOSE:
        if (!modal_) {
            releaseDrag(false);
            ShowWindow(window_,SW_HIDE);
        }
        return 0;
    case WM_DESTROY: {
        if (registered_) UnregisterHotKey(window_,hotkeyId);
        auto data=trayData(window_);
        Shell_NotifyIconW(NIM_DELETE,&data);
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(window_,msg,wp,lp);
}
} // namespace js
