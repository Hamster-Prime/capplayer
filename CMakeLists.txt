cmake_minimum_required(VERSION 3.24)
project(CapPlayer VERSION 0.2.0 LANGUAGES C CXX)
# CapPlayer 0.2: a Win32 capture-card shell on the Veyra engine (GPL-3.0-only).
# MSVC ABI only: Visual Studio 2022, or the clang-cl cross toolchain in
# cmake/clang-cl-msvc.cmake. Vendor SDKs live in third_party_local/ (see README).
if(NOT WIN32 OR NOT MSVC)
  message(FATAL_ERROR "CapPlayer 0.2 builds with MSVC or clang-cl (cmake/clang-cl-msvc.cmake)")
endif()
enable_language(RC)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_subdirectory(veyra)

add_executable(CapPlayer WIN32
  src/main.cpp src/config.cpp src/ui.cpp src/capabilities.cpp
  packaging/capplayer.rc packaging/capplayer.manifest)
target_include_directories(CapPlayer PRIVATE src packaging)
target_compile_options(CapPlayer PRIVATE /utf-8)
target_compile_definitions(CapPlayer PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
if(TARGET veyra_nvof AND EXISTS "${VEYRA_NVOF_SDK_ROOT}/NvOFInterface/nvOpticalFlowD3D12.h")
  target_compile_definitions(CapPlayer PRIVATE CAPPLAYER_HAS_NVOF=1)
endif()
target_link_libraries(CapPlayer PRIVATE veyra_engine shell32 ole32 user32 gdi32 comctl32 advapi32 dwmapi)

# Link check of the whole engine without capture hardware or a GPU.
add_executable(capplayer_engine_link_probe tests/engine_link_probe.cpp)
target_link_libraries(capplayer_engine_link_probe PRIVATE veyra_engine)

# Staged install tree next to the build: exe, shaders, FFmpeg and the official
# vendor runtimes (see packaging/stage_runtime.py). Not part of the default build.
add_custom_target(stage
  COMMAND ${CMAKE_COMMAND} -E env python3 ${CMAKE_CURRENT_SOURCE_DIR}/packaging/stage_runtime.py
    --exe $<TARGET_FILE:CapPlayer> --shaders ${CMAKE_BINARY_DIR}/veyra/shaders
    --ffmpeg ${VEYRA_FFMPEG_ROOT} --third-party ${CMAKE_CURRENT_SOURCE_DIR}/third_party_local
    --out ${CMAKE_BINARY_DIR}/stage
  DEPENDS CapPlayer veyra_shaders
  VERBATIM)
