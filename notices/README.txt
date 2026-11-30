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
- AMD FidelityFX SDK 2.3.0 upscaler and frame-generation DLLs, AMD-signed.
- Intel XeSS SDK 3.0.2 (libxess, libxess_fg, libxell), Intel-signed.
- NVIDIA package only: DLSS SDK 310.9.16 (nvngx_dlss), DLSS-G 310.9.1
  (nvngx_dlssg), RTX Video SDK 1.1 (nvngx_vsr, nvngx_truehdr) and the NVIDIA
  Video Effects runtime for Video Frame Generation and VideoSuperRes, all
  NVIDIA-signed. NVIDIA software, AI-product and model terms apply
  (licenses/NVIDIA_*.txt/pdf, licenses/nvidia-vfg/).
- Magewell MWCapture SDK runtime (Pro Capture low-latency path).
- Face detector models for the beauty node (OpenCV Zoo YuNet MIT,
  MediaPipe Apache-2.0).
- Microsoft Visual C++ runtime DLLs (app-local redistribution).

Not bundled: community or modified NVIDIA runtimes (NR builds, DLSS-G kernel
patches, NVIDIA App OTA copies), AMD NR (lmxxf / RDNA3 via ZLUDA), ANR frame
generation and RIFE models. CapPlayer never downloads components; users who
choose to use them place the files themselves (see README).

Build-time only (not redistributed): NVIDIA DLSS SDK static NGX library,
nv-codec-headers, CUDA driver API headers, AMD AMF SDK headers, ONNX Runtime
and DirectML headers, Microsoft CRT/Windows SDK (via xwin), DXC.
