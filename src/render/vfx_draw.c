#include "draw_entities_internal.h"
#include "ink_prims.h"
#include "render_internal.h"
#include "vfx_internal.h"
#include "vfx_rules.h"

#include "core.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const float k_vfx_two_pi = 6.28318530718f;

Vector2 render_vfx_shake_offset(const RenderState *r, const UiView *ui)
{
    if (r == NULL || r->shake_t <= 0.0f || r->shake_mag <= 0.01f) {
        return (Vector2){0.0f, 0.0f};
    }
    const float scale = ui != NULL ? ((float)ui->shake_scale * 0.01f) : 1.0f;
    if (scale <= 0.001f) {
        return (Vector2){0.0f, 0.0f};
    }
    const float mag = r->shake_mag * scale;
    const float t = r->vfx_time - r->sub_tick * INK_FIXED_DT;
    return (Vector2){sinf(t * 95.0f) * mag, cosf(t * 113.0f) * mag};
}

static float punch_zoom_now(const RenderState *r, const UiView *ui)
{
    const float scale = ui != NULL ? (float)ui->shake_scale * 0.01f : 1.0f;
    VfxPunch punch = r->punch;
    punch.t = fmaxf(0.0f, punch.t - r->sub_tick * INK_FIXED_DT);
    return vfx_punch_zoom(&punch, scale, ui != NULL && ui->reduce_flash);
}

Camera2D render_vfx_camera(const RenderState *r, const UiView *ui, RenderViewport vp)
{
    const Vector2 shake = render_vfx_shake_offset(r, ui);
    const float zoom = punch_zoom_now(r, ui);
    return (Camera2D){
        .offset = {vp.x + (shake.x + r->punch.x * (1.0f - zoom)) * vp.scale,
                   vp.y + (shake.y + r->punch.y * (1.0f - zoom)) * vp.scale},
        .zoom = vp.scale * zoom,
    };
}

Vector2 render_vfx_on_screen(const RenderState *r, const UiView *ui, Vector2 world)
{
    const Camera2D cam = render_vfx_camera(r, ui, (RenderViewport){.scale = 1.0f});
    return (Vector2){cam.offset.x + world.x * cam.zoom, cam.offset.y + world.y * cam.zoom};
}

/* ink_arc_stroke resamples into a fixed 256-point budget and closes any overflow with one long
 * chord, so screen-sized arcs are drawn as pieces of at most ~900px that each fit the budget. */
static void draw_long_arc(RenderState *r, Vector2 c, float radius, float a0, float a1,
                          BrushProfile prof, InkTone tone)
{
    const float span = a1 - a0;
    const float length = fabsf(span) * radius;
    int pieces = (int)ceilf(length / 900.0f);
    pieces = pieces < 1 ? 1 : (pieces > 12 ? 12 : pieces);
    const float step = span / (float)pieces;
    const float overlap = 0.02f;
    for (int i = 0; i < pieces; ++i) {
        BrushProfile p = prof;
        p.entry = i == 0 ? prof.entry : 0.0f;
        p.exit = i == pieces - 1 ? prof.exit : 0.0f;
        p.seed = prof.seed + (uint32_t)i;
        const float s0 = a0 + step * (float)i - (i > 0 ? overlap : 0.0f);
        const float s1 = a0 + step * (float)(i + 1);
        ink_arc_stroke(r, c, radius, s0, s1, p, tone);
    }
}

static void draw_cyclone_stroke(RenderState *r, const VfxStroke *s, float u, float a)
{
    const bool heavy = s->style == BRUSH_STYLE_HEAVY;
    const bool ember = s->style == BRUSH_STYLE_EMBER;
    const bool quill = s->style == BRUSH_STYLE_QUILL;
    const float spin = s->spin < 0.0f ? -1.0f : 1.0f;
    const float arm_w = heavy ? 10.5f : (quill ? 4.0f : 6.5f);
    for (int arm = 0; arm < 2; ++arm) {
        Vector2 pts[14];
        const float base_a = (float)arm * 3.14159f + u * 5.2f;
        for (int k = 0; k < 14; ++k) {
            const float ku = (float)k / 13.0f;
            const float ang = spin * (base_a + ku * 4.4f);
            const float rad = s->radius * (0.18f + 0.82f * ku) * (0.75f + 0.25f * u);
            pts[k] = (Vector2){s->x + cosf(ang) * rad, s->y + sinf(ang) * rad};
        }
        ink_stroke(r, pts, 14,
                   (BrushProfile){.w_max = arm_w,
                                  .w_min_ratio = 0.25f,
                                  .entry = 0.18f,
                                  .exit = 0.35f,
                                  .dry = heavy ? 0.70f : 0.4f,
                                  .seed = s->seed + (uint32_t)arm},
                   (InkTone){.color = heavy ? PAL_SUMI_SCORCH : PAL_SUMI_DARK, .alpha = a},
                   ink_clampf(u * 3.5f, 0.15f, 1.0f));
    }
    if (heavy) {
        ink_arc_stroke(r, (Vector2){s->x, s->y}, s->radius * (0.9f + 0.25f * u), spin * (u * 2.0f),
                       spin * (u * 2.0f + 4.6f),
                       (BrushProfile){.w_max = 7.0f,
                                      .w_min_ratio = 0.2f,
                                      .entry = 0.2f,
                                      .exit = 0.4f,
                                      .dry = 0.8f,
                                      .seed = s->seed + 7u},
                       (InkTone){.color = PAL_SUMI_HEAVY, .alpha = a * 0.6f});
    } else if (ember) {
        ink_arc_stroke(r, (Vector2){s->x, s->y}, s->radius * (0.45f + 0.35f * u),
                       spin * (-u * 6.0f), spin * (-u * 6.0f + 5.2f),
                       (BrushProfile){.w_max = 5.0f,
                                      .w_min_ratio = 0.3f,
                                      .entry = 0.15f,
                                      .exit = 0.35f,
                                      .dry = 0.3f,
                                      .seed = s->seed + 11u},
                       (InkTone){.color = PAL_SHU, .alpha = a * 0.9f});
    } else if (quill) {
        uint64_t rng = (uint64_t)s->seed ^ UINT64_C(0x51554c4c41524353);
        for (int k = 0; k < 3; ++k) {
            const float ang = spin * (u * 7.0f + (float)k * 2.094f);
            const float r0 = s->radius * 0.55f;
            const float r1 = s->radius * (0.85f + 0.15f * ink_rng_f01(&rng));
            const Vector2 zig[3] = {
                {s->x + cosf(ang) * r0, s->y + sinf(ang) * r0},
                {s->x + cosf(ang + spin * 0.18f) * (r0 + r1) * 0.5f,
                 s->y + sinf(ang + spin * 0.18f) * (r0 + r1) * 0.5f},
                {s->x + cosf(ang - spin * 0.05f) * r1, s->y + sinf(ang - spin * 0.05f) * r1},
            };
            ink_stroke(r, zig, 3,
                       (BrushProfile){.w_max = 2.4f,
                                      .w_min_ratio = 0.4f,
                                      .entry = 0.05f,
                                      .exit = 0.2f,
                                      .dry = 0.0f,
                                      .seed = s->seed + 20u + (uint32_t)k},
                       (InkTone){.color = PAL_AO_HOT, .alpha = a}, 1.0f);
        }
    }
    if (spin < 0.0f) {
        const float ret_a0 = -u * 4.0f + 0.6f;
        const float ret_a1 = ret_a0 - 3.8f;
        ink_arc_stroke(r, (Vector2){s->x, s->y}, s->radius * 1.05f, ret_a0, ret_a1,
                       (BrushProfile){.w_max = 3.2f,
                                      .w_min_ratio = 0.25f,
                                      .entry = 0.18f,
                                      .exit = 0.32f,
                                      .dry = 0.25f,
                                      .seed = s->seed + 31u},
                       (InkTone){.color = PAL_AO, .alpha = a * 0.45f});
    }
    const float mark = 5.0f * (1.0f - 0.5f * u);
    ink_teardrop(r, (Vector2){s->x, s->y}, (Vector2){0.0f, -1.0f}, mark * 1.3f, mark,
                 pal_color_alpha(PAL_SHU, a));
}

