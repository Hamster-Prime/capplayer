#include "config.h"
#include <algorithm>
#include <array>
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
        DWORD n=value;return k&&RegSetValueExW(k,field,0,REG_DWORD,(const BYTE*)&n,sizeof(n))==ERROR_SUCCESS;
    }
};
std::wstring hash(const std::wstring& s){
    uint64_t h=14695981039346656037ull;
    for(auto c:s){h^=c;h*=1099511628211ull;}
    wchar_t buf[17]{};std::swprintf(buf,17,L"%016llx",static_cast<unsigned long long>(h));return buf;
}
std::wstring deviceKey(const std::wstring& root,const std::wstring& id){return root+L"\\Devices\\"+hash(id);}
std::wstring profileName(std::wstring name){if(name.empty())return L"默认";name.resize(std::min<size_t>(name.size(),64));return name;}
}
std::wstring Config::lastDevice()const{return Key(root_).str(L"LastDevice");}
std::wstring Config::lastProfile(const std::wstring& id)const{
    Key k(deviceKey(root_,id));return profileName(k.str(L"Id")==id?k.str(L"LastProfile"):L"");
}
std::wstring Config::folder()const{return Key(root_).str(L"ExportFolder");}
bool Config::folder(const std::wstring& path)const{return Key(root_,true).put(L"ExportFolder",path);}
capui::Options Config::load(const std::wstring& id,std::wstring name)const{
    capui::Options o;o.deviceId=id;o.profile=profileName(std::move(name));
    Key k(deviceKey(root_,id)+L"\\"+hash(o.profile));
    if(k.str(L"Device")!=id||k.str(L"Name")!=o.profile)return o;
#define B(f) o.f=k.number(L## #f,o.f,0,1)!=0
#define N(f,lo,hi) o.f=k.number(L## #f,o.f,lo,hi)
#define F(f,lo,hi) o.f=k.number(L## #f,int(std::lround(o.f*1000)),lo,hi)/1000.f
    B(showOsd);B(persistentInfo);B(edgeAA);B(superResolution);B(frameGeneration);B(rife);B(autoCrop);B(original);B(integerScale);
    // 0.1.0 stored this field as "cover" while its default was true.  That
    // could trim source content when the viewport had a different aspect.
    // Never read that ambiguous legacy value: absence of
    // the new opt-in key intentionally means false.
    o.cover=k.number(L"AllowCoverCrop",0,0,1)!=0;
    B(exclusiveAudio);B(mute);B(leveling);B(nightMode);
    N(modeIndex,-1,2047);N(srQuality,1,capui::sr::Nis);N(targetFps,60,240);
    // The never-rendering DLSS experiment was removed; such a profile simply
    // has super resolution off (the UI then offers the vendor's default).
    if(o.srQuality==capui::sr::RetiredExperiment){o.superResolution=false;o.srQuality=capui::sr::EdgeBalanced;}
    if(o.targetFps!=60&&o.targetFps!=120&&o.targetFps!=144&&o.targetFps!=240)o.targetFps=120;
    N(cropLeft,-8192,8192);N(cropRight,-8192,8192);N(cropTop,-8192,8192);N(cropBottom,-8192,8192);
    N(audioDelayMs,-500,500);F(volume,0,1000);F(brightness,-500,500);F(contrast,500,2000);F(gamma,500,2000);
    o.inputId=k.str(L"inputId");o.outputId=k.str(L"outputId");
#undef B
#undef N
#undef F
    return o;
}
bool Config::save(const capui::Options& o)const{
    if(o.deviceId.empty())return false;
    auto d=deviceKey(root_,o.deviceId),n=profileName(o.profile);
    Key k(d+L"\\"+hash(n),true);
    bool ok=k.put(L"Device",o.deviceId)&&k.put(L"Name",n);
#define P(f) ok=k.put(L## #f,o.f)&&ok
#define F(f) ok=k.put(L## #f,int(std::lround(o.f*1000)))&&ok
    P(modeIndex);P(superResolution);P(srQuality);P(frameGeneration);P(rife);P(targetFps);P(showOsd);
    P(autoCrop);P(original);P(integerScale);P(edgeAA);P(persistentInfo);ok=k.put(L"AllowCoverCrop",o.cover?1:0)&&ok;
    P(cropLeft);P(cropRight);P(cropTop);P(cropBottom);
    F(brightness);F(contrast);F(gamma);P(inputId);P(outputId);P(exclusiveAudio);P(mute);
    P(leveling);P(nightMode);F(volume);P(audioDelayMs);
#undef P
#undef F
    Key dk(d,true);
    return ok&&dk.put(L"Id",o.deviceId)&&dk.put(L"LastProfile",n)&&Key(root_,true).put(L"LastDevice",o.deviceId);
}
}
