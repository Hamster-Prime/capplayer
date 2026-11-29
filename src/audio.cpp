#include "audio.h"
#include "audio_dsp.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <avrt.h>
#include <setupapi.h>
#include <devpkey.h>
#include <mutex>
#include <thread>
#include <cwchar>

namespace capplayer {
namespace {
using Microsoft::WRL::ComPtr;
using dsp::Stereo;
struct Failure { std::wstring message; };
void check(HRESULT hr, const wchar_t* action) {
    if(SUCCEEDED(hr)) return;
    wchar_t code[32]{};
    std::swprintf(code,32,L"（0x%08lX）",static_cast<unsigned long>(hr));
    throw Failure{std::wstring(action)+code};
}
struct Apartment {
    HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    Apartment() { if(hr!=RPC_E_CHANGED_MODE) check(hr,L"初始化 COM 失败"); }
    ~Apartment() { if(SUCCEEDED(hr)) CoUninitialize(); }
};
struct Event {
    HANDLE h;
    explicit Event(bool manual=false) : h(CreateEventW(nullptr,manual,FALSE,nullptr)) {
        if(!h) throw Failure{L"无法创建音频事件"};
    }
    ~Event(){CloseHandle(h);}
};
struct Priority {
    DWORD index=0;
    HANDLE task=AvSetMmThreadCharacteristicsW(L"Audio",&index);
    ~Priority() {if(task) AvRevertMmThreadCharacteristics(task);}
};
ComPtr<IMMDeviceEnumerator> enumerator() {
    ComPtr<IMMDeviceEnumerator> en;
    check(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,
          IID_PPV_ARGS(en.GetAddressOf())),L"枚举音频端点失败");return en;
}
std::vector<AudioEndpoint> devices(EDataFlow flow) {
    // Use literal PROPERTYKEYs: some MinGW SDKs omit the corresponding
    // uuid.lib data symbols even when the headers declare them.
    constexpr PROPERTYKEY friendly={{0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0xa8,0x50,0xe0}},14};
    constexpr PROPERTYKEY container={{0x8c7ed206,0x3f8a,0x4827,{0xb3,0xab,0xae,0x9e,0x1f,0xae,0xfc,0x6c}},2};
    std::vector<AudioEndpoint> list;
    try {
        Apartment apartment;auto en=enumerator();ComPtr<IMMDeviceCollection> col;
        check(en->EnumAudioEndpoints(flow,DEVICE_STATE_ACTIVE,&col),L"列举端点失败");
        UINT count=0;col->GetCount(&count);
        for(UINT i=0;i<count;++i) {
            ComPtr<IMMDevice> d;ComPtr<IPropertyStore> props;
            if(FAILED(col->Item(i,&d)))continue;
            LPWSTR id=nullptr;if(FAILED(d->GetId(&id)))continue;
            AudioEndpoint item{id,id,{}};CoTaskMemFree(id);
            if(SUCCEEDED(d->OpenPropertyStore(STGM_READ,&props))) {
                auto read=[&](const PROPERTYKEY& k,std::wstring& out){
                    PROPVARIANT p{};
                    if(SUCCEEDED(props->GetValue(k,&p))){
                        if(p.vt==VT_LPWSTR && p.pwszVal)out=p.pwszVal;
                        if(p.vt==VT_CLSID && p.puuid){wchar_t b[40]{};StringFromGUID2(*p.puuid,b,40);out=b;}
                    }
                    PropVariantClear(&p);
                };
                read(friendly,item.name); read(container,item.containerId);
            }
            list.push_back(std::move(item));
        }
    } catch(const Failure&) {}
    return list;
}
ComPtr<IAudioClient> client(IMMDevice* endpoint) {
    ComPtr<IAudioClient> c;
    check(endpoint->Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,
          reinterpret_cast<void**>(c.GetAddressOf())),L"激活音频端点失败");return c;
}
// Copy variable-length format data before releasing GetMixFormat's allocation.
using FormatBlob=std::vector<BYTE>;
FormatBlob mixFormat(IAudioClient* c) {
    WAVEFORMATEX* f=nullptr;check(c->GetMixFormat(&f),L"读取端点格式失败");
    std::unique_ptr<WAVEFORMATEX,decltype(&CoTaskMemFree)> mem(f,CoTaskMemFree);
    auto* b=reinterpret_cast<BYTE*>(f);return {b,b+sizeof(WAVEFORMATEX)+f->cbSize};
}
WAVEFORMATEX* wfx(FormatBlob& b){return reinterpret_cast<WAVEFORMATEX*>(b.data());}
struct Format {
    unsigned rate,n;
    uint32_t mask=0;
    dsp::Encoding enc;
    explicit Format(const WAVEFORMATEX* f):rate(f->nSamplesPerSec),n(f->nChannels) {
        unsigned tag=f->wFormatTag, bits=f->wBitsPerSample, valid=bits;
        if(tag==WAVE_FORMAT_EXTENSIBLE && f->cbSize>=22){
            const auto* e=reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f);
            static constexpr GUID pcm={1,0,0x10,{0x80,0,0,0xaa,0,0x38,0x9b,0x71}};
            static constexpr GUID fp={3,0,0x10,{0x80,0,0,0xaa,0,0x38,0x9b,0x71}};
            if(IsEqualGUID(e->SubFormat,pcm))tag=WAVE_FORMAT_PCM;
            if(IsEqualGUID(e->SubFormat,fp))tag=WAVE_FORMAT_IEEE_FLOAT;
            valid=e->Samples.wValidBitsPerSample ? e->Samples.wValidBitsPerSample : bits;
            mask=e->dwChannelMask;
        }
        if(!n||n>32||rate<8000||rate>384000||!valid||valid>bits||
           (bits!=8&&bits!=16&&bits!=24&&bits!=32)||f->nBlockAlign!=n*(bits/8)||
           !(tag==WAVE_FORMAT_PCM||(tag==WAVE_FORMAT_IEEE_FLOAT&&bits==32)))
            throw Failure{L"不支持端点格式；请在 Windows 中选择 PCM 或 32 位浮点"};
        enc={bits/8,valid,tag==WAVE_FORMAT_IEEE_FLOAT};
    }
    void read(const BYTE* p,unsigned frames,const dsp::Matrix& matrix,Stereo* dst) const {
        if(!p){std::fill_n(dst,frames,Stereo{});return;}
        float f[32];
        for(unsigned j=0;j<frames;++j){
            for(unsigned k=0;k<n;++k,p+=enc.bytes)f[k]=enc.get(p);
            dst[j]=matrix.downmix(f);
        }
    }
    void write(BYTE* p,const Stereo* src,unsigned frames) const {
        // Windows endpoint channel order uses ascending mask bits. Put the
        // stereo mix on its front pair only; do not duplicate it into LFE.
        for(unsigned i=0;i<frames;++i){
            uint32_t rem=mask;
            for(unsigned k=0;k<n;++k,p+=enc.bytes){
                uint32_t speaker=mask?(rem&(~rem+1)):(k<2?(1u<<k):0u);
                rem&=(rem-1);
                float v=n==1?(src[i].l+src[i].r)*.5f:
                         speaker==1?src[i].l:speaker==2?src[i].r:0.f;
                enc.put(p,v);
            }
        }
    }
};

