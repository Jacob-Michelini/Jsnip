#include "app.h"
#include "resource.h"
#include <dwmapi.h>

namespace js {
namespace {
constexpr COLORREF nativeColor(Pixel c) { return RGB(c>>16,c>>8,c); }

void drawItem(const DRAWITEMSTRUCT &item) {
    const auto dpi=GetDpiForWindow(item.hwndItem);
    auto d=[dpi](int n) {return MulDiv(n,dpi,96);};
    Graphics g(item.hDC);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    const auto r=item.rcItem;
    wchar_t text[80]{};
    GetWindowTextW(item.hwndItem,text,int(std::size(text)));
    if (item.CtlID==IDC_SNIP_ICON) {
        ui::fill(g,r,ui::panel);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        ui::roundBox(g,r,d(9),ui::tint);
        ui::icon(g,ui::Icon::Snip,ui::center(r),d(23),ui::accent);
    } else if (item.CtlID==IDC_QUESTION) {
        ui::fill(g,r,ui::panel);
        ui::label(g,r,text,d(18),ui::text,true,Gdiplus::StringAlignmentNear);
    } else {
        const bool cancel=item.CtlID==IDCANCEL;
        const bool pressed=item.itemState&ODS_SELECTED;
        const auto bg=cancel ? (pressed ? 0x42be9b : ui::accent) : (pressed ? 0x67323c : 0x452930);
        const auto fg=cancel ? ui::ink : 0xffa4ae;
        ui::fill(g,r,bg);
        ui::label(g,r,text,d(13),fg,true);
        if ((item.itemState&ODS_FOCUS) && !(item.itemState&ODS_NOFOCUSRECT)) {
            auto focus=ui::inset(r,d(3),d(3));
            Gdiplus::Pen pen(ui::rgb(fg));
            g.DrawRectangle(&pen,ui::rect(focus));
        }
    }
}

INT_PTR CALLBACK discardDialog(HWND dlg,UINT msg,WPARAM wp,LPARAM lp) {
    switch (msg) {
    case WM_INITDIALOG: {
        const auto doc=reinterpret_cast<const Document *>(lp);
        const BOOL dark=TRUE;
        const auto caption=nativeColor(ui::tabs);
        DwmSetWindowAttribute(dlg,20,&dark,sizeof(dark));
        DwmSetWindowAttribute(dlg,35,&caption,sizeof(caption));
        if (doc) {
            auto title=L"Discard Snip "+std::to_wstring(doc->id)+L"?";
            SetDlgItemTextW(dlg,IDC_QUESTION,title.c_str());
            SetDlgItemTextW(dlg,IDC_REASON,doc->ink.canUndo() || doc->exported!=UINT64_MAX
                ? L"Your latest edits haven\u2019t been saved or copied."
                : L"This snip hasn\u2019t been saved or copied.");
        } else {
            SetDlgItemTextW(dlg,IDC_QUESTION,L"Exit Jsnip?");
            SetDlgItemTextW(dlg,IDC_REASON,L"Some changes haven\u2019t been saved or copied. Exiting will close all tabs.");
            SetDlgItemTextW(dlg,IDYES,L"Discard and exit");
        }
        auto owner=GetParent(dlg);
        if (IsWindowVisible(owner) && !IsIconic(owner)) {
            RECT r{},parent{};
            GetWindowRect(dlg,&r);
            GetWindowRect(owner,&parent);
            MONITORINFO mi{};
            mi.cbSize=sizeof(mi);
            if (GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&mi)) {
                auto area=mi.rcWork;
                int x=parent.left+(width(parent)-width(r))/2;
                int y=parent.top+(height(parent)-height(r))/2;
                x=std::clamp<int>(x,area.left,std::max(area.left,area.right-width(r)));
                y=std::clamp<int>(y,area.top,std::max(area.top,area.bottom-height(r)));
                SetWindowPos(dlg,nullptr,x,y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
            }
        }
        SetFocus(GetDlgItem(dlg,IDCANCEL));
        return FALSE;
    }
    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC: {
        auto dc=reinterpret_cast<HDC>(wp);
        SetTextColor(dc,nativeColor(0xc4cdd7));
        SetBkColor(dc,nativeColor(ui::panel));
        SetDCBrushColor(dc,nativeColor(ui::panel));
        return reinterpret_cast<INT_PTR>(GetStockObject(DC_BRUSH));
    }
    case WM_DRAWITEM:
        drawItem(*reinterpret_cast<const DRAWITEMSTRUCT *>(lp));
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDYES: EndDialog(dlg,IDYES); return TRUE;
        case IDOK: EndDialog(dlg,GetFocus()==GetDlgItem(dlg,IDYES) ? IDYES : IDCANCEL); return TRUE;
        case IDCANCEL: EndDialog(dlg,IDCANCEL); return TRUE;
        }
        break;
    case WM_CLOSE: EndDialog(dlg,IDCANCEL); return TRUE;
    }
    return FALSE;
}
} // namespace

bool App::confirmDiscard(const Document *doc) {
    modal_=true;
    auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_DISCARD),window_,
                               discardDialog,reinterpret_cast<LPARAM>(doc));
    modal_=false;
    if (result==-1) prompt(L"Could not open the confirmation. Your snips are still open.");
    return result==IDYES;
}
} // namespace js
