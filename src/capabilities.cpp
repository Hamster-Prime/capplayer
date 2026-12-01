// Port of Veyra src/ui/bridge/Hardware.cpp (scanEffectCapabilities and the
// frame-generation menu rules) without Qt. GPL-3.0-only, as the original.
#include "capabilities.h"
#include "frame_generation.h"
#include "veyra/RuntimePaths.h"
#include "veyra/gfx/AmfFrcBackend.h"
#include "veyra/gfx/AmfVideoSrBackend.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/XessMfgUnlock.h"
#include "veyra/gfx/XessSrBackend.h"
#include "veyra/ngx/NvOfSession.h"
#include "veyra/pipeline/AmdNrProvider.h"
#include "veyra/pipeline/Rdna3NrBackend.h"
#include "veyra/pipeline/VfgBackend.h"
#include "veyra/pipeline/VfxSrBackend.h"
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwctype>
#include <filesystem>

namespace capplayer {
using namespace veyra;
using engine::FrameGenerationBackend;
namespace {
bool contains(const std::wstring& haystack,const wchar_t* needle){
    std::wstring a=haystack,b=needle;
    std::transform(a.begin(),a.end(),a.begin(),::towlower);std::transform(b.begin(),b.end(),b.begin(),::towlower);
    return a.find(b)!=a.npos;
}
bool fileExists(const std::filesystem::path& path){std::error_code ec;return std::filesystem::is_regular_file(path,ec);}
// The adapter the engine opens (gfx::D3D12DeviceContext): preferred LUID when
// set, else the first hardware D3D12 adapter in high-performance order.
bool engineAdapter(DXGI_ADAPTER_DESC1& out,Microsoft::WRL::ComPtr<ID3D12Device>& probeDevice,std::optional<uint64_t> probed){
    Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
    if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))return false;
    const uint64_t preferred=gfx::preferredAdapterLuid();
    for(int pass=preferred?0:1;pass<2;++pass)
        for(UINT i=0;;++i){
            Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
            if(FAILED(factory->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&adapter)))||!adapter)break;
            DXGI_ADAPTER_DESC1 d{};
            if(FAILED(adapter->GetDesc1(&d))||(d.Flags&DXGI_ADAPTER_FLAG_SOFTWARE))continue;
            const uint64_t luid=uint64_t(uint32_t(d.AdapterLuid.HighPart))<<32|d.AdapterLuid.LowPart;
            if(pass==0&&luid!=preferred)continue;
            // Don't construct another full device or OF handle on every timed
            // file refresh. A changed LUID or an explicit refresh reprobes.
            const auto hr=(probed&&luid==*probed)?D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_12_0,__uuidof(ID3D12Device),nullptr):
                D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&probeDevice));
            if(FAILED(hr))continue;
            out=d;return true;
        }
    return false;
}
const Capability kMissing{false,L"未知功能"};
}

