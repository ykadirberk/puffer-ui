# Optional SlangRHI renderer (D3D12 / Vulkan / D3D11 / Metal / WGPU / CPU).
# Independent of the default SDL_Renderer and native Vulkan targets unless both
# PUFFERUI_WITH_VULKAN and PUFFERUI_WITH_SLANG_RHI are enabled (which also
# provides `pufferui::multi` for apps that switch across all three renderers).
if(PUFFERUI_WITH_SLANG_RHI)
  set(_pui_wgpu_default OFF)
  if(EMSCRIPTEN)
    set(_pui_wgpu_default ON)
  endif()
  option(PUFFERUI_SLANG_RHI_WGPU "Enable SlangRHI WebGPU backend (ON by default for Emscripten)" ${_pui_wgpu_default})

  if(NOT EMSCRIPTEN)
    set(SLANG_RHI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(SLANG_RHI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(SLANG_RHI_BUILD_TESTS_WITH_GLFW OFF CACHE BOOL "" FORCE)
    set(SLANG_RHI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SLANG_RHI_INSTALL OFF CACHE BOOL "" FORCE)
    set(SLANG_RHI_ENABLE_CUDA OFF CACHE BOOL "" FORCE)
    set(SLANG_RHI_ENABLE_OPTIX OFF CACHE BOOL "" FORCE)
    set(SLANG_RHI_ENABLE_NVAPI OFF CACHE BOOL "" FORCE)
    set(SLANG_RHI_ENABLE_WGPU ${PUFFERUI_SLANG_RHI_WGPU} CACHE BOOL "" FORCE)
    set(SLANG_RHI_ENABLE_CPU OFF CACHE BOOL "" FORCE)
    set(SLANG_RHI_ENABLE_AFTERMATH OFF CACHE BOOL "" FORCE)
    set(SLANG_RHI_BINARY_DIR "${CMAKE_BINARY_DIR}/$<CONFIGURATION>" CACHE PATH "" FORCE)

    set(_pui_rhi_local "${CMAKE_CURRENT_SOURCE_DIR}/out/deps/slang-rhi-src")
    if(EXISTS "${_pui_rhi_local}/CMakeLists.txt")
      message(STATUS "PufferUI: using local SlangRHI source at ${_pui_rhi_local}")
      add_subdirectory("${_pui_rhi_local}" "${CMAKE_BINARY_DIR}/_deps/pufferui_slang_rhi-build" EXCLUDE_FROM_ALL)
    else()
      include(FetchContent)
      FetchContent_Declare(pufferui_slang_rhi
        GIT_REPOSITORY https://github.com/shader-slang/slang-rhi.git
        GIT_TAG 3cee449353151df9b8c914922dc1713ad69bda6b
        GIT_SHALLOW TRUE)
      FetchContent_MakeAvailable(pufferui_slang_rhi)
    endif()
  else()
    message(STATUS "PufferUI: Emscripten WebGPU uses precompiled WGSL (slang_rhi_webgpu.inl; no libslang-compiler)")
  endif()

  if(PUFFERUI_WITH_SDL3)
    pui_add_library(pufferui_slang_rhi SDL3)
  else()
    pui_add_library(pufferui_slang_rhi)
  endif()
  target_compile_definitions(pufferui_slang_rhi PUBLIC PUFFERUI_ENABLE_SLANG_RHI)
  if(NOT EMSCRIPTEN)
    target_link_libraries(pufferui_slang_rhi PUBLIC slang-rhi slang)
  endif()
  if(PUFFERUI_WITH_HARFBUZZ)
    target_compile_definitions(pufferui_slang_rhi PUBLIC PUFFERUI_ENABLE_HARFBUZZ)
    target_link_libraries(pufferui_slang_rhi PUBLIC
      $<BUILD_INTERFACE:harfbuzz-gpu> $<INSTALL_INTERFACE:harfbuzz::harfbuzz-gpu>)
  endif()
  if(EMSCRIPTEN)
    target_compile_options(pufferui_slang_rhi PUBLIC "--use-port=emdawnwebgpu")
  elseif(TARGET slang-rhi-copy-files)
    add_dependencies(pufferui_slang_rhi slang-rhi-copy-files)
  endif()
  set_target_properties(pufferui_slang_rhi PROPERTIES EXPORT_NAME slang_rhi)
  add_library(pufferui::slang_rhi ALIAS pufferui_slang_rhi)

  if(PUFFERUI_WITH_VULKAN AND NOT EMSCRIPTEN)
    if(PUFFERUI_WITH_SDL3)
      pui_add_library(pufferui_multi SDL3)
    else()
      pui_add_library(pufferui_multi)
    endif()
    target_compile_definitions(pufferui_multi PUBLIC PUFFERUI_ENABLE_VULKAN PUFFERUI_ENABLE_SLANG_RHI)
    target_link_libraries(pufferui_multi PUBLIC Vulkan::Vulkan slang-rhi slang)
    if(PUFFERUI_WITH_HARFBUZZ)
      target_compile_definitions(pufferui_multi PUBLIC PUFFERUI_ENABLE_HARFBUZZ)
      target_link_libraries(pufferui_multi PUBLIC
        $<BUILD_INTERFACE:harfbuzz-gpu> $<INSTALL_INTERFACE:harfbuzz::harfbuzz-gpu>)
    endif()
    if(TARGET slang-rhi-copy-files)
      add_dependencies(pufferui_multi slang-rhi-copy-files)
    endif()
    add_library(pufferui::multi ALIAS pufferui_multi)
  endif()
endif()

# Configure an Emscripten WebAssembly executable with WebGPU (emdawnwebgpu),
# JSPI (for async WebGPU init + frame pacing), and preloaded bundled fonts.
function(pui_configure_web_exe name)
  if(NOT EMSCRIPTEN)
    return()
  endif()
  set(_shell "${CMAKE_CURRENT_SOURCE_DIR}/examples/web/index.html")
  set_target_properties(${name} PROPERTIES SUFFIX ".html")
  target_link_options(${name} PRIVATE
    "--use-port=emdawnwebgpu"
    "-sALLOW_MEMORY_GROWTH=1"
    "-sINITIAL_MEMORY=33554432"
    "-sJSPI"
    "SHELL:--shell-file \"${_shell}\""
    "SHELL:--preload-file \"${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/DejaVuSans.ttf@/assets/fonts/DejaVuSans.ttf\""
    "SHELL:--preload-file \"${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/DejaVuSans-Bold.ttf@/assets/fonts/DejaVuSans-Bold.ttf\""
    "SHELL:--preload-file \"${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/material@/assets/icons/material\""
  )
  set_property(TARGET ${name} APPEND PROPERTY LINK_DEPENDS "${_shell}")
endfunction()
