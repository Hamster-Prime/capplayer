#include "audio.h"
#include "config.h"
#include "export.h"
#include "ui.h"
#include "video.h"
#include "video_win.h"
#include <mfapi.h>
#include <dxgi1_2.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <future>
#include <mutex>
#include <chrono>

namespace app {
using capui::Action;
using capui::Options;
using Devices=std::vector<std::pair<std::wstring,std::wstring>>;

// D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, ...) renders on the
// default adapter (DXGI EnumAdapters(0)), not necessarily the discrete GPU.
unsigned rendererVendor(){
    cap::detail::Ptr<IDXGIFactory1> factory;
    cap::detail::Ptr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 desc{};
    if(FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1),factory.ppv())) ||
       FAILED(factory->EnumAdapters1(0,adapter.put())) || FAILED(adapter->GetDesc1(&desc)))return 0;
    return desc.VendorId;
}
const wchar_t* scanLabel(cap::Scan scan){
    switch(scan){
        case cap::Scan::Progressive:return L" 逐行";
        case cap::Scan::Interlaced:return L" 隔行";
        case cap::Scan::Mixed:return L" 混合扫描";
        default:return L""; // Many capture drivers do not report scan type.
    }
}
int deviceRank(std::wstring name){
    std::transform(name.begin(),name.end(),name.begin(),::towlower);
    for(auto s:{L"capture",L"采集",L"hdmi",L"game",L"elgato",L"avermedia",L"ezcap",L"gc55",L"cam link"})
        if(name.find(s)!=name.npos)return 2;
    for(auto s:{L"webcam",L"integrated",L"front",L"face",L"内置",L"virtual",L"obs",L"windows hello"})
        if(name.find(s)!=name.npos)return -1;
    return 0;
}
bool localDir(const std::wstring& path){
    if(path.size()<3||path[1]!=L':'||path[2]!=L'\\')return false;
    auto drive=GetDriveTypeW(path.substr(0,3).c_str());
    if(drive!=DRIVE_FIXED&&drive!=DRIVE_REMOVABLE&&drive!=DRIVE_RAMDISK)return false;
    DWORD attr=GetFileAttributesW(path.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_DIRECTORY);
}
std::wstring pickFolder(HWND owner){
    cap::detail::Ptr<IFileOpenDialog> dlg;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_IFileOpenDialog,dlg.ppv())))return {};
    FILEOPENDIALOGOPTIONS flags{};dlg->GetOptions(&flags);
    dlg->SetOptions(flags|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|FOS_DONTADDTORECENT);
    dlg->SetTitle(L"选择截图与录制的本地保存目录");
    if(FAILED(dlg->Show(owner)))return {};
    cap::detail::Ptr<IShellItem> item;
    if(FAILED(dlg->GetResult(item.put())))return {};
    wchar_t* path=nullptr;if(FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&path)))return {};
    std::wstring result(path);CoTaskMemFree(path);return result;
}
std::wstring outputName(const std::wstring& folder,const wchar_t* ext){
    SYSTEMTIME ts{};GetLocalTime(&ts);wchar_t name[100]{};
    swprintf(name,100,L"CapPlayer-%04u%02u%02u-%02u%02u%02u-%03u.%ls",ts.wYear,ts.wMonth,ts.wDay,
             ts.wHour,ts.wMinute,ts.wSecond,ts.wMilliseconds,ext);
    return folder+L"\\"+name;
}
class Application {
    capui::Window ui;
    Config config;
    Options options;
    capplayer::AudioEngine sound;
    capplayer::Recorder recorder;
    std::unique_ptr<cap::VideoPipeline> video;
    std::vector<cap::Device> devices;
    std::vector<capplayer::AudioEndpoint> inputs;
    std::wstring folder=config.folder(),audioText;
    bool closing=false, gotModes=false,shotPending=false,wasLive=false, savedSeen=false;
    bool wasOverloaded=false, wasFallback=false;
    double extraDelay=0;
    ULONGLONG nextScan=0,nextRetry=0,nextAudioRetry=0;
    std::wstring previousStatus;
    std::mutex shotMutex;
    cap::FramePtr shotFrame;
    std::wstring shotPath;
    bool shotReady=false;
    std::future<std::wstring> pngJob;

