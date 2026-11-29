#pragma once
#include <d3d11.h>
#include <memory>
#include "video_core.h"

namespace cap::detail {
class NisGpu {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    struct Output { ID3D11ShaderResourceView* srv; int width, height; };
    NisGpu();
    ~NisGpu();
    // Borrowed output valid until the next call. Input must be an unbound,
    // single-sample SDR texture with a level-zero view. Throws on failure.
    Output run(ID3D11Device*, ID3D11DeviceContext*, ID3D11ShaderResourceView*,
               int width, int height, Crop crop, double targetW, double targetH);
};
}
