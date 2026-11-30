// No capture hardware required. Optional --mp4 additionally requires Windows'
// H.264/AAC media encoders. A successful optional run leaves the MP4 in TEMP.
#include "ui.h"
#include "export.h"
#include "video_win.h"
#include <vfw.h>
#include <wincodec.h>
#include <mfapi.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

static void expect(bool b,const char* message){if(!b)throw std::runtime_error(message);}
static void pump(){MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}}
static std::wstring tempName(const wchar_t* ext){
    wchar_t directory[MAX_PATH]{};
    expect(GetTempPathW(MAX_PATH,directory)>0,"Temp path");
    return std::wstring(directory)+L"CapPlayer-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+ext;
}
static std::shared_ptr<cap::Frame> pattern(){
    auto f=std::make_shared<cap::Frame>();f->width=160;f->height=120;f->pixels.resize(160*120*4);
    for(int y=0;y<120;++y)for(int x=0;x<160;++x){
        auto p=&f->pixels[4*(y*160+x)];p[0]=(BYTE)x;p[1]=(BYTE)y;p[2]=(BYTE)(x^y);p[3]=0xff;
    }
    return f;
}
static void ui(){
    capui::Window w;
    capui::Action last=capui::Action::Tick;
    w.setCallback([&](capui::Action a,const capui::Options&){last=a;});
    expect(w.create(GetModuleHandleW(nullptr)),"Create window");
    expect(IsWindowVisible(w.videoHost()),"Video surface visible");
    auto bounds=[](HWND h){RECT r{};GetWindowRect(h,&r);return r;};
    auto surface=bounds(w.videoHost()),outer=bounds(w.hwnd());
    expect(EqualRect(&surface,&outer),"Borderless video fills whole window");
    expect(!(GetWindowLongW(w.hwnd(),GWL_STYLE)&WS_CAPTION),"No native caption");
    w.setAspect(16./9.);w.setAspect(4./3.);
    RECT stable=bounds(w.hwnd());expect(EqualRect(&stable,&outer),"Crop / aspect changes never resize the window");
    RECT drag{0,0,800,540};SendMessageW(w.hwnd(),WM_SIZING,WMSZ_RIGHT,(LPARAM)&drag);
    expect(drag.bottom==600&&drag.right==800,"Aspect constraint applies to user drags only");

    HRGN shape=CreateRectRgn(0,0,0,0);
    expect(GetWindowRgn(w.hwnd(),shape)!=ERROR&&!PtInRegion(shape,0,0)&&PtInRegion(shape,30,30),"Rounded window corners");
    w.setFullscreen(true);expect(w.fullscreen(),"Fullscreen");
    expect(GetWindowRgn(w.hwnd(),shape)==ERROR,"Fullscreen has no corner cutouts");
    MONITORINFO monitor{sizeof(monitor)};GetMonitorInfoW(MonitorFromWindow(w.hwnd(),MONITOR_DEFAULTTONEAREST),&monitor);
    RECT suggested=outer;SendMessageW(w.hwnd(),WM_DPICHANGED,MAKEWPARAM(144,144),(LPARAM)&suggested);
    auto full=bounds(w.hwnd());expect(EqualRect(&full,&monitor.rcMonitor),"DPI change keeps fullscreen on the entire physical monitor");
    SendMessageW(w.hwnd(),WM_DPICHANGED,MAKEWPARAM(96,96),(LPARAM)&suggested);
    w.setFullscreen(false);expect(!w.fullscreen(),"Restore");
    stable=bounds(w.hwnd());expect(EqualRect(&stable,&outer),"Restored window placement");
    capui::Status s;s.live=true;w.setStatus(s);
    POINT was{};GetCursorPos(&was);
    auto pointer=[&](int x,int y){
        SetCursorPos(x,y);
        // Use screen coordinates as an actual NC hit (drag surface) does.
        SendMessageW(w.hwnd(),WM_NCMOUSEMOVE,HTCAPTION,MAKELPARAM(x,y));pump();
    };
    HWND dock=FindWindowW(L"CapPlayer.Dock",L"悬浮功能栏");
    HWND title=FindWindowExW(w.hwnd(),nullptr,L"CapPlayer.Overlay",L"标题栏");
    HWND osd=FindWindowExW(w.hwnd(),nullptr,L"CapPlayer.Overlay",L"播放状态");
    expect(dock&&title&&osd&&GetWindow(dock,GW_OWNER)==w.hwnd(),"Owned overlays exist");
    auto clear=[&]{return !IsWindowVisible(dock)&&!IsWindowVisible(title)&&!IsWindowVisible(osd);};
    SendMessageW(w.hwnd(),WM_ENTERSIZEMOVE,0,0);SendMessageW(w.hwnd(),WM_EXITSIZEMOVE,0,0);
    pointer(outer.left+100,outer.top+105);expect(clear(),"Moving on video does not show controls");
    LPARAM center=MAKELPARAM(outer.left+200,outer.top+120);
    expect(SendMessageW(w.hwnd(),WM_NCHITTEST,0,center)==HTCAPTION&&
        SendMessageW(w.videoHost(),WM_NCHITTEST,0,center)==HTTRANSPARENT,"Center delegates native drag to root");
    expect(SendMessageW(w.hwnd(),WM_NCHITTEST,0,MAKELPARAM(outer.left+2,outer.top+60))==HTLEFT,"Edge is resizable");
    pointer(outer.left+100,outer.top+20);
    expect(IsWindowVisible(dock)&&IsWindowVisible(title)&&IsWindowVisible(osd),"Top zone reveals chrome");
    expect(GetWindowRgn(dock,shape)!=ERROR&&!PtInRegion(shape,3,3),"Pill-shaped dock");
    MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromWindow(w.hwnd(),MONITOR_DEFAULTTONEAREST),&mi);
    RECT dr=bounds(dock);
    expect(std::abs((dr.left+dr.right)-(outer.left+outer.right))<=2,"Horizontally centered dock");
    if(outer.bottom+40<mi.rcWork.bottom)
        expect(dr.top<outer.bottom&&dr.bottom>outer.bottom&&(dr.top+dr.bottom)/2<outer.bottom,"Pill straddles lower edge");
    Sleep(3100);SendMessageW(w.hwnd(),WM_TIMER,1,0);
    expect(IsWindowVisible(title)&&IsWindowVisible(dock),"Stationary pointer on title keeps controls");
    POINT middle{(dr.left+dr.right)/2,(dr.top+dr.bottom)/2};
    pointer(middle.x,middle.y);SendMessageW(w.videoHost(),WM_MOUSELEAVE,0,0);
    Sleep(3100);SendMessageW(w.hwnd(),WM_TIMER,1,0);
    expect(IsWindowVisible(title)&&IsWindowVisible(dock),"Stationary pointer on dock keeps controls");
    SendMessageW(dock,WM_LBUTTONDOWN,0,MAKELPARAM(30,20));SendMessageW(dock,WM_LBUTTONUP,0,MAKELPARAM(30,20));
    expect(last==capui::Action::Snapshot,"Screenshot action");
    pointer(outer.left+100,outer.top+103);Sleep(3100);
    pointer(outer.left+101,outer.top+104);SendMessageW(w.hwnd(),WM_TIMER,1,0);
    expect(clear(),"Motion on video does not postpone idle hide");
    pointer(middle.x,outer.bottom-2);
    expect(clear()&&SendMessageW(w.hwnd(),WM_NCHITTEST,0,MAKELPARAM(middle.x,outer.bottom-2))==HTBOTTOM,
        "Hidden dock never takes bottom resize handle");
    pointer(middle.x,dr.top+8);expect(IsWindowVisible(dock),"Hidden dock can be revealed from its in-window zone");

    // During the native size/move loop even a hotspot crossed as it moves
    // underneath the cursor must not show the dock, caption or information.
    auto opt=w.options();opt.persistentInfo=true;w.setOptions(opt);
    HWND toast=FindWindowExW(w.hwnd(),nullptr,L"CapPlayer.Overlay",L"操作提示");w.presentMessage(L"截图测试");
    expect(IsWindowVisible(toast),"Action toast visible before drag");
    SendMessageW(w.hwnd(),WM_ENTERSIZEMOVE,0,0);expect(clear(),"Entering drag hides all chrome including pinned OSD");
    expect(!IsWindowVisible(toast),"Dragging suspends visible toast");
    w.presentMessage(L"测试完成");expect(!IsWindowVisible(toast),"No new toast during resize");
    for(int k=0;k<3;++k){
        pointer(outer.left+120+k,outer.top+18);SendMessageW(w.hwnd(),WM_TIMER,1,0);expect(clear(),"No overlay flicker in modal drag");
    }
    SendMessageW(w.hwnd(),WM_EXITSIZEMOVE,0,0);
    SendMessageW(w.hwnd(),WM_NCMOUSEMOVE,HTCAPTION,MAKELPARAM(outer.left+122,outer.top+18));
    expect(!IsWindowVisible(title)&&!IsWindowVisible(dock)&&IsWindowVisible(osd),"Pinned OSD alone resumes after drag");
    pointer(outer.left+130,outer.top+122);expect(IsWindowVisible(osd)&&!IsWindowVisible(dock),"Pin never reveals toolbar");
    opt.persistentInfo=false;w.setOptions(opt);expect(clear(),"Disabling pin restores clean video");
    if(outer.top>mi.rcWork.top+5){
        pointer(outer.left+120,outer.top+19);SetCursorPos(outer.left+100,outer.top-4);SendMessageW(dock,WM_MOUSELEAVE,0,0);
        expect(clear(),"Player leave hides overlays immediately");
    }
    DeleteObject(shape);SetCursorPos(was.x,was.y);
    SendMessageW(w.hwnd(),WM_KEYDOWN,'M',0);expect(w.options().mute,"Mute shortcut");
    SendMessageW(w.hwnd(),WM_KEYDOWN,VK_F2,0);pump();
    HWND form=FindWindowW(L"CapPlayer.Overlay",L"CapPlayer · 设置");expect(form&&IsWindowVisible(form),"Settings opened");
    auto fr=bounds(form);SendMessageW(form,WM_DPICHANGED,MAKEWPARAM(144,144),(LPARAM)&fr);
    HWND cancel=FindWindowExW(form,nullptr,L"BUTTON",L"取消");expect(cancel!=nullptr,"Cancel button");
    auto footer=bounds(cancel);RECT client{};GetClientRect(form,&client);MapWindowPoints(form,nullptr,(POINT*)&client,2);
    expect(footer.bottom<=client.bottom&&footer.right<=client.right,"Settings footer remains within client at higher DPI");
    HWND pin=FindWindowExW(form,nullptr,L"BUTTON",L"常显视频信息（不展开工具栏）");
    HWND apply=FindWindowExW(form,nullptr,L"BUTTON",L"应用并关闭");
    expect(pin&&apply&&!w.options().persistentInfo,"Pinned telemetry setting defaults off");
    SendMessageW(pin,BM_CLICK,0,0);SendMessageW(apply,BM_CLICK,0,0);
    expect(!IsWindowVisible(form)&&w.options().persistentInfo&&IsWindowVisible(osd),"Apply telemetry setting");
    // Mock adapter identity only. NVIDIA lists the real NIS backend and no
    // longer offers the removed, never-rendering DLSS experiment.
    w.setAdapterVendor(0x10de);
    SendMessageW(w.hwnd(),WM_KEYDOWN,VK_F2,0);
    HWND quality=nullptr;
    for(HWND cb=nullptr;(cb=FindWindowExW(form,cb,L"COMBOBOX",nullptr));){
        if(SendMessageW(cb,CB_FINDSTRINGEXACT,-1,(LPARAM)L"AMD FSR 1.0 · EASU + RCAS")!=CB_ERR){quality=cb;break;}
    }
    expect(quality!=nullptr,"FSR combo present");
    auto selectSr=[&](int id){
        int count=(int)SendMessageW(quality,CB_GETCOUNT,0,0);
        for(int i=0;i<count;++i)if(SendMessageW(quality,CB_GETITEMDATA,i,0)==id){
            SendMessageW(quality,CB_SETCURSEL,i,0);
            SendMessageW(form,WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(quality),CBN_SELCHANGE),(LPARAM)quality);
            return true;
        }
        return false;
    };
    expect(SendMessageW(quality,CB_GETCOUNT,0,0)==5&&!selectSr(capui::sr::RetiredExperiment),"No DLSS entry on NVIDIA");
    expect(selectSr(capui::sr::Nis),"NVIDIA offers actual NIS backend");
    SendMessageW(apply,BM_CLICK,0,0);
    expect(w.options().superResolution&&w.options().srQuality==capui::sr::Nis&&
        capui::sr::backend(true,w.options().srQuality)==capui::sr::Nis,"NIS selection applies");
    // A profile still holding the retired experiment ID loads as "off".
    auto legacy=w.options();legacy.superResolution=true;legacy.srQuality=capui::sr::RetiredExperiment;w.setOptions(legacy);
    expect(!w.options().superResolution&&w.options().srQuality!=capui::sr::RetiredExperiment,"Legacy DLSS profile maps to off");
    for(auto vendor:{0x8086,0x1002}){
        w.setAdapterVendor(vendor);SendMessageW(w.hwnd(),WM_KEYDOWN,VK_F2,0);
        if(vendor==0x8086)expect(!w.options().superResolution,"Changing GPU does not silently enable FSR");
        expect(SendMessageW(quality,CB_GETCOUNT,0,0)==2&&!selectSr(capui::sr::Nis)&&selectSr(capui::sr::Fsr1),
            "Intel and AMD offer only off and FSR");
        SendMessageW(apply,BM_CLICK,0,0);
        expect(w.options().srQuality==capui::sr::Fsr1&&capui::sr::backend(w.options().superResolution,w.options().srQuality)==3,
            "Vendor-filtered combo retains FSR backend ID");
    }
    SendMessageW(w.hwnd(),WM_KEYDOWN,VK_F2,0);SendMessageW(form,WM_CLOSE,0,0);
    expect(!IsWindowVisible(form),"Settings closed");
    w.destroy();puts("PASS UI: borderless, rounded corners, stable HWND, drag hit tests, hotspot hold/leave/idle, drag suppression, pinned info, fullscreen, actions");
}
static void png(){
    auto f=pattern();auto name=tempName(L".png");
    expect(capplayer::savePng(name,f).empty(),"WIC PNG save");
    expect(!capplayer::savePng(name,f).empty(),"No overwrite of PNG");
    auto h=CreateFileW(name.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    expect(h!=INVALID_HANDLE_VALUE,"PNG exists");
    BYTE head[24]{};DWORD got=0;ReadFile(h,head,24,&got,nullptr);CloseHandle(h);
    expect(got==24&&!memcmp(head,"\x89PNG\r\n\x1a\n",8)&&head[19]==160&&head[23]==120,"PNG signature and size");
    expect(GetFileAttributesW((name+L".partial").c_str())==INVALID_FILE_ATTRIBUTES,"No partial left");
    DeleteFileW(name.c_str());puts("PASS WIC: PNG signature, dimensions, no-overwrite, no residual partial");
}
static void checkAvi(const std::wstring& path){
    AVIFileInit();
    PAVIFILE file=nullptr;expect(AVIFileOpenW(&file,path.c_str(),OF_READ,nullptr)==AVIERR_OK,"VfW opens AVI");
    PAVISTREAM video=nullptr,audio=nullptr;
    expect(AVIFileGetStream(file,&video,streamtypeVIDEO,0)==AVIERR_OK,"AVI video stream");
    expect(AVIFileGetStream(file,&audio,streamtypeAUDIO,0)==AVIERR_OK,"AVI audio stream");
    AVISTREAMINFOW info{},sound{};
    expect(AVIStreamInfoW(video,&info,sizeof(info))==AVIERR_OK,"AVI video info");
    expect(AVIStreamInfoW(audio,&sound,sizeof(sound))==AVIERR_OK,"AVI audio info");
    expect(info.fccHandler==mmioFOURCC('M','J','P','G') && double(info.dwRate)/info.dwScale==30,"True MJPG at 30 fps");
    expect(info.dwLength>=30&&std::abs(double(info.dwLength)/30-double(sound.dwLength)/48000)<.12,"AVI audio/video timebase");
    LONG bytes=0,samples=0;expect(AVIStreamRead(video,15,1,nullptr,0,&bytes,&samples)==AVIERR_OK&&bytes>0,"Seek MJPEG frame");
    std::vector<BYTE> jpeg(bytes);expect(AVIStreamRead(video,15,1,jpeg.data(),bytes,&bytes,&samples)==AVIERR_OK,"Read indexed JPEG");
    HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);expect(SUCCEEDED(co)||co==RPC_E_CHANGED_MODE,"COM init");
    using cap::detail::Ptr;
    {
        Ptr<IWICImagingFactory> wic;
        expect(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_IWICImagingFactory,wic.ppv())),"WIC init");
        Ptr<IWICStream> st;expect(SUCCEEDED(wic->CreateStream(st.put()))&&SUCCEEDED(st->InitializeFromMemory(jpeg.data(),bytes)),"WIC input");
        Ptr<IWICBitmapDecoder> dec;expect(SUCCEEDED(wic->CreateDecoderFromStream(st.get(),nullptr,WICDecodeMetadataCacheOnLoad,dec.put())),"WIC JPEG decoder");
        Ptr<IWICBitmapFrameDecode> im;expect(SUCCEEDED(dec->GetFrame(0,im.put())),"Decode indexed MJPEG frame");
        UINT w=0,h=0;expect(SUCCEEDED(im->GetSize(&w,&h))&&w==160&&h==120,"Decoded MJPEG geometry");
        Ptr<IWICFormatConverter> cv;expect(SUCCEEDED(wic->CreateFormatConverter(cv.put()))&&SUCCEEDED(cv->Initialize(im.get(),GUID_WICPixelFormat24bppBGR,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)),"JPEG convert");
        std::vector<BYTE> rgb(w*h*3);expect(SUCCEEDED(cv->CopyPixels(nullptr,w*3,(UINT)rgb.size(),rgb.data())),"Decoded pixels");
        expect(std::abs(rgb[(60*w+84)*3]-84)<15&&std::abs(rgb[(60*w+84)*3+1]-60)<15,"Source color matches");
    }
    if(SUCCEEDED(co))CoUninitialize();
    std::vector<int16_t> pcm(48000);bytes=0;samples=0;
    expect(AVIStreamRead(audio,4800,24000,pcm.data(),(LONG)(pcm.size()*2),&bytes,&samples)==AVIERR_OK,"Read PCM");
    size_t valid=0;for(int i=0;i<samples;++i)if(pcm[i*2]==1200&&pcm[i*2+1]==-1200)++valid;
    expect(valid>=16000,"PCM channel values");
    AVIStreamRelease(video);AVIStreamRelease(audio);AVIFileRelease(file);AVIFileExit();
    std::printf("PASS fallback: VfW indexed seek + WIC decoded MJPEG, PCM stereo, %lu frames / %lu samples\n",info.dwLength,sound.dwLength);
}
static void mp4(bool strict){
    auto f=pattern();auto path=tempName(L".mp4");
    capplayer::Recorder r;r.start(path,160,120,30,48000);
    std::array<int16_t,3200> stereo{};
    for(size_t i=0;i<stereo.size();++i)stereo[i]=i%2?-1200:1200;
    for(int i=0;i<40&&r.active();++i){
        if(i%6!=1)r.video(f); // simulate periodic video drops
        r.audio(stereo.data(),1600,48000,0);Sleep(33);
    }
    r.stop();
    auto notice=r.takeNotice();auto h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(h==INVALID_HANDLE_VALUE){
        int n=WideCharToMultiByte(CP_UTF8,0,notice.c_str(),-1,nullptr,0,nullptr,nullptr);std::vector<char> utf8(n);
        WideCharToMultiByte(CP_UTF8,0,notice.c_str(),-1,utf8.data(),n,nullptr,nullptr);puts(utf8.data());
        auto avi=path.substr(0,path.size()-4)+L".avi";
        if(GetFileAttributesW(avi.c_str())!=INVALID_FILE_ATTRIBUTES)checkAvi(avi);
        else throw std::runtime_error("No MP4 or AVI");
        if(strict)throw std::runtime_error("MP4 unavailable; AVI fallback is not MP4");
        return;
    }
    DWORD got=0;BYTE header[12]{};ReadFile(h,header,12,&got,nullptr);CloseHandle(h);
    expect(got==12&&!memcmp(header+4,"ftyp",4),"MP4 ftyp");
    std::printf("PASS H.264/AAC; saved test file with process ID %lu in TEMP\n",GetCurrentProcessId());
}
int main(int argc,char** argv){
    try{
        ui();png();
        if(argc==2&&(!strcmp(argv[1],"--mp4")||!strcmp(argv[1],"--record"))){
            expect(SUCCEEDED(MFStartup(MF_VERSION)),"MF startup");mp4(!strcmp(argv[1],"--mp4"));MFShutdown();
        }
    }catch(const std::exception& e){std::fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
    return 0;
}
