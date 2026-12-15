// Chapter 12: PufferUI Backend Studio — Dear ImGui-style decoupled platform +
// live hot-swappable renderer backends (SDL3, Native Vulkan 1.3, SlangRHI).
//
// Run on any backend from the command line OR click a backend card inside the UI
// to hot-swap renderers live while keeping all application state intact:
//   pui_tut_backends --backend sdl3
//   pui_tut_backends --backend vulkan
//   pui_tut_backends --backend slang-d3d12
//   pui_tut_backends --backend slang-vulkan
#include <pufferui/pufferui.h>
#include <SDL3/SDL.h>
#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#include <emscripten/html5.h>
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace pui;

namespace
{
struct backend_choice
{
    const char *id;
    const char *title;
    const char *subtitle;
    const char *cli;
    renderer_backend backend;
    slang_rhi_api rhi_api;
};

constexpr backend_choice BACKENDS[] = {
#if defined(__EMSCRIPTEN__)
    {"slang-wgpu", "SlangRHI · WebGPU", "WGSL · HarfBuzz + Slug + Analytic", "slang-wgpu",
     renderer_backend::SLANG_RHI, slang_rhi_api::WGPU},
    {"sdl3", "SDL3 Renderer", "Browser 2D / WebGL Fallback", "sdl3", renderer_backend::SDL3,
     slang_rhi_api::AUTO},
#else
    {"sdl3", "SDL3 Renderer", "Portable 2D / Software", "sdl3", renderer_backend::SDL3,
     slang_rhi_api::AUTO},
    {"vulkan", "Native Vulkan 1.3", "HarfBuzz + Slug + Analytic", "vulkan",
     renderer_backend::VULKAN, slang_rhi_api::AUTO},
    {"slang-d3d12", "SlangRHI · D3D12", "DXIL · HarfBuzz + Slug + Analytic", "slang-d3d12",
     renderer_backend::SLANG_RHI, slang_rhi_api::D3D12},
    {"slang-vulkan", "SlangRHI · Vulkan", "SPIR-V · HarfBuzz + Slug + Analytic", "slang-vulkan",
     renderer_backend::SLANG_RHI, slang_rhi_api::VULKAN},
#endif
};

#if defined(__EMSCRIPTEN__)
EM_ASYNC_JS(void, pui_web_await_frame, (), { await new Promise(requestAnimationFrame); });
#endif

struct accent_preset
{
    const char *name;
    color value;
};

constexpr accent_preset ACCENTS[] = {
    {"Cyan", {56, 189, 248, 255}},    {"Violet", {139, 92, 246, 255}},
    {"Emerald", {52, 211, 153, 255}}, {"Amber", {251, 191, 36, 255}},
    {"Rose", {244, 114, 182, 255}},
};

struct studio_state
{
    // Active backend selection & pending hot-swap request.
    renderer_backend backend = renderer_backend::SDL3;
    slang_rhi_api rhi_api = slang_rhi_api::AUTO;
    bool switch_pending = false;
    renderer_backend next_backend = renderer_backend::SDL3;
    slang_rhi_api next_rhi_api = slang_rhi_api::AUTO;
    std::string device_label = "SDL3";
    backend_caps caps = backend_caps::NONE;

    // Workspace & visual controls (preserved across live backend switches).
    i32 tab = 0;  // 0 = Overview, 1 = Controls, 2 = Architecture
    i32 mood = 0; // 0 = Aurora, 1 = Obsidian, 2 = Daylight
    f32 blur_radius = 18.0f;
    f32 glass_alpha = 0.24f;
    bool animate_bg = true;
    bool vsync = true;
    bool vsync_dirty = false;
    bool theme_dirty = true;
    color accent = ACCENTS[0].value;

    // Controls tab state.
    i32 clicks = 0;
    i32 density = 1;
    bool opt_grid = true;
    bool opt_metrics = true;
    f32 demo_progress = 0.68f;
    std::string note = "State survives live renderer hot-swaps!";

    // Telemetry ring buffer (last 96 frames in milliseconds).
    static constexpr i32 HISTORY = 96;
    std::array<f32, HISTORY> frame_ms{};
    i32 history_head = 0;
    i32 history_count = 0;
    f32 smooth_fps = 60.0f;
    f32 last_ms = 16.6f;