static void draw_gale_stroke(RenderState *r, const VfxStroke *s, float u, float a)
{
    const bool heavy = s->style == BRUSH_STYLE_HEAVY;
    const bool ember = s->style == BRUSH_STYLE_EMBER;
    const bool quill = s->style == BRUSH_STYLE_QUILL;
    const Vector2 pts[3] = {
        {s->x, s->y},
        {s->x + s->dx * s->radius * 0.5f - s->dy * 12.0f,
         s->y + s->dy * s->radius * 0.5f + s->dx * 12.0f},
        {s->x + s->dx * s->radius, s->y + s->dy * s->radius},
    };
    const float reveal = ink_clampf(u * 4.0f, 0.2f, 1.0f);
    ink_stroke(r, pts, 3,
               (BrushProfile){.w_max = heavy ? 20.0f : (quill ? 8.0f : 14.0f),
                              .w_min_ratio = 0.18f,
                              .entry = 0.08f,
                              .exit = 0.55f,
                              .dry = heavy ? 0.80f : (quill ? 0.25f : 0.65f),
                              .seed = s->seed},
               (InkTone){.color = heavy ? PAL_SUMI_SCORCH : PAL_SUMI_DARK, .alpha = a}, reveal);
    if (ember) {
        ink_stroke(r, pts, 3,
                   (BrushProfile){.w_max = 6.0f,
                                  .w_min_ratio = 0.2f,
                                  .entry = 0.1f,
                                  .exit = 0.5f,
                                  .dry = 0.4f,
                                  .seed = s->seed + 3u},
                   (InkTone){.color = PAL_SHU, .alpha = a * 0.9f}, reveal);
    } else if (quill) {
        for (int side = -1; side <= 1; side += 2) {
            const float off = (float)side * 14.0f;
            const Vector2 rail[2] = {
                {s->x - s->dy * off, s->y + s->dx * off},
                {s->x + s->dx * s->radius * 0.8f - s->dy * off,
                 s->y + s->dy * s->radius * 0.8f + s->dx * off},
            };
            ink_stroke(r, rail, 2,
                       (BrushProfile){.w_max = 2.2f,
                                      .w_min_ratio = 0.4f,
                                      .entry = 0.1f,
                                      .exit = 0.5f,
                                      .dry = 0.0f,
                                      .seed = s->seed + 5u + (uint32_t)(side + 1)},
                       (InkTone){.color = PAL_AO_HOT, .alpha = a * 0.85f}, reveal);
        }
    }
}

void vfx_flick(RenderState *r, Vector2 a, Vector2 b, float bend, float w, InkTone tone, float dry,
               uint32_t seed, float reveal)
{
    const Vector2 pts[3] = {
        a,
        {(a.x + b.x) * 0.5f - (b.y - a.y) * bend, (a.y + b.y) * 0.5f + (b.x - a.x) * bend},
        b,
    };
    ink_stroke(r, pts, 3,
               (BrushProfile){.w_max = w,
                              .w_min_ratio = 0.16f,
                              .entry = 0.10f,
                              .exit = 0.45f,
                              .dry = dry,
                              .seed = seed},
               tone, reveal);
}

void vfx_lens(RenderState *r, Vector2 a, Vector2 b, float w, InkTone tone, uint32_t seed)
{
    const Vector2 pts[2] = {a, b};
    ink_stroke(r, pts, 2,
               (BrushProfile){
                   .w_max = w, .w_min_ratio = 0.05f, .entry = 0.45f, .exit = 0.45f, .seed = seed},
               tone, 1.0f);
}

float vfx_seed_f01(uint32_t seed, uint32_t k)
{
    uint32_t h = seed ^ (k * 2654435761u);
    h = (h ^ (h >> 15)) * 2246822519u;
    h = (h ^ (h >> 13)) * 3266489917u;
    return (float)((h ^ (h >> 16)) & 0xffffffu) / 16777215.0f;
}

void vfx_zigzag(RenderState *r, const Vector2 *pts, int n, float w, InkTone tone, uint32_t seed)
{
    enum { MAX_CORNERS = 12 };
    if (n < 2 || n > MAX_CORNERS) {
        return;
    }
    /* ink_stroke runs a smooth curve through its points, which turns a bolt into a snake. Repeating
     * each corner takes the curve's tangent away there. */
    Vector2 hard[MAX_CORNERS * 3];
    for (int i = 0; i < n; ++i) {
        hard[i * 3] = pts[i];
        hard[i * 3 + 1] = pts[i];
        hard[i * 3 + 2] = pts[i];
    }
    ink_stroke(r, hard, n * 3,
               (BrushProfile){
                   .w_max = w, .w_min_ratio = 0.22f, .entry = 0.10f, .exit = 0.30f, .seed = seed},
               tone, 1.0f);
}

int vfx_ray_count(const RenderState *r, int n)
{
    const int kept = (int)((float)n * vfx_crowd_dim(r->threat_count) + 0.5f);
    return kept < 3 ? 3 : kept;
}

void vfx_ray(RenderState *r, Vector2 a, Vector2 b, float w, InkTone tone, float dry, uint32_t seed)
{
    const Vector2 pts[2] = {a, b};
    ink_stroke(r, pts, 2,
               (BrushProfile){.w_max = w,
                              .w_min_ratio = 0.05f,
                              .entry = 0.0f,
                              .exit = 0.45f,
                              .dry = dry,
                              .seed = seed},
               tone, 1.0f);
}

void vfx_soft(RenderState *r, Vector2 c, float rx, float ry, PaletteId pal, float alpha)
{
    ink_radial_glow(r, c, rx, ry, pal_color_alpha(pal, alpha), pal_color_alpha(pal, 0.0f));
}

void vfx_splat(RenderState *r, Vector2 c, const VfxSplat *sp, PaletteId pal, float alpha)
{
    enum { SAMPLES = 84, MAX_SPIKES = 18 };
    const bool bright =
        pal == PAL_GOFUN || pal == PAL_KIN || pal == PAL_SHU_HOT || pal == PAL_AO_HOT;
    alpha *= (r->calm && bright) ? 0.35f : 1.0f;
    if (sp->rad <= 1.0f || alpha <= 0.004f || sp->grow <= 0.01f) {
        return;
    }
    const int n = sp->spikes < 3 ? 3 : (sp->spikes > MAX_SPIKES ? MAX_SPIKES : sp->spikes);
    const float base = atan2f(sp->dir.y, sp->dir.x);
    float at[MAX_SPIKES];
    float width[MAX_SPIKES];
    float reach[MAX_SPIKES];
    for (int k = 0; k < n; ++k) {
        const uint32_t kk = (uint32_t)k;
        const float f = ((float)k + 0.15f + 0.7f * vfx_seed_f01(sp->seed, kk)) / (float)n - 0.5f;
        /* Squeezing the angles towards dir packs the spikes on the far side of the blow. */
        const float squeezed = f * (1.0f - sp->bias) + 4.0f * f * f * f * sp->bias;
        at[k] = base + squeezed * k_vfx_two_pi;
        const float facing = 0.5f + 0.5f * cosf(at[k] - base);
        const float r01 = vfx_seed_f01(sp->seed, kk + 30u);
        width[k] = 0.10f + 0.13f * vfx_seed_f01(sp->seed, kk + 60u);
        reach[k] = (0.18f + 0.95f * r01 * r01) * (1.0f - sp->bias + sp->bias * (0.25f + facing));
    }
    const float wob = vfx_seed_f01(sp->seed, 97u) * k_vfx_two_pi;
    const float body = 0.46f * vfx_ease_out(sp->grow * 1.6f);
    Vector2 pts[SAMPLES];
    Vector2 bleed[SAMPLES];
    for (int i = 0; i < SAMPLES; ++i) {
        const float ang = k_vfx_two_pi * (float)i / (float)SAMPLES;
        float rad = body * (1.0f + 0.10f * sinf(3.0f * ang + wob) + 0.06f * sinf(5.0f * ang - wob));
        for (int k = 0; k < n; ++k) {
            float d = ang - at[k];
            d -= k_vfx_two_pi * floorf(d / k_vfx_two_pi + 0.5f);
            const float u = fabsf(d) / width[k];
            if (u < 1.0f) {
                /* Cubed so the flanks curve in and the tip stays a point. */
                rad = fmaxf(rad, body * 0.9f + reach[k] * sp->grow * (1.0f - u) * (1.0f - u) *
                                                   (1.0f - u * 0.5f));
            }
        }
        const float ca = cosf(ang);
        const float sa = sinf(ang);
        pts[i] = (Vector2){c.x + ca * rad * sp->rad, c.y + sa * rad * sp->rad};
        const float out = rad * sp->rad + 3.0f + 0.05f * sp->rad;
        bleed[i] = (Vector2){c.x + ca * out, c.y + sa * out};
    }
    ink_fill_poly(r, bleed, SAMPLES, pal_color_alpha(pal, alpha * 0.22f));
    ink_fill_poly(r, pts, SAMPLES, pal_color_alpha(pal, alpha));
}

