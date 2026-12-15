// pufferui/impl/slang_rhi.inl - optional SlangRHI renderer backend (see pufferui.h).
// Included by pufferui.h inside `namespace pui` when PUFFERUI_IMPLEMENTATION is
// defined; never include it directly. Supports D3D12, Vulkan, D3D11, Metal,
// WebGPU and CPU through SlangRHI while keeping the core header SDK-free.
#if defined(PUFFERUI_ENABLE_SLANG_RHI) && !defined(__EMSCRIPTEN__)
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
uniform float2 invSize;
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

static constexpr const char *SLANG_ROUNDED_SHADER = R"slang(
struct RoundedIn
{
    float4 bounds   : TEXCOORD0;
    float4 radii    : TEXCOORD1;
    float4 tl       : TEXCOORD2;
    float4 tr       : TEXCOORD3;
    float4 br       : TEXCOORD4;
    float4 bl       : TEXCOORD5;
    float4 underlay : TEXCOORD6;
    uint   gradient : TEXCOORD7;
};
struct RoundedOut
{
    float4 pos      : SV_Position;
    float2 localPos : TEXCOORD0;
    nointerpolation float2 size     : TEXCOORD1;
    nointerpolation float4 radii    : TEXCOORD2;
    nointerpolation float4 tl       : TEXCOORD3;
    nointerpolation float4 tr       : TEXCOORD4;
    nointerpolation float4 br       : TEXCOORD5;
    nointerpolation float4 bl       : TEXCOORD6;
    nointerpolation float4 underlay : TEXCOORD7;
    nointerpolation uint   gradient : TEXCOORD8;
};
uniform float2 invSize;

[shader("vertex")]
RoundedOut vs_rounded(RoundedIn v, uint vid : SV_VertexID)
{
    static const float2 kCorners[6] = {
        float2(0.0, 0.0), float2(1.0, 0.0), float2(1.0, 1.0),
        float2(0.0, 0.0), float2(1.0, 1.0), float2(0.0, 1.0)
    };
    float2 corner = kCorners[vid];
    float2 localPos = corner * (v.bounds.zw + 2.0) - 1.0;
    float2 position = v.bounds.xy + localPos;

    RoundedOut o;
    o.pos = float4(position.x * invSize.x - 1.0,
                   1.0 - position.y * invSize.y,
                   0.0, 1.0);
    o.localPos = localPos;
    o.size = v.bounds.zw;
    o.radii = v.radii;
    o.tl = v.tl;
    o.tr = v.tr;
    o.br = v.br;
    o.bl = v.bl;
    o.underlay = v.underlay;
    o.gradient = v.gradient;
    return o;
}

[shader("fragment")]
float4 fs_rounded(RoundedOut i) : SV_Target
{
    float2 halfSize = i.size * 0.5;
    float2 p = i.localPos - halfSize;
    float radius = p.y < 0.0
        ? (p.x < 0.0 ? i.radii.x : i.radii.y)
        : (p.x < 0.0 ? i.radii.w : i.radii.z);
    float2 q = abs(p) - halfSize + radius;
    float dist = (q.x > 0.0 && q.y > 0.0 ? length(q) : max(q.x, q.y)) - radius;
    float coverage = clamp(0.5 - dist / 1.25, 0.0, 1.0);
    if (coverage <= 0.0)
        return float4(0.0, 0.0, 0.0, 0.0);

    float4 front = i.tl;
    float under = 0.0;
    if (i.gradient != 0u)
    {
        float2 uv = clamp(i.localPos / max(i.size, float2(1e-5, 1e-5)), 0.0, 1.0);
        front = lerp(lerp(i.tl, i.tr, uv.x), lerp(i.bl, i.br, uv.x), uv.y);
        under = i.underlay.a * (1.0 - front.a);
    }
    return float4(front.rgb * front.a + i.underlay.rgb * under,
                  front.a + under) * coverage;
}
)slang";

#if defined(PUFFERUI_ENABLE_HARFBUZZ)
static constexpr const char *SLANG_SLUG_SHADER = R"slang(
struct SlugIn
{
    float4 bounds   : TEXCOORD0;
    float4 params   : TEXCOORD1;
    float4 tint     : TEXCOORD2;
    uint   location : TEXCOORD3;
};
struct SlugOut
{
    float4 pos      : SV_Position;
    nointerpolation float4 params   : TEXCOORD0;
    nointerpolation float4 tint     : TEXCOORD1;
    nointerpolation uint   location : TEXCOORD2;
};
uniform float2 invSize;
StructuredBuffer<uint2> slugAtlas;

static const float HB_GPU_INV_UNITS = 0.25;

int4 hb_gpu_fetch(int offset)
{
    uint2 v = slugAtlas[offset];
    int x0 = (int(v.x) << 16) >> 16;
    int x1 = int(v.x) >> 16;
    int y0 = (int(v.y) << 16) >> 16;
    int y1 = int(v.y) >> 16;
    return int4(x0, x1, y0, y1);
}

