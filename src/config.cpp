#include "config.h"
#include "frame_generation.h"
#include "veyra/engine/PresetStore.h"
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>

namespace app {
namespace {
struct Key {
    HKEY k=nullptr;
    Key(const std::wstring& path,bool write=false) {
        if(write) RegCreateKeyExW(HKEY_CURRENT_USER,path.c_str(),0,nullptr,0,KEY_SET_VALUE,nullptr,&k,nullptr);
        else RegOpenKeyExW(HKEY_CURRENT_USER,path.c_str(),0,KEY_QUERY_VALUE,&k);
    }
    ~Key(){if(k)RegCloseKey(k);}
    Key(const Key&)=delete;
    std::wstring str(const wchar_t* field)const{
        DWORD type=0,size=0;
        if(!k||RegQueryValueExW(k,field,nullptr,&type,nullptr,&size)!=ERROR_SUCCESS||
           type!=REG_SZ||size<2||size>65536||size%sizeof(wchar_t))return {};
        std::wstring s(size/sizeof(wchar_t)+1,0);
        if(RegQueryValueExW(k,field,nullptr,&type,(BYTE*)s.data(),&size)!=ERROR_SUCCESS)return {};
        s.resize(wcslen(s.c_str()));return s;
    }
    int number(const wchar_t* field,int fallback,int lo,int hi)const{
        DWORD type=0,size=sizeof(LONG);LONG n=0;
        if(!k||RegQueryValueExW(k,field,nullptr,&type,(BYTE*)&n,&size)!=ERROR_SUCCESS||type!=REG_DWORD||size!=4)return fallback;
        return std::clamp<int>(n,lo,hi);
    }
    bool put(const wchar_t* field,const std::wstring& s){
        return k&&RegSetValueExW(k,field,0,REG_SZ,(const BYTE*)s.c_str(),DWORD((s.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
    }
    bool put(const wchar_t* field,int value){
        DWORD n=DWORD(value);return k&&RegSetValueExW(k,field,0,REG_DWORD,(const BYTE*)&n,sizeof(n))==ERROR_SUCCESS;
    }
};
std::wstring hash(const std::wstring& s){
    uint64_t h=14695981039346656037ull;
    for(auto c:s){h^=c;h*=1099511628211ull;}
    wchar_t buf[17]{};std::swprintf(buf,17,L"%016llx",static_cast<unsigned long long>(h));return buf;
}
std::wstring deviceKey(const std::wstring& root,const std::wstring& id){return root+L"\\Devices\\"+hash(id);}
std::wstring profileName(std::wstring name){if(name.empty())return L"默认";name.resize(std::min<size_t>(name.size(),64));return name;}
std::filesystem::path defaultData(){
    PWSTR local=nullptr;std::filesystem::path out;
    if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&local)))out=std::filesystem::path(local)/L"CapPlayer";
    CoTaskMemFree(local);
    return out;
}
constexpr wchar_t kPresetName[]=L"CapPlayer";
}
Config::Config(std::wstring root,std::filesystem::path data):root_(std::move(root)),data_(data.empty()?defaultData():std::move(data)){}
std::filesystem::path Config::presetFile(const std::wstring& id,const std::wstring& profile) const{
    return data_/L"profiles"/(hash(id)+L"-"+hash(profileName(profile))+L".presets");
}
std::wstring Config::lastDevice()const{return Key(root_).str(L"LastDevice");}
std::wstring Config::lastProfile(const std::wstring& id)const{
    Key k(deviceKey(root_,id));return profileName(k.str(L"Id")==id?k.str(L"LastProfile"):L"");
}
std::wstring Config::folder()const{return Key(root_).str(L"ExportFolder");}
bool Config::folder(const std::wstring& path)const{return Key(root_,true).put(L"ExportFolder",path);}

capui::Options Config::load(const std::wstring& id,std::wstring name)const{
    capui::Options o;o.deviceId=id;o.profile=profileName(std::move(name));
    // New profiles start with every effect off (Veyra defaults).
    if(id.empty())return o;
    Key k(deviceKey(root_,id)+L"\\"+hash(o.profile));
    if(k.str(L"Device")!=id||k.str(L"Name")!=o.profile)return o;
    o.formatKey=k.str(L"FormatKey");
    o.audio=k.number(L"Audio",capui::kAudioAuto,-100,0);o.audioPath=k.str(L"AudioPath");
    o.colorSpace=unsigned(k.number(L"ColorSpace",0,0,3));o.colorRange=unsigned(k.number(L"ColorRange",0,0,2));
    o.lastMultiplier=unsigned(k.number(L"LastMultiplier",2,2,8));
    o.volume=k.number(L"Volume",45,0,100)/100.f;o.mute=k.number(L"Mute",0,0,1)!=0;
    o.outputId=k.str(L"OutputId");o.forceStereo=k.number(L"ForceStereo",0,0,1)!=0;
    o.showOsd=k.number(L"ShowOsd",1,0,1)!=0;o.persistentInfo=k.number(L"PersistentInfo",0,0,1)!=0;
    auto& p=o.presentation;
    p.display=veyra::engine::DisplaySync(k.number(L"DisplaySync",int(p.display),0,2));
    p.outputRate=veyra::engine::OutputRateMode(k.number(L"OutputRate",int(p.outputRate),0,2));
    p.customFps=k.number(L"CustomFpsMilli",60000,1000,1000000)/1000.0;
    p.enabled=k.number(L"LowQueue",0,0,1)!=0;
    p.nvidiaLowLatency=veyra::engine::savedNvidiaLowLatency(k.number(L"LowLatency",0,0,2));
    p.variableRefresh=k.number(L"VariableRefresh",0,0,1)!=0;
    // Full picture settings through Veyra's codec; a missing or unreadable file keeps defaults.
    veyra::engine::PresetStore store(presetFile(id,o.profile));
    if(store.load())
        for(const auto& e:store.entries())if(e.name==kPresetName&&e.settings.validate().empty()){o.settings=e.settings;break;}
    // Fields Veyra keeps outside its preset codec (shell preferences / effect chain).
    auto& s=o.settings;
    auto milli=[&](const wchar_t* f,float v,int lo,int hi){return k.number(f,int(std::lround(v*1000)),lo,hi)/1000.f;};
    s.videoDenoiseEnabled=k.number(L"Denoise",0,0,1)!=0;
    s.videoDenoise.luma=milli(L"DenoiseLuma",s.videoDenoise.luma,0,1000);
    s.videoDenoise.chroma=milli(L"DenoiseChroma",s.videoDenoise.chroma,0,1000);
    auto& aa=s.antiAlias;
    aa.enabled=k.number(L"AaEnabled",0,0,1)!=0;
    aa.method=veyra::engine::AntiAliasMethod(k.number(L"AaMethod",int(aa.method),0,3));
    aa.quality=uint8_t(std::min<unsigned>(k.number(L"AaQuality",aa.quality,0,3),veyra::engine::antiAliasQualityCount(aa.method)-1));
    aa.mlaaThreshold=milli(L"AaMlaaThreshold",aa.mlaaThreshold,20,300);
    aa.mlaaStrength=milli(L"AaMlaaStrength",aa.mlaaStrength,0,1000);
    aa.temporal=aa.method==veyra::engine::AntiAliasMethod::Smaa?veyra::engine::AntiAliasTemporal(k.number(L"AaTemporal",0,0,2)):veyra::engine::AntiAliasTemporal::Off;
    s.fgAdaptive=k.number(L"FgAdaptive",s.fgAdaptive,0,1)!=0;
    s.pacingRepair=k.number(L"PacingRepair",s.pacingRepair,0,1)!=0;
    s.fgMotionRefine=k.number(L"FgMotionRefine",s.fgMotionRefine,0,1)!=0;
    s.hudLock=k.number(L"HudLock",s.hudLock,0,1)!=0;
    s.dlssgLite=k.number(L"DlssgLite",s.dlssgLite,0,1)!=0;
    s.vfgAutoRegulate=k.number(L"VfgAutoRegulate",s.vfgAutoRegulate,0,1)!=0;
    s.fgStrictAdmission=k.number(L"FgStrictAdmission",s.fgStrictAdmission,0,1)!=0;
    capplayer::normalizeFrameGeneration(s);
    return o;
}
bool Config::save(const capui::Options& o)const{
    if(o.deviceId.empty())return false;
    auto d=deviceKey(root_,o.deviceId),n=profileName(o.profile);
    Key k(d+L"\\"+hash(n),true);
    bool ok=k.put(L"Device",o.deviceId)&&k.put(L"Name",n);
    ok=k.put(L"FormatKey",o.formatKey)&&ok;ok=k.put(L"Audio",o.audio)&&ok;ok=k.put(L"AudioPath",o.audioPath)&&ok;
    ok=k.put(L"ColorSpace",int(o.colorSpace))&&ok;ok=k.put(L"ColorRange",int(o.colorRange))&&ok;
    ok=k.put(L"LastMultiplier",int(o.lastMultiplier))&&ok;
    ok=k.put(L"Volume",int(std::lround(o.volume*100)))&&ok;ok=k.put(L"Mute",o.mute?1:0)&&ok;
    ok=k.put(L"OutputId",o.outputId)&&ok;ok=k.put(L"ForceStereo",o.forceStereo?1:0)&&ok;
    ok=k.put(L"ShowOsd",o.showOsd?1:0)&&ok;ok=k.put(L"PersistentInfo",o.persistentInfo?1:0)&&ok;
    const auto& p=o.presentation;
    ok=k.put(L"DisplaySync",int(p.display))&&ok;ok=k.put(L"OutputRate",int(p.outputRate))&&ok;
    ok=k.put(L"CustomFpsMilli",int(std::lround(p.customFps*1000)))&&ok;ok=k.put(L"LowQueue",p.enabled?1:0)&&ok;ok=k.put(L"LowLatency",int(p.nvidiaLowLatency))&&ok;
    ok=k.put(L"VariableRefresh",p.variableRefresh?1:0)&&ok;
    const auto& s=o.settings;
    auto milli=[](float v){return int(std::lround(v*1000));};
    ok=k.put(L"Denoise",s.videoDenoiseEnabled?1:0)&&ok;
    ok=k.put(L"DenoiseLuma",milli(s.videoDenoise.luma))&&ok;ok=k.put(L"DenoiseChroma",milli(s.videoDenoise.chroma))&&ok;
    ok=k.put(L"AaEnabled",s.antiAlias.enabled?1:0)&&ok;ok=k.put(L"AaMethod",int(s.antiAlias.method))&&ok;
    ok=k.put(L"AaQuality",int(s.antiAlias.quality))&&ok;ok=k.put(L"AaMlaaThreshold",milli(s.antiAlias.mlaaThreshold))&&ok;
    ok=k.put(L"AaMlaaStrength",milli(s.antiAlias.mlaaStrength))&&ok;ok=k.put(L"AaTemporal",int(s.antiAlias.temporal))&&ok;
    ok=k.put(L"FgAdaptive",s.fgAdaptive?1:0)&&ok;ok=k.put(L"PacingRepair",s.pacingRepair?1:0)&&ok;
    ok=k.put(L"FgMotionRefine",s.fgMotionRefine?1:0)&&ok;ok=k.put(L"HudLock",s.hudLock?1:0)&&ok;
    ok=k.put(L"DlssgLite",s.dlssgLite?1:0)&&ok;ok=k.put(L"VfgAutoRegulate",s.vfgAutoRegulate?1:0)&&ok;
    ok=k.put(L"FgStrictAdmission",s.fgStrictAdmission?1:0)&&ok;
    // The device/profile pointers are written even if the preset file cannot be.
    Key dk(d,true);
    ok=dk.put(L"Id",o.deviceId)&&dk.put(L"LastProfile",n)&&Key(root_,true).put(L"LastDevice",o.deviceId)&&ok;
    std::error_code ec;std::filesystem::create_directories(presetFile(o.deviceId,n).parent_path(),ec);
    veyra::engine::PresetStore store(presetFile(o.deviceId,n));
    store.load();
    auto settings=o.settings;
    capplayer::normalizeFrameGeneration(settings);
    return store.put(kPresetName,settings,true)&&ok;
}
}
