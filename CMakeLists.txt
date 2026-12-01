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
target_link_libraries(CapPlayer PRIVATE veyra_engine shell32 ole32 user32 gdi32 comctl32 advapi32 dwmapi)

# Link check of the whole engine without capture hardware or a GPU.
add_executable(capplayer_engine_link_probe tests/engine_link_probe.cpp)
target_link_libraries(capplayer_engine_link_probe PRIVATE veyra_engine)

include(CTest)
if(BUILD_TESTING)
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME stage_runtime COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/stage_runtime_test.py)
  endif()
  add_executable(capplayer_frame_generation_test tests/frame_generation_test.cpp)
  target_include_directories(capplayer_frame_generation_test PRIVATE src veyra/include)
  target_compile_options(capplayer_frame_generation_test PRIVATE /utf-8)
  add_test(NAME frame_generation COMMAND capplayer_frame_generation_test)

  # Validate all embedded AMD OF passes, shader permutations and reflection
  # through the actual SDK accessor without requiring a DirectX device.
  add_executable(capplayer_optical_flow_test tests/optical_flow_test.cpp)
  target_include_directories(capplayer_optical_flow_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/veyra/third_party/amd-optical-flow/src/backends/shared"
    "${CMAKE_CURRENT_SOURCE_DIR}/veyra/third_party/amd-optical-flow/src/components")
  target_link_libraries(capplayer_optical_flow_test PRIVATE veyra_nvof veyra_amd_of)
  add_test(NAME optical_flow COMMAND capplayer_optical_flow_test)

  # A real window/controls smoke test with synthetic device and format data;
  # does not create a GPU or capture session, or require vendor runtime DLLs.
  add_executable(capplayer_ui_smoke tests/ui_smoke_test.cpp src/ui.cpp src/capabilities.cpp)
  target_include_directories(capplayer_ui_smoke PRIVATE src)
  target_compile_options(capplayer_ui_smoke PRIVATE /utf-8)
  target_compile_definitions(capplayer_ui_smoke PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
  target_link_libraries(capplayer_ui_smoke PRIVATE veyra_engine shell32 ole32 user32 gdi32 comctl32 advapi32 dwmapi)
  add_test(NAME ui_smoke COMMAND capplayer_ui_smoke)
  set_tests_properties(ui_smoke PROPERTIES TIMEOUT 45)
endif()

# Stage a local install tree with the AI-denoise runtimes already in place.
# Set CAPPLAYER_LOCAL_AI_NR=OFF for redistributable vendor-only packages.
option(CAPPLAYER_LOCAL_AI_NR "Preinstall experimental AI NR runtimes for local use" ON)
set(CAPPLAYER_STAGE_GPU "nvidia" CACHE STRING "Runtime package to stage (nvidia or amd)")
set_property(CACHE CAPPLAYER_STAGE_GPU PROPERTY STRINGS nvidia amd)
set(CAPPLAYER_NR_STAGE_ARGS)
if(CAPPLAYER_LOCAL_AI_NR)
  list(APPEND CAPPLAYER_NR_STAGE_ARGS --local-ai-nr)
endif()
# Not part of the default build.
add_custom_target(stage
  COMMAND ${CMAKE_COMMAND} -E env python3 ${CMAKE_CURRENT_SOURCE_DIR}/packaging/stage_runtime.py
    --exe $<TARGET_FILE:CapPlayer> --shaders ${CMAKE_BINARY_DIR}/veyra/shaders
    --ffmpeg ${VEYRA_FFMPEG_ROOT} --third-party ${CMAKE_CURRENT_SOURCE_DIR}/third_party_local
    --out ${CMAKE_BINARY_DIR}/stage --gpu ${CAPPLAYER_STAGE_GPU} ${CAPPLAYER_NR_STAGE_ARGS}
  DEPENDS CapPlayer veyra_shaders
  VERBATIM)
