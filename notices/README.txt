CapPlayer 0.1.3 — binary build notices
The MinGW distribution statically links the GCC C++/exception runtime and the
MinGW-w64 CRT/winpthreads. The GCC Runtime Library Exception 3.1 is described
in GCC.txt (GPL text in GPL-3.txt). MinGW-w64.txt includes the relevant upstream
notices. The self-extractor and installer UI are built with NSIS (NSIS.txt).
See https://gcc.gnu.org/onlinedocs/libstdc++/manual/license.html
and https://www.mingw-w64.org/license/ .
Microsoft Windows system DLLs (MF/WIC/D3D11/WASAPI etc.) are system
prerequisites, not bundled redistributables. Neither installer includes
NVIDIA DLSS/NGX binaries or neural-rendering weights. AMD FSR 1 EASU/RCAS shader source from GPUOpen
is embedded in the executable (see AMD-FSR.txt). A local compile guard around an unused
PQ helper accommodates D3DCompiler; the FSR arithmetic is unchanged. The EdgeNet and FlowFuse model weights
are fitted by this project's shaders/train.py from synthetic data.

NVIDIA Image Scaling SDK 1.0.3 shaders and coefficient/configuration header
are embedded (MIT; see NVIDIA-NIS.txt). They are not DLSS or RTX Video.
The RIFE DirectML adapter uses ONNX Runtime C API headers (MIT;
see ONNX-Runtime.txt). The slim installer and source archive omit RIFE
weights and their runtime DLLs. The Windows x64 RIFE installer also
includes the Practical-RIFE 4.26 model exported by vs-mlrt (see
Practical-RIFE.txt), the ONNX Runtime 1.24.4 DirectML distribution
and Microsoft DirectML 1.15.4 for use with CapPlayer on Windows.
See runtime/rife-bundled/notices in that installation for the Microsoft
packages' licenses and third-party notices. DirectML is governed by
Microsoft's own terms, not the MIT license. For provenance and optional
manual installation, see docs/RIFE.md.
