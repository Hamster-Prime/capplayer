#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "video.h"
#include "sr_modes.h"
#include "flow_timing.h"
#include "flow_scene.h"
#include "rife_backend.h"
#include "rife_worker.h"
#include "video_gpu.h"
#include "video_win.h"
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace cap {
using detail::Ptr;
using Clock=std::chrono::steady_clock;
using Ms=std::chrono::duration<double,std::milli>;
namespace {
struct Failure { HRESULT code; const wchar_t* where; };
void ok(HRESULT hr,const wchar_t* where){if(FAILED(hr)) throw Failure{hr,where};}
std::wstring message(Failure f){
    std::wostringstream s;s<<f.where<<L" (0x"<<std::hex<<static_cast<unsigned>(f.code)<<L")";return s.str();
}
std::wstring attr(IMFAttributes* p,REFGUID key){
    LPWSTR val=nullptr; UINT32 n=0;
    if(FAILED(p->GetAllocatedString(key,&val,&n)))return {};
    std::wstring r(val,n);CoTaskMemFree(val);return r;
}
std::vector<Ptr<IMFActivate>> enumerate(){
    Ptr<IMFAttributes> a;
    ok(MFCreateAttributes(a.put(),1),L"采集设备枚举失败");
    ok(a->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID),L"设备类型不可用");
    IMFActivate** arr=nullptr;UINT32 n=0;
    ok(MFEnumDeviceSources(a.get(),&arr,&n),L"找不到采集设备");
    std::vector<Ptr<IMFActivate>> result;
    for(UINT32 i=0;i<n;++i)result.emplace_back(arr[i]);
    CoTaskMemFree(arr);
    auto rank=[](const Ptr<IMFActivate>& a){
        auto n=attr(a.get(),MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME);
        std::transform(n.begin(),n.end(),n.begin(),[](wchar_t c){return wchar_t(std::towlower(c));});
        for(auto tag:{L"hdmi",L"capture",L"采集",L"elgato",L"avermedia",L"magewell"})
            if(n.find(tag)!=n.npos)return 3;
        if(n.find(L"usb video")!=n.npos)return 2;
        if(n.find(L"camera")!=n.npos||n.find(L"webcam")!=n.npos)return 0;
        return 1;
    };
    std::stable_sort(result.begin(),result.end(),[&](const auto& a,const auto& b){return rank(a)>rank(b);});
    return result;
}
struct Source {
    Ptr<IMFActivate> activate;Ptr<IMFMediaSource> source;
    explicit Source(const std::wstring& id){
        auto list=enumerate();
        if(list.empty())throw Failure{MF_E_NOT_FOUND,L"没有可用的视频采集设备"};
        auto it=std::find_if(list.begin(),list.end(),[&](auto& a){return attr(a.get(),MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK)==id;});
        if(!id.empty()&&it==list.end())throw Failure{MF_E_NOT_FOUND,L"所选采集设备已断开"};
        activate=(it==list.end()?list.front():*it);
        ok(activate->ActivateObject(IID_IMFMediaSource,source.ppv()),L"无法打开设备，请检查摄像头权限或关闭其他占用程序");
    }
    ~Source(){if(source)source->Shutdown();if(activate)activate->ShutdownObject();}
};
std::vector<Mode> allModes(IMFSourceReader* r){
    std::vector<Mode> modes;
    for(DWORD i=0;i<2048;++i){
        Ptr<IMFMediaType> mt;
        if(FAILED(r->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,i,mt.put())))break;
        UINT32 w=0,h=0,num=0,den=0;GUID sub{};
        if(FAILED(MFGetAttributeSize(mt.get(),MF_MT_FRAME_SIZE,&w,&h))||!w||!h||w>8192||h>8192)continue;
        MFGetAttributeRatio(mt.get(),MF_MT_FRAME_RATE,&num,&den);mt->GetGUID(MF_MT_SUBTYPE,&sub);
        std::wstring fmt;
        if(sub==MFVideoFormat_RGB32)fmt=L"RGB32";
        else if(sub==MFVideoFormat_RGB24)fmt=L"RGB24";
        else if(sub==MFVideoFormat_ARGB32)fmt=L"ARGB32";
        else for(int b=0;b<4;++b){auto c=(sub.Data1>>(b*8))&255;fmt+=wchar_t(c>=32&&c<127?c:'?');}
        Scan scan=Scan::Unknown;
        switch(MFGetAttributeUINT32(mt.get(),MF_MT_INTERLACE_MODE,MFVideoInterlace_Unknown)){
        case MFVideoInterlace_Progressive: scan=Scan::Progressive;break;
        case MFVideoInterlace_FieldInterleavedUpperFirst:case MFVideoInterlace_FieldInterleavedLowerFirst:
        case MFVideoInterlace_FieldSingleUpper:case MFVideoInterlace_FieldSingleLower:
            scan=Scan::Interlaced;break;
        case MFVideoInterlace_MixedInterlaceOrProgressive:scan=Scan::Mixed;break;
        }
        modes.push_back({int(i),int(w),int(h),den?double(num)/den:0,fmt,scan});
    }
    return modes;
}
struct Async final:IMFSourceReaderCallback{
    std::atomic<ULONG> refs{1};
    std::mutex m;std::condition_variable cv;
    bool ready=false;HRESULT hr=S_OK;DWORD flags=0;LONGLONG ts=0;Ptr<IMFSample> sample;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID ri,void** pp) override{
        if(!pp)return E_POINTER;
        if(ri==IID_IUnknown||ri==__uuidof(IMFSourceReaderCallback)){*pp=this;AddRef();return S_OK;}
        *pp=nullptr;return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return ++refs;}
    ULONG STDMETHODCALLTYPE Release() override{auto n=--refs;if(!n)delete this;return n;}
    HRESULT STDMETHODCALLTYPE OnReadSample(HRESULT h,DWORD,DWORD f,LONGLONG t,IMFSample* s) override{
        std::lock_guard<std::mutex> lk(m);
        if(s)s->AddRef();
        sample=Ptr<IMFSample>(s);hr=h;ts=t;flags=f;ready=true;cv.notify_one();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnFlush(DWORD) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE OnEvent(DWORD,IMFMediaEvent*) override{return S_OK;}
};
struct Geometry { UINT32 w=0,h=0;LONG stride=0;double par=1; };
Geometry geometry(IMFSourceReader* reader){
    Ptr<IMFMediaType> mt;ok(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,mt.put()),L"无法读取采集格式");
    Geometry g;ok(MFGetAttributeSize(mt.get(),MF_MT_FRAME_SIZE,&g.w,&g.h),L"无效视频尺寸");
    if(!g.w||!g.h||g.w>8192||g.h>8192)throw Failure{E_INVALIDARG,L"视频尺寸超出限制"};
    UINT32 px=1,py=1;
    if(SUCCEEDED(MFGetAttributeRatio(mt.get(),MF_MT_PIXEL_ASPECT_RATIO,&px,&py))&&px&&py)
        g.par=std::clamp(double(px)/py,.05,20.);
    UINT32 rawStride=0;
    if(SUCCEEDED(mt->GetUINT32(MF_MT_DEFAULT_STRIDE,&rawStride)))g.stride=LONG(rawStride);
    else ok(MFGetStrideForBitmapInfoHeader(MFVideoFormat_RGB32.Data1,g.w,&g.stride),L"无法读取采集行距");
    return g;
}
FramePtr unpack(IMFSample* sample,Geometry g,LONGLONG ts){
    Ptr<IMFMediaBuffer> buf;
    DWORD count=0; sample->GetBufferCount(&count);
    if(count==1)ok(sample->GetBufferByIndex(0,buf.put()),L"读取帧失败");
    else ok(sample->ConvertToContiguousBuffer(buf.put()),L"合并视频缓冲失败");
    Ptr<IMF2DBuffer> buf2;
    buf->QueryInterface(IID_IMF2DBuffer,buf2.ppv());
    auto f=std::make_shared<Frame>();f->width=int(g.w);f->height=int(g.h);f->timestamp=ts;f->pixelAspect=g.par;
    f->discontinuity=MFGetAttributeUINT32(sample,MFSampleExtension_Discontinuity,FALSE)!=FALSE;
    f->pixels.resize(size_t(g.w)*g.h*4);
    BYTE* top=nullptr; LONG stride=g.stride; bool planar=buf2&&SUCCEEDED(buf2->Lock2D(&top,&stride));
    if(!planar){
        DWORD len=0; ok(buf->Lock(&top,nullptr,&len),L"访问视频帧失败");
        auto pitch=std::llabs(static_cast<long long>(stride));
        if(pitch*(g.h-1)+g.w*4ull>len){buf->Unlock();return {};}
        if(stride<0)top+=pitch*(g.h-1);
    }
    if(std::llabs(static_cast<long long>(stride))>=g.w*4ull){
        for(UINT32 y=0;y<g.h;++y)std::memcpy(f->pixels.data()+size_t(y)*g.w*4,top+ptrdiff_t(y)*stride,g.w*4);
    }else f.reset();
    if(planar)buf2->Unlock2D();else buf->Unlock();
    return f;
}
// Cheap duplicate rejection only in interpolation mode: many consoles carry a
// 30 Hz game in a 60 Hz HDMI stream. Confirm sparse matches by full comparison.
bool same(const FramePtr& a,const FramePtr& b){
    if(!a||!b||a->width!=b->width||a->height!=b->height)return false;
    return detail::sameBgrx(a->pixels.data(),b->pixels.data(),a->pixels.size());
}
}
std::vector<Device> VideoPipeline::devices(){
    std::vector<Device> v;try{for(auto& a:enumerate())v.push_back({attr(a.get(),MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK),attr(a.get(),MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME)});}catch(...){}return v;
}
std::vector<Mode> VideoPipeline::modes(const std::wstring& id){
    try{Source s(id);Ptr<IMFSourceReader> r;ok(MFCreateSourceReaderFromMediaSource(s.source.get(),nullptr,r.put()),L"无法读取模式");return allModes(r.get());}catch(...){return {};}
}
struct VideoPipeline::Impl{
    HWND hwnd;mutable std::mutex m;
    std::thread capture,render;std::atomic<bool> quit{true};
    VideoOptions opts;VideoStats info; FramePtr latest;Clock::time_point arrival;
    uint64_t seq=0,revision=0,fgRevision=0;
    std::function<void(FramePtr)> rawCallback,shot;
    std::vector<Mode> cachedModes;
    std::wstring renderError,enhancementError;
    HANDLE renderEnded=CreateEventW(nullptr,TRUE,TRUE,nullptr);
    HANDLE dirty=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    explicit Impl(HWND h):hwnd(h){
        if(!renderEnded||!dirty){if(renderEnded)CloseHandle(renderEnded);if(dirty)CloseHandle(dirty);throw std::runtime_error("CreateEvent");}
    }
    ~Impl(){CloseHandle(renderEnded);CloseHandle(dirty);}
    void captureLoop(std::wstring id,int index);
    void renderLoop();
};
void VideoPipeline::Impl::captureLoop(std::wstring id,int index){
    HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    try{
        Source dev(id);Ptr<Async> cb(new Async);Ptr<IMFAttributes> attrs;
        ok(MFCreateAttributes(attrs.put(),4),L"媒体属性初始化失败");
        attrs->SetUINT32(MF_LOW_LATENCY,TRUE);
        attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING,TRUE);
        attrs->SetUnknown(MF_SOURCE_READER_ASYNC_CALLBACK,cb.get());
        Ptr<IMFSourceReader> reader;
        ok(MFCreateSourceReaderFromMediaSource(dev.source.get(),attrs.get(),reader.put()),L"无法创建采集读取器");
        auto modes=allModes(reader.get());
        {std::lock_guard<std::mutex> lk(m);cachedModes=modes;}
        if(modes.empty())throw Failure{MF_E_INVALIDMEDIATYPE,L"没有支持的视频格式"};
        auto choice=detail::selectMode(modes,index);
        auto stream=static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
        Ptr<IMFMediaType> native;ok(reader->GetNativeMediaType(stream,choice->index,native.put()),L"无法选择输入模式");
        Ptr<IMFSourceReaderEx> extended;
        if(SUCCEEDED(reader->QueryInterface(__uuidof(IMFSourceReaderEx),extended.ppv()))){
            DWORD sourceFlags=0;
            ok(extended->SetNativeMediaType(stream,native.get(),&sourceFlags),L"设备拒绝原生输入模式");
        }else ok(reader->SetCurrentMediaType(stream,nullptr,native.get()),L"设备拒绝输入模式");
        Ptr<IMFMediaType> rgb;ok(MFCreateMediaType(rgb.put()),L"创建像素格式失败");
        rgb->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video);rgb->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_RGB32);
        // Pin size, rate and PAR while asking for a different pixel format.
        // A subtype-only request permits the reader to renegotiate the mode.
        for(const GUID* key:{&MF_MT_FRAME_SIZE,&MF_MT_FRAME_RATE,&MF_MT_PIXEL_ASPECT_RATIO}){
            UINT64 packed=0;
            if(SUCCEEDED(native->GetUINT64(*key,&packed)))
                ok(rgb->SetUINT64(*key,packed),L"无法传递采集模式参数");
        }
        ok(reader->SetCurrentMediaType(stream,nullptr,rgb.get()),L"不支持转换为 BGRA，请尝试其他输入模式");
        Ptr<IMFMediaType> actual;
        ok(reader->GetCurrentMediaType(stream,actual.put()),L"无法确认 RGB32 输出模式");
        for(const GUID* key:{&MF_MT_FRAME_SIZE,&MF_MT_FRAME_RATE,&MF_MT_PIXEL_ASPECT_RATIO}){
            UINT64 wanted=0,got=0;
            if(FAILED(rgb->GetUINT64(*key,&wanted)))continue;
            if(FAILED(actual->GetUINT64(*key,&got))){
                if(*key==MF_MT_PIXEL_ASPECT_RATIO && UINT32(wanted>>32)==UINT32(wanted))continue;
                throw Failure{MF_E_INVALIDMEDIATYPE,L"设备未返回所需采集参数"};
            }
            if(wanted==got)continue;
            if(*key!=MF_MT_FRAME_SIZE && (wanted>>32)*UINT32(got)==(got>>32)*UINT32(wanted))continue;
            throw Failure{MF_E_INVALIDMEDIATYPE,L"返回的视频尺寸、帧率或像素比例与所选模式不符"};
        }
        Geometry g=geometry(reader.get());
        {std::lock_guard<std::mutex> lk(m);info.deviceId=attr(dev.activate.get(),MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK);info.deviceName=attr(dev.activate.get(),MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME); info.sourceFps=choice->fps;info.inputScan=choice->scan;info.inputFormat=choice->format;info.status=L"等待 HDMI 信号";}
        Clock::time_point measured=Clock::now();int frames=0;bool pending=false;
        while(!quit){
            if(!pending){ok(reader->ReadSample(stream,0,nullptr,nullptr,nullptr,nullptr),L"读取采集信号失败");pending=true;}
            Ptr<IMFSample> s; HRESULT hr; DWORD flags;LONGLONG ts;
            {std::unique_lock<std::mutex> lk(cb->m);
             if(!cb->cv.wait_for(lk,std::chrono::milliseconds(30),[&]{return cb->ready;}))continue;
             s=std::move(cb->sample);hr=cb->hr;flags=cb->flags;ts=cb->ts;cb->ready=false;pending=false;}
            ok(hr,L"设备已断开或信号中断");
            if(flags&(MF_SOURCE_READERF_ERROR|MF_SOURCE_READERF_ENDOFSTREAM))throw Failure{MF_E_END_OF_STREAM,L"视频流已结束，请重新连接"};
            if(flags&MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)g=geometry(reader.get());
            if(!s)continue;
            auto now=Clock::now();auto f=unpack(s.get(),g,ts);if(!f)continue;
            std::function<void(FramePtr)> raw;
            {std::lock_guard<std::mutex> lk(m);latest=f;arrival=now;++seq;raw=rawCallback;
             info.width=f->width;info.height=f->height;info.live=true;
             if(info.status==L"等待 HDMI 信号")info.status=L"已连接";
             ++frames;double dt=Ms(now-measured).count();if(dt>=1000){info.sourceFps=frames*1000./dt;measured=now;frames=0;}}
            SetEvent(dirty);if(raw)raw(std::move(f));
        }
        reader->Flush(stream);
    }catch(Failure f){std::lock_guard<std::mutex> lk(m);info.status=message(f);info.live=false;latest.reset();++seq;}
    catch(...){std::lock_guard<std::mutex> lk(m);info.status=L"采集线程异常";info.live=false;latest.reset();++seq;}
    SetEvent(dirty);if(SUCCEEDED(co))CoUninitialize();
}
namespace {
struct RenderTimer{
    HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,2 /* HIGH_RESOLUTION */,TIMER_ALL_ACCESS);
    RenderTimer(){if(!timer)timer=CreateWaitableTimerW(nullptr,FALSE,nullptr);}
    ~RenderTimer(){if(timer)CloseHandle(timer);}
    void wait(HANDLE dirty,Clock::time_point due){
        auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(due-Clock::now()).count();
        if(ns<=0)return;
        LARGE_INTEGER when{};when.QuadPart=-std::max<long long>(1,ns/100);
        if(timer && SetWaitableTimer(timer,&when,0,nullptr,nullptr,FALSE)){
            HANDLE hs[]={dirty,timer};WaitForMultipleObjects(2,hs,FALSE,INFINITE);
        }else WaitForSingleObject(dirty,static_cast<DWORD>((ns+999999)/1000000));
    }
};
// Refresh of the monitor currently showing the video. A two-buffer flip
// chain cannot show more frames than this, and Present then waits for
// vblank: synthesizing above it only adds discarded frames and false load.
int refreshHz(HWND hwnd){
    MONITORINFOEXW mi{};mi.cbSize=sizeof(mi);
    if(!GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&mi))return 0;
    DEVMODEW dm{};dm.dmSize=sizeof(dm);
    if(!EnumDisplaySettingsW(mi.szDevice,ENUM_CURRENT_SETTINGS,&dm))return 0;
    return dm.dmDisplayFrequency>1?int(dm.dmDisplayFrequency):0; // 0/1 = hardware default
}
bool sceneChange(const Frame& a,const Frame& b){
    if(a.width!=b.width||a.height!=b.height)return true;
    return detail::sceneCutBgrx(a.pixels.data(),b.pixels.data(),a.width,a.height);
}
}
void VideoPipeline::Impl::renderLoop(){
    std::function<void(FramePtr)> take;
    try {
        detail::Gpu gpu(hwnd);RenderTimer timer;FramePtr previous;
        uint64_t seen=0,rev=~uint64_t(0),fgRev=0;
        detail::AutoCrop borders;
        detail::RifeWorker<detail::RifeBackend,FramePtr> rife;
        FramePtr pairA,inferred;
        bool requestedRife=false,rifeEnabled=false,rifeReady=false,submittedPair=false,shownPair=false;
        std::string rifeError,failedRifePresent;
        int missedPairs=0;
        double requestedPhase=0,inferredPhase=0;
        Clock::time_point warmUntil{};
        bool active=false,generatedRecently=false,failedAA=false;int lastTarget=0,failedSr=0,failedFlow=0;
        detail::FlowClock flowClock;detail::FlowBudget budget;detail::RifePhaseLag rifeLag;
        detail::GeneratedPhases generatedPhases;int generated=0;
        auto wallMs=[](Clock::time_point t){return Ms(t.time_since_epoch()).count();};
        int requestedTarget=0;bool overloaded=false;
        // RIFE missed its deadlines (or could not load): FlowFuse continues,
        // visibly labelled, until the user retries or changes FG settings.
        bool rifeFallback=false;
        int displayHz=0,noHeadroom=0;Clock::time_point nextRefreshQuery{};HMONITOR shownOn=nullptr;
        uint64_t inferredSerial=0;double uploadMs=0;
        FramePtr pending;Clock::time_point pendingStamp{},lastGenerated{};
        auto lastUnique=Clock::now(),deadline=lastUnique,measure=lastUnique;
        double duration=0,directMs=0,extraMs=0;bool directMeasured=false;int presented=0; RECT lastRect{};
        while(!quit){
            FramePtr f;VideoOptions o;Clock::time_point stamp;bool changed,newFrame,fgChanged;
            {
                // Do not poll/present in a tight loop on a still source. A timed
                // wake also catches resize while the source is paused.
                auto due=Clock::now()+std::chrono::milliseconds(120);
                if(active)due=std::min(due,deadline);
                timer.wait(dirty,due);
                std::lock_guard<std::mutex> lk(m);
                if(quit)break;
                f=latest;stamp=arrival;o=opts;newFrame=seq!=seen;changed=rev!=revision;
                fgChanged=fgRev!=fgRevision;fgRev=fgRevision;
                seen=seq;rev=revision;take=std::move(shot);
            }
            if(!f){
                if(take){take({});take={};}
                previous={};pending={};pairA={};inferred={};active=false;
                if(rifeEnabled){rife.enable(false);rifeEnabled=false;rifeReady=false;}
                flowClock.reset();rifeLag.reset();gpu.clearHistory();continue;
            }
            auto now=Clock::now();RECT r{};GetClientRect(hwnd,&r);
            bool resized=r.right!=lastRect.right||r.bottom!=lastRect.bottom;lastRect=r;
            // EnumDisplaySettings can take milliseconds on some drivers: only
            // re-read on a monitor change, otherwise every 10 s (mode change).
            {
                HMONITOR monitor=MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST);
                if(monitor!=shownOn||now>=nextRefreshQuery){
                    shownOn=monitor;displayHz=refreshHz(hwnd);nextRefreshQuery=now+std::chrono::seconds(10);
                }
            }
            // Requested (uncapped) rate: overload/failure state is keyed on
            // what the user asked for, not on the current monitor's cap.
            const int requestedFps=o.targetFps;
            if(!o.edgeAA)failedAA=false;
            if(failedAA)o.edgeAA=false;
            if(o.sr!=failedSr)failedSr=0;
            if(o.targetFps!=failedFlow)failedFlow=0;
            if(failedSr)o.sr=0;
            // Switching between RIFE and FlowFuse is a discontinuity even if
            // the requested refresh rate stays unchanged.
            bool modeChanged=requestedRife!=o.rife;
            if(modeChanged||fgChanged){
                failedFlow=0;failedRifePresent.clear();lastTarget=-1;rifeFallback=false;missedPairs=0;
                // A missing model or failed inference is sticky. Restart on an
                // explicit FG setting change, including a rapid off/on pair
                // coalesced into one render wake. Never retry on every frame.
                if(rifeEnabled&&!rifeError.empty()){rife.enable(false);rifeEnabled=false;}
            }
            if(failedFlow)o.targetFps=0;
            requestedRife=o.rife;
            if(fgChanged || modeChanged || o.targetFps!=requestedTarget){
                requestedTarget=o.targetFps;budget={};overloaded=false;
            }
            // A two-buffer flip chain cannot show more than the panel refresh.
            if(o.targetFps && displayHz>=48)o.targetFps=std::min(o.targetFps,displayHz);
            const int effectiveTarget=o.targetFps;
            if(rifeFallback)o.rife=false;
            bool useWorker=o.rife && o.targetFps && !overloaded;
            if(useWorker!=rifeEnabled){rife.enable(useWorker);rifeEnabled=useWorker;}
            // Passthrough does not create or poll an inference thread.
            auto session=useWorker?rife.state():decltype(rife)::State{};
            if(rifeReady!=session.ready){
                rifeReady=session.ready;missedPairs=0;warmUntil=now+std::chrono::seconds(3);
            }
            if(!failedRifePresent.empty())session.error=failedRifePresent;
            // Keep the reason visible while FlowFuse stands in for RIFE.
            if(!rifeFallback && session.error!=rifeError){
                rifeError=std::move(session.error);
                int len=MultiByteToWideChar(CP_UTF8,0,rifeError.data(),int(rifeError.size()),nullptr,0);
                std::wstring message(std::max(0,len),L'\0');
                if(len>0)MultiByteToWideChar(CP_UTF8,0,rifeError.data(),int(rifeError.size()),message.data(),len);
                std::lock_guard<std::mutex> lk(m);info.rifeError=std::move(message);
            }
            if(useWorker && !rifeError.empty() && failedRifePresent.empty()){
                // Missing or failed local RIFE runtime: interpolation keeps
                // working with FlowFuse, and the UI states why.
                rifeFallback=true;o.rife=false;lastTarget=-1;
                rife.enable(false);rifeEnabled=false;rifeReady=false;
            }
            if(overloaded || (o.rife && !rifeReady))o.targetFps=0;
            if(o.targetFps!=lastTarget){
                rifeLag.reset();
                gpu.clearHistory();previous.reset();pending.reset();flowClock.reset();active=false;generatedRecently=false;lastTarget=o.targetFps;
                rife.newPair();pairA={};inferred={};submittedPair=shownPair=false;missedPairs=0;
                newFrame=true; // Show the latest real frame immediately on disable.
            }
            bool updated=newFrame;
            if(o.targetFps){
                // Only one pending unique frame (never a growing playback
                // FIFO). Keep the timestamp of its FIRST copy in a 30-in-60
                // transport. Do not evict the current GPU pair on early
                // callback wakes: phase is evaluated on output ticks.
                if(newFrame && (f->discontinuity || !same(f,pending?pending:previous))){
                    pending=f;pendingStamp=stamp;
                }
                updated=pending && (!active || flowClock.mayAdvance(wallMs(now)));
                if(updated){f=std::move(pending);stamp=pendingStamp;}
                else {if(!previous)continue;f=previous;stamp=lastUnique;}
            }
            if(!o.targetFps)noHeadroom=0;
            uploadMs=0;
            if(updated){
                generatedPhases.newPair();
                double media=f->timestamp/10000.;
                double prevMedia=previous?previous->timestamp/10000.:media;
                double dt=media-prevMedia;
                bool valid=previous && !f->discontinuity &&
                           detail::usableFlowPair(dt,Ms(stamp-lastUnique).count(),o.targetFps,flowClock.period()) &&
                           previous->pixelAspect==f->pixelAspect && !sceneChange(*previous,*f);
                // Unique real frames already arrive at (or above) the output
                // rate: there is no gap to fill. Report it, never "overload".
                if(o.targetFps && previous && !f->discontinuity && dt>0 && dt<=1000./o.targetFps*1.13)
                    noHeadroom=std::min(noHeadroom+1,8);
                else if(valid)noHeadroom=0;
                if(o.rife && o.targetFps){
                    // Only count actual opportunities, not scene cuts, repeated
                    // pictures, minimized views, or initial driver/model warm-up.
                    if(submittedPair && valid && now>warmUntil && r.right>0 && r.bottom>0)
                        missedPairs=shownPair?0:missedPairs+1;
                    else missedPairs=0;
                    // Inference cannot finish inside a real-frame period. Hand
                    // over to FlowFuse (reported) rather than stop interpolating.
                    if(missedPairs>=5){rifeFallback=true;missedPairs=0;active=false;lastTarget=-1;SetEvent(dirty);}
                    rife.newPair();inferred={};pairA=valid?previous:FramePtr{};
                    requestedPhase=inferredPhase=0;submittedPair=shownPair=false;
                }
                const bool halt=overloaded||(o.rife&&rifeFallback);
                if(!valid || halt){active=false;flowClock.reset();rifeLag.reset();gpu.clearHistory();}
                const auto uploadStart=Clock::now();
                gpu.upload(*f);
                uploadMs=Ms(Clock::now()-uploadStart).count();
                if(valid&&!halt&&gpu.pair()){
                    if(!active)deadline=now;
                    flowClock.pair(prevMedia,media,wallMs(stamp));
                    active=true;duration=dt;
                }
                previous=f;lastUnique=stamp;
            }
            borders.configure(o.autoCrop&&!o.original,f->width,f->height);
            if(updated && o.autoCrop && !o.original)
                borders.observe(f->pixels.data(),std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());
            bool tick=active&&now>=deadline;
            auto queuePhase=[&](Clock::time_point due){
                double phase=flowClock.preview(wallMs(due));
                if(pairA && phase>std::max(.001,requestedPhase+.0001) && phase<.999){
                    rife.request(pairA,previous,phase);requestedPhase=phase;submittedPair=true;
                }
            };
            // A real pair can be admitted between output ticks. Start its
            // earliest useful intermediate as soon as both endpoints exist.
            if(active && o.rife && updated && !tick)queuePhase(deadline);
            if(!(take||changed||resized||tick||(!active&&updated)))continue;
            auto crop=borders.value();
            crop.l+=o.left;crop.t+=o.top;crop.r+=o.right;crop.b+=o.bottom;
            crop=detail::clampCrop(o.original?detail::Crop{}:crop,f->width,f->height);
            double t=active?flowClock.phase(wallMs(now)):1.;
            double displayed=t;
            const Frame* overrideFrame=nullptr;
            if(active && o.rife && t<.999){
                double fraction=0;
                if(auto ready=rife.latest(t,fraction)){
                    if(ready!=inferred){inferred=std::move(ready);++inferredSerial;}
                    inferredPhase=fraction;
                }
                // Hold A or the last earlier generated picture. Never rewind
                // or hold a result past the end of its real pair.
                displayed=inferred?inferredPhase:0.;overrideFrame=inferred.get();
            }
            FramePtr image;
            detail::Gpu::PresentInfo presentInfo{};
            auto submitted=Clock::now();
            try { presentInfo=gpu.present(o,crop,displayed,take?&image:nullptr,overrideFrame,overrideFrame?inferredSerial:0); }
            catch(const std::exception& e) {
                if(!o.sr&&!o.targetFps&&!o.edgeAA)throw;
                // Preserve a working direct path if optional resources fail
                // (e.g. a vendor shader/compiler error or allocation failure).
                if(o.rife && o.targetFps)failedRifePresent=std::string("D3D11: ")+e.what();
                failedAA=o.edgeAA;failedSr=o.sr;failedFlow=o.targetFps?requestedFps:0;o.sr=0;o.targetFps=0;o.edgeAA=false;
                active=false;generatedRecently=false;t=displayed=1;overrideFrame=nullptr;
                presentInfo=gpu.present(o,crop,t,take?&image:nullptr);
                std::string why=e.what();std::lock_guard<std::mutex> lk(m);
                enhancementError=L"增强失败，已切回直通："+std::wstring(why.begin(),why.end());
            }
            auto after=Clock::now();
            const bool shown=presentInfo.viewWidth>0&&presentInfo.viewHeight>0;
            if(shown)++presented;
            if(shown && active && generatedPhases.submit(displayed)){
                ++generated;generatedRecently=true;lastGenerated=after;if(overrideFrame)shownPair=true;
            }
            if(!active||Ms(after-lastGenerated).count()>200)generatedRecently=false;
            if(shown&&!take&&!changed&&!resized) {
                double elapsed=std::min(100.,Ms(after-submitted).count());
                // Base audio compensation on what was actually rendered, not
                // merely on the requested SR flag. A native 1:1/downsized
                // view intentionally bypasses EdgeNet; reporting its request
                // as enhancement would delay audio when no extra work ran.
                if(!presentInfo.srActive&&!presentInfo.edgeAAActive&&!active) {
                    directMs=directMeasured?.95*directMs+.05*elapsed:elapsed;
                    directMeasured=true;extraMs=0;
                } else extraMs=.9*extraMs+.1*std::max(0.,elapsed-directMs);
            }
            if(active && tick){
                auto step=std::chrono::duration_cast<Clock::duration>(Ms(1000./o.targetFps));
                // Never submit a burst of stale synthetic frames after a stall.
                deadline+=step;
                if(deadline<=after)deadline+=step*((after-deadline)/step+1);
                if(o.rife)queuePhase(deadline);
            }
            // FlowFuse budget: judge the synthesis cost itself. GPU timestamps
            // when available; otherwise CPU submit time without Present. The
            // old wall-clock measure included vblank waits, so a 60 fps
            // source on a 60 Hz panel always looked "overloaded".
            double gpuMs=0;
            const bool gpuSample=gpu.takeFlowGpuMs(gpuMs);
            bool slow=false;
            if(active && !o.rife && !take && !resized){
                if(gpu.gpuTiming()){if(gpuSample)slow=budget.slow(gpuMs,flowClock.period());}
                else if(t>.001 && t<.999)slow=budget.slow(uploadMs+presentInfo.submitMs,flowClock.period());
            }
            if(slow){
                overloaded=true;active=false;SetEvent(dirty); // immediate latest real frame next loop
            }
            if(t>=1 && active && Ms(after-lastUnique).count()>duration*1.5)
                active=false;
            if(!active)flowClock.reset();
            if(!active || !o.rife || !shown)rifeLag.reset();
            else if(tick)rifeLag.observe(wallMs(after),t,displayed,duration);
            {
                std::lock_guard<std::mutex> lk(m);
                if(!failedAA&&!failedSr&&!failedFlow)enhancementError.clear();
                info.srActive=presentInfo.srActive;info.runningSr=presentInfo.srActive?o.sr:0;info.flowActive=active&&generatedRecently;info.holdMs=active?flowClock.period()+rifeLag.value():0;info.flowOverloaded=overloaded;
                info.rifeActive=o.rife&&info.flowActive;
                info.rifeFallback=rifeFallback;info.displayHz=displayHz;info.targetFps=effectiveTarget;
                info.flowNoHeadroom=effectiveTarget>0&&!active&&noHeadroom>=3;
                info.cropWidth=f->width-crop.l-crop.r;info.cropHeight=f->height-crop.t-crop.b;
                info.viewWidth=int(std::lround(presentInfo.viewWidth));info.viewHeight=int(std::lround(presentInfo.viewHeight));
                info.native1to1=presentInfo.native1to1;info.edgeAAActive=presentInfo.edgeAAActive;
                info.displayAspect=f->pixelAspect*info.cropWidth/info.cropHeight;
                info.frameAgeMs=Ms(after-(o.targetFps?lastUnique:stamp)).count()+
                                (active?(1.-displayed)*duration:0.);
                info.enhancementMs=(presentInfo.srActive||presentInfo.edgeAAActive||active)?extraMs:0;
                double elapsed=Ms(after-measure).count();
                if(!o.targetFps){generated=0;info.generatedFps=0;}
                if(elapsed>=1000){
                    info.presentFps=presented*1000./elapsed;info.generatedFps=generated*1000./elapsed;
                    measure=after;presented=generated=0;
                }
            }
            if(take){auto cb=std::move(take);cb(std::move(image));}
        }
    } catch(const std::exception& e) {
        std::string s=e.what();std::lock_guard<std::mutex> lk(m);
        renderError=L"图形链路失败："+std::wstring(s.begin(),s.end());
        info.srActive=info.flowActive=info.rifeActive=info.rifeFallback=false;info.holdMs=info.presentFps=info.generatedFps=0;
    } catch(...) {
        std::lock_guard<std::mutex> lk(m);renderError=L"图形设备不可用";
        info.srActive=info.flowActive=info.rifeActive=false;info.holdMs=info.presentFps=info.generatedFps=0;
    }
    if(take)take({});
    {
        std::lock_guard<std::mutex> lk(m);
        take=std::move(shot);
    }
    if(take)take({});
    SetEvent(renderEnded);
}
VideoPipeline::VideoPipeline(HWND h):p(std::make_unique<Impl>(h)){}
VideoPipeline::~VideoPipeline(){stop();}
void VideoPipeline::start(const std::wstring& id,int modeIndex){
    stop();
    {std::lock_guard<std::mutex> lk(p->m);p->quit=false;p->info={};p->renderError.clear();p->enhancementError.clear();p->info.status=L"正在连接采集设备";p->seq=0;}
    ResetEvent(p->renderEnded);
    p->render=std::thread(&Impl::renderLoop,p.get());
    p->capture=std::thread(&Impl::captureLoop,p.get(),id,modeIndex);
}
void VideoPipeline::stop(){
    p->quit=true;SetEvent(p->dirty);
    if(p->capture.joinable())p->capture.join();
    if(p->render.joinable()){
        // DXGI may synchronously message its HWND owner during Present/resize.
        // Dispatch sent messages while joining, without draining input commands.
        while(MsgWaitForMultipleObjects(1,&p->renderEnded,FALSE,INFINITE,QS_SENDMESSAGE)==WAIT_OBJECT_0+1){
            MSG msg{};PeekMessageW(&msg,nullptr,0,0,PM_NOREMOVE);
        }
        p->render.join();
    }
    std::function<void(FramePtr)> cb;
    {std::lock_guard<std::mutex> lk(p->m);p->latest.reset();p->info={};p->cachedModes.clear();cb=std::move(p->shot);}
    if(cb)cb({});
}
void VideoPipeline::options(const VideoOptions& o){
    {std::lock_guard<std::mutex> lk(p->m);
     const int target=o.targetFps?std::clamp(o.targetFps,30,240):0;
     if(target!=p->opts.targetFps || o.rife!=p->opts.rife)++p->fgRevision;
     p->opts=o;p->opts.targetFps=target;
     p->opts.sr=capui::sr::backend(true,o.sr);p->opts.gamma=std::clamp(o.gamma,.5f,2.f);
     ++p->revision;}
    SetEvent(p->dirty);
}
void VideoPipeline::retryFrameGeneration(){
    {std::lock_guard<std::mutex> lk(p->m);++p->fgRevision;++p->revision;}
    SetEvent(p->dirty);
}
VideoStats VideoPipeline::stats() const{
    std::lock_guard<std::mutex> lk(p->m);
    auto s=p->info;
    if(s.live&&!p->enhancementError.empty())s.status=p->enhancementError;
    if(!p->renderError.empty()){s.live=false;s.status=p->renderError;}
    else if(s.live&&Ms(Clock::now()-p->arrival).count()>1500){
        s.live=false;s.srActive=s.flowActive=s.rifeActive=false;s.presentFps=s.generatedFps=s.sourceFps=s.holdMs=0;s.status=L"采集卡已连接，等待新的视频帧";
    }
    return s;
}
void VideoPipeline::onRaw(std::function<void(FramePtr)> cb){std::lock_guard<std::mutex> lk(p->m);p->rawCallback=std::move(cb);}
void VideoPipeline::snapshot(std::function<void(FramePtr)> cb){
    std::function<void(FramePtr)> rejected;
    {std::lock_guard<std::mutex> lk(p->m);if(!p->info.live||p->shot||p->quit||!p->renderError.empty())rejected=std::move(cb);else p->shot=std::move(cb);}
    if(rejected)rejected({});
    SetEvent(p->dirty);
}
FramePtr VideoPipeline::latestRaw() const{std::lock_guard<std::mutex> lk(p->m);return p->latest;}
std::vector<Mode> VideoPipeline::availableModes() const{std::lock_guard<std::mutex> lk(p->m);return p->cachedModes;}
}