/* How much of the brush touches the paper along the stroke: a loaded start, a light run, a push
 * before the close and a dry lift. */
static float brush_pressure(float t)
{
    const float load = 0.55f + 0.45f * vfx_ease_out(t / 0.12f);
    const float run =
        1.0f - 0.46f * vfx_pulse((t - 0.12f) / 0.62f, 0.55f) * (t > 0.12f ? 1.0f : 0.0f);
    const float lift = 1.0f - 0.72f * vfx_ease_in((t - 0.78f) / 0.22f);
    return load * run * lift;
}

void vfx_brush_loop(RenderState *r, const Vector2 *pts, int n, Vector2 centre, float w,
                    PaletteId pal, float alpha, float dry, uint32_t seed, float reveal)
{
    enum { BRISTLES = 5, CAP = 64 };
    if (n < 4 || n > CAP) {
        return;
    }
    for (int b = 0; b < BRISTLES; ++b) {
        const uint32_t bb = (uint32_t)b;
        const float lane = ((float)b - 2.0f) * 0.19f + (vfx_seed_f01(seed, bb) - 0.5f) * 0.07f;
        const int skip = (int)(vfx_seed_f01(seed, bb + 9u) * 2.4f);
        const float lost = dry * (0.05f + 0.34f * vfx_seed_f01(seed, bb + 17u));
        const int last = n - (int)(lost * (float)n);
        Vector2 lined[CAP];
        int m = 0;
        for (int i = skip; i < last; ++i) {
            const float t = (float)i / (float)(n - 1);
            const float dx = pts[i].x - centre.x;
            const float dy = pts[i].y - centre.y;
            const float d = fmaxf(1.0f, sqrtf(dx * dx + dy * dy));
            const float off = lane * w * brush_pressure(t);
            lined[m++] = (Vector2){pts[i].x + dx / d * off, pts[i].y + dy / d * off};
        }
        if (m < 3) {
            continue;
        }
        const float core = 1.0f - 0.35f * fabsf(lane) * 2.0f;
        ink_stroke(r, lined, m,
                   (BrushProfile){.w_max = w * 0.36f * core,
                                  .w_min_ratio = 0.14f,
                                  .entry = 0.05f,
                                  .exit = 0.32f,
                                  .dry = 0.35f + 0.6f * dry,
                                  .seed = seed + bb * 13u},
                   (InkTone){.color = pal, .alpha = alpha}, reveal);
    }
}

static Vector2 polar(Vector2 c, float ang, float rad)
{
    return (Vector2){c.x + cosf(ang) * rad, c.y + sinf(ang) * rad};
}

static void draw_splash(RenderState *r, const VfxStroke *s, float u)
{
    const bool aimed = s->dx != 0.0f || s->dy != 0.0f;
    const float base = aimed ? atan2f(s->dy, s->dx) : vfx_seed_f01(s->seed, 91u) * k_vfx_two_pi;
    const float fan = aimed ? 1.05f : k_vfx_two_pi * 0.86f;
    const float out = vfx_ease_out(u / 0.28f);
    const float a = (1.0f - u * u) * 0.92f;
    const Vector2 c = {s->x, s->y};
    for (int k = 0; k < s->count; ++k) {
        const uint32_t kk = (uint32_t)k;
        const float at = ((float)k + 0.5f) / (float)s->count - 0.5f;
        const float ang = base + at * fan + (vfx_seed_f01(s->seed, kk) - 0.5f) * 0.42f;
        const float luck = vfx_seed_f01(s->seed, kk + 20u);
        const float len = s->radius * (0.55f + 0.95f * luck * luck);
        const float from = 8.0f + len * 0.55f * vfx_ease_in_out(u);
        vfx_ray(r, polar(c, ang, from), polar(c, ang, 10.0f + len * out),
                (3.4f + 3.6f * luck) * s->width * (1.0f - 0.6f * u),
                (InkTone){.color = (PaletteId)s->pal, .alpha = a}, 0.35f, s->seed + kk);
    }
}

static void draw_slam(RenderState *r, const VfxStroke *s, float u)
{
    const Vector2 c = {s->x, s->y};
    const float ang = atan2f(s->dy, s->dx);
    const float out = vfx_ease_out(u / 0.22f);
    const float a = 1.0f - u * u;
    const bool wall = s->count == 1;
    const Vector2 t = {-s->dy, s->dx};
    /* The crest of the impact: spread flat along a wall, wrapped forward around a body. */
    const float hw = s->radius * (wall ? 0.95f : 0.62f) * out;
    const float bow = wall ? 10.0f : -16.0f;
    const Vector2 crest[3] = {
        {c.x + t.x * hw + s->dx * bow, c.y + t.y * hw + s->dy * bow},
        {c.x, c.y},
        {c.x - t.x * hw + s->dx * bow, c.y - t.y * hw + s->dy * bow},
    };
    ink_stroke(r, crest, 3,
               (BrushProfile){.w_max = 19.0f * (1.0f - 0.7f * u),
                              .w_min_ratio = 0.12f,
                              .entry = 0.40f,
                              .exit = 0.40f,
                              .dry = 0.35f,
                              .seed = s->seed},
               (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.92f * a}, 1.0f);
    ink_stroke(r, crest, 3,
               (BrushProfile){.w_max = 6.0f * (1.0f - u),
                              .w_min_ratio = 0.12f,
                              .entry = 0.45f,
                              .exit = 0.45f,
                              .seed = s->seed + 1u},
               (InkTone){.color = PAL_GOFUN, .alpha = 0.95f * (1.0f - u)}, 1.0f);
    for (int k = 0; k < 6; ++k) {
        const uint32_t kk = (uint32_t)k;
        const float side = ((float)k - 2.5f) / 2.5f;
        const float ra =
            ang + side * (wall ? 1.32f : 0.72f) + 0.2f * (vfx_seed_f01(s->seed, kk) - 0.5f);
        const float luck = vfx_seed_f01(s->seed, kk + 12u);
        const float len = s->radius * (0.55f + 0.85f * luck) * out;
        vfx_ray(r, polar(c, ra, 10.0f + len * 0.5f * u), polar(c, ra, 14.0f + len),
                (4.0f + 3.5f * luck) * (1.0f - 0.5f * u),
                (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.90f * a}, 0.4f, s->seed + 4u + kk);
    }
}

static void draw_deflect_tick(RenderState *r, const VfxStroke *s, float u)
{
    const Vector2 c = {s->x - s->dx * 14.0f, s->y - s->dy * 14.0f};
    const float ang = atan2f(s->dy, s->dx);
    const float rad = s->radius * (0.8f + 0.35f * vfx_ease_out(u));
    const float a = 1.0f - u;
    const float open = 1.0f - 0.35f * u;
    ink_arc_stroke(r, c, rad, ang - open, ang + open,
                   (BrushProfile){.w_max = 6.0f * (1.0f - 0.5f * u),
                                  .w_min_ratio = 0.10f,
                                  .entry = 0.40f,
                                  .exit = 0.40f,
                                  .seed = s->seed},
                   (InkTone){.color = PAL_KIN, .alpha = 0.92f * a});
    ink_arc_stroke(r, c, rad, ang - open * 0.7f, ang + open * 0.7f,
                   (BrushProfile){.w_max = 2.2f,
                                  .w_min_ratio = 0.30f,
                                  .entry = 0.40f,
                                  .exit = 0.40f,
                                  .seed = s->seed + 1u},
                   (InkTone){.color = PAL_GOFUN, .alpha = 0.95f * a});
}

