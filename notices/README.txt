CapPlayer 0.2.0 — licence and third-party notices

CapPlayer is free software under the GNU General Public License version 3
only (LICENSE.txt). Its picture and frame-generation engine is the Veyra
engine (https://github.com/Likely7/Veyra-NRVideo, GPL-3.0-only, commit
f8e88cd2), vendored in the source archive under veyra/. Veyra's own
third-party notices are in licenses/VEYRA-THIRD_PARTY_NOTICES.md. The
complete corresponding source is published as CapPlayer-0.2.0-source.zip.

Bundled runtimes (unmodified; each keeps its own licence in licenses/):
- FFmpeg 8.1.3 shared libraries, GPL build by BtbN FFmpeg-Builds
  (licenses/FFMPEG-LICENSE.txt). Source: https://github.com/BtbN/FFmpeg-Builds
- AMD FidelityFX SDK 2.3.0 upscaler and loader DLLs, AMD-signed.
- Intel XeSS SDK 3.0.2 (libxess, libxess_fg, libxell), Intel-signed.
- NVIDIA package only: DLSS SDK 310.9.16 (nvngx_dlss), DLSS-G 310.9.1
  (nvngx_dlssg), RTX Video SDK 1.1 (nvngx_vsr, nvngx_truehdr) and the NVIDIA
  Video Effects runtime for Video Frame Generation and VideoSuperRes, all
  NVIDIA-signed. NVIDIA software, AI-product and model terms apply
  (licenses/NVIDIA_*.txt/pdf, licenses/nvidia-vfg/).
- Magewell MWCapture SDK runtime (Pro Capture low-latency path).
- AMD FidelityFX Optical Flow 1.1.4 (optical-flow-only source subset and
  precompiled DXIL/reflection, statically linked; licenses/AMD-OPTICAL-FLOW-MIT.txt).
- Face detector models for the beauty node (OpenCV Zoo YuNet MIT,
  MediaPipe Apache-2.0).
- Microsoft Visual C++ runtime DLLs (app-local redistribution).

Local AI NR builds additionally preinstall the GPU-specific experimental NR
components (NVIDIA SF and original, or AMD lmxxf / RDNA3 via ZLUDA) and retain
their original terms. See licenses/AI-NR-LOCAL.txt and the exact identities in
runtime/component-manifest.json. These components are outside the source
archive and public release packages. AMD graphics/HIP drivers stay system-owned.

Not bundled: DLSS-G kernel patches, NVIDIA App OTA copies, ANR frame generation
and RIFE models. CapPlayer never downloads components.

NVIDIA Optical Flow is an API client built from the included MIT headers; its
`nvofapi64.dll` implementation remains part of the NVIDIA display driver and is
never copied by the installer.
The API headers retain their MIT notice in licenses/NVIDIA-OPTICAL-FLOW-MIT.txt;
Microsoft's MIT helper notices are retained with the AMD optical-flow notices.

Build-time only (not redistributed): NVIDIA DLSS SDK static NGX library,
nv-codec-headers, CUDA driver API headers, AMD AMF SDK headers, ONNX Runtime
and DirectML headers, Microsoft CRT/Windows SDK (via xwin), DXC.