uint hb_gpu_calc_root_code(float y1, float y2, float y3)
{
    uint i1 = asuint(y1) >> 31u;
    uint i2 = asuint(y2) >> 30u;
    uint i3 = asuint(y3) >> 29u;
    uint shift = (i2 & 2u) | (i1 & ~2u);
    shift = (i3 & 4u) | (shift & ~4u);
    return (0x2E74u >> shift) & 0x0101u;
}

float2 hb_gpu_solve_horiz_poly(float2 a, float2 b, float2 p1)
{
    float ra = 1.0 / a.y;
    float rb = 0.5 / b.y;
    float d = sqrt(max(b.y * b.y - a.y * p1.y, 0.0));
    float t1 = (b.y - d) * ra;
    float t2 = (b.y + d) * ra;
    if (a.y == 0.0)
        t1 = t2 = p1.y * rb;
    return float2((a.x * t1 - b.x * 2.0) * t1 + p1.x,
                  (a.x * t2 - b.x * 2.0) * t2 + p1.x);
}

float2 hb_gpu_solve_vert_poly(float2 a, float2 b, float2 p1)
{
    float ra = 1.0 / a.x;
    float rb = 0.5 / b.x;
    float d = sqrt(max(b.x * b.x - a.x * p1.x, 0.0));
    float t1 = (b.x - d) * ra;
    float t2 = (b.x + d) * ra;
    if (a.x == 0.0)
        t1 = t2 = p1.x * rb;
    return float2((a.y * t1 - b.y * 2.0) * t1 + p1.y,
                  (a.y * t2 - b.y * 2.0) * t2 + p1.y);
}

float hb_gpu_calc_coverage(float xcov, float ycov, float xwgt, float ywgt)
{
    float coverage = max(abs(xcov * xwgt + ycov * ywgt) / max(xwgt + ywgt, 1.0 / 65536.0),
                         min(abs(xcov), abs(ycov)));
    return clamp(coverage, 0.0, 1.0);
}

struct GlyphInfo
{
    int glyphLoc;
    int bandBase;
    int2 bandIndex;
    int numHBands;
    int numVBands;
    float2 scale;
};

GlyphInfo hb_gpu_decode_glyph(float2 renderCoord, uint glyphLoc_)
{
    GlyphInfo gi;
    gi.glyphLoc = int(glyphLoc_);
    int4 header0 = hb_gpu_fetch(gi.glyphLoc);
    int4 header1 = hb_gpu_fetch(gi.glyphLoc + 1);
    float4 ext = float4(header0) * HB_GPU_INV_UNITS;
    gi.numHBands = header1.x;
    gi.numVBands = header1.y;
    gi.scale = float2(float(header1.z), float(header1.w));

    float2 extSize = ext.zw - ext.xy;
    float2 bandScale = float2(float(gi.numVBands), float(gi.numHBands)) /
                       max(extSize, float2(1.0 / 65536.0, 1.0 / 65536.0));
    float2 bandOffset = -ext.xy * bandScale;
    gi.bandIndex = clamp(int2(renderCoord * bandScale + bandOffset),
                         int2(0, 0),
                         int2(gi.numVBands - 1, gi.numHBands - 1));
    gi.bandBase = gi.glyphLoc + 2;
    return gi;
}

