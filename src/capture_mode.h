// Native mode selection for live playback; separate from MF so the exact
// production ranking can be regression-tested without a card.
#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <tuple>
#include <vector>

namespace cap {
enum class Scan { Unknown, Progressive, Interlaced, Mixed };
struct Mode { int index=-1, width=0, height=0; double fps=0; std::wstring format; Scan scan=Scan::Unknown; };
namespace detail {
inline int chromaPreference(const std::wstring& fmt){
    // Compare native transport, not the RGB32 buffer returned after MF's
    // conversion. 4:4:4 preserves colour transitions that 4:2:0 cannot.
    if(fmt==L"RGB32")return 6; // also avoids a format conversion
    if(fmt==L"RGB24"||fmt==L"ARGB32"||fmt==L"AYUV")return 5;
    if(fmt==L"YUY2"||fmt==L"UYVY"||fmt==L"YVYU"||fmt==L"P210"||fmt==L"P216")return 4;
    if(fmt==L"NV12"||fmt==L"I420"||fmt==L"YV12"||fmt==L"P010"||fmt==L"P016")return 3;
    if(fmt==L"MJPG")return 2;
    return 1;
}
inline auto modeRank(const Mode& m){
    const double area=double(m.width)*m.height, hd=1920.*1080;
    // Put NTSC-like 59.94/60 (and 29.97/30) in the same cadence class.
    // Keep the existing responsive 60p/1080p default; 4K or other modes
    // remain selectable by native index rather than being silently substituted.
    const auto cadence=std::lround(std::clamp(m.fps,0.,60.));
    const double fitness=cadence*100000.+std::min(area,hd)-std::max(0.,area-hd)*.25;
    const int scan=m.scan==Scan::Progressive?3:m.scan==Scan::Unknown?2:m.scan==Scan::Mixed?1:0;
    return std::make_tuple(fitness,scan,chromaPreference(m.format));
}
inline std::vector<Mode>::const_iterator selectMode(const std::vector<Mode>& modes,int index) {
    auto requested=std::find_if(modes.begin(),modes.end(),[&](const Mode& m){return m.index==index;});
    if(requested!=modes.end())return requested;
    return std::max_element(modes.begin(),modes.end(),[](const Mode& a,const Mode& b){return modeRank(a)<modeRank(b);});
}
}
}
