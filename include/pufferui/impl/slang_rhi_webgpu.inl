// pufferui/impl/slang_rhi_webgpu.inl - direct WebGPU (emdawnwebgpu) backend.
// Included by pufferui.h inside `namespace pui` on Emscripten builds when
// PUFFERUI_ENABLE_SLANG_RHI is defined, using precompiled WGSL shaders from
// slang_rhi_wgsl.inl so browser builds drop libslang-compiler.a completely.
#if defined(PUFFERUI_ENABLE_SLANG_RHI) && defined(__EMSCRIPTEN__)
namespace rhi_detail
{
inline WGPUStringView wgpu_str(const char *s)
{
    return s ? WGPUStringView{s, std::strlen(s)} : WGPUStringView{nullptr, 0};
}

inline WGPUWaitStatus wait_future(WGPUInstance instance, WGPUFuture future)
{
    WGPUFutureWaitInfo wi = WGPU_FUTURE_WAIT_INFO_INIT;
    wi.future = future;
    return wgpuInstanceWaitAny(instance, 1, &wi, UINT64_MAX);
}

inline WGPUTextureFormat choose_surface_format(WGPUSurface surf, WGPUAdapter adapter)
{
    WGPUSurfaceCapabilities caps = WGPU_SURFACE_CAPABILITIES_INIT;
    wgpuSurfaceGetCapabilities(surf, adapter, &caps);
    // Prefer non-sRGB formats to match PufferUI's sRGB-encoded UI colors (no double gamma).
    static constexpr WGPUTextureFormat preferred[] = {
        WGPUTextureFormat_BGRA8Unorm,
        WGPUTextureFormat_RGBA8Unorm,
    };
    WGPUTextureFormat chosen = WGPUTextureFormat_BGRA8Unorm;
    bool found = false;
    for (WGPUTextureFormat want : preferred)
    {
        for (size_t i = 0; i < caps.formatCount; ++i)
        {
            if (caps.formats && caps.formats[i] == want)
            {
                chosen = want;
                found = true;
                break;
            }
        }
        if (found) break;
    }
    if (!found && caps.formatCount > 0 && caps.formats) chosen = caps.formats[0];
    wgpuSurfaceCapabilitiesFreeMembers(caps);
    return chosen;
}

struct texture
{
    WGPUTexture handle = nullptr;
    WGPUTextureView view = nullptr;
    WGPUBuffer inv_buf = nullptr;
    WGPUBindGroup rounded_bg = nullptr;
    WGPUBindGroup slug_bg = nullptr;
    i32 w = 0, h = 0;
    bool target = false;
    bool linear = false;
    WGPUTextureFormat format = WGPUTextureFormat_RGBA8Unorm;

    ~texture()
    {
        if (slug_bg) wgpuBindGroupRelease(slug_bg);
        if (rounded_bg) wgpuBindGroupRelease(rounded_bg);
        if (inv_buf) wgpuBufferRelease(inv_buf);
        if (view) wgpuTextureViewRelease(view);
        if (handle) wgpuTextureRelease(handle);
    }
};

struct rounded_instance
{
    rect area{};
    corner_radii radii{};
    color shades[4]{};
    color underlay{};
    u32 gradient = 0;
};

struct glyph_instance
{
    f32 x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    f32 bx = 0, by = 0, scale = 1, gamma = 1;
    f32 r = 1, g = 1, b = 1, a = 1;
    u32 location = 0;
};

enum class pipe_kind : u8
{
    MESH_BLEND,
    MESH_OPAQUE,
    ROUNDED,
    SLUG
};

struct pipeline_entry
{
    WGPUTextureFormat format = WGPUTextureFormat_Undefined;
    pipe_kind kind = pipe_kind::MESH_BLEND;
    WGPURenderPipeline pipe = nullptr;
};

struct mesh_bg_entry
{
    WGPUBuffer inv_buf = nullptr;
    texture *sample = nullptr;
    bool linear = false;
    WGPUBindGroup bg = nullptr;
};

struct draw_op
{
    enum class kind : u8
    {
        CLEAR,
        DRAW,
        DRAW_ROUNDED,
        DRAW_SLUG,
        UPLOAD_TEX,
        UPLOAD_SLUG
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
    i32 ux = 0, uy = 0, uw = 0, uh = 0;
    usize upload_offset = 0;
    usize upload_bytes = 0;
    usize slug_dst_offset = 0;
};

struct frame_ring_slot
{
    WGPUBuffer vertex_buf = nullptr;
    WGPUBuffer index_buf = nullptr;
    WGPUBuffer rounded_buf = nullptr;
    WGPUBuffer glyph_buf = nullptr;
    usize vertex_cap = 0, index_cap = 0, rounded_cap = 0, glyph_cap = 0;

    void release()
    {
        if (vertex_buf) wgpuBufferRelease(vertex_buf);
        if (index_buf) wgpuBufferRelease(index_buf);
        if (rounded_buf) wgpuBufferRelease(rounded_buf);
        if (glyph_buf) wgpuBufferRelease(glyph_buf);
        vertex_buf = index_buf = rounded_buf = glyph_buf = nullptr;
        vertex_cap = index_cap = rounded_cap = glyph_cap = 0;
    }
};

struct device;

struct surface : render_surface
{
    device *dev = nullptr;
    void *native_window = nullptr;
    WGPUSurface swapchain = nullptr;
    WGPUTextureFormat format = WGPUTextureFormat_BGRA8Unorm;
    bool configured = false;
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
    static constexpr usize FRAME_SLOTS = 3;
    static constexpr usize SLUG_BUFFER_BYTES = 4 * 1024 * 1024;
    u32 magic = MAGIC;

    WGPUInstance instance = nullptr;
    WGPUAdapter adapter = nullptr;
    WGPUDevice dev = nullptr;
    WGPUQueue queue = nullptr;

    WGPUShaderModule mesh_mod = nullptr;
    WGPUBindGroupLayout mesh_bgl = nullptr;
    WGPUPipelineLayout mesh_pl = nullptr;

    WGPUShaderModule rounded_mod = nullptr;
    WGPUBindGroupLayout rounded_bgl = nullptr;
    WGPUPipelineLayout rounded_pl = nullptr;

#if defined(PUFFERUI_ENABLE_HARFBUZZ)
    WGPUShaderModule slug_mod = nullptr;
    WGPUBindGroupLayout slug_bgl = nullptr;
    WGPUPipelineLayout slug_pl = nullptr;
    WGPUBuffer slug_buf = nullptr;
    usize slug_used = 0;
#endif

    WGPUSampler linear_sampler = nullptr;
    WGPUSampler nearest_sampler = nullptr;
    frame_ring_slot slots[FRAME_SLOTS]{};
    usize slot_idx = 0;
    WGPUBuffer present_vb = nullptr;
    WGPUBuffer present_ib = nullptr;
    WGPUBuffer present_inv_buf = nullptr;

    std::vector<pipeline_entry> pipelines;
    std::vector<mesh_bg_entry> mesh_bgs;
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

    std::vector<vertex> frame_verts;
    std::vector<u32> frame_indices;
    std::vector<rounded_instance> frame_rounded;
    std::vector<glyph_instance> frame_glyphs;
    std::vector<u8> frame_uploads;
    std::vector<draw_op> ops;

    render_painter *create_painter(context &c) override;

    backend_caps caps() const override
    {
        return backend_caps::RENDER_TARGETS | backend_caps::SCISSOR |
               backend_caps::STREAMING_TEXTURES | backend_caps::SHARED_DEVICE |
               backend_caps::READ_PIXELS;
    }

    WGPUShaderModule create_wgsl_module(const char *code, const char *name)
    {
        WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
        wgsl.code = wgpu_str(code);
        WGPUShaderModuleDescriptor md = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
        md.nextInChain = &wgsl.chain;
        md.label = wgpu_str(name);
        return wgpuDeviceCreateShaderModule(dev, &md);
    }

