# CapPlayer changes to vendored Veyra sources

- cmake/VeyraShaders.cmake: `veyra_find_dxc` uses `CAPPLAYER_DXC` (Linux DXC) when set.
- cmake/VeyraWarnings.cmake: `/WX` only for MSVC proper, not clang-cl cross builds.
- include/veyra/core/SceneCadenceAnalyzer.h: split the defaulted-Config constructor (clang rule on incomplete member initialisers).
- src/source/MediaFileSource.cpp: fall back to the NAL walk when the FFmpeg build lacks AV_PKT_DATA_HEVC_CONF.
- src/Ac3CarrierIntegrity.h copied (used by src/sink/HdmiBitstreamOutput.cpp).
