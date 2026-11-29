// Writes only to a unique disposable HKCU test subkey.
#include "config.h"
#include <cmath>
#include <cstdio>
#define CHECK(c) do { if(!(c)){std::fprintf(stderr,"config check failed at %d\n",__LINE__);return 1;} } while(0)
struct Sandbox {
    std::wstring key=L"Software\\CapPlayer.Test."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64());
    ~Sandbox(){RegDeleteTreeW(HKEY_CURRENT_USER,key.c_str());}
};
int main(){
    Sandbox temp;app::Config configs(temp.key);
    std::wstring card=L"\\\\?\\usb#VID_测试&AA]\\nested";auto o=configs.load(card,L"主机 / Switch");
    CHECK(!o.superResolution&&!o.frameGeneration&&o.profile==L"主机 / Switch");
    o.volume=.725f;o.modeIndex=5;o.nightMode=true;o.mute=true;o.inputId=L"端点|1";o.outputId=L"2";
    o.cropLeft=-7;o.gamma=.85f;o.superResolution=true;o.frameGeneration=true;o.targetFps=144;
    CHECK(configs.save(o));
    auto tv=configs.load(card,L"电视盒子");CHECK(!tv.superResolution&&!tv.nightMode&&tv.modeIndex==-1);
    CHECK(configs.save(tv));CHECK(configs.lastProfile(card)==tv.profile&&configs.lastDevice()==card);
    auto check=configs.load(card,o.profile);
    CHECK(check.frameGeneration&&check.superResolution&&check.targetFps==144&&check.cropLeft==-7&&check.mute);
    CHECK(check.nightMode&&check.modeIndex==5&&check.inputId==o.inputId&&check.outputId==o.outputId);
    CHECK(fabs(check.gamma-.85)<.001&&fabs(check.volume-.725)<.001);
    auto other=configs.load(L"Other",o.profile);CHECK(!other.mute&&!other.frameGeneration&&!other.superResolution);
    CHECK(configs.folder(L"D:\\我的录像")&&configs.folder()==L"D:\\我的录像");
    puts("PASS: independent device/source profiles, fresh defaults, Unicode and range round-trip");
}
