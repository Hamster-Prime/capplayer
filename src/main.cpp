// CapPlayer: a Win32 capture-card player shell on the Veyra engine.
// The picture pipeline (capture, denoise, NR, AA, SR, frame generation,
// colour, presentation, audio sync, recording) is Veyra's EngineController;
// this file wires the device/profile model and the window to it.
#include "capabilities.h"
#include "config.h"
#include "ui.h"
#include "veyra/engine/EngineController.h"
#include "veyra/engine/LiveRecorder.h"
#include "veyra/gfx/GpuSchedulingPriority.h"
#include "veyra/source/DeckLinkCapture.h"
#include "veyra/source/CaptureCardSource.h"
#include "veyra/source/CaptureColorOverride.h"
#include "veyra/sink/WasapiAudioSink.h"
#include "veyra/ui/PlayerUiFacade.h"
#include <shobjidl.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <algorithm>
#include <optional>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <format>
#include <future>
#include <thread>

namespace app {
using capui::Action;
using capui::Options;
using Devices=std::vector<std::pair<std::wstring,std::wstring>>;
using veyra::source::CaptureCardSource;
using veyra::source::CaptureDevice;
using veyra::source::CaptureFormat;

int deviceRank(std::wstring name){
    std::transform(name.begin(),name.end(),name.begin(),::towlower);
    for(auto s:{L"capture",L"采集",L"hdmi",L"game",L"elgato",L"avermedia",L"ezcap",L"magewell",L"cam link",L"usb video",L"blackmagic"})
        if(name.find(s)!=name.npos)return 2;
    for(auto s:{L"webcam",L"integrated",L"front",L"face",L"内置",L"virtual",L"obs",L"windows hello",L"veyra"})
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
    Microsoft::WRL::ComPtr<IFileOpenDialog> dlg;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg))))return {};
    FILEOPENDIALOGOPTIONS flags{};dlg->GetOptions(&flags);
    dlg->SetOptions(flags|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|FOS_DONTADDTORECENT);
    dlg->SetTitle(L"选择截图与录制的本地保存目录");
    if(FAILED(dlg->Show(owner)))return {};
    Microsoft::WRL::ComPtr<IShellItem> item;
    if(FAILED(dlg->GetResult(&item)))return {};
    wchar_t* path=nullptr;if(FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&path)))return {};
    std::wstring result(path);CoTaskMemFree(path);return result;
}
std::wstring timestamp(){
    SYSTEMTIME ts{};GetLocalTime(&ts);wchar_t name[64]{};
    swprintf(name,64,L"CapPlayer-%04u%02u%02u-%02u%02u%02u-%03u",ts.wYear,ts.wMonth,ts.wDay,ts.wHour,ts.wMinute,ts.wSecond,ts.wMilliseconds);
    return name;
}
// Automatic capture format: a format that follows the actual signal when the
// driver offers one; otherwise the largest picture up to 4K at the highest
// common progressive rate, preferring uncompressed and cheaper pixel layouts.
const CaptureFormat* automaticFormat(const std::vector<CaptureFormat>& formats){
    const CaptureFormat* best=nullptr;
    auto score=[](const CaptureFormat& f){
        const bool mjpeg=veyra::source::captureMjpegFormat(f);
        const uint64_t pixels=uint64_t(f.width)*f.height;
        return std::tuple(f.automatic?1:0,mjpeg?0:1,pixels<=3840ull*2160?pixels:0ull,f.interlaced?0:1,
                          int(std::lround(f.fps*100)),-f.rank);
    };
    for(const auto& f:formats){
        if(!f.supported)continue;
        if(!best||score(f)>score(*best))best=&f;
    }
    return best;
}
struct DeviceScan { std::vector<CaptureDevice> video,audio; };
struct FormatRequest {std::wstring device,key;uint64_t generation=0;bool preview=false;};
struct FormatScan {
    FormatRequest request;std::vector<CaptureFormat> formats;veyra::source::CaptureFormatQueryInfo info;
    std::wstring note()const{
        if(info.partial)return std::format(L"部分采集能力读取失败（{}，0x{:08x}），列表可能不完整。",info.stage,uint32_t(info.code));
        if(formats.empty())return L"未读到此设备的格式，可刷新设备重试。";
        return {};
    }
};