/* The ink a blow leaves on the paper: it lands at once, then soaks in and pales. */
static void draw_stain(RenderState *r, const VfxStroke *s, float u)
{
    const bool aimed = s->dx != 0.0f || s->dy != 0.0f;
    const float soak = vfx_ease_in_out((u - 0.15f) / 0.85f);
    const Vector2 c = {s->x + s->dx * s->radius * 0.25f, s->y + s->dy * s->radius * 0.25f};
    vfx_soft(r, c, s->radius * (1.0f + 0.5f * u), s->radius * (0.8f + 0.4f * u), (PaletteId)s->pal,
             0.42f * (1.0f - u));
    vfx_splat(r, c,
              &(VfxSplat){.rad = s->radius * (1.30f + 0.10f * u),
                          .dir = {s->dx, s->dy},
                          .bias = aimed ? 0.72f : 0.0f,
                          .spikes = s->count > 0 ? s->count : 9,
                          .grow = vfx_ease_out(u / 0.13f),
                          .seed = s->seed},
              (PaletteId)s->pal, 0.86f * (1.0f - soak));
}

static void draw_landing(RenderState *r, const VfxStroke *s, float u)
{
    const float open = vfx_ease_out(u / 0.4f);
    for (int side = -1; side <= 1; side += 2) {
        const float at = s->radius * (0.35f + 0.75f * open) * (float)side;
        vfx_soft(r, (Vector2){s->x + at, s->y - 5.0f * u}, s->radius * (0.45f + 0.35f * open),
                 s->radius * (0.20f + 0.10f * open), (PaletteId)s->pal, 0.60f * (1.0f - u));
    }
}

static void draw_shrine_hit(RenderState *r, const VfxStroke *s, float u)
{
    const Vector2 c = {s->x, s->y};
    const float ang = atan2f(s->dy, s->dx);
    const float a = 1.0f - vfx_ease_in_out((u - 0.25f) / 0.75f);
    const float in = vfx_ease_out(u / 0.14f);
    const float span = 0.62f * in;
    ink_arc_stroke(r, c, s->radius + 10.0f * u, ang - span, ang + span,
                   (BrushProfile){.w_max = 15.0f * (1.0f - 0.55f * u),
                                  .w_min_ratio = 0.12f,
                                  .entry = 0.38f,
                                  .exit = 0.38f,
                                  .dry = 0.2f,
                                  .seed = s->seed},
                   (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.92f * a});
    ink_arc_stroke(r, c, s->radius + 10.0f * u, ang - span * 0.9f, ang + span * 0.9f,
                   (BrushProfile){.w_max = 7.0f * (1.0f - 0.4f * u),
                                  .w_min_ratio = 0.14f,
                                  .entry = 0.38f,
                                  .exit = 0.38f,
                                  .seed = s->seed + 1u},
                   (InkTone){.color = PAL_SHU, .alpha = 0.96f * a});
    /* Three strokes driven in from outside point back at the attacker. */
    for (int k = -1; k <= 1; ++k) {
        const float ra = ang + (float)k * 0.20f;
        const float far = s->radius + 92.0f - 20.0f * fabsf((float)k);
        const Vector2 from = polar(c, ra, far);
        const Vector2 to = polar(c, ra * 0.35f + ang * 0.65f, s->radius + 18.0f);
        vfx_flick(r, from, to, 0.0f, k == 0 ? 8.0f : 5.5f,
                  (InkTone){.color = k == 0 ? PAL_SHU : PAL_SUMI_DARK, .alpha = 0.90f * a}, 0.35f,
                  s->seed + 7u + (uint32_t)(k + 1), in);
    }
}

static void draw_muzzle(RenderState *r, const VfxStroke *s, float u)
{
    const Vector2 c = {s->x, s->y};
    const float ang = atan2f(s->dy, s->dx);
    const float a = (1.0f - u) * 0.85f;
    for (int side = -1; side <= 1; side += 2) {
        const float ra = ang + (float)side * 1.15f;
        vfx_flick(r, polar(c, ra, 4.0f), polar(c, ra, 4.0f + s->radius * vfx_ease_out(u / 0.4f)),
                  0.12f * (float)side, 4.6f * (1.0f - 0.4f * u),
                  (InkTone){.color = (PaletteId)s->pal, .alpha = a}, 0.4f,
                  s->seed + (uint32_t)(side + 1), 1.0f);
    }
}

/* Core of an elemental reaction: a two-colour blot that is gone in a blink, then uneven rays. */
static void draw_reaction_burst(RenderState *r, const VfxStroke *s, float u, PaletteId outer,
                                PaletteId inner, int rays, float w, float a)
{
    const Vector2 c = {s->x, s->y};
    const float flash = 1.0f - vfx_ease_in(u / 0.45f);
    const float out = vfx_ease_out(u / 0.30f);
    VfxSplat sp = {.rad = s->radius * 0.95f, .spikes = 13, .grow = out, .seed = s->seed};
    if (flash > 0.01f) {
        vfx_splat(r, c, &sp, outer, 0.80f * flash);
        sp.rad *= 0.55f;
        ++sp.seed;
        vfx_splat(r, c, &sp, inner, 0.92f * flash);
    }
    rays = vfx_ray_count(r, rays);
    for (int k = 0; k < rays; ++k) {
        const uint32_t kk = (uint32_t)k;
        const float luck = vfx_seed_f01(s->seed, kk + 15u);
        const float ang = k_vfx_two_pi * ((float)k + vfx_seed_f01(s->seed, kk)) / (float)rays;
        const float len = s->radius * (0.80f + 0.85f * luck * luck);
        vfx_ray(r, polar(c, ang, len * (0.35f + 0.55f * vfx_ease_in_out(u))),
                polar(c, ang, len * (0.45f + 0.75f * out)), w * (0.5f + 0.6f * luck),
                (InkTone){.color = k % 3 == 0 ? PAL_SUMI_DARK : (k % 3 == 1 ? outer : inner),
                          .alpha = a},
                0.3f, s->seed + 20u + kk);
    }
}

