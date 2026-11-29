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
    void present(const VideoOptions& opt,Crop crop,double fraction, FramePtr* copy);
};
}
