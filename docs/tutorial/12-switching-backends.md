# 12. Switching backends (SDL3, Vulkan, SlangRHI)

Goal: build **PufferUI Backend Studio** — a borderless frosted-glass studio app
that cleanly separates the **Platform layer (SDL3)** from the **Renderer layer
(SDL3 Renderer, Native Vulkan 1.3, SlangRHI D3D12 / Vulkan)** in the style of
Dear ImGui, and can **hot-swap GPU backends live** without losing UI state.

← [Tutorial index](README.md) · [Porting a backend](../porting_a_backend.md)

![PufferUI Backend Studio running on SlangRHI D3D12 with live frosted glass and telemetry](img/backends-studio.png)

The complete program is
[`examples/tutorial/backends_manual.cpp`](../../examples/tutorial/backends_manual.cpp)
(target `pui_tut_backends`). It uses only the public `<pufferui/pufferui.h>` and
`<SDL3/SDL.h>` headers — no `example_common.h`, no `tut.h`, and no Vulkan or
SlangRHI headers in application code.

---

## Prebuilding SDL3 once (skip recompiling SDL on every build)

By default, every clean build directory compiles all ~270 files of
`vendored/SDL`. Build and install SDL3 **once** (including PufferUI's pinned
Windows D3D11 upload overlay):

```powershell
python tools/build_sdl3.py            # installs Release into out/deps/sdl3/Release
python tools/build_sdl3.py --debug    # installs Debug into out/deps/sdl3/Debug
```

Once `out/deps/sdl3/<Config>` exists, `CMakeLists.txt` detects it automatically
(`PUFFERUI_USE_PREBUILT_SDL3=ON`) and prints:

```text
-- PufferUI: reusing prebuilt SDL3 from D:/myimgui/out/deps/sdl3/Release
```

Fresh PufferUI configures and builds then compile **only PufferUI itself**.

---

## The Dear ImGui-style orthogonal split

Dear ImGui makes switching renderers effortless by keeping two layers strictly
independent:

| Layer | Dear ImGui | PufferUI |
|---|---|---|
| **Platform** (window, DPI, input, clipboard, chrome) | `imgui_impl_sdl3` | `SDL_Window` + `sdl3_pump` + `install_window_chrome` |
| **Core UI** (layout, widgets, animations, state) | `ImGui::NewFrame` … `ImGui::Render` | `begin_frame` … `ui u(ctx)` … `end_frame` |
| **Renderer** (device, textures, shaders, swapchain) | `imgui_impl_sdlrenderer3` / `imgui_impl_vulkan` / `imgui_impl_dx12` | `sdl3_backend_init` (`SDL3` / `VULKAN` / `SLANG_RHI`) |

In PufferUI, `draw_studio(ui&, window&, studio_state&, f64)` never mentions a
graphics API. Every frosted-glass panel, live frame-time chart, springy sidebar
indicator, color editor, toast, and capability matrix renders identically on all
three backends.

### Choosing a CMake library target

Optional renderers stay opt-in so minimal apps never pull in extra SDKs:

| Target | Enabled when | Runtime backends available |
|---|---|---|
| `pufferui::sdl3` | `PUFFERUI_WITH_SDL3=ON` | `SDL3` |
| `pufferui::vulkan` | `PUFFERUI_WITH_VULKAN=ON` | `SDL3`, `VULKAN` (native Vulkan 1.3 + HarfBuzz/Slug) |
| `pufferui::slang_rhi` | `PUFFERUI_WITH_SLANG_RHI=ON` | `SDL3`, `SLANG_RHI` (D3D12 / Vulkan / D3D11 / Metal) |
| `pufferui::multi` | Both `VULKAN` and `SLANG_RHI` ON | All three backends in one executable |

Configure and build `pui_tut_backends` with all backends enabled:

```powershell
cmake -S . -B out/build/x64-rhi -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_C_COMPILER=cl.exe -DCMAKE_CXX_COMPILER=cl.exe ^
  -DPUFFERUI_WITH_VULKAN=ON -DPUFFERUI_WITH_SLANG_RHI=ON
cmake --build out/build/x64-rhi --target pui_tut_backends
```

Launch on any backend (or click any backend card in the left sidebar to hot-swap
live):

```powershell
.\out\build\x64-rhi\Release\pui_tut_backends.exe --backend sdl3
.\out\build\x64-rhi\Release\pui_tut_backends.exe --backend vulkan
.\out\build\x64-rhi\Release\pui_tut_backends.exe --backend slang-d3d12
.\out\build\x64-rhi\Release\pui_tut_backends.exe --backend slang-vulkan
```

---

## Option A: One-line switch on `sdl3_app`

If your app uses the `sdl3_app` bootstrap, switching renderers is a single field
(or `parse_renderer_backend` for CLI selection):

```cpp
sdl3_app app;
app.backend = renderer_backend::SLANG_RHI;   // SDL3, VULKAN, or SLANG_RHI
app.slang_rhi.api = slang_rhi_api::D3D12;    // AUTO, D3D12, VULKAN, METAL, ...
parse_renderer_backend(argc, argv, app.backend, &app.slang_rhi.api);
if (!sdl3_app_init(app, "My App", 1280, 720, argc, argv)) return 1;
```