    std::wstring deviceName(const std::wstring& id) const {
        for(const auto& d:devices)if(d.id==id)return d.name;
        return {};
    }
    std::wstring resolve(const std::wstring& desired)const{
        if(devices.empty())return {};
        if(std::any_of(devices.begin(),devices.end(),[&](const auto& d){return d.id==desired;}))return desired;
        auto best=std::max_element(devices.begin(),devices.end(),[](const auto& a,const auto& b){
            return deviceRank(a.name)<deviceRank(b.name);
        });
        // Never substitute the internal webcam for a disconnected capture card.
        if(deviceRank(best->name)<0 || (!desired.empty()&&deviceRank(best->name)==0))return {};
        return best->id;
    }
    void enumerateAudio(){
        inputs=sound.inputs();Devices a{{L"@off",L"关闭采集音频"}},b;
        for(const auto& ep:inputs)a.emplace_back(ep.id,ep.name);
        for(const auto& ep:sound.outputs())b.emplace_back(ep.id,ep.name);
        ui.setAudioEndpoints(a,b);
    }
    void configureAudio(){
        capplayer::AudioSettings a;a.volume=options.volume;a.mute=options.mute;a.leveling=options.leveling;
        a.night=options.nightMode;a.manualDelayMs=options.audioDelayMs;a.videoDelayMs=extraDelay;
        sound.configure(a);
    }
    void route(){
        sound.stop();configureAudio();nextAudioRetry=GetTickCount64()+12000;
        std::wstring id=options.inputId;
        if(id==L"@off"){audioText=L"采集音频已关闭";return;}
        if(id.empty()||std::none_of(inputs.begin(),inputs.end(),[&](auto& ep){return ep.id==id;}))
            id=sound.matchInput(options.deviceId,deviceName(options.deviceId),inputs);
        if(id.empty()){audioText=L"未匹配到采集卡音频。请在「声音与同步」中选择端点。";return;}
        audioText.clear();sound.start({id,options.outputId,options.exclusiveAudio},
            [this](const int16_t* pcm,size_t n,unsigned rate,int64_t qpc){recorder.audio(pcm,n,rate,qpc);});
    }
    void configureVideo(){
        cap::VideoOptions v;
        v.sr=capui::sr::backend(options.superResolution,options.srQuality);v.rife=options.rife;v.targetFps=options.frameGeneration?options.targetFps:0;
        v.autoCrop=options.autoCrop;v.original=options.original;v.cover=options.cover;v.integerScale=options.integerScale;
        v.edgeAA=options.edgeAA;
        v.left=options.cropLeft;v.right=options.cropRight;v.top=options.cropTop;v.bottom=options.cropBottom;
        v.brightness=options.brightness;v.contrast=options.contrast;v.gamma=options.gamma;
        video->options(v);
    }
    void persist(){if(!options.deviceId.empty()&&!config.save(options))ui.presentMessage(L"配置未能写入当前用户注册表，下次启动不会记忆。");}
    void cut(){
        // Stop accepting new media before releasing the physical device.
        recorder.stop();sound.stop();video->stop();extraDelay=0;gotModes=false;savedSeen=false;wasLive=false;audioText.clear();
        ui.setModes({});ui.setAspect(0);
    }
    void open(const std::wstring& id,const std::wstring& profile){
        cut();ui.setOptions(config.load(id,profile.empty()?config.lastProfile(id):profile));options=ui.options();
        if(id.empty()){
            capui::Status status;status.message=L"没有找到视频采集设备。接入后将自动重试，或按 F2 检查设备。";
            ui.setStatus(status);return;
        }
        configureVideo();video->start(id,options.modeIndex);nextRetry=GetTickCount64()+12000;enumerateAudio();route();
        capui::Status status;status.message=L"正在打开 "+deviceName(id);ui.setStatus(status);
    }
    void scan(bool force){
        auto list=cap::VideoPipeline::devices();
        bool diff=list.size()!=devices.size()||!std::equal(list.begin(),list.end(),devices.begin(),[](auto& a,auto& b){return a.id==b.id;});
        devices=std::move(list);
        if(force||diff){
            Devices names;for(const auto& d:devices)names.emplace_back(d.id,d.name);ui.setDevices(names);
            auto wanted=resolve(options.deviceId.empty()?config.lastDevice():options.deviceId);
            if(wanted!=options.deviceId||(force&&!video->stats().live))
                open(wanted,wanted==options.deviceId?options.profile:L"");
            else if(force)enumerateAudio();
        } else if(!devices.empty()&&GetTickCount64()>=nextRetry){
            // A driver can stop a stream while its symbolic link remains present.
            // Retry failed opens, but do not interrupt a reader waiting for HDMI.
            auto s=video->stats();
            if(!s.live && s.status.find(L"等待")==std::wstring::npos){
                auto id=options.deviceId,profile=options.profile;
                open(id,profile);
            }
        }
        nextScan=GetTickCount64()+3500;
    }
    void update(const Options& o){
        bool recapture=o.modeIndex!=options.modeIndex;
        bool reroute=o.inputId!=options.inputId||o.outputId!=options.outputId||o.exclusiveAudio!=options.exclusiveAudio;
        if((recapture||reroute)&&recorder.active()){
            recorder.stop();ui.presentMessage(L"已停止录制：采集或音频端点发生变化");
        }
        if(recapture)cut();
        if(!o.frameGeneration&&!capui::sr::backend(o.superResolution,o.srQuality)&&!o.edgeAA)extraDelay=0;
        options=o;persist();configureVideo();
        if(recapture&&!options.deviceId.empty())video->start(options.deviceId,options.modeIndex);
        if(reroute||recapture)route();else configureAudio();
    }
    bool chooseFolder(){
        auto path=pickFolder(GetLastActivePopup(ui.hwnd()));if(path.empty())return false;
        if(!localDir(path)){ui.presentMessage(L"请选择本地磁盘目录，不支持网络保存位置。");return false;}
        folder=path;bool stored=config.folder(path);
        ui.presentMessage((stored?L"保存目录：":L"保存目录（仅本次有效）：")+path);return true;
    }
    void snapshot(){
        if(shotPending||pngJob.valid()){ui.presentMessage(L"上一张截图仍在保存");return;}
        if(!video->stats().live){ui.presentMessage(L"收到采集画面后才能截图");return;}
        if(!localDir(folder)&&!chooseFolder())return;
        shotPath=outputName(folder,L"png");shotPending=true;
        video->snapshot([this](cap::FramePtr frame){
            // Keep WIC compression and filesystem I/O off of the render thread.
            std::lock_guard<std::mutex> g(shotMutex);shotFrame=std::move(frame);shotReady=true;
        });
    }
    void pollShot(){
        if(shotPending){
            cap::FramePtr frame;
            {std::lock_guard<std::mutex> g(shotMutex);if(!shotReady)return;frame=std::move(shotFrame);shotReady=false;}
            shotPending=false;
            pngJob=std::async(std::launch::async,[f=std::move(frame),path=shotPath]{
                auto err=capplayer::savePng(path,f);return err.empty()?L"截图已保存："+path:err;
            });
        }
        if(pngJob.valid()&&pngJob.wait_for(std::chrono::milliseconds(0))==std::future_status::ready)
            ui.presentMessage(pngJob.get());
    }
    void toggleRecord(){
        if(recorder.active()){recorder.stop();tick();return;}
        if(!video->stats().live){ui.presentMessage(L"收到采集画面后才能录制");return;}
        if(!localDir(folder)&&!chooseFolder())return;
        auto v=video->stats();if(!v.live)return;
        auto a=sound.status();auto path=outputName(folder,L"mp4");
        recorder.start(path,v.width,v.height,std::clamp(v.sourceFps>0?v.sourceFps:60.,1.,240.),a.running?a.sampleRate:0);
        ui.presentMessage(a.running?L"开始录制原始音视频":L"开始录制原始视频（无采集音频）");
    }
    void tick(){
        pollShot();
        auto v=video->stats();
        if(!gotModes&&!options.deviceId.empty()){
            auto modes=video->availableModes();if(!modes.empty()){
                std::vector<std::pair<int,std::wstring>> entries;
                for(const auto& m:modes){
                    wchar_t fmt[100];swprintf(fmt,100,L"%d × %d  ·  %.2f fps  ·  %ls",m.width,m.height,m.fps,m.format.c_str());
                    entries.emplace_back(m.index,std::wstring(fmt)+scanLabel(m.scan));
                }
                ui.setModes(entries);gotModes=true;
            }
        }
        if(v.live&&!savedSeen){savedSeen=true;persist();}
        if(wasLive&&!v.live&&recorder.active())recorder.stop();
        wasLive=v.live;
        auto a=sound.status();
        if(v.live&&!recorder.active()&&!a.running&&options.inputId!=L"@off"&&GetTickCount64()>=nextAudioRetry){
            enumerateAudio();route();
        }
        double delay=v.live?v.holdMs+v.enhancementMs:0;
        // Millisecond steps avoid gain/delay reconfiguration for sub-ms jitter.
        if(std::abs(delay-extraDelay)>=1||(delay==0&&extraDelay!=0)){extraDelay=delay;configureAudio();}
        capui::Status s;s.live=v.live;s.sourceFps=v.sourceFps;s.presentFps=v.presentFps;s.generatedFps=v.generatedFps;
        s.videoDelayMs=std::max(0.,v.frameAgeMs);s.srActive=v.srActive&&v.live;s.flowActive=v.flowActive&&v.live;
        s.flowOverloaded=v.live&&v.flowOverloaded;s.rifeFallback=v.live&&v.rifeFallback;s.targetFps=v.targetFps;
        s.deviceName=v.deviceName;s.recording=recorder.active();
        s.mode=std::to_wstring(v.width)+L"×"+std::to_wstring(v.height)+scanLabel(v.inputScan);
        if(!v.inputFormat.empty())s.mode+=L" "+v.inputFormat;
        if(v.viewWidth>0 && v.viewHeight>0){
            s.mode+=L" → "+std::to_wstring(v.viewWidth)+L"×"+std::to_wstring(v.viewHeight);
            if(v.native1to1)s.mode+=L" (1:1)";
        }
        if(s.srActive)s.algorithm=v.runningSr==capui::sr::Nis?L"NVIDIA Image Scaling 1.0.3":v.runningSr==capui::sr::Fsr1?L"AMD FSR 1.0 · EASU + RCAS":(v.runningSr==2?L"EdgeNet 2× · 质量":L"EdgeNet 2× · 均衡");
        else if(options.superResolution&&!s.srActive&&v.viewWidth>0&&
           v.viewWidth<=v.cropWidth&&v.viewHeight<=v.cropHeight)s.algorithm=L"未放大，超分旁路";
        const std::wstring hz=std::to_wstring(v.targetFps)+L" Hz";
        if(s.flowActive){
            if(!s.algorithm.empty())s.algorithm+=L" + ";
            s.algorithm+=v.rifeActive?L"RIFE 4.26 / DirectML":L"FlowFuse 光流";
            if(v.rifeFallback)s.algorithm+=v.rifeError.empty()?L"（RIFE 跟不上，已接替）":L"（RIFE 不可用，已接替）";
        }else if(options.frameGeneration){
            if(!s.algorithm.empty())s.algorithm+=L" · ";
            if(v.flowOverloaded)s.algorithm+=L"补帧过载已暂停 · 点底栏「重试」";
            else if(v.flowNoHeadroom)
                s.algorithm+=v.displayHz>0&&v.targetFps>=v.displayHz
                    ?L"显示器仅 "+std::to_wstring(v.displayHz)+L" Hz，不高于信号帧率，无需补帧"
                    :L"信号帧率已达目标 "+hz+L"，无需补帧";
            else if(options.rife&&!v.rifeFallback&&v.rifeError.empty())s.algorithm+=L"RIFE 准备中 / 等待运动画面";
            else s.algorithm+=L"补帧就绪，等待运动画面";
        }
        if(s.algorithm.empty())s.algorithm=L"无超分 / 无补帧";
        if(v.edgeAAActive)s.algorithm+=L" · 斜边平滑";
        s.message=v.status.empty()?L"未找到可用信号。插入采集卡，或按 F2 选择设备。":v.status;
        if(v.live && options.frameGeneration && options.rife && !v.rifeError.empty())
            s.message=(v.rifeFallback?L"RIFE 加载失败，已改用 FlowFuse 补帧。详情：":L"RIFE 补帧失败，请检查离线组件或显卡。详情：")+v.rifeError;
        s.audioMessage=audioText.empty()?a.message:audioText;
        if(a.running)s.audioMessage+=L" · 监听补偿 "+std::to_wstring(a.delayMs)+L" ms";
        if(v.displayAspect>0)ui.setAspect(v.displayAspect);
        ui.setStatus(s);
        if(v.live&&s.message!=previousStatus&&s.message.find(L"失败")!=std::wstring::npos)
            ui.presentMessage(s.message);
        previousStatus=s.message;
        auto note=recorder.takeNotice();if(!note.empty())ui.presentMessage(note);
        // Announce each interpolation fallback once, with the way out.
        if(s.flowOverloaded&&!wasOverloaded)
            ui.presentMessage(L"补帧过载已暂停：显卡合成一帧超过一个真实帧周期。点底栏「重试」可再次开启。");
        else if(s.rifeFallback&&!wasFallback&&v.rifeError.empty())
            ui.presentMessage(L"RIFE 推理跟不上实时帧率，已自动改用 FlowFuse 继续补帧。");
        wasOverloaded=s.flowOverloaded;wasFallback=s.rifeFallback;
        if(!v.live&&GetTickCount64()>=nextScan)scan(false);
    }
    void action(Action act,const Options& requested){
        if(closing||!video)return;
        // requested aliases the UI state, which setOptions() may replace.
        const Options o=requested;
        switch(act){
            case Action::ApplyOptions:case Action::ToggleSuperResolution:case Action::ToggleFrameGeneration:
            case Action::ToggleMute:update(o);break;
            case Action::RetryFrameGeneration:if(options.frameGeneration)video->retryFrameGeneration();break;
            case Action::SelectDevice:{auto id=resolve(o.deviceId);open(id,id==options.deviceId?o.profile:L"");break;}
            case Action::Refresh:scan(true);break;
            case Action::Tick:tick();break;
            case Action::ChooseFolder:chooseFolder();break;
            case Action::Snapshot:snapshot();break;
            case Action::ToggleRecord:toggleRecord();break;
            case Action::Close:shutdown();break;
            default:break;
        }
    }
    void shutdown(){
        if(closing)return;
        closing=true;sound.stop();if(video)video->stop();recorder.stop();pollShot();
        if(pngJob.valid())pngJob.wait();
    }
public:
    ~Application(){shutdown();}
    int run(HINSTANCE instance){
        ui.setCallback([this](Action a,const Options& o){
            try{action(a,o);}catch(...){ui.presentMessage(L"操作失败：系统资源或设备不可用。");}
        });
        if(!ui.create(instance,L"CapPlayer · 采集卡播放器"))return 2;
        ui.setAdapterVendor(rendererVendor());
        video=std::make_unique<cap::VideoPipeline>(ui.videoHost());
        video->onRaw([this](cap::FramePtr f){recorder.video(std::move(f));});
        scan(true);int exitCode=ui.run();shutdown();return exitCode;
    }
};
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,PWSTR,int){
    // A system-DPI-aware window gets bitmap-scaled when moved to a monitor
    // with a different DPI: a nominal 1080p swap chain no longer maps 1:1.
    // Select the context before creating ANY window, including COM/MF HWNDs.
    auto setDpi=reinterpret_cast<decltype(&SetProcessDpiAwarenessContext)>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetProcessDpiAwarenessContext"));
    if(!setDpi || (!setDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) &&
                   !setDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE))){
        // Per-monitor v1 on earlier Windows 10 builds.
        HMODULE shcore=LoadLibraryExW(L"shcore.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        using SetAwareness=HRESULT(WINAPI*)(int);
        auto setV1=shcore?reinterpret_cast<SetAwareness>(GetProcAddress(shcore,"SetProcessDpiAwareness")):nullptr;
        if(!setV1 || FAILED(setV1(2 /* PROCESS_PER_MONITOR_DPI_AWARE */)))SetProcessDPIAware();
        if(shcore)FreeLibrary(shcore);
    }
    HRESULT co=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
    if(FAILED(co))return 2;
    HRESULT mf=MFStartup(MF_VERSION,MFSTARTUP_FULL);
    if(FAILED(mf)){MessageBoxW(nullptr,L"Media Foundation 无法启动。Windows N 版本需安装媒体功能包。",L"CapPlayer",MB_OK|MB_ICONERROR);CoUninitialize();return 3;}
    int exitCode=1;
    try{app::Application player;exitCode=player.run(h);}
    catch(...){MessageBoxW(nullptr,L"无法初始化播放器。",L"CapPlayer",MB_OK|MB_ICONERROR);}
    MFShutdown();CoUninitialize();return exitCode;
}
