#include "app.h"

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR command,int) {
    HANDLE lock = CreateMutexW(nullptr,FALSE,L"Local\\Jsnip.Desktop.Instance.1");
    if (!lock) return 1;
    if (GetLastError()==ERROR_ALREADY_EXISTS) {
        if (auto other=FindWindowW(js::editorClass,nullptr)) {
            DWORD pid=0;
            GetWindowThreadProcessId(other,&pid);
            AllowSetForegroundWindow(pid);
            PostMessageW(other,js::openEditor,0,0);
        }
        CloseHandle(lock);
        return 0;
    }

    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    int result=1;
    if (Gdiplus::GdiplusStartup(&token,&input,nullptr)==Gdiplus::Ok) {
        result=js::App{}.run(instance,wcscmp(command,L"--startup")==0);
        Gdiplus::GdiplusShutdown(token);
    } else {
        MessageBoxW(nullptr,L"Could not start Windows graphics.",L"Jsnip",MB_ICONERROR);
    }
    CloseHandle(lock);
    return result;
}
