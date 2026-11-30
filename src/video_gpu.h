#pragma once
#include "video.h"
#include "video_core.h"
namespace cap::detail {
class Gpu {
    struct Data;
    std::unique_ptr<Data> d;
public:
    explicit Gpu(HWND);
    ~Gpu();
    // Throws std::runtime_error on device failure. Compile enhancement shaders lazily.
    void upload(const Frame& frame);
    void clearHistory();
    bool pair() const;
    struct PresentInfo {
        double viewWidth=0, viewHeight=0;
        bool native1to1=false;
        bool srActive=false, edgeAAActive=false;
        double submitMs=0; // CPU time up to (excluding) Present: never counts vsync back-pressure
    };
    // inferredId != 0 identifies an unchanged RIFE result: skip re-uploading it.
    PresentInfo present(const VideoOptions& opt,Crop crop,double fraction, FramePtr* copy,
                        const Frame* inferred=nullptr,uint64_t inferredId=0);
    // GPU execution time of the newest *completed* FlowFuse frame, measured with
    // non-blocking timestamp queries. Each sample is returned once. False when
    // no new sample is ready or the driver offers no timestamp queries.
    bool takeFlowGpuMs(double& ms);
    bool gpuTiming() const;
};
}