struct Stream {
    Event event;
    ComPtr<IAudioClient> c;
    FormatBlob blob;
    UINT32 size=0;
    REFERENCE_TIME period=100000;
    bool started=false;
    void finishInit(){
        check(c->GetBufferSize(&size),L"读取端点缓冲大小失败");
        check(c->SetEventHandle(event.h),L"设置端点事件失败");
    }
    void shared(IMMDevice* device){
        c=client(device);blob=mixFormat(c.Get());(void)Format(wfx(blob));
        c->GetDevicePeriod(&period,nullptr);
        check(c->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                            0,0,wfx(blob),nullptr),L"打开共享音频端点失败");finishInit();
    }
    bool exclusive(IMMDevice* device,unsigned sourceRate){
        auto probe=client(device);auto mix=mixFormat(probe.Get());
        std::vector<FormatBlob> candidates{mix};
        for(auto hz:{sourceRate,unsigned(wfx(mix)->nSamplesPerSec),48000u,44100u})
            for(auto bits:{16u,24u,32u}){
                WAVEFORMATEX f{};f.wFormatTag=WAVE_FORMAT_PCM;f.nChannels=2;
                f.nSamplesPerSec=hz;f.wBitsPerSample=WORD(bits);f.nBlockAlign=WORD(bits/4);
                f.nAvgBytesPerSec=hz*f.nBlockAlign;
                const BYTE* p=reinterpret_cast<const BYTE*>(&f);
                FormatBlob b{p,p+sizeof(f)};
                if(std::find(candidates.begin(),candidates.end(),b)==candidates.end())
                    candidates.push_back(std::move(b));
            }
        REFERENCE_TIME minimum=0;
        check(probe->GetDevicePeriod(nullptr,&minimum),L"读取独占周期失败");
        // Approximately 5 ms, but never below the driver's minimum.
        for(auto& candidate:candidates){
            auto* f=wfx(candidate);
            if(probe->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE,f,nullptr)!=S_OK)continue;
            try{ (void)Format(f); }catch(const Failure&){continue;}
            period=std::max<REFERENCE_TIME>(minimum,50000);
            for(int attempt=0;attempt<2;++attempt){
                c=client(device);
                HRESULT hr=c->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE,AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                          period,period,f,nullptr);
                if(SUCCEEDED(hr)){blob=std::move(candidate);finishInit();return true;}
                if(hr==AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED && SUCCEEDED(c->GetBufferSize(&size))){
                    period=std::llround(1.e7*size/f->nSamplesPerSec);
                    c.Reset();continue;
                }
                c.Reset();
                if(hr==AUDCLNT_E_DEVICE_IN_USE||hr==AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED)return false;
                break;
            }
        }
        return false;
    }
    void start(){check(c->Start(),L"启动音频流失败");started=true;}
    ~Stream(){if(started)c->Stop();}
};
int64_t now100ns(){
    LARGE_INTEGER t,f;QueryPerformanceCounter(&t);QueryPerformanceFrequency(&f);
    return t.QuadPart/f.QuadPart*10000000LL+
           t.QuadPart%f.QuadPart*10000000LL/f.QuadPart;
}
}