    comp::toast_host toasts{};
    font_handle font_regular = FONT_INVALID;
    font_handle font_bold = FONT_INVALID;
};

color with_alpha(color c, u8 a)
{
    c.a = a;
    return c;
}

color brighten(color c, f32 amount)
{
    auto ch = [amount](u8 v) -> u8
    {
        const f32 f = static_cast<f32>(v) + (255.0f - static_cast<f32>(v)) * amount;
        return static_cast<u8>(clampf(f, 0.0f, 255.0f));
    };
    return {ch(c.r), ch(c.g), ch(c.b), c.a};
}

color darken(color c, f32 amount)
{
    auto ch = [amount](u8 v) -> u8
    { return static_cast<u8>(clampf(static_cast<f32>(v) * (1.0f - amount), 0.0f, 255.0f)); };
    return {ch(c.r), ch(c.g), ch(c.b), c.a};
}

theme build_theme(const studio_state &st)
{
    theme th = default_dark();
    th.font = st.font_regular;
    th.text_size = 14.0f;
    th.radius = 8.0f;
    th.spacing = 8.0f;
    th.padding = 14.0f;
    th.control_h = 30.0f;
    th.accent = st.accent;
    th.accent_hover = brighten(st.accent, 0.18f);
    th.focus_border = st.accent;

    if (st.mood == 2) // Daylight
    {
        th.bg = {236, 241, 249, 255};
        th.panel_bg = {255, 255, 255, 195};
        th.border = {198, 210, 228, 220};
        th.text = {20, 26, 38, 255};
        th.text_dim = {92, 106, 128, 255};
        th.widget_bg = {232, 238, 248, 225};
        th.widget_hover = {218, 228, 242, 240};
        th.widget_active = {204, 216, 234, 255};
        th.titlebar.bg = {246, 249, 254, 215};
        th.titlebar.border = {202, 214, 232, 200};
    }
    else if (st.mood == 1) // Obsidian
    {
        th.bg = {13, 15, 20, 255};
        th.panel_bg = {22, 26, 34, 210};
        th.border = {48, 56, 72, 180};
        th.text = {238, 242, 248, 255};
        th.text_dim = {136, 148, 168, 255};
        th.widget_bg = {30, 36, 48, 220};
        th.widget_hover = {42, 50, 66, 235};
        th.widget_active = {24, 29, 38, 245};
        th.titlebar.bg = {16, 19, 25, 235};
        th.titlebar.border = {44, 52, 66, 180};
    }
    else // Aurora (frosted glass)
    {
        th.bg = {11, 14, 26, 255};
        th.panel_bg = {18, 24, 42, 150};
        th.border = {255, 255, 255, 42};
        th.text = {242, 246, 255, 255};
        th.text_dim = {164, 178, 206, 255};
        th.widget_bg = {255, 255, 255, 26};
        th.widget_hover = {255, 255, 255, 44};
        th.widget_active = {255, 255, 255, 18};
        th.titlebar.bg = {12, 16, 30, 175};
        th.titlebar.border = {255, 255, 255, 30};
    }
    th.titlebar.height = 42.0f;
    th.titlebar.text = some(th.text);
    return th;
}

// Soft radial glow fan (zero textures, interpolated vertex colors).
void draw_radial_glow(ui &u, vec2 center, f32 radius, color c)
{
    constexpr i32 SEG = 36;
    vertex v[SEG + 2];
    i32 idx[SEG * 3];
    v[0] = {center.x, center.y, 0.0f, 0.0f, c};
    color edge = c;
    edge.a = 0;
    for (i32 i = 0; i <= SEG; ++i)
    {
        const f32 a = 2.0f * PI * static_cast<f32>(i) / static_cast<f32>(SEG);
        v[i + 1] = {center.x + std::cos(a) * radius, center.y + std::sin(a) * radius, 0.0f, 0.0f,
                    edge};
    }
    for (i32 i = 0; i < SEG; ++i)
    {
        idx[i * 3 + 0] = 0;
        idx[i * 3 + 1] = i + 1;
        idx[i * 3 + 2] = i + 2;
    }
    u.draw_triangles(nullptr, v, SEG + 2, idx, SEG * 3);
}

void draw_studio_backdrop(ui &u, rect screen, const studio_state &st, f64 time)
{
    const f32 t = st.animate_bg ? static_cast<f32>(time) : 0.6f;
    const f32 s = max2(screen.w, screen.h);

    color tl, tr, bl, br;
    if (st.mood == 2) // Daylight
    {
        tl = {232, 240, 252, 255};
        tr = {244, 236, 250, 255};
        bl = {226, 242, 248, 255};
        br = {238, 240, 248, 255};
    }
    else if (st.mood == 1) // Obsidian
    {
        tl = {12, 15, 22, 255};
        tr = {16, 18, 26, 255};
        bl = {10, 12, 17, 255};
        br = {14, 16, 22, 255};
    }
    else // Aurora
    {
        tl = {14, 18, 46, 255};
        tr = {38, 16, 58, 255};
        bl = {10, 32, 56, 255};
        br = {16, 14, 38, 255};
    }

    vertex v[4] = {
        {screen.x, screen.y, 0.0f, 0.0f, tl},
        {screen.right(), screen.y, 1.0f, 0.0f, tr},
        {screen.right(), screen.bottom(), 1.0f, 1.0f, br},
        {screen.x, screen.bottom(), 0.0f, 1.0f, bl},
    };
    const i32 idx[6] = {0, 1, 2, 0, 2, 3};
    u.draw_triangles(nullptr, v, 4, idx, 6);

    if (st.mood == 2)
    {
        draw_radial_glow(u, {screen.w * (0.20f + 0.04f * std::sin(t * 0.45f)), screen.h * 0.22f},
                         s * 0.42f, with_alpha(st.accent, 78));
        draw_radial_glow(u, {screen.w * 0.82f, screen.h * (0.72f + 0.05f * std::cos(t * 0.38f))},
                         s * 0.46f, color{244, 114, 182, 62});
        draw_radial_glow(u, {screen.w * 0.55f, screen.h * 0.14f}, s * 0.34f,
                         color{99, 102, 241, 52});
    }
    else if (st.mood == 1)
    {
        draw_radial_glow(u, {screen.w * (0.18f + 0.03f * std::sin(t * 0.35f)), screen.h * 0.18f},
                         s * 0.45f, with_alpha(st.accent, 42));
        draw_radial_glow(u, {screen.w * 0.86f, screen.h * 0.78f}, s * 0.40f,
                         color{99, 102, 241, 34});
    }
    else
    {
        draw_radial_glow(u,
                         {screen.w * (0.18f + 0.05f * std::sin(t * 0.42f)),
                          screen.h * (0.22f + 0.03f * std::cos(t * 0.31f))},
                         s * 0.48f, with_alpha(st.accent, 115));
        draw_radial_glow(u,
                         {screen.w * (0.84f + 0.04f * std::cos(t * 0.36f)),
                          screen.h * (0.34f + 0.05f * std::sin(t * 0.28f))},
                         s * 0.44f, color{192, 68, 220, 96});
        draw_radial_glow(
            u, {screen.w * (0.48f + 0.05f * std::sin(t * 0.25f + 1.5f)), screen.h * 0.90f},
            s * 0.46f, color{251, 113, 133, 86});
    }
}

// Rounded border ring (never fills the interior, so frosted glass stays translucent).
void draw_rounded_border(ui &u, rect r, color c, f32 thickness, f32 radius)
{
    u.draw_rounded_outline(r, c, radius, thickness);
}

void draw_glass_surface(ui &u, rect r, const studio_state &st, f32 radius = 14.0f,
                        bool strong = false)
{
    if (st.blur_radius > 0.25f) u.blur(r, st.blur_radius, radius);

    const bool light = st.mood == 2;
    const f32 alpha_scale = clampf(st.glass_alpha + (strong ? 0.14f : 0.0f), 0.05f, 0.88f);
    const color fill =
        light ? color{255, 255, 255, static_cast<u8>(155.0f + alpha_scale * 95.0f)}
              : (st.mood == 1 ? color{20, 24, 32, static_cast<u8>(170.0f + alpha_scale * 75.0f)}
                              : color{16, 22, 40, static_cast<u8>(85.0f + alpha_scale * 135.0f)});
    u.draw_rounded_rect(r, fill, radius);

    // Hairline border, centred on the same edge as the fill above.
    const color border = light
                             ? color{255, 255, 255, 210}
                             : (st.mood == 1 ? color{255, 255, 255, 24} : color{255, 255, 255, 42});
    draw_rounded_border(u, r, border, 1.0f, radius);
}

void draw_pill(ui &u, rect r, std::string_view label, color bg, color fg, font_handle font,
               f32 font_sz = 11.5f)
{
    u.draw_rounded_rect(r, bg, r.h * 0.5f);
    auto ts = u.text_style(font_sz, font);
    u.text(r, label, fg, ALIGN_CENTER);
}

bool choice_is_active(const studio_state &st, const backend_choice &c)
{
    if (st.backend != c.backend) return false;
    if (c.backend != renderer_backend::SLANG_RHI) return true;
    if (st.rhi_api == c.rhi_api) return true;
    // On Windows AUTO resolves to D3D12; on Linux AUTO resolves to Vulkan.
#if defined(__EMSCRIPTEN__)
    return st.rhi_api == slang_rhi_api::AUTO && c.rhi_api == slang_rhi_api::WGPU;
#elif defined(_WIN32)
    return st.rhi_api == slang_rhi_api::AUTO && c.rhi_api == slang_rhi_api::D3D12;
#else
    return st.rhi_api == slang_rhi_api::AUTO && c.rhi_api == slang_rhi_api::VULKAN;
#endif
}

const char *short_backend_label(const studio_state &st)
{
    if (st.backend == renderer_backend::SDL3) return "SDL3 Renderer";
    if (st.backend == renderer_backend::VULKAN) return "Native Vulkan 1.3";
    if (st.rhi_api == slang_rhi_api::WGPU) return "SlangRHI · WebGPU";
    if (st.rhi_api == slang_rhi_api::VULKAN) return "SlangRHI · Vulkan";
    if (st.rhi_api == slang_rhi_api::D3D11) return "SlangRHI · D3D11";
    if (st.rhi_api == slang_rhi_api::METAL) return "SlangRHI · Metal";
#if defined(__EMSCRIPTEN__)
    return "SlangRHI · WebGPU";
#else
    return "SlangRHI · D3D12";
#endif
}

void draw_sidebar(ui &u, rect area, studio_state &st)
{
    const theme &th = u.th();
    draw_glass_surface(u, area, st, 16.0f, true);

    column col(area.pad(14.0f), 8.0f);

    // Section 1: Renderer Backends (click to hot-swap!).
    {
        auto ts = u.text_style(11.0f, st.font_bold);
        u.text(col.next(18.0f), "RENDERER BACKENDS", th.text_dim, ALIGN_LEFT);
    }

    for (i32 i = 0; i < static_cast<i32>(std::size(BACKENDS)); ++i)
    {
        const backend_choice &c = BACKENDS[i];
        const bool avail = renderer_backend_available(c.backend);
        const bool active = choice_is_active(st, c);
        const rect card = col.next(54.0f);
        const uiid id = id_child("backend_card"_id, i);
        const interaction in = u.interact(id, card);
        if (in.hovered && avail) u.set_cursor(cursor::HAND);

        color bg = active ? with_alpha(st.accent, st.mood == 2 ? 36 : 42)
                          : (in.hovered && avail ? th.widget_hover : th.widget_bg);
        if (!avail) bg = with_alpha(th.widget_bg, 60);
        u.draw_rounded_rect(card, bg, 10.0f);
        draw_rounded_border(u, card, active ? with_alpha(st.accent, 210) : th.border,
                            active ? 1.5f : 1.0f, 10.0f);

        rect inner = card.pad(10.0f, 8.0f);
        rect top_row = inner.cut_top(20.0f);
        // Status dot
        const rect dot = rect::make(top_row.x, top_row.y + 6.0f, 8.0f, 8.0f);
        u.draw_rounded_rect(
            dot, active ? st.accent : (avail ? color{92, 214, 146, 200} : th.text_dim), 4.0f);
        (void)top_row.cut_left(14.0f);

        const rect badge = top_row.cut_right(56.0f);
        const color ready_bg = st.mood == 2 ? color{16, 148, 96, 32} : color{52, 211, 153, 34};
        const color ready_fg = st.mood == 2 ? color{12, 118, 76, 255} : color{110, 231, 183, 255};
        const color off_bg = st.mood == 2 ? color{100, 116, 139, 32} : color{255, 255, 255, 22};
        draw_pill(u, badge.pad(0.0f, 1.0f), active ? "ACTIVE" : (avail ? "READY" : "OFF"),
                  active ? st.accent : (avail ? ready_bg : off_bg),
                  active ? color{12, 16, 24, 255} : (avail ? ready_fg : th.text_dim), st.font_bold,
                  10.0f);

        {
            auto ts = u.text_style(13.0f, st.font_bold);
            u.text(top_row, c.title, avail ? th.text : th.text_dim, ALIGN_LEFT);
        }
        {
            auto ts = u.text_style(11.0f, st.font_regular);
            u.text(inner, c.subtitle, th.text_dim, ALIGN_LEFT);
        }

        if (in.clicked && avail && !active)
        {
            st.switch_pending = true;
            st.next_backend = c.backend;
            st.next_rhi_api = c.rhi_api;
        }
    }

    col.space(6.0f);
    // Section 2: Workspace navigation with springy animated selection indicator.
    {
        auto ts = u.text_style(11.0f, st.font_bold);
        u.text(col.next(18.0f), "WORKSPACE", th.text_dim, ALIGN_LEFT);
    }
    constexpr const char *TABS[] = {"Overview & Glass Lab", "Controls & Theme",
                                    "Architecture & Caps"};
    rect nav_rects[3];
    for (i32 i = 0; i < 3; ++i) nav_rects[i] = col.next(34.0f);

    const rect pill_target = nav_rects[std::clamp(st.tab, 0, 2)];
    const rect animated_pill =
        u.animate_rect("nav_pill"_id, pill_target, {.spec = {360.0f, 0.86f}});
    u.draw_rounded_rect(animated_pill, with_alpha(st.accent, st.mood == 2 ? 36 : 46), 8.0f);
    u.draw_rounded_rect(
        rect::make(animated_pill.x + 2.0f, animated_pill.y + 7.0f, 3.0f, animated_pill.h - 14.0f),
        st.accent, 1.5f);

    for (i32 i = 0; i < 3; ++i)
    {
        const interaction in = u.interact(id_child("nav_tab"_id, i), nav_rects[i]);
        if (in.hovered) u.set_cursor(cursor::HAND);
        if (in.hovered && st.tab != i)
            u.draw_rounded_rect(nav_rects[i], with_alpha(th.widget_hover, 120), 8.0f);
        auto ts = u.text_style(13.0f, st.tab == i ? st.font_bold : st.font_regular);
        u.text(nav_rects[i].pad(14.0f, 0.0f), TABS[i], st.tab == i ? th.text : th.text_dim,
               ALIGN_LEFT);
        if (in.clicked) st.tab = i;
    }

    // Bottom pinned device card + VSync toggle.
    rect footer = col.cut_bottom(88.0f);
    const color footer_bg = st.mood == 2 ? color{226, 234, 246, 210} : color{255, 255, 255, 16};
    u.draw_rounded_rect(footer, footer_bg, 10.0f);
    draw_rounded_border(u, footer, th.border, 1.0f, 10.0f);
    column fc(footer.pad(10.0f), 6.0f);
    {
        auto ts = u.text_style(11.0f, st.font_bold);
        u.text(fc.next(16.0f), "ACTIVE DEVICE", th.text_dim, ALIGN_LEFT);
    }
    {
        auto ts = u.text_style(11.5f, st.font_regular);
        u.text_ellipsis(fc.next(18.0f), st.device_label, th.text);
    }
    if (comp::switch_toggle(u, fc.next(24.0f), "VSync pacing", st.vsync, {.id = "vsync_sw"_id}))
        st.vsync_dirty = true;
}

void draw_overview_tab(ui &u, rect area, studio_state &st)
{
    const theme &th = u.th();
    column col(area, 12.0f);

    // 1. Top 3 KPI Metric Cards.
    const rect kpi_row_r = col.next(88.0f);
    track_row kpis(kpi_row_r, {track_size::flex(1), track_size::flex(1), track_size::flex(1.25f)},
                   12.0f);

    auto draw_kpi = [&](rect r, const char *eyebrow, const char *value, const char *sub,
                        color bar_col, f32 frac)
    {
        draw_glass_surface(u, r, st, 14.0f);
        column kc(r.pad(14.0f, 12.0f), 4.0f);
        {
            auto ts = u.text_style(11.0f, st.font_bold);
            u.text(kc.next(15.0f), eyebrow, th.text_dim, ALIGN_LEFT);
        }
        {
            auto ts = u.text_style(22.0f, st.font_bold);
            u.text_ellipsis(kc.next(28.0f), value, th.text);
        }
        rect foot = kc.next(16.0f);
        if (frac >= 0.0f)
        {
            const rect bar = foot.cut_right(66.0f).pad(0.0f, 5.0f);
            u.draw_rounded_rect(bar, with_alpha(th.border, 110), 3.0f);
            u.draw_rounded_rect(rect::make(bar.x, bar.y, bar.w * clampf(frac, 0.05f, 1.0f), bar.h),
                                bar_col, 3.0f);
        }
        {
            auto ts = u.text_style(11.5f, st.font_regular);
            u.text_ellipsis(foot, sub, th.text_dim);
        }
    };

    char fps_str[32], ms_str[32], sub_ms[48];
    std::snprintf(fps_str, sizeof(fps_str), "%.1f FPS", st.smooth_fps);
    std::snprintf(ms_str, sizeof(ms_str), "%.2f ms", st.last_ms);
    f32 min_ms = 999.0f, max_ms = 0.0f, sum_ms = 0.0f;
    for (i32 i = 0; i < st.history_count; ++i)
    {
        const f32 v = st.frame_ms[static_cast<usize>(i)];
        min_ms = min2(min_ms, v);
        max_ms = max2(max_ms, v);
        sum_ms += v;
    }
    const f32 avg_ms = st.history_count > 0 ? sum_ms / static_cast<f32>(st.history_count) : 16.6f;
    if (st.history_count == 0) min_ms = 0.0f;
    std::snprintf(sub_ms, sizeof(sub_ms), "avg %.2f · peak %.2f ms", avg_ms, max_ms);

    draw_kpi(kpis.next(), "FRAME RATE", fps_str,
             st.vsync ? "VSync synchronized" : "Uncapped pacing", st.accent,
             st.smooth_fps / 144.0f);
    draw_kpi(kpis.next(), "FRAME TIME", ms_str, sub_ms,
             avg_ms <= 17.5f ? color{52, 211, 153, 255} : color{251, 191, 36, 255},
             1.0f - clampf(avg_ms / 28.0f, 0.0f, 0.90f));
    draw_kpi(kpis.next(), "ACTIVE RENDERER", short_backend_label(st), st.device_label.c_str(),
             st.accent, -1.0f);

    // 2. Live Frame-Time Sparkline Card.
    const rect chart_card = col.next(152.0f);
    draw_glass_surface(u, chart_card, st, 14.0f);
    {
        column cc(chart_card.pad(14.0f, 12.0f), 8.0f);
        rect hdr = cc.next(24.0f);
        const rect rst = hdr.cut_right(86.0f);
        if (u.button(rst, "Reset", "reset_hist"_id))
        {
            st.history_head = 0;
            st.history_count = 0;
            st.frame_ms.fill(0.0f);
        }
        {
            auto ts = u.text_style(14.0f, st.font_bold);
            u.text(hdr.cut_left(190.0f), "Live Frame Timing", th.text, ALIGN_LEFT);
        }
        {
            auto ts = u.text_style(11.5f, st.font_regular);
            char leg[96];
            std::snprintf(leg, sizeof(leg), "min %.2f ms · avg %.2f ms · max %.2f ms", min_ms,
                          avg_ms, max_ms);
            u.text(hdr, leg, th.text_dim, ALIGN_LEFT);
        }

        const rect plot = cc.remaining();
        u.draw_rounded_rect(plot, with_alpha(th.bg, st.mood == 2 ? 130 : 120), 8.0f);
        const rect inner = plot.pad(8.0f, 8.0f);
        const f32 ceiling = max2(20.0f, max_ms * 1.15f);

        // 16.6 ms (60 Hz) and 8.3 ms (120 Hz) reference hairlines (drawn behind bars).
        auto guide_line = [&](f32 ms)
        {
            if (ms > ceiling) return;
            const f32 y = inner.bottom() - (ms / ceiling) * inner.h;
            u.draw_rect(rect::make(inner.x, y, inner.w, 1.0f), with_alpha(th.text_dim, 55));
        };
        guide_line(16.67f);
        guide_line(8.33f);

        const f32 step = inner.w / static_cast<f32>(studio_state::HISTORY);
        const f32 bar_w = max2(2.0f, step - 2.0f);
        for (i32 i = 0; i < st.history_count; ++i)
        {
            const i32 idx = (st.history_head - st.history_count + i + studio_state::HISTORY) %
                            studio_state::HISTORY;
            const f32 v = st.frame_ms[static_cast<usize>(idx)];
            const f32 h = clampf((v / ceiling) * inner.h, 2.0f, inner.h);
            const f32 x =
                inner.x + static_cast<f32>(studio_state::HISTORY - st.history_count + i) * step;
            const color bar_c =
                v > 25.0f ? color{244, 114, 182, 235}
                          : (v > 17.5f ? color{251, 191, 36, 225} : with_alpha(st.accent, 215));
            u.draw_rounded_rect(rect::make(x, inner.bottom() - h, bar_w, h), bar_c, 2.0f);
        }

        // Draw crisp reference labels on the left so they never collide with bars.
        auto guide_label = [&](f32 ms, const char *tag)
        {
            if (ms > ceiling) return;
            const f32 y = inner.bottom() - (ms / ceiling) * inner.h;
            const rect lr = rect::make(inner.x + 2.0f, max2(inner.y, y - 14.0f), 46.0f, 13.0f);
            u.draw_rounded_rect(lr, with_alpha(th.bg, 195), 3.0f);
            auto ts = u.text_style(10.0f, st.font_regular);
            u.text(lr, tag, th.text_dim, ALIGN_CENTER);
        };
        guide_label(16.67f, "16.6ms");
        guide_label(8.33f, "8.3ms");
    }

    // 3. Bottom Interactive Glass & Mood Lab Card.
    const rect lab_card = col.remaining();
    if (lab_card.h > 80.0f)
    {
        draw_glass_surface(u, lab_card, st, 14.0f);
        track_row split(lab_card.pad(16.0f), {track_size::flex(1.05f), track_size::flex(1.0f)},
                        18.0f);

        // Left: Glass & Mood controls.
        column left(split.next(), 10.0f);
        {
            auto ts = u.text_style(14.5f, st.font_bold);
            u.text(left.next(20.0f), "Frosted Glass & Mood Lab", th.text, ALIGN_LEFT);
        }
        {
            auto ts = u.text_style(12.0f, st.font_regular);
            u.text(left.next(18.0f),
                   "Real-time backdrop blur & theme controls — identical on every GPU backend.",
                   th.text_dim, ALIGN_LEFT);
        }
        static constexpr const char *MOODS[] = {"Aurora", "Obsidian", "Daylight"};
        if (comp::segmented(u, left.next(32.0f), MOODS, st.mood, {.id = "mood_seg"_id}))
            st.theme_dirty = true;
        u.slider_float(left.next(u.control_h()), "Backdrop blur (px)", st.blur_radius, 0.0f, 28.0f,
                       "blur_sl"_id, "%.0f");
        u.slider_float(left.next(u.control_h()), "Glass tint", st.glass_alpha, 0.05f, 0.65f,
                       "tint_sl"_id, "%.2f");
        comp::switch_toggle(u, left.next(26.0f), "Animate ambient glows", st.animate_bg,
                            {.id = "anim_sw"_id});

        // Right: Live Glass Lens Preview Stage.
        const rect stage = split.next();
        if (stage.w > 60.0f && stage.h > 60.0f)
        {
            region clip = u.region(stage, "glass_stage"_id);
            const rect s = clip.content();
            u.draw_rounded_rect(s, color{18, 22, 42, 255}, 12.0f);
            // Vivid diagonal stripes & geometric accents behind the lens.
            u.draw_rounded_rect(rect::make(s.x + 14.0f, s.y + 14.0f, s.w * 0.48f, s.h * 0.56f),
                                st.accent, 14.0f);
            u.draw_rounded_rect(rect::make(s.right() - s.w * 0.50f - 14.0f,
                                           s.bottom() - s.h * 0.56f - 14.0f, s.w * 0.50f,
                                           s.h * 0.56f),
                                color{244, 114, 182, 255}, 14.0f);
            u.draw_rounded_rect(
                rect::make(s.x + s.w * 0.34f, s.y + s.h * 0.16f, s.w * 0.36f, s.h * 0.68f),
                color{251, 191, 36, 235}, 18.0f);

            // Frosted lens floating in the center.
            const rect lens = s.pad(26.0f, 22.0f);
            draw_glass_surface(u, lens, st, 14.0f);
            column lc(lens.pad(14.0f), 4.0f);
            {
                auto ts = u.text_style(14.0f, st.font_bold);
                u.text(lc.next(20.0f), "Live Glass Lens", th.text, ALIGN_LEFT);
            }
            {
                char meta[64];
                std::snprintf(meta, sizeof(meta), "blur %.0f px · alpha %.0f%%", st.blur_radius,
                              st.glass_alpha * 100.0f);
                auto ts = u.text_style(12.0f, st.font_regular);
                u.text(lc.next(18.0f), meta, th.text_dim, ALIGN_LEFT);
            }
            lc.space(4.0f);
            rect badge_row = lc.next(22.0f);
            draw_pill(u, badge_row.cut_left(136.0f), short_backend_label(st),
                      with_alpha(st.accent, 215), color{12, 16, 24, 255}, st.font_bold, 11.0f);
        }
    }
}

void draw_controls_tab(ui &u, rect area, studio_state &st)
{
    const theme &th = u.th();
    track_row cols(area, {track_size::flex(1.1f), track_size::flex(1.0f)}, 12.0f);

    // Left Card: Interactive Widgets & Persistent State.
    const rect left_card = cols.next();
    draw_glass_surface(u, left_card, st, 14.0f);
    {
        column c(left_card.pad(16.0f), 10.0f);
        {
            auto ts = u.text_style(15.0f, st.font_bold);
            u.text(c.next(22.0f), "Widget Parity Across Backends", th.text, ALIGN_LEFT);
        }
        {
            auto ts = u.text_style(12.0f, st.font_regular);
            u.text(c.next(18.0f),
                   "Interact here, then switch renderers in the sidebar — state stays intact.",
                   th.text_dim, ALIGN_LEFT);
        }

        row btns(c.next(34.0f), 8.0f);
        char click_lbl[48];
        std::snprintf(click_lbl, sizeof(click_lbl), "Primary (%d)", st.clicks);
        if (u.button(btns.next(130.0f), click_lbl, "btn_pri"_id, {.role = "primary"_id}))
        {
            ++st.clicks;
            st.demo_progress = clampf(st.demo_progress + 0.08f, 0.0f, 1.0f);
        }
        if (u.button(btns.next(106.0f), "Reset", "btn_rst"_id))
        {
            st.clicks = 0;
            st.demo_progress = 0.25f;
        }
        if (u.button(btns.next(116.0f), "Send Toast", "btn_toast"_id))
            st.toasts.push("Rendered identically across SDL3, Vulkan & SlangRHI!");

        c.space(2.0f);
        {
            auto ts = u.text_style(11.5f, st.font_bold);
            u.text(c.next(16.0f), "PERSISTENT NOTE (TEXT FIELD)", th.text_dim, ALIGN_LEFT);
        }
        u.text_field(c.next(34.0f), st.note, "note_field"_id);

        c.space(2.0f);
        {
            auto ts = u.text_style(11.5f, st.font_bold);
            u.text(c.next(16.0f), "SEGMENTED MODE", th.text_dim, ALIGN_LEFT);
        }
        static constexpr const char *DENSITIES[] = {"Compact", "Balanced", "Spacious"};
        comp::segmented(u, c.next(32.0f), DENSITIES, st.density, {.id = "dens_seg"_id});

        c.space(2.0f);
        comp::switch_toggle(u, c.next(26.0f), "Show grid guides", st.opt_grid,
                            {.id = "sw_grid"_id});
        comp::switch_toggle(u, c.next(26.0f), "Collect live telemetry", st.opt_metrics,
                            {.id = "sw_met"_id});
        u.slider_float(c.next(u.control_h()), "Progress", st.demo_progress, 0.0f, 1.0f,
                       "prog_sl"_id, "%.2f");
    }

    // Right Card: Live Accent & Color Studio.
    const rect right_card = cols.next();
    draw_glass_surface(u, right_card, st, 14.0f);
    {
        column c(right_card.pad(16.0f), 10.0f);
        {
            auto ts = u.text_style(15.0f, st.font_bold);
            u.text(c.next(22.0f), "Accent & Palette Studio", th.text, ALIGN_LEFT);
        }
        {
            auto ts = u.text_style(12.0f, st.font_regular);
            u.text(c.next(18.0f), "Pick a preset or fine-tune RGBA live.", th.text_dim, ALIGN_LEFT);
        }

        // Preset color swatches.
        const rect sw_row_r = c.next(36.0f);
        row sw_row(sw_row_r, 10.0f);
        for (i32 i = 0; i < static_cast<i32>(std::size(ACCENTS)); ++i)
        {
            const rect sw = sw_row.next(34.0f);
            const interaction in = u.interact(id_child("swatch"_id, i), sw);
            if (in.hovered) u.set_cursor(cursor::HAND);
            const bool sel = st.accent.r == ACCENTS[i].value.r &&
                             st.accent.g == ACCENTS[i].value.g && st.accent.b == ACCENTS[i].value.b;
            u.draw_rounded_rect(sw.pad(sel ? 3.0f : 1.0f), ACCENTS[i].value, 17.0f);
            if (sel || in.hovered)
                draw_rounded_border(u, sw, sel ? th.text : with_alpha(th.text, 140), 2.0f, 17.0f);
            if (in.clicked)
            {
                st.accent = ACCENTS[i].value;
                st.theme_dirty = true;
            }
        }

        c.space(2.0f);
        {
            auto ts = u.text_style(11.5f, st.font_bold);
            u.text(c.next(16.0f), "CUSTOM RGBA ACCENT", th.text_dim, ALIGN_LEFT);
        }
        if (comp::color_edit(u, c.next(34.0f), st.accent, {.id = "accent_ed"_id, .alpha = false}))
            st.theme_dirty = true;

        c.space(6.0f);
        // Live accented preview card.
        const rect preview = c.next(132.0f);
        u.draw_rounded_rect(preview, with_alpha(st.accent, st.mood == 2 ? 26 : 32), 12.0f);
        draw_rounded_border(u, preview, with_alpha(st.accent, 140), 1.0f, 12.0f);
        column pc(preview.pad(14.0f), 8.0f);
        {
            auto ts = u.text_style(14.0f, st.font_bold);
            u.text(pc.next(20.0f), "Live Theme Preview", th.text, ALIGN_LEFT);
        }
        {
            char hex[32];
            std::snprintf(hex, sizeof(hex), "Accent #%02X%02X%02X · %.0f%% complete", st.accent.r,
                          st.accent.g, st.accent.b, st.demo_progress * 100.0f);
            auto ts = u.text_style(12.0f, st.font_regular);
            u.text(pc.next(18.0f), hex, th.text_dim, ALIGN_LEFT);
        }
        const rect track = pc.next(10.0f);
        u.draw_rounded_rect(track, with_alpha(th.bg, 140), 5.0f);
        u.draw_rounded_rect(
            rect::make(track.x, track.y, track.w * clampf(st.demo_progress, 0.02f, 1.0f), track.h),
            st.accent, 5.0f);
        rect sync_row = pc.next(24.0f);
        draw_pill(u, sync_row.cut_left(140.0f), "THEME SYNCHRONIZED", st.accent,
                  darken(st.accent, 0.85f), st.font_bold, 10.5f);
    }
}

void draw_architecture_tab(ui &u, rect area, const studio_state &st)
{
    const theme &th = u.th();
    column col(area, 12.0f);

    // 1. Visual 3-Layer Dear ImGui-Style Separation Diagram.
    const rect diag_card = col.next(214.0f);
    draw_glass_surface(u, diag_card, st, 14.0f);
    {
        column c(diag_card.pad(16.0f), 10.0f);
        {
            auto ts = u.text_style(15.0f, st.font_bold);
            u.text(c.next(22.0f), "Dear ImGui-Style Orthogonal Architecture", th.text, ALIGN_LEFT);
        }
        {
            auto ts = u.text_style(12.0f, st.font_regular);
            u.text(c.next(18.0f),
                   "Platform input/windowing and GPU rendering are decoupled — swap only step 3.",
                   th.text_dim, ALIGN_LEFT);
        }

        track_row layers(c.remaining(),
                         {track_size::flex(1), track_size::fixed(24), track_size::flex(1),
                          track_size::fixed(24), track_size::flex(1)},
                         4.0f);

        auto draw_layer = [&](rect r, const char *step, const char *title, const char *line1,
                              const char *line2, bool highlight)
        {
            const color neutral_bg =
                st.mood == 2 ? color{232, 238, 248, 220} : color{255, 255, 255, 18};
            const color neutral_pill =
                st.mood == 2 ? color{206, 216, 232, 220} : color{255, 255, 255, 28};
            u.draw_rounded_rect(r, highlight ? with_alpha(st.accent, 34) : neutral_bg, 12.0f);
            draw_rounded_border(u, r, highlight ? st.accent : th.border, highlight ? 1.5f : 1.0f,
                                12.0f);
            column lc(r.pad(12.0f), 4.0f);
            rect step_row = lc.next(20.0f);
            draw_pill(u, step_row.cut_left(74.0f), step, highlight ? st.accent : neutral_pill,
                      highlight ? color{12, 16, 24, 255} : th.text, st.font_bold, 10.0f);
            {
                auto ts = u.text_style(13.5f, st.font_bold);
                u.text(lc.next(20.0f), title, th.text, ALIGN_LEFT);
            }
            {
                auto ts = u.text_style(11.5f, st.font_regular);
                u.text(lc.next(18.0f), line1, th.text_dim, ALIGN_LEFT);
                u.text(lc.next(18.0f), line2, th.text_dim, ALIGN_LEFT);
            }
        };

        draw_layer(layers.next(), "PLATFORM", "SDL3 Host", "SDL_Window · High-DPI",
                   "sdl3_pump · Chrome", false);
        {
            auto ts = u.text_style(18.0f, st.font_bold);
            u.text(layers.next(), "→", st.accent, ALIGN_CENTER);
        }
        draw_layer(layers.next(), "CORE UI", "PufferUI Context", "Rect Cutting · Widgets",
                   "Zero GPU Headers", false);
        {
            auto ts = u.text_style(18.0f, st.font_bold);
            u.text(layers.next(), "→", st.accent, ALIGN_CENTER);
        }
        draw_layer(layers.next(), "RENDERER", short_backend_label(st), "sdl3_backend_init()",
                   "SDL3 / Vulkan / SlangRHI", true);
    }

    // 2. Live Device Capabilities Card.
    const rect caps_card = col.remaining();
    if (caps_card.h > 80.0f)
    {
        draw_glass_surface(u, caps_card, st, 14.0f);
        column c(caps_card.pad(16.0f), 10.0f);
        {
            auto ts = u.text_style(15.0f, st.font_bold);
            u.text(c.next(22.0f), "Live Backend Capabilities", th.text, ALIGN_LEFT);
        }

        struct cap_info
        {
            backend_caps flag;
            const char *name;
            const char *desc;
        };
        constexpr cap_info CAPS[] = {
            {backend_caps::RENDER_TARGETS, "RENDER_TARGETS", "Offscreen targets & backdrop blur"},
            {backend_caps::SCISSOR, "SCISSOR", "Hardware pixel-accurate clip rectangles"},
            {backend_caps::STREAMING_TEXTURES, "STREAMING_TEXTURES",
             "Incremental font atlas & texture uploads"},
            {backend_caps::SHARED_DEVICE, "SHARED_DEVICE",
             "Multi-window rendering on one GPU device"},
            {backend_caps::READ_PIXELS, "READ_PIXELS",
             "Framebuffer readback for eyedropper & tests"},
        };

        for (const auto &ci : CAPS)
        {
            const rect row_r = c.next(30.0f);
            if (row_r.h <= 0.0f) break;
            const bool ok = has_cap(st.caps, ci.flag);
            const color cap_row_bg =
                st.mood == 2 ? color{234, 240, 250, 210} : color{255, 255, 255, 16};
            u.draw_rounded_rect(row_r, cap_row_bg, 8.0f);
            rect inner = row_r.pad(10.0f, 4.0f);
            const rect pill = inner.cut_right(92.0f);
            draw_pill(u, pill, ok ? "SUPPORTED" : "FALLBACK",
                      ok ? color{52, 211, 153, 45} : color{251, 191, 36, 45},
                      ok ? color{52, 211, 153, 255} : color{251, 191, 36, 255}, st.font_bold,
                      10.0f);
            {
                auto ts = u.text_style(12.0f, st.font_bold);
                u.text(inner.cut_left(165.0f), ci.name, th.text, ALIGN_LEFT);
            }
            {
                auto ts = u.text_style(12.0f, st.font_regular);
                u.text_ellipsis(inner, ci.desc, th.text_dim);
            }
        }
    }
}

void draw_studio(ui &u, window &win, studio_state &st, f64 time)
{
    const theme &th = u.th();
    rect screen = rect::make(0.0f, 0.0f, win.area.w, win.area.h);

    draw_studio_backdrop(u, screen, st, time);

    // Custom borderless titlebar with native OS drag/maximize/close.
    const titlebar_result tb = u.titlebar(win, screen, "PufferUI Backend Studio");
    if (tb.free.w > 220.0f)
    {
        rect extra = tb.free.pad(8.0f, 8.0f);
        const rect pill = extra.cut_right(168.0f);
        draw_pill(u, pill, short_backend_label(st), with_alpha(st.accent, 42), st.accent,
                  st.font_bold, 11.5f);
    }

    // Main two-pane workspace.
    const rect body = screen.pad(14.0f);
    track_row main_split(body, {track_size::fixed(258.0f), track_size::flex(1)}, 14.0f);
    draw_sidebar(u, main_split.next(), st);

    const rect content = main_split.next();
    if (st.tab == 0)
        draw_overview_tab(u, content, st);
    else if (st.tab == 1)
        draw_controls_tab(u, content, st);
    else
        draw_architecture_tab(u, content, st);

    // Toast overlay in top-right of workspace.
    comp::toast_draw(u, content, st.toasts, {.id = "studio_toasts"_id});
}

renderer_backend default_backend()
{
    if (renderer_backend_available(renderer_backend::SLANG_RHI)) return renderer_backend::SLANG_RHI;
    if (renderer_backend_available(renderer_backend::VULKAN)) return renderer_backend::VULKAN;
    return renderer_backend::SDL3;
}

// Holds the orthogonal Platform (SDL3) + Renderer (SDL3 / Vulkan / SlangRHI) + Core objects.
struct studio_host
{
    SDL_Window *sdl_win = nullptr;
    sdl3_backend_handle gpu{};
    render_surface *surface = nullptr;
    context *ctx = nullptr;
    window *win = nullptr;
    bool selftest = false;
    bool sdl_inited = false;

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