    WGPUBuffer create_buffer(usize bytes, WGPUBufferUsage usage, const void *initial,
                             const char *name)
    {
        const usize aligned = (bytes + 3u) & ~usize(3u);
        WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
        bd.label = wgpu_str(name);
        bd.usage = usage | (initial ? WGPUBufferUsage_CopyDst : WGPUBufferUsage_None);
        bd.size = aligned > 0 ? aligned : 4;
        WGPUBuffer buf = wgpuDeviceCreateBuffer(dev, &bd);
        if (buf && initial && bytes > 0) wgpuQueueWriteBuffer(queue, buf, 0, initial, aligned);
        return buf;
    }

    bool wait_on_host()
    {
        if (!instance || !queue) return false;
        struct wait_state
        {
            bool done = false;
        } st;
        WGPUQueueWorkDoneCallbackInfo cbi = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
        cbi.mode = WGPUCallbackMode_AllowProcessEvents;
        cbi.callback = [](WGPUQueueWorkDoneStatus, WGPUStringView, void *ud1, void *)
        { static_cast<wait_state *>(ud1)->done = true; };
        cbi.userdata1 = &st;
        const WGPUFuture f = wgpuQueueOnSubmittedWorkDone(queue, cbi);
        return wait_future(instance, f) == WGPUWaitStatus_Success;
    }

    bool init(const slang_rhi_device_opts &opts, bool use_sdl)
    {
        sdl_host = use_sdl;
        vsync_enabled = opts.vsync;

        // 1. Create WebGPU instance with TimedWaitAny (works via Emscripten JSPI).
        static const WGPUInstanceFeatureName inst_features[] = {
            WGPUInstanceFeatureName_TimedWaitAny};
        WGPUInstanceLimits inst_limits = WGPU_INSTANCE_LIMITS_INIT;
        inst_limits.timedWaitAnyMaxCount = 1;
        WGPUInstanceDescriptor inst_desc = WGPU_INSTANCE_DESCRIPTOR_INIT;
        inst_desc.requiredFeatureCount = 1;
        inst_desc.requiredFeatures = inst_features;
        inst_desc.requiredLimits = &inst_limits;
        instance = wgpuCreateInstance(&inst_desc);
        if (!instance) return false;

        // 2. Request adapter.
        {
            struct adapter_req
            {
                WGPURequestAdapterStatus status = WGPURequestAdapterStatus_Error;
                WGPUAdapter adapter = nullptr;
            } req;
            WGPURequestAdapterOptions aopt = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
            aopt.powerPreference = WGPUPowerPreference_HighPerformance;
            WGPURequestAdapterCallbackInfo cbi = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
            cbi.mode = WGPUCallbackMode_AllowProcessEvents;
            cbi.callback = [](WGPURequestAdapterStatus s, WGPUAdapter a, WGPUStringView, void *ud1,
                              void *)
            {
                auto *r = static_cast<adapter_req *>(ud1);
                r->status = s;
                r->adapter = a;
            };
            cbi.userdata1 = &req;
            const WGPUFuture f = wgpuInstanceRequestAdapter(instance, &aopt, cbi);
            if (wait_future(instance, f) != WGPUWaitStatus_Success ||
                req.status != WGPURequestAdapterStatus_Success || !req.adapter)
                return false;
            adapter = req.adapter;
        }

        // 3. Request device.
        {
            struct dev_req
            {
                WGPURequestDeviceStatus status = WGPURequestDeviceStatus_Error;
                WGPUDevice dev = nullptr;
            } req;
            WGPUDeviceDescriptor ddesc = WGPU_DEVICE_DESCRIPTOR_INIT;
            ddesc.label = wgpu_str("pufferui_webgpu");
            ddesc.uncapturedErrorCallbackInfo.callback =
                [](const WGPUDevice *, WGPUErrorType type, WGPUStringView msg, void *, void *)
            {
                std::fprintf(stderr, "PufferUI WebGPU error (%u): %.*s\n",
                             static_cast<unsigned>(type), static_cast<int>(msg.length),
                             msg.data ? msg.data : "");
            };
            ddesc.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
            ddesc.deviceLostCallbackInfo.callback =
                [](const WGPUDevice *, WGPUDeviceLostReason reason, WGPUStringView msg, void *,
                   void *)
            {
                if (reason != WGPUDeviceLostReason_Destroyed)
                    std::fprintf(stderr, "PufferUI WebGPU device lost (%u): %.*s\n",
                                 static_cast<unsigned>(reason), static_cast<int>(msg.length),
                                 msg.data ? msg.data : "");
            };
            WGPURequestDeviceCallbackInfo cbi = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
            cbi.mode = WGPUCallbackMode_AllowProcessEvents;
            cbi.callback = [](WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView, void *ud1,
                              void *)
            {
                auto *r = static_cast<dev_req *>(ud1);
                r->status = s;
                r->dev = d;
            };
            cbi.userdata1 = &req;
            const WGPUFuture f = wgpuAdapterRequestDevice(adapter, &ddesc, cbi);
            if (wait_future(instance, f) != WGPUWaitStatus_Success ||
                req.status != WGPURequestDeviceStatus_Success || !req.dev)
                return false;
            dev = req.dev;
        }

        queue = wgpuDeviceGetQueue(dev);
        if (!queue) return false;

        label = "WebGPU (Precompiled WGSL";
        WGPUAdapterInfo ainfo = WGPU_ADAPTER_INFO_INIT;
        if (wgpuAdapterGetInfo(adapter, &ainfo) == WGPUStatus_Success)
        {
            if (ainfo.description.data && ainfo.description.length > 0)
            {
                label += " - ";
                label.append(ainfo.description.data, ainfo.description.length);
            }
            else if (ainfo.vendor.data && ainfo.vendor.length > 0)
            {
                label += " - ";
                label.append(ainfo.vendor.data, ainfo.vendor.length);
            }
            wgpuAdapterInfoFreeMembers(ainfo);
        }
        label += ")";

        // 4. Create precompiled WGSL shader modules & bind group layouts.
        mesh_mod = create_wgsl_module(WGSL_MESH_SHADER, "pui_mesh_wgsl");
        if (!mesh_mod) return false;
        {
            WGPUBindGroupLayoutEntry entries[3]{
                WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
                WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
                WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
            };
            entries[0].binding = 0;
            entries[0].visibility = WGPUShaderStage_Vertex;
            entries[0].buffer.type = WGPUBufferBindingType_Uniform;
            entries[0].buffer.minBindingSize = 16;

            entries[1].binding = 1;
            entries[1].visibility = WGPUShaderStage_Fragment;
            entries[1].texture.sampleType = WGPUTextureSampleType_Float;
            entries[1].texture.viewDimension = WGPUTextureViewDimension_2D;

            entries[2].binding = 2;
            entries[2].visibility = WGPUShaderStage_Fragment;
            entries[2].sampler.type = WGPUSamplerBindingType_Filtering;

            WGPUBindGroupLayoutDescriptor bgld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
            bgld.entryCount = 3;
            bgld.entries = entries;
            mesh_bgl = wgpuDeviceCreateBindGroupLayout(dev, &bgld);
            if (!mesh_bgl) return false;

            WGPUPipelineLayoutDescriptor pld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
            pld.bindGroupLayoutCount = 1;
            pld.bindGroupLayouts = &mesh_bgl;
            mesh_pl = wgpuDeviceCreatePipelineLayout(dev, &pld);
            if (!mesh_pl) return false;
        }

        rounded_mod = create_wgsl_module(WGSL_ROUNDED_SHADER, "pui_rounded_wgsl");
        if (rounded_mod)
        {
            WGPUBindGroupLayoutEntry entry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
            entry.binding = 0;
            entry.visibility = WGPUShaderStage_Vertex;
            entry.buffer.type = WGPUBufferBindingType_Uniform;
            entry.buffer.minBindingSize = 16;

            WGPUBindGroupLayoutDescriptor bgld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
            bgld.entryCount = 1;
            bgld.entries = &entry;
            rounded_bgl = wgpuDeviceCreateBindGroupLayout(dev, &bgld);
            if (rounded_bgl)
            {
                WGPUPipelineLayoutDescriptor pld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
                pld.bindGroupLayoutCount = 1;
                pld.bindGroupLayouts = &rounded_bgl;
                rounded_pl = wgpuDeviceCreatePipelineLayout(dev, &pld);
            }
        }

#if defined(PUFFERUI_ENABLE_HARFBUZZ)
        slug_mod = create_wgsl_module(WGSL_SLUG_SHADER, "pui_slug_wgsl");
        if (slug_mod)
        {
            WGPUBindGroupLayoutEntry entries[2]{
                WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
                WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
            };
            entries[0].binding = 0;
            entries[0].visibility = WGPUShaderStage_Vertex;
            entries[0].buffer.type = WGPUBufferBindingType_Uniform;
            entries[0].buffer.minBindingSize = 16;

            entries[1].binding = 1;
            entries[1].visibility = WGPUShaderStage_Fragment;
            entries[1].buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
            entries[1].buffer.minBindingSize = 8;

            WGPUBindGroupLayoutDescriptor bgld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
            bgld.entryCount = 2;
            bgld.entries = entries;
            slug_bgl = wgpuDeviceCreateBindGroupLayout(dev, &bgld);
            if (slug_bgl)
            {
                WGPUPipelineLayoutDescriptor pld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
                pld.bindGroupLayoutCount = 1;
                pld.bindGroupLayouts = &slug_bgl;
                slug_pl = wgpuDeviceCreatePipelineLayout(dev, &pld);
            }
            slug_buf = create_buffer(SLUG_BUFFER_BYTES,
                                     WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst, nullptr,
                                     "pui_webgpu_slug_atlas");
            if (!slug_bgl || !slug_pl || !slug_buf)
            {
                if (slug_buf) wgpuBufferRelease(slug_buf);
                if (slug_pl) wgpuPipelineLayoutRelease(slug_pl);
                if (slug_bgl) wgpuBindGroupLayoutRelease(slug_bgl);
                if (slug_mod) wgpuShaderModuleRelease(slug_mod);
                slug_buf = nullptr;
                slug_pl = nullptr;
                slug_bgl = nullptr;
                slug_mod = nullptr;
            }
        }
#endif

        // 5. Samplers, white texture, and immutable present quad.
        WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
        sd.addressModeU = WGPUAddressMode_ClampToEdge;
        sd.addressModeV = WGPUAddressMode_ClampToEdge;
        sd.addressModeW = WGPUAddressMode_ClampToEdge;
        sd.magFilter = WGPUFilterMode_Linear;
        sd.minFilter = WGPUFilterMode_Linear;
        sd.mipmapFilter = WGPUMipmapFilterMode_Linear;
        sd.maxAnisotropy = 1;
        linear_sampler = wgpuDeviceCreateSampler(dev, &sd);
        if (!linear_sampler) return false;

        sd.magFilter = WGPUFilterMode_Nearest;
        sd.minFilter = WGPUFilterMode_Nearest;
        sd.mipmapFilter = WGPUMipmapFilterMode_Nearest;
        nearest_sampler = wgpuDeviceCreateSampler(dev, &sd);
        if (!nearest_sampler) return false;

        const u8 px[4] = {255, 255, 255, 255};
        white = make_texture(1, 1, false, px);
        if (!white) return false;

        const vertex pquad[4] = {
            {0.0f, 0.0f, 0.0f, 0.0f, color::white()},
            {1.0f, 0.0f, 1.0f, 0.0f, color::white()},
            {1.0f, 1.0f, 1.0f, 1.0f, color::white()},
            {0.0f, 1.0f, 0.0f, 1.0f, color::white()},
        };
        const u32 pidx[6] = {0, 1, 2, 0, 2, 3};
        const f32 pinv[4] = {2.0f, 2.0f, 0.0f, 0.0f};
        present_vb = create_buffer(sizeof(pquad), WGPUBufferUsage_Vertex, pquad, "pui_present_vb");
        present_ib = create_buffer(sizeof(pidx), WGPUBufferUsage_Index, pidx, "pui_present_ib");
        present_inv_buf =
            create_buffer(sizeof(pinv), WGPUBufferUsage_Uniform, pinv, "pui_present_inv");
        if (!present_vb || !present_ib || !present_inv_buf) return false;
        return true;
    }

