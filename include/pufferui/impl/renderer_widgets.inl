// Renderer-owned rings, strokes and gradients.
// Included by pufferui.h inside namespace pui.
// Algorithms explicitly selected by mesh backends.
// Four-line slice banner for amalgamation.
namespace detail
{
inline void ring_hband(renderer_detail::mesh_painter &u, f32 x0, f32 x1, f32 y0, f32 y1, color ca,
                       color cb)
{
    vertex v[4] = {
        {x0, y0, 0.0f, 0.0f, ca},
        {x1, y0, 1.0f, 0.0f, ca},
        {x1, y1, 1.0f, 1.0f, cb},
        {x0, y1, 0.0f, 1.0f, cb},
    };
    i32 idx[6] = {0, 1, 2, 0, 2, 3};
    u.draw_triangles(nullptr, v, 4, idx, 6);
}
inline void ring_vband(renderer_detail::mesh_painter &u, f32 x0, f32 x1, f32 y0, f32 y1, color ca,
                       color cb)
{
    vertex v[4] = {
        {x0, y0, 0.0f, 0.0f, ca},
        {x1, y0, 1.0f, 0.0f, cb},
        {x1, y1, 1.0f, 1.0f, cb},
        {x0, y1, 0.0f, 1.0f, ca},
    };
    i32 idx[6] = {0, 1, 2, 0, 2, 3};
    u.draw_triangles(nullptr, v, 4, idx, 6);
}
} // namespace detail
void renderer_detail::mesh_painter::ring(const paint_ring &p)
{
    mesh_painter &u = *this;
    const rect r = p.area;
    const color c = p.tint;
    const corner_radii &radii_in = p.radii;
    const f32 thickness = p.thickness;

    if (c.a == 0 || thickness <= 0.0f) return;
    if (detail::outside_paint_feathered(u.ctx, r)) return; // all eight pieces would be culled
    const f32 t = min2(thickness, min2(r.w, r.h) * 0.5f);
    if (t <= 0.0f) return;
    const corner_radii q = detail::clamp_radii(r, radii_in);

    if (q.tl == 0.0f && q.tr == 0.0f && q.br == 0.0f && q.bl == 0.0f)
    {
        u.draw_rect({r.x, r.y, r.w, t}, c);
        u.draw_rect({r.x, r.bottom() - t, r.w, t}, c);
        u.draw_rect({r.x, r.y + t, t, r.h - 2.0f * t}, c);
        u.draw_rect({r.right() - t, r.y + t, t, r.h - 2.0f * t}, c);
        return;
    }

    // Coverage is centred on the geometric edges, exactly like the rounded fill
    // fan (full alpha half a pixel inside the edge, a one-pixel ramp that crosses
    // the edge at 50%). The outline is therefore exactly `t` pixels wide on the
    // straight bands and on the arcs, and its outer edge lines up with a fill of
    // the same rect. Under one pixel the ramps meet in a tent and the alpha is
    // scaled by `t`, so thin outlines keep their coverage instead of looking soft.
    const f32 lo = t > 1.0f ? 0.5f : t * 0.5f - 0.005f; // full coverage starts here
    const f32 hi = t > 1.0f ? t - 0.5f : t * 0.5f + 0.005f; // ... and ends here
    color body = c;
    if (t < 1.0f) body.a = static_cast<u8>(static_cast<f32>(c.a) * t + 0.5f);
    color fade = body;
    fade.a = 0;
    // The arcs only grow an inner feather when their inner radius exceeds 1px
    // (draw_sector's rule); the straight bands must agree with the widest arc.
    const f32 widest = max2(max2(q.tl, q.tr), max2(q.br, q.bl));
    const bool feather_in = widest > 0.0f && (widest - hi) > 1.0f;

    // extents of the four bands (they end where the arcs begin)
    const f32 top_x0 = r.x + q.tl, top_x1 = r.right() - q.tr;
    const f32 bot_x0 = r.x + q.bl, bot_x1 = r.right() - q.br;
    const f32 left_y0 = r.y + (q.tl > 0.0f ? q.tl : t),
              left_y1 = r.bottom() - (q.bl > 0.0f ? q.bl : t);
    const f32 right_y0 = r.y + (q.tr > 0.0f ? q.tr : t),
              right_y1 = r.bottom() - (q.br > 0.0f ? q.br : t);

    // top / bottom
    detail::ring_hband(u, top_x0, top_x1, r.y + lo - 1.0f, r.y + lo, fade, body);
    detail::ring_hband(u, top_x0, top_x1, r.y + lo, r.y + hi, body, body);
    if (feather_in) detail::ring_hband(u, top_x0, top_x1, r.y + hi, r.y + hi + 1.0f, body, fade);
    detail::ring_hband(u, bot_x0, bot_x1, r.bottom() - lo, r.bottom() - lo + 1.0f, body, fade);
    detail::ring_hband(u, bot_x0, bot_x1, r.bottom() - hi, r.bottom() - lo, body, body);
    if (feather_in)
        detail::ring_hband(u, bot_x0, bot_x1, r.bottom() - hi - 1.0f, r.bottom() - hi, fade, body);

    // left / right
    detail::ring_vband(u, r.x + lo - 1.0f, r.x + lo, left_y0, left_y1, fade, body);
    detail::ring_vband(u, r.x + lo, r.x + hi, left_y0, left_y1, body, body);
    if (feather_in) detail::ring_vband(u, r.x + hi, r.x + hi + 1.0f, left_y0, left_y1, body, fade);
    detail::ring_vband(u, r.right() - lo, r.right() - lo + 1.0f, right_y0, right_y1, body, fade);
    detail::ring_vband(u, r.right() - hi, r.right() - lo, right_y0, right_y1, body, body);
    if (feather_in)
        detail::ring_vband(u, r.right() - hi - 1.0f, r.right() - hi, right_y0, right_y1, fade, body);

    // Arcs: draw_sector's own 1px feathers sit outside [r_in, r_out], so hand it
    // the full-coverage radii (edge -/+ half a pixel) to get the same ramps.
    const auto arc = [&](vec2 centre, f32 rad, f32 a0, f32 a1)
    {
        if (rad <= 0.0f) return;
        const f32 r_out = max2(0.01f, rad - lo);
        const f32 r_in = max2(0.0f, min2(rad - hi, r_out - 0.01f));
        u.draw_sector(centre, r_in, r_out, a0, a1, body);
    };
    arc(vec2{r.x + q.tl, r.y + q.tl}, q.tl, PI, PI * 1.5f);
    arc(vec2{r.right() - q.tr, r.y + q.tr}, q.tr, PI * 1.5f, PI * 2.0f);
    arc(vec2{r.right() - q.br, r.bottom() - q.br}, q.br, 0.0f, PI * 0.5f);
    arc(vec2{r.x + q.bl, r.bottom() - q.bl}, q.bl, PI * 0.5f, PI);
}
void renderer_detail::mesh_painter::stroke(const paint_line &p)
{
    const vec2 a = p.from, b = p.to;
    const f32 thickness = p.thickness;
    const color c = p.tint;

    vec2 d{b.x - a.x, b.y - a.y};
    const f32 l = max2(std::sqrt(d.x * d.x + d.y * d.y), 0.001f);
    const vec2 n{-d.y / l * thickness * 0.5f, d.x / l * thickness * 0.5f};
    const vec2 pts[4] = {{a.x + n.x, a.y + n.y},
                         {b.x + n.x, b.y + n.y},
                         {b.x - n.x, b.y - n.y},
                         {a.x - n.x, a.y - n.y}};
    draw_polygon(std::span<const vec2>(pts, 4), c);
}
void renderer_detail::mesh_painter::gradient(const paint_gradient &p)
{
    const rect r = p.area;
    const color c0 = p.tl, c1 = p.tr, c2 = p.br, c3 = p.bl;

    vertex v[4] = {
        {r.x, r.y, 0, 0, c0},
        {r.right(), r.y, 0, 0, c1},
        {r.right(), r.bottom(), 0, 0, c2},
        {r.x, r.bottom(), 0, 0, c3},
    };
    const i32 idx[6] = {0, 1, 2, 0, 2, 3};
    draw_triangles(nullptr, v, 4, idx, 6);
}
