void App::sizeMini(bool choosePosition){
    if(!mini)return;
    RECT r{},old{};GetWindowRect(win,&old);
    MONITORINFO mi{sizeof(MONITORINFO),{},{},0};
    if(!GetMonitorInfoW(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&mi))return;
    r.right=MulDiv(371,dpi,96);r.bottom=MulDiv(154,dpi,96);
    AdjustWindowRectExForDpi(&r,DWORD(GetWindowLongPtrW(win,GWL_STYLE)),FALSE,DWORD(GetWindowLongPtrW(win,GWL_EXSTYLE)),dpi);
    const int width=std::min(r.right-r.left,mi.rcWork.right-mi.rcWork.left),height=std::min(r.bottom-r.top,mi.rcWork.bottom-mi.rcWork.top);
    const int x=std::clamp(choosePosition?old.right-width:old.left,mi.rcWork.left,mi.rcWork.right-width);
    const int y=std::clamp(old.top,mi.rcWork.top,mi.rcWork.bottom-height);
    SetWindowPos(win,HWND_TOPMOST,x,y,width,height,SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
}
void App::toggleMini(){
    if(!mini){
        if(sheet!=Sheet::Player){changeSheet(Sheet::Player);if(sheet!=Sheet::Player)return;}
        if(fullscreen)fullscreenToggle();
        miniPlacement.length=sizeof miniPlacement;if(!GetWindowPlacement(win,&miniPlacement))return;
        miniStyle=GetWindowLongPtrW(win,GWL_STYLE);if(IsZoomed(win))ShowWindow(win,SW_RESTORE);
        mini=true;hot={};down={};
        SetWindowLongPtrW(win,GWL_STYLE,(miniStyle&~LONG_PTR(WS_THICKFRAME|WS_MAXIMIZEBOX|WS_MAXIMIZE))|WS_CAPTION|WS_SYSMENU);
        SetWindowTextW(win,L"Волна · поверх окон");sizeMini(true);
    }else{
        mini=false;hot={};down={};
        SetWindowLongPtrW(win,GWL_STYLE,miniStyle);SetWindowPlacement(win,&miniPlacement);
        SetWindowPos(win,HWND_NOTOPMOST,0,0,0,0,SWP_FRAMECHANGED|SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
        SetWindowTextW(win,L"Волна — музыкальный плеер");
    }
    SetFocus(win);layout();childPositions();paint();
}