void Capabilities::refresh(bool recheckDriver){
    using H=ui::HardwareEffect;
    caps_.clear();gpu_={};adapter_.clear();
    DXGI_ADAPTER_DESC1 d{};
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    if(recheckDriver)probedAdapter_.reset();
    if(engineAdapter(d,device,probedAdapter_)){
        adapter_=d.Description;
        gpu_.vendor=d.VendorId;gpu_.deviceId=d.DeviceId;
        gpu_.rtx=contains(adapter_,L"RTX");
        gpu_.blackwell=contains(adapter_,L"RTX 50")||contains(adapter_,L"Blackwell");
        gpu_.ada=contains(adapter_,L"RTX 40")||contains(adapter_,L"Ada");
        gpu_.ampere=contains(adapter_,L"GeForce RTX 30");
        gpu_.rx9000=contains(adapter_,L"RX 90");
        gpu_.rx7000=pipeline::amdNrProvider(d.VendorId,d.Description)==pipeline::AmdNrProvider::RedDukeRdna3;
    }else {
        probedAdapter_.reset();
        nvofDeviceSupported_=false;
        amdFlowSupported_=false;
    }
    const auto nr=runtime::localRuntimeDirectory();
    const auto data=runtime::localDataDirectory();
    const auto fsr=data/"amd/fidelityfx";
    const bool fsrLoader=fileExists(fsr/"amd_fidelityfx_loader_dx12.dll");
    auto add=[&](const std::string& id,H hardware,bool files,const wchar_t* requirement){
        const bool supported=ui::hardwareSupports(hardware,gpu_);
        caps_[id]={supported&&files,!supported?requirement:!files?L"未安装此功能的运行组件":L""};
    };
    // NR (DLSS NR runtimes), preinstalled by the local complete packages.
    add("nr2",H::NvidiaNrSf,fileExists(nr/"nr-ampere/nvngx_dlssnr.dll"),L"需要 NVIDIA RTX 显卡");
    add("nr3",H::NvidiaNr50,fileExists(nr/"nr-original/nvngx_dlssnr.dll"),L"需要 NVIDIA RTX 50 / Blackwell");
    const auto rdna3=(nr/"../amd-nr-rdna3").lexically_normal();
    const bool amdNrFiles=gpu_.rx7000?pipeline::Rdna3NrBackend::runtimeAvailable(rdna3):exists(nr/"../amd-nr/LmxxfNrRuntime.dll");
    add("nr4",H::AmdNr,amdNrFiles,L"需要 AMD RX 7000 / 9000");
    if(caps_["nr4"].available){
        wchar_t system[MAX_PATH]{};
        const bool hipMissing=gpu_.rx7000?!pipeline::Rdna3NrBackend::hipRuntimeAvailable():
            GetSystemDirectoryW(system,MAX_PATH)&&!fileExists(std::filesystem::path(system)/"amdhip64_7.dll")&&!GetModuleHandleW(L"amdhip64_7.dll");
        if(hipMissing)caps_["nr4"]={false,L"需要 AMD HIP 7 驱动运行组件"};
    }
    // Super resolution.
    add("sr0",H::Nvidia,fileExists(nr/"nvngx_dlss.dll"),L"需要 NVIDIA RTX 显卡");
    for(int i=1;i<=4;++i)add("sr"+std::to_string(i),H::Nvidia,fileExists(nr/"nvngx_vsr.dll"),L"需要 NVIDIA RTX 显卡");
    const bool vfxSr=pipeline::VfxSrBackend::runtimeAvailable(nr.wstring());
    for(int q:{16,17,18,19})add("sr"+std::to_string(q),H::Nvidia,vfxSr,L"需要 NVIDIA RTX 显卡");
    for(int q:{21,23})add("sr"+std::to_string(q),H::NvidiaAmpere,vfxSr,L"需要 NVIDIA RTX 30 及更新显卡");
    add("sr5",H::CrossVendor,fsrLoader&&fileExists(fsr/"amd_fidelityfx_upscaler_dx12.dll"),L"需要支持 DirectX 12 的硬件显卡");
    // XeSS SR needs file-playback motion vectors; Veyra never runs it on a live source.
    caps_["sr"+std::to_string(engine::kVideoSrXess)]={false,L"Intel XeSS 超分只用于视频文件，采集画面不可用"};
    const auto shaders=runtime::shaderDirectory();
    add("sr"+std::to_string(engine::kVideoSrNis),H::CrossVendor,fileExists(shaders/"NisSdr.dxil")&&fileExists(shaders/"NisHdr.dxil"),L"需要支持 DirectX 12 的硬件显卡");
    add("sr"+std::to_string(engine::kVideoSrAmf10),H::AmdFrc,gfx::AmfVideoSrBackend::available(),L"需要 AMD 显卡（驱动自带 AMF 运行库）");
    // Frame generation.
    add("dlss",H::Nvidia,fileExists(nr/"nvngx_dlssg.dll"),L"需要 NVIDIA RTX 显卡");
    add("dlssglite",H::Nvidia,fileExists(nr/"dlssg-lite/nvngx_dlssg.dll"),L"需要 NVIDIA RTX 显卡");
    if(!caps_["dlssglite"].available&&ui::hardwareSupports(H::Nvidia,gpu_))caps_["dlssglite"].reason=L"需要自行放入 runtime/experimental/dlssg-lite 运行库";
    add("vfg",H::Vfg,pipeline::VfgBackend::runtimeAvailable(nr.wstring()),L"需要 NVIDIA RTX 30 / 40 / 50（30 系为实验兼容）");
    add("xess",H::CrossVendor,fileExists(data/"intel/experimental/libxess_fg.dll")&&fileExists(data/"intel/experimental/libxell.dll"),L"需要支持 DirectX 12 的硬件显卡");
    add("amdfrc",H::AmdFrc,gfx::AmfFrcBackend::runtimeInstalled(),L"需要 AMD 显卡（驱动自带 AMF 运行库）");
    // Other effects.
    add("hdr",H::Nvidia,fileExists(nr/"nvngx_truehdr.dll"),L"需要 NVIDIA RTX 显卡");
    add("dlaa",H::Nvidia,fileExists(nr/"nvngx_dlss.dll"),L"需要 NVIDIA RTX 显卡");
    // Optical-flow backends are embedded; only the driver/device capabilities
    // remain runtime prerequisites.
    const uint64_t luid=uint64_t(uint32_t(d.AdapterLuid.HighPart))<<32|d.AdapterLuid.LowPart;
    if(device){
        nvofDeviceSupported_=gpu_.vendor==0x10DE&&ngx::NvOfSession::deviceSupported(device.Get());
        D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_2};
        D3D12_FEATURE_DATA_D3D12_OPTIONS1 waves{};
        amdFlowSupported_=SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL,&model,sizeof(model)))&&
            model.HighestShaderModel>=D3D_SHADER_MODEL_6_2&&
            SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1,&waves,sizeof(waves)))&&waves.WaveOps;
        probedAdapter_=luid;
    }
    caps_["flow0"]={gpu_.vendor==0x10DE&&nvofDeviceSupported_,
        gpu_.vendor!=0x10DE?L"需要支持光流的 NVIDIA 显卡":
        !nvofDeviceSupported_?L"NVOF 后端已内置；当前 NVIDIA 显卡或驱动未开放 Optical Flow 5 / D3D12":L""};
    add("flow1",H::CrossVendor,amdFlowSupported_,L"需要支持 DirectX 12 的硬件显卡");
    if(!caps_["flow1"].available&&ui::hardwareSupports(H::CrossVendor,gpu_))
        caps_["flow1"].reason=L"AMD 光流已内置；显卡和驱动需要支持 Shader Model 6.2 与 Wave Ops";
    add("flow2",H::CrossVendor,true,L"需要支持 DirectX 12 的硬件显卡");
    xessAudited_=gfx::XessMfgUnlock::providerIsAudited((data/L"intel"/L"experimental"/L"libxess_fg.dll").wstring());
}
const Capability& Capabilities::get(const std::string& id) const{
    auto it=caps_.find(id);return it==caps_.end()?kMissing:it->second;
}
const std::vector<Capabilities::FgChoice>& Capabilities::fgChoices(){
    static const std::vector<FgChoice> choices={
        {FrameGenerationBackend::Dlss,"dlss",L"DLSS 帧生成"},
        {FrameGenerationBackend::XeSS,"xess",L"Intel XeSS · 实验"},
        {FrameGenerationBackend::AmdFrc,"amdfrc",L"AMD FRC · 视频补帧 · 2X"},
        {FrameGenerationBackend::Vfg,"vfg",L"NVIDIA VFG"}};
    return choices;
}
std::string Capabilities::fgId(FrameGenerationBackend backend){
    for(const auto& c:fgChoices())if(c.backend==backend)return c.id;
    return {};
}
engine::FrameGenerationAvailability Capabilities::fgAvailability() const{
    return {available("dlss"),available("xess"),false,false,available("vfg"),false,available("amdfrc"),false};
}
unsigned Capabilities::fgMaxMultiplier(FrameGenerationBackend backend,const FgRuntimeHints& h) const{
    if(!supportedFrameGeneration(backend))return 1;
    if(backend==FrameGenerationBackend::Vfg)return 8;
    if(engine::twoXFrameGeneration(backend))return 2;
    if(backend==FrameGenerationBackend::XeSS){
        if(h.xessNative)return unsigned(std::clamp(h.xessMaxInterpolated+1,2,4));
        int cap=xessAudited_?4:2;
        if(h.xessMaxInterpolated>1)cap=std::max(cap,std::clamp(h.xessMaxInterpolated+1,2,4));
        return unsigned(cap);
    }
    if(h.appliedBackend==FrameGenerationBackend::Dlss&&h.capabilityKnown&&h.multiFrameMax>0)return unsigned(std::clamp(h.multiFrameMax+1,2,6));
    return 6;
}
const std::vector<Capabilities::SrChoice>& Capabilities::srChoices(){
    static const std::vector<SrChoice> choices={
        {0,L"DLSS 超分（DLSS SR）"},
        {1,L"RTX 视频超分 · 标准 · 低"},{2,L"RTX 视频超分 · 标准 · 中"},{3,L"RTX 视频超分 · 标准 · 高"},{4,L"RTX 视频超分 · 标准 · 超高"},
        {16,L"RTX 视频超分 · 高码率 · 低"},{17,L"RTX 视频超分 · 高码率 · 中"},{18,L"RTX 视频超分 · 高码率 · 高"},{19,L"RTX 视频超分 · 高码率 · 超高"},
        {21,L"RTX 视频超分 · 流媒体 · 中"},{23,L"RTX 视频超分 · 流媒体 · 超高"},
        {engine::kVideoSrFsr,L"AMD FSR 超分"},
        {engine::kVideoSrXess,L"Intel XeSS 超分（仅视频文件）"},
        {engine::kVideoSrNis,L"NVIDIA Image Scaling（NIS）"},
        {engine::kVideoSrAmf10,L"AMD VideoSR（AMF）"}};
    return choices;
}
std::wstring Capabilities::unavailableReason(const engine::EnhancementSettings& s) const{
    std::vector<std::string> requested;
    if(s.nr)requested.push_back("nr"+std::to_string(int(engine::currentNrRuntime(s.nrRuntime))));
    if(s.sr)requested.push_back("sr"+std::to_string(engine::currentVideoSrQuality(s.videoSrQuality)));
    if(s.sr&&s.dualSrEnabled)requested.push_back("sr"+std::to_string(engine::currentVideoSrQuality(s.dualSrQuality)));
    if(s.multiplier>1)requested.push_back(fgId(s.frameGenerationBackend));
    if(s.videoHdr.enabled)requested.push_back("hdr");
    if(s.antiAlias.enabled&&s.antiAlias.usesDlaa())requested.push_back("dlaa");
    for(const auto& id:requested){const auto& c=get(id);if(!c.available)return c.reason;}
    return {};
}
std::wstring Capabilities::sanitize(engine::EnhancementSettings& s) const{
    std::wstring notes;
    auto note=[&](const std::wstring& what,const Capability& c){if(!notes.empty())notes+=L"；";notes+=what+L"："+c.reason;};
    normalizeFrameGeneration(s);
    const auto saved=s.frameGenerationBackend;
    s.frameGenerationBackend=restoredFrameGeneration(saved,fgAvailability());
    if(s.frameGenerationBackend!=saved){
        const unsigned cap=fgMaxMultiplier(s.frameGenerationBackend,{});
        if(s.multiplier>cap)s.multiplier=cap;
    }
    if(s.multiplier>1&&!available(fgId(s.frameGenerationBackend))){note(L"补帧",get(fgId(s.frameGenerationBackend)));s.multiplier=1;}
    if(const unsigned cap=fgMaxMultiplier(s.frameGenerationBackend,{});s.multiplier>cap)s.multiplier=cap;
    if(s.frameGenerationBackend==FrameGenerationBackend::Dlss&&s.multiplier==5)s.multiplier=4;
    if(s.sr&&!available("sr"+std::to_string(engine::currentVideoSrQuality(s.videoSrQuality)))){
        note(L"超分",get("sr"+std::to_string(engine::currentVideoSrQuality(s.videoSrQuality))));s.sr=false;
    }
    // A second SR pass this card cannot run follows the base algorithm, or turns off.
    if(s.dualSrEnabled&&!available("sr"+std::to_string(engine::currentVideoSrQuality(s.dualSrQuality)))){
        if(available("sr"+std::to_string(engine::currentVideoSrQuality(s.videoSrQuality))))s.dualSrQuality=s.videoSrQuality;
        else s.dualSrEnabled=false;
    }
    if(s.dlssgLite&&!available("dlssglite"))s.dlssgLite=false;
    if(s.nr&&!available("nr"+std::to_string(int(engine::currentNrRuntime(s.nrRuntime))))){
        note(L"AI 降噪",get("nr"+std::to_string(int(engine::currentNrRuntime(s.nrRuntime)))));s.nr=false;
    }
    if(s.videoHdr.enabled&&!available("hdr")){note(L"RTX 视频 HDR",get("hdr"));s.videoHdr.enabled=false;}
    if(s.antiAlias.enabled&&s.antiAlias.usesDlaa()&&!available("dlaa")){note(L"DLAA",get("dlaa"));s.antiAlias.method=engine::AntiAliasMethod::Smaa;}
    if(s.opticalFlowBackend==engine::OpticalFlowBackend::Nvidia&&!available("flow0"))
        s.opticalFlowBackend=available("flow1")?engine::OpticalFlowBackend::AmdFidelityFx:engine::OpticalFlowBackend::GpuDis;
    if(s.opticalFlowBackend==engine::OpticalFlowBackend::AmdFidelityFx&&!available("flow1"))s.opticalFlowBackend=engine::OpticalFlowBackend::GpuDis;
    return notes;
}
}