static void draw_stroke(RenderState *r, const VfxStroke *s)
{
    const float u = ink_clampf(s->age / s->life, 0.0f, 1.0f);
    const float a = (1.0f - u * u) * 0.88f;
    switch ((VfxStrokeKind)s->kind) {
    case VFX_STROKE_CYCLONE: {
        draw_cyclone_stroke(r, s, u, a);
        break;
    }
    case VFX_STROKE_GALE: {
        draw_gale_stroke(r, s, u, a);
        break;
    }
    case VFX_STROKE_PURIFY_RING: {
        /* Purification shockwave: a pale enso sweeping out from the clear point */
        const float rad = s->radius * (0.08f + 0.92f * sqrtf(u));
        const float gap_a = (float)(s->seed % 360u) * 0.01745f;
        draw_long_arc(r, (Vector2){s->x, s->y}, rad, gap_a, gap_a + 5.9f,
                      (BrushProfile){.w_max = 22.0f * (1.0f - 0.6f * u),
                                     .w_min_ratio = 0.25f,
                                     .entry = 0.12f,
                                     .exit = 0.30f,
                                     .dry = 0.55f,
                                     .seed = s->seed},
                      (InkTone){.color = PAL_GOFUN, .alpha = a * 0.85f});
        draw_long_arc(r, (Vector2){s->x, s->y}, rad * 0.94f, gap_a + 0.2f, gap_a + 5.6f,
                      (BrushProfile){.w_max = 4.0f,
                                     .w_min_ratio = 0.3f,
                                     .entry = 0.12f,
                                     .exit = 0.30f,
                                     .dry = 0.2f,
                                     .seed = s->seed + 9u},
                      (InkTone){.color = PAL_KIN, .alpha = a * 0.75f});
        break;
    }
    case VFX_STROKE_RIPPLE: {
        const float rad = s->radius * (0.5f + 0.9f * u);
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad, 0.0f, k_vfx_two_pi * 0.92f,
                       (BrushProfile){.w_max = 3.2f,
                                      .w_min_ratio = 0.3f,
                                      .entry = 0.15f,
                                      .exit = 0.35f,
                                      .dry = 0.6f,
                                      .seed = s->seed},
                       (InkTone){.color = PAL_SUMI_HEAVY, .alpha = a * 0.55f});
        break;
    }
    case VFX_STROKE_WARD: {
        const float rad = s->radius * (0.85f + 0.35f * u);
        const float mid = atan2f(s->dy, s->dx);
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad, mid - 1.1f, mid + 1.1f,
                       (BrushProfile){.w_max = 6.0f,
                                      .w_min_ratio = 0.3f,
                                      .entry = 0.15f,
                                      .exit = 0.15f,
                                      .dry = 0.1f,
                                      .seed = s->seed},
                       (InkTone){.color = PAL_KIN, .alpha = a});
        break;
    }
    case VFX_STROKE_ACT_WIPE: {
        const float wx = u * (float)INK_SCREEN_W;
        const Vector2 pts[3] = {{wx - 180.0f, 60.0f}, {wx, 360.0f}, {wx - 120.0f, 660.0f}};
        ink_stroke(r, pts, 3,
                   (BrushProfile){.w_max = 42.0f,
                                  .w_min_ratio = 0.30f,
                                  .entry = 0.15f,
                                  .exit = 0.35f,
                                  .dry = 0.6f,
                                  .seed = s->seed},
                   (InkTone){.color = PAL_GOFUN, .alpha = a * 0.72f}, 1.0f);
        break;
    }
    case VFX_STROKE_ORB_TRAIL: {
        const Vector2 pts[2] = {{s->x, s->y}, {s->dx, s->dy}};
        ink_stroke(r, pts, 2,
                   (BrushProfile){.w_max = 3.2f,
                                  .w_min_ratio = 0.25f,
                                  .entry = 0.1f,
                                  .exit = 0.55f,
                                  .dry = 0.2f,
                                  .seed = s->seed},
                   (InkTone){.color = PAL_KIN, .alpha = a}, 1.0f);
        break;
    }
    case VFX_STROKE_BOSS_BURST: {
        ink_wash(r, (Vector2){s->x, s->y}, s->radius * (0.4f + u), s->radius * (0.35f + u),
                 u * 1.4f, (InkTone){.color = PAL_SUMI_HEAVY, .alpha = a * 0.45f}, 2, s->seed);
        break;
    }
    case VFX_STROKE_THUNDERBURST: {
        /* Thunderburst: Zen enso with 1 gap + 8 outward thick radial flicks */
        const float rad = s->radius * (0.45f + 0.65f * u);
        const float gap_a = (float)(s->seed % 360u) * 0.01745f;
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad, gap_a, gap_a + 5.45f,
                       (BrushProfile){.w_max = 11.5f,
                                      .w_min_ratio = 0.20f,
                                      .entry = 0.14f,
                                      .exit = 0.32f,
                                      .dry = 0.80f,
                                      .seed = s->seed},
                       (InkTone){.color = PAL_SUMI_SCORCH, .alpha = a});
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad * 0.88f, gap_a + 0.15f, gap_a + 5.20f,
                       (BrushProfile){.w_max = 4.5f,
                                      .w_min_ratio = 0.25f,
                                      .entry = 0.15f,
                                      .exit = 0.35f,
                                      .dry = 0.25f,
                                      .seed = s->seed + 3u},
                       (InkTone){.color = PAL_AO_HOT, .alpha = a * 0.85f});
        draw_reaction_burst(r, s, u, PAL_SHU, PAL_AO_HOT, 10, 7.5f, a);
        break;
    }
    case VFX_STROKE_CATACLYSM: {
        /* Cataclysm: gold-rimmed grand enso + inward-then-outward flicks + gold sunago */
        const float rad = s->radius * (u < 0.25f ? (1.15f - u * 1.4f) : (0.55f + u * 0.75f));
        const float gap_a = (float)(s->seed % 360u) * 0.01745f;
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad, gap_a, gap_a + 5.60f,
                       (BrushProfile){.w_max = 16.0f,
                                      .w_min_ratio = 0.20f,
                                      .entry = 0.14f,
                                      .exit = 0.30f,
                                      .dry = 0.35f,
                                      .seed = s->seed},
                       (InkTone){.color = PAL_SUMI_SCORCH, .alpha = a});
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad + 6.0f, gap_a + 0.08f, gap_a + 5.52f,
                       (BrushProfile){.w_max = 6.2f,
                                      .w_min_ratio = 0.25f,
                                      .entry = 0.12f,
                                      .exit = 0.30f,
                                      .dry = 0.20f,
                                      .seed = s->seed + 5u},
                       (InkTone){.color = PAL_KIN, .alpha = a * 0.96f});
        draw_reaction_burst(r, s, u, PAL_KIN, PAL_GOFUN, 13, 8.0f, a);
        break;
    }
    case VFX_STROKE_BOUNCE: {
        /* Mini broken enso for bounce-orb ricochet */
        const float rad = s->radius * (0.65f + 0.55f * u);
        const float gap_a = (float)(s->seed % 360u) * 0.01745f;
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad, gap_a, gap_a + 5.1f,
                       (BrushProfile){.w_max = 3.6f,
                                      .w_min_ratio = 0.25f,
                                      .entry = 0.15f,
                                      .exit = 0.35f,
                                      .dry = 0.30f,
                                      .seed = s->seed},
                       (InkTone){.color = PAL_AO_HOT, .alpha = a});
        break;
    }
    case VFX_STROKE_NUE_TRAIL: {
        /* Nue dash dragon-vein + azure lightning trail */
        const Vector2 pts[2] = {{s->x, s->y}, {s->dx, s->dy}};
        ink_stroke(r, pts, 2,
                   (BrushProfile){.w_max = 10.0f,
                                  .w_min_ratio = 0.20f,
                                  .entry = 0.12f,
                                  .exit = 0.45f,
                                  .dry = 0.55f,
                                  .seed = s->seed},
                   (InkTone){.color = PAL_SUMI_CLEAR, .alpha = a * 0.72f}, 1.0f);
        ink_stroke(r, pts, 2,
                   (BrushProfile){.w_max = 3.2f,
                                  .w_min_ratio = 0.30f,
                                  .entry = 0.10f,
                                  .exit = 0.40f,
                                  .dry = 0.20f,
                                  .seed = s->seed + 2u},
                   (InkTone){.color = PAL_AO, .alpha = a * 0.85f}, 1.0f);
        break;
    }
    case VFX_STROKE_ORB_BREAK: {
        /* Ryu Dragon Orb shatter: elemental ink splatter + broken enso */
        const int part = (int)lroundf(s->dx);
        const PaletteId pal = (part == 0) ? PAL_SHU : ((part == 1) ? PAL_AO : PAL_GOFUN);
        const PaletteId rim =
            (part == 0) ? PAL_SHU_HOT : ((part == 1) ? PAL_AO_HOT : PAL_SUMI_DARK);
        const float rad = s->radius * (0.45f + 0.85f * u);
        const float gap_a = (float)(s->seed % 360u) * 0.01745f;
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad, gap_a, gap_a + 4.95f,
                       (BrushProfile){.w_max = 8.5f,
                                      .w_min_ratio = 0.20f,
                                      .entry = 0.14f,
                                      .exit = 0.38f,
                                      .dry = 0.48f,
                                      .seed = s->seed},
                       (InkTone){.color = pal, .alpha = a});
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad * 0.84f, gap_a + 0.25f, gap_a + 4.60f,
                       (BrushProfile){.w_max = 3.4f,
                                      .w_min_ratio = 0.25f,
                                      .entry = 0.12f,
                                      .exit = 0.35f,
                                      .dry = 0.30f,
                                      .seed = s->seed + 7u},
                       (InkTone){.color = rim, .alpha = a * 0.90f});
        uint64_t srng = (uint64_t)s->seed ^ UINT64_C(0x504152544252454b);
        if (srng == 0u) {
            srng = 1u;
        }
        const float sp_ang = gap_a + 2.2f;
        ink_splatter(r, (Vector2){s->x, s->y}, (Vector2){cosf(sp_ang), sinf(sp_ang)},
                     0.85f * (1.0f - 0.35f * u), (InkTone){.color = pal, .alpha = a * 0.82f},
                     &srng);
        break;
    }
    case VFX_STROKE_COUNTER: {
        /* Vortex Clash ("Gale Counter"): gold x vermilion grand enso + purifying rays */
        const float rad = s->radius * (0.45f + 0.75f * u);
        const float gap_a = (float)(s->seed % 360u) * 0.01745f + u * 1.4f;
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad, gap_a, gap_a + 5.45f,
                       (BrushProfile){.w_max = 12.0f,
                                      .w_min_ratio = 0.22f,
                                      .entry = 0.14f,
                                      .exit = 0.30f,
                                      .dry = 0.25f,
                                      .seed = s->seed},
                       (InkTone){.color = PAL_KIN, .alpha = a});
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad + 7.0f, gap_a + 0.15f, gap_a + 5.30f,
                       (BrushProfile){.w_max = 5.4f,
                                      .w_min_ratio = 0.28f,
                                      .entry = 0.10f,
                                      .exit = 0.28f,
                                      .dry = 0.15f,
                                      .seed = s->seed + 7u},
                       (InkTone){.color = PAL_SHU, .alpha = a * 0.92f});
        draw_reaction_burst(r, s, u, PAL_KIN, PAL_SHU_HOT, 10, 6.5f, a);
        break;
    }
    case VFX_STROKE_BREAK_RING: {
        /* Boss Break shockwave (dx < 0.5 -> gold) or Thunder-Pin ring (dx >= 0.5 -> azure) */
        const bool is_pin = s->dx >= 0.5f;
        const float rad = s->radius * (0.40f + 0.85f * u);
        const float gap_a = (float)(s->seed % 360u) * 0.01745f;
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad, gap_a, gap_a + 5.65f,
                       (BrushProfile){.w_max = is_pin ? 6.0f : 9.0f,
                                      .w_min_ratio = 0.25f,
                                      .entry = 0.12f,
                                      .exit = 0.28f,
                                      .dry = 0.20f,
                                      .seed = s->seed},
                       (InkTone){.color = is_pin ? PAL_AO : PAL_KIN, .alpha = a});
        ink_arc_stroke(r, (Vector2){s->x, s->y}, rad * 0.86f, gap_a + 0.35f, gap_a + 5.30f,
                       (BrushProfile){.w_max = 3.2f,
                                      .w_min_ratio = 0.30f,
                                      .entry = 0.10f,
                                      .exit = 0.25f,
                                      .dry = 0.15f,
                                      .seed = s->seed + 3u},
                       (InkTone){.color = is_pin ? PAL_AO_HOT : PAL_KIN_HOT, .alpha = a * 0.90f});
        break;
    }
    case VFX_STROKE_SPLASH:
        draw_splash(r, s, u);
        break;
    case VFX_STROKE_SLAM:
        draw_slam(r, s, u);
        break;
    case VFX_STROKE_DEFLECT:
        draw_deflect_tick(r, s, u);
        break;
    case VFX_STROKE_STAIN:
        draw_stain(r, s, u);
        break;
    case VFX_STROKE_LANDING:
        draw_landing(r, s, u);
        break;
    case VFX_STROKE_SHRINE_HIT:
        draw_shrine_hit(r, s, u);
        break;
    case VFX_STROKE_MUZZLE:
        draw_muzzle(r, s, u);
        break;
    case VFX_STROKE_COUNT:
    default:
        break;
    }
}

