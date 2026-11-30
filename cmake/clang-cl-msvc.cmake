# Cross-compile an MSVC-ABI Windows x64 build from Linux with clang-cl + lld-link.
# The Microsoft CRT and Windows SDK come from `xwin splat` (Microsoft licence
# accepted by the user). Usage:
#   cmake -S . -B build-msvc -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/clang-cl-msvc.cmake \
#         -DCMAKE_BUILD_TYPE=Release [-DCAPPLAYER_XWIN_ROOT=/opt/wintc/xwin-sdk]
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 10.0)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

set(CAPPLAYER_XWIN_ROOT "/opt/wintc/xwin-sdk" CACHE PATH "xwin splat output (crt/ and sdk/)")
set(CAPPLAYER_DXC "/opt/wintc/dxc/bin/dxc" CACHE FILEPATH "DirectX Shader Compiler (Linux build)")

find_program(CMAKE_C_COMPILER NAMES clang-cl clang-cl-19 REQUIRED)
find_program(CMAKE_CXX_COMPILER NAMES clang-cl clang-cl-19 REQUIRED)
find_program(CMAKE_LINKER NAMES lld-link lld-link-19 REQUIRED)
find_program(CMAKE_RC_COMPILER NAMES llvm-rc llvm-rc-19 REQUIRED)
find_program(CMAKE_MT NAMES llvm-mt llvm-mt-19 REQUIRED)
find_program(CMAKE_AR NAMES llvm-lib llvm-lib-19 REQUIRED)

set(CMAKE_C_COMPILER_TARGET x86_64-pc-windows-msvc)
set(CMAKE_CXX_COMPILER_TARGET x86_64-pc-windows-msvc)

set(_xwin_includes
  "${CAPPLAYER_XWIN_ROOT}/crt/include"
  "${CAPPLAYER_XWIN_ROOT}/sdk/include/ucrt"
  "${CAPPLAYER_XWIN_ROOT}/sdk/include/um"
  "${CAPPLAYER_XWIN_ROOT}/sdk/include/shared"
  "${CAPPLAYER_XWIN_ROOT}/sdk/include/winrt"
  "${CAPPLAYER_XWIN_ROOT}/sdk/include/cppwinrt")
# SSE4.2 is the Windows 11 CPU baseline. MSVC accepts SSE4 intrinsics without
# an /arch switch; clang needs the target feature enabled.
set(_xwin_flags "--target=x86_64-pc-windows-msvc -fuse-ld=lld-link -msse4.2")
foreach(dir IN LISTS _xwin_includes)
  string(APPEND _xwin_flags " /imsvc \"${dir}\"")
endforeach()
set(CMAKE_C_FLAGS_INIT "${_xwin_flags}")
set(CMAKE_CXX_FLAGS_INIT "${_xwin_flags}")
set(CMAKE_RC_FLAGS_INIT "-I \"${CAPPLAYER_XWIN_ROOT}/sdk/include/um\" -I \"${CAPPLAYER_XWIN_ROOT}/sdk/include/shared\"")

set(_xwin_libs
  "/libpath:${CAPPLAYER_XWIN_ROOT}/crt/lib/x86_64"
  "/libpath:${CAPPLAYER_XWIN_ROOT}/sdk/lib/um/x86_64"
  "/libpath:${CAPPLAYER_XWIN_ROOT}/sdk/lib/ucrt/x86_64")
string(JOIN " " _xwin_link ${_xwin_libs})
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_xwin_link}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_xwin_link}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_xwin_link}")

set(CMAKE_FIND_ROOT_PATH "${CAPPLAYER_XWIN_ROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
# Try-compile must not try to run Windows binaries on Linux.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
