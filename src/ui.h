#pragma once
#include <windows.h>
#include "veyra/engine/EnhancementSettings.h"
#include "veyra/engine/PresentationSettings.h"
#include "veyra/source/CaptureFormatSelection.h"
#include <functional>
#include <string>
#include <vector>
#include <utility>

namespace capplayer { class Capabilities; struct FgRuntimeHints; }

namespace capui {

// Audio input choices besides an explicit device path.
constexpr int kAudioAuto=-100;      // match the capture card's own audio input
constexpr int kAudioOff=-1;         // veyra::source::kCaptureAudioDisabled
constexpr int kAudioFromVideo=-2;   // veyra::source::kCaptureAudioFromVideoDevice
constexpr int kAudioDevice=0;       // audioPath names a DirectShow / WASAPI input

// One device profile. The picture pipeline is Veyra's EnhancementSettings, as
// is; CapPlayer adds the capture connection and its own window preferences.
// All methods and callbacks run on the UI thread.
struct Options {
    std::wstring deviceId, profile=L"默认";        // deviceId: DirectShow device path
    std::wstring formatKey;                          // CaptureFormat::key; empty = automatic
    int audio=kAudioAuto; std::wstring audioPath;    // see kAudio*
    unsigned colorSpace=0, colorRange=0;             // 0 auto | 1 PQ 2 HLG 3 BT.709 ; 0 auto | 1 limited 2 full
    veyra::engine::EnhancementSettings settings;     // denoise / NR / AA / SR / FG / colour / sync
    veyra::engine::PresentationSettings presentation;
    unsigned lastMultiplier=2;                       // restored by the dock's 补帧 toggle
    float volume=.45f; bool mute=false;
    std::wstring outputId; bool forceStereo=false;   // render endpoint; empty = system default
    bool showOsd=true, persistentInfo=false;
};

struct Status {
    bool live=false, srActive=false, flowActive=false, nrActive=false, recording=false;
    unsigned fgMultiplier=0;
    double sourceFps=0, presentFps=0, videoDelayMs=0;
    std::wstring deviceName, mode, algorithm, message, audioMessage, warning;
};

enum class Action {
    ToggleSuperResolution, ToggleFrameGeneration, Snapshot, ToggleRecord,
    ToggleFullscreen, ToggleMute, OpenSettings,
    ApplyOptions, Close, Refresh, Tick, ChooseFolder, PreviewDevice, EndSettingsPreview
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
    void setCapabilities(const capplayer::Capabilities* caps, const capplayer::FgRuntimeHints* hints);
    void setOptions(const Options& o);
    // Update the modeless form's draft without changing playback or saved options.
    void setPreviewOptions(const Options& o);
    Options options() const { return options_; }
    void setStatus(const Status& s);
    void setDevices(const std::vector<std::pair<std::wstring,std::wstring>>& devices);
    void setFormats(const std::vector<veyra::source::CaptureFormat>& formats, const std::wstring& note);
    void setFormatsFor(const std::wstring& device, const std::vector<veyra::source::CaptureFormat>& formats, const std::wstring& note);
    void setAudioInputs(const std::vector<std::pair<std::wstring,std::wstring>>& inputs);
    void setAudioOutputs(const std::vector<std::pair<std::wstring,std::wstring>>& outputs);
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
    bool fullscreen_=false;
    WINDOWPLACEMENT restorePlacement_{sizeof(WINDOWPLACEMENT)};
    double aspect_=0;
    bool menuVisible_=false;
    void notify(Action a);
    void layout();
    void positionDock();
    void showMenu(bool show);
    void openSettings(int page=-1, bool floating=false, int focus=0);
    static LRESULT CALLBACK rootProc(HWND,UINT,WPARAM,LPARAM);
    static LRESULT CALLBACK panelProc(HWND,UINT,WPARAM,LPARAM);
    static LRESULT CALLBACK videoProc(HWND,UINT,WPARAM,LPARAM);
};

} // namespace capui
