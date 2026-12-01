// Exercise the real Win32 shell with synthetic capture formats, without a
// capture card, DirectX device, vendor runtime, or EngineController session.
#include "ui.h"
#include <commctrl.h>
#include <windowsx.h>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void check(bool condition,const char* description){
    if(!condition)throw std::runtime_error(description);
}
void pump(){
    MSG m{};
    while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){
        TranslateMessage(&m);DispatchMessageW(&m);
    }
}
RECT bounds(HWND h){RECT r{};GetWindowRect(h,&r);return r;}
std::wstring text(HWND h){
    std::wstring value(size_t(GetWindowTextLengthW(h))+1,L'\0');
    value.resize(GetWindowTextW(h,value.data(),int(value.size())));return value;
}
HWND child(HWND parent,const wchar_t* cls,const std::wstring& value,bool visible=true){
    for(HWND h=nullptr;(h=FindWindowExW(parent,h,cls,nullptr));)
        if((!visible||IsWindowVisible(h))&&text(h)==value)return h;
    return nullptr;
}
HWND comboContaining(HWND parent,const wchar_t* value){
    for(HWND h=nullptr;(h=FindWindowExW(parent,h,L"COMBOBOX",nullptr));)
        if(IsWindowVisible(h)&&SendMessageW(h,CB_FINDSTRINGEXACT,-1,(LPARAM)value)!=CB_ERR)return h;
    return nullptr;
}
void select(HWND combo,const wchar_t* value){
    check(combo!=nullptr,"Expected combo is visible");
    auto index=SendMessageW(combo,CB_FINDSTRINGEXACT,-1,(LPARAM)value);
    check(index!=CB_ERR,"Expected combo choice exists");
    SendMessageW(combo,CB_SETCURSEL,index,0);
    SendMessageW(GetParent(combo),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(combo),CBN_SELCHANGE),(LPARAM)combo);
    pump();
}
HWND tooltipFor(HWND root){
    for(HWND h=nullptr;(h=FindWindowExW(nullptr,h,TOOLTIPS_CLASSW,nullptr));)
        if(GetWindow(h,GW_OWNER)==root)return h;
    return nullptr;
}
// The dock's tooltip rectangles are also its public hit targets. This keeps
// the test valid when slot widths, DPI, or the number of toolbar rows change.
POINT slot(HWND dock,HWND tips,UINT id){
    TOOLINFOW info{};info.cbSize=sizeof(info);info.hwnd=dock;info.uId=id;
    wchar_t description[512]{};info.lpszText=description;
    check(SendMessageW(tips,TTM_GETTOOLINFOW,0,(LPARAM)&info)!=FALSE,"Dock slot has a tooltip and hit target");
    return {(info.rect.left+info.rect.right)/2,(info.rect.top+info.rect.bottom)/2};
}
void dockClick(HWND dock,HWND tips,UINT id,bool right=false){
    POINT p=slot(dock,tips,id);
    if(right){
        POINT screen=p;ClientToScreen(dock,&screen);
        SendMessageW(dock,WM_CONTEXTMENU,(WPARAM)dock,MAKELPARAM(screen.x,screen.y));
    }else{
        SendMessageW(dock,WM_LBUTTONDOWN,0,MAKELPARAM(p.x,p.y));
        SendMessageW(dock,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
    }
    pump();
}
void click(HWND parent,const wchar_t* label){
    auto h=child(parent,L"BUTTON",label);check(h!=nullptr,"Expected button is visible");
    SendMessageW(h,BM_CLICK,0,0);pump();
}
void snapshot(){
    // Optional artifact for reviewing the actual GDI UI under native Windows
    // or Wine. Normal test runs do not write an image.
    wchar_t path[MAX_PATH]{};
    if(!GetEnvironmentVariableW(L"CAPPLAYER_UI_SMOKE_SNAPSHOT",path,MAX_PATH))return;
    HDC screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
    const int width=GetSystemMetrics(SM_CXSCREEN),height=GetSystemMetrics(SM_CYSCREEN);
    HBITMAP bitmap=CreateCompatibleBitmap(screen,width,height);
    auto old=SelectObject(dc,bitmap);check(BitBlt(dc,0,0,width,height,screen,0,0,SRCCOPY)!=FALSE,"Capture UI screenshot");
    SelectObject(dc,old);
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=width;info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    std::vector<BYTE> pixels(size_t(width)*height*4);
    check(GetDIBits(dc,bitmap,0,height,pixels.data(),&info,DIB_RGB_COLORS)!=0,"Read UI screenshot pixels");
    DeleteObject(bitmap);DeleteDC(dc);ReleaseDC(nullptr,screen);
    BITMAPFILEHEADER header{};header.bfType=0x4d42;header.bfOffBits=sizeof(header)+sizeof(info.bmiHeader);header.bfSize=header.bfOffBits+DWORD(pixels.size());
    auto file=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    check(file!=INVALID_HANDLE_VALUE,"Create UI screenshot artifact");
    DWORD written=0;WriteFile(file,&header,sizeof(header),&written,nullptr);WriteFile(file,&info.bmiHeader,sizeof(info.bmiHeader),&written,nullptr);
    WriteFile(file,pixels.data(),DWORD(pixels.size()),&written,nullptr);CloseHandle(file);
}
veyra::source::CaptureFormat format(int index,unsigned width,unsigned height,double fps,const wchar_t* key){
    veyra::source::CaptureFormat f;
    f.index=index;f.width=width;f.height=height;f.fps=fps;f.key=key;f.pixel=L"NV12";
    f.interval100ns=veyra::source::captureFrameInterval(fps);return f;
}
void smoke(){
    using capui::Action;
    // IDs identify actions, not geometry. Tooltip rectangles provide geometry.
    constexpr UINT source=110,resolution=111,frameRate=112,sr=103,fg=104,nr=113;
    capui::Window window;
    capui::Options requested;
    bool previewed=false,applied=false;
    const std::vector formats{format(0,1920,1080,60,L"1080-60"),format(1,1920,1080,30,L"1080-30"),format(2,1280,720,60,L"720-60")};
    window.setCallback([&](Action action,const capui::Options& options){
        if(action==Action::PreviewDevice){
            previewed=true;
            // Model a profile/format query response; playback remains untouched.
            auto draft=options;draft.profile=L"默认";
            window.setPreviewOptions(draft);
            window.setFormatsFor(draft.deviceId,formats,L"");
        }
        if(action==Action::ApplyOptions){applied=true;requested=options;}
    });
    check(window.create(GetModuleHandleW(nullptr),L"CapPlayer UI smoke"),"Create real Win32 window");
    // A tall window leaves room to assess the floating panel at normal scale.
    SetWindowPos(window.hwnd(),nullptr,80,30,1100,820,SWP_NOZORDER);
    window.setDevices({{L"card-a",L"Capture A"},{L"card-b",L"Capture B"}});
    capui::Options initial;initial.deviceId=L"card-a";initial.formatKey=L"1080-60";
    initial.settings.frameGenerationBackend=veyra::engine::FrameGenerationBackend::Vfg;
    initial.settings.multiplier=1;initial.settings.sr=false;initial.settings.nr=false;
    window.setOptions(initial);window.setFormats(formats,L"");
    capui::Status status;status.live=true;status.sourceFps=60;window.setStatus(status);pump();
    auto dock=FindWindowW(L"CapPlayer.Dock",L"悬浮功能栏");
    auto tips=tooltipFor(window.hwnd());
    check(dock&&tips,"Owned dock and tooltip exist");
    for(auto id:{source,resolution,frameRate,sr,fg,nr})slot(dock,tips,id);

    dockClick(dock,tips,sr,true);
    auto form=FindWindowW(L"CapPlayer.Overlay",L"CapPlayer · 设置");
    check(form&&IsWindowVisible(form),"Right-click SR opens settings");
    check(!(GetWindowLongPtrW(form,GWL_STYLE)&WS_CAPTION),"Dock settings use a floating panel");
    check(child(form,L"BUTTON",L"启用超分辨率")!=nullptr,"SR panel exposes enable control");
    check(comboContaining(form,L"AMD FSR 超分")!=nullptr,"Removing FSR frame generation retains FSR super resolution");
    auto panel=bounds(form),bar=bounds(dock);
    check(panel.bottom<=bar.top,"Floating settings are anchored above the bottom dock");
    MONITORINFO monitor{sizeof(monitor)};GetMonitorInfoW(MonitorFromWindow(form,MONITOR_DEFAULTTONEAREST),&monitor);
    check(panel.left>=monitor.rcWork.left&&panel.top>=monitor.rcWork.top&&panel.right<=monitor.rcWork.right&&panel.bottom<=monitor.rcWork.bottom,
        "Floating panel remains within the work area");
    check(IsWindowVisible(dock),"Dock remains available while editing floating settings");
    click(form,L"启用超分辨率");

    dockClick(dock,tips,nr,true);
    check(child(form,L"BUTTON",L"启用 AI 降噪")!=nullptr,"Right-click AI NR opens the NR page");
    auto intensity=child(form,L"EDIT",L"100");check(intensity!=nullptr,"NR intensity is editable");
    SetWindowTextW(intensity,L"63");
    dockClick(dock,tips,fg,true);
    auto backend=comboContaining(form,L"NVIDIA VFG");
    check(backend!=nullptr,"VFG has the short name in the actual FG combo");
    check(SendMessageW(backend,CB_GETCOUNT,0,0)==4,"FG combo contains only retained providers");
    for(int i=0,n=int(SendMessageW(backend,CB_GETCOUNT,0,0));i<n;++i){
        wchar_t label[256]{};SendMessageW(backend,CB_GETLBTEXT,i,(LPARAM)label);
        std::wstring value=label;
        check(value.find(L"ANR")==value.npos&&value.find(L"FSR")==value.npos&&value.find(L"RIFE")==value.npos,"Removed FG providers are absent");
    }
    auto opticalFlow=comboContaining(form,L"NVIDIA 光流（NVOF）");
    check(opticalFlow&&SendMessageW(opticalFlow,CB_FINDSTRINGEXACT,-1,(LPARAM)L"AMD FidelityFX 光流")!=CB_ERR,
        "The floating FG panel offers both NVOF and AMD FidelityFX optical flow");
    select(backend,L"Intel XeSS · 实验");
    select(opticalFlow,L"NVIDIA 光流（NVOF）");
    select(opticalFlow,L"AMD FidelityFX 光流");
    UpdateWindow(form);UpdateWindow(dock);GdiFlush();snapshot();
    dockClick(dock,tips,nr,true);
    check(child(form,L"EDIT",L"63")!=nullptr,"Switching floating pages preserves unapplied edits");

    dockClick(dock,tips,resolution);
    auto resolutions=comboContaining(form,L"1280 × 720");
    check(resolutions!=nullptr,"Bottom resolution entry opens capture format controls");
    select(resolutions,L"1280 × 720");
    window.setFormats(formats,L"Synthetic rescan");
    auto selectedResolution=SendMessageW(resolutions,CB_GETCURSEL,0,0);
    check(selectedResolution==SendMessageW(resolutions,CB_FINDSTRINGEXACT,-1,(LPARAM)L"1280 × 720"),
        "A background format rescan preserves the edited resolution");
    // Returning through another bottom entry must not restore the saved format.
    dockClick(dock,tips,frameRate);
    auto pixels=comboContaining(form,L"NV12");check(pixels!=nullptr,"Frame-rate entry exposes linked pixel-format controls");
    check(comboContaining(form,L"60.000 fps")!=nullptr,"Frame-rate control is available in floating settings");
    click(form,L"应用并关闭");
    check(applied&&!IsWindowVisible(form),"Apply commits the combined settings once and closes the panel");
    check(requested.formatKey==L"720-60"&&requested.settings.sr&&requested.settings.model.intensity>.629f&&requested.settings.model.intensity<.631f&&
        requested.settings.opticalFlowBackend==veyra::engine::OpticalFlowBackend::AmdFidelityFx&&
        requested.settings.fgMotion==veyra::engine::MotionSource::OpticalFlow,
        "One apply retains capture format, SR toggle, NR strength and optical-flow selection from different panels");

    applied=false;
    dockClick(dock,tips,source);
    auto devices=comboContaining(form,L"Capture B");select(devices,L"Capture B");
    check(previewed&&window.options().deviceId==L"card-a","Selecting a device previews formats without changing playback options");
    window.setFormatsFor(L"card-a",{format(0,3840,2160,30,L"4k-30")},L"Late reply for previous device");
    check(comboContaining(form,L"1280 × 720")!=nullptr&&!comboContaining(form,L"3840 × 2160"),
        "A stale format result for another device cannot replace the previewed device's choices");
    click(form,L"取消");
    check(!applied&&window.options().deviceId==L"card-a","Cancel discards the selected device");
    // A delayed probe answer after Cancel must neither reopen nor commit it.
    auto stale=window.options();stale.deviceId=L"card-b";window.setPreviewOptions(stale);
    check(!IsWindowVisible(form)&&window.options().deviceId==L"card-a","Late device preview cannot revive canceled edits");

    SetWindowPos(window.hwnd(),nullptr,80,10,500,200,SWP_NOZORDER);pump();
    auto smallDock=bounds(dock);check(smallDock.bottom-smallDock.top>90,"A narrow player uses two dock rows");
    auto target=slot(dock,tips,fg);
    SendMessageW(dock,WM_RBUTTONUP,0,MAKELPARAM(target.x,target.y));pump();
    check(IsWindowVisible(form)&&comboContaining(form,L"NVIDIA VFG"),"An actual right-button release opens FG settings in the two-row dock");
    auto below=bounds(form);
    check(below.top>=smallDock.bottom&&below.bottom-below.top>=500,"A small player near the screen top opens a readable panel below the dock");
    SendMessageW(form,WM_CLOSE,0,0);pump();

    SendMessageW(window.hwnd(),WM_KEYDOWN,VK_F2,0);pump();
    check(IsWindowVisible(form)&&(GetWindowLongPtrW(form,GWL_STYLE)&WS_CAPTION),"F2 still opens the full settings window");
    auto normal=bounds(form);SendMessageW(form,WM_DPICHANGED,MAKEWPARAM(144,144),(LPARAM)&normal);pump();
    auto apply=child(form,L"BUTTON",L"应用并关闭");
    auto footer=bounds(apply);RECT client{};GetClientRect(form,&client);MapWindowPoints(form,nullptr,(POINT*)&client,2);
    check(apply&&footer.bottom<=client.bottom&&footer.right<=client.right,"Apply stays visible after DPI changes");
    SendMessageW(form,WM_CLOSE,0,0);window.destroy();pump();
}
}
int main(){
    SetProcessDPIAware();
    try{smoke();puts("PASS: floating dock settings, linked capture choices, combined apply/cancel, device preview, FG choices, DPI");}
    catch(const std::exception& e){std::fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
