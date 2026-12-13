// Chapter 12: Dear ImGui-style decoupled platform + swappable renderer backend.
// Switch between SDL3 Renderer, native Vulkan, and SlangRHI (D3D12/Vulkan/D3D11)
// with zero changes to the UI or event loop:
//   pui_tut_backends --backend sdl3
//   pui_tut_backends --backend vulkan
//   pui_tut_backends --backend slang-d3d12
//   pui_tut_backends --backend slang-vulkan
#include <pufferui/pufferui.h>
#include <SDL3/SDL.h>
#include <cstdio>
#include <cstring>
#include <string>

using namespace pui;

struct app_state
{
    i32 clicks = 0;
    f32 blur_radius = 8.0f;
    bool light_theme = false;
    std::string backend_label = "SDL3";
};

// The UI is 100% backend-agnostic: identical code runs on SDL3, Vulkan, and SlangRHI.
static void draw_ui(ui &u, app_state &state, f32 width, f32 height)
{
    const theme &th = u.th();
    const rect screen = rect::make(0, 0, width, height);
    u.draw_rect(screen, th.bg);

    // Colorful backdrop orbs so frosted-glass blur is clearly visible on every backend.
    u.draw_rounded_rect(rect::make(width * 0.25f - 110.0f, height * 0.35f - 110.0f, 220.0f, 220.0f),
                        color{72, 132, 255, 190}, 110.0f);
    u.draw_rounded_rect(rect::make(width * 0.72f - 130.0f, height * 0.58f - 130.0f, 260.0f, 260.0f),
                        color{236, 98, 152, 175}, 130.0f);

    column col(screen.pad(24.0f), u.spacing() * 1.5f);
    u.text(col.next(28.0f), "PufferUI — Swappable Renderer Backends", th.text, ALIGN_LEFT);

    char info[192];
    std::snprintf(info, sizeof(info), "Active backend: %s", state.backend_label.c_str());
    u.text(col.next(22.0f), info, th.text_dim, ALIGN_LEFT);

    // Frosted glass card over the colored backdrop.
    const rect glass = col.next(210.0f);
    u.blur(glass, state.blur_radius, 12.0f);
    u.card(glass);
    {
        column card_col(glass.pad(16.0f), u.spacing() * 1.25f);
        u.text(card_col.next(22.0f), "Same UI code, any renderer (SDL3 / Vulkan / SlangRHI)",
               th.text, ALIGN_LEFT);

        row controls(card_col.next(u.control_h()), u.spacing());
        char btn_label[64];
        std::snprintf(btn_label, sizeof(btn_label), "Clicks: %d", state.clicks);
        if (u.button(controls.next(130.0f), btn_label, "clicks"_id, {.role = "primary"_id}))
            ++state.clicks;
        if (u.checkbox(controls.next(150.0f), "High contrast", state.light_theme, "theme"_id))
        {
            theme next = default_dark();
            if (state.light_theme)
            {
                next.bg = color{242, 245, 250, 255};
                next.panel_bg = color{255, 255, 255, 220};
                next.text = color{24, 28, 36, 255};
                next.text_dim = color{90, 100, 118, 255};
                next.widget_bg = color{226, 232, 242, 255};
                next.widget_hover = color{210, 220, 234, 255};
            }
            next.font = th.font;
            next.text_size = th.text_size;
            set_theme(u.ctx, next);
        }

        u.slider_float(card_col.next(u.control_h()), "Blur radius", state.blur_radius, 0.0f, 20.0f,
                       "blur"_id);
    }

    u.text(
        col.next(22.0f),
        "Run with --backend sdl3 | vulkan | slang-rhi | slang-d3d12 | slang-vulkan | slang-d3d11",
        th.text_dim, ALIGN_LEFT);
}

static renderer_backend default_backend()
{
    if (renderer_backend_available(renderer_backend::SLANG_RHI)) return renderer_backend::SLANG_RHI;
    if (renderer_backend_available(renderer_backend::VULKAN)) return renderer_backend::VULKAN;
    return renderer_backend::SDL3;
}

