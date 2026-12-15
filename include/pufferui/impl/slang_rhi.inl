// pufferui/impl/slang_rhi.inl - optional SlangRHI renderer backend (see pufferui.h).
// Included by pufferui.h inside `namespace pui` when PUFFERUI_IMPLEMENTATION is
// defined; never include it directly. Supports D3D12, Vulkan, D3D11, Metal,
// WebGPU and CPU through SlangRHI while keeping the core header SDK-free.
#if defined(PUFFERUI_ENABLE_SLANG_RHI)
namespace rhi_detail
{
static constexpr const char *SLANG_MESH_SHADER = R"slang(
struct VsIn
{
    float2 pos : POSITION;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
};
struct VsOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
};
float2 invSize;
Texture2D<float4> tex;
SamplerState samp;

[shader("vertex")]
VsOut vs_main(VsIn v)
{
    VsOut o;
    o.pos = float4(v.pos.x * invSize.x - 1.0,
                   1.0 - v.pos.y * invSize.y,
                   0.0, 1.0);
    o.uv = v.uv;
    o.col = v.col;
    return o;
}

[shader("fragment")]
float4 fs_main(VsOut i) : SV_Target
{
    return i.col * tex.Sample(samp, i.uv);
}
)slang";

inline rhi::DeviceType map_api(slang_rhi_api api)
{
    switch (api)
    {
    case slang_rhi_api::D3D12:
        return rhi::DeviceType::D3D12;
    case slang_rhi_api::VULKAN:
        return rhi::DeviceType::Vulkan;
    case slang_rhi_api::D3D11:
        return rhi::DeviceType::D3D11;
    case slang_rhi_api::METAL:
        return rhi::DeviceType::Metal;
    case slang_rhi_api::WGPU:
        return rhi::DeviceType::WGPU;
    case slang_rhi_api::CPU:
        return rhi::DeviceType::CPU;
    default:
        return rhi::DeviceType::Default;
    }
}

inline rhi::Format choose_surface_format(rhi::ISurface *surf)
{
    if (!surf) return rhi::Format::Undefined;
    const rhi::SurfaceInfo &info = surf->getInfo();
    // PufferUI shades and blends in sRGB-encoded UNORM space (matching SDL3 and
    // the native Vulkan backend). Leaving the swapchain format undefined lets
    // SlangRHI pick *_Srgb, which double-gamma-encodes the UI on present.
    const rhi::Format preferred[] = {
        rhi::Format::RGBA8Unorm,
        rhi::Format::BGRA8Unorm,
        rhi::Format::BGRX8Unorm,
    };
    for (rhi::Format want : preferred)
    {
        for (uint32_t i = 0; i < info.formatCount; ++i)
        {
            if (info.formats && info.formats[i] == want) return want;
        }
    }
    return info.preferredFormat;
}

inline void configure_surface(rhi::ISurface *surf, i32 w, i32 h, bool vsync)
{
    if (!surf || w <= 0 || h <= 0) return;
    rhi::SurfaceConfig cfg{};
    cfg.format = choose_surface_format(surf);
    cfg.width = static_cast<uint32_t>(w);
    cfg.height = static_cast<uint32_t>(h);
    cfg.vsync = vsync;
    surf->configure(cfg);
}

#if defined(PUFFERUI_ENABLE_SDL3)
inline rhi::WindowHandle sdl_window_handle(void *window)
{
    auto *sdl = static_cast<SDL_Window *>(window);
    if (!sdl) return {};
    const SDL_PropertiesID props = SDL_GetWindowProperties(sdl);
#if defined(_WIN32)
    void *hwnd = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    if (hwnd) return rhi::WindowHandle::fromHwnd(hwnd);
#elif defined(__APPLE__)
    void *nswin = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
    if (nswin) return rhi::WindowHandle::fromNSWindow(nswin);
#elif defined(__EMSCRIPTEN__)
    (void)props;
    return rhi::WindowHandle::fromWGPUCanvas("#canvas");
#elif defined(__linux__)
    void *wl_display =
        SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
    void *wl_surface =
        SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
    if (wl_display && wl_surface)
        return rhi::WindowHandle::fromWaylandSurface(wl_display, wl_surface);
    void *x_display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
    const Sint64 x_win = SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    if (x_display && x_win)
        return rhi::WindowHandle::fromXlibWindow(x_display, static_cast<uint32_t>(x_win));
#endif
    return {};
}
#endif

struct texture
{
    Slang::ComPtr<rhi::ITexture> handle;
    i32 w = 0, h = 0;
    bool target = false;
    bool linear = false;
    rhi::Format format = rhi::Format::RGBA8Unorm;
};

struct pipeline_entry
{
    rhi::Format format = rhi::Format::Undefined;
    bool blend = true;
    Slang::ComPtr<rhi::IRenderPipeline> pipe;
};

struct draw_op
{
    enum class kind : u8
    {
        CLEAR,
        DRAW,
        UPLOAD_TEX
    };
    kind op = kind::DRAW;
    texture *target = nullptr;
    texture *sample = nullptr;
    color clear_col{};
    bool linear = false;
    bool blend = true;
    bool has_clip = false;
    rect clip{};
    u32 vertex_base = 0;
    u32 index_base = 0;
    u32 index_count = 0;
    // UPLOAD_TEX fields
    i32 ux = 0, uy = 0, uw = 0, uh = 0;
    usize upload_offset = 0;
};

struct device;

