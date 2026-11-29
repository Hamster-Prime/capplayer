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
    POINT was{},here{100,100};GetCursorPos(&was);ClientToScreen(w.hwnd(),&here);
    SetCursorPos(here.x,here.y);SendMessageW(w.videoHost(),WM_MOUSEMOVE,0,MAKELPARAM(100,100));pump();
    HWND dock=FindWindowW(L"CapPlayer.Dock",L"悬浮功能栏");
    HWND title=FindWindowExW(w.hwnd(),nullptr,L"CapPlayer.Overlay",L"标题栏");
    HWND osd=FindWindowExW(w.hwnd(),nullptr,L"CapPlayer.Overlay",L"播放状态");
    expect(dock&&GetWindow(dock,GW_OWNER)==w.hwnd()&&IsWindowVisible(dock),"Visible owned dock");
    expect(title&&osd&&IsWindowVisible(title)&&IsWindowVisible(osd),"Hover title, border and OSD");
    expect(GetWindowRgn(dock,shape)!=ERROR&&!PtInRegion(shape,3,3),"Pill-shaped dock");
    MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromWindow(w.hwnd(),MONITOR_DEFAULTTONEAREST),&mi);
    RECT dr=bounds(dock);
    expect(std::abs((dr.left+dr.right)-(outer.left+outer.right))<=2,"Horizontally centered dock");
    if(outer.bottom+40<mi.rcWork.bottom)
        expect(dr.top<outer.bottom&&dr.bottom>outer.bottom&&(dr.top+dr.bottom)/2<outer.bottom,"Pill straddles lower edge");
    LPARAM titlePoint=MAKELPARAM(outer.left+100,outer.top+20);
    expect(SendMessageW(w.hwnd(),WM_NCHITTEST,0,titlePoint)==HTCAPTION,"Hover title is draggable");
    expect(SendMessageW(w.hwnd(),WM_NCHITTEST,0,MAKELPARAM(outer.left+2,outer.top+60))==HTLEFT,"Edge is resizable");
    // Test a real idle timeout with the pointer still over the playing video.
    Sleep(3100);SendMessageW(w.hwnd(),WM_TIMER,1,0);
    expect(!IsWindowVisible(dock)&&!IsWindowVisible(title)&&!IsWindowVisible(osd),"Idle hides all playback overlays");
    SendMessageW(w.videoHost(),WM_MOUSEMOVE,0,MAKELPARAM(100,100));
    expect(!IsWindowVisible(dock),"Synthetic move at stationary cursor does not reopen dock");
    SetCursorPos(here.x+1,here.y);SendMessageW(w.videoHost(),WM_MOUSEMOVE,0,MAKELPARAM(101,100));
    expect(IsWindowVisible(dock)&&IsWindowVisible(title),"Movement wakes overlays");
    POINT middle{(dr.left+dr.right)/2,(dr.top+dr.bottom)/2};
    SetCursorPos(middle.x,middle.y);SendMessageW(w.videoHost(),WM_MOUSELEAVE,0,0);
    expect(IsWindowVisible(dock),"Crossing to owned dock does not hide it");
    SendMessageW(dock,WM_LBUTTONUP,0,MAKELPARAM(30,20));expect(last==capui::Action::Snapshot,"Screenshot action");
    if(outer.top>mi.rcWork.top+5){
        SetCursorPos(outer.left+100,outer.top-4);SendMessageW(dock,WM_MOUSELEAVE,0,0);
        expect(!IsWindowVisible(dock)&&!IsWindowVisible(title)&&!IsWindowVisible(osd),"Player leave hides overlays immediately");
    }
    DeleteObject(shape);SetCursorPos(was.x,was.y);
    SendMessageW(w.hwnd(),WM_KEYDOWN,'M',0);expect(w.options().mute,"Mute shortcut");
    SendMessageW(w.hwnd(),WM_KEYDOWN,VK_F2,0);pump();
    HWND form=FindWindowW(L"CapPlayer.Overlay",L"CapPlayer · 设置");expect(form&&IsWindowVisible(form),"Settings opened");
    auto fr=bounds(form);SendMessageW(form,WM_DPICHANGED,MAKEWPARAM(144,144),(LPARAM)&fr);
    HWND cancel=FindWindowExW(form,nullptr,L"BUTTON",L"取消");expect(cancel!=nullptr,"Cancel button");
    auto footer=bounds(cancel);RECT client{};GetClientRect(form,&client);MapWindowPoints(form,nullptr,(POINT*)&client,2);
    expect(footer.bottom<=client.bottom&&footer.right<=client.right,"Settings footer remains within client at higher DPI");
    SendMessageW(form,WM_CLOSE,0,0);expect(!IsWindowVisible(form),"Settings closed");
    w.destroy();puts("PASS UI: borderless, rounded corners, stable HWND, hit tests, edge dock, leave/idle, fullscreen, actions");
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