float hb_gpu_slug_single(float2 renderCoord, float2 pixelsPerEm, uint glyphLoc_)
{
    GlyphInfo gi = hb_gpu_decode_glyph(renderCoord, glyphLoc_);
    int glyphLoc = gi.glyphLoc;
    int bandBase = gi.bandBase;
    int numHBands = gi.numHBands;

    float xcov = 0.0;
    float xwgt = 0.0;
    int4 hbandData = hb_gpu_fetch(bandBase + gi.bandIndex.y);
    int hCurveCount = hbandData.x;
    float hSplit = float(hbandData.w) * HB_GPU_INV_UNITS;
    bool hLeftRay = (renderCoord.x < hSplit);
    int hDataOffset = (hLeftRay ? hbandData.z : hbandData.y) + 32768;

    for (int ci = 0; ci < hCurveCount; ++ci)
    {
        int curveOffset = hb_gpu_fetch(glyphLoc + hDataOffset + ci).x + 32768;
        int4 raw12 = hb_gpu_fetch(glyphLoc + curveOffset);
        int4 raw3 = hb_gpu_fetch(glyphLoc + curveOffset + 1);
        float4 q12 = float4(raw12) * HB_GPU_INV_UNITS;
        float2 q3 = float2(raw3.xy) * HB_GPU_INV_UNITS;
        float4 p12 = q12 - float4(renderCoord, renderCoord);
        float2 p3 = q3 - renderCoord;

        if (hLeftRay)
        {
            if (min(min(p12.x, p12.z), p3.x) * pixelsPerEm.x > 0.5) break;
        }
        else
        {
            if (max(max(p12.x, p12.z), p3.x) * pixelsPerEm.x < -0.5) break;
        }

        uint code = hb_gpu_calc_root_code(p12.y, p12.w, p3.y);
        if (code != 0u)
        {
            float2 a = q12.xy - q12.zw * 2.0 + q3;
            float2 b = q12.xy - q12.zw;
            float2 r = hb_gpu_solve_horiz_poly(a, b, p12.xy) * pixelsPerEm.x;
            float2 cov = hLeftRay ? clamp(float2(0.5, 0.5) - r, 0.0, 1.0)
                                  : clamp(r + float2(0.5, 0.5), 0.0, 1.0);
            if ((code & 1u) != 0u)
            {
                xcov += cov.x;
                xwgt = max(xwgt, clamp(1.0 - abs(r.x) * 2.0, 0.0, 1.0));
            }
            if (code > 1u)
            {
                xcov -= cov.y;
                xwgt = max(xwgt, clamp(1.0 - abs(r.y) * 2.0, 0.0, 1.0));
            }
        }
    }
    if (hLeftRay) xcov = -xcov;

    float ycov = 0.0;
    float ywgt = 0.0;
    int4 vbandData = hb_gpu_fetch(bandBase + numHBands + gi.bandIndex.x);
    int vCurveCount = vbandData.x;
    float vSplit = float(vbandData.w) * HB_GPU_INV_UNITS;
    bool vLeftRay = (renderCoord.y < vSplit);
    int vDataOffset = (vLeftRay ? vbandData.z : vbandData.y) + 32768;

    for (int ci = 0; ci < vCurveCount; ++ci)
    {
        int curveOffset = hb_gpu_fetch(glyphLoc + vDataOffset + ci).x + 32768;
        int4 raw12 = hb_gpu_fetch(glyphLoc + curveOffset);
        int4 raw3 = hb_gpu_fetch(glyphLoc + curveOffset + 1);
        float4 q12 = float4(raw12) * HB_GPU_INV_UNITS;
        float2 q3 = float2(raw3.xy) * HB_GPU_INV_UNITS;
        float4 p12 = q12 - float4(renderCoord, renderCoord);
        float2 p3 = q3 - renderCoord;

        if (vLeftRay)
        {
            if (min(min(p12.y, p12.w), p3.y) * pixelsPerEm.y > 0.5) break;
        }
        else
        {
            if (max(max(p12.y, p12.w), p3.y) * pixelsPerEm.y < -0.5) break;
        }

        uint code = hb_gpu_calc_root_code(p12.x, p12.z, p3.x);
        if (code != 0u)
        {
            float2 a = q12.xy - q12.zw * 2.0 + q3;
            float2 b = q12.xy - q12.zw;
            float2 r = hb_gpu_solve_vert_poly(a, b, p12.xy) * pixelsPerEm.y;
            float2 cov = vLeftRay ? clamp(float2(0.5, 0.5) - r, 0.0, 1.0)
                                  : clamp(r + float2(0.5, 0.5), 0.0, 1.0);
            if ((code & 1u) != 0u)
            {
                ycov -= cov.x;
                ywgt = max(ywgt, clamp(1.0 - abs(r.x) * 2.0, 0.0, 1.0));
            }
            if (code > 1u)
            {
                ycov += cov.y;
                ywgt = max(ywgt, clamp(1.0 - abs(r.y) * 2.0, 0.0, 1.0));
            }
        }
    }
    if (vLeftRay) ycov = -ycov;
    return hb_gpu_calc_coverage(xcov, ycov, xwgt, ywgt);
}

float hb_gpu_slug(float2 renderCoord, float2 pixelsPerEm, uint glyphLoc_)
{
    float c = hb_gpu_slug_single(renderCoord, pixelsPerEm, glyphLoc_);
    GlyphInfo gi = hb_gpu_decode_glyph(renderCoord, glyphLoc_);
    float ppem = min(gi.scale.x, gi.scale.y) * min(pixelsPerEm.x, pixelsPerEm.y);
    if (ppem < 16.0)
    {
        float2 d = (1.0 / pixelsPerEm) * (1.0 / 3.0);
        float msaa = 0.25 *
            (hb_gpu_slug_single(renderCoord + float2(-d.x, -d.y), pixelsPerEm, glyphLoc_) +
             hb_gpu_slug_single(renderCoord + float2( d.x, -d.y), pixelsPerEm, glyphLoc_) +
             hb_gpu_slug_single(renderCoord + float2(-d.x,  d.y), pixelsPerEm, glyphLoc_) +
             hb_gpu_slug_single(renderCoord + float2( d.x,  d.y), pixelsPerEm, glyphLoc_));
        c = lerp(c, msaa, smoothstep(16.0, 8.0, ppem));
    }
    return c;
}