struct surface : render_surface
{
    device *dev = nullptr;
    void *native_window = nullptr; // SDL_Window* when windowed, nullptr when offscreen
    Slang::ComPtr<rhi::ISurface> swapchain;
    texture *scene = nullptr;
    i32 width = 0, height = 0;
    bool vsync = true;
    bool presented = false;

    void make_current(render_device &d) override;
    texture_handle default_target() override;
    texture_handle scene_target() override;
    void output_size(i32 &w, i32 &h) override;
    void present() override;
    void resize() override;
};

struct device : render_device
{
    static constexpr u32 MAGIC = 0x53524849u; // 'SRHI'
    u32 magic = MAGIC;

    Slang::ComPtr<rhi::IDevice> dev;
    Slang::ComPtr<rhi::ICommandQueue> queue;
    Slang::ComPtr<rhi::IInputLayout> input_layout;
    Slang::ComPtr<rhi::IShaderProgram> program;
    Slang::ComPtr<rhi::ISampler> linear_sampler;
    Slang::ComPtr<rhi::ISampler> nearest_sampler;
    Slang::ComPtr<rhi::IBuffer> vertex_buf;
    Slang::ComPtr<rhi::IBuffer> index_buf;
    Slang::ComPtr<rhi::IBuffer> present_vb;
    Slang::ComPtr<rhi::IBuffer> present_ib;
    usize vertex_cap = 0, index_cap = 0;
    std::vector<pipeline_entry> pipelines;
    std::vector<texture *> textures;
    std::vector<surface *> surfaces;
    texture *white = nullptr;
    texture *current_target_ = nullptr;
    surface *active_surface = nullptr;
    bool has_clip = false;
    rect clip{};
    bool vsync_enabled = true;
    bool sdl_host = false;
    std::string label;
#if defined(PUFFERUI_ENABLE_SDL3)
    SDL_Cursor *cursors[5]{};
#endif

    // Per-frame CPU staging (retains capacity across frames for allocation-free steady state).
    std::vector<vertex> frame_verts;
    std::vector<u32> frame_indices;
    std::vector<u8> frame_uploads;
    std::vector<draw_op> ops;

    render_painter *create_painter(context &c) override { return create_mesh_painter(c); }

    backend_caps caps() const override
    {
        return backend_caps::RENDER_TARGETS | backend_caps::SCISSOR |
               backend_caps::STREAMING_TEXTURES | backend_caps::SHARED_DEVICE |
               backend_caps::READ_PIXELS;
    }

    bool init(const slang_rhi_device_opts &opts, bool use_sdl)
    {
        sdl_host = use_sdl;
        vsync_enabled = opts.vsync;
        rhi::DeviceDesc desc{};
        desc.deviceType = map_api(opts.api);
        desc.enableValidation = opts.validation;
        if (SLANG_FAILED(rhi::getRHI()->createDevice(desc, dev.writeRef())) || !dev) return false;
        if (SLANG_FAILED(dev->getQueue(rhi::QueueType::Graphics, queue.writeRef())) || !queue)
            return false;

        const auto &info = dev->getInfo();
        label = std::string("SlangRHI (") + rhi::getRHI()->getDeviceTypeName(info.deviceType);
        if (info.adapterName && info.adapterName[0])
        {
            label += " - ";
            label += info.adapterName;
        }
        label += ")";

        // Compile embedded Slang shader into the active backend's native IR.
        Slang::ComPtr<slang::IBlob> diag;
        slang::IModule *mod = dev->getSlangSession()->loadModuleFromSourceString(
            "pui_mesh", "pui_mesh.slang", SLANG_MESH_SHADER, diag.writeRef());
        if (!mod) return false;
        Slang::ComPtr<slang::IEntryPoint> vs, fs;
        if (SLANG_FAILED(mod->findEntryPointByName("vs_main", vs.writeRef())) ||
            SLANG_FAILED(mod->findEntryPointByName("fs_main", fs.writeRef())))
            return false;
        slang::IComponentType *entries[] = {vs.get(), fs.get()};
        rhi::ShaderProgramDesc prog_desc{};
        prog_desc.linkingStyle = rhi::LinkingStyle::SingleProgram;
        prog_desc.slangGlobalScope = mod;
        prog_desc.slangEntryPoints = entries;
        prog_desc.slangEntryPointCount = 2;
        if (SLANG_FAILED(
                dev->createShaderProgram(prog_desc, program.writeRef(), diag.writeRef())) ||
            !program)
            return false;

        rhi::VertexStreamDesc stream{sizeof(vertex), rhi::InputSlotClass::PerVertex, 0};
        rhi::InputElementDesc elems[] = {
            {"POSITION", 0, rhi::Format::RG32Float, offsetof(vertex, x), 0},
            {"TEXCOORD", 0, rhi::Format::RG32Float, offsetof(vertex, u), 0},
            {"COLOR", 0, rhi::Format::RGBA8Unorm, offsetof(vertex, c), 0},
        };
        rhi::InputLayoutDesc layout_desc{};
        layout_desc.inputElements = elems;
        layout_desc.inputElementCount = 3;
        layout_desc.vertexStreams = &stream;
        layout_desc.vertexStreamCount = 1;
        if (SLANG_FAILED(dev->createInputLayout(layout_desc, input_layout.writeRef())))
            return false;

        rhi::SamplerDesc sdesc{};
        sdesc.addressU = rhi::TextureAddressingMode::ClampToEdge;
        sdesc.addressV = rhi::TextureAddressingMode::ClampToEdge;
        sdesc.addressW = rhi::TextureAddressingMode::ClampToEdge;
        sdesc.minFilter = rhi::TextureFilteringMode::Linear;
        sdesc.magFilter = rhi::TextureFilteringMode::Linear;
        sdesc.mipFilter = rhi::TextureFilteringMode::Linear;
        if (SLANG_FAILED(dev->createSampler(sdesc, linear_sampler.writeRef()))) return false;

        sdesc.minFilter = rhi::TextureFilteringMode::Point;
        sdesc.magFilter = rhi::TextureFilteringMode::Point;
        sdesc.mipFilter = rhi::TextureFilteringMode::Point;
        if (SLANG_FAILED(dev->createSampler(sdesc, nearest_sampler.writeRef()))) return false;

        const u8 px[4] = {255, 255, 255, 255};
        white = make_texture(1, 1, false, px);
        if (!white) return false;

        // Immutable unit quad for swapchain presentation (mapped to NDC via invSize={2,2}).
        const vertex pquad[4] = {
            {0.0f, 0.0f, 0.0f, 0.0f, color::white()},
            {1.0f, 0.0f, 1.0f, 0.0f, color::white()},
            {1.0f, 1.0f, 1.0f, 1.0f, color::white()},
            {0.0f, 1.0f, 0.0f, 1.0f, color::white()},
        };
        const u32 pidx[6] = {0, 1, 2, 0, 2, 3};
        rhi::BufferDesc pvb{};
        pvb.size = sizeof(pquad);
        pvb.usage = rhi::BufferUsage::VertexBuffer;
        pvb.label = "pui_slang_rhi_present_vb";
        if (SLANG_FAILED(dev->createBuffer(pvb, pquad, present_vb.writeRef())) || !present_vb)
            return false;
        rhi::BufferDesc pib{};
        pib.size = sizeof(pidx);
        pib.usage = rhi::BufferUsage::IndexBuffer;
        pib.label = "pui_slang_rhi_present_ib";
        if (SLANG_FAILED(dev->createBuffer(pib, pidx, present_ib.writeRef())) || !present_ib)
            return false;
        return true;
    }