---

## Option B: Explicit setup & live hot-swapping

`studio_host` in `backends_manual.cpp` owns the SDL window, renderer handle,
surface, and PufferUI context, while `studio_state` owns all application data
(tabs, sliders, theme mood, custom accent color, text field note, frame timing
history). Because state lives outside the renderer, swapping GPUs preserves
everything.

### 1. Platform window + swappable renderer (`attach`)

`sdl3_window_flags_for(st.backend)` supplies only the flags the chosen backend
needs (`SDL_WINDOW_VULKAN` for native Vulkan; `SDL_WINDOW_HIGH_PIXEL_DENSITY`
always). `sdl3_backend_init` creates the selected `render_device*`:

<!-- src: examples/tutorial/backends_manual.cpp -->
```cpp
        // 1. Platform layer (SDL3 window + input) — identical for every renderer.
        const SDL_WindowFlags win_flags =
            SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE |
            static_cast<SDL_WindowFlags>(sdl3_window_flags_for(st.backend)) |
            (selftest ? SDL_WINDOW_HIDDEN : static_cast<SDL_WindowFlags>(0));
        sdl_win = SDL_CreateWindow("PufferUI Backend Studio", w, h, win_flags);
        if (!sdl_win) return false;
        if (preserve_pos) SDL_SetWindowPosition(sdl_win, x, y);

        // 2. Swappable renderer backend — change ONLY `opts.backend` (Dear ImGui style).
        sdl3_backend_opts opts{};
        opts.backend = st.backend;
        opts.sdl_renderer_name =
            (selftest && st.backend == renderer_backend::SDL3) ? "software" : nullptr;
        opts.vulkan.validation = selftest;
        opts.slang_rhi.api = st.rhi_api;
        opts.slang_rhi.vsync = st.vsync;

        if (!sdl3_backend_init(gpu, sdl_win, opts))
        {
            SDL_DestroyWindow(sdl_win);
            sdl_win = nullptr;
            return false;
        }
```

### 2. Identical frame loop & safe between-frames hot-swap

Never destroy or replace a renderer while a frame is open. Record the click in
`st.switch_pending`, finish `end_frame`, and execute `host.hot_swap(...)` cleanly
between frames:

<!-- src: examples/tutorial/backends_manual.cpp -->
```cpp
        begin_frame(host.ctx, *host.win, now, dt);
        {
            ui u(host.ctx);
            draw_studio(u, *host.win, st, now);
        }
        end_frame(host.ctx);
```

<!-- src: examples/tutorial/backends_manual.cpp -->
```cpp
        // Live hot-swap requested from the sidebar (happens cleanly between frames).
        if (st.switch_pending)
        {
            st.switch_pending = false;
            host.hot_swap(st, st.next_backend, st.next_rhi_api);
        }
```

### 3. Reverse-order teardown

Always destroy the context before its surface, the surface before its device,
and the renderer before the native SDL window:

<!-- src: examples/tutorial/backends_manual.cpp -->
```cpp
    void shutdown_renderer_and_window()
    {
        if (ctx) destroy_context(ctx);
        ctx = nullptr;
        win = nullptr;
        if (gpu.device && surface) gpu.device->destroy_surface(surface);
        surface = nullptr;
        sdl3_backend_shutdown(gpu);
        if (sdl_win) SDL_DestroyWindow(sdl_win);
        sdl_win = nullptr;
    }
```

---

## Backend comparison

| Backend | Best for | Shader / Painter Pipeline |
|---|---|---|
| **SDL3 (`renderer_backend::SDL3`)** | Smallest footprint, deterministic software golden tests | `SDL_Renderer` + shared mesh painter |
| **Native Vulkan 1.3 (`renderer_backend::VULKAN`)** | Maximum UI throughput, crisp GPU Slug text & SVG paths, analytic rounded rects, Gaussian/Kawase blur | Precompiled SPIR-V + HarfBuzz/Slug (zero runtime shader compiler) |
| **SlangRHI (`renderer_backend::SLANG_RHI`)** | Cross-API portability (**D3D12, Vulkan, D3D11, Metal, WebGPU**) from one Slang shader | `src/shaders/slang/pui_mesh.slang` compiled via Slang + shared mesh painter |

## Try it

1. Launch `pui_tut_backends`, open **Controls & Theme**, type a custom note and pick a custom accent color, then click another backend card in the left sidebar — watch the GPU backend swap live with your state intact.
2. Open **Overview & Glass Lab**, switch moods (*Aurora* / *Obsidian* / *Daylight*) and drag the blur radius slider across SDL3, Native Vulkan, SlangRHI D3D12, and SlangRHI Vulkan.
3. Run automated verification including live hot-swapping:

```powershell
.\out\build\x64-rhi\Release\pui_tut_backends.exe --selftest --test-hotswap --backend slang-d3d12
```