[shader("vertex")]
SlugOut vs_slug(SlugIn v, uint vid : SV_VertexID)
{
    static const float2 kCorners[6] = {
        float2(0.0, 0.0), float2(1.0, 0.0), float2(1.0, 1.0),
        float2(0.0, 0.0), float2(1.0, 1.0), float2(0.0, 1.0)
    };
    float2 corner = kCorners[vid];
    float2 pos = float2(corner.x == 0.0 ? v.bounds.x : v.bounds.z,
                        corner.y == 0.0 ? v.bounds.y : v.bounds.w);
    SlugOut o;
    o.pos = float4(pos.x * invSize.x - 1.0,
                   1.0 - pos.y * invSize.y,
                   0.0, 1.0);
    o.params = v.params;
    o.tint = v.tint;
    o.location = v.location;
    return o;
}

[shader("fragment")]
float4 fs_slug(SlugOut i) : SV_Target
{
    float2 coord = (i.pos.xy - i.params.xy) / i.params.z;
    coord.y = -coord.y;
    float coverage = hb_gpu_slug(coord, float2(i.params.z, i.params.z), i.location);
    coverage = pow(clamp(coverage, 0.0, 1.0), 1.0 / max(0.1, i.params.w));
    return float4(i.tint.rgb, i.tint.a * coverage);
}
)slang";
#endif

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
    rhi::Format format = rhi::Format::Undefined;
    pipe_kind kind = pipe_kind::MESH_BLEND;
    Slang::ComPtr<rhi::IRenderPipeline> pipe;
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
    // UPLOAD_TEX / UPLOAD_SLUG fields
    i32 ux = 0, uy = 0, uw = 0, uh = 0;
    usize upload_offset = 0;
    usize upload_bytes = 0;
    usize slug_dst_offset = 0;
};

struct frame_ring_slot
{
    Slang::ComPtr<rhi::IBuffer> vertex_buf;
    Slang::ComPtr<rhi::IBuffer> index_buf;
    Slang::ComPtr<rhi::IBuffer> rounded_buf;
    Slang::ComPtr<rhi::IBuffer> glyph_buf;
    usize vertex_cap = 0, index_cap = 0, rounded_cap = 0, glyph_cap = 0;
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
    static constexpr usize FRAME_SLOTS = 3;
    static constexpr usize SLUG_BUFFER_BYTES = 4 * 1024 * 1024;
    u32 magic = MAGIC;

    Slang::ComPtr<rhi::IDevice> dev;
    Slang::ComPtr<rhi::ICommandQueue> queue;
    Slang::ComPtr<rhi::IInputLayout> input_layout;
    Slang::ComPtr<rhi::IShaderProgram> program;
    Slang::ComPtr<rhi::IInputLayout> rounded_layout;
    Slang::ComPtr<rhi::IShaderProgram> rounded_program;
#if defined(PUFFERUI_ENABLE_HARFBUZZ)
    Slang::ComPtr<rhi::IInputLayout> slug_layout;
    Slang::ComPtr<rhi::IShaderProgram> slug_program;
    Slang::ComPtr<rhi::IBuffer> slug_buf;
    usize slug_used = 0;
#endif
    Slang::ComPtr<rhi::ISampler> linear_sampler;
    Slang::ComPtr<rhi::ISampler> nearest_sampler;
    frame_ring_slot slots[FRAME_SLOTS]{};
    usize slot_idx = 0;
    Slang::ComPtr<rhi::IBuffer> present_vb;
    Slang::ComPtr<rhi::IBuffer> present_ib;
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

