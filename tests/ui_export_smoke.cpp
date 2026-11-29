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
    w.setAspect(4./3.);RECT cr{};GetClientRect(w.videoHost(),&cr);
    expect(std::abs(cr.right-(4./3.)*cr.bottom)<1,"Display aspect");
    w.setFullscreen(true);expect(w.fullscreen(),"Fullscreen");
    w.setFullscreen(false);expect(!w.fullscreen(),"Restore");
    capui::Status s;s.live=true;w.setStatus(s);pump();
    HWND dock=nullptr;
    for(HWND h=GetWindow(w.hwnd(),GW_CHILD);h;h=GetWindow(h,GW_HWNDNEXT)){
        RECT r{};GetClientRect(h,&r);if(!IsWindowVisible(h)||r.bottom>=100||r.right<100)continue;
        POINT origin{};MapWindowPoints(h,w.hwnd(),&origin,1);if(origin.y>cr.bottom/2)dock=h;
    }
    expect(dock!=nullptr,"Visible bottom dock");
    Sleep(3100);SendMessageW(w.hwnd(),WM_TIMER,1,0);
    expect(!IsWindowVisible(dock),"Dock hides after inactivity");
    SendMessageW(w.videoHost(),WM_MOUSEMOVE,0,MAKELPARAM(12,34));expect(IsWindowVisible(dock),"Dock wakes on movement");
    SendMessageW(dock,WM_LBUTTONUP,0,MAKELPARAM(20,20));expect(last==capui::Action::Snapshot,"Screenshot action");
    SendMessageW(w.hwnd(),WM_KEYDOWN,'M',0);expect(w.options().mute,"Mute shortcut");
    SendMessageW(w.hwnd(),WM_KEYDOWN,VK_F2,0);pump();
    HWND form=FindWindowW(L"CapPlayer.Overlay",L"CapPlayer · 设置");expect(form&&IsWindowVisible(form),"Settings opened");
    SendMessageW(form,WM_CLOSE,0,0);expect(!IsWindowVisible(form),"Settings closed");
    w.destroy();puts("PASS UI: ratio, fullscreen, idle dock, wake, capture action, mute, settings");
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
