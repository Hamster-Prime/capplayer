# CapPlayer changes to vendored Veyra sources

- cmake/VeyraShaders.cmake: `veyra_find_dxc` uses `CAPPLAYER_DXC` (Linux DXC) when set.
- cmake/VeyraWarnings.cmake: `/WX` only for MSVC proper, not clang-cl cross builds.
- include/veyra/core/SceneCadenceAnalyzer.h: split the defaulted-Config constructor (clang rule on incomplete member initialisers).
- src/source/MediaFileSource.cpp: fall back to the NAL walk when the FFmpeg build lacks AV_PKT_DATA_HEVC_CONF.
- src/Ac3CarrierIntegrity.h copied (used by src/sink/HdmiBitstreamOutput.cpp).
- src/engine/EngineController.cpp: the RTX 30 frame-generation recovery warning no longer suggests a provider removed from CapPlayer.
- third_party/amd-optical-flow: AMD FidelityFX Optical Flow 1.1.4 optical-flow-only MIT subset with precompiled DXIL/reflection, linked into the engine; no AMD frame-generation runtime is included.
- third_party/nvof: NVIDIA Optical Flow 5.0 API headers; NvOfSession probes the selected D3D12 adapter and dynamically loads the driver-owned `nvofapi64.dll`, requesting the compiled API version.
