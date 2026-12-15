# PufferUI distribution ({{PLATFORM}})

A self-contained drop of PufferUI: ready-to-run demo executables, the compiled
libraries, every header and every third-party file you need to link them into your
own application, and the licences.

* [1. Folder layout](#1-folder-layout)
* [2. Just run the demos](#2-just-run-the-demos)
* [3. Pick a renderer (what to link, what to ship)](#3-pick-a-renderer-what-to-link-what-to-ship)
* [4. Linking from your own project](#4-linking-from-your-own-project)
* [5. Files to ship next to your executable](#5-files-to-ship-next-to-your-executable)
* [6. Machine requirements](#6-machine-requirements)
* [7. Choosing the renderer at run time](#7-choosing-the-renderer-at-run-time)
* [8. Troubleshooting](#8-troubleshooting)
* [9. Rebuilding this package](#9-rebuilding-this-package)

## 1. Folder layout

```
README.md          this file
bin/               demo executables + the runtime files they need (see section 5)
  assets/          bundled fonts (DejaVu Sans); found next to the .exe automatically
  D3D12/           DirectX 12 Agility SDK runtime (D3D12Core.dll, d3d12SDKLayers.dll)
include/           put this on your include path
  pufferui/        pufferui.h, vulkan.h and impl/*.inl (the implementation slices)
  stb_truetype.h   font rasteriser used by the implementation
  deps/            headers of the third-party libraries the libs below were built with
    SDL3-prefix/   -> contains SDL3/ ; add this directory to the include path
    harfbuzz/      -> hb.h, hb-gpu.h ... ; add this directory to the include path
    slang/         -> slang.h ...
    slang-rhi/     -> slang-rhi.h ...
lib/               static libraries (see section 3 for which ones you need)
single_header/     pufferui.h: the whole library amalgamated into one header
src/               pufferui_impl.cpp: the single implementation translation unit
licenses/          PufferUI, HarfBuzz/Slug, SDL3, Slang and font notices
```

Everything in `lib/` is **static**. There is no `SDL3.dll`, `harfbuzz.dll` or
`pufferui.dll`: those are linked into the libraries / your executable.

## 2. Just run the demos

Everything in `bin/` runs by itself from any working directory; copy the folder
anywhere (the fonts in `bin/assets` are located relative to the executable).

| Executable | What it is |
| --- | --- |
| `pui_tut_backends.exe` | Backend Studio. Switch renderer live (SDL3 / native Vulkan / SlangRHI D3D12 / SlangRHI Vulkan) |
| `pui_showcase.exe` | Widget showcase on the SDL3 renderer |
| `pui_showcase_vulkan.exe` | The same showcase on the native Vulkan 1.3 renderer (HarfBuzz + Slug text) |
| `pui_demo.exe`, `pui_tour.exe`, `pui_counter.exe` | Smaller examples |

```
pui_tut_backends.exe --backend sdl3
pui_tut_backends.exe --backend vulkan
pui_tut_backends.exe --backend slang-d3d12
pui_tut_backends.exe --backend slang-vulkan
```

Every example also accepts `--help`, `--selftest` (offscreen, scripted input, asserts
zero violations) and `--screenshot FILE`.

## 3. Pick a renderer (what to link, what to ship)

PufferUI's core never talks to a GPU. One small interface (`render_device` +
`render_surface`) is implemented by three optional backends. Pick the library that
matches the renderers you want; each one already contains the PufferUI core.

| Library | Renderer(s) inside | Extra libs to link | Runtime files needed next to the exe | Defines (already baked into the headers via the lib, set them yourself when you compile `pufferui_impl.cpp`) |
| --- | --- | --- | --- | --- |
| `pufferui.lib` | none (headless / your own `render_device`) | none | none | none |
| `pufferui_sdl3.lib` | SDL3 `SDL_Renderer` (D3D11/Metal/OpenGL/software chosen by SDL) | `SDL3-static.lib` + Windows libs (below) | none | `PUFFERUI_ENABLE_SDL3` |
| `pufferui_vulkan.lib` | Native Vulkan 1.3 (own batching, analytic rounded rects, Slug GPU text, HarfBuzz shaping) | `harfbuzz-gpu.lib`, `harfbuzz.lib`, `SDL3-static.lib`, `vulkan-1.lib` from the Vulkan SDK | `vulkan-1.dll` (installed by the GPU driver) | `PUFFERUI_ENABLE_SDL3 PUFFERUI_ENABLE_VULKAN PUFFERUI_ENABLE_HARFBUZZ` |
| `pufferui_slang_rhi.lib` | SlangRHI: D3D12, Vulkan, D3D11 | `slang-rhi.lib`, `slang-rhi-d3d12ma.lib`, `slang-rhi-resources.lib`, `slang.lib`, `SDL3-static.lib` | the files in section 5.2 | `PUFFERUI_ENABLE_SDL3 PUFFERUI_ENABLE_SLANG_RHI` |
| `pufferui_multi.lib` | SDL3 + native Vulkan + SlangRHI in one binary (what Backend Studio uses) | union of the three rows above | union (section 5) | `PUFFERUI_ENABLE_SDL3 PUFFERUI_ENABLE_VULKAN PUFFERUI_ENABLE_SLANG_RHI PUFFERUI_ENABLE_HARFBUZZ` |

Windows system libraries needed by `SDL3-static.lib` and the SDL3 bootstrap
(`user32 gdi32 winmm imm32 ole32 oleaut32 version uuid advapi32 setupapi shell32
hid dinput8 kernel32`) plus the UI Automation adapter (`uiautomationcore comctl32`).
CMake adds them automatically when you use the package; with a hand-written
project file add them yourself.

Notes

* Do not mix libraries from different rows in one executable (for example
  `pufferui_sdl3.lib` together with `pufferui_vulkan.lib`): each already contains the
  whole PufferUI implementation. Use `pufferui_multi.lib` when you need several
  renderers.
* The native Vulkan renderer needs **Vulkan 1.3**. Building
  against it needs the Vulkan SDK headers (`vulkan/vulkan.h`) and `vulkan-1.lib`;
  *running* it needs only a driver that provides `vulkan-1.dll`.
* HarfBuzz is only used by the Vulkan renderer (shaping and Slug outlines). The
  SDL3-only and SlangRHI-only libraries do not link it.
* The libraries were built with MSVC (`/MD`, release CRT, `/std:c++20`) using
  **`/GL` off for the dependencies**, so they link with any recent Visual Studio.
  If you build a Debug configuration of your own app, rebuild this package with
  `--config Debug` or compile `pufferui_impl.cpp` yourself (section 4.3) so the CRT
  and `_ITERATOR_DEBUG_LEVEL` match.

## 4. Linking from your own project

### 4.1 CMake (hand-rolled imported targets)

```cmake
cmake_minimum_required(VERSION 3.20)
project(my_app CXX)
set(CMAKE_CXX_STANDARD 20)

set(PUI "C:/path/to/pufferui-dist")        # this folder

add_executable(my_app main.cpp)
target_include_directories(my_app PRIVATE
    ${PUI}/include                          # <pufferui/pufferui.h>
    ${PUI}/include/deps/SDL3-prefix         # <SDL3/SDL.h>
    ${PUI}/include/deps/harfbuzz)           # <hb.h>   (Vulkan renderer only)
target_compile_definitions(my_app PRIVATE
    PUFFERUI_ENABLE_SDL3 PUFFERUI_ENABLE_VULKAN PUFFERUI_ENABLE_HARFBUZZ
    PUFFERUI_ASSET_DIR="${PUI}/bin/assets")  # development default for the fonts
target_link_libraries(my_app PRIVATE
    ${PUI}/lib/pufferui_vulkan.lib
    ${PUI}/lib/harfbuzz-gpu.lib ${PUI}/lib/harfbuzz.lib
    ${PUI}/lib/SDL3-static.lib
    "$ENV{VULKAN_SDK}/Lib/vulkan-1.lib"
    user32 gdi32 winmm imm32 ole32 oleaut32 version uuid advapi32 setupapi shell32 hid dinput8
    uiautomationcore comctl32)
```

Replace the library list and defines with the row you picked in section 3
(`pufferui_sdl3.lib` needs only `SDL3-static.lib` and the system libraries).

Your sources include the header as `#include <pufferui/pufferui.h>`. Exactly **one**
translation unit of your program must provide the implementation, unless you use
one of the prebuilt libraries (which already contain it): the libraries expose the
API, so just include the header and link.

### 4.2 Visual Studio / MSBuild

* C/C++ ▸ General ▸ Additional Include Directories: `include`, `include\deps\SDL3-prefix`,
  and `include\deps\harfbuzz` for the Vulkan renderer.
* C/C++ ▸ Preprocessor: the defines of your row.
* C/C++ ▸ Language: C++20 (`/std:c++20`), Code Generation: `/MD` (Multi-threaded DLL).
* Linker ▸ Input ▸ Additional Dependencies: the libraries of your row plus the
  Windows libraries listed in section 3.

### 4.3 Single header / single translation unit (no prebuilt library)

When you cannot use the `.lib` files (different compiler, Debug CRT, another OS):

* **Amalgamated:** put `single_header/pufferui.h` on the include path. In exactly one
  `.cpp`: `#define PUFFERUI_IMPLEMENTATION` before including it. Everywhere else just
  include it.
* **Split:** compile `src/pufferui_impl.cpp` with `include/` on the include path
  (the `impl/*.inl` slices are included from `include/pufferui/pufferui.h`).

Then add the *same defines and the same third-party libraries* as the row you want
in section 3 (SDL3, HarfBuzz, SlangRHI, Vulkan). The third-party static libraries
in `lib/` are release builds for MSVC x64.

## 5. Files to ship next to your executable

### 5.1 Always

| File | Why |
| --- | --- |
| `assets/fonts/DejaVuSans.ttf` (+ `-Bold`, `-Oblique` if you use them) | Fonts are loaded from disk. The demos look in `<exe folder>/assets` first, then in the compile-time `PUFFERUI_ASSET_DIR`. Your own app can load any `.ttf` with `load_font(ctx, path)`. |
| Visual C++ runtime (`vcruntime140.dll`, `msvcp140.dll`, ...) | Installed by the "Microsoft Visual C++ Redistributable" for VS 2015-2022 (x64) when your target machine does not already have it. |

### 5.2 SlangRHI (`pufferui_slang_rhi` / `pufferui_multi`)

All of these live in `bin/` and must be **next to the executable** (same folder):

| File | Needed for |
| --- | --- |
| `slang.dll`, `slang-compiler.dll`, `slang-rt.dll` | shader compiler (always) |
| `slang-glslang.dll` | SPIR-V output, i.e. the Vulkan SlangRHI device |
| `dxcompiler.dll`, `dxil.dll` | DXIL output / signing, i.e. the D3D12 SlangRHI device (`dxil.dll` is mandatory; unsigned shaders are rejected) |
| `slang-llvm.dll` | only for CPU / host-callable targets. Safe to omit for GPU use; shipped for completeness |
| `WinPixEventRuntime.dll` | PIX markers; optional |
| `D3D12/D3D12Core.dll`, `D3D12/d3d12SDKLayers.dll` | DirectX 12 Agility SDK. The folder must be named `D3D12` and sit next to the exe. If missing, D3D12 falls back to the Windows inbox runtime and may be older. `d3d12SDKLayers.dll` is only needed when you enable validation |

SlangRHI compiles the embedded Slang shader at start-up: the first frame after
launch can take a moment. No shader files need to be shipped.

### 5.3 Native Vulkan (`pufferui_vulkan` / `pufferui_multi`)

Nothing to ship: `vulkan-1.dll` comes with the GPU driver. Validation layers
(`VK_LAYER_KHRONOS_validation`) are only used when you opt in with
`PUFFERUI_VULKAN_VALIDATION=1` and have the Vulkan SDK installed.

### 5.4 SDL3 renderer

Nothing: SDL3 is statically linked. On Windows it normally picks Direct3D.

### 5.5 Minimal deployment sets

| You ship | Files in the exe folder |
| --- | --- |
| SDL3 only | `my_app.exe`, `assets/fonts/*` |
| Vulkan only | `my_app.exe`, `assets/fonts/*` |
| SlangRHI D3D12 | `my_app.exe`, `assets/`, `slang*.dll`, `dxcompiler.dll`, `dxil.dll`, `D3D12/` |
| SlangRHI Vulkan | `my_app.exe`, `assets/`, `slang.dll`, `slang-compiler.dll`, `slang-rt.dll`, `slang-glslang.dll` |
| Everything (Backend Studio) | the whole of `bin/` |

## 6. Machine requirements

| Renderer | Requirement |
| --- | --- |
| SDL3 | Windows 10+, any GPU (a software renderer is used if there is none) |
| Native Vulkan | A Vulkan **1.3** driver (recent NVIDIA/AMD/Intel drivers) |
| SlangRHI D3D12 | Windows 10+, a Direct3D 12 capable GPU |
| SlangRHI Vulkan | A Vulkan driver (1.2 or newer recommended) |

## 7. Choosing the renderer at run time

The library exposes a Dear ImGui style switch. In your code:

```cpp
renderer_backend backend = renderer_backend::SDL3;
slang_rhi_api rhi = slang_rhi_api::AUTO;
parse_renderer_backend(argc, argv, backend, &rhi);   // --backend sdl3|vulkan|slang-d3d12|slang-vulkan
```

and create the window and device for that backend (`sdl3_window_flags_for`,
`sdl3_backend_init`, `destroy_render_device`). `renderer_backend_available()` tells you
which backends the linked library contains, so one `pufferui_multi.lib` build can
offer every renderer and fall back gracefully. Chapter 12 of the tutorial
(`docs/tutorial/12-switching-backends.md` in the source tree) walks through it, and
`pui_tut_backends.exe` is a complete example including live hot-swap.

## 8. Troubleshooting

| Symptom | Cause / fix |
| --- | --- |
| Text is missing or boxes appear | The fonts were not found. Put `assets/fonts/` next to the exe, or pass an absolute path to `load_font` |
| `The code execution cannot proceed because slang.dll was not found` | Copy the `slang*.dll`, `dxcompiler.dll`, `dxil.dll` files from `bin/` next to your exe (section 5.2) |
| SlangRHI D3D12 fails to create a device | Missing `dxil.dll`/`dxcompiler.dll`, or a GPU without D3D12 support. `--backend slang-vulkan` is the fallback |
| Vulkan backend not available | Update the GPU driver (Vulkan 1.3 is required); `vulkaninfo` must list a device |
| `LNK2038: mismatch detected for '_ITERATOR_DEBUG_LEVEL'` or `RuntimeLibrary` | You are linking the release libraries into a Debug build. Use a Release configuration, or build the single translation unit yourself (section 4.3) |
| `LNK2019 ... unresolved external` for SDL / `Win32` symbols | A Windows system library from section 3 is missing from the link line |
| `C1900 / LNK1257` with `/GL` | Link with the same Visual Studio major version that compiled the library, or build `pufferui_impl.cpp` yourself |
| Colours differ between renderers | Every PufferUI renderer works in sRGB-encoded UNORM; if you write your own swapchain choose a `*_UNORM` format, not `*_SRGB` |

## 9. Rebuilding this package

From the source tree (see the top-level README for prerequisites):

```
python tools/build_sdl3.py          # once: prebuilt SDL3
python tools/build_harfbuzz.py      # once: prebuilt HarfBuzz
cmake -S . -B out/build/x64-rhi -G Ninja -DCMAKE_BUILD_TYPE=Release ^
      -DPUFFERUI_WITH_VULKAN=ON -DPUFFERUI_WITH_SLANG_RHI=ON
cmake --build out/build/x64-rhi
cmake --build out/build/x64-rhi --target dist     # -> out/dist/pufferui-<os>-<arch>-<config>/
python tools/package_dist.py --zip                # same, plus a .zip
```

## 10. WebAssembly + WebGPU build

PufferUI compiles to WebAssembly using Emscripten (`5.0.6`+) and WebGPU
(`emdawnwebgpu` + WebAssembly JSPI). Browser builds use WGSL shaders precompiled
from Slang (`tools/gen_wgsl.py` -> `include/pufferui/impl/slang_rhi_wgsl.inl`),
so the `.wasm` bundle does not ship `libslang-compiler` (~2.3 MB `.wasm` with
HarfBuzz + Slug GPU vector text, analytic SDF rounded rects, and frosted glass):

```
python tools/gen_wgsl.py             # regenerate WGSL after editing Slang shaders
python tools/build_web.py            # -> out/dist/pufferui-web-Release/ (index.html + .js + .wasm + .data)
python tools/build_web.py --serve    # build and serve locally on http://localhost:8080
```

Serve the folder over HTTP (`python -m http.server 8080 --directory out/dist/pufferui-web-Release`)
and open it in a browser with WebGPU and WebAssembly JSPI enabled.