    bool attach(studio_state &st, i32 x, i32 y, i32 w, i32 h, bool preserve_pos)
    {
        // 1. Platform layer (SDL3 window + input) — identical for every renderer.
#if defined(__EMSCRIPTEN__)
        double css_w = static_cast<double>(w), css_h = static_cast<double>(h);
        if (emscripten_get_element_css_size("#canvas", &css_w, &css_h) == EMSCRIPTEN_RESULT_SUCCESS &&
            css_w > 64.0 && css_h > 64.0)
        {
            w = static_cast<i32>(css_w);
            h = static_cast<i32>(css_h);
        }
        const SDL_WindowFlags win_flags =
            SDL_WINDOW_RESIZABLE | static_cast<SDL_WindowFlags>(sdl3_window_flags_for(st.backend));
#else
        const SDL_WindowFlags win_flags =
            SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE |
            static_cast<SDL_WindowFlags>(sdl3_window_flags_for(st.backend)) |
            (selftest ? SDL_WINDOW_HIDDEN : static_cast<SDL_WindowFlags>(0));
#endif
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

        surface = gpu.device->create_surface(sdl_win);
        ctx = surface ? create_context(gpu.device, surface) : nullptr;
        int wx = 0, wy = 0, ww = w, wh = h;
        SDL_GetWindowPosition(sdl_win, &wx, &wy);
        SDL_GetWindowSize(sdl_win, &ww, &wh);
        win = ctx ? add_window(ctx, sdl_win, surface,
                               rect::make(static_cast<f32>(wx), static_cast<f32>(wy),
                                          static_cast<f32>(ww), static_cast<f32>(wh)))
                  : nullptr;
        if (!ctx || !win)
        {
            shutdown_renderer_and_window();
            return false;
        }

        install_window_chrome(ctx, *win);
        set_clipboard(ctx, sdl3_system_clipboard());
        auto load_bundled = [&](const char *rel) -> font_handle
        {
            if (const char *base = SDL_GetBasePath())
            {
                const std::string local = std::string(base) + "assets/" + rel;
                const font_handle f = load_font(ctx, local.c_str());
                if (f != FONT_INVALID) return f;
            }
            return load_font(ctx, (std::string(PUFFERUI_ASSET_DIR) + "/" + rel).c_str());
        };
        st.font_regular = load_bundled("fonts/DejaVuSans.ttf");
        st.font_bold = load_bundled("fonts/DejaVuSans-Bold.ttf");
        if (st.font_bold == FONT_INVALID) st.font_bold = st.font_regular;
        set_theme(ctx, build_theme(st));
        gpu.device->set_vsync(st.vsync);
        st.theme_dirty = false;
        st.vsync_dirty = false;
        st.caps = gpu.device->caps();
        st.device_label = (st.backend == renderer_backend::SLANG_RHI)
                              ? std::string(slang_rhi_device_name(gpu.device))
                              : std::string(renderer_backend_name(st.backend));
        return true;
    }

