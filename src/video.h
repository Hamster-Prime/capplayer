#pragma once
#include <windows.h>
#include "capture_mode.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace cap {
struct Device { std::wstring id, name; };
struct Frame {
    int width=0, height=0; // BGRA, tightly packed, top row first
    int64_t timestamp=0;  // source clock, in 100 ns
    std::vector<uint8_t> pixels;
    bool discontinuity=false; // MF sample flag: never synthesize across this boundary
    double pixelAspect=1.0; // MF_MT_PIXEL_ASPECT_RATIO (sample width / height)
};
using FramePtr = std::shared_ptr<const Frame>;
struct VideoOptions {
    int sr=0; // 0 = off, 1 = balanced EdgeNet 2x, 2 = full model residual, 3 = AMD FSR1 EASU + RCAS, 5 = NVIDIA NIS
    int targetFps=0; // 0 = off, otherwise 60..240
    bool rife=false; // only used when targetFps > 0
    bool autoCrop=false, original=false, integerScale=false, cover=false, edgeAA=false;
    int left=0, top=0, right=0, bottom=0; // signed adjustments to detected crop
    float brightness=0, contrast=1, gamma=1; // [-.5,.5], [.5,2], [.5,2]
};
struct VideoStats {
    bool live=false, srActive=false, flowActive=false, flowOverloaded=false;
    int width=0,height=0,cropWidth=0,cropHeight=0,viewWidth=0,viewHeight=0;
    bool rifeActive=false;
    // RIFE could not keep up (or failed to load) and FlowFuse took over. This is
    // always reported, never a silent substitution; retry re-attempts RIFE.
    bool rifeFallback=false;
    std::wstring rifeError; // local runtime/model failure reported to the user
    // Interpolation target actually used: the request capped at the refresh
    // rate of the monitor showing the video. 0 when off.
    int targetFps=0, displayHz=0;
    // Real frames arrive as fast as the (capped) target: nothing to insert.
    bool flowNoHeadroom=false;
    bool native1to1=false, edgeAAActive=false;
    int runningSr=0; // the last successfully presented SR algorithm, not the requested option
    Scan inputScan=Scan::Unknown;
    double displayAspect=0;
    // frameAgeMs: selected content age at Present return; excludes source,
    // capture-card/driver buffering, compositor scanout and panel response.
    // holdMs: one real-frame look-ahead plus smoothed RIFE presentation
    // phase lag. Neither mere selection nor a failed RIFE session adds delay.
    double sourceFps=0, presentFps=0, generatedFps=0, holdMs=0, frameAgeMs=0;
    // Smoothed CPU submit/Present time for enhancement above latest
    // observed direct-mode baseline, excludes pair look-ahead and panel.
    double enhancementMs=0;
    std::wstring deviceId, deviceName, inputFormat, status;
};
// Host initializes COM and MFStartup on calling thread before enumeration/construction.
class VideoPipeline {
public:
    explicit VideoPipeline(HWND videoWindow);
    ~VideoPipeline();
    VideoPipeline(const VideoPipeline&)=delete;
    static std::vector<Device> devices();
    static std::vector<Mode> modes(const std::wstring& id);
    std::vector<Mode> availableModes() const;
    // Asynchronous. Empty id selects the first available device; a disconnected
    // explicit id reports failure instead of opening another camera.
    void start(const std::wstring& id={}, int modeIndex=-1);
    void stop();
    void options(const VideoOptions& value);
    // Clear a frame-generation overload / RIFE fallback and try again with the
    // current options (same effect as switching interpolation off and on).
    void retryFrameGeneration();
    VideoStats stats() const;
    // Invoked on capture thread before enhancement, must be non-blocking.
    void onRaw(std::function<void(FramePtr)> callback);
    // One-shot post-render readback, callback on render thread. Null result on failure.
    void snapshot(std::function<void(FramePtr)> callback);
    FramePtr latestRaw() const;
private:
    struct Impl;
    std::unique_ptr<Impl> p;
};
}
