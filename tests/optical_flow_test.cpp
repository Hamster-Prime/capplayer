// Offline validation of the embedded AMD FidelityFX optical-flow payload.
// This deliberately does not create a D3D12 device: it checks that every
// pass/variant has DXIL plus reflection linked into the static backend.
#include <bit> // SDK 1.1.4's ffx_util.h uses std::popcount.
#include <FidelityFX/host/ffx_interface.h>
#include <FidelityFX/host/ffx_opticalflow.h>
#include <FidelityFX/host/ffx_types.h>
#include <ffx_shader_blobs.h>
#include <opticalflow/ffx_opticalflow_private.h>
#include "veyra/ngx/NvOfSession.h"
#include <cstdio>
#include <cstring>

int main() {
    // A stub build would return LoadLibraryFailure even for this call. The
    // real NVOF backend validates arguments before touching a vendor driver.
    veyra::ngx::NvOfSession nvof;
    veyra::Status status = veyra::Status::Ok;
    if (nvof.initialize(nullptr, nullptr, nullptr, nullptr, nullptr, {}, status) ||
        status != veyra::Status::InvalidArgument) return 1;
    // Exercise the same accessor/flags used by the DX12 pipeline builder,
    // including both SDR and HDR input permutations.
    for (uint32_t options = 0; options < 8; ++options) {
        for (uint32_t pass = FFX_OPTICALFLOW_PASS_PREPARE_LUMA;
             pass < FFX_OPTICALFLOW_PASS_COUNT; ++pass) {
            FfxShaderBlob blob{};
            const auto error = ffxGetPermutationBlobByIndex(
                FFX_EFFECT_OPTICALFLOW, pass, FFX_BIND_COMPUTE_SHADER_STAGE,
                options, &blob);
            if (error != FFX_OK || blob.data == nullptr || blob.size < 16 ||
                std::memcmp(blob.data, "DXBC", 4) != 0 ||
                blob.uavTextureCount + blob.uavBufferCount == 0 ||
                (blob.cbvCount && (!blob.boundConstantBufferNames || !blob.boundConstantBufferNames[0]))) {
                std::fprintf(stderr, "missing AMD OF pass=%u options=%u error=%u size=%u\n",
                             pass, options, static_cast<unsigned>(error), blob.size);
                return 1;
            }
        }
        bool wave64 = false;
        if (ffxIsWave64(FFX_EFFECT_OPTICALFLOW, options, wave64) != FFX_OK ||
            wave64 != bool(options & OPTICALFLOW_SHADER_PERMUTATION_FORCE_WAVE64)) return 1;
    }
    std::puts("PASS: NVOF backend linked; embedded AMD OF passes, permutations and reflection");
    return 0;
}
