#include <windows.h>
#include <cstdio>
#include <cwchar>

int wmain(int argc,wchar_t* argv[]){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto w=FindWindowW(L"VolnaPlayer.Main",nullptr);
    if(!w)return 3;
    if(argc>1&&!std::wcscmp(argv[1],L"close")){PostMessageW(w,WM_CLOSE,0,0);return 0;}
    if(argc>1&&!std::wcscmp(argv[1],L"focus")){SetForegroundWindow(w);return 0;}
    if(argc>1&&!std::wcscmp(argv[1],L"token-length")){
        const auto token=GetDlgItem(w,101);
        if(!token||!IsWindowVisible(token))return 6;
        std::printf("%lld\n",static_cast<long long>(SendMessageW(token,WM_GETTEXTLENGTH,0,0)));
        return 0;
    }
    if(argc>2&&!std::wcscmp(argv[1],L"query")){
        const auto q=GetDlgItem(w,100);
        return q&&IsWindowVisible(q)&&SendMessageW(q,WM_SETTEXT,0,reinterpret_cast<LPARAM>(argv[2]))?0:4;
    }
    if(argc>3&&!std::wcscmp(argv[1],L"size")){
        const int cw=_wtoi(argv[2]), ch=_wtoi(argv[3]);
        RECT r{0,0,cw,ch};const auto dpi=GetDpiForWindow(w);
        AdjustWindowRectExForDpi(&r,DWORD(GetWindowLongPtrW(w,GWL_STYLE)),FALSE,DWORD(GetWindowLongPtrW(w,GWL_EXSTYLE)),dpi);
        return SetWindowPos(w,nullptr,65,46,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE|SWP_NOZORDER)?0:5;
    }
    POINT xy{}; RECT r{};
    ClientToScreen(w,&xy);GetClientRect(w,&r);
    const auto q=GetDlgItem(w,100);
    std::printf("%ld %ld %ld %ld %u %d\n",xy.x,xy.y,r.right,r.bottom,GetDpiForWindow(w),int(q&&IsWindowVisible(q)));
    return 0;
}
