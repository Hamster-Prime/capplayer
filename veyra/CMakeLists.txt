# CapPlayer build of the vendored Veyra engine subset (GPL-3.0-only).
# Mirrors the upstream target layout for the libraries CapPlayer uses; Qt/QML,
# streaming clients, beauty, tools and tests are not built. MSVC-ABI only
# (MSVC or the clang-cl cross toolchain in ../cmake/clang-cl-msvc.cmake).
cmake_minimum_required(VERSION 3.24)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(veyra_engine LANGUAGES C CXX)
endif()

set(VEYRA_TP "${CMAKE_CURRENT_SOURCE_DIR}/../third_party_local")
set(VEYRA_DLSS_SDK_ROOT "${VEYRA_TP}/nvidia/DLSS" CACHE PATH "NVIDIA DLSS SDK root")
set(VEYRA_NVOF_SDK_ROOT "${VEYRA_TP}/nvidia/Optical_Flow_SDK_5.0.7" CACHE PATH "NVIDIA Optical Flow SDK root (developer download)")
set(VEYRA_NVENC_HEADERS_ROOT "${VEYRA_TP}/nvidia/nv-codec-headers-13.0" CACHE PATH "nv-codec-headers n13.0.19.1")
set(VEYRA_XESS_ROOT "${VEYRA_TP}/intel/xess-3.0.2" CACHE PATH "Intel XeSS SDK 3.0.2")
set(VEYRA_AMF_SDK_ROOT "${VEYRA_TP}/amd/AMF-SDK-1.5.3/amf/public" CACHE PATH "AMD AMF SDK public tree")
set(VEYRA_FIDELITYFX2_ROOT "${VEYRA_TP}/amd/FidelityFX-SDK-2.3.0/Kits/FidelityFX" CACHE PATH "AMD FidelityFX SDK Kits/FidelityFX")
set(VEYRA_ORT_DML_ROOT "${VEYRA_TP}/ort-dml" CACHE PATH "ONNX Runtime DirectML + DirectML NuGet trees")
file(GLOB _veyra_ffmpeg_candidates "${VEYRA_TP}/ffmpeg/ffmpeg-*-win64-gpl-shared-*")
list(FILTER _veyra_ffmpeg_candidates EXCLUDE REGEX "\\.zip$")
list(SORT _veyra_ffmpeg_candidates ORDER DESCENDING)
list(GET _veyra_ffmpeg_candidates 0 _veyra_ffmpeg_default)
set(VEYRA_FFMPEG_ROOT "${_veyra_ffmpeg_default}" CACHE PATH "FFmpeg shared build (include/, lib/*.lib, bin/*.dll)")
option(VEYRA_ENABLE_D3D12_DEBUG "Enable D3D12 debug layer" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(VeyraWarnings)
include(VeyraShaders)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# --------------------------------------------------------------------- base
add_library(veyra_base STATIC
  src/base/Log.cpp
  src/base/PrivateFrameTrace.cpp
  src/base/NgxResult.cpp
  src/base/FileIdentity.cpp
  src/base/LauncherInstance.cpp
  src/base/InstanceWindow.cpp
  src/base/RuntimePaths.cpp
  src/base/NetworkHistory.cpp
  src/base/ThunkHook.cpp
  src/engine/ColorLut.cpp
  src/engine/ColorLookStore.cpp)
veyra_apply_warnings(veyra_base)
target_compile_options(veyra_base PUBLIC /utf-8)
target_compile_features(veyra_base PUBLIC cxx_std_20)
target_compile_definitions(veyra_base PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(veyra_base PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(veyra_base PUBLIC bcrypt wintrust crypt32 version)

# ---------------------------------------------------------------------- gfx
add_library(veyra_gfx STATIC
  src/gfx/GpuSchedulingPriority.cpp
  src/gfx/NvidiaVrrProfile.cpp
  src/gfx/D3D12DeviceContext.cpp
  src/gfx/CommandSlotRing.cpp
  src/gfx/PresentSink.cpp
  src/gfx/XessPresenter.cpp
  src/gfx/XessMfgUnlock.cpp
  src/gfx/XessPacing.cpp
  src/gfx/FsrFgPresenter.cpp
  src/gfx/AmfFrcBackend.cpp
  src/gfx/RifeDmlBackend.cpp
  src/gfx/AmfVideoSrBackend.cpp
  src/gfx/FsrSrBackend.cpp
  src/gfx/XessSrBackend.cpp)
veyra_apply_warnings(veyra_gfx)
target_compile_features(veyra_gfx PUBLIC cxx_std_20)
target_link_libraries(veyra_gfx PUBLIC veyra_base d3d12 dxgi dxguid)
if(EXISTS "${VEYRA_XESS_ROOT}/inc/xess_fg/xefg_swapchain_d3d12.h")
  target_include_directories(veyra_gfx PRIVATE "${VEYRA_XESS_ROOT}/inc")
  target_compile_definitions(veyra_gfx PRIVATE VEYRA_HAS_XESS=1)
endif()
if(EXISTS "${VEYRA_XESS_ROOT}/inc/xess/xess_d3d12.h")
  target_include_directories(veyra_gfx PRIVATE "${VEYRA_XESS_ROOT}/inc")
  target_compile_definitions(veyra_gfx PRIVATE VEYRA_HAS_XESS_SR=1)
endif()
if(EXISTS "${VEYRA_AMF_SDK_ROOT}/include/components/FRC.h")
  target_include_directories(veyra_gfx PRIVATE "${VEYRA_AMF_SDK_ROOT}/include")
  target_compile_definitions(veyra_gfx PRIVATE VEYRA_HAS_AMF=1)
  if(EXISTS "${VEYRA_AMF_SDK_ROOT}/include/components/HQScaler.h")
    target_compile_definitions(veyra_gfx PRIVATE VEYRA_HAS_AMF_HQ_SCALER=1)
  endif()
  target_link_libraries(veyra_gfx PRIVATE ole32)
endif()
if(EXISTS "${VEYRA_ORT_DML_ROOT}/ort/build/native/include/dml_provider_factory.h" AND EXISTS "${VEYRA_ORT_DML_ROOT}/dml/include/DirectML.h")
  target_include_directories(veyra_gfx PRIVATE "${VEYRA_ORT_DML_ROOT}/ort/build/native/include" "${VEYRA_ORT_DML_ROOT}/dml/include")
  target_compile_definitions(veyra_gfx PRIVATE VEYRA_HAS_RIFE_DML=1)
endif()
if(EXISTS "${VEYRA_FIDELITYFX2_ROOT}/framegeneration/include/dx12/ffx_api_framegeneration_dx12.h")
  set(VEYRA_FIDELITYFX2_INCLUDE_DIRS
    "${VEYRA_FIDELITYFX2_ROOT}/api/include"
    "${VEYRA_FIDELITYFX2_ROOT}/framegeneration/include"
    "${VEYRA_FIDELITYFX2_ROOT}/upscalers/include")
  target_include_directories(veyra_gfx PRIVATE ${VEYRA_FIDELITYFX2_INCLUDE_DIRS})
  target_compile_definitions(veyra_gfx PRIVATE VEYRA_HAS_FSR=1)
endif()
if(VEYRA_ENABLE_D3D12_DEBUG)
  target_compile_definitions(veyra_gfx PUBLIC VEYRA_D3D12_DEBUG=1)
endif()

add_library(veyra_parity STATIC src/parity/RenoDxParityCodec.cpp)
veyra_apply_warnings(veyra_parity)
target_compile_features(veyra_parity PUBLIC cxx_std_20)
target_link_libraries(veyra_parity PUBLIC veyra_base)

# ------------------------------------------------------------------ shaders
include(VeyraEngineShaders.cmake)

# ---------------------------------------------------------------------- ngx
add_library(veyra_ngx STATIC
  src/ngx/NgxCoreHost.cpp
  src/ngx/NgxCoreCache.cpp
  src/ngx/DlssNrRuntimeAdapter.cpp
  src/ngx/NvapiLifetime.cpp
  src/ngx/DlssSrBackend.cpp
  src/ngx/VideoSrBackend.cpp
  src/ngx/TrueHdrBackend.cpp
  src/ngx/AnrProvider.cpp
  src/ngx/DlssFgBackend.cpp
  src/ngx/FgCompatibilitySession.cpp
  src/ngx/compat/hde/hde64.c
  src/ngx/AdaMfgUnlock.cpp
  src/ngx/AmpereMfgUnlock.cpp
  src/ngx/MfgUnlockUtil.cpp
  src/ngx/NvapiArchSpoof.cpp
  src/ngx/DlssgTransfusion.cpp)
set_source_files_properties(src/ngx/compat/hde/hde64.c PROPERTIES LANGUAGE CXX)
veyra_apply_warnings(veyra_ngx)
target_compile_features(veyra_ngx PUBLIC cxx_std_20)
target_link_libraries(veyra_ngx PUBLIC veyra_base veyra_gfx d3d11)
target_include_directories(veyra_ngx PUBLIC "${VEYRA_DLSS_SDK_ROOT}/include")
target_link_libraries(veyra_ngx PRIVATE
  "$<IF:$<CONFIG:Debug>,${VEYRA_DLSS_SDK_ROOT}/lib/Windows_x86_64/x64/nvsdk_ngx_s_dbg.lib,${VEYRA_DLSS_SDK_ROOT}/lib/Windows_x86_64/x64/nvsdk_ngx_s.lib>")
target_compile_definitions(veyra_ngx PUBLIC
  VEYRA_EXPERIMENTAL_LOCAL_DLSSNR=1 VEYRA_HAS_NGX_CORE_CACHE=1 VEYRA_HAS_PAUSED_NR_RESIDUAL_REUSE=1)

# NVIDIA Optical Flow: real session with the 5.x SDK, otherwise an "unavailable" stub.
if(EXISTS "${VEYRA_NVOF_SDK_ROOT}/NvOFInterface/nvOpticalFlowD3D12.h")
  add_library(veyra_nvof STATIC src/ngx/NvOfSession.cpp)
  target_include_directories(veyra_nvof PUBLIC "${VEYRA_NVOF_SDK_ROOT}/NvOFInterface" "${VEYRA_NVOF_SDK_ROOT}/Common/NvOFBase")
  message(STATUS "NVIDIA Optical Flow SDK: ${VEYRA_NVOF_SDK_ROOT}")
else()
  add_library(veyra_nvof STATIC src/ngx/NvOfSessionUnavailable.cpp)
  message(STATUS "NVIDIA Optical Flow SDK not staged; NVOF guidance reports unavailable")
endif()
veyra_apply_warnings(veyra_nvof)
target_compile_features(veyra_nvof PUBLIC cxx_std_20)
target_include_directories(veyra_nvof PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(veyra_nvof PUBLIC veyra_base veyra_gfx)

# ------------------------------------------------------------------- FFmpeg
if(NOT EXISTS "${VEYRA_FFMPEG_ROOT}/include/libavutil/hwcontext_d3d12va.h")
  message(FATAL_ERROR "VEYRA_FFMPEG_ROOT must be an FFmpeg >= 7.1 shared build with D3D12VA headers")
endif()
set(FFMPEG_INCLUDE_DIRS "${VEYRA_FFMPEG_ROOT}/include")
set(FFMPEG_LIBRARY_DIRS "${VEYRA_FFMPEG_ROOT}/lib")
set(FFMPEG_LIBRARIES)
foreach(lib avformat avcodec avfilter swscale swresample avutil)
  list(APPEND FFMPEG_LIBRARIES "${VEYRA_FFMPEG_ROOT}/lib/${lib}.lib")
endforeach()

# ----------------------------------------------------------------- pipeline
add_library(veyra_pipeline STATIC
  src/pipeline/ResetCoordinator.cpp
  src/pipeline/ColorGradeTables.cpp
  src/pipeline/ColorGradeInstance.cpp
  src/pipeline/ColorDetailPass.cpp
  src/pipeline/AntiAliasPass.cpp
  src/pipeline/SmaaLookupTables.cpp
  src/pipeline/NrInstance.cpp
  src/pipeline/AmdHipPreflight.cpp
  src/pipeline/LmxxfNrBackend.cpp
  src/pipeline/Rdna3NrBackend.cpp
  src/pipeline/VfgBackend.cpp
  src/pipeline/VfgAmpereCompat.cpp
  src/pipeline/VfxSrBackend.cpp
  src/pipeline/EnhanceGraph.cpp
  src/pipeline/NisScaler.cpp
  src/pipeline/HudLock.cpp
  src/pipeline/SubtitleHold.cpp
  src/pipeline/HudProtect.cpp
  src/pipeline/NrTemporalPass.cpp
  src/pipeline/NrHoldPass.cpp
  src/pipeline/NrReusePass.cpp
  src/core/SceneCadenceAnalyzer.cpp
  src/guidance/ZeroGuidanceProvider.cpp
  src/guidance/AmdOpticalFlow.cpp
  src/guidance/GpuDisOpticalFlow.cpp
  third_party/gpu-dis/src/gpu/native_strict_dis_provider.cpp)
veyra_apply_warnings(veyra_pipeline)
target_compile_features(veyra_pipeline PUBLIC cxx_std_20)
target_compile_definitions(veyra_pipeline PUBLIC
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
target_include_directories(veyra_pipeline PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(veyra_pipeline PRIVATE ${FFMPEG_INCLUDE_DIRS} third_party/gpu-dis/src/gpu)
set(VEYRA_CUDA_DRIVER_INCLUDE_DIR "${VEYRA_TP}/nvidia/cuda-driver/include" CACHE PATH "CUDA driver headers for native VFG (never vendored)")
if(EXISTS "${VEYRA_CUDA_DRIVER_INCLUDE_DIR}/cuda.h")
  target_include_directories(veyra_pipeline PRIVATE "${VEYRA_CUDA_DRIVER_INCLUDE_DIR}")
  target_compile_definitions(veyra_pipeline PRIVATE VEYRA_HAVE_CUDA_DRIVER_HEADERS=1)
endif()
target_link_libraries(veyra_pipeline PUBLIC veyra_base veyra_gfx veyra_ngx veyra_nvof d3d12 dxgi dxguid d3dcompiler)
target_link_libraries(veyra_pipeline PRIVATE ${FFMPEG_LIBRARIES})
add_dependencies(veyra_pipeline veyra_shaders)

# -------------------------------------------------------------------- media
add_library(veyra_media STATIC
  src/media/FFmpegDemuxer.cpp
  src/media/DemuxSession.cpp
  src/media/FFmpegVideoDecoder.cpp
  src/media/FFmpegDeinterlacer.cpp
  src/media/FfmpegLog.cpp)
veyra_apply_warnings(veyra_media)
target_compile_features(veyra_media PUBLIC cxx_std_20)
target_compile_definitions(veyra_media PRIVATE VEYRA_ENABLE_DEINTERLACE=1)
target_include_directories(veyra_media PUBLIC ${FFMPEG_INCLUDE_DIRS})
target_link_libraries(veyra_media PUBLIC veyra_base veyra_gfx d3d11 bcrypt winhttp ${FFMPEG_LIBRARIES})

# -------------------------------------------------------------------- sinks
add_subdirectory(third_party/soundtouch EXCLUDE_FROM_ALL)
add_library(veyra_sinks STATIC
  src/sink/WasapiAudioSink.cpp
  src/sink/CaptureAudioSession.cpp
  src/sink/CaptureAudioDsp.cpp
  src/sink/BitstreamAudio.cpp
  src/sink/BitstreamAudioSink.cpp
  src/sink/HdmiBitstreamOutput.cpp
  src/sink/Iec61937Burst.cpp
  src/sink/ImageExportSink.cpp
  src/sink/NvencD3D12Encoder.cpp
  src/sink/NvencLiveEncoder.cpp
  src/sink/MfVideoEncoder.cpp
  src/sink/RecordingAudioTap.cpp
  src/sink/VideoEncoderFactory.cpp)
veyra_apply_warnings(veyra_sinks)
target_compile_features(veyra_sinks PRIVATE cxx_std_20)
target_compile_definitions(veyra_sinks PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
set_source_files_properties(src/sink/HdmiBitstreamOutput.cpp PROPERTIES COMPILE_DEFINITIONS VEYRA_HDMI_BITSTREAM_DIAGNOSTICS)
target_include_directories(veyra_sinks PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(veyra_sinks PRIVATE ${FFMPEG_INCLUDE_DIRS} "${VEYRA_NVENC_HEADERS_ROOT}/include")
target_link_libraries(veyra_sinks PUBLIC veyra_base veyra_gfx veyra_media ole32 windowscodecs mmdevapi avrt mfplat mfuuid mf)
target_link_libraries(veyra_sinks PRIVATE ${FFMPEG_LIBRARIES} veyra_soundtouch)
add_dependencies(veyra_sinks veyra_shaders)

# ------------------------------------------------------------------ sources
add_library(veyra_sources STATIC
  src/source/NativeCaptureSink.cpp
  src/source/MediaFileSource.cpp
  src/source/CaptureCardSource.cpp
  src/source/DeckLinkCapture.cpp
  src/source/DeckLinkDriver.cpp
  src/source/ElgatoHdrControl.cpp
  src/source/ScreenCaptureSource.cpp
  src/source/VirtualDesktop.cpp
  src/source/AverMediaAudioSwitch.cpp
  src/source/AverMediaVendorAudio.cpp
  src/source/AverMediaAudioCarrier.cpp
  src/source/CaptureCompressedDecoder.cpp
  src/source/WasapiAudioInput.cpp
  src/source/MagewellCapture.cpp)
veyra_apply_warnings(veyra_sources)
set_source_files_properties(src/source/DeckLinkDriver.cpp PROPERTIES COMPILE_DEFINITIONS VEYRA_HAS_DECKLINK=0)
target_compile_features(veyra_sources PRIVATE cxx_std_20)
target_compile_definitions(veyra_sources PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(veyra_sources PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(veyra_sources PUBLIC veyra_sinks veyra_pipeline veyra_media veyra_base)
target_link_libraries(veyra_sources PRIVATE ${FFMPEG_LIBRARIES} strmiids ole32 oleaut32 d3d12 dxgi cfgmgr32 d3d11 windowsapp dwmapi)

# ------------------------------------------------------------------- engine
set(VCAM_VENDOR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/obs_virtualcam")
add_library(veyra_virtualcam_transport STATIC
  "${VCAM_VENDOR}/ipc/shared-memory-queue.c" "${VCAM_VENDOR}/ipc/tiny-nv12-scale.c")
target_include_directories(veyra_virtualcam_transport PUBLIC "${VCAM_VENDOR}/ipc")
target_compile_definitions(veyra_virtualcam_transport PRIVATE UNICODE _UNICODE)

add_library(veyra_engine STATIC
  src/engine/EngineController.cpp src/engine/EngineWatchdog.cpp src/engine/CaptureDriverWorker.cpp
  src/engine/PreviewGpuSession.cpp src/engine/CaptureGraphPreparation.cpp src/engine/EngineControllerImage.cpp
  src/engine/PosterFrame.cpp src/engine/EffectChain.cpp src/engine/PresetLibrary.cpp src/ui/PlayerUiFacade.cpp
  src/engine/TiledImageProcessor.cpp src/engine/PresetStore.cpp src/engine/VideoPresenter.cpp
  src/engine/DisplayStateService.cpp src/engine/VideoExportJob.cpp src/engine/ExportStreams.cpp
  src/engine/ExportQueue.cpp src/engine/ExportJobManager.cpp src/engine/Subtitles.cpp
  src/engine/FgCompatibilityProbe.cpp src/engine/LiveRecorder.cpp src/engine/LiveScreenshot.cpp
  src/engine/ReplayBuffer.cpp src/engine/MicrophoneCapture.cpp
  src/engine/VirtualCamera.cpp src/virtualcam/CameraRegistration.cpp
  src/engine/ScreenText.cpp src/engine/ScreenTextCapture.cpp src/engine/ConsoleAimReadback.cpp)
target_compile_features(veyra_engine PUBLIC cxx_std_20)
target_compile_options(veyra_engine PRIVATE /utf-8)
target_compile_definitions(veyra_engine PUBLIC VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}" VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
target_include_directories(veyra_engine PRIVATE ${FFMPEG_INCLUDE_DIRS})
target_link_libraries(veyra_engine PUBLIC veyra_pipeline veyra_sources veyra_sinks veyra_ngx veyra_nvof veyra_virtualcam_transport advapi32)
target_link_libraries(veyra_engine PRIVATE windowsapp)

# Beauty node (default off; EnhanceGraph references it). Sources and shaders as upstream.
target_sources(veyra_pipeline PRIVATE
  src/beauty/OnnxLite.cpp src/beauty/TfliteLite.cpp src/beauty/YuNetGpu.cpp
  src/beauty/FaceMeshGpu.cpp src/beauty/FaceTracker.cpp src/pipeline/BeautyPass.cpp)
foreach(kernel Prep Stem Pointwise Depthwise Pool UpAdd Decode)
  string(TOLOWER "${kernel}" lower)
  veyra_add_compute_shader(veyra_shader_beauty_yunet_${lower} BeautyYuNet${kernel})
  add_dependencies(veyra_pipeline veyra_shader_beauty_yunet_${lower})
endforeach()
foreach(kernel Crop Conv Depthwise Pointwise Decode)
  string(TOLOWER "${kernel}" lower)
  veyra_add_compute_shader(veyra_shader_beauty_mesh_${lower} BeautyMesh${kernel})
  add_dependencies(veyra_pipeline veyra_shader_beauty_mesh_${lower})
endforeach()
foreach(stage Track Roi Stats Blur Apply)
  string(TOLOWER "${stage}" lower)
  veyra_add_compute_shader(veyra_shader_beauty_${lower} Beauty${stage})
  add_dependencies(veyra_pipeline veyra_shader_beauty_${lower})
endforeach()