struct AudioEngine::Impl {
    mutable std::mutex mutex;
    AudioSettings settings;
    AudioStatus stat;
    Event stopEvent{true};
    std::thread worker;
    AudioSettings controls(){std::lock_guard<std::mutex> l(mutex);return settings;}
    void run(const AudioRoute& route,const RawAudioCallback& cb){
        Apartment apartment;auto en=enumerator();ComPtr<IMMDevice> in,out;
        if(route.inputId.empty())throw Failure{L"未匹配采集卡音频端点"};
        check(en->GetDevice(route.inputId.c_str(),&in),L"找不到采集卡音频端点");
        Stream cs;cs.shared(in.Get());Format cf(wfx(cs.blob));dsp::Matrix matrix(cf.n,cf.mask);
        ComPtr<IAudioCaptureClient> capture;
        check(cs.c->GetService(IID_PPV_ARGS(capture.GetAddressOf())),L"获取采集服务失败");
        bool exclusive=false;std::wstring mode;std::unique_ptr<Stream> rs;
        std::unique_ptr<Format> rf;ComPtr<IAudioRenderClient> render;
        try {
            check(route.outputId.empty()?en->GetDefaultAudioEndpoint(eRender,eConsole,&out)
                                        :en->GetDevice(route.outputId.c_str(),&out),L"找不到输出端点");
            rs=std::make_unique<Stream>();
            exclusive=route.exclusive && rs->exclusive(out.Get(),cf.rate);
            if(!exclusive)rs->shared(out.Get());
            rf=std::make_unique<Format>(wfx(rs->blob));
            check(rs->c->GetService(IID_PPV_ARGS(render.GetAddressOf())),L"获取播放服务失败");
            BYTE* prime=nullptr;check(render->GetBuffer(rs->size,&prime),L"初始化播放缓冲失败");
            check(render->ReleaseBuffer(rs->size,AUDCLNT_BUFFERFLAGS_SILENT),L"提交初始静音失败");
            rs->start();
            mode=exclusive?L"WASAPI 独占":route.exclusive?L"独占不可用，使用 WASAPI 共享":L"WASAPI 共享";
        }catch(const Failure& e){
            mode=L"仅采集音频，无法监听："+e.message;exclusive=false;
            render.Reset();rf.reset();rs.reset();
        }
        Priority priority;
        const unsigned renderRate=rf?rf->rate:cf.rate;
        dsp::MonitorQueue queue(cf.rate,renderRate,std::max(2.,cs.period*double(cf.rate)/1.e7));
        dsp::Dynamics dyn(renderRate);
        std::vector<Stereo> incoming(cs.size),outgoing(rs?rs->size:0);
        std::vector<int16_t> raw(cs.size*2u);
        int64_t lastPacket=0;
        cs.start();
        {std::lock_guard<std::mutex> l(mutex);stat={true,exclusive,0,mode,0,cf.rate};}
        HANDLE events[]={stopEvent.h,cs.event.h,rs?rs->event.h:nullptr};
        for(;;){
            DWORD which=WaitForMultipleObjects(rs?3:2,events,FALSE,1500);
            if(which==WAIT_OBJECT_0)break;
            if(which==WAIT_FAILED)throw Failure{L"等待音频端点失败"};
            // Regardless of which event woke us, drain capture first so a render
            // event at the same time does not add one extra endpoint period.
            for(unsigned batch=0;batch<16;++batch){
                UINT32 pending=0;check(capture->GetNextPacketSize(&pending),L"音频采集端点已断开");
                if(!pending)break;
                BYTE* p=nullptr;UINT32 n=0;DWORD flags=0;UINT64 stamp=0;
                check(capture->GetBuffer(&p,&n,&flags,nullptr,&stamp),L"读取音频包失败");
                if(n>incoming.size()){capture->ReleaseBuffer(n);throw Failure{L"音频包超出端点缓冲区"};}
                cf.read((flags&AUDCLNT_BUFFERFLAGS_SILENT)?nullptr:p,n,matrix,incoming.data());
                check(capture->ReleaseBuffer(n),L"释放采集包失败");
                if(flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)queue.clear();
                if((flags&AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR)||!stamp)
                    stamp=lastPacket?lastPacket:now100ns()-int64_t(n)*10000000/cf.rate;
                lastPacket=int64_t(stamp)+int64_t(n)*10000000/cf.rate;
                for(UINT32 i=0;i<n;++i){
                    if(rs)queue.push(incoming[i]);
                    if(cb){raw[2*i]=dsp::pcm16(incoming[i].l);raw[2*i+1]=dsp::pcm16(incoming[i].r);}
                }
                if(cb && n)cb(raw.data(),n,cf.rate,int64_t(stamp));
            }
            if(!rs)continue;
            bool ready=which==WAIT_OBJECT_0+2 || WaitForSingleObject(rs->event.h,0)==WAIT_OBJECT_0;
            if(!ready)continue;
            UINT32 avail=rs->size;
            if(!exclusive){UINT32 pad=0;check(rs->c->GetCurrentPadding(&pad),L"输出端点已断开");
                           avail-=std::min(avail,pad);}
            if(!avail)continue;
            auto s=controls();int hold=int(std::lround(std::clamp(s.videoDelayMs+s.manualDelayMs,0.,800.)));
            bool ok=queue.render(outgoing.data(),avail,hold);
            for(UINT i=0;i<avail;++i)outgoing[i]=dyn.process(outgoing[i],s.volume,s.mute,s.leveling,s.night);
            BYTE* outBuf=nullptr;check(render->GetBuffer(avail,&outBuf),L"获取播放缓冲失败");
            rf->write(outBuf,outgoing.data(),avail);check(render->ReleaseBuffer(avail,0),L"音频播放失败");
            std::lock_guard<std::mutex> l(mutex);stat.delayMs=hold;if(!ok)++stat.underruns;
        }
    }
};
std::vector<AudioEndpoint> AudioEngine::inputs(){return devices(eCapture);}
std::vector<AudioEndpoint> AudioEngine::outputs(){return devices(eRender);}
std::wstring AudioEngine::matchInput(const std::wstring& videoLink,
                                      const std::wstring& videoName,
                                      const std::vector<AudioEndpoint>& available){
    if(available.empty())return {};
    // Audio endpoint container IDs are the only robust cross-driver join key.
    // Deriving it from a video symbolic link uses SetupAPI, without opening a
    // stream; this remains safe while a capture device is busy in another app.
    constexpr DEVPROPKEY key={{0x8c7ed206,0x3f8a,0x4827,{0xb3,0xab,0xae,0x9e,0x1f,0xae,0xfc,0x6c}},2};
    std::wstring container;
    HDEVINFO set=SetupDiCreateDeviceInfoList(nullptr,nullptr);
    if(set!=INVALID_HANDLE_VALUE){
        SP_DEVICE_INTERFACE_DATA iface{};iface.cbSize=sizeof(iface);
        auto path=videoLink;
        bool found=SetupDiOpenDeviceInterfaceW(set,path.c_str(),0,&iface)!=FALSE;
        // MF may give a filter instance reference string after the interface GUID.
        auto end=path.find_last_of(L'}');
        if(!found && end!=std::wstring::npos && end+1<path.size()){
            path.resize(end+1);iface={};iface.cbSize=sizeof(iface);
            found=SetupDiOpenDeviceInterfaceW(set,path.c_str(),0,&iface)!=FALSE;
        }
        if(found){
            DWORD need=0;SP_DEVINFO_DATA dev{};dev.cbSize=sizeof(dev);
            // On ERROR_INSUFFICIENT_BUFFER, Windows still fills DeviceInfoData.
            SetupDiGetDeviceInterfaceDetailW(set,&iface,nullptr,0,&need,&dev);
            GUID g{};DEVPROPTYPE type=0;
            if(SetupDiGetDevicePropertyW(set,&dev,&key,&type,reinterpret_cast<BYTE*>(&g),sizeof(g),nullptr,0) &&
               type==DEVPROP_TYPE_GUID){
                wchar_t name[40]{};StringFromGUID2(g,name,40);container=name;
            }
        }
        SetupDiDestroyDeviceInfoList(set);
    }
    // Shared system/root containers aren't a physical match.
    if(!container.empty() && _wcsicmp(container.c_str(),L"{00000000-0000-0000-0000-000000000000}") &&
                             _wcsicmp(container.c_str(),L"{00000000-0000-0000-FFFF-FFFFFFFFFFFF}")){
        std::wstring only;
        for(const auto& a:available)if(!a.containerId.empty() && !_wcsicmp(a.containerId.c_str(),container.c_str())){
            if(!only.empty())return {}; // two endpoints on one interface: let the user decide
            only=a.id;
        }
        if(!only.empty())return only;
    }
    // Drivers often report "Digital Audio Interface (HD60 X)" alongside
    // "HD60 X". Require the full video name, NOT shared words like USB/HD.
    if(videoName.size()<4)return {};
    std::wstring matched;
    for(const auto& a:available){
        auto start=a.name.rfind(L'(');
        auto label=start!=std::wstring::npos && a.name.back()==L')'
                    ?a.name.substr(start+1,a.name.size()-start-2):a.name;
        if(_wcsicmp(videoName.c_str(),a.name.c_str()) && _wcsicmp(videoName.c_str(),label.c_str()))continue;
        if(!matched.empty())return {};
        matched=a.id;
    }
    return matched;
}
AudioEngine::AudioEngine():p(std::make_unique<Impl>()){}
AudioEngine::~AudioEngine(){stop();}
void AudioEngine::configure(AudioSettings s){
    s.volume=std::isfinite(s.volume)?std::clamp(s.volume,0.f,1.f):0.f;
    s.videoDelayMs=std::isfinite(s.videoDelayMs)?std::clamp(s.videoDelayMs,0.,800.):0.;
    s.manualDelayMs=std::clamp(s.manualDelayMs,-800,800);
    std::lock_guard<std::mutex> l(p->mutex);p->settings=s;
}
AudioStatus AudioEngine::status() const{std::lock_guard<std::mutex> l(p->mutex);return p->stat;}
void AudioEngine::start(AudioRoute route,RawAudioCallback cb){
    stop();ResetEvent(p->stopEvent.h);
    {std::lock_guard<std::mutex> l(p->mutex);p->stat.message=L"正在打开音频端点";}
    p->worker=std::thread([this,r=std::move(route),f=std::move(cb)]{
        std::wstring error;
        try{p->run(r,f);}
        catch(const Failure& e){error=e.message;}
        catch(...){error=L"音频线程异常停止";}
        std::lock_guard<std::mutex> l(p->mutex);p->stat.running=false;
        if(!error.empty())p->stat.message=std::move(error);
    });
}
void AudioEngine::stop(){
    SetEvent(p->stopEvent.h);if(p->worker.joinable())p->worker.join();
    std::lock_guard<std::mutex> l(p->mutex);p->stat={};
}
}
