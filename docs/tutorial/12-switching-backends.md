# 12. Switching backends (SDL3, Vulkan, SlangRHI)

Goal: keep your platform layer (SDL3 window + events) and UI code completely
independent of the GPU renderer — just like Dear ImGui's Platform/Renderer split
— so switching between **SDL3 Renderer**, **Native Vulkan**, and **SlangRHI**
(D3D12, Vulkan, D3D11, Metal, WebGPU) takes one option or one CLI flag.

← [Tutorial index](README.md) · [Porting a backend](../porting_a_backend.md)

The complete program is
[`examples/tutorial/backends_manual.cpp`](../../examples/tutorial/backends_manual.cpp)
(target `pui_tut_backends`).

---

## Prebuilding SDL3 once (fast local iteration)

By default, every clean build directory compiles all of `vendored/SDL`. To
compile SDL3 **once** (including PufferUI's pinned Windows D3D11 upload patch)
and reuse it across every future build directory:

```powershell
python tools/build_sdl3.py            # installs Release to out/deps/sdl3/Release
python tools/build_sdl3.py --debug    # installs Debug to out/deps/sdl3/Debug
```

Once `out/deps/sdl3/<Config>` exists, `CMakeLists.txt` detects it automatically
(`PUFFERUI_USE_PREBUILT_SDL3=ON`) and skips compiling SDL3 altogether — fresh
PufferUI configures and builds compile only PufferUI itself.

---

## How the Dear ImGui-style split works in PufferUI

Dear ImGui separates every app into two orthogonal layers:

| Layer | Dear ImGui | PufferUI |
|---|---|---|
| **Platform** (window, mouse, keys, DPI, clipboard, cursors) | `imgui_impl_sdl3` | `SDL_Window` + `sdl3_pump` + `sdl3_system_clipboard` |
| **Renderer** (device, textures, shaders, swapchain) | `imgui_impl_sdlrenderer3` / `imgui_impl_vulkan` / `imgui_impl_dx12` | `render_device` + `render_surface` via `sdl3_backend_init` |
| **Core UI** (layout, widgets, state) | `ImGui::NewFrame` … `ImGui::Render` | `begin_frame` … `ui u(ctx)` … `end_frame` |

Your UI code never mentions SDL_Renderer, Vulkan, D3D12, or SlangRHI. Swapping
the renderer only changes which backend is passed to `sdl3_backend_init` (or
`sdl3_app::backend`).

### Choosing a CMake library target

PufferUI keeps optional backends strictly opt-in so lightweight builds never
pull in extra SDKs:

| Target | Enabled when | Available backends at runtime |
|---|---|---|
| `pufferui::sdl3` | `PUFFERUI_WITH_SDL3=ON` | `SDL3` |
| `pufferui::vulkan` | `PUFFERUI_WITH_VULKAN=ON` | `SDL3`, `VULKAN` (native Vulkan 1.3 + HarfBuzz/Slug) |
| `pufferui::slang_rhi` | `PUFFERUI_WITH_SLANG_RHI=ON` | `SDL3`, `SLANG_RHI` (D3D12 / Vulkan / D3D11 / Metal) |
| `pufferui::multi` | Both `VULKAN` and `SLANG_RHI` ON | `SDL3`, `VULKAN`, `SLANG_RHI` in one binary |

Build `pui_tut_backends` with all three backends enabled:

```powershell
cmake -S . -B out/build/x64-release -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_C_COMPILER=cl.exe -DCMAKE_CXX_COMPILER=cl.exe ^
  -DPUFFERUI_WITH_VULKAN=ON -DPUFFERUI_WITH_SLANG_RHI=ON
cmake --build out/build/x64-release --target pui_tut_backends
```

Run the exact same binary on any backend:

```powershell
.\out\build\x64-release\Release\pui_tut_backends.exe --backend sdl3
.\out\build\x64-release\Release\pui_tut_backends.exe --backend vulkan
.\out\build\x64-release\Release\pui_tut_backends.exe --backend slang-d3d12
.\out\build\x64-release\Release\pui_tut_backends.exe --backend slang-vulkan
.\out\build\x64-release\Release\pui_tut_backends.exe --backend slang-d3d11
```

---

## Option A: One-line switch on `sdl3_app`

If you use the `sdl3_app` bootstrap, switching renderers is one field (or one
`parse_renderer_backend` call):

```cpp
sdl3_app app;
app.backend = renderer_backend::SLANG_RHI;     // or SDL3, or VULKAN
app.slang_rhi.api = slang_rhi_api::D3D12;      // AUTO / D3D12 / VULKAN / D3D11 / METAL
parse_renderer_backend(argc, argv, app.backend, &app.slang_rhi.api);
if (!sdl3_app_init(app, "My App", 1280, 720, argc, argv)) return 1;
```

---

## Option B: Explicit Dear ImGui-style setup

When you own the SDL window and main loop yourself, split initialization into
three clean blocks:

### 1. Platform layer (window + flags)

Ask PufferUI for the window flags required by the chosen renderer
(`SDL_WINDOW_VULKAN` is added only when needed; `SDL_WINDOW_HIGH_PIXEL_DENSITY`
is always included):

<!-- src: examples/tutorial/backends_manual.cpp -->
```cpp
    const i32 init_w = 820, init_h = 460;
    const SDL_WindowFlags win_flags =
        SDL_WINDOW_RESIZABLE | static_cast<SDL_WindowFlags>(sdl3_window_flags_for(backend)) |
        (selftest ? SDL_WINDOW_HIDDEN : static_cast<SDL_WindowFlags>(0));
    SDL_Window *sdl_win =
        SDL_CreateWindow("PufferUI - Backend Switcher", init_w, init_h, win_flags);
```

### 2. Swappable renderer backend

Fill `sdl3_backend_opts` and call `sdl3_backend_init`. Everything downstream
(`create_surface`, `create_context`, `add_window`) uses only the abstract
`render_device*` and `render_surface*`:

<!-- src: examples/tutorial/backends_manual.cpp -->
```cpp
    // 2. Renderer backend — swap ONLY `opts.backend` to change SDL3 / Vulkan / SlangRHI.
    sdl3_backend_opts opts{};
    opts.backend = backend;
    opts.sdl_renderer_name = (selftest && backend == renderer_backend::SDL3) ? "software" : nullptr;
    opts.vulkan.validation = selftest;
    opts.slang_rhi.api = rhi_api;
    opts.slang_rhi.validation = false;

    sdl3_backend_handle gpu{};
    if (!sdl3_backend_init(gpu, sdl_win, opts))
    {
        SDL_DestroyWindow(sdl_win);
        SDL_Quit();
        return 1;
    }

    render_surface *surface = gpu.device->create_surface(sdl_win);
    context *ctx = surface ? create_context(gpu.device, surface) : nullptr;
```

### 3. Identical UI and frame loop

The frame loop and `draw_ui` do not know or care which backend is active:

<!-- src: examples/tutorial/backends_manual.cpp -->
```cpp
        begin_frame(ctx, *win, now, dt);
        {
            ui u(ctx);
            draw_ui(u, state, win->area.w, win->area.h);
        }
        end_frame(ctx);
```

### 4. Reverse-order teardown

Wait for the GPU to finish, destroy the PufferUI context and surface, shut down
the renderer backend, and destroy the SDL window last:

<!-- src: examples/tutorial/backends_manual.cpp -->
```cpp
    // 4. Teardown in reverse order: context -> surface -> renderer -> window -> SDL.
    destroy_context(ctx);
    gpu.device->destroy_surface(surface);
    sdl3_backend_shutdown(gpu);
    SDL_DestroyWindow(sdl_win);
    SDL_Quit();
```

---

## Which backend should I pick?

| Backend | Best for | Notes |
|---|---|---|
| **SDL3 (`renderer_backend::SDL3`)** | Smallest dependency footprint, software offscreen golden tests | Built-in `SDL_Renderer`; uses shared mesh painter |
| **Native Vulkan (`renderer_backend::VULKAN`)** | Maximum UI throughput, HarfBuzz + Slug GPU text, native Slug SVG paths, analytic rounded rects, Gaussian/Kawase blur | Vulkan 1.3; zero runtime shader compiler needed |
| **SlangRHI (`renderer_backend::SLANG_RHI`)** | Cross-API portability (**D3D12, Vulkan, D3D11, Metal, WebGPU**) with Slang shaders | Unified RHI (`src/shaders/slang/pui_mesh.slang`); uses shared mesh painter with full render-target blur & readback |

## Try it

1. Run `pui_tut_backends --backend sdl3`, then `--backend vulkan`, then `--backend slang-d3d12` and `--backend slang-vulkan`, and drag the blur slider in each.
2. Add a second window using `gpu.device->create_surface(second_sdl_window)` + `add_window` — all three backends report `backend_caps::SHARED_DEVICE`.
3. Pass `--selftest` with any `--backend` value to verify zero contract violations headlessly.