    bool compile_program(const char *mod_name, const char *file_name, const char *src,
                         const char *vs_name, const char *fs_name,
                         Slang::ComPtr<rhi::IShaderProgram> &out)
    {
        Slang::ComPtr<slang::IBlob> diag;
        slang::IModule *mod = dev->getSlangSession()->loadModuleFromSourceString(
            mod_name, file_name, src, diag.writeRef());
        if (!mod) return false;
        Slang::ComPtr<slang::IEntryPoint> vs, fs;
        if (SLANG_FAILED(mod->findEntryPointByName(vs_name, vs.writeRef())) ||
            SLANG_FAILED(mod->findEntryPointByName(fs_name, fs.writeRef())))
            return false;
        slang::IComponentType *entries[] = {vs.get(), fs.get()};
        rhi::ShaderProgramDesc prog_desc{};
        prog_desc.linkingStyle = rhi::LinkingStyle::SingleProgram;
        prog_desc.slangGlobalScope = mod;
        prog_desc.slangEntryPoints = entries;
        prog_desc.slangEntryPointCount = 2;
        return SLANG_SUCCEEDED(dev->createShaderProgram(prog_desc, out.writeRef(), diag.writeRef())) &&
               out;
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

        if (!compile_program("pui_mesh", "pui_mesh.slang", SLANG_MESH_SHADER, "vs_main", "fs_main",
                             program))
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

        // Analytic SDF rounded rect & 4-corner gradient pipeline (optional fallback to mesh if unsupported).
        if (compile_program("pui_rounded", "pui_rounded.slang", SLANG_ROUNDED_SHADER, "vs_rounded",
                            "fs_rounded", rounded_program))
        {
            rhi::VertexStreamDesc rstream{sizeof(rounded_instance),
                                          rhi::InputSlotClass::PerInstance, 1};
            rhi::InputElementDesc relems[] = {
                {"TEXCOORD", 0, rhi::Format::RGBA32Float, offsetof(rounded_instance, area), 0},
                {"TEXCOORD", 1, rhi::Format::RGBA32Float, offsetof(rounded_instance, radii), 0},
                {"TEXCOORD", 2, rhi::Format::RGBA8Unorm, offsetof(rounded_instance, shades), 0},
                {"TEXCOORD", 3, rhi::Format::RGBA8Unorm,
                 offsetof(rounded_instance, shades) + sizeof(color), 0},
                {"TEXCOORD", 4, rhi::Format::RGBA8Unorm,
                 offsetof(rounded_instance, shades) + 2 * sizeof(color), 0},
                {"TEXCOORD", 5, rhi::Format::RGBA8Unorm,
                 offsetof(rounded_instance, shades) + 3 * sizeof(color), 0},
                {"TEXCOORD", 6, rhi::Format::RGBA8Unorm, offsetof(rounded_instance, underlay), 0},
                {"TEXCOORD", 7, rhi::Format::R32Uint, offsetof(rounded_instance, gradient), 0},
            };
            rhi::InputLayoutDesc rlayout{};
            rlayout.inputElements = relems;
            rlayout.inputElementCount = static_cast<uint32_t>(std::size(relems));
            rlayout.vertexStreams = &rstream;
            rlayout.vertexStreamCount = 1;
            if (SLANG_FAILED(dev->createInputLayout(rlayout, rounded_layout.writeRef())))
                rounded_program.setNull();
        }

#if defined(PUFFERUI_ENABLE_HARFBUZZ)
        // HarfBuzz + Slug GPU vector text pipeline (optional fallback to stb atlas if unsupported).
        if (compile_program("pui_slug", "pui_slug.slang", SLANG_SLUG_SHADER, "vs_slug", "fs_slug",
                            slug_program))
        {
            rhi::VertexStreamDesc sstream{sizeof(glyph_instance), rhi::InputSlotClass::PerInstance,
                                          1};
            rhi::InputElementDesc selems[] = {
                {"TEXCOORD", 0, rhi::Format::RGBA32Float, offsetof(glyph_instance, x0), 0},
                {"TEXCOORD", 1, rhi::Format::RGBA32Float, offsetof(glyph_instance, bx), 0},
                {"TEXCOORD", 2, rhi::Format::RGBA32Float, offsetof(glyph_instance, r), 0},
                {"TEXCOORD", 3, rhi::Format::R32Uint, offsetof(glyph_instance, location), 0},
            };
            rhi::InputLayoutDesc slayout{};
            slayout.inputElements = selems;
            slayout.inputElementCount = static_cast<uint32_t>(std::size(selems));
            slayout.vertexStreams = &sstream;
            slayout.vertexStreamCount = 1;
            rhi::BufferDesc sbd{};
            sbd.size = SLUG_BUFFER_BYTES;
            sbd.elementSize = sizeof(u32) * 2;
            sbd.usage = rhi::BufferUsage::ShaderResource | rhi::BufferUsage::CopyDestination;
            sbd.label = "pui_slang_rhi_slug_atlas";
            if (SLANG_FAILED(dev->createInputLayout(slayout, slug_layout.writeRef())) ||
                SLANG_FAILED(dev->createBuffer(sbd, nullptr, slug_buf.writeRef())) || !slug_buf)
            {
                slug_program.setNull();
                slug_layout.setNull();
                slug_buf.setNull();
            }
        }
#endif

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
        for (auto &sl : slots)
        {
            sl.vertex_buf.setNull();
            sl.index_buf.setNull();
            sl.rounded_buf.setNull();
            sl.glyph_buf.setNull();
        }
        present_vb.setNull();
        present_ib.setNull();
        linear_sampler.setNull();
        nearest_sampler.setNull();
        input_layout.setNull();
        program.setNull();
        rounded_layout.setNull();
        rounded_program.setNull();
#if defined(PUFFERUI_ENABLE_HARFBUZZ)
        slug_buf.setNull();
        slug_layout.setNull();
        slug_program.setNull();
#endif
        queue.setNull();
        dev.setNull();
#if defined(PUFFERUI_ENABLE_SDL3)
        for (SDL_Cursor *c : cursors)
            if (c) SDL_DestroyCursor(c);
#endif
    }

