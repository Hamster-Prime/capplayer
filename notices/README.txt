CapPlayer 0.1.1 — binary build notices
The MinGW distribution statically links the GCC C++/exception runtime and the
MinGW-w64 CRT/winpthreads. The GCC Runtime Library Exception 3.1 is described
in GCC.txt (GPL text in GPL-3.txt). MinGW-w64.txt includes the relevant upstream
notices. The self-extractor and installer UI are built with NSIS (NSIS.txt).
See https://gcc.gnu.org/onlinedocs/libstdc++/manual/license.html
and https://www.mingw-w64.org/license/ .
Microsoft Windows system DLLs (MF/WIC/D3D11/WASAPI etc.) are system
prerequisites, not bundled redistributables. The program does not include
NVIDIA/Intel/AMD SDK redistributables. The EdgeNet and FlowFuse model weights
are fitted by this project's shaders/train.py from synthetic data.
