// Offscreen SlangRHI backend contract, blending, scissor, texture, blur and
// backend-switching regressions (runs across available SlangRHI graphics APIs).
#include <pufferui/pufferui.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace pui;

namespace
{
i32 failures = 0;

#define REQUIRE(x)                                                                                 \
    do                                                                                             \
    {                                                                                              \
        if (!(x))                                                                                  \
        {                                                                                          \
            std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x);                                   \
            ++failures;                                                                            \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

bool approx(u8 actual, u8 expected, i32 tol = 2)
{
    return std::abs(static_cast<i32>(actual) - static_cast<i32>(expected)) <= tol;
}

bool test_backend_parsing()
{
    REQUIRE(renderer_backend_available(renderer_backend::SLANG_RHI));
    REQUIRE(std::strcmp(renderer_backend_name(renderer_backend::SDL3), "SDL3") == 0);
    REQUIRE(std::strcmp(renderer_backend_name(renderer_backend::VULKAN), "Vulkan") == 0);
    REQUIRE(std::strcmp(renderer_backend_name(renderer_backend::SLANG_RHI), "SlangRHI") == 0);

    renderer_backend b = renderer_backend::SDL3;
    slang_rhi_api api = slang_rhi_api::AUTO;
    char arg0[] = "app";
    char arg1[] = "--backend";
    char arg2[] = "slang-d3d12";
    char *argv1[] = {arg0, arg1, arg2};
    REQUIRE(parse_renderer_backend(3, argv1, b, &api));
    REQUIRE(b == renderer_backend::SLANG_RHI && api == slang_rhi_api::D3D12);

    char arg3[] = "--backend=slang-vulkan";
    char *argv2[] = {arg0, arg3};
    REQUIRE(parse_renderer_backend(2, argv2, b, &api));
    REQUIRE(b == renderer_backend::SLANG_RHI && api == slang_rhi_api::VULKAN);

    char arg4[] = "--backend=vulkan";
    char *argv3[] = {arg0, arg4};
    REQUIRE(parse_renderer_backend(2, argv3, b, &api));
    REQUIRE(b == renderer_backend::VULKAN);

    char arg5[] = "--backend=sdl3";
    char *argv4[] = {arg0, arg5};
    REQUIRE(parse_renderer_backend(2, argv4, b, &api));
    REQUIRE(b == renderer_backend::SDL3);

    char arg6[] = "--backend=webgpu";
    char *argv5[] = {arg0, arg6};
    REQUIRE(parse_renderer_backend(2, argv5, b, &api));
    REQUIRE(b == renderer_backend::SLANG_RHI && api == slang_rhi_api::WGPU);

    char arg7[] = "--backend=slang-webgpu";
    char *argv6[] = {arg0, arg7};
    REQUIRE(parse_renderer_backend(2, argv6, b, &api));
    REQUIRE(b == renderer_backend::SLANG_RHI && api == slang_rhi_api::WGPU);
    return true;
}

bool test_api_offscreen(slang_rhi_api api, bool required)
{
    render_device *dev = create_slang_rhi_device({.api = api, .validation = false});
    if (!dev)
    {
        if (required)
        {
            std::fprintf(stderr, "FAIL: create_slang_rhi_device(%s) returned null\n",
                         slang_rhi_api_name(api));
            ++failures;
            return false;
        }
        std::printf("skip SlangRHI (%s): unavailable on this machine\n", slang_rhi_api_name(api));
        return true;
    }
    REQUIRE(is_slang_rhi_device(dev));
    const char *raw_name = slang_rhi_device_name(dev);
    REQUIRE(raw_name && raw_name[0] != '\0');
    const std::string name(raw_name);

    const backend_caps caps = dev->caps();
    REQUIRE(has_cap(caps, backend_caps::RENDER_TARGETS));
    REQUIRE(has_cap(caps, backend_caps::SCISSOR));
    REQUIRE(has_cap(caps, backend_caps::STREAMING_TEXTURES));
    REQUIRE(has_cap(caps, backend_caps::SHARED_DEVICE));
    REQUIRE(has_cap(caps, backend_caps::READ_PIXELS));

    render_surface *surf =
        create_slang_rhi_surface(dev, {.window = nullptr, .width = 160, .height = 120});
    REQUIRE(surf);
    context *ctx = create_context(dev, surf);
    REQUIRE(ctx);
    window *win = add_window(ctx, nullptr, surf, rect::make(0, 0, 160, 120));
    REQUIRE(win);

    // 1. Clear, solid rect, straight-alpha blend, and scissor clip.
    begin_frame(ctx, *win, 0.0, 1.0 / 60.0);
    {
        ui u(ctx);
        u.draw_rect(rect::make(0, 0, 160, 120), color{20, 40, 60, 255});
        // Clipped red rectangle: only [30..60, 20..50] may paint.
        {
            region r = u.region(rect::make(30, 20, 30, 30), "clip_box"_id);
            u.draw_rect(rect::make(10, 10, 80, 80), color{220, 40, 30, 255});
        }
        // Semi-transparent green over background at [90..130, 20..60].
        u.draw_rect(rect::make(90, 20, 40, 40), color{0, 200, 0, 128});
    }
    end_frame(ctx);
    REQUIRE(violation_count(ctx) == 0);
    REQUIRE(slang_rhi_wait_idle(dev));

    std::vector<u8> px(160 * 120 * 4, 0);
    REQUIRE(dev->read_pixels(surf->scene_target(), 0, 0, 160, 120, px.data()));

    auto pixel = [&](i32 x, i32 y) -> const u8 *
    { return px.data() + (static_cast<usize>(y) * 160 + static_cast<usize>(x)) * 4; };

    // Background outside clip.
    if (!approx(pixel(15, 15)[0], 20) || !approx(pixel(15, 15)[1], 40) ||
        !approx(pixel(15, 15)[2], 60))
        std::fprintf(stderr, "pixel(15,15) = (%u,%u,%u,%u) expected (20,40,60,255)\n",
                     pixel(15, 15)[0], pixel(15, 15)[1], pixel(15, 15)[2], pixel(15, 15)[3]);
    REQUIRE(approx(pixel(15, 15)[0], 20) && approx(pixel(15, 15)[1], 40) &&
            approx(pixel(15, 15)[2], 60));
    // Inside clipped red rect.
    REQUIRE(approx(pixel(45, 35)[0], 220) && approx(pixel(45, 35)[1], 40) &&
            approx(pixel(45, 35)[2], 30));
    // Outside clipped red rect (would be red if scissor failed).
    REQUIRE(approx(pixel(75, 35)[0], 20) && approx(pixel(75, 35)[1], 40) &&
            approx(pixel(75, 35)[2], 60));
    // Straight-alpha blended green (~50% over {20, 40, 60} -> ~{10, 120, 30}).
    REQUIRE(approx(pixel(110, 40)[0], 10, 4) && approx(pixel(110, 40)[1], 120, 4) &&
            approx(pixel(110, 40)[2], 30, 4));

    // 2. Streaming texture creation + partial update_texture + UI blur + widgets.
    u8 tex_init[4 * 4 * 4];
    for (usize i = 0; i < 16; ++i)
    {
        tex_init[i * 4 + 0] = 0;
        tex_init[i * 4 + 1] = 0;
        tex_init[i * 4 + 2] = 255;
        tex_init[i * 4 + 3] = 255;
    }
    texture_handle tex = dev->create_texture(4, 4, tex_init);
    REQUIRE(tex);
    // Partial update bottom-right 2x2 to yellow.
    u8 yellow[2 * 2 * 4];
    for (usize i = 0; i < 4; ++i)
    {
        yellow[i * 4 + 0] = 255;
        yellow[i * 4 + 1] = 255;
        yellow[i * 4 + 2] = 0;
        yellow[i * 4 + 3] = 255;
    }
    dev->update_texture(tex, 2, 2, 2, 2, yellow);
    dev->set_texture_filter(tex, false);

    begin_frame(ctx, *win, 1.0 / 60.0, 1.0 / 60.0);
    {
        ui u(ctx);
        u.draw_rect(rect::make(0, 0, 160, 120), color{18, 22, 32, 255});
        u.draw_image(make_skin_image(tex, 4, 4, rect::make(0, 0, 4, 4)), rect::make(8, 8, 32, 32));
        // Exercise backdrop blur (render targets + filtered blit).
        u.draw_rect(rect::make(60, 10, 80, 80), color{255, 80, 40, 255});
        u.blur(rect::make(70, 20, 60, 60), 6.0f, 8.0f);
        u.card(rect::make(70, 20, 60, 60));
    }
    end_frame(ctx);
    REQUIRE(violation_count(ctx) == 0);
    REQUIRE(dev->read_pixels(surf->scene_target(), 0, 0, 160, 120, px.data()));

    // Top-left quadrant of 32x32 image at (8,8) is blue; bottom-right is yellow.
    REQUIRE(approx(pixel(14, 14)[0], 0, 3) && approx(pixel(14, 14)[1], 0, 3) &&
            approx(pixel(14, 14)[2], 255, 3));
    REQUIRE(approx(pixel(32, 32)[0], 255, 3) && approx(pixel(32, 32)[1], 255, 3) &&
            approx(pixel(32, 32)[2], 0, 3));

    // 3. Analytic SDF rounded rect, 4-corner gradient, and HarfBuzz Slug GPU text.
    const font_handle font = load_font(ctx, PUFFERUI_ASSET_DIR "/fonts/DejaVuSans.ttf");
    begin_frame(ctx, *win, 2.0 / 60.0, 1.0 / 60.0);
    {
        ui u(ctx);
        u.draw_rect(rect::make(0, 0, 160, 120), color{12, 16, 24, 255});
        // Solid analytic rounded rect at [10..70, 10..50], radius 14.
        u.draw_rounded_rect(rect::make(10, 10, 60, 40), color{40, 180, 240, 255}, 14.0f);
        // 4-corner analytic rounded gradient at [80..150, 10..50], radius 10.
        u.draw_rounded_gradient({rect::make(80, 10, 70, 40), 10.0f, color{255, 0, 0, 255},
                                 color{0, 255, 0, 255}, color{0, 0, 255, 255},
                                 color{255, 255, 0, 255}});
        if (font != FONT_INVALID)
        {
            auto ts = u.text_style(22.0f, font);
            u.text(rect::make(10, 62, 140, 44), "Hello fi", color{255, 255, 255, 255}, ALIGN_LEFT);
        }
    }
    end_frame(ctx);
    REQUIRE(violation_count(ctx) == 0);
    REQUIRE(dev->read_pixels(surf->scene_target(), 0, 0, 160, 120, px.data()));

    // Inside analytic rounded rect is cyan; outside its top-left rounded corner stays background.
    REQUIRE(approx(pixel(40, 30)[0], 40, 3) && approx(pixel(40, 30)[1], 180, 3) &&
            approx(pixel(40, 30)[2], 240, 3));
    REQUIRE(approx(pixel(11, 11)[0], 12, 3) && approx(pixel(11, 11)[1], 16, 3) &&
            approx(pixel(11, 11)[2], 24, 3));
    // Analytic 4-corner gradient: left-top is reddish, right-top is greenish.
    REQUIRE(pixel(90, 20)[0] > 150 && pixel(140, 20)[1] > 150);
    // HarfBuzz + Slug GPU text produced bright foreground pixels in the text band.
    if (font != FONT_INVALID)
    {
        i32 lit = 0;
        for (i32 y = 62; y < 104; ++y)
            for (i32 x = 10; x < 145; ++x)
                if (pixel(x, y)[0] > 180 && pixel(x, y)[1] > 180 && pixel(x, y)[2] > 180) ++lit;
        REQUIRE(lit > 40);
    }

    dev->destroy_texture(tex);
    destroy_context(ctx);
    dev->destroy_surface(surf);
    destroy_render_device(dev);

    std::printf("ok   SlangRHI (%s): %s\n", slang_rhi_api_name(api), name.c_str());
    return true;
}
} // namespace

int main()
{
    if (!test_backend_parsing()) return 1;
    if (!test_api_offscreen(slang_rhi_api::AUTO, true)) return 1;
#if defined(_WIN32)
    if (!test_api_offscreen(slang_rhi_api::D3D12, true)) return 1;
    if (!test_api_offscreen(slang_rhi_api::VULKAN, false)) return 1;
    if (!test_api_offscreen(slang_rhi_api::D3D11, false)) return 1;
#elif defined(__APPLE__)
    if (!test_api_offscreen(slang_rhi_api::METAL, true)) return 1;
#else
    if (!test_api_offscreen(slang_rhi_api::VULKAN, true)) return 1;
#endif
    if (failures) return 1;
    std::puts("all SlangRHI backend regressions passed");
    return 0;
}