    ~device() override
    {
        wait_on_host();
        ops.clear();
        for (surface *s : surfaces)
        {
            if (s->swapchain)
            {
                if (s->configured) wgpuSurfaceUnconfigure(s->swapchain);
                wgpuSurfaceRelease(s->swapchain);
            }
            delete s;
        }
        surfaces.clear();
        for (texture *t : textures) delete t;
        textures.clear();
        white = nullptr;
        for (auto &pe : pipelines)
            if (pe.pipe) wgpuRenderPipelineRelease(pe.pipe);
        pipelines.clear();
        for (auto &be : mesh_bgs)
            if (be.bg) wgpuBindGroupRelease(be.bg);
        mesh_bgs.clear();
        for (auto &sl : slots) sl.release();
        if (present_inv_buf) wgpuBufferRelease(present_inv_buf);
        if (present_vb) wgpuBufferRelease(present_vb);
        if (present_ib) wgpuBufferRelease(present_ib);
        if (linear_sampler) wgpuSamplerRelease(linear_sampler);
        if (nearest_sampler) wgpuSamplerRelease(nearest_sampler);
#if defined(PUFFERUI_ENABLE_HARFBUZZ)
        if (slug_buf) wgpuBufferRelease(slug_buf);
        if (slug_pl) wgpuPipelineLayoutRelease(slug_pl);
        if (slug_bgl) wgpuBindGroupLayoutRelease(slug_bgl);
        if (slug_mod) wgpuShaderModuleRelease(slug_mod);
#endif
        if (rounded_pl) wgpuPipelineLayoutRelease(rounded_pl);
        if (rounded_bgl) wgpuBindGroupLayoutRelease(rounded_bgl);
        if (rounded_mod) wgpuShaderModuleRelease(rounded_mod);
        if (mesh_pl) wgpuPipelineLayoutRelease(mesh_pl);
        if (mesh_bgl) wgpuBindGroupLayoutRelease(mesh_bgl);
        if (mesh_mod) wgpuShaderModuleRelease(mesh_mod);
        if (queue) wgpuQueueRelease(queue);
        if (dev) wgpuDeviceRelease(dev);
        if (adapter) wgpuAdapterRelease(adapter);
        if (instance) wgpuInstanceRelease(instance);
#if defined(PUFFERUI_ENABLE_SDL3)
        for (SDL_Cursor *c : cursors)
            if (c) SDL_DestroyCursor(c);
#endif
    }

