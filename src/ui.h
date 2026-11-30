#pragma once
#include <windows.h>
#include "sr_modes.h"
#include <functional>
#include <string>
#include <vector>
#include <utility>

namespace capui {

// Lightweight native Win32 shell. All methods and callbacks run on the UI thread.
struct Options {
    std::wstring deviceId, inputId, outputId, profile=L"默认";
    bool showOsd=true;
    // Keep the compact video telemetry visible even when the transient chrome
    // (title bar and dock) is hidden.  This is opt-in; the default remains a
    // completely unobstructed picture.
    bool persistentInfo=false;
    int modeIndex = -1;
    bool superResolution = false;
    int srQuality = sr::EdgeBalanced; // stored preference (includes non-rendering experiment)
    bool frameGeneration = false;
    bool rife = false; // optional local RIFE v4.26 / DirectML rather than FlowFuse
    int targetFps = 120;
    bool autoCrop = true;
    bool original = false;
    bool integerScale = false;
    bool edgeAA = false; // optional diagonal edge smoothing in native-pixel view
    // Keep the source fully visible by default.  "Cover" is an explicit opt-in
    // because cropping a dark/bright edge is destructive for a capture player.
    bool cover = false;
    int cropLeft=0, cropTop=0, cropRight=0, cropBottom=0;
    float brightness=0, contrast=1, gamma=1;
    bool exclusiveAudio=false, mute=false, leveling=false, nightMode=false;
    float volume=.45f;
    int audioDelayMs=0;
};

struct Status {
    bool live=false, srActive=false, flowActive=false, flowOverloaded=false, recording=false;
    bool rifeFallback=false; // FlowFuse is standing in for RIFE (reported, retryable)
    int targetFps=0; // interpolation output rate actually used (capped to the display)
    double sourceFps=0, presentFps=0, generatedFps=0, videoDelayMs=0;
    std::wstring deviceName, mode, algorithm, message, audioMessage;
};

enum class Action {
    ToggleSuperResolution, ToggleFrameGeneration, Snapshot, ToggleRecord,
    ToggleFullscreen, ToggleMute, OpenSettings, ShowDevices, SelectDevice,
    ApplyOptions, Close, Refresh, Tick, ChooseFolder, RetryFrameGeneration
};

class Window {
public:
    using Callback = std::function<void(Action, const Options&)>;
    Window();
    ~Window();
    Window(const Window&) = delete;
    // Register callback before create(). Callback is never invoked after destroy().
    void setCallback(Callback cb);
    bool create(HINSTANCE instance, const std::wstring& title=L"capplayer");
    int run();
    void destroy();
    HWND hwnd() const { return root_; }
    HWND videoHost() const { return video_; }
    void setAdapterVendor(unsigned vendor);
    void setOptions(const Options& o);
    Options options() const { return options_; }
    void setStatus(const Status& s);
    void setDevices(const std::vector<std::pair<std::wstring,std::wstring>>& devices);
    void setModes(const std::vector<std::pair<int,std::wstring>>& modes);
    void setAudioEndpoints(const std::vector<std::pair<std::wstring,std::wstring>>& inputs, const std::vector<std::pair<std::wstring,std::wstring>>& outputs);
    void setAspect(double aspect); // source/display aspect used by WM_SIZING; 0 disables lock
    void presentMessage(const std::wstring& text);
    void setFullscreen(bool enabled);
    bool fullscreen() const { return fullscreen_; }
private:
    struct Impl;
    Impl* impl_ = nullptr;
    HWND root_=nullptr, video_=nullptr, menu_=nullptr, osd_=nullptr, title_=nullptr, settings_=nullptr;
    HINSTANCE instance_=nullptr;
    Options options_{};
    Status status_{};
    Callback callback_;
    std::vector<std::pair<std::wstring,std::wstring>> devices_;
    unsigned vendor_=0;
    bool fullscreen_=false;
    WINDOWPLACEMENT restorePlacement_{sizeof(WINDOWPLACEMENT)};
    double aspect_=0;
    bool menuVisible_=false;
    void notify(Action a);
    void layout();
    void positionDock();
    void showMenu(bool show);
    void openSettings();
    static LRESULT CALLBACK rootProc(HWND,UINT,WPARAM,LPARAM);
    static LRESULT CALLBACK panelProc(HWND,UINT,WPARAM,LPARAM);
    static LRESULT CALLBACK videoProc(HWND,UINT,WPARAM,LPARAM);
};

} // namespace capui
