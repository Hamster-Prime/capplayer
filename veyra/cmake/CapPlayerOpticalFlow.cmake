# AMD FidelityFX 1.1.4 standalone optical flow. The MIT source subset and
# precompiled DXIL/reflection are vendored, so normal builds need no OF SDK,
# shader compiler or Wine. Only the optical-flow effect is linked.
set(CAPPLAYER_AMD_OF_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/amd-optical-flow")
set(_of "${CAPPLAYER_AMD_OF_ROOT}")
set(_of_generated "${_of}/shaders")
set(_of_headers)
option(CAPPLAYER_REBUILD_AMD_OF_SHADERS "Recompile the bundled optical-flow shaders using AMD FidelityFX_SC" OFF)
if(CAPPLAYER_REBUILD_AMD_OF_SHADERS)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(CAPPLAYER_FFX_SC_DIR "${VEYRA_TP}/amd/FidelityFX-SDK-1.1.4/sdk/tools/binary_store" CACHE PATH "Directory containing FidelityFX_SC.exe, dxcompiler.dll and dxil.dll (SDK 1.1.4)")
  set(_of_runner)
  if(CMAKE_CROSSCOMPILING)
    find_program(CAPPLAYER_WINE NAMES wine64 wine PATHS /usr/lib/wine REQUIRED)
    list(APPEND _of_runner --wine "${CAPPLAYER_WINE}")
  endif()
  set(_of_generated "${CMAKE_CURRENT_BINARY_DIR}/amd-optical-flow")
  file(GLOB_RECURSE _of_shader_includes CONFIGURE_DEPENDS "${_of}/include/FidelityFX/gpu/*.h")
  foreach(_pass prepare_luma compute_luminance_pyramid generate_scd_histogram compute_scd_divergence
                compute_optical_flow_advanced filter_optical_flow scale_optical_flow_advanced)
    set(_shader "ffx_opticalflow_${_pass}_pass")
    if(_pass MATCHES "optical_flow")
      string(APPEND _shader "_v5")
    endif()
    foreach(_variant default wave64 16bit wave64_16bit)
      set(_suffix "_${_variant}")
      if(_variant STREQUAL "default")
        set(_suffix "")
      endif()
      set(_header "${_of_generated}/${_shader}${_suffix}_permutations.h")
      add_custom_command(OUTPUT "${_header}"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../tools/compile_amd_optical_flow.py"
          --sdk "${_of}" --compiler-dir "${CAPPLAYER_FFX_SC_DIR}" --output "${_of_generated}"
          --shader "${_shader}" --variant "${_variant}" ${_of_runner}
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../tools/compile_amd_optical_flow.py"
          "${_of}/src/backends/dx12/shaders/opticalflow/${_shader}.hlsl" ${_of_shader_includes}
          "${CAPPLAYER_FFX_SC_DIR}/FidelityFX_SC.exe" "${CAPPLAYER_FFX_SC_DIR}/dxcompiler.dll" "${CAPPLAYER_FFX_SC_DIR}/dxil.dll"
        COMMENT "FidelityFX optical flow: ${_shader} ${_variant}" VERBATIM)
      list(APPEND _of_headers "${_header}")
    endforeach()
  endforeach()
endif()
add_library(veyra_amd_of STATIC
  "${_of}/src/components/opticalflow/ffx_opticalflow.cpp"
  "${_of}/src/shared/ffx_assert.cpp" "${_of}/src/shared/ffx_message.cpp"
  "${_of}/src/shared/ffx_object_management.cpp" "${_of}/src/shared/ffx_breadcrumbs_list.cpp"
  "${_of}/src/backends/dx12/ffx_dx12.cpp"
  "${_of}/src/backends/shared/ffx_shader_blobs.cpp"
  "${_of}/src/backends/shared/blob_accessors/ffx_opticalflow_shaderblobs.cpp" ${_of_headers})
target_compile_definitions(veyra_amd_of PUBLIC VEYRA_HAS_AMD_OF=1 PRIVATE FFX_OF UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_features(veyra_amd_of PRIVATE cxx_std_20)
# SDK 1.1.4 uses std::popcount in C++20 without including <bit> itself.
target_compile_options(veyra_amd_of PRIVATE /FIbit)
target_include_directories(veyra_amd_of SYSTEM PUBLIC "${_of}/include")
target_include_directories(veyra_amd_of PRIVATE "${_of}/src/shared" "${_of}/src/components"
  "${_of}/src/backends/shared" "${_of}/libs" "${_of_generated}")
target_link_libraries(veyra_amd_of PUBLIC d3d12 dxgi dxguid d3dcompiler)
message(STATUS "AMD FidelityFX optical flow embedded: ${_of}")