    WGPURenderPipeline get_pipeline(WGPUTextureFormat fmt, pipe_kind kind)
    {
        for (const auto &e : pipelines)
            if (e.format == fmt && e.kind == kind) return e.pipe;

        WGPURenderPipelineDescriptor pd = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        pd.primitive.topology = WGPUPrimitiveTopology_TriangleList;
        pd.primitive.cullMode = WGPUCullMode_None;
        pd.multisample.count = 1;
        pd.multisample.mask = 0xFFFFFFFFu;

        WGPUBlendState blend = WGPU_BLEND_STATE_INIT;
        blend.color.operation = WGPUBlendOperation_Add;
        blend.color.srcFactor =
            (kind == pipe_kind::ROUNDED) ? WGPUBlendFactor_One : WGPUBlendFactor_SrcAlpha;
        blend.color.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
        blend.alpha.operation = WGPUBlendOperation_Add;
        blend.alpha.srcFactor = WGPUBlendFactor_One;
        blend.alpha.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;

        WGPUColorTargetState ct = WGPU_COLOR_TARGET_STATE_INIT;
        ct.format = fmt;
        ct.blend = (kind != pipe_kind::MESH_OPAQUE) ? &blend : nullptr;
        ct.writeMask = WGPUColorWriteMask_All;

        WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
        frag.targetCount = 1;
        frag.targets = &ct;

        WGPUVertexBufferLayout vbl = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
        WGPUVertexAttribute mesh_attrs[3]{};
        WGPUVertexAttribute rounded_attrs[8]{};
        WGPUVertexAttribute slug_attrs[4]{};

        auto make_attr = [](WGPUVertexFormat f, uint64_t off, uint32_t loc)
        {
            WGPUVertexAttribute a = WGPU_VERTEX_ATTRIBUTE_INIT;
            a.format = f;
            a.offset = off;
            a.shaderLocation = loc;
            return a;
        };

        if (kind == pipe_kind::MESH_BLEND || kind == pipe_kind::MESH_OPAQUE)
        {
            if (!mesh_mod || !mesh_pl) return nullptr;
            mesh_attrs[0] = make_attr(WGPUVertexFormat_Float32x2, offsetof(vertex, x), 0);
            mesh_attrs[1] = make_attr(WGPUVertexFormat_Float32x2, offsetof(vertex, u), 1);
            mesh_attrs[2] = make_attr(WGPUVertexFormat_Unorm8x4, offsetof(vertex, c), 2);
            vbl.stepMode = WGPUVertexStepMode_Vertex;
            vbl.arrayStride = sizeof(vertex);
            vbl.attributeCount = 3;
            vbl.attributes = mesh_attrs;

            pd.layout = mesh_pl;
            pd.vertex.module = mesh_mod;
            pd.vertex.entryPoint = wgpu_str("vs_main");
            pd.vertex.bufferCount = 1;
            pd.vertex.buffers = &vbl;
            frag.module = mesh_mod;
            frag.entryPoint = wgpu_str("fs_main");
        }
        else if (kind == pipe_kind::ROUNDED)
        {
            if (!rounded_mod || !rounded_pl) return nullptr;
            rounded_attrs[0] =
                make_attr(WGPUVertexFormat_Float32x4, offsetof(rounded_instance, area), 0);
            rounded_attrs[1] =
                make_attr(WGPUVertexFormat_Float32x4, offsetof(rounded_instance, radii), 1);
            rounded_attrs[2] =
                make_attr(WGPUVertexFormat_Unorm8x4, offsetof(rounded_instance, shades), 2);
            rounded_attrs[3] = make_attr(WGPUVertexFormat_Unorm8x4,
                                         offsetof(rounded_instance, shades) + sizeof(color), 3);
            rounded_attrs[4] = make_attr(WGPUVertexFormat_Unorm8x4,
                                         offsetof(rounded_instance, shades) + 2 * sizeof(color), 4);
            rounded_attrs[5] = make_attr(WGPUVertexFormat_Unorm8x4,
                                         offsetof(rounded_instance, shades) + 3 * sizeof(color), 5);
            rounded_attrs[6] =
                make_attr(WGPUVertexFormat_Unorm8x4, offsetof(rounded_instance, underlay), 6);
            rounded_attrs[7] =
                make_attr(WGPUVertexFormat_Uint32, offsetof(rounded_instance, gradient), 7);
            vbl.stepMode = WGPUVertexStepMode_Instance;
            vbl.arrayStride = sizeof(rounded_instance);
            vbl.attributeCount = 8;
            vbl.attributes = rounded_attrs;

            pd.layout = rounded_pl;
            pd.vertex.module = rounded_mod;
            pd.vertex.entryPoint = wgpu_str("vs_rounded");
            pd.vertex.bufferCount = 1;
            pd.vertex.buffers = &vbl;
            frag.module = rounded_mod;
            frag.entryPoint = wgpu_str("fs_rounded");
        }
#if defined(PUFFERUI_ENABLE_HARFBUZZ)
        else if (kind == pipe_kind::SLUG)
        {
            if (!slug_mod || !slug_pl) return nullptr;
            slug_attrs[0] =
                make_attr(WGPUVertexFormat_Float32x4, offsetof(glyph_instance, x0), 0);
            slug_attrs[1] =
                make_attr(WGPUVertexFormat_Float32x4, offsetof(glyph_instance, bx), 1);
            slug_attrs[2] =
                make_attr(WGPUVertexFormat_Float32x4, offsetof(glyph_instance, r), 2);
            slug_attrs[3] =
                make_attr(WGPUVertexFormat_Uint32, offsetof(glyph_instance, location), 3);
            vbl.stepMode = WGPUVertexStepMode_Instance;
            vbl.arrayStride = sizeof(glyph_instance);
            vbl.attributeCount = 4;
            vbl.attributes = slug_attrs;

            pd.layout = slug_pl;
            pd.vertex.module = slug_mod;
            pd.vertex.entryPoint = wgpu_str("vs_slug");
            pd.vertex.bufferCount = 1;
            pd.vertex.buffers = &vbl;
            frag.module = slug_mod;
            frag.entryPoint = wgpu_str("fs_slug");
        }
#endif
        else
        {
            return nullptr;
        }
        pd.fragment = &frag;

        WGPURenderPipeline pipe = wgpuDeviceCreateRenderPipeline(dev, &pd);
        if (!pipe) return nullptr;
        pipelines.push_back({fmt, kind, pipe});
        return pipe;
    }

