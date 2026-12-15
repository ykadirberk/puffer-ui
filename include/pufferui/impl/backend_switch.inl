// pufferui/impl/backend_switch.inl - Dear ImGui-style orthogonal backend switching.
// Included by pufferui.h inside `namespace pui` when PUFFERUI_IMPLEMENTATION is
// defined; never include it directly. Lets any SDL3 app switch cleanly between
// SDL_Renderer, native Vulkan and SlangRHI with identical UI and event code.
const char *renderer_backend_name(renderer_backend b)
{
    switch (b)
    {
    case renderer_backend::SDL3:
        return "SDL3";
    case renderer_backend::VULKAN:
        return "Vulkan";
    case renderer_backend::SLANG_RHI:
        return "SlangRHI";
    }
    return "Unknown";
}

const char *slang_rhi_api_name(slang_rhi_api api)
{
    switch (api)
    {
    case slang_rhi_api::AUTO:
        return "Auto";
    case slang_rhi_api::D3D12:
        return "D3D12";
    case slang_rhi_api::VULKAN:
        return "Vulkan";
    case slang_rhi_api::D3D11:
        return "D3D11";
    case slang_rhi_api::METAL:
        return "Metal";
    case slang_rhi_api::WGPU:
        return "WGPU";
    case slang_rhi_api::CPU:
        return "CPU";
    }
    return "Unknown";
}

bool renderer_backend_available(renderer_backend b)
{
    switch (b)
    {
    case renderer_backend::SDL3:
#if defined(PUFFERUI_ENABLE_SDL3)
        return true;
#else
        return false;
#endif
    case renderer_backend::VULKAN:
#if defined(PUFFERUI_ENABLE_VULKAN)
        return true;
#else
        return false;
#endif
    case renderer_backend::SLANG_RHI:
#if defined(PUFFERUI_ENABLE_SLANG_RHI)
        return true;
#else
        return false;
#endif
    }
    return false;
}

bool parse_renderer_backend(int argc, char **argv, renderer_backend &backend,
                            slang_rhi_api *rhi_api)
{
    auto match = [&](std::string_view val) -> bool
    {
        if (val == "sdl" || val == "sdl3")
        {
            backend = renderer_backend::SDL3;
            return true;
        }
        if (val == "vulkan" || val == "vk")
        {
            backend = renderer_backend::VULKAN;
            return true;
        }
        if (val == "slang" || val == "slang-rhi" || val == "slang_rhi" || val == "rhi")
        {
            backend = renderer_backend::SLANG_RHI;
            if (rhi_api) *rhi_api = slang_rhi_api::AUTO;
            return true;
        }
        if (val == "slang-d3d12" || val == "d3d12")
        {
            backend = renderer_backend::SLANG_RHI;
            if (rhi_api) *rhi_api = slang_rhi_api::D3D12;
            return true;
        }
        if (val == "slang-vulkan" || val == "slang-vk")
        {
            backend = renderer_backend::SLANG_RHI;
            if (rhi_api) *rhi_api = slang_rhi_api::VULKAN;
            return true;
        }
        if (val == "slang-d3d11" || val == "d3d11")
        {
            backend = renderer_backend::SLANG_RHI;
            if (rhi_api) *rhi_api = slang_rhi_api::D3D11;
            return true;
        }
        if (val == "slang-metal" || val == "metal")
        {
            backend = renderer_backend::SLANG_RHI;
            if (rhi_api) *rhi_api = slang_rhi_api::METAL;
            return true;
        }
        if (val == "slang-wgpu" || val == "wgpu" || val == "slang-webgpu" || val == "webgpu")
        {
            backend = renderer_backend::SLANG_RHI;
            if (rhi_api) *rhi_api = slang_rhi_api::WGPU;
            return true;
        }
        if (val == "slang-cpu" || val == "cpu")
        {
            backend = renderer_backend::SLANG_RHI;
            if (rhi_api) *rhi_api = slang_rhi_api::CPU;
            return true;
        }
        return false;
    };

    bool matched = false;
    for (int i = 1; i < argc && argv; ++i)
    {
        if (!argv[i]) continue;
        const std::string_view arg(argv[i]);
        if (arg == "--backend" && i + 1 < argc && argv[i + 1])
        {
            if (match(argv[++i])) matched = true;
        }
        else if (arg.starts_with("--backend="))
        {
            if (match(arg.substr(10))) matched = true;
        }
    }
    return matched;
}

void destroy_render_device(render_device *device)
{
    delete device;
}

u64 sdl3_window_flags_for(renderer_backend backend)
{
#if defined(PUFFERUI_ENABLE_SDL3)
    u64 flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (backend == renderer_backend::VULKAN) flags |= SDL_WINDOW_VULKAN;
    return flags;
#else
    (void)backend;
    return 0;
#endif
}

bool sdl3_backend_init(sdl3_backend_handle &out, void *sdl_window, const sdl3_backend_opts &opts)
{
    out = {};
    out.backend = opts.backend;
#if defined(PUFFERUI_ENABLE_SDL3)
    if (!sdl_window) return false;
    switch (opts.backend)
    {
    case renderer_backend::SDL3:
        out.sdl_renderer =
            SDL_CreateRenderer(static_cast<SDL_Window *>(sdl_window), opts.sdl_renderer_name);
        if (!out.sdl_renderer) return false;
        out.device = create_sdl3_device(out.sdl_renderer);
        if (!out.device)
        {
            SDL_DestroyRenderer(static_cast<SDL_Renderer *>(out.sdl_renderer));
            out.sdl_renderer = nullptr;
            return false;
        }
        return true;
    case renderer_backend::VULKAN:
        out.device = create_sdl3_vulkan_device(opts.vulkan);
        return out.device != nullptr;
    case renderer_backend::SLANG_RHI:
        out.device = create_sdl3_slang_rhi_device(opts.slang_rhi);
        return out.device != nullptr;
    }
#else
    (void)sdl_window;
    (void)opts;
#endif
    return false;
}

void sdl3_backend_shutdown(sdl3_backend_handle &h)
{
    if (h.device) destroy_render_device(h.device);
#if defined(PUFFERUI_ENABLE_SDL3)
    if (h.sdl_renderer) SDL_DestroyRenderer(static_cast<SDL_Renderer *>(h.sdl_renderer));
#endif
    h.device = nullptr;
    h.sdl_renderer = nullptr;
}