static bool stroke_is_ground(int32_t kind)
{
    switch ((VfxStrokeKind)kind) {
    case VFX_STROKE_CYCLONE:
    case VFX_STROKE_GALE:
    case VFX_STROKE_BOSS_BURST:
    case VFX_STROKE_THUNDERBURST:
    case VFX_STROKE_CATACLYSM:
    case VFX_STROKE_RIPPLE:
    case VFX_STROKE_STAIN:
    case VFX_STROKE_LANDING:
        return true;
    default:
        return false;
    }
}

static void draw_strokes(RenderState *r, bool ground)
{
    const float back = r->sub_tick * r->fx_step;
    for (int i = 0; i < RENDER_MAX_STROKES; ++i) {
        if (r->strokes[i].active && r->strokes[i].life > 0.0f &&
            stroke_is_ground(r->strokes[i].kind) == ground) {
            VfxStroke s = r->strokes[i];
            s.age = fmaxf(0.0f, s.age - back);
            draw_stroke(r, &s);
        }
    }
}

static void draw_scenes(RenderState *r, const GameState *g, bool ground)
{
    for (int i = 0; i < RENDER_MAX_SCENES; ++i) {
        if (r->scenes[i].active && r->scenes[i].life > 0.0f) {
            VfxScene s = r->scenes[i];
            s.age = fmaxf(0.0f, s.age - r->sub_tick * r->fx_step);
            vfx_scene_draw(r, g, &s, ground);
        }
    }
}

static void draw_fleck(RenderState *r, const VfxSpark *p, float a)
{
    const float roll = (float)(p->seed % 628u) * 0.01f + p->age * (7.0f + (float)(p->seed % 5u));
    const float flat = 0.30f + 0.70f * fabsf(cosf(roll * 1.7f));
    const float c = cosf(roll);
    const float s = sinf(roll);
    static const float k_leaf[4][2] = {{-1.0f, -0.5f}, {0.7f, -0.8f}, {1.1f, 0.6f}, {-0.6f, 0.9f}};
    Vector2 pts[4];
    for (int k = 0; k < 4; ++k) {
        const float lx = k_leaf[k][0] * p->size;
        const float ly = k_leaf[k][1] * p->size * flat;
        pts[k] = (Vector2){p->x + lx * c - ly * s, p->y + lx * s + ly * c};
    }
    ink_fill_poly(r, pts, 4, pal_color_alpha((PaletteId)p->color_id, a));
}

static void draw_sparks(RenderState *r, bool washes, float dim)
{
    const float back = r->sub_tick * r->fx_step;
    for (int i = 0; i < RENDER_MAX_SPARKS; ++i) {
        const VfxSpark *live = &r->sparks[i];
        if (!live->active || live->life <= 0.0f || live->is_wash != washes) {
            continue;
        }
        VfxSpark shown = *live;
        shown.x -= shown.vx * back;
        shown.y -= shown.vy * back;
        const VfxSpark *p = &shown;
        const float u = ink_clampf(p->age / p->life, 0.0f, 1.0f);
        const float a = (1.0f - u) * 0.88f * dim;
        const PaletteId pal = (PaletteId)p->color_id;
        if (washes) {
            const float rad = p->size * (1.0f + 0.12f * u);
            ink_wash(r, (Vector2){p->x, p->y}, rad, rad * 0.85f, u,
                     (InkTone){.color = pal, .alpha = a * 0.55f}, 1, p->seed);
        } else if (p->look == (int32_t)VFX_SPARK_FLECK) {
            draw_fleck(r, p, ink_clampf((1.0f - u) * 1.8f, 0.0f, 1.0f) * dim);
        } else if (p->look == (int32_t)VFX_SPARK_EMBER) {
            const float sway = sinf(p->age * 9.0f + (float)(p->seed % 7u)) * 4.0f;
            ink_teardrop(r, (Vector2){p->x + sway, p->y}, (Vector2){sway * 0.06f, -1.0f},
                         p->size * (1.4f - 0.7f * u), p->size * 0.8f * (1.0f - 0.5f * u),
                         pal_color_alpha(pal, a));
        } else {
            const Vector2 dir =
                (p->vx != 0.0f || p->vy != 0.0f) ? (Vector2){p->vx, p->vy} : (Vector2){1.0f, 0.0f};
            /* Fast drops stretch into streaks, slow ones bead up. */
            const float sp = ink_clampf(hypotf(p->vx, p->vy) / 260.0f, 0.0f, 1.0f);
            ink_teardrop(r, (Vector2){p->x, p->y}, dir, p->size * (0.85f + 1.25f * sp),
                         p->size * (0.62f - 0.18f * sp) * (1.0f - 0.35f * u),
                         pal_color_alpha(pal, a));
        }
    }
}