    texture *make_texture(i32 w, i32 h, bool is_target, const u8 *rgba)
    {
        if (w <= 0 || h <= 0) return nullptr;
        WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
        td.dimension = WGPUTextureDimension_2D;
        td.size = {static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1};
        td.format = WGPUTextureFormat_RGBA8Unorm;
        td.mipLevelCount = 1;
        td.sampleCount = 1;
        td.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopySrc |
                   WGPUTextureUsage_CopyDst;
        if (is_target) td.usage |= WGPUTextureUsage_RenderAttachment;

        auto *t = new texture();
        t->w = w;
        t->h = h;
        t->target = is_target;
        t->linear = is_target;
        t->format = td.format;
        t->handle = wgpuDeviceCreateTexture(dev, &td);
        if (!t->handle)
        {
            delete t;
            return nullptr;
        }
        t->view = wgpuTextureCreateView(t->handle, nullptr);
        if (!t->view)
        {
            delete t;
            return nullptr;
        }
        if (is_target)
        {
            const f32 inv[4] = {2.0f / static_cast<f32>(w), 2.0f / static_cast<f32>(h), 0.0f, 0.0f};
            t->inv_buf =
                create_buffer(sizeof(inv), WGPUBufferUsage_Uniform, inv, "pui_target_inv");
            if (!t->inv_buf)
            {
                delete t;
                return nullptr;
            }
            if (rounded_bgl)
            {
                WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
                e.binding = 0;
                e.buffer = t->inv_buf;
                e.size = 16;
                WGPUBindGroupDescriptor bgd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
                bgd.layout = rounded_bgl;
                bgd.entryCount = 1;
                bgd.entries = &e;
                t->rounded_bg = wgpuDeviceCreateBindGroup(dev, &bgd);
            }
#if defined(PUFFERUI_ENABLE_HARFBUZZ)
            if (slug_bgl && slug_buf)
            {
                WGPUBindGroupEntry e[2]{WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
                e[0].binding = 0;
                e[0].buffer = t->inv_buf;
                e[0].size = 16;
                e[1].binding = 1;
                e[1].buffer = slug_buf;
                e[1].size = SLUG_BUFFER_BYTES;
                WGPUBindGroupDescriptor bgd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
                bgd.layout = slug_bgl;
                bgd.entryCount = 2;
                bgd.entries = e;
                t->slug_bg = wgpuDeviceCreateBindGroup(dev, &bgd);
            }
#endif
        }
        else if (rgba)
        {
            WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            dst.texture = t->handle;
            dst.aspect = WGPUTextureAspect_All;
            WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
            layout.bytesPerRow = static_cast<uint32_t>(w) * 4;
            layout.rowsPerImage = static_cast<uint32_t>(h);
            const WGPUExtent3D ext{static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1};
            wgpuQueueWriteTexture(queue, &dst, rgba, static_cast<usize>(w) * h * 4, &layout, &ext);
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
        op.upload_bytes = bytes;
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
        wait_on_host();
        if (current_target_ == t) current_target_ = nullptr;
        for (usize i = 0; i < mesh_bgs.size();)
        {
            if (mesh_bgs[i].sample == t || (t->inv_buf && mesh_bgs[i].inv_buf == t->inv_buf))
            {
                if (mesh_bgs[i].bg) wgpuBindGroupRelease(mesh_bgs[i].bg);
                mesh_bgs[i] = mesh_bgs.back();
                mesh_bgs.pop_back();
            }
            else
            {
                ++i;
            }
        }
        for (usize i = 0; i < textures.size(); ++i)
        {
            if (textures[i] == t)
            {
                textures.erase(textures.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
        if (t->handle) wgpuTextureDestroy(t->handle);
        if (t->inv_buf) wgpuBufferDestroy(t->inv_buf);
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

    void queue_rounded_op(const rounded_instance &inst)
    {
        texture *dst =
            current_target_ ? current_target_ : (active_surface ? active_surface->scene : nullptr);
        if (!dst || !rounded_mod || !dst->rounded_bg) return;
        if (has_clip && (clip.w <= 0.0f || clip.h <= 0.0f)) return;
        const u32 base = static_cast<u32>(frame_rounded.size());
        frame_rounded.push_back(inst);
        if (!ops.empty())
        {
            draw_op &prev = ops.back();
            if (prev.op == draw_op::kind::DRAW_ROUNDED && prev.target == dst &&
                prev.has_clip == has_clip &&
                (!has_clip || (prev.clip.x == clip.x && prev.clip.y == clip.y &&
                               prev.clip.w == clip.w && prev.clip.h == clip.h)) &&
                prev.vertex_base + prev.index_count == base)
            {
                ++prev.index_count;
                return;
            }
        }
        draw_op op{};
        op.op = draw_op::kind::DRAW_ROUNDED;
        op.target = dst;
        op.has_clip = has_clip;
        op.clip = clip;
        op.vertex_base = base;
        op.index_count = 1;
        ops.push_back(op);
    }

#if defined(PUFFERUI_ENABLE_HARFBUZZ)
    bool queue_glyph_op(context *c, font_handle font, u32 index, vec2 baseline, f32 scale,
                        color tint)
    {
        if (!slug_mod || !slug_buf) return false;
        texture *dst =
            current_target_ ? current_target_ : (active_surface ? active_surface->scene : nullptr);
        if (!dst || !dst->slug_bg) return false;
        auto *outline = detail::harfbuzz_outline(c, font, index);
        if (!outline) return false;
        const auto &e = outline->extents;
        if (!e.width || !e.height || outline->data.empty()) return true;
        const rect box{baseline.x + e.x_bearing * scale - 1.0f,
                       baseline.y - e.y_bearing * scale - 1.0f, e.width * scale + 2.0f,
                       -e.height * scale + 2.0f};
        if (detail::outside_paint(c, box)) return true;

        const rect *cclip = c->clip_depth > 0 ? &c->clip_stack[c->clip_depth - 1] : nullptr;
        detail::dl_prepare(c, nullptr, cclip);
        detail::mesh_flush(c);

        if (!outline->uploaded)
        {
            const usize aligned = (slug_used + 7u) & ~usize(7u);
            if (aligned + outline->data.size() > SLUG_BUFFER_BYTES) return false;
            const usize uoff = frame_uploads.size();
            frame_uploads.resize(uoff + outline->data.size());
            std::memcpy(frame_uploads.data() + uoff, outline->data.data(), outline->data.size());
            draw_op up{};
            up.op = draw_op::kind::UPLOAD_SLUG;
            up.upload_offset = uoff;
            up.upload_bytes = outline->data.size();
            up.slug_dst_offset = aligned;
            ops.push_back(up);
            outline->location = static_cast<u32>(aligned / 8u);
            outline->chunk = 0;
            outline->uploaded = true;
            slug_used = aligned + outline->data.size();
        }

        if (has_clip && (clip.w <= 0.0f || clip.h <= 0.0f)) return true;
        const f32 density = c->render_scale;
        if (c->disabled_depth > 0)
            tint.a = static_cast<u8>(tint.a * clampf(c->disabled_alpha, 0.0f, 1.0f));
        const u32 base = static_cast<u32>(frame_glyphs.size());
        frame_glyphs.push_back({box.x * density, box.y * density, box.right() * density,
                                box.bottom() * density, baseline.x * density, baseline.y * density,
                                scale * density, c->active_theme.text_gamma, tint.r / 255.0f,
                                tint.g / 255.0f, tint.b / 255.0f, tint.a / 255.0f,
                                outline->location});
        if (!ops.empty())
        {
            draw_op &prev = ops.back();
            if (prev.op == draw_op::kind::DRAW_SLUG && prev.target == dst &&
                prev.has_clip == has_clip &&
                (!has_clip || (prev.clip.x == clip.x && prev.clip.y == clip.y &&
                               prev.clip.w == clip.w && prev.clip.h == clip.h)) &&
                prev.vertex_base + prev.index_count == base)
            {
                ++prev.index_count;
                return true;
            }
        }
        draw_op op{};
        op.op = draw_op::kind::DRAW_SLUG;
        op.target = dst;
        op.has_clip = has_clip;
        op.clip = clip;
        op.vertex_base = base;
        op.index_count = 1;
        ops.push_back(op);
        return true;
    }
#endif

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

    bool ensure_ring_buffer(WGPUBuffer &buf, usize &cap, usize needed, WGPUBufferUsage usage,
                            const char *name)
    {
        const usize aligned = (needed + 3u) & ~usize(3u);
        if (aligned <= cap && buf) return true;
        usize grow = std::max<usize>(aligned, 4096);
        if (cap > 0) grow = std::max(grow, cap * 2);
        grow = (grow + 3u) & ~usize(3u);
        if (buf) wgpuBufferRelease(buf);
        buf = create_buffer(grow, usage | WGPUBufferUsage_CopyDst, nullptr, name);
        if (!buf)
        {
            cap = 0;
            return false;
        }
        cap = grow;
        return true;
    }

    void clear_frame_staging()
    {
        frame_verts.clear();
        frame_indices.clear();
        frame_rounded.clear();
        frame_glyphs.clear();
        frame_uploads.clear();
        ops.clear();
    }

    WGPUBindGroup get_mesh_bg(WGPUBuffer inv_buf, texture *sample, bool linear)
    {
        if (!inv_buf || !sample || !sample->view) return nullptr;
        for (const auto &e : mesh_bgs)
            if (e.inv_buf == inv_buf && e.sample == sample && e.linear == linear) return e.bg;

        WGPUBindGroupEntry e[3]{
            WGPU_BIND_GROUP_ENTRY_INIT,
            WGPU_BIND_GROUP_ENTRY_INIT,
            WGPU_BIND_GROUP_ENTRY_INIT,
        };
        e[0].binding = 0;
        e[0].buffer = inv_buf;
        e[0].size = 16;
        e[1].binding = 1;
        e[1].textureView = sample->view;
        e[2].binding = 2;
        e[2].sampler = linear ? linear_sampler : nearest_sampler;

        WGPUBindGroupDescriptor bgd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        bgd.label = wgpu_str("pui_mesh_bg");
        bgd.layout = mesh_bgl;
        bgd.entryCount = 3;
        bgd.entries = e;
        WGPUBindGroup bg = wgpuDeviceCreateBindGroup(dev, &bgd);
        if (!bg) return nullptr;
        mesh_bgs.push_back({inv_buf, sample, linear, bg});
        return bg;
    }

    void flush()
    {
        if (ops.empty()) return;

        // 1. Upload textures and Slug curve data onto the queue (ordered before submit).
        bool has_render_ops = false;
        for (const draw_op &op : ops)
        {
            if (op.op == draw_op::kind::UPLOAD_TEX)
            {
                if (!op.sample || !op.sample->handle) continue;
                WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
                dst.texture = op.sample->handle;
                dst.origin = {static_cast<uint32_t>(op.ux), static_cast<uint32_t>(op.uy), 0};
                dst.aspect = WGPUTextureAspect_All;
                WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
                layout.bytesPerRow = static_cast<uint32_t>(op.uw) * 4;
                layout.rowsPerImage = static_cast<uint32_t>(op.uh);
                const WGPUExtent3D ext{static_cast<uint32_t>(op.uw), static_cast<uint32_t>(op.uh),
                                       1};
                wgpuQueueWriteTexture(queue, &dst, frame_uploads.data() + op.upload_offset,
                                      op.upload_bytes, &layout, &ext);
            }
#if defined(PUFFERUI_ENABLE_HARFBUZZ)
            else if (op.op == draw_op::kind::UPLOAD_SLUG)
            {
                if (!slug_buf || op.upload_bytes == 0) continue;
                const usize aligned = (op.upload_bytes + 3u) & ~usize(3u);
                wgpuQueueWriteBuffer(queue, slug_buf, op.slug_dst_offset,
                                     frame_uploads.data() + op.upload_offset, aligned);
            }
#endif
            else
            {
                has_render_ops = true;
            }
        }
        if (!has_render_ops)
        {
            clear_frame_staging();
            return;
        }

        // 2. Upload per-frame vertex/index/instance buffers into the active ring slot.
        frame_ring_slot &sl = slots[slot_idx];
        slot_idx = (slot_idx + 1) % FRAME_SLOTS;

        if (!frame_verts.empty())
        {
            const usize bytes = frame_verts.size() * sizeof(vertex);
            if (!ensure_ring_buffer(sl.vertex_buf, sl.vertex_cap, bytes, WGPUBufferUsage_Vertex,
                                    "pui_webgpu_vb"))
            {
                clear_frame_staging();
                return;
            }
            wgpuQueueWriteBuffer(queue, sl.vertex_buf, 0, frame_verts.data(), bytes);
        }
        if (!frame_indices.empty())
        {
            const usize bytes = frame_indices.size() * sizeof(u32);
            if (!ensure_ring_buffer(sl.index_buf, sl.index_cap, bytes, WGPUBufferUsage_Index,
                                    "pui_webgpu_ib"))
            {
                clear_frame_staging();
                return;
            }
            wgpuQueueWriteBuffer(queue, sl.index_buf, 0, frame_indices.data(), bytes);
        }
        if (!frame_rounded.empty())
        {
            const usize bytes = frame_rounded.size() * sizeof(rounded_instance);
            if (!ensure_ring_buffer(sl.rounded_buf, sl.rounded_cap, bytes, WGPUBufferUsage_Vertex,
                                    "pui_webgpu_rounded"))
            {
                clear_frame_staging();
                return;
            }
            wgpuQueueWriteBuffer(queue, sl.rounded_buf, 0, frame_rounded.data(), bytes);
        }
#if defined(PUFFERUI_ENABLE_HARFBUZZ)
        if (!frame_glyphs.empty())
        {
            const usize bytes = frame_glyphs.size() * sizeof(glyph_instance);
            if (!ensure_ring_buffer(sl.glyph_buf, sl.glyph_cap, bytes, WGPUBufferUsage_Vertex,
                                    "pui_webgpu_glyph"))
            {
                clear_frame_staging();
                return;
            }
            wgpuQueueWriteBuffer(queue, sl.glyph_buf, 0, frame_glyphs.data(), bytes);
        }
#endif

        // 3. Encode render passes.
        WGPUCommandEncoderDescriptor ced = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev, &ced);
        if (!enc)
        {
            clear_frame_staging();
            return;
        }

        WGPURenderPassEncoder pass = nullptr;
        texture *pass_target = nullptr;

        auto close_pass = [&]()
        {
            if (pass)
            {
                wgpuRenderPassEncoderEnd(pass);
                wgpuRenderPassEncoderRelease(pass);
                pass = nullptr;
                pass_target = nullptr;
            }
        };
        auto open_pass = [&](texture *t, WGPULoadOp load_op, color col) -> bool
        {
            close_pass();
            if (!t || !t->view) return false;
            WGPURenderPassColorAttachment att = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            att.view = t->view;
            att.loadOp = load_op;
            att.storeOp = WGPUStoreOp_Store;
            att.clearValue = {col.r / 255.0, col.g / 255.0, col.b / 255.0, col.a / 255.0};
            WGPURenderPassDescriptor rpd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            rpd.colorAttachmentCount = 1;
            rpd.colorAttachments = &att;
            pass = wgpuCommandEncoderBeginRenderPass(enc, &rpd);
            pass_target = pass ? t : nullptr;
            if (pass)
            {
                wgpuRenderPassEncoderSetViewport(pass, 0.0f, 0.0f, static_cast<f32>(t->w),
                                                 static_cast<f32>(t->h), 0.0f, 1.0f);
            }
            return pass != nullptr;
        };
        auto ensure_pass = [&](texture *t) -> bool
        {
            if (pass && pass_target == t) return true;
            return open_pass(t, WGPULoadOp_Load, {});
        };
        auto apply_scissor = [&](const draw_op &op) -> bool
        {
            i32 sx = 0, sy = 0, sw = op.target->w, sh = op.target->h;
            if (op.has_clip)
            {
                const i32 x0 =
                    std::clamp(static_cast<i32>(std::floor(op.clip.x)), 0, op.target->w);
                const i32 y0 =
                    std::clamp(static_cast<i32>(std::floor(op.clip.y)), 0, op.target->h);
                const i32 x1 =
                    std::clamp(static_cast<i32>(std::ceil(op.clip.right())), 0, op.target->w);
                const i32 y1 =
                    std::clamp(static_cast<i32>(std::ceil(op.clip.bottom())), 0, op.target->h);
                if (x1 <= x0 || y1 <= y0) return false;
                sx = x0;
                sy = y0;
                sw = x1 - x0;
                sh = y1 - y0;
            }
            wgpuRenderPassEncoderSetScissorRect(pass, static_cast<uint32_t>(sx),
                                                static_cast<uint32_t>(sy),
                                                static_cast<uint32_t>(sw),
                                                static_cast<uint32_t>(sh));
            return true;
        };

        for (const draw_op &op : ops)
        {
            if (op.op == draw_op::kind::CLEAR)
            {
                open_pass(op.target, WGPULoadOp_Clear, op.clear_col);
            }
            else if (op.op == draw_op::kind::DRAW)
            {
                if (!op.target || !op.target->inv_buf || !op.sample || !op.sample->view ||
                    !ensure_pass(op.target))
                    continue;
                if (!apply_scissor(op)) continue;
                WGPURenderPipeline pipe = get_pipeline(
                    op.target->format, op.blend ? pipe_kind::MESH_BLEND : pipe_kind::MESH_OPAQUE);
                if (!pipe) continue;
                WGPUBindGroup bg = get_mesh_bg(op.target->inv_buf, op.sample, op.linear);
                if (!bg) continue;
                wgpuRenderPassEncoderSetPipeline(pass, pipe);
                wgpuRenderPassEncoderSetBindGroup(pass, 0, bg, 0, nullptr);
                wgpuRenderPassEncoderSetVertexBuffer(pass, 0, sl.vertex_buf, 0, WGPU_WHOLE_SIZE);
                wgpuRenderPassEncoderSetIndexBuffer(pass, sl.index_buf, WGPUIndexFormat_Uint32, 0,
                                                    WGPU_WHOLE_SIZE);
                wgpuRenderPassEncoderDrawIndexed(pass, op.index_count, 1, op.index_base,
                                                 static_cast<int32_t>(op.vertex_base), 0);
            }
            else if (op.op == draw_op::kind::DRAW_ROUNDED)
            {
                if (!op.target || !op.target->rounded_bg || !ensure_pass(op.target)) continue;
                if (!apply_scissor(op)) continue;
                WGPURenderPipeline pipe = get_pipeline(op.target->format, pipe_kind::ROUNDED);
                if (!pipe) continue;
                wgpuRenderPassEncoderSetPipeline(pass, pipe);
                wgpuRenderPassEncoderSetBindGroup(pass, 0, op.target->rounded_bg, 0, nullptr);
                wgpuRenderPassEncoderSetVertexBuffer(
                    pass, 0, sl.rounded_buf,
                    static_cast<uint64_t>(op.vertex_base) * sizeof(rounded_instance),
                    static_cast<uint64_t>(op.index_count) * sizeof(rounded_instance));
                wgpuRenderPassEncoderDraw(pass, 6, op.index_count, 0, 0);
            }
#if defined(PUFFERUI_ENABLE_HARFBUZZ)
            else if (op.op == draw_op::kind::DRAW_SLUG)
            {
                if (!op.target || !op.target->slug_bg || !ensure_pass(op.target)) continue;
                if (!apply_scissor(op)) continue;
                WGPURenderPipeline pipe = get_pipeline(op.target->format, pipe_kind::SLUG);
                if (!pipe) continue;
                wgpuRenderPassEncoderSetPipeline(pass, pipe);
                wgpuRenderPassEncoderSetBindGroup(pass, 0, op.target->slug_bg, 0, nullptr);
                wgpuRenderPassEncoderSetVertexBuffer(
                    pass, 0, sl.glyph_buf,
                    static_cast<uint64_t>(op.vertex_base) * sizeof(glyph_instance),
                    static_cast<uint64_t>(op.index_count) * sizeof(glyph_instance));
                wgpuRenderPassEncoderDraw(pass, 6, op.index_count, 0, 0);
            }
#endif
        }
        close_pass();

        WGPUCommandBufferDescriptor cbd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, &cbd);
        wgpuCommandEncoderRelease(enc);
        if (cmd)
        {
            wgpuQueueSubmit(queue, 1, &cmd);
            wgpuCommandBufferRelease(cmd);
        }
        clear_frame_staging();
    }

    void begin_frame() override {}
    void end_frame() override { flush(); }

    bool read_pixels(texture_handle target, i32 x, i32 y, i32 w, i32 h, u8 *rgba) override
    {
        auto *t = reinterpret_cast<texture *>(target);
        if (!t || !t->handle || !rgba || w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > t->w ||
            y + h > t->h)
            return false;
        flush();

        const uint32_t row_pitch = ((static_cast<uint32_t>(w) * 4u) + 255u) & ~255u;
        const usize buf_bytes = static_cast<usize>(row_pitch) * static_cast<usize>(h);
        WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
        bd.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
        bd.size = buf_bytes;
        WGPUBuffer staging = wgpuDeviceCreateBuffer(dev, &bd);
        if (!staging) return false;

        WGPUCommandEncoderDescriptor ced = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev, &ced);
        if (!enc)
        {
            wgpuBufferRelease(staging);
            return false;
        }
        WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        src.texture = t->handle;
        src.origin = {static_cast<uint32_t>(x), static_cast<uint32_t>(y), 0};
        src.aspect = WGPUTextureAspect_All;
        WGPUTexelCopyBufferInfo dst = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
        dst.buffer = staging;
        dst.layout.bytesPerRow = row_pitch;
        dst.layout.rowsPerImage = static_cast<uint32_t>(h);
        const WGPUExtent3D ext{static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1};
        wgpuCommandEncoderCopyTextureToBuffer(enc, &src, &dst, &ext);
        WGPUCommandBufferDescriptor cbd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, &cbd);
        wgpuCommandEncoderRelease(enc);
        if (!cmd)
        {
            wgpuBufferRelease(staging);
            return false;
        }
        wgpuQueueSubmit(queue, 1, &cmd);
        wgpuCommandBufferRelease(cmd);

        struct map_req
        {
            WGPUMapAsyncStatus status = WGPUMapAsyncStatus_Error;
        } mreq;
        WGPUBufferMapCallbackInfo cbi = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
        cbi.mode = WGPUCallbackMode_AllowProcessEvents;
        cbi.callback = [](WGPUMapAsyncStatus s, WGPUStringView, void *ud1, void *)
        { static_cast<map_req *>(ud1)->status = s; };
        cbi.userdata1 = &mreq;
        const WGPUFuture f = wgpuBufferMapAsync(staging, WGPUMapMode_Read, 0, buf_bytes, cbi);
        bool ok = false;
        if (wait_future(instance, f) == WGPUWaitStatus_Success &&
            mreq.status == WGPUMapAsyncStatus_Success)
        {
            const auto *mapped =
                static_cast<const u8 *>(wgpuBufferGetConstMappedRange(staging, 0, buf_bytes));
            if (mapped)
            {
                for (i32 row = 0; row < h; ++row)
                {
                    std::memcpy(rgba + static_cast<usize>(row) * static_cast<usize>(w) * 4,
                                mapped + static_cast<usize>(row) * row_pitch,
                                static_cast<usize>(w) * 4);
                }
                ok = true;
            }
            wgpuBufferUnmap(staging);
        }
        wgpuBufferRelease(staging);
        return ok;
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

    void configure_surface(surface *s)
    {
        if (!s || !s->swapchain || s->width <= 0 || s->height <= 0) return;
        s->format = choose_surface_format(s->swapchain, adapter);
        WGPUSurfaceConfiguration cfg = WGPU_SURFACE_CONFIGURATION_INIT;
        cfg.device = dev;
        cfg.format = s->format;
        cfg.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopyDst;
        cfg.alphaMode = WGPUCompositeAlphaMode_Opaque;
        cfg.width = static_cast<uint32_t>(s->width);
        cfg.height = static_cast<uint32_t>(s->height);
        cfg.presentMode = WGPUPresentMode_Fifo;
        wgpuSurfaceConfigure(s->swapchain, &cfg);
        s->configured = true;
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
            WGPUEmscriptenSurfaceSourceCanvasHTMLSelector canvas =
                WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
            canvas.selector = wgpu_str("#canvas");
            WGPUSurfaceDescriptor sd = WGPU_SURFACE_DESCRIPTOR_INIT;
            sd.nextInChain = &canvas.chain;
            s->swapchain = wgpuInstanceCreateSurface(instance, &sd);
            if (!s->swapchain)
            {
                delete s;
                return nullptr;
            }
        }
#endif
        s->width = std::max(1, w);
        s->height = std::max(1, h);
        s->scene = make_texture(s->width, s->height, true, nullptr);
        if (!s->scene)
        {
            if (s->swapchain) wgpuSurfaceRelease(s->swapchain);
            delete s;
            return nullptr;
        }
        if (s->swapchain) configure_surface(s);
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
        wait_on_host();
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
        if (s->swapchain)
        {
            if (s->configured) wgpuSurfaceUnconfigure(s->swapchain);
            wgpuSurfaceRelease(s->swapchain);
        }
        delete s;
    }
};

struct rhi_painter final : renderer_detail::mesh_painter
{
    device *dev = nullptr;

    rhi_painter(context &c, device &d) : mesh_painter(c), dev(&d) {}

    bool can_draw_rounded() const
    {
        return dev && dev->rounded_mod && ctx->current_window && !ctx->overlay_depth;
    }

    void submit_rounded(rounded_instance inst)
    {
        const f32 scale = ctx->render_scale;
        if (detail::outside_paint(ctx, inst.area.pad(-1.0f / scale))) return;
        auto &r = inst.area;
        r = {r.x * scale, r.y * scale, r.w * scale, r.h * scale};
        if (!r.is_finite() || !std::isfinite(r.right()) || !std::isfinite(r.bottom())) return;
        auto &q = inst.radii;
        q = {q.tl * scale, q.tr * scale, q.br * scale, q.bl * scale};
        if (!std::isfinite(q.tl) || !std::isfinite(q.tr) || !std::isfinite(q.br) ||
            !std::isfinite(q.bl))
            return;
        if (inst.gradient)
        {
            const auto &s = inst.shades;
            inst.underlay = theme_lerp_color(theme_lerp_color(s[0], s[1], 0.5f),
                                             theme_lerp_color(s[3], s[2], 0.5f), 0.5f);
        }
        const rect *cclip = ctx->clip_depth > 0 ? &ctx->clip_stack[ctx->clip_depth - 1] : nullptr;
        detail::dl_prepare(ctx, nullptr, cclip);
        if (!storage.verts.empty()) detail::mesh_flush(ctx);
        if (ctx->disabled_depth > 0)
        {
            const f32 alpha = clampf(ctx->disabled_alpha, 0.0f, 1.0f);
            for (auto &shade : inst.shades) shade.a = static_cast<u8>(shade.a * alpha);
            inst.underlay.a = static_cast<u8>(inst.underlay.a * alpha);
        }
        dev->queue_rounded_op(inst);
    }

    void rounded_rectangle(const paint_rounded_rect &p) override
    {
        if (!can_draw_rounded() || !p.area.is_valid()) return mesh_painter::rounded_rectangle(p);
        if (p.tint.a == 0 || p.area.w <= 0.0f || p.area.h <= 0.0f) return;
        const corner_radii radii = detail::clamp_radii(p.area, p.radii);
        if (radii.tl == 0.0f && radii.tr == 0.0f && radii.br == 0.0f && radii.bl == 0.0f)
            return mesh_painter::rounded_rectangle(p);
        submit_rounded({p.area, radii, {p.tint}, {}, 0});
    }

    void rounded_gradient(const paint_rounded_gradient &p) override
    {
        if (!can_draw_rounded() || !p.area.is_valid() || !(p.radius > 0.5f))
            return draw_rounded_gradient(p, true);
        if (p.area.w <= 0.5f || p.area.h <= 0.5f) return;
        const f32 radius = min2(p.radius, min2(p.area.w, p.area.h) * 0.5f);
        submit_rounded({p.area,
                        corner_radii::all(radius),
                        {p.top_left, p.top_right, p.bottom_right, p.bottom_left},
                        {},
                        1});
    }
};

inline render_painter *device::create_painter(context &c)
{
    auto *p = new rhi_painter(c, *this);
#if defined(PUFFERUI_ENABLE_HARFBUZZ)
    if (slug_mod && slug_buf)
    {
        p->vectors = true;
        p->native_device = this;
        if (c.ts)
            for (auto &font : c.ts->fonts)
                if (font.harfbuzz)
                    for (auto &entry : font.harfbuzz->outlines) entry.second.uploaded = false;
        p->native_glyph = [](render_device *d, context *ctx, font_handle font, u32 index,
                             vec2 baseline, f32 scale, color tint)
        { return static_cast<device *>(d)->queue_glyph_op(ctx, font, index, baseline, scale, tint); };
    }
#endif
    return p;
}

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
        if (SDL_GetWindowFlags(sdl) & SDL_WINDOW_MINIMIZED) return;
        SDL_GetWindowSizeInPixels(sdl, &pw, &ph);
    }
#endif
    if (pw <= 0 || ph <= 0) return;
    dev->flush();
    dev->wait_on_host();
    if (pw != width || ph != height)
    {
        width = pw;
        height = ph;
        if (scene) dev->destroy_texture(reinterpret_cast<texture_handle>(scene));
        scene = dev->make_texture(width, height, true, nullptr);
        if (dev->active_surface == this) dev->current_target_ = scene;
    }
    if (swapchain) dev->configure_surface(this);
}

inline void surface::present()
{
    if (presented) return;
    presented = true;
    dev->flush();
    if (!swapchain || !configured || !scene || !scene->view) return;

    WGPUSurfaceTexture st = WGPU_SURFACE_TEXTURE_INIT;
    wgpuSurfaceGetCurrentTexture(swapchain, &st);
    if ((st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal &&
         st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) ||
        !st.texture)
    {
        if (st.texture) wgpuTextureRelease(st.texture);
        return;
    }

    WGPUTextureView view = wgpuTextureCreateView(st.texture, nullptr);
    if (!view)
    {
        wgpuTextureRelease(st.texture);
        return;
    }

    WGPUCommandEncoderDescriptor ced = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev->dev, &ced);
    if (enc)
    {
        WGPURenderPassColorAttachment att = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        att.view = view;
        att.loadOp = WGPULoadOp_Clear;
        att.storeOp = WGPUStoreOp_Store;
        att.clearValue = {0.0, 0.0, 0.0, 1.0};
        WGPURenderPassDescriptor rpd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rpd.colorAttachmentCount = 1;
        rpd.colorAttachments = &att;
        if (WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rpd))
        {
            if (WGPURenderPipeline pipe = dev->get_pipeline(format, pipe_kind::MESH_OPAQUE))
            {
                if (WGPUBindGroup bg =
                        dev->get_mesh_bg(dev->present_inv_buf, scene, false))
                {
                    wgpuRenderPassEncoderSetViewport(pass, 0.0f, 0.0f, static_cast<f32>(width),
                                                     static_cast<f32>(height), 0.0f, 1.0f);
                    wgpuRenderPassEncoderSetScissorRect(pass, 0, 0, static_cast<uint32_t>(width),
                                                        static_cast<uint32_t>(height));
                    wgpuRenderPassEncoderSetPipeline(pass, pipe);
                    wgpuRenderPassEncoderSetBindGroup(pass, 0, bg, 0, nullptr);
                    wgpuRenderPassEncoderSetVertexBuffer(pass, 0, dev->present_vb, 0,
                                                         WGPU_WHOLE_SIZE);
                    wgpuRenderPassEncoderSetIndexBuffer(
                        pass, dev->present_ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
                    wgpuRenderPassEncoderDrawIndexed(pass, 6, 1, 0, 0, 0);
                }
            }
            wgpuRenderPassEncoderEnd(pass);
            wgpuRenderPassEncoderRelease(pass);
        }
        WGPUCommandBufferDescriptor cbd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, &cbd);
        wgpuCommandEncoderRelease(enc);
        if (cmd)
        {
            wgpuQueueSubmit(dev->queue, 1, &cmd);
            wgpuCommandBufferRelease(cmd);
        }
    }

    wgpuTextureViewRelease(view);
    wgpuTextureRelease(st.texture);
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
    return dev->wait_on_host();
}
#endif
