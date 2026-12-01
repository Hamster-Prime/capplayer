#pragma once
#include "veyra/engine/FrameGenerationSelection.h"

namespace capplayer {
// The engine keeps its full preset vocabulary for compatibility. CapPlayer
// exposes and runs only these providers; old profiles must not revive removed
// ANR, FSR or DirectML RIFE frame generation.
constexpr bool supportedFrameGeneration(veyra::engine::FrameGenerationBackend backend) {
    using B=veyra::engine::FrameGenerationBackend;
    return backend==B::Dlss||backend==B::XeSS||backend==B::AmdFrc||backend==B::Vfg;
}
inline bool normalizeFrameGeneration(veyra::engine::EnhancementSettings& settings) {
    if(supportedFrameGeneration(settings.frameGenerationBackend))return false;
    settings.frameGenerationBackend=veyra::engine::FrameGenerationBackend::Dlss;
    settings.multiplier=1;
    return true;
}
// Only permitted providers participate in fallback. In particular, the
// upstream helper prefers FSR on AMD / Intel, which is no longer an option.
constexpr veyra::engine::FrameGenerationBackend restoredFrameGeneration(
    veyra::engine::FrameGenerationBackend saved, veyra::engine::FrameGenerationAvailability available) {
    using B=veyra::engine::FrameGenerationBackend;
    if(supportedFrameGeneration(saved)&&available.supports(saved))return saved;
    if(available.dlss)return B::Dlss;
    if(available.vfg)return B::Vfg;
    if(available.amdFrc)return B::AmdFrc;
    if(available.xess)return B::XeSS;
    return supportedFrameGeneration(saved)?saved:B::Dlss;
}
}