int main(int argc, char **argv)
{
    bool selftest = false;
    i32 max_frames = 12;
    renderer_backend backend = default_backend();
    slang_rhi_api rhi_api = slang_rhi_api::AUTO;
    parse_renderer_backend(argc, argv, backend, &rhi_api);
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--selftest") == 0)
            selftest = true;
        else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
            max_frames = std::atoi(argv[++i]);
    }
    if (!renderer_backend_available(backend))
    {
        std::fprintf(stderr, "Requested backend '%s' is not enabled in this build.\n",
                     renderer_backend_name(backend));
        return 1;
    }

    // 1. Platform layer (SDL3 window + input) — identical for every renderer.
    if (selftest && backend == renderer_backend::SDL3)
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;

    const i32 init_w = 820, init_h = 460;
    const SDL_WindowFlags win_flags =
        SDL_WINDOW_RESIZABLE | static_cast<SDL_WindowFlags>(sdl3_window_flags_for(backend)) |
        (selftest ? SDL_WINDOW_HIDDEN : static_cast<SDL_WindowFlags>(0));
    SDL_Window *sdl_win =
        SDL_CreateWindow("PufferUI - Backend Switcher", init_w, init_h, win_flags);
    if (!sdl_win)
    {
        SDL_Quit();
        return 1;
    }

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
    window *win =
        ctx ? add_window(ctx, sdl_win, surface,
                         rect::make(0, 0, static_cast<f32>(init_w), static_cast<f32>(init_h)))
            : nullptr;
    if (!ctx || !win)
    {
        if (ctx) destroy_context(ctx);
        if (surface) gpu.device->destroy_surface(surface);
        sdl3_backend_shutdown(gpu);
        SDL_DestroyWindow(sdl_win);
        SDL_Quit();
        return 1;
    }

    set_clipboard(ctx, sdl3_system_clipboard());
    theme th = default_dark();
    th.font = load_font(ctx, PUFFERUI_ASSET_DIR "/fonts/DejaVuSans.ttf");
    th.text_size = 15.0f;
    set_theme(ctx, th);

    app_state state{};
    if (backend == renderer_backend::SLANG_RHI)
        state.backend_label = slang_rhi_device_name(gpu.device);
    else
        state.backend_label = renderer_backend_name(backend);

    // 3. Frame loop — identical regardless of which renderer is active.
    bool running = true;
    f64 now = 0.0;
    u64 last = SDL_GetPerformanceCounter();
    const f64 freq = static_cast<f64>(SDL_GetPerformanceFrequency());
    i32 frame = 0;

    while (running)
    {
        if (sdl3_pump(ctx) || win->close_requested) running = false;
        int ww = 0, wh = 0;
        SDL_GetWindowSize(sdl_win, &ww, &wh);
        if (ww > 0 && wh > 0 &&
            (static_cast<f32>(ww) != win->area.w || static_cast<f32>(wh) != win->area.h))
            set_window_client(*win, rect::make(0, 0, static_cast<f32>(ww), static_cast<f32>(wh)));

        const u64 cur = SDL_GetPerformanceCounter();
        const f64 dt = selftest ? (1.0 / 60.0) : static_cast<f64>(cur - last) / freq;
        last = cur;
        now += dt;

        begin_frame(ctx, *win, now, dt);
        {
            ui u(ctx);
            draw_ui(u, state, win->area.w, win->area.h);
        }
        end_frame(ctx);

        if (selftest && ++frame >= max_frames) running = false;
    }

    const i32 violations = violation_count(ctx);
    if (backend == renderer_backend::SLANG_RHI) slang_rhi_wait_idle(gpu.device);

    // 4. Teardown in reverse order: context -> surface -> renderer -> window -> SDL.
    destroy_context(ctx);
    gpu.device->destroy_surface(surface);
    sdl3_backend_shutdown(gpu);
    SDL_DestroyWindow(sdl_win);
    SDL_Quit();

    if (selftest)
    {
        if (violations != 0)
        {
            std::fprintf(stderr, "FAIL backends_manual (%s): %d violation(s)\n",
                         state.backend_label.c_str(), violations);
            return 1;
        }
        std::printf("ok   backends_manual (%s)\n", state.backend_label.c_str());
    }
    return violations == 0 ? 0 : 1;
}