static void draw_pulls(RenderState *r)
{
    for (int i = 0; i < RENDER_MAX_PULLS; ++i) {
        const VfxPull *p = &r->pulls[i];
        if (!p->active) {
            continue;
        }
        const float u = ink_clampf(p->age / p->life, 0.0f, 1.0f);
        const float sp = hypotf(p->vx, p->vy);
        const Vector2 d = sp > 1.0f ? (Vector2){p->vx / sp, p->vy / sp} : (Vector2){0.0f, -1.0f};
        const float tail = ink_clampf(sp * 0.055f, 8.0f, 64.0f);
        const Vector2 head = {p->x, p->y};
        const Vector2 back = {p->x - d.x * tail, p->y - d.y * tail};
        vfx_flick(r, head, back, 0.06f, 7.0f - 2.5f * u,
                  (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.92f}, 0.3f, p->seed, 1.0f);
        vfx_flick(r, head, (Vector2){p->x - d.x * tail * 0.6f, p->y - d.y * tail * 0.6f}, 0.06f,
                  2.2f, (InkTone){.color = PAL_KIN_HOT, .alpha = 0.95f}, 0.0f, p->seed + 1u, 1.0f);
        ink_teardrop(r, head, d, 9.0f - 3.0f * u, 6.5f - 2.0f * u,
                     pal_color_alpha(PAL_SUMI_SCORCH, 0.95f));
        ink_teardrop(r, head, d, 4.0f, 2.8f, pal_color_alpha(PAL_KIN_HOT, 0.95f));
    }
}

/* Ink drawn towards the tip while 墨昇華 lasts, and a gulp each time an orb arrives. */
static void draw_brush_aura(RenderState *r, const GameState *g)
{
    const Vector2 c = {g->player.cursor_x, g->player.cursor_y};
    const float surge = ink_clampf(g->player.surge_t / 0.5f, 0.0f, 1.0f);
    if (surge > 0.0f && g->phase == RUN_PHASE_PLAYING) {
        const float speed = ink_clampf(g->player.stroke_speed / 700.0f, 0.0f, 1.0f);
        for (int k = 0; k < 4; ++k) {
            const float cyc = r->vfx_time * 1.35f + (float)k * 0.25f;
            const float ph = cyc - floorf(cyc);
            const float a0 = (float)k * 1.7f + floorf(cyc) * 2.3f + ph * 2.4f;
            const float rad = 58.0f - 34.0f * vfx_ease_in(ph) - 6.0f * ph;
            Vector2 pts[5];
            for (int j = 0; j < 5; ++j) {
                const float ju = (float)j / 4.0f;
                pts[j] = polar(c, a0 + ju * 1.15f, rad * (1.0f - 0.20f * ju));
                pts[j].x -= g->player.aim_x * 16.0f * speed * ju;
                pts[j].y -= g->player.aim_y * 16.0f * speed * ju;
            }
            const float a = sinf(ph * 3.14159f) * 0.85f * surge;
            const bool gold = (k & 1) != 0;
            ink_stroke(r, pts, 5,
                       (BrushProfile){.w_max = gold ? 2.8f : 5.0f,
                                      .w_min_ratio = 0.20f,
                                      .entry = 0.40f,
                                      .exit = 0.30f,
                                      .dry = gold ? 0.0f : 0.4f,
                                      .seed = 510u + (uint32_t)k},
                       (InkTone){.color = gold ? PAL_KIN : PAL_SUMI_DARK, .alpha = a}, 1.0f);
        }
    }
    if (r->brush_gulp_t > 0.0f) {
        const float u = 1.0f - ink_clampf(r->brush_gulp_t / 0.24f, 0.0f, 1.0f);
        ink_arc_stroke(r, c, 38.0f - 16.0f * vfx_ease_out(u), 0.4f, 0.4f + k_vfx_two_pi * 0.93f,
                       (BrushProfile){.w_max = 4.6f * (1.0f - u) + 1.2f,
                                      .w_min_ratio = 0.25f,
                                      .entry = 0.2f,
                                      .exit = 0.3f,
                                      .seed = 520u},
                       (InkTone){.color = PAL_KIN, .alpha = 0.90f * (1.0f - u)});
    }
}

static void bolt_path(const VfxBolt *b, Vector2 pts[8])
{
    const float dx = b->x2 - b->x1;
    const float dy = b->y2 - b->y1;
    const float len = sqrtf(dx * dx + dy * dy);
    const Vector2 perp = len > 1e-3f ? (Vector2){-dy / len, dx / len} : (Vector2){0.0f, 1.0f};
    /* Long bolts kink wider; a short spark must not fold over itself. */
    const float kink = ink_clampf(len * 0.13f, 4.0f, 21.0f);
    for (int k = 0; k < 8; ++k) {
        const uint32_t kk = (uint32_t)k;
        const bool end = k == 0 || k == 7;
        /* Uneven steps and throws: an even saw-tooth reads as a zip, not as lightning. */
        const float slip = end ? 0.0f : 0.85f * (vfx_seed_f01(b->seed, kk + 9u) - 0.5f);
        const float ku = ((float)k + slip) / 7.0f;
        const float side = (k & 1) != 0 ? 1.0f : -1.0f;
        const float luck = vfx_seed_f01(b->seed, kk);
        const float off = end ? 0.0f : side * kink * (luck < 0.25f ? -0.35f : 0.15f + 1.15f * luck);
        pts[k] = (Vector2){b->x1 + dx * ku + perp.x * off, b->y1 + dy * ku + perp.y * off};
    }
}

static void draw_bolts(RenderState *r)
{
    bool any = false;
    Vector2 pts[8];
    for (int i = 0; i < RENDER_MAX_BOLTS; ++i) {
        const VfxBolt *b = &r->bolts[i];
        if (!b->active || b->life <= 0.0f) {
            continue;
        }
        any = true;
        const float a = (1.0f - ink_clampf(b->age / b->life, 0.0f, 1.0f)) * 0.96f;
        bolt_path(b, pts);
        vfx_zigzag(r, pts, 8, 7.5f, (InkTone){.color = PAL_SUMI_DARK, .alpha = a * 0.55f}, b->seed);
        vfx_zigzag(r, pts, 8, 5.0f, (InkTone){.color = PAL_AO, .alpha = a}, b->seed);
    }
    if (!any) {
        return;
    }
    render_set_blend(r, BLEND_ADDITIVE);
    for (int i = 0; i < RENDER_MAX_BOLTS; ++i) {
        const VfxBolt *b = &r->bolts[i];
        if (!b->active || b->life <= 0.0f) {
            continue;
        }
        const float a = (1.0f - ink_clampf(b->age / b->life, 0.0f, 1.0f)) * 0.90f;
        bolt_path(b, pts);
        vfx_zigzag(r, pts, 8, 1.8f, (InkTone){.color = PAL_AO_HOT, .alpha = a}, b->seed + 1u);
    }
    render_set_blend(r, BLEND_ALPHA);
}

void render_vfx_draw_ground(RenderState *r, const GameState *g)
{
    if (r == NULL || g == NULL) {
        return;
    }
    render_set_blend(r, BLEND_ALPHA);
    r->vfx_under_frame = r->frames_drawn + 1u;
    draw_strokes(r, true);
    draw_sparks(r, true, 1.0f);
    vfx_ougi_draw_cyclones(r, g);
    draw_scenes(r, g, true);
}

void render_vfx_draw_world(RenderState *r, const GameState *g, const UiView *ui)
{
    if (r == NULL || g == NULL) {
        return;
    }
    r->calm = ui != NULL && ui->reduce_flash;
    render_set_blend(r, BLEND_ALPHA);
    /* The Lobby canvas has no figures, so nobody has drawn the ground layer yet. */
    const bool combat = r->vfx_under_frame == r->frames_drawn + 1u;
    if (!combat) {
        render_vfx_draw_ground(r, g);
    }
    draw_sparks(r, false, vfx_crowd_dim(r->threat_count));
    draw_strokes(r, false);
    draw_scenes(r, g, false);
    vfx_scene_draw_pins(r, g);

    for (int i = 0; i < RENDER_MAX_CRACKS; ++i) {
        const VfxCrack *c = &r->cracks[i];
        if (!c->active || c->life <= 0.0f) {
            continue;
        }
        const float u = ink_clampf(c->age / c->life, 0.0f, 1.0f);
        const float a = (1.0f - u) * 0.85f;
        const Vector2 pts[4] = {
            {c->x, c->y},
            {c->x + c->dx * 18.0f - c->dy * 8.0f, c->y + c->dy * 18.0f + c->dx * 8.0f},
            {c->x + c->dx * 36.0f + c->dy * 6.0f, c->y + c->dy * 36.0f - c->dx * 6.0f},
            {c->x + c->dx * 54.0f, c->y + c->dy * 54.0f},
        };
        ink_stroke(r, pts, 4,
                   (BrushProfile){.w_max = 2.8f,
                                  .w_min_ratio = 0.35f,
                                  .entry = 0.1f,
                                  .exit = 0.45f,
                                  .dry = 0.2f,
                                  .seed = c->seed},
                   (InkTone){.color = PAL_SUMI_HEAVY, .alpha = a}, 1.0f);
    }

    draw_bolts(r);
    draw_pulls(r);
    draw_brush_aura(r, g);
    if (combat && g->run.omen != OMEN_DARKNESS) {
        render_draw_hostile_shots(r, g, g->run.act_index);
    }
}

