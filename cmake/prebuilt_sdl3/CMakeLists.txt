cmake_minimum_required(VERSION 3.21)
project(PufferUIPrebuiltSDL3 LANGUAGES C CXX)

get_filename_component(PUI_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)

set(SDL_SHARED OFF CACHE BOOL "Build SDL shared library" FORCE)
set(SDL_STATIC ON CACHE BOOL "Build SDL static library" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "Build SDL test library" FORCE)
set(SDL_TESTS OFF CACHE BOOL "Build SDL tests" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "Build SDL examples" FORCE)
set(SDL_INSTALL ON CACHE BOOL "Install SDL" FORCE)

add_subdirectory("${PUI_ROOT}/vendored/SDL" "${CMAKE_CURRENT_BINARY_DIR}/sdl")
include("${PUI_ROOT}/cmake/PufferUISdlD3d11.cmake")
pui_sdl_d3d11_buffer_overlay()
