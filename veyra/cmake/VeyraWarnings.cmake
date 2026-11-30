# Strict warning policy for Veyra-owned targets only (Playbook section 5.3).
# Third-party headers are never compiled through this function.

function(veyra_apply_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE
      /W4 /permissive- /Zc:__cplusplus /Zc:preprocessor)
    # CapPlayer: clang-cl reports many MSVC-clean constructs; warnings stay visible but non-fatal.
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
      target_compile_options(${target} PRIVATE /WX)
    endif()
  else()
    message(FATAL_ERROR "Veyra V1 only supports MSVC on Windows x64")
  endif()
endfunction()