    ~device() override
    {
        if (queue) queue->waitOnHost();
        ops.clear();
        for (surface *s : surfaces)
        {
            s->swapchain.setNull();
            delete s;
        }
        surfaces.clear();
        for (texture *t : textures) delete t;
        textures.clear();
        white = nullptr;
        pipelines.clear();
        vertex_buf.setNull();
        index_buf.setNull();
        present_vb.setNull();
        present_ib.setNull();
        linear_sampler.setNull();
        nearest_sampler.setNull();
        input_layout.setNull();
        program.setNull();
        queue.setNull();
        dev.setNull();
#if defined(PUFFERUI_ENABLE_SDL3)
        for (SDL_Cursor *c : cursors)
            if (c) SDL_DestroyCursor(c);
#endif
    }

    rhi::IRenderPipeline *get_pipeline(rhi::Format fmt, bool blend)
    {
        for (const auto &e : pipelines)
            if (e.format == fmt && e.blend == blend) return e.pipe.get();
        rhi::ColorTargetDesc ct{};
        ct.format = fmt;
        ct.enableBlend = blend;
        if (blend)
        {
            ct.color.srcFactor = rhi::BlendFactor::SrcAlpha;
            ct.color.dstFactor = rhi::BlendFactor::InvSrcAlpha;
            ct.color.op = rhi::BlendOp::Add;
            ct.alpha.srcFactor = rhi::BlendFactor::One;
            ct.alpha.dstFactor = rhi::BlendFactor::InvSrcAlpha;
            ct.alpha.op = rhi::BlendOp::Add;
        }
        rhi::RenderPipelineDesc pd{};
        pd.program = program;
        pd.inputLayout = input_layout;
        pd.targets = &ct;
        pd.targetCount = 1;
        pd.rasterizer.cullMode = rhi::CullMode::None;
        pd.rasterizer.scissorEnable = true;
        pd.depthStencil.depthTestEnable = false;
        pd.depthStencil.depthWriteEnable = false;
        pipeline_entry entry{fmt, blend, {}};
        if (SLANG_FAILED(dev->createRenderPipeline(pd, entry.pipe.writeRef())) || !entry.pipe)
            return nullptr;
        pipelines.push_back(entry);
        return pipelines.back().pipe.get();
    }

    texture *make_texture(i32 w, i32 h, bool is_target, const u8 *rgba)
    {
        if (w <= 0 || h <= 0) return nullptr;
        rhi::TextureDesc td{};
        td.type = rhi::TextureType::Texture2D;
        td.size = {static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1};
        td.format = rhi::Format::RGBA8Unorm;
        td.mipCount = 1;
        td.usage = rhi::TextureUsage::ShaderResource | rhi::TextureUsage::CopySource |
                   rhi::TextureUsage::CopyDestination;
        if (is_target) td.usage |= rhi::TextureUsage::RenderTarget;

        rhi::SubresourceData init_data{};
        const rhi::SubresourceData *init_ptr = nullptr;
        std::vector<u8> zeros;
        if (!is_target)
        {
            if (rgba)
            {
                init_data.data = rgba;
            }
            else
            {
                zeros.assign(static_cast<usize>(w) * static_cast<usize>(h) * 4, 0);
                init_data.data = zeros.data();
            }
            init_data.rowPitch = static_cast<rhi::Size>(w) * 4;
            init_data.slicePitch = static_cast<rhi::Size>(w) * static_cast<rhi::Size>(h) * 4;
            init_ptr = &init_data;
        }

        auto *t = new texture();
        t->w = w;
        t->h = h;
        t->target = is_target;
        t->linear = is_target;
        t->format = td.format;
        if (SLANG_FAILED(dev->createTexture(td, init_ptr, t->handle.writeRef())) || !t->handle)
        {
            delete t;
            return nullptr;
        }
        textures.push_back(t);
        return t;
    }

