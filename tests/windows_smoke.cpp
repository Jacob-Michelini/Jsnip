// Optional interactive check. Run only on a signed-in test desktop with Jsnip
// closed. No keys are injected, no clipboard contents or user files are touched.
#include "app.h"
#include "resource.h"
#include <dwmapi.h>
#include <psapi.h>
#include <chrono>
#include <cstdio>
#include <stdexcept>

namespace {
using Clock=std::chrono::steady_clock;
void check(bool ok, const char *why) {
    if (!ok) throw std::runtime_error(why);
}

template<typename F>
bool waitFor(F predicate) {
    auto end=Clock::now()+std::chrono::seconds(5);
    do {
        if (predicate()) return true;
        Sleep(12);
    } while (Clock::now()<end);
    return false;
}

struct Session {
    PROCESS_INFORMATION process{};
    HWND card=nullptr, editor=nullptr;
    LONG x=0, y=0;
    ~Session() {
        if (card) DestroyWindow(card);
        if (process.hProcess) {
            PostThreadMessageW(process.dwThreadId,WM_QUIT,0,0);
            WaitForSingleObject(process.hProcess,3000);
            CloseHandle(process.hProcess);
            CloseHandle(process.hThread);
        }
    }
    HWND owned(const wchar_t *name) const {
        HWND w=FindWindowW(name,nullptr);
        DWORD id=0;
        if (w) GetWindowThreadProcessId(w,&id);
        return id==process.dwProcessId ? w : nullptr;
    }
    LRESULT send(HWND w, UINT msg, WPARAM wp=0, LPARAM lp=0) const {
        DWORD id=0;
        GetWindowThreadProcessId(w,&id);
        check(id==process.dwProcessId,"unexpected window owner");
        DWORD_PTR result{};
        check(SendMessageTimeoutW(w,msg,wp,lp,SMTO_ABORTIFHUNG,5000,&result)!=0,"message timed out");
        return static_cast<LRESULT>(result);
    }
    void launch() {
        check(!FindWindowW(js::editorClass,nullptr),"close the running Jsnip instance first");
        check(RegisterHotKey(nullptr,9,MOD_NOREPEAT,VK_F1)!=0,"F1 is already in use");
        UnregisterHotKey(nullptr,9);
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr,path,MAX_PATH);
        auto exe=std::wstring(path);
        exe=exe.substr(0,exe.find_last_of(L'\\')+1)+L"Jsnip.exe";
        auto line=L"\""+exe+L"\" --startup";
        STARTUPINFOW startup{};
        startup.cb=sizeof(startup);
        startup.dwFlags=STARTF_USESHOWWINDOW;
        startup.wShowWindow=SW_HIDE;
        check(CreateProcessW(exe.c_str(),line.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,
                            &startup,&process)!=0,"start Jsnip.exe");
        AllowSetForegroundWindow(process.dwProcessId);
        WaitForInputIdle(process.hProcess,5000);
        check(waitFor([&]{return (editor=owned(js::editorClass))!=nullptr;}),"find tray host");
        Sleep(350);
        check(!IsWindowVisible(editor),"startup should be tray-only");
        if (RegisterHotKey(nullptr,9,MOD_NOREPEAT,VK_F1)) {
            UnregisterHotKey(nullptr,9);
            check(false,"Jsnip did not register F1");
        }
        check(GetLastError()==ERROR_HOTKEY_ALREADY_REGISTERED,"F1 reservation");
        PROCESS_MEMORY_COUNTERS_EX memory{};
        GetProcessMemoryInfo(process.hProcess,reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&memory),sizeof(memory));
        std::printf("PASS  F1 reserved, editor hidden. Working set %.2f MiB, private %.2f MiB.\n",
                    memory.WorkingSetSize/1048576.,memory.PrivateUsage/1048576.);
        x=GetSystemMetrics(SM_CXSCREEN)/2;
        y=GetSystemMetrics(SM_CYSCREEN)/2;
        card=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_NOACTIVATE,L"STATIC",L"",
                             WS_POPUP|SS_WHITERECT,x-150,y-100,300,200,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        check(card!=nullptr,"create test card");
    }
    HWND freeze(bool waitForBitmap=true) {
        ShowWindow(card,SW_SHOWNOACTIVATE);
        UpdateWindow(card);
        DwmFlush();
        auto start=Clock::now();
        send(editor,WM_HOTKEY,1,MAKELPARAM(0,VK_F1));
        auto overlay=owned(L"Jsnip.Freeze");
        check(overlay && IsWindowVisible(overlay),"frozen overlay visible");
        check(!IsWindowVisible(editor),"old editor hidden while capturing");
        RECT r{};
        GetWindowRect(overlay,&r);
        check(js::width(r)==GetSystemMetrics(SM_CXVIRTUALSCREEN) &&
              js::height(r)==GetSystemMetrics(SM_CYVIRTUALSCREEN),"virtual screen coverage");
        std::printf("PASS  %ld x %ld selector ready in %.1f ms.\n",r.right-r.left,r.bottom-r.top,
                    std::chrono::duration<double,std::milli>(Clock::now()-start).count());
        if (!waitForBitmap) return overlay;
        check(waitFor([&]{return !(GetWindowLongPtrW(overlay,GWL_EXSTYLE)&WS_EX_LAYERED);}),"frame ready");
        send(overlay,WM_NULL);
        std::printf("      Snapshot and paint in %.1f ms.\n",
                    std::chrono::duration<double,std::milli>(Clock::now()-start).count());
        ShowWindow(card,SW_HIDE);
        return overlay;
    }
    void waitForEditor() {
        check(waitFor([&]{
            GUITHREADINFO info{};
            info.cbSize=sizeof(info);
            return !owned(L"Jsnip.Freeze") && IsWindowVisible(editor) &&
                   GetGUIThreadInfo(process.dwThreadId,&info) && info.hwndFocus==editor;
        }),"editor restored and focused");
        send(editor,WM_NULL);
        DwmFlush();
    }
    void checkOutline(HWND overlay, POINT start, POINT end) {
        constexpr int edge=1;
        const auto r=js::selection(start,end,GetSystemMetrics(SM_CXVIRTUALSCREEN),
                                   GetSystemMetrics(SM_CYVIRTUALSCREEN));
        const int pad=edge+2;
        RECT patch=r;
        InflateRect(&patch,pad,pad);
        js::Surface frame;
        bool matches=waitFor([&] {
            // Reassert the test position if a real cursor move reached the
            // captured window between messages. Never move the system cursor.
            send(overlay,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(end.x,end.y));
            RedrawWindow(overlay,nullptr,nullptr,RDW_UPDATENOW);
            auto dc=GetDC(overlay);
            bool ok=frame.snapshot(dc,patch);
            ReleaseDC(overlay,dc);
            if (!ok) return false;
            for (int y=0;y<frame.h();++y) for (int x=0;x<frame.w();++x) {
                const int distance=std::min({x,y,frame.w()-1-x,frame.h()-1-y});
                const auto pixel=frame.pixels()[y*frame.w()+x]&0xffffffu;
                if ((pixel==js::ui::accent)!=(distance>=2 && distance<pad)) return false;
                if (distance>=pad && pixel!=0xffffff) return false;
            }
            return true;
        });
        if (!matches && frame) {
            int teal=0, white=0;
            for (int i=0;i<frame.w()*frame.h();++i) {
                auto color=frame.pixels()[i]&0xffffff;
                teal+=color==js::ui::accent;
                white+=color==0xffffff;
            }
            std::printf("Outline check %d x %d, edge %d, accent pixels %d, white pixels %d\n",
                        frame.w(),frame.h(),edge,teal,white);
        }
        check(matches,"continuous selection outline and clean interior during live resize");
    }
    void snip() {
        auto overlay=freeze();
        POINT p{x,y};
        ScreenToClient(overlay,&p);
        auto start=MAKELPARAM(p.x+100,p.y+60), end=MAKELPARAM(p.x-100,p.y-60);
        send(overlay,WM_LBUTTONDOWN,MK_LBUTTON,start);
        for (int n:{40,81,54,100}) {
            POINT to{p.x-n,p.y-60};
            checkOutline(overlay,{p.x+100,p.y+60},to);
        }
        auto time=Clock::now();
        send(overlay,WM_LBUTTONUP,0,end);
        waitForEditor();
        std::printf("PASS  reverse drag to editor in %.1f ms.\n",
                    std::chrono::duration<double,std::milli>(Clock::now()-time).count());
    }
    void line(int x1,int y1,int x2,int y2) {
        send(editor,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x1,y1));
        GUITHREADINFO info{};
        info.cbSize=sizeof(info);
        GetGUIThreadInfo(process.dwThreadId,&info);
        check(info.hwndCapture==editor,"editor captured the mouse");
        send(editor,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x2,y2));
        send(editor,WM_LBUTTONUP,0,MAKELPARAM(x2,y2));
        send(editor,WM_NULL);
    }
    COLORREF pixelAt(int x,int y) const {
        auto dc=GetDC(editor);
        auto pixel=GetPixel(dc,x,y);
        ReleaseDC(editor,dc);
        return pixel;
    }
    int canvasCenterY(RECT r) const {
        auto d=[&](int n) { return MulDiv(n,GetDpiForWindow(editor),96); };
        return (r.bottom+d(30)+d(52)+d(43))/2;
    }
    COLORREF centerPixel() const {
        RECT r{};
        GetClientRect(editor,&r);
        return pixelAt(r.right/2,canvasCenterY(r));
    }
    void checkTitle(RECT r) {
        auto d=[&](int n) { return MulDiv(n,GetDpiForWindow(editor),96); };
        auto hit=[&](int x,int y) {
            POINT p{x,y};
            ClientToScreen(editor,&p);
            return send(editor,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y));
        };
        check(hit(d(100),d(15))==HTCAPTION,"draggable resolution label");
        check(hit(r.right-d(23),d(15))==HTCLOSE,"title close button");
        check(hit(r.right-d(69),d(15))==HTMAXBUTTON,"title maximize button");
        check(hit(r.right-d(115),d(15))==HTMINBUTTON,"title minimize button");
        check(hit(d(100),d(2))==HTTOP,"top resize border");
        check(hit(d(100),d(55))==HTCLIENT,"new snip button still in client area");
        // A fully opaque caption can hide working DWM buttons. Check the
        // composed pixels, since the editor's own DC omits native controls.
        POINT origin{r.right-d(138),0};
        ClientToScreen(editor,&origin);
        js::Surface strip;
        check(waitFor([&] {
            DwmFlush();
            auto screen=GetDC(nullptr);
            bool ok=strip.snapshot(screen,js::box(origin.x,origin.y,d(138),d(30)));
            ReleaseDC(nullptr,screen);
            if (!ok) return false;
            for (int center:{23,69,115}) {
                int bright=0;
                for (int y=d(5);y<d(26);++y)
                    for (int x=d(center-13);x<d(center+13);++x)
                        if (((strip.pixels()[y*strip.w()+x]>>8)&255)>130) ++bright;
                if (bright<4) return false;
            }
            return true;
        }),"window buttons visible on screen");
        std::puts("PASS  title drag, resize and native window buttons.");
    }
    void wheel(POINT p, int delta) {
        ClientToScreen(editor,&p);
        send(editor,WM_MOUSEWHEEL,MAKEWPARAM(0,delta),MAKELPARAM(p.x,p.y));
    }
    void checkWheel(RECT r,int y0) {
        const int x0=r.right/2;
        const auto white=RGB(255,255,255);
        wheel({x0,y0},WHEEL_DELTA);
        check(waitFor([&]{return pixelAt(x0+110,y0)==white;}),"plain wheel zoom in");
        wheel({x0,y0},-WHEEL_DELTA);
        check(waitFor([&]{return pixelAt(x0+110,y0)!=white;}),"plain wheel zoom out");
        wheel({x0,y0},WHEEL_DELTA);
        check(waitFor([&]{return pixelAt(x0+110,y0)==white;}),"zoom before middle double click");
        check((GetClassLongPtrW(editor,GCL_STYLE)&CS_DBLCLKS)!=0,"window accepts double clicks");
        auto point=MAKELPARAM(x0,y0);
        send(editor,WM_MBUTTONDOWN,MK_MBUTTON,point);
        send(editor,WM_MBUTTONUP,0,point);
        send(editor,WM_MBUTTONDBLCLK,MK_MBUTTON,point);
        send(editor,WM_MBUTTONUP,0,point);
        check(waitFor([&]{return pixelAt(x0+110,y0)!=white && pixelAt(x0+97,y0)==white
                              && centerPixel()==white;}),"double middle click restores 100% without ink");
        auto d=[&](int n) { return MulDiv(n,GetDpiForWindow(editor),96); };
        const int title=d(30);
        bool compact=r.right<d(875);
        int track=d(10)+8*d(compact ? 28 : 33)+d(29);
        int label=track+d(compact ? 92 : 122)+d(9);
        const auto rest=pixelAt(label,title+d(74));
        for (POINT p: {POINT{track-d(14),title+d(53)},POINT{label+d(48),title+d(94)}}) {
            wheel(p,p.x>label ? -WHEEL_DELTA : WHEEL_DELTA);
            check(waitFor([&]{return GetGValue(pixelAt(label,title+d(74)))>GetGValue(rest)+20;}),"width flash");
            check(waitFor([&]{return pixelAt(label,title+d(74))==rest;}),"width flash faded");
        }
        std::puts("PASS  resizing outline, wheel zoom, middle double click, slider and readout feedback.");
    }
    void checkDiscard() {
        auto d=[&](int n) { return MulDiv(n,GetDpiForWindow(editor),96); };
        line(d(195),d(55),d(195),d(55));
        const auto red=RGB(255,92,105);
        check(waitFor([&]{return centerPixel()==red;}),"return to annotated tab");
        for (int action:{VK_RETURN,VK_ESCAPE,IDCANCEL,IDYES}) {
            auto at=MAKELPARAM(d(308),d(61));
            send(editor,WM_LBUTTONDOWN,MK_LBUTTON,at);
            PostMessageW(editor,WM_LBUTTONUP,0,at);
            HWND dialog{},cancel{},discard{};
            check(waitFor([&]{
                dialog=GetLastActivePopup(editor);
                if (!dialog || dialog==editor || !IsWindowVisible(dialog)) return false;
                cancel=GetDlgItem(dialog,IDCANCEL);
                discard=GetDlgItem(dialog,IDYES);
                return cancel && discard && !IsWindowEnabled(editor);
            }),"discard confirmation opened");
            send(dialog,WM_NULL);
            DwmFlush();
            GUITHREADINFO info{};
            info.cbSize=sizeof(info);
            check(GetGUIThreadInfo(process.dwThreadId,&info) && info.hwndFocus==cancel,"Cancel focused");
            auto hasColor=[&](HWND window,COLORREF color) {
                auto dc=GetDC(window);
                auto pixel=GetPixel(dc,d(8),d(8));
                ReleaseDC(window,dc);
                return pixel==color;
            };
            check(waitFor([&]{
                DwmFlush();
                return hasColor(dialog,RGB(28,32,38)) && hasColor(cancel,RGB(96,227,188))
                    && hasColor(discard,RGB(69,41,48));
            }),"dark dialog, mint Cancel and muted red Discard");
            wchar_t title[80]{};
            GetDlgItemTextW(dialog,IDC_QUESTION,title,80);
            check(std::wstring(title)==L"Discard Snip 1?","dialog names current tab");
            if (action==VK_RETURN || action==VK_ESCAPE)
                PostMessageW(cancel,WM_KEYDOWN,action,1);
            else send(action==IDYES ? discard : cancel,BM_CLICK);
            check(waitFor([&]{return !IsWindow(dialog) && IsWindowEnabled(editor);}),"dismiss modal");
            const auto expected=action==IDYES ? RGB(255,255,255) : red;
            check(waitFor([&]{return centerPixel()==expected;}),"discard affects selected tab only");
        }
        std::puts("PASS  themed confirmation, Enter, Escape, Cancel and explicit discard.");
    }
    void exercise() {
        snip();
        check(waitFor([&]{return centerPixel()==RGB(255,255,255);}),"frozen white test card in first tab");
        RECT r{};
        GetClientRect(editor,&r);
        auto dpi=GetDpiForWindow(editor);
        int y0=canvasCenterY(r);
        checkTitle(r);
        checkWheel(r,y0);
        line(r.right/2-20,y0,r.right/2+20,y0);
        const auto red=RGB(255,92,105);
        check(waitFor([&]{return centerPixel()==red;}),"red pen stroke");
        send(freeze(),WM_KEYDOWN,VK_ESCAPE);
        waitForEditor();
        check(waitFor([&]{return centerPixel()==red;}),"cancel restores prior tab");
        snip();
        check(waitFor([&]{return centerPixel()==RGB(255,255,255);}),"second tab independent");
        int tx=MulDiv(195,dpi,96), ty=MulDiv(55,dpi,96);
        line(tx,ty,tx,ty);
        check(waitFor([&]{return centerPixel()==red;}),"first tab's ink retained");
        send(editor,WM_CLOSE);
        check(!IsWindowVisible(editor),"hide to tray");
        send(editor,js::openEditor);
        check(waitFor([&]{return centerPixel()==red;}),"reopen retains tabs");
        std::puts("PASS  ink, Escape, second snip, tab switch, hide and reopen.");
        send(freeze(false),WM_KEYDOWN,VK_ESCAPE);
        waitForEditor();
        ShowWindow(card,SW_HIDE);
        check(waitFor([&]{return centerPixel()==red;}),"immediate cancellation keeps the original tab");
        for (bool hold:{false,true}) {
            auto popup=freeze(false);
            POINT mid{x,y};
            ScreenToClient(popup,&mid);
            POINT start{mid.x-90,mid.y-50}, end{mid.x+90,mid.y+50};
            const bool copying=(GetWindowLongPtrW(popup,GWL_EXSTYLE)&WS_EX_LAYERED)!=0;
            send(popup,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(start.x,start.y));
            send(popup,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(end.x,end.y));
            if (hold) {
                check(waitFor([&]{return !(GetWindowLongPtrW(popup,GWL_EXSTYLE)&WS_EX_LAYERED);}),
                      "drag through transition");
                checkOutline(popup,start,end);
            }
            send(popup,WM_LBUTTONUP,0,MAKELPARAM(end.x,end.y));
            waitForEditor();
            ShowWindow(card,SW_HIDE);
            check(waitFor([&]{return centerPixel()==RGB(255,255,255);}),"early selection captures undimmed pixels");
            std::printf("PASS  %s drag, began %s the desktop copy.\n",
                        hold ? "held" : "quick",copying ? "during" : "after");
        }
        checkDiscard();
    }
};
} // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try {
        Session test;
        test.launch();
        test.exercise();
    } catch(const std::exception &ex) {
        std::fprintf(stderr,"FAIL  %s\n",ex.what());
        return 1;
    }
    return 0;
}
