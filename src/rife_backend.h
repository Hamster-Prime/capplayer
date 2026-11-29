#pragma once
#include "video.h"
#include <memory>

namespace cap::detail {
// Optional synchronous inference. Construct and run on one inference worker;
// cancel() may be called concurrently, but never destroy while running.
class RifeBackend {
public:
    RifeBackend(); // throws std::runtime_error if a required local component is missing
    ~RifeBackend();
    RifeBackend(const RifeBackend&) = delete;
    RifeBackend& operator=(const RifeBackend&) = delete;
    FramePtr interpolate(const FramePtr& a, const FramePtr& b, double t);
    bool available() const noexcept;
    void cancel() noexcept; // sticky; create a new backend to resume
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
