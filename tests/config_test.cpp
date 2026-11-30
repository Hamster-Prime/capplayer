// Writes only to a unique disposable HKCU test subkey.
#include "config.h"
#include <cmath>
#include <cstdio>
#define CHECK(c) do { if(!(c)){std::fprintf(stderr,"config check failed at %d\n",__LINE__);return 1;} } while(0)
struct Sandbox {
    std::wstring key=L"Software\\CapPlayer.Test."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64());
    ~Sandbox(){RegDeleteTreeW(HKEY_CURRENT_USER,key.c_str());}
};
// At this point the disposable registry contains just one device/profile.
// Locate it without duplicating the production hash or using a real HKCU key.
static std::wstring firstChild(const std::wstring& parent){
    HKEY h=nullptr;if(parent.empty()||RegOpenKeyExW(HKEY_CURRENT_USER,parent.c_str(),0,KEY_ENUMERATE_SUB_KEYS,&h)!=ERROR_SUCCESS)return {};
    wchar_t name[256]{};DWORD size=256;
    auto rc=RegEnumKeyExW(h,0,name,&size,nullptr,nullptr,nullptr,nullptr);
    RegCloseKey(h);return rc==ERROR_SUCCESS?parent+L"\\"+name:L"";
}
int main(){
    Sandbox temp;app::Config configs(temp.key);
    std::wstring card=L"\\\\?\\usb#VID_测试&AA]\\nested";auto o=configs.load(card,L"主机 / Switch");
    CHECK(!o.superResolution&&!o.frameGeneration&&!o.rife&&!o.cover&&!o.persistentInfo&&!o.edgeAA&&o.profile==L"主机 / Switch");
    o.volume=.725f;o.modeIndex=5;o.nightMode=true;o.mute=true;o.inputId=L"端点|1";o.outputId=L"2";
    o.cropLeft=-7;o.gamma=.85f;o.superResolution=true;o.frameGeneration=true;o.targetFps=144;o.rife=true;
    o.edgeAA=true;o.persistentInfo=true;o.srQuality=capui::sr::RetiredExperiment; // profile saved by <=0.1.3
    CHECK(configs.save(o));
    auto profilePath=firstChild(firstChild(temp.key+L"\\Devices"));CHECK(!profilePath.empty());
    // Reproduce an actual 0.1.0 profile: it wrote cover=1 even for users who
    // never touched the checkbox. Other profile fields must remain intact.
    DWORD legacy=1;CHECK(RegSetKeyValueW(HKEY_CURRENT_USER,profilePath.c_str(),L"cover",REG_DWORD,&legacy,sizeof(legacy))==ERROR_SUCCESS);
    CHECK(RegDeleteKeyValueW(HKEY_CURRENT_USER,profilePath.c_str(),L"AllowCoverCrop")==ERROR_SUCCESS);
    auto migrated=configs.load(card,o.profile);CHECK(!migrated.cover&&migrated.nightMode&&migrated.cropLeft==-7);
    migrated.cover=true;CHECK(configs.save(migrated));CHECK(configs.load(card,o.profile).cover);
    migrated.cover=false;CHECK(configs.save(migrated));CHECK(!configs.load(card,o.profile).cover);
    auto tv=configs.load(card,L"电视盒子");CHECK(!tv.superResolution&&!tv.nightMode&&tv.modeIndex==-1);
    CHECK(configs.save(tv));CHECK(configs.lastProfile(card)==tv.profile&&configs.lastDevice()==card);
    auto check=configs.load(card,o.profile);
    CHECK(check.frameGeneration&&check.rife&&!tv.rife&&check.targetFps==144&&check.cropLeft==-7&&check.mute);
    CHECK(check.nightMode&&check.modeIndex==5&&check.inputId==o.inputId&&check.outputId==o.outputId);
    // A legacy DLSS-experiment profile loads with super resolution off and never maps to a GPU pass.
    CHECK(!check.superResolution&&check.srQuality!=capui::sr::RetiredExperiment&&capui::sr::backend(check.superResolution,check.srQuality)==0);
    CHECK(check.edgeAA&&check.persistentInfo&&!tv.edgeAA&&!tv.persistentInfo);
    CHECK(fabs(check.gamma-.85)<.001&&fabs(check.volume-.725)<.001);
    check.srQuality=capui::sr::Nis;CHECK(configs.save(check));
    CHECK(configs.load(card,check.profile).srQuality==capui::sr::Nis);
    auto other=configs.load(L"Other",o.profile);CHECK(!other.mute&&!other.frameGeneration&&!other.superResolution);
    CHECK(configs.folder(L"D:\\我的录像")&&configs.folder()==L"D:\\我的录像");
    puts("PASS: independent profiles, legacy cover ignored, explicit opt-in persists, Unicode and range round-trip");
}
