// Which enhancement backends this PC can run: hardware gate (adapter) plus the
// runtime files actually installed. Port of Veyra's Hardware.cpp capability
// scan without Qt. UI thread; cached until refresh() (file probes are cheap but
// not free, and a user may drop components in while the player runs).
#pragma once
#include "veyra/engine/EnhancementSettings.h"
#include "veyra/engine/FrameGenerationSelection.h"
#include "veyra/ui/EffectAvailability.h"
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace capplayer {
struct Capability { bool available=false; std::wstring reason; };
// Runtime facts reported by a running session (PlayerSnapshot).
struct FgRuntimeHints {
    bool capabilityKnown=false; int multiFrameMax=0; // DLSS
    int xessMaxInterpolated=0; bool xessNative=false;
    veyra::engine::FrameGenerationBackend appliedBackend=veyra::engine::FrameGenerationBackend::Dlss;
};

class Capabilities {
public:
    void refresh(bool recheckDriver=false);
    const Capability& get(const std::string& id) const;
    bool available(const std::string& id) const { return get(id).available; }
    const veyra::ui::EffectGpu& gpu() const { return gpu_; }
    std::wstring adapterName() const { return adapter_; }
    // Frame generation providers offered by CapPlayer.
    struct FgChoice { veyra::engine::FrameGenerationBackend backend; std::string id; std::wstring label; };
    static const std::vector<FgChoice>& fgChoices();
    static std::string fgId(veyra::engine::FrameGenerationBackend backend);
    veyra::engine::FrameGenerationAvailability fgAvailability() const;
    // Highest multiplier the selected backend offers (Veyra fgMaxMultiplier rules).
    unsigned fgMaxMultiplier(veyra::engine::FrameGenerationBackend backend,const FgRuntimeHints& hints) const;
    // Super resolution entries (videoSrQuality IDs) with labels.
    struct SrChoice { uint32_t quality; std::wstring label; };
    static const std::vector<SrChoice>& srChoices();
    // Effect id for a running request ("sr2", "nr2", "dlss", ...); first unavailable one with its reason.
    std::wstring unavailableReason(const veyra::engine::EnhancementSettings& settings) const;
    // Drop selections this machine cannot run (profile moved between GPUs).
    std::wstring sanitize(veyra::engine::EnhancementSettings& settings) const;
private:
    std::map<std::string,Capability> caps_;
    veyra::ui::EffectGpu gpu_{};
    std::wstring adapter_;
    bool xessAudited_=false;
    std::optional<uint64_t> probedAdapter_;
    bool nvofDeviceSupported_=false,amdFlowSupported_=false;
};
}