    bool hot_swap(studio_state &st, renderer_backend target, slang_rhi_api target_rhi)
    {
        int wx = 0, wy = 0, ww = 1160, wh = 700;
        if (sdl_win)
        {
            SDL_GetWindowPosition(sdl_win, &wx, &wy);
            SDL_GetWindowSize(sdl_win, &ww, &wh);
        }
        const renderer_backend prev_b = st.backend;
        const slang_rhi_api prev_rhi = st.rhi_api;

        shutdown_renderer_and_window();
        st.backend = target;
        st.rhi_api = target_rhi;
        if (!attach(st, wx, wy, ww, wh, true))
        {
            st.backend = prev_b;
            st.rhi_api = prev_rhi;
            attach(st, wx, wy, ww, wh, true);
            st.toasts.push("Backend switch failed; restored previous renderer.");
            return false;
        }
        char msg[160];
        std::snprintf(msg, sizeof(msg), "Switched renderer to %s", short_backend_label(st));
        st.toasts.push(msg);
        return true;
    }
};
} // namespace

int main(int argc, char **argv)
{
    studio_state st{};
    st.backend = default_backend();
    i32 max_frames = 12;
    bool selftest = false;
    const char *screenshot_path = nullptr;
    bool test_hotswap = false;
    parse_renderer_backend(argc, argv, st.backend, &st.rhi_api);
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--selftest") == 0)
            selftest = true;
        else if (std::strcmp(argv[i], "--test-hotswap") == 0)
            test_hotswap = true;
        else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
            max_frames = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc)
            screenshot_path = argv[++i];
    }
    if (!renderer_backend_available(st.backend))
    {
        std::fprintf(stderr, "Requested backend '%s' is not enabled in this build.\n",
                     renderer_backend_name(st.backend));
        return 1;
    }

    if (selftest && st.backend == renderer_backend::SDL3)
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;

    studio_host host{};
    host.selftest = selftest;
    host.sdl_inited = true;
    if (!host.attach(st, 0, 0, 1160, 700, false))
    {
        SDL_Quit();
        return 1;
    }

    // 3. Frame loop — identical regardless of which renderer backend is active.
    bool running = true;
    f64 now = 0.0;
    u64 last = SDL_GetPerformanceCounter();
    const f64 freq = static_cast<f64>(SDL_GetPerformanceFrequency());
    i32 frame = 0;
    i32 total_violations = 0;

    while (running)
    {
        if (sdl3_pump(host.ctx) || host.win->close_requested) running = false;

        int wx = 0, wy = 0, ww = 0, wh = 0;
        SDL_GetWindowPosition(host.sdl_win, &wx, &wy);
        SDL_GetWindowSize(host.sdl_win, &ww, &wh);
        if (ww > 0 && wh > 0 &&
            (static_cast<f32>(ww) != host.win->client.w ||
             static_cast<f32>(wh) != host.win->client.h ||
             static_cast<f32>(wx) != host.win->client.x ||
             static_cast<f32>(wy) != host.win->client.y))
        {
            set_window_client(*host.win, rect::make(static_cast<f32>(wx), static_cast<f32>(wy),
                                                    static_cast<f32>(ww), static_cast<f32>(wh)));
        }

        if (st.theme_dirty)
        {
            set_theme(host.ctx, build_theme(st));
            st.theme_dirty = false;
        }
        if (st.vsync_dirty)
        {
            host.gpu.device->set_vsync(st.vsync);
            st.vsync_dirty = false;
        }

        const u64 cur = SDL_GetPerformanceCounter();
        const f64 dt =
            selftest ? (1.0 / 60.0)
                     : clampf(static_cast<f32>(cur - last) / static_cast<f32>(freq), 0.0005f, 0.1f);
        last = cur;
        now += dt;

        // Record telemetry.
        if (st.opt_metrics)
        {
            const f32 ms = static_cast<f32>(dt * 1000.0);
            st.last_ms = ms;
            st.frame_ms[static_cast<usize>(st.history_head)] = ms;
            st.history_head = (st.history_head + 1) % studio_state::HISTORY;
            if (st.history_count < studio_state::HISTORY) ++st.history_count;
            const f32 inst_fps = ms > 0.01f ? 1000.0f / ms : 60.0f;
            st.smooth_fps = st.smooth_fps * 0.90f + inst_fps * 0.10f;
        }

        if (selftest && !screenshot_path)
            st.tab = (frame / 4) % 3; // Exercise all 3 studio workspaces in selftest.
        if (selftest && test_hotswap && frame == 4 &&
            renderer_backend_available(renderer_backend::VULKAN))
        {
            st.switch_pending = true;
            st.next_backend = renderer_backend::VULKAN;
            st.next_rhi_api = slang_rhi_api::AUTO;
        }
        if (selftest && test_hotswap && frame == 8 &&
            renderer_backend_available(renderer_backend::SLANG_RHI))
        {
            st.switch_pending = true;
            st.next_backend = renderer_backend::SLANG_RHI;
            st.next_rhi_api = slang_rhi_api::VULKAN;
        }

        begin_frame(host.ctx, *host.win, now, dt);
        {
            ui u(host.ctx);
            draw_studio(u, *host.win, st, now);
        }
        end_frame(host.ctx);

        total_violations += violation_count(host.ctx);

        if (screenshot_path && frame + 1 >= max_frames)
        {
            i32 pw = 0, ph = 0;
            host.surface->output_size(pw, ph);
            if (pw > 0 && ph > 0)
            {
                std::vector<u8> rgba(static_cast<usize>(pw) * static_cast<usize>(ph) * 4);
                if (host.gpu.device->read_pixels(host.surface->scene_target(), 0, 0, pw, ph,
                                                 rgba.data()))
                {
                    SDL_Surface *surf =
                        SDL_CreateSurfaceFrom(pw, ph, SDL_PIXELFORMAT_RGBA32, rgba.data(), pw * 4);
                    if (surf)
                    {
                        SDL_SaveBMP(surf, screenshot_path);
                        SDL_DestroySurface(surf);
                    }
                }
            }
        }

        // Live hot-swap requested from the sidebar (happens cleanly between frames).
        if (st.switch_pending)
        {
            st.switch_pending = false;
            host.hot_swap(st, st.next_backend, st.next_rhi_api);
        }

        if (selftest && ++frame >= max_frames) running = false;
#if defined(__EMSCRIPTEN__)
        pui_web_await_frame();
#endif
    }

    // 4. Reverse-order teardown: context -> surface -> renderer -> window -> SDL.
    host.shutdown_renderer_and_window();
    SDL_Quit();

    if (selftest)
    {
        if (total_violations != 0)
        {
            std::fprintf(stderr, "FAIL backends_manual (%s): %d violation(s)\n",
                         st.device_label.c_str(), total_violations);
            return 1;
        }
        std::printf("ok   backends_manual (%s)\n", st.device_label.c_str());
    }
    return total_violations == 0 ? 0 : 1;
}
