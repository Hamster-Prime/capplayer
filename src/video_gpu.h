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
    };
    PresentInfo present(const VideoOptions& opt,Crop crop,double fraction, FramePtr* copy,
                        const Frame* inferred=nullptr);
};
}