    texture_handle create_texture(i32 w, i32 h, const u8 *rgba) override
    {
        return reinterpret_cast<texture_handle>(make_texture(w, h, false, rgba));
    }

    texture_handle create_target(i32 w, i32 h) override
    {
        return reinterpret_cast<texture_handle>(make_texture(w, h, true, nullptr));
    }

    void update_texture(texture_handle handle, i32 x, i32 y, i32 w, i32 h, const u8 *rgba) override
    {
        auto *t = reinterpret_cast<texture *>(handle);
        if (!t || !rgba || w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > t->w || y + h > t->h)
            return;
        const usize bytes = static_cast<usize>(w) * static_cast<usize>(h) * 4;
        const usize off = frame_uploads.size();
        frame_uploads.resize(off + bytes);
        std::memcpy(frame_uploads.data() + off, rgba, bytes);
        draw_op op{};
        op.op = draw_op::kind::UPLOAD_TEX;
        op.sample = t;
        op.ux = x;
        op.uy = y;
        op.uw = w;
        op.uh = h;
        op.upload_offset = off;
        ops.push_back(op);
    }

    void set_texture_filter(texture_handle handle, bool linear) override
    {
        auto *t = reinterpret_cast<texture *>(handle);
        if (t && !t->target) t->linear = linear;
    }