class Application {
    capui::Window ui;
    Config config;
    Options options;
    capplayer::Capabilities caps;
    capplayer::FgRuntimeHints hints;
    std::unique_ptr<veyra::engine::EngineController> engine;
    std::unique_ptr<veyra::ui::PlayerUiFacade> facade;
    DeviceScan devices;
    std::vector<CaptureFormat> formats;std::wstring formatsFor;
    std::optional<FormatScan> previewResult;
    std::optional<std::wstring> previewDevice;
    // DirectShow probes: one at a time on a detached thread (a driver can hang
    // in enumeration; a std::async future would then block exit forever).
    // Committed-source and settings-preview requests have independent queues
    // and generations, so Cancel or a later profile cannot adopt a stale reply.
    std::future<DeviceScan> deviceJob;
    std::future<FormatScan> formatJob;
    ULONGLONG probeStarted=0;
    bool deviceScanQueued=false;
    std::optional<FormatRequest> formatQueued,previewQueued;
    uint64_t formatGeneration=0,activeGeneration=0,previewGeneration=0;
    veyra::engine::EnhancementSettings lastApplied;bool appliedValid=false;
    std::wstring folder=config.folder(),pendingShot,lastSaved,lastRecordingNote,openedPath,lastWarning;
    bool closing=false,connectWhenReady=false,wasRecording=false;
    uint64_t lastSession=0;
    ULONGLONG nextScan=0,capsRefresh=0;