    rhi::IRenderPipeline *get_pipeline(rhi::Format fmt, pipe_kind kind)
    {
        for (const auto &e : pipelines)
            if (e.format == fmt && e.kind == kind) return e.pipe.get();
        rhi::IShaderProgram *prog = program.get();
        rhi::IInputLayout *il = input_layout.get();
        if (kind == pipe_kind::ROUNDED)
        {
            prog = rounded_program.get();
            il = rounded_layout.get();
        }
#if defined(PUFFERUI_ENABLE_HARFBUZZ)
        else if (kind == pipe_kind::SLUG)
        {
            prog = slug_program.get();
            il = slug_layout.get();
        }
#endif
        if (!prog || !il) return nullptr;

        rhi::ColorTargetDesc ct{};
        ct.format = fmt;
        ct.enableBlend = (kind != pipe_kind::MESH_OPAQUE);
        if (ct.enableBlend)
        {
            ct.color.srcFactor =
                (kind == pipe_kind::ROUNDED) ? rhi::BlendFactor::One : rhi::BlendFactor::SrcAlpha;
            ct.color.dstFactor = rhi::BlendFactor::InvSrcAlpha;
            ct.color.op = rhi::BlendOp::Add;
            ct.alpha.srcFactor = rhi::BlendFactor::One;
            ct.alpha.dstFactor = rhi::BlendFactor::InvSrcAlpha;
            ct.alpha.op = rhi::BlendOp::Add;
        }
        rhi::RenderPipelineDesc pd{};
        pd.program = prog;
        pd.inputLayout = il;
        pd.targets = &ct;
        pd.targetCount = 1;
        pd.rasterizer.cullMode = rhi::CullMode::None;
        pd.rasterizer.scissorEnable = true;
        pd.depthStencil.depthTestEnable = false;
        pd.depthStencil.depthWriteEnable = false;
        pipeline_entry entry{fmt, kind, {}};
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

    void queue_rounded_op(const rounded_instance &inst)
    {
        texture *dst =
            current_target_ ? current_target_ : (active_surface ? active_surface->scene : nullptr);
        if (!dst || !rounded_program) return;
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
        if (!slug_program || !slug_buf) return false;
        texture *dst =
            current_target_ ? current_target_ : (active_surface ? active_surface->scene : nullptr);
        if (!dst) return false;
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

    bool ensure_slot_buf(Slang::ComPtr<rhi::IBuffer> &buf, usize &cap, usize needed,
                         usize elem_size, rhi::BufferUsage usage, const char *name,
                         usize min_elems)
    {
        if (needed <= cap) return true;
        if (queue && dev->getDeviceType() != rhi::DeviceType::WGPU) queue->waitOnHost();
        usize next = cap ? cap : min_elems;
        while (next < needed) next *= 2;
        rhi::BufferDesc bd{};
        bd.size = next * elem_size;
        bd.usage = usage | rhi::BufferUsage::CopyDestination;
        bd.label = name;
        buf.setNull();
        if (SLANG_FAILED(dev->createBuffer(bd, nullptr, buf.writeRef())) || !buf) return false;
        cap = next;
        return true;
    }

    bool ensure_slot_buffers(frame_ring_slot &sl)
    {
        if (!ensure_slot_buf(sl.vertex_buf, sl.vertex_cap, frame_verts.size(), sizeof(vertex),
                             rhi::BufferUsage::VertexBuffer, "pui_slang_rhi_vb", 4096))
            return false;
        if (!ensure_slot_buf(sl.index_buf, sl.index_cap, frame_indices.size(), sizeof(u32),
                             rhi::BufferUsage::IndexBuffer, "pui_slang_rhi_ib", 8192))
            return false;
        if (!ensure_slot_buf(sl.rounded_buf, sl.rounded_cap, frame_rounded.size(),
                             sizeof(rounded_instance), rhi::BufferUsage::VertexBuffer,
                             "pui_slang_rhi_rounded_vb", 512))
            return false;
        if (!ensure_slot_buf(sl.glyph_buf, sl.glyph_cap, frame_glyphs.size(),
                             sizeof(glyph_instance), rhi::BufferUsage::VertexBuffer,
                             "pui_slang_rhi_slug_vb", 1024))
            return false;
        return true;
    }

    void clear_frame_staging()
    {
        ops.clear();
        frame_verts.clear();
        frame_indices.clear();
        frame_rounded.clear();
        frame_glyphs.clear();
        frame_uploads.clear();
    }

    void flush()
    {
        if (ops.empty()) return;
        frame_ring_slot &sl = slots[slot_idx];
        slot_idx = (slot_idx + 1) % FRAME_SLOTS;
        if (!ensure_slot_buffers(sl))
        {
            clear_frame_staging();
            return;
        }
        Slang::ComPtr<rhi::ICommandEncoder> enc;
        if (SLANG_FAILED(queue->createCommandEncoder(enc.writeRef())) || !enc)
        {
            clear_frame_staging();
            return;
        }
        if (!frame_verts.empty())
            enc->uploadBufferData(sl.vertex_buf, 0, frame_verts.size() * sizeof(vertex),
                                  frame_verts.data());
        if (!frame_indices.empty())
            enc->uploadBufferData(sl.index_buf, 0, frame_indices.size() * sizeof(u32),
                                  frame_indices.data());
        if (!frame_rounded.empty())
            enc->uploadBufferData(sl.rounded_buf, 0,
                                  frame_rounded.size() * sizeof(rounded_instance),
                                  frame_rounded.data());
        if (!frame_glyphs.empty())
            enc->uploadBufferData(sl.glyph_buf, 0, frame_glyphs.size() * sizeof(glyph_instance),
                                  frame_glyphs.data());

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

        auto ensure_pass = [&](texture *dst) -> bool
        {
            if (pass_target != dst)
            {
                close_pass();
                rhi::RenderPassColorAttachment att{};
                att.view = dst->handle->getDefaultView();
                att.loadOp = rhi::LoadOp::Load;
                att.storeOp = rhi::StoreOp::Store;
                rhi::RenderPassDesc rpd{};
                rpd.colorAttachments = &att;
                rpd.colorAttachmentCount = 1;
                pass = enc->beginRenderPass(rpd);
                pass_target = dst;
            }
            return pass != nullptr;
        };

        auto compute_scissor = [](const draw_op &op, rhi::ScissorRect &out_sc) -> bool
        {
            if (op.has_clip)
            {
                const i32 x0 = std::clamp(static_cast<i32>(std::floor(op.clip.x)), 0, op.target->w);
                const i32 y0 = std::clamp(static_cast<i32>(std::floor(op.clip.y)), 0, op.target->h);
                const i32 x1 =
                    std::clamp(static_cast<i32>(std::ceil(op.clip.x + op.clip.w)), x0, op.target->w);
                const i32 y1 =
                    std::clamp(static_cast<i32>(std::ceil(op.clip.y + op.clip.h)), y0, op.target->h);
                if (x1 <= x0 || y1 <= y0) return false;
                out_sc = {static_cast<uint32_t>(x0), static_cast<uint32_t>(y0),
                          static_cast<uint32_t>(x1), static_cast<uint32_t>(y1)};
            }
            else
            {
                out_sc = rhi::ScissorRect::fromSize(static_cast<uint32_t>(op.target->w),
                                                    static_cast<uint32_t>(op.target->h));
            }
            return true;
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
#if defined(PUFFERUI_ENABLE_HARFBUZZ)
            else if (op.op == draw_op::kind::UPLOAD_SLUG)
            {
                close_pass();
                if (slug_buf && op.upload_bytes > 0)
                    enc->uploadBufferData(slug_buf, op.slug_dst_offset, op.upload_bytes,
                                          frame_uploads.data() + op.upload_offset);
            }
#endif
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
                if (!op.target || !op.sample || !ensure_pass(op.target)) continue;
                rhi::ScissorRect sc{};
                if (!compute_scissor(op, sc)) continue;
                rhi::IRenderPipeline *pipe =
                    get_pipeline(op.target->format,
                                 op.blend ? pipe_kind::MESH_BLEND : pipe_kind::MESH_OPAQUE);
                if (!pipe) continue;
                rhi::IShaderObject *root = pass->bindPipeline(pipe);
                rhi::ShaderCursor cursor(root);
                const float inv_size[2] = {2.0f / static_cast<float>(op.target->w),
                                           2.0f / static_cast<float>(op.target->h)};
                cursor["invSize"].setData(inv_size, sizeof(inv_size));
                cursor["tex"].setBinding(op.sample->handle);
                cursor["samp"].setBinding(op.linear ? linear_sampler.get() : nearest_sampler.get());

                rhi::RenderState rs{};
                rs.viewportCount = 1;
                rs.viewports[0] = rhi::Viewport::fromSize(static_cast<float>(op.target->w),
                                                          static_cast<float>(op.target->h));
                rs.scissorRectCount = 1;
                rs.scissorRects[0] = sc;
                rs.vertexBufferCount = 1;
                rs.vertexBuffers[0] = rhi::BufferOffsetPair(sl.vertex_buf, 0);
                rs.indexBuffer = rhi::BufferOffsetPair(sl.index_buf, 0);
                rs.indexFormat = rhi::IndexFormat::Uint32;
                pass->setRenderState(rs);

                rhi::DrawArguments args{};
                args.vertexCount = op.index_count;
                args.instanceCount = 1;
                args.startIndexLocation = op.index_base;
                args.startVertexLocation = op.vertex_base;
                pass->drawIndexed(args);
            }
            else if (op.op == draw_op::kind::DRAW_ROUNDED)
            {
                if (!op.target || !ensure_pass(op.target)) continue;
                rhi::ScissorRect sc{};
                if (!compute_scissor(op, sc)) continue;
                rhi::IRenderPipeline *pipe = get_pipeline(op.target->format, pipe_kind::ROUNDED);
                if (!pipe) continue;
                rhi::IShaderObject *root = pass->bindPipeline(pipe);
                rhi::ShaderCursor cursor(root);
                const float inv_size[2] = {2.0f / static_cast<float>(op.target->w),
                                           2.0f / static_cast<float>(op.target->h)};
                cursor["invSize"].setData(inv_size, sizeof(inv_size));

                rhi::RenderState rs{};
                rs.viewportCount = 1;
                rs.viewports[0] = rhi::Viewport::fromSize(static_cast<float>(op.target->w),
                                                          static_cast<float>(op.target->h));
                rs.scissorRectCount = 1;
                rs.scissorRects[0] = sc;
                rs.vertexBufferCount = 1;
                rs.vertexBuffers[0] = rhi::BufferOffsetPair(
                    sl.rounded_buf, static_cast<rhi::Offset>(op.vertex_base) *
                                        sizeof(rounded_instance));
                pass->setRenderState(rs);

                rhi::DrawArguments args{};
                args.vertexCount = 6;
                args.instanceCount = op.index_count;
                pass->draw(args);
            }
#if defined(PUFFERUI_ENABLE_HARFBUZZ)
            else if (op.op == draw_op::kind::DRAW_SLUG)
            {
                if (!op.target || !slug_buf || !ensure_pass(op.target)) continue;
                rhi::ScissorRect sc{};
                if (!compute_scissor(op, sc)) continue;
                rhi::IRenderPipeline *pipe = get_pipeline(op.target->format, pipe_kind::SLUG);
                if (!pipe) continue;
                rhi::IShaderObject *root = pass->bindPipeline(pipe);
                rhi::ShaderCursor cursor(root);
                const float inv_size[2] = {2.0f / static_cast<float>(op.target->w),
                                           2.0f / static_cast<float>(op.target->h)};
                cursor["invSize"].setData(inv_size, sizeof(inv_size));
                cursor["slugAtlas"].setBinding(slug_buf);

                rhi::RenderState rs{};
                rs.viewportCount = 1;
                rs.viewports[0] = rhi::Viewport::fromSize(static_cast<float>(op.target->w),
                                                          static_cast<float>(op.target->h));
                rs.scissorRectCount = 1;
                rs.scissorRects[0] = sc;
                rs.vertexBufferCount = 1;
                rs.vertexBuffers[0] = rhi::BufferOffsetPair(
                    sl.glyph_buf,
                    static_cast<rhi::Offset>(op.vertex_base) * sizeof(glyph_instance));
                pass->setRenderState(rs);

                rhi::DrawArguments args{};
                args.vertexCount = 6;
                args.instanceCount = op.index_count;
                pass->draw(args);
            }
#endif
        }
        close_pass();
        Slang::ComPtr<rhi::ICommandBuffer> cmd;
        if (SLANG_SUCCEEDED(enc->finish(cmd.writeRef())) && cmd) queue->submit(cmd);
        clear_frame_staging();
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

struct rhi_painter final : renderer_detail::mesh_painter
{
    device *dev = nullptr;

    rhi_painter(context &c, device &d) : mesh_painter(c), dev(&d) {}

    bool can_draw_rounded() const
    {
        return dev && dev->rounded_program && ctx->current_window && !ctx->overlay_depth;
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
    if (slug_program && slug_buf)
    {
        p->vectors = true;
        p->native_device = this;
        // Reset CPU outline residency when attaching to a fresh SlangRHI device.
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

    Slang::ComPtr<rhi::ICommandEncoder> enc;
    if (SLANG_FAILED(dev->queue->createCommandEncoder(enc.writeRef())) || !enc) return;

    rhi::RenderPassColorAttachment att{};
    att.view = back->getDefaultView();
    att.loadOp = rhi::LoadOp::Clear;
    att.storeOp = rhi::StoreOp::Store;
    att.clearValue[0] = 0.0f;
    att.clearValue[1] = 0.0f;
    att.clearValue[2] = 0.0f;
    att.clearValue[3] = 1.0f;
    rhi::RenderPassDesc rpd{};
    rpd.colorAttachments = &att;
    rpd.colorAttachmentCount = 1;
    if (rhi::IRenderPassEncoder *pass = enc->beginRenderPass(rpd))
    {
        if (rhi::IRenderPipeline *pipe = dev->get_pipeline(bdesc.format, pipe_kind::MESH_OPAQUE))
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
#elif !defined(PUFFERUI_ENABLE_SLANG_RHI)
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