    void destroy_texture(texture_handle handle) override
    {
        auto *t = reinterpret_cast<texture *>(handle);
        if (!t) return;
        flush();
        if (queue) queue->waitOnHost();
        if (current_target_ == t) current_target_ = nullptr;
        for (usize i = 0; i < textures.size(); ++i)
        {
            if (textures[i] == t)
            {
                textures.erase(textures.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
        delete t;
    }

    void destroy_target(texture_handle handle) override { destroy_texture(handle); }

    void set_target(texture_handle target) override
    {
        if (target)
            current_target_ = reinterpret_cast<texture *>(target);
        else if (active_surface)
            current_target_ = active_surface->scene;
        else
            current_target_ = nullptr;
    }

    texture_handle current_target() const override
    {
        return reinterpret_cast<texture_handle>(current_target_);
    }

    void set_clip(const rect *r) override
    {
        if (r)
        {
            has_clip = true;
            clip = *r;
        }
        else
        {
            has_clip = false;
            clip = {};
        }
    }

    void clear(color col) override
    {
        texture *dst =
            current_target_ ? current_target_ : (active_surface ? active_surface->scene : nullptr);
        if (!dst) return;
        draw_op op{};
        op.op = draw_op::kind::CLEAR;
        op.target = dst;
        op.clear_col = col;
        ops.push_back(op);
    }

    void draw(texture_handle tex_h, const vertex *vertices, i32 vertex_count, const i32 *indices,
              i32 index_count) override
    {
        texture *dst =
            current_target_ ? current_target_ : (active_surface ? active_surface->scene : nullptr);
        if (!dst || !vertices || !indices || vertex_count <= 0 || index_count <= 0) return;
        if (has_clip && (clip.w <= 0.0f || clip.h <= 0.0f)) return;
        texture *src = tex_h ? reinterpret_cast<texture *>(tex_h) : white;
        const u32 vbase = static_cast<u32>(frame_verts.size());
        const u32 ibase = static_cast<u32>(frame_indices.size());
        frame_verts.insert(frame_verts.end(), vertices, vertices + vertex_count);
        frame_indices.reserve(frame_indices.size() + static_cast<usize>(index_count));
        for (i32 i = 0; i < index_count; ++i) frame_indices.push_back(static_cast<u32>(indices[i]));

        draw_op op{};
        op.op = draw_op::kind::DRAW;
        op.target = dst;
        op.sample = src;
        op.linear = src ? src->linear : false;
        op.blend = true;
        op.has_clip = has_clip;
        op.clip = clip;
        op.vertex_base = vbase;
        op.index_base = ibase;
        op.index_count = static_cast<u32>(index_count);
        ops.push_back(op);
    }

    void blit(texture_handle src_h, const rect *src_rect, texture_handle dst_h,
              const rect *dst_rect) override
    {
        auto *src = reinterpret_cast<texture *>(src_h);
        auto *dst = dst_h ? reinterpret_cast<texture *>(dst_h)
                          : (active_surface ? active_surface->scene : nullptr);
        if (!src || !dst || src->w <= 0 || src->h <= 0 || dst->w <= 0 || dst->h <= 0) return;
        const rect sr =
            src_rect ? *src_rect
                     : rect::make(0.0f, 0.0f, static_cast<f32>(src->w), static_cast<f32>(src->h));
        const rect dr =
            dst_rect ? *dst_rect
                     : rect::make(0.0f, 0.0f, static_cast<f32>(dst->w), static_cast<f32>(dst->h));
        if (dr.w <= 0.0f || dr.h <= 0.0f) return;
        const f32 u0 = sr.x / static_cast<f32>(src->w);
        const f32 v0 = sr.y / static_cast<f32>(src->h);
        const f32 u1 = (sr.x + sr.w) / static_cast<f32>(src->w);
        const f32 v1 = (sr.y + sr.h) / static_cast<f32>(src->h);
        const color wcol = color::white();
        const vertex quad[4] = {
            {dr.x, dr.y, u0, v0, wcol},
            {dr.x + dr.w, dr.y, u1, v0, wcol},
            {dr.x + dr.w, dr.y + dr.h, u1, v1, wcol},
            {dr.x, dr.y + dr.h, u0, v1, wcol},
        };
        const u32 vbase = static_cast<u32>(frame_verts.size());
        const u32 ibase = static_cast<u32>(frame_indices.size());
        frame_verts.insert(frame_verts.end(), quad, quad + 4);
        const u32 idx[6] = {0, 1, 2, 0, 2, 3};
        frame_indices.insert(frame_indices.end(), idx, idx + 6);

        draw_op op{};
        op.op = draw_op::kind::DRAW;
        op.target = dst;
        op.sample = src;
        op.linear = true;
        op.blend = false;
        op.has_clip = false;
        op.vertex_base = vbase;
        op.index_base = ibase;
        op.index_count = 6;
        ops.push_back(op);
    }

    bool ensure_buffers(usize vc, usize ic)
    {
        if (vc > vertex_cap)
        {
            if (queue) queue->waitOnHost();
            usize next = vertex_cap ? vertex_cap : 4096;
            while (next < vc) next *= 2;
            rhi::BufferDesc bd{};
            bd.size = next * sizeof(vertex);
            bd.usage = rhi::BufferUsage::VertexBuffer | rhi::BufferUsage::CopyDestination;
            bd.label = "pui_slang_rhi_vb";
            vertex_buf.setNull();
            if (SLANG_FAILED(dev->createBuffer(bd, nullptr, vertex_buf.writeRef())) || !vertex_buf)
                return false;
            vertex_cap = next;
        }
        if (ic > index_cap)
        {
            if (queue) queue->waitOnHost();
            usize next = index_cap ? index_cap : 8192;
            while (next < ic) next *= 2;
            rhi::BufferDesc bd{};
            bd.size = next * sizeof(u32);
            bd.usage = rhi::BufferUsage::IndexBuffer | rhi::BufferUsage::CopyDestination;
            bd.label = "pui_slang_rhi_ib";
            index_buf.setNull();
            if (SLANG_FAILED(dev->createBuffer(bd, nullptr, index_buf.writeRef())) || !index_buf)
                return false;
            index_cap = next;
        }
        return true;
    }

    void flush()
    {
        if (ops.empty()) return;
        if (!frame_verts.empty() || !frame_indices.empty())
        {
            // Ensure prior GPU work finished reading the shared VB/IB before uploading new data.
            // WebGPU orders queue writeBuffer ahead of submit, so skip a per-frame host stall there.
            if (queue && dev->getDeviceType() != rhi::DeviceType::WGPU) queue->waitOnHost();
            if (!ensure_buffers(frame_verts.size(), frame_indices.size()))
            {
                ops.clear();
                frame_verts.clear();
                frame_indices.clear();
                frame_uploads.clear();
                return;
            }
        }
        Slang::ComPtr<rhi::ICommandEncoder> enc;
        if (SLANG_FAILED(queue->createCommandEncoder(enc.writeRef())) || !enc)
        {
            ops.clear();
            frame_verts.clear();
            frame_indices.clear();
            frame_uploads.clear();
            return;
        }
        if (!frame_verts.empty())
            enc->uploadBufferData(vertex_buf, 0, frame_verts.size() * sizeof(vertex),
                                  frame_verts.data());
        if (!frame_indices.empty())
            enc->uploadBufferData(index_buf, 0, frame_indices.size() * sizeof(u32),
                                  frame_indices.data());

        rhi::IRenderPassEncoder *pass = nullptr;
        texture *pass_target = nullptr;
        std::vector<Slang::ComPtr<rhi::ITexture>> temp_stages;

        auto close_pass = [&]()
        {
            if (pass)
            {
                pass->end();
                pass = nullptr;
                pass_target = nullptr;
            }
        };

        for (const draw_op &op : ops)
        {
            if (op.op == draw_op::kind::UPLOAD_TEX)
            {
                close_pass();
                rhi::SubresourceRange range{0, 1, 0, 1};
                rhi::Offset3D offset{static_cast<uint32_t>(op.ux), static_cast<uint32_t>(op.uy), 0};
                rhi::Extent3D extent{static_cast<uint32_t>(op.uw), static_cast<uint32_t>(op.uh), 1};
                rhi::SubresourceData sub{};
                sub.data = frame_uploads.data() + op.upload_offset;
                sub.rowPitch = static_cast<rhi::Size>(op.uw) * 4;
                sub.slicePitch = static_cast<rhi::Size>(op.uw) * static_cast<rhi::Size>(op.uh) * 4;
                if (dev->getDeviceType() == rhi::DeviceType::D3D11)
                {
                    // SlangRHI's D3D11 backend does not implement uploadTextureData yet;
                    // stage through a small CopySource texture and CopySubresourceRegion.
                    rhi::TextureDesc sd{};
                    sd.type = rhi::TextureType::Texture2D;
                    sd.size = extent;
                    sd.format = rhi::Format::RGBA8Unorm;
                    sd.mipCount = 1;
                    sd.usage = rhi::TextureUsage::CopySource;
                    Slang::ComPtr<rhi::ITexture> stage;
                    if (SLANG_SUCCEEDED(dev->createTexture(sd, &sub, stage.writeRef())) && stage)
                    {
                        enc->copyTexture(op.sample->handle, range, offset, stage, range, {0, 0, 0},
                                         extent);
                        temp_stages.push_back(stage);
                    }
                }
                else
                {
                    enc->uploadTextureData(op.sample->handle, range, offset, extent, &sub, 1);
                }
            }
            else if (op.op == draw_op::kind::CLEAR)
            {
                close_pass();
                rhi::RenderPassColorAttachment att{};
                att.view = op.target->handle->getDefaultView();
                att.loadOp = rhi::LoadOp::Clear;
                att.storeOp = rhi::StoreOp::Store;
                att.clearValue[0] = op.clear_col.r / 255.0f;
                att.clearValue[1] = op.clear_col.g / 255.0f;
                att.clearValue[2] = op.clear_col.b / 255.0f;
                att.clearValue[3] = op.clear_col.a / 255.0f;
                rhi::RenderPassDesc rpd{};
                rpd.colorAttachments = &att;
                rpd.colorAttachmentCount = 1;
                pass = enc->beginRenderPass(rpd);
                pass_target = op.target;
            }
            else if (op.op == draw_op::kind::DRAW)
            {
                if (!op.target || !op.sample) continue;
                if (pass_target != op.target)
                {
                    close_pass();
                    rhi::RenderPassColorAttachment att{};
                    att.view = op.target->handle->getDefaultView();
                    att.loadOp = rhi::LoadOp::Load;
                    att.storeOp = rhi::StoreOp::Store;
                    rhi::RenderPassDesc rpd{};
                    rpd.colorAttachments = &att;
                    rpd.colorAttachmentCount = 1;
                    pass = enc->beginRenderPass(rpd);
                    pass_target = op.target;
                }
                if (!pass) continue;
                rhi::IRenderPipeline *pipe = get_pipeline(op.target->format, op.blend);
                if (!pipe) continue;
                rhi::IShaderObject *root = pass->bindPipeline(pipe);
                rhi::ShaderCursor cursor(root);
                const float inv_size[2] = {
                    2.0f / static_cast<float>(op.target->w),
                    2.0f / static_cast<float>(op.target->h),
                };
                cursor["invSize"].setData(inv_size, sizeof(inv_size));
                cursor["tex"].setBinding(op.sample->handle);
                cursor["samp"].setBinding(op.linear ? linear_sampler.get() : nearest_sampler.get());

                rhi::RenderState rs{};
                rs.viewportCount = 1;
                rs.viewports[0] = rhi::Viewport::fromSize(static_cast<float>(op.target->w),
                                                          static_cast<float>(op.target->h));
                rs.scissorRectCount = 1;
                if (op.has_clip)
                {
                    const i32 x0 =
                        std::clamp(static_cast<i32>(std::floor(op.clip.x)), 0, op.target->w);
                    const i32 y0 =
                        std::clamp(static_cast<i32>(std::floor(op.clip.y)), 0, op.target->h);
                    const i32 x1 = std::clamp(static_cast<i32>(std::ceil(op.clip.x + op.clip.w)),
                                              x0, op.target->w);
                    const i32 y1 = std::clamp(static_cast<i32>(std::ceil(op.clip.y + op.clip.h)),
                                              y0, op.target->h);
                    if (x1 <= x0 || y1 <= y0) continue;
                    rs.scissorRects[0] = {static_cast<uint32_t>(x0), static_cast<uint32_t>(y0),
                                          static_cast<uint32_t>(x1), static_cast<uint32_t>(y1)};
                }
                else
                {
                    rs.scissorRects[0] = rhi::ScissorRect::fromSize(
                        static_cast<uint32_t>(op.target->w), static_cast<uint32_t>(op.target->h));
                }
                rs.vertexBufferCount = 1;
                rs.vertexBuffers[0] = rhi::BufferOffsetPair(vertex_buf, 0);
                rs.indexBuffer = rhi::BufferOffsetPair(index_buf, 0);
                rs.indexFormat = rhi::IndexFormat::Uint32;
                pass->setRenderState(rs);

                rhi::DrawArguments args{};
                args.vertexCount = op.index_count;
                args.instanceCount = 1;
                args.startIndexLocation = op.index_base;
                args.startVertexLocation = op.vertex_base;
                pass->drawIndexed(args);
            }
        }
        close_pass();
        Slang::ComPtr<rhi::ICommandBuffer> cmd;
        if (SLANG_SUCCEEDED(enc->finish(cmd.writeRef())) && cmd) queue->submit(cmd);
        ops.clear();
        frame_verts.clear();
        frame_indices.clear();
        frame_uploads.clear();
    }

    void begin_frame() override
    {
        // Keep any pre-frame texture uploads queued before begin_frame().
    }

    void end_frame() override { flush(); }

    bool read_pixels(texture_handle target, i32 x, i32 y, i32 w, i32 h, u8 *rgba) override
    {
        auto *t = reinterpret_cast<texture *>(target);
        if (!t || !rgba || w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > t->w || y + h > t->h)
            return false;
        flush();
        if (SLANG_FAILED(queue->waitOnHost())) return false;
        Slang::ComPtr<ISlangBlob> blob;
        rhi::SubresourceLayout layout{};
        if (SLANG_FAILED(dev->readTexture(t->handle, 0, 0, blob.writeRef(), &layout)) || !blob)
            return false;
        const u8 *src = static_cast<const u8 *>(blob->getBufferPointer());
        for (i32 row = 0; row < h; ++row)
        {
            const usize src_off =
                static_cast<usize>(y + row) * layout.rowPitch + static_cast<usize>(x) * 4;
            std::memcpy(rgba + static_cast<usize>(row) * static_cast<usize>(w) * 4, src + src_off,
                        static_cast<usize>(w) * 4);
        }
        return true;
    }

    void set_vsync(bool enabled) override
    {
        vsync_enabled = enabled;
        for (surface *s : surfaces)
        {
            if (s->swapchain && s->vsync != enabled)
            {
                s->vsync = enabled;
                s->resize();
            }
        }
    }

    void set_cursor(cursor c) override
    {
#if defined(PUFFERUI_ENABLE_SDL3)
        if (!sdl_host) return;
        const int i = static_cast<int>(c);
        if (i < 0 || i > 4) return;
        if (!cursors[i])
        {
            SDL_SystemCursor sc = SDL_SYSTEM_CURSOR_DEFAULT;
            switch (c)
            {
            case cursor::IBEAM:
                sc = SDL_SYSTEM_CURSOR_TEXT;
                break;
            case cursor::HAND:
                sc = SDL_SYSTEM_CURSOR_POINTER;
                break;
            case cursor::HRESIZE:
                sc = SDL_SYSTEM_CURSOR_EW_RESIZE;
                break;
            case cursor::VRESIZE:
                sc = SDL_SYSTEM_CURSOR_NS_RESIZE;
                break;
            default:
                sc = SDL_SYSTEM_CURSOR_DEFAULT;
                break;
            }
            cursors[i] = SDL_CreateSystemCursor(sc);
        }
        if (cursors[i]) SDL_SetCursor(cursors[i]);
#else
        (void)c;
#endif
    }

    surface *make_surface(const slang_rhi_surface_opts &opts)
    {
        auto *s = new surface();
        s->dev = this;
        s->native_window = opts.window;
        s->vsync = vsync_enabled;
        i32 w = opts.width;
        i32 h = opts.height;
#if defined(PUFFERUI_ENABLE_SDL3)
        if (opts.window)
        {
            auto *sdl = static_cast<SDL_Window *>(opts.window);
            SDL_GetWindowSizeInPixels(sdl, &w, &h);
            const rhi::WindowHandle wh = sdl_window_handle(opts.window);
            if (wh.type != rhi::WindowHandleType::Undefined)
            {
                if (SLANG_FAILED(dev->createSurface(wh, s->swapchain.writeRef())))
                {
                    delete s;
                    return nullptr;
                }
            }
        }
#endif
        s->width = std::max(1, w);
        s->height = std::max(1, h);
        s->scene = make_texture(s->width, s->height, true, nullptr);
        if (!s->scene)
        {
            delete s;
            return nullptr;
        }
        if (s->swapchain && w > 0 && h > 0) configure_surface(s->swapchain.get(), w, h, s->vsync);
        surfaces.push_back(s);
        return s;
    }

    render_surface *create_surface(void *native_window) override
    {
        slang_rhi_surface_opts opts{};
        opts.window = native_window;
        return make_surface(opts);
    }

    void destroy_surface(render_surface *surf) override
    {
        auto *s = static_cast<surface *>(surf);
        if (!s) return;
        flush();
        if (queue) queue->waitOnHost();
        if (active_surface == s) active_surface = nullptr;
        for (usize i = 0; i < surfaces.size(); ++i)
        {
            if (surfaces[i] == s)
            {
                surfaces.erase(surfaces.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
        if (s->scene) destroy_texture(reinterpret_cast<texture_handle>(s->scene));
        s->swapchain.setNull();
        delete s;
    }
};

inline void surface::make_current(render_device &)
{
    presented = false;
    dev->active_surface = this;
#if defined(PUFFERUI_ENABLE_SDL3)
    if (native_window)
    {
        i32 pw = 0, ph = 0;
        auto *sdl = static_cast<SDL_Window *>(native_window);
        if (!(SDL_GetWindowFlags(sdl) & SDL_WINDOW_MINIMIZED))
            SDL_GetWindowSizeInPixels(sdl, &pw, &ph);
        if (pw > 0 && ph > 0 && (pw != width || ph != height)) resize();
    }
#endif
    dev->current_target_ = scene;
}

inline texture_handle surface::default_target()
{
    return reinterpret_cast<texture_handle>(scene);
}

inline texture_handle surface::scene_target()
{
    return reinterpret_cast<texture_handle>(scene);
}

inline void surface::output_size(i32 &w, i32 &h)
{
#if defined(PUFFERUI_ENABLE_SDL3)
    if (native_window)
    {
        auto *sdl = static_cast<SDL_Window *>(native_window);
        if (SDL_GetWindowFlags(sdl) & SDL_WINDOW_MINIMIZED)
        {
            w = 0;
            h = 0;
            return;
        }
        SDL_GetWindowSizeInPixels(sdl, &w, &h);
        return;
    }
#endif
    w = width;
    h = height;
}

inline void surface::resize()
{
    i32 pw = width, ph = height;
#if defined(PUFFERUI_ENABLE_SDL3)
    if (native_window)
    {
        auto *sdl = static_cast<SDL_Window *>(native_window);
        if (SDL_GetWindowFlags(sdl) & SDL_WINDOW_MINIMIZED)
        {
            if (swapchain)
            {
                dev->queue->waitOnHost();
                swapchain->unconfigure();
            }
            return;
        }
        SDL_GetWindowSizeInPixels(sdl, &pw, &ph);
    }
#endif
    if (pw <= 0 || ph <= 0) return;
    dev->flush();
    dev->queue->waitOnHost();
    if (pw != width || ph != height)
    {
        width = pw;
        height = ph;
        if (scene) dev->destroy_texture(reinterpret_cast<texture_handle>(scene));
        scene = dev->make_texture(width, height, true, nullptr);
        if (dev->active_surface == this) dev->current_target_ = scene;
    }
    if (swapchain) configure_surface(swapchain.get(), width, height, vsync);
}

inline void surface::present()
{
    if (presented) return;
    presented = true;
    dev->flush();
    if (!swapchain || !scene) return;
    if (!swapchain->getConfig()) return;

    Slang::ComPtr<rhi::ITexture> back;
    if (SLANG_FAILED(swapchain->acquireNextImage(back.writeRef())) || !back) return;

    const auto &bdesc = back->getDesc();
    const uint32_t bw = bdesc.size.width;
    const uint32_t bh = bdesc.size.height;
    if (!bw || !bh) return;

    // Blit RGBA8 scene texture into the swapchain image using the immutable unit quad.
    Slang::ComPtr<rhi::ICommandEncoder> enc;
    if (SLANG_FAILED(dev->queue->createCommandEncoder(enc.writeRef())) || !enc) return;

    rhi::RenderPassColorAttachment att{};
    att.view = back->getDefaultView();
    att.loadOp = rhi::LoadOp::DontCare;
    att.storeOp = rhi::StoreOp::Store;
    rhi::RenderPassDesc rpd{};
    rpd.colorAttachments = &att;
    rpd.colorAttachmentCount = 1;
    if (rhi::IRenderPassEncoder *pass = enc->beginRenderPass(rpd))
    {
        if (rhi::IRenderPipeline *pipe = dev->get_pipeline(bdesc.format, false))
        {
            rhi::IShaderObject *root = pass->bindPipeline(pipe);
            rhi::ShaderCursor cursor(root);
            const float inv_size[2] = {2.0f, 2.0f};
            cursor["invSize"].setData(inv_size, sizeof(inv_size));
            cursor["tex"].setBinding(scene->handle);
            cursor["samp"].setBinding(dev->nearest_sampler.get());

            rhi::RenderState rs{};
            rs.viewportCount = 1;
            rs.viewports[0] =
                rhi::Viewport::fromSize(static_cast<float>(bw), static_cast<float>(bh));
            rs.scissorRectCount = 1;
            rs.scissorRects[0] = rhi::ScissorRect::fromSize(bw, bh);
            rs.vertexBufferCount = 1;
            rs.vertexBuffers[0] = rhi::BufferOffsetPair(dev->present_vb, 0);
            rs.indexBuffer = rhi::BufferOffsetPair(dev->present_ib, 0);
            rs.indexFormat = rhi::IndexFormat::Uint32;
            pass->setRenderState(rs);

            rhi::DrawArguments args{};
            args.vertexCount = 6;
            args.instanceCount = 1;
            pass->drawIndexed(args);
        }
        pass->end();
    }
    Slang::ComPtr<rhi::ICommandBuffer> cmd;
    if (SLANG_SUCCEEDED(enc->finish(cmd.writeRef())) && cmd) dev->queue->submit(cmd);
    swapchain->present();
}

inline device *as_device(render_device *d)
{
    if (!d) return nullptr;
    auto *cand = dynamic_cast<device *>(d);
    return (cand && cand->magic == device::MAGIC) ? cand : nullptr;
}
} // namespace rhi_detail

render_device *create_slang_rhi_device(const slang_rhi_device_opts &opts)
{
    auto *d = new rhi_detail::device();
    if (!d->init(opts, false))
    {
        delete d;
        return nullptr;
    }
    return d;
}

render_device *create_sdl3_slang_rhi_device(const slang_rhi_device_opts &opts)
{
#if defined(PUFFERUI_ENABLE_SDL3)
    auto *d = new rhi_detail::device();
    if (!d->init(opts, true))
    {
        delete d;
        return nullptr;
    }
    return d;
#else
    (void)opts;
    return nullptr;
#endif
}

void destroy_slang_rhi_device(render_device *d)
{
    delete d;
}

bool is_slang_rhi_device(render_device *d)
{
    return rhi_detail::as_device(d) != nullptr;
}

render_surface *create_slang_rhi_surface(render_device *d, const slang_rhi_surface_opts &opts)
{
    auto *dev = rhi_detail::as_device(d);
    return dev ? dev->make_surface(opts) : nullptr;
}

const char *slang_rhi_device_name(render_device *d)
{
    auto *dev = rhi_detail::as_device(d);
    return dev ? dev->label.c_str() : "";
}

bool slang_rhi_wait_idle(render_device *d)
{
    auto *dev = rhi_detail::as_device(d);
    if (!dev || !dev->queue) return false;
    dev->flush();
    return SLANG_SUCCEEDED(dev->queue->waitOnHost());
}
#else
render_device *create_slang_rhi_device(const slang_rhi_device_opts &)
{
    return nullptr;
}
render_device *create_sdl3_slang_rhi_device(const slang_rhi_device_opts &)
{
    return nullptr;
}
void destroy_slang_rhi_device(render_device *d)
{
    delete d;
}
bool is_slang_rhi_device(render_device *)
{
    return false;
}
render_surface *create_slang_rhi_surface(render_device *, const slang_rhi_surface_opts &)
{
    return nullptr;
}
const char *slang_rhi_device_name(render_device *)
{
    return "";
}
bool slang_rhi_wait_idle(render_device *)
{
    return false;
}
#endif