    std::wstring deviceName(const std::wstring& path) const {
        for(const auto& d:devices.video)if(d.path==path)return d.name;
        return {};
    }
    std::wstring resolveDevice(const std::wstring& desired)const{
        if(devices.video.empty())return {};
        if(std::any_of(devices.video.begin(),devices.video.end(),[&](const auto& d){return d.path==desired;}))return desired;
        auto best=std::max_element(devices.video.begin(),devices.video.end(),[](const auto& a,const auto& b){
            return deviceRank(a.name)<deviceRank(b.name);
        });
        // Never substitute a webcam for a disconnected capture card.
        if(deviceRank(best->name)<0||(!desired.empty()&&deviceRank(best->name)==0))return {};
        return best->path;
    }
    template<class T,class F> static std::future<T> detached(F work){
        std::packaged_task<T()> task([work=std::move(work)]{
            HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            T result=work();
            if(SUCCEEDED(co))CoUninitialize();
            return result;
        });
        auto future=task.get_future();
        std::thread(std::move(task)).detach();
        return future;
    }
    bool probing()const{return deviceJob.valid()||formatJob.valid();}
    void startDeviceScan(){
        if(probing()){deviceScanQueued=true;return;}
        deviceScanQueued=false;probeStarted=GetTickCount64();
        deviceJob=detached<DeviceScan>([]{
            DeviceScan scan{CaptureCardSource::deviceDetails(false),CaptureCardSource::deviceDetails(true)};
            // DeckLink native entries need the native-capture mode, which this shell does not offer.
            std::erase_if(scan.video,[](const CaptureDevice& d){return veyra::source::decklink::isPath(d.path);});
            return scan;
        });
    }
    void launchFormatScan(FormatRequest request){
        probeStarted=GetTickCount64();
        formatJob=detached<FormatScan>([request=std::move(request)]{
            FormatScan scan;scan.request=request;
            scan.formats=CaptureCardSource::formatsByPath(request.device,&scan.info,request.key);
            return scan;
        });
    }
    void startFormatScan(const std::wstring& device,const std::wstring& preferredKey,bool preview=false){
        if(device.empty())return;
        if(preview)previewResult.reset();
        FormatRequest request{device,preferredKey,++formatGeneration,preview};
        (preview?previewGeneration:activeGeneration)=request.generation;
        auto& queued=preview?previewQueued:formatQueued;
        if(probing()){queued=request;return;}
        queued.reset();launchFormatScan(std::move(request));
    }
    void runQueuedProbe(){
        if(probing())return;
        auto& queued=previewQueued&&!(formatQueued&&connectWhenReady)?previewQueued:formatQueued;
        if(queued){auto request=std::move(*queued);queued.reset();launchFormatScan(std::move(request));}
        else if(deviceScanQueued)startDeviceScan();
    }
    void pollJobs(){
        using namespace std::chrono_literals;
        if(deviceJob.valid()&&deviceJob.wait_for(0s)==std::future_status::ready){
            auto scan=deviceJob.get();
            const bool changed=scan.video.size()!=devices.video.size()||!std::equal(scan.video.begin(),scan.video.end(),devices.video.begin(),
                [](const auto& a,const auto& b){return a.path==b.path;});
            devices=std::move(scan);
            Devices names;for(const auto& d:devices.video)names.emplace_back(d.path,d.name);ui.setDevices(names);
            Devices inputs;for(const auto& a:devices.audio)inputs.emplace_back(a.path,a.name+(a.wasapi?L"（Windows 录音设备）":L""));
            ui.setAudioInputs(inputs);
            auto wanted=resolveDevice(options.deviceId.empty()?config.lastDevice():options.deviceId);
            if(wanted!=options.deviceId)select(wanted,wanted==options.deviceId?options.profile:L"");
            else if(!wanted.empty()&&(changed||formatsFor!=wanted)&&openedPath.empty()){connectWhenReady=true;startFormatScan(wanted,options.formatKey);}
            else if(wanted.empty())status(L"没有找到采集卡。接入后会自动重试，或按 F2 检查设备。");
        }
        if(formatJob.valid()&&formatJob.wait_for(0s)==std::future_status::ready){
            auto scan=formatJob.get();
            const auto& request=scan.request;
            if(request.preview){
                if(request.generation==previewGeneration&&previewDevice==request.device){
                    ui.setFormatsFor(request.device,scan.formats,scan.note());
                    previewResult=std::move(scan);
                }
                runQueuedProbe();return;
            }
            if(request.generation!=activeGeneration||request.device!=options.deviceId){
                // A refresh, draft change or Apply may have queued a newer
                // request for the same device; its older answer is stale too.
                runQueuedProbe();return;
            }
            const auto note=scan.note();
            formats=std::move(scan.formats);formatsFor=request.device;
            ui.setFormats(formats,note);
            if(connectWhenReady){connectWhenReady=false;connect();}
        }
        if(probing()&&GetTickCount64()-probeStarted>20000&&GetTickCount64()-probeStarted<20600)
            ui.presentMessage(L"采集卡驱动长时间没有响应。请检查设备或重新插拔后在 F2 中刷新。");
        runQueuedProbe();
    }
    void status(const std::wstring& text){
        capui::Status s;s.message=text;ui.setStatus(s);
    }
    void select(const std::wstring& id,const std::wstring& profile){
        disconnect();
        options=config.load(id,profile.empty()?config.lastProfile(id):profile);
        if(auto notes=caps.sanitize(options.settings);!notes.empty())ui.presentMessage(L"部分效果在本机不可用，已关闭："+notes);
        ui.setOptions(options);
        formats.clear();formatsFor.clear();ui.setFormats({},L"");
        if(id.empty()){status(L"没有找到采集卡。接入后会自动重试，或按 F2 检查设备。");return;}
        status(L"正在读取 "+deviceName(id)+L" 的采集格式…");
        connectWhenReady=true;startFormatScan(id,options.formatKey);
    }
    void disconnect(){
        if(!engine)return;
        engine->stopRecording();engine->stop();openedPath.clear();
    }
    // Audio input for the capture path (Veyra's capture audio modes).
    int audioMode(const CaptureDevice& video,const CaptureDevice*& audio,std::wstring& note)const{
        audio=nullptr;
        switch(options.audio){
        case capui::kAudioOff:return veyra::source::kCaptureAudioDisabled;
        case capui::kAudioFromVideo:return veyra::source::kCaptureAudioFromVideoDevice;
        case capui::kAudioDevice:
            for(size_t k=0;k<devices.audio.size();++k)if(devices.audio[k].path==options.audioPath){audio=&devices.audio[k];return int(k);}
            note=L"上次选择的采集音频未连接，已关闭声音。请在 F2 → 设备与采集中重新选择。";
            return veyra::source::kCaptureAudioDisabled;
        default:break;
        }
        if(auto k=CaptureCardSource::recommendElgatoCaptureAudio(video.path,devices.video,devices.audio)){
            if(*k>=0&&size_t(*k)<devices.audio.size()){audio=&devices.audio[size_t(*k)];return *k;}
            return *k;
        }
        if(video.hasEmbeddedAudio)return veyra::source::kCaptureAudioFromVideoDevice;
        // A single DirectShow input sharing a distinctive word with the card's name.
        std::wstring lower=video.name;std::transform(lower.begin(),lower.end(),lower.begin(),::towlower);
        int match=-1;
        for(size_t k=0;k<devices.audio.size();++k){
            const auto& a=devices.audio[k];if(a.wasapi||a.virtualSpeaker)continue;
            std::wstring name=a.name;std::transform(name.begin(),name.end(),name.begin(),::towlower);
            bool shared=false;size_t start=0;
            while(start<lower.size()){
                size_t end=lower.find_first_of(L" ()-_",start);if(end==lower.npos)end=lower.size();
                auto word=lower.substr(start,end-start);start=end+1;
                if(word.size()>=4&&word!=L"video"&&word!=L"capture"&&word!=L"device"&&word!=L"audio"&&name.find(word)!=name.npos)shared=true;
            }
            if(shared){if(match>=0){match=-2;break;}match=int(k);}
        }
        if(match>=0){audio=&devices.audio[size_t(match)];return match;}
        note=L"未能自动匹配采集卡音频，请在 F2 → 设备与采集 → 采集音频中选择。";
        return veyra::source::kCaptureAudioDisabled;
    }
    veyra::engine::EnhancementSettings effectiveSettings(){
        auto s=options.settings;
        const unsigned cap=caps.fgMaxMultiplier(s.frameGenerationBackend,hints);
        if(s.multiplier>cap)s.multiplier=cap;
        if(s.frameGenerationBackend==veyra::engine::FrameGenerationBackend::Dlss&&s.multiplier==5)s.multiplier=4;
        if(auto notes=caps.sanitize(s);!notes.empty()&&notes!=lastWarning){lastWarning=notes;ui.presentMessage(L"以下效果在本机不可用，未启用："+notes);}
        return s;
    }
    void configureOutput(){
        veyra::sink::setPreferredRenderEndpoint(options.outputId);
        veyra::sink::setForceStereoDownmix(options.forceStereo);
        if(engine){engine->setVolume(options.volume,options.mute);engine->setCaptureAudioMonitoring(options.audio!=capui::kAudioOff);}
    }
    void connect(){
        if(options.deviceId.empty()||formatsFor!=options.deviceId)return;
        size_t index=0;const CaptureDevice* video=nullptr;
        for(size_t k=0;k<devices.video.size();++k)if(devices.video[k].path==options.deviceId){index=k;video=&devices.video[k];}
        if(!video){status(L"采集卡已断开。");return;}
        const CaptureFormat* format=options.formatKey.empty()?nullptr:veyra::source::selectCaptureFormat(formats,-1,options.formatKey);
        if(!options.formatKey.empty()&&!format)ui.presentMessage(L"此采集卡已没有上次选择的格式，已改用自动格式。");
        if(!format||!format->supported)format=automaticFormat(formats);
        if(!format){status(L"采集卡没有可用的视频格式。请检查驱动后在 F2 中刷新设备。");return;}
        const CaptureDevice* audio=nullptr;std::wstring audioNote;
        const int mode=audioMode(*video,audio,audioNote);
        if(!audioNote.empty())ui.presentMessage(audioNote);
        const unsigned color=veyra::source::captureColorOverride(options.colorSpace,options.colorRange);
        auto path=CaptureCardSource::makeCapturePath(unsigned(index),*video,format->index,mode,audio,color,0,format->key);
        if(path.empty()){status(L"无法生成采集连接参数。");return;}
        configureOutput();
        auto presentation=options.presentation;presentation.fullscreen=ui.fullscreen();
        engine->requestPresentation(presentation);
        engine->previewView({});
        const auto settings=effectiveSettings();
        engine->open(ui.videoHost(),path,veyra::engine::PlayerOptions::from(settings));
        facade->setPending(settings);lastApplied=settings;appliedValid=true;
        openedPath=path;
        persist();
        status(L"正在打开 "+video->name+L" · "+format->label);
    }
    void persist(){if(!options.deviceId.empty()&&!config.save(options))ui.presentMessage(L"配置未能保存，下次启动不会记忆。");}
    void apply(const Options& o){
        const bool differentDevice=o.deviceId!=options.deviceId;
        const bool reconnect=differentDevice||o.formatKey!=options.formatKey||o.audio!=options.audio||o.audioPath!=options.audioPath||
            o.colorSpace!=options.colorSpace||o.colorRange!=options.colorRange||
            o.settings.captureAudio!=options.settings.captureAudio||o.settings.captureBuffer!=options.settings.captureBuffer;
        const bool presentation=o.presentation!=options.presentation;
        options=o;persist();
        if(reconnect&&previewResult&&previewResult->request.device==options.deviceId){
            // The user selected all axes against this exact device's preview
            // list. Adopt it with the request, rather than reload a profile and
            // lose the selected resolution/frame rate on the device switch.
            formats=std::move(previewResult->formats);formatsFor=options.deviceId;previewResult.reset();
            activeGeneration=++formatGeneration;formatQueued.reset();
        }else if(differentDevice){
            formats.clear();formatsFor.clear();
            activeGeneration=++formatGeneration;formatQueued.reset();
        }
        configureOutput();
        if(presentation&&engine){auto p=options.presentation;p.fullscreen=ui.fullscreen();engine->requestPresentation(p);}
        if(reconnect){
            disconnect();
            if(formatsFor==options.deviceId){connectWhenReady=false;connect();}
            else if(!options.deviceId.empty()){connectWhenReady=true;startFormatScan(options.deviceId,options.formatKey);}
            return;
        }
        const auto settings=effectiveSettings();
        if(facade&&(!appliedValid||settings!=lastApplied)){
            if(facade->applySettings(settings)){lastApplied=settings;appliedValid=true;}
            else{
                const auto why=facade->poll().snapshot.status;
                ui.presentMessage(L"引擎未接受这组设置"+(why.empty()?std::wstring():L"："+why));
            }
        }
    }
    // The engine rolls frame generation / NR back when a backend fails at run
    // time (Veyra's fgRollback). Adopt that so the dock and the next apply
    // reflect what actually runs instead of re-requesting the failed backend.
    void reconcile(){
        if(!appliedValid||facade->applying())return;
        const auto pending=facade->pendingSettings();
        auto& s=options.settings;bool changed=false;
        auto adopt=[&](auto& field,const auto& value){if(field!=value){field=value;changed=true;}};
        if(lastApplied.multiplier!=pending.multiplier||lastApplied.frameGenerationBackend!=pending.frameGenerationBackend||
           lastApplied.vfgQuality!=pending.vfgQuality||lastApplied.nr!=pending.nr||lastApplied.nrRuntime!=pending.nrRuntime){
            if(pending.multiplier>1)options.lastMultiplier=pending.multiplier;
            adopt(s.multiplier,pending.multiplier);adopt(s.frameGenerationBackend,pending.frameGenerationBackend);
            adopt(s.vfgQuality,pending.vfgQuality);adopt(s.nr,pending.nr);adopt(s.nrRuntime,pending.nrRuntime);
            lastApplied.multiplier=pending.multiplier;lastApplied.frameGenerationBackend=pending.frameGenerationBackend;
            lastApplied.vfgQuality=pending.vfgQuality;lastApplied.nr=pending.nr;lastApplied.nrRuntime=pending.nrRuntime;
        }
        if(changed){ui.setOptions(options);persist();}
    }
    bool chooseFolder(){
        auto path=pickFolder(GetLastActivePopup(ui.hwnd()));if(path.empty())return false;
        if(!localDir(path)){ui.presentMessage(L"请选择本地磁盘目录，不支持网络保存位置。");return false;}
        folder=path;bool stored=config.folder(path);
        ui.presentMessage((stored?L"保存目录：":L"保存目录（仅本次有效）：")+path);return true;
    }
    void snapshot(){
        if(!facade||!facade->last().running){ui.presentMessage(L"收到采集画面后才能截图");return;}
        if(!localDir(folder)&&!chooseFolder())return;
        pendingShot=folder+L"\\"+timestamp()+L".png";
        engine->saveFrame(pendingShot);
    }
    void toggleRecord(){
        if(engine->recordingSnapshot().active){engine->stopRecording();return;}
        if(!facade||!facade->last().running){ui.presentMessage(L"收到采集画面后才能录制");return;}
        if(!localDir(folder)&&!chooseFolder())return;
        veyra::engine::RecordingSettings r;r.directory=folder;r.audio=options.audio!=capui::kAudioOff;
        std::wstring error;
        if(!engine->requestRecording(r,error))ui.presentMessage(L"无法开始录制："+error);
        else ui.presentMessage(L"开始录制处理后的画面与声音");
    }
    std::wstring algorithmText(const veyra::engine::PlayerSnapshot& s)const{
        using namespace veyra::engine;
        const auto& a=s.applied;std::wstring out;
        auto add=[&](const std::wstring& x){if(!out.empty())out+=L" + ";out+=x;};
        if(a.videoDenoiseEnabled)add(L"视频降噪");
        if(s.nrActive)add(L"AI 降噪");
        if(a.antiAlias.enabled){const wchar_t* m[]={L"FXAA",L"SMAA",L"MLAA",L"DLAA"};add(m[std::min<size_t>(size_t(a.antiAlias.method),3)]);}
        if(s.srActive){
            std::wstring name=L"超分";
            for(const auto& c:capplayer::Capabilities::srChoices())if(c.quality==currentVideoSrQuality(a.videoSrQuality))name=c.label;
            add(name);
        }
        if(s.videoHdrActive)add(L"RTX 视频 HDR");
        if(s.fgActive){
            std::wstring name=L"补帧";
            for(const auto& c:capplayer::Capabilities::fgChoices())if(c.backend==a.frameGenerationBackend)name=c.label.substr(0,c.label.find(L" ·"));
            add(name+L" "+std::to_wstring(s.previewFgMultiplier?s.previewFgMultiplier:a.multiplier)+L"X");
        }
        if(a.color.enabled)add(L"色彩");
        return out;
    }
    std::wstring audioText(const veyra::engine::PlayerSnapshot& s)const{
        const auto& a=s.captureAudio;
        if(options.audio==capui::kAudioOff)return L"采集音频已关闭";
        if(!a.available)return s.running?L"未收到采集音频":L"";
        std::wstring t=a.running?L"正在监听采集音频":L"采集音频已连接";
        if(a.inputSampleRate)t+=std::format(L" · {} Hz · {} 声道",a.inputSampleRate,a.inputChannels);
        if(!a.inputBitstream.empty())t+=L" · "+a.inputBitstream+L" 已解码";
        if(a.compensationMs>0.5)t+=std::format(L" · 画面同步补偿 {:.0f} ms",a.compensationMs);
        return t;
    }
    void tick(){
        pollJobs();
        const auto now=GetTickCount64();
        if(now>=capsRefresh){capsRefresh=now+15000;caps.refresh();}
        if(!facade)return;
        const auto frame=facade->poll();
        const auto& s=frame.snapshot;
        reconcile();
        hints={s.fgCapabilityKnown,s.fgMultiFrameMax,s.xessMaxInterpolatedFrames,s.xessIntelNative,s.applied.frameGenerationBackend};
        const auto rec=engine->recordingSnapshot();
        capui::Status st;
        st.live=s.running&&s.capture&&!s.failed&&s.frames>0;
        st.srActive=s.srActive;st.flowActive=s.fgActive;st.nrActive=s.nrActive;st.recording=rec.active;
        st.fgMultiplier=s.fgActive?(s.previewFgMultiplier?s.previewFgMultiplier:s.applied.multiplier):0;
        st.sourceFps=s.captureFps;st.presentFps=s.submissionFps.value_or(s.fps);st.videoDelayMs=s.captureAgeMs;
        st.mode=s.sourceWidth?std::format(L"{} × {}",s.sourceWidth,s.sourceHeight):L"";
        if(s.nominalSourceFps>0)st.mode+=std::format(L" @ {:.2f}",s.nominalSourceFps);
        if(!s.sourceHdrLabel.empty())st.mode+=L" · "+s.sourceHdrLabel;
        st.algorithm=algorithmText(s);st.warning=s.backendWarning;
        st.message=s.status.empty()?L"正在连接采集卡…":s.status;
        st.audioMessage=audioText(s);st.deviceName=deviceName(options.deviceId);
        ui.setStatus(st);
        if(s.sourceDisplayAspect>0)ui.setAspect(s.sourceDisplayAspect);
        else if(s.sourceWidth&&s.sourceHeight)ui.setAspect(double(s.sourceWidth)/s.sourceHeight);
        if(!s.savedFramePath.empty()&&s.savedFramePath!=lastSaved){lastSaved=s.savedFramePath;ui.presentMessage(L"截图已保存："+lastSaved);}
        if(wasRecording&&!rec.active)ui.presentMessage(rec.failed?L"录制失败："+rec.error:L"录制已保存："+rec.path);
        else if(!rec.note.empty()&&rec.note!=lastRecordingNote)ui.presentMessage(rec.note);
        lastRecordingNote=rec.note;wasRecording=rec.active;
        if(!s.backendWarning.empty()&&s.backendWarning!=lastWarning){lastWarning=s.backendWarning;ui.presentMessage(s.backendWarning);}
        // Rescan for a newly attached card while nothing plays.
        if(!s.running&&s.transport!=veyra::engine::TransportState::Opening&&!probing()&&now>=nextScan){nextScan=now+5000;startDeviceScan();}
    }
    void action(Action act,const Options& requested){
        if(closing||!engine)return;
        const Options o=requested; // requested aliases the UI state
        switch(act){
            case Action::ApplyOptions:case Action::ToggleSuperResolution:case Action::ToggleFrameGeneration:
            case Action::ToggleMute:apply(o);break;
            case Action::PreviewDevice:{
                // Device/profile changes are drafts. Read the target profile
                // and its formats, but leave the running source untouched
                // until the settings form's Apply button is pressed.
                const auto id=o.deviceId.empty()?resolveDevice(L""):o.deviceId;
                previewDevice=id;previewResult.reset();
                previewGeneration=++formatGeneration;previewQueued.reset();
                Options p=config.load(id,o.profile.empty()?config.lastProfile(id):o.profile);
                if(p.deviceId==options.deviceId&&p.profile==options.profile)p=options;
                if(auto notes=caps.sanitize(p.settings);!notes.empty())ui.presentMessage(L"部分效果在本机不可用，已关闭："+notes);
                ui.setPreviewOptions(p);
                if(id.empty())ui.setFormatsFor(id,{},L"没有找到目标采集卡。");
                else if(id!=formatsFor||(!p.formatKey.empty()&&!veyra::source::selectCaptureFormat(formats,-1,p.formatKey)))
                    startFormatScan(id,p.formatKey,true);
                break;
            }
            case Action::EndSettingsPreview:
                previewDevice.reset();previewResult.reset();
                previewGeneration=++formatGeneration;previewQueued.reset();
                break;
            case Action::ToggleFullscreen:{auto p=options.presentation;p.fullscreen=ui.fullscreen();engine->requestPresentation(p);break;}
            case Action::Refresh:caps.refresh(true);ui.setCapabilities(&caps,&hints);
                if(previewDevice&&!previewDevice->empty())startFormatScan(*previewDevice,o.formatKey,true);
                else if(!options.deviceId.empty()){connectWhenReady=!engine->snapshot().running;startFormatScan(options.deviceId,options.formatKey);}
                startDeviceScan();break;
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
        closing=true;
        if(engine){engine->stopRecording();engine->stop();}
    }
public:
    ~Application(){shutdown();facade.reset();engine.reset();}
    int run(HINSTANCE instance){
        ui.setCallback([this](Action a,const Options& o){
            try{action(a,o);}catch(...){ui.presentMessage(L"操作失败：系统资源或设备不可用。");}
        });
        if(!ui.create(instance,L"CapPlayer · 采集卡播放器"))return 2;
        caps.refresh();capsRefresh=GetTickCount64()+15000;
        ui.setCapabilities(&caps,&hints);
        Devices outputs;
        for(const auto& e:veyra::sink::enumerateRenderEndpoints())outputs.emplace_back(e.id,e.name+(e.isDefault?L"（默认）":L""));
        ui.setAudioOutputs(outputs);
        // Veyra's default: realtime GPU scheduling priority for the presenter's device.
        veyra::gfx::requestGpuPriority(veyra::gfx::GpuPriority::Realtime);
        engine=std::make_unique<veyra::engine::EngineController>();
        facade=std::make_unique<veyra::ui::PlayerUiFacade>(*engine,config.dataDirectory());
        status(L"正在查找采集卡…");
        startDeviceScan();
        int exitCode=ui.run();shutdown();return exitCode;
    }
};
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,PWSTR,int){
    // Per-monitor DPI before creating ANY window, so the swap chain maps 1:1.
    auto setDpi=reinterpret_cast<decltype(&SetProcessDpiAwarenessContext)>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetProcessDpiAwarenessContext"));
    if(!setDpi||!setDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))SetProcessDPIAware();
    HRESULT co=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
    if(FAILED(co))return 2;
    int exitCode=1;
    try{app::Application player;exitCode=player.run(h);}
    catch(...){MessageBoxW(nullptr,L"无法初始化播放器。",L"CapPlayer",MB_OK|MB_ICONERROR);}
    CoUninitialize();return exitCode;
}