void render_vfx_draw_flash(RenderState *r, const UiView *ui)
{
    const bool suppress_flash = (ui != NULL && ui->reduce_flash);
    if (r == NULL || r->flash_t <= 0.0f || suppress_flash) {
        return;
    }
    const Vector2 screen[4] = {{0.0f, 0.0f},
                               {(float)INK_SCREEN_W, 0.0f},
                               {(float)INK_SCREEN_W, (float)INK_SCREEN_H},
                               {0.0f, (float)INK_SCREEN_H}};
    ink_fill_poly(r, screen, 4, pal_color_alpha(PAL_GOFUN, r->flash_t * 3.0f));
}

static int32_t pick_seals(const RenderState *r, int32_t out[2])
{
    VfxSealRank ranks[RENDER_MAX_SEALS];
    for (int32_t i = 0; i < RENDER_MAX_SEALS; ++i) {
        const VfxSeal *s = &r->seals[i];
        ranks[i] = (VfxSealRank){
            .active = s->active && s->life > 0.0f, .priority = s->priority, .age = s->age};
    }
    return vfx_rank_top_two(ranks, RENDER_MAX_SEALS, out);
}

static float callout_size(const VfxCallout *c)
{
    if (c->size > 0.0f) {
        return c->size;
    }
    return c->large ? (c->text_id == TEXT_CALLOUT_CATACLYSM ? 46.0f : 40.0f) : 28.0f;
}

enum { CALLOUT_SHOWN = 3 };

static bool has_newer_twin(const RenderState *r, int index)
{
    const VfxCallout *c = &r->callouts[index];
    for (int i = 0; i < RENDER_MAX_CALLOUTS; ++i) {
        const VfxCallout *o = &r->callouts[i];
        if (i != index && o->active && o->text_id == c->text_id &&
            (o->age < c->age || (o->age == c->age && i > index))) {
            return true;
        }
    }
    return false;
}

/* The biggest and newest words only, and never the same word twice: a stack of callouts hides the
 * shots behind it. */
static int pick_callouts(const RenderState *r, int out[CALLOUT_SHOWN])
{
    int n = 0;
    float scores[CALLOUT_SHOWN] = {0};
    for (int i = 0; i < RENDER_MAX_CALLOUTS; ++i) {
        const VfxCallout *c = &r->callouts[i];
        if (!c->active || c->life <= 0.0f || has_newer_twin(r, i)) {
            continue;
        }
        const float score = callout_size(c) - 22.0f * (c->age / c->life);
        int at = n;
        while (at > 0 && scores[at - 1] < score) {
            --at;
        }
        if (at >= CALLOUT_SHOWN) {
            continue;
        }
        for (int k = n < CALLOUT_SHOWN ? n : CALLOUT_SHOWN - 1; k > at; --k) {
            out[k] = out[k - 1];
            scores[k] = scores[k - 1];
        }
        out[at] = i;
        scores[at] = score;
        n = n < CALLOUT_SHOWN ? n + 1 : n;
    }
    return n;
}

static void format_callout(const RenderState *r, const VfxCallout *c, char *buf, size_t size)
{
    if (c->count_arg > 0) {
        snprintf(buf, size, "%s%d", text_get(c->text_id, r->use_ja), c->count_arg);
    } else {
        snprintf(buf, size, "%s", text_get(c->text_id, r->use_ja));
    }
}

/* Settled once, when the words first show: re-solving every frame would make them jump whenever a
 * neighbour fades. */
static void settle_callout(RenderState *r, const GameState *g, VfxCallout *c, float w, float h)
{
    VfxBox taken[RENDER_MAX_CALLOUTS + 3];
    int32_t n = 0;
    if (g->run.wave_index == GAME_BOSS_WAVE_INDEX) {
        taken[n++] = (VfxBox){(float)INK_SCREEN_W * 0.5f, 62.0f, 720.0f, 128.0f};
    }
    if (g->shrine_count > 0) {
        taken[n++] = (VfxBox){g->shrines[0].x, g->shrines[0].y, 150.0f, 150.0f};
    }
    taken[n++] = (VfxBox){g->player.cursor_x, g->player.cursor_y + 8.0f, 84.0f, 96.0f};
    for (int i = 0; i < RENDER_MAX_CALLOUTS; ++i) {
        const VfxCallout *o = &r->callouts[i];
        if (o != c && o->active && o->placed && !has_newer_twin(r, i)) {
            taken[n++] = (VfxBox){o->x, o->y, o->box_w, o->box_h};
        }
    }
    VfxBox box = {c->x, c->y, w, h};
    vfx_place_callout(&box, taken, n);
    c->x = box.x;
    c->y = box.y;
    c->box_w = w;
    c->box_h = h;
    c->placed = true;
}

static void draw_callouts(RenderState *r, const GameState *g)
{
    int shown[CALLOUT_SHOWN];
    const int n = pick_callouts(r, shown);
    for (int k = 0; k < n; ++k) {
        VfxCallout *c = &r->callouts[shown[k]];
        const float base = callout_size(c);
        const bool title = base >= 40.0f;
        char buf[96];
        format_callout(r, c, buf, sizeof buf);
        const Vector2 m = render_measure_text(r, buf, base, title);
        if (!c->placed) {
            settle_callout(r, g, c, m.x + 40.0f, m.y + 12.0f);
        }
        const float a = ink_clampf((1.0f - c->age / c->life) * 3.2f, 0.0f, 1.0f);
        const float pop = 1.0f + 0.42f * (1.0f - vfx_ease_out_back(c->age / 0.13f));
        const bool gold = c->color_id == (int32_t)PAL_KIN;
        const PaletteId bed = gold ? PAL_SUMI_SCORCH : PAL_GOFUN;
        const float bed_a = (gold ? 0.80f : 0.66f) * a;
        const float reveal = vfx_ease_out(c->age / 0.10f);
        const float half = m.x * 0.5f;
        /* Two passes of a half-dry brush: torn ends, and the paper showing between them. */
        for (int pass = 0; pass < 2; ++pass) {
            const float lift = (pass == 0 ? -0.17f : 0.19f) * m.y;
            const float shift = pass == 0 ? -6.0f : 8.0f;
            const Vector2 swash[3] = {{c->x - half - 20.0f + shift, c->y + lift + 2.0f},
                                      {c->x, c->y + lift - 1.5f},
                                      {c->x + half + 30.0f + shift, c->y + lift + 1.0f}};
            ink_stroke(r, swash, 3,
                       (BrushProfile){.w_max = m.y * 0.66f,
                                      .w_min_ratio = 0.22f,
                                      .entry = 0.08f,
                                      .exit = 0.24f,
                                      .dry = 0.85f,
                                      .seed = 700u + (uint32_t)(shown[k] * 2 + pass)},
                       (InkTone){.color = bed, .alpha = bed_a}, reveal);
        }
        render_draw_text_centered(r, buf, (Vector2){c->x, c->y}, base * pop,
                                  gold ? PAL_KIN_HOT : (PaletteId)c->color_id, a, title);
    }
}

void render_vfx_draw_ui(RenderState *r, const GameState *g)
{
    if (r == NULL || g == NULL) {
        return;
    }

    int32_t picked[2];
    const int32_t seal_n = pick_seals(r, picked);
    for (int32_t k = seal_n - 1; k >= 0; --k) {
        const VfxSeal *s = &r->seals[picked[k]];
        const float u = ink_clampf(s->age / s->life, 0.0f, 1.0f);
        seal_stamp(r, s->glyph, (Vector2){s->x, s->y}, s->size, (SealStyle)s->style, u);
    }

    draw_callouts(r, g);
    render_draw_tall_banner(r);
    render_draw_reward_ceremony(r);
}
