#include "ink_prims.h"
#include "render_internal.h"
#include "vfx_internal.h"
#include "vfx_rules.h"

#include "core.h"

#include <math.h>
#include <stddef.h>

static const float k_two_pi = 6.28318530718f;

static Vector2 polar(Vector2 c, float ang, float rad)
{
    return (Vector2){c.x + cosf(ang) * rad, c.y + sinf(ang) * rad};
}

static BrushProfile brush(float w, float ratio, float entry, float exit, float dry, uint32_t seed)
{
    return (BrushProfile){
        .w_max = w, .w_min_ratio = ratio, .entry = entry, .exit = exit, .dry = dry, .seed = seed};
}

static InkTone tone(PaletteId pal, float alpha) { return (InkTone){.color = pal, .alpha = alpha}; }

/* Smoke: soft blooms that swell and drift up. */
static void draw_puff(RenderState *r, Vector2 c, float reach, float u, PaletteId pal, float alpha,
                      int n, uint32_t seed)
{
    const float open = vfx_ease_out(u);
    for (int k = 0; k < n; ++k) {
        const uint32_t kk = (uint32_t)k;
        const float ang = k_two_pi * ((float)k + vfx_seed_f01(seed, kk)) / (float)n;
        const float d = reach * (0.30f + 0.70f * vfx_seed_f01(seed, kk + 9u)) * open;
        const Vector2 at = {c.x + cosf(ang) * d, c.y + sinf(ang) * d * 0.72f - 30.0f * u};
        const float rad = reach * (0.34f + 0.42f * open) * (0.7f + 0.6f * vfx_seed_f01(seed, kk));
        vfx_soft(r, at, rad, rad * 0.82f, pal, alpha * (1.0f - u) * (1.0f - u));
    }
}

static void draw_rays(RenderState *r, Vector2 c, float r0, float r1, int n, float w, PaletteId a,
                      PaletteId b, float alpha, uint32_t seed)
{
    const float turn = vfx_seed_f01(seed, 70u) * k_two_pi;
    n = vfx_ray_count(r, n);
    for (int k = 0; k < n; ++k) {
        const uint32_t kk = (uint32_t)k;
        const float luck = vfx_seed_f01(seed, kk + 15u);
        const float ang = turn + k_two_pi * ((float)k + 1.1f * vfx_seed_f01(seed, kk)) / (float)n;
        const float len = 0.55f + 0.75f * luck * luck;
        vfx_ray(r, polar(c, ang, r0 * len), polar(c, ang, r1 * len), w * (0.55f + 0.75f * luck),
                tone(k % 4 == 1 ? b : a, alpha), 0.4f, seed + kk);
    }
}

/* ---- 円相 ---- */

static Vector2 loop_centre(const VfxScene *s)
{
    Vector2 c = {0.0f, 0.0f};
    for (int32_t i = 0; i < s->path_n; ++i) {
        c.x += s->path[i].x;
        c.y += s->path[i].y;
    }
    const float n = s->path_n > 0 ? (float)s->path_n : 1.0f;
    return (Vector2){c.x / n, c.y / n};
}

static void consume_enso(RenderState *r, const GameState *g, const GameEvent *ev)
{
    const VfxEnsoStyle st = vfx_enso_style(ev->value);
    VfxScene *s = vfx_push_scene(r, VFX_SCENE_ENSO, ev->x, ev->y, ev->x2, st.life);
    s->value = ev->value;

    GameVec2 live[GAME_ENSO_PATH_CAP];
    const GameVec2 *path = r->enso_path;
    int32_t n = r->enso_path_n;
    if (g->enso.count >= 8 && g->enso.count <= GAME_ENSO_PATH_CAP) {
        n = g->enso.count;
        for (int32_t i = 0; i < n; ++i) {
            live[i] = g->enso.pts[(g->enso.head + i) % GAME_ENSO_PATH_CAP];
        }
        path = live;
    }
    (void)vfx_enso_loop(path, n, ev->x, ev->y, ev->x2, s->seed, s->path);
    s->path_n = VFX_ENSO_LOOP_PTS;
    r->enso_path_n = 0;
    if (!vfx_reserve_major(r, s)) {
        /* The brush has to be answered: a crowded field gets the ring one size down instead. */
        s->active = true;
        s->value = VFX_ENSO_MODEST_CATCH;
    }

    float top = ev->y;
    float bottom = top;
    for (int32_t i = 0; i < s->path_n; ++i) {
        top = fminf(top, s->path[i].y);
        bottom = fmaxf(bottom, s->path[i].y);
        if (st.tier >= 2 && i % (st.tier >= 3 ? 3 : 6) == 0) {
            vfx_spawn_flecks(r, s->path[i].x, s->path[i].y, 2, 150.0f, 0.95f);
        }
    }
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = {.index = i, .gen = g->ecs.gen[i]};
        const TransformComp *tr = g->ecs.alive[i] ? game_transform(g, id) : NULL;
        if (tr == NULL || game_enemy(g, id) == NULL || tr->dissolving ||
            !vfx_point_in_loop(s->path, s->path_n, tr->x, tr->y)) {
            continue;
        }
        vfx_push_pin(r, id, tr->x, tr->y, fmaxf(tr->radius, 14.0f) * 1.25f, 0.62f);
    }

    /* The brush is still on the closing point, so the words go to the far side of the loop. */
    const bool brush_above = g->player.cursor_y < ev->y;
    vfx_push_callout(r, TEXT_CALLOUT_ENSO, ev->value > 0 ? ev->value : 1, ev->x,
                     brush_above ? bottom + 34.0f : top - 34.0f, PAL_KIN, st.tier >= 2,
                     0.80f + 0.18f * (float)st.tier);
    const int32_t last = (r->callout_cursor + RENDER_MAX_CALLOUTS - 1) % RENDER_MAX_CALLOUTS;
    r->callouts[last].size = st.callout_size;
    if (st.shake > 0.0f) {
        vfx_add_shake(r, st.shake, st.shake_dur);
    }
    vfx_punch_add(&r->punch, ev->x, ev->y, st.punch, st.punch_dur);
    if (st.flash) {
        vfx_add_flash(r, 0.05f);
    }
}

static void draw_enso(RenderState *r, const VfxScene *s, bool ground)
{
    enum { TAIL = 6 };
    if (s->path_n != VFX_ENSO_LOOP_PTS) {
        return;
    }
    const VfxEnsoStyle st = vfx_enso_style(s->value);
    const Vector2 c = loop_centre(s);
    const float fade = vfx_ease_in_out((s->age / s->life - 0.24f) / 0.76f);
    const float a = 1.0f - fade;
    /* The stroke races round the drawn line, then the loop snaps shut and settles. */
    const float shut = (s->age - 0.06f) / 0.18f;
    const float scale = 1.0f - 0.075f * vfx_ease_out_back(shut) - 0.015f * fade;
    const float clench = s->age >= 0.06f ? vfx_pulse(shut, 0.12f) : 0.0f;

    Vector2 rim[VFX_ENSO_LOOP_PTS + TAIL] = {0};
    const int n = VFX_ENSO_LOOP_PTS;
    for (int i = 0; i < n + TAIL; ++i) {
        const GameVec2 p = s->path[i % n];
        /* The end of the stroke rides over its own beginning, as it does on paper. */
        const float over = i >= n ? 0.026f * (float)(i - n + 1) : 0.0f;
        rim[i] = (Vector2){c.x + (p.x - c.x) * (scale + over), c.y + (p.y - c.y) * (scale + over)};
    }

    if (ground) {
        if (clench <= 0.004f) {
            return;
        }
        /* The paper inside flares clean as the seal closes, which lifts the captives off the ink.
         */
        Vector2 closed[VFX_ENSO_LOOP_PTS + 1] = {0};
        Vector2 inner[VFX_ENSO_LOOP_PTS + 1] = {0};
        Color edge[VFX_ENSO_LOOP_PTS + 1] = {0};
        Color core[VFX_ENSO_LOOP_PTS + 1] = {0};
        const float lit = st.wash_a * clench;
        for (int i = 0; i <= n; ++i) {
            closed[i] = rim[i % n];
            inner[i] = c;
            edge[i] = pal_color_alpha(PAL_GOFUN, lit);
            core[i] = pal_color_alpha(PAL_GOFUN, lit * 0.35f);
        }
        ink_fill_strip_shaded(r, closed, inner, edge, core, n + 1);
        return;
    }

    const float w = st.stroke_w * (1.0f + 0.35f * clench) * (1.0f - 0.30f * fade);
    const float reveal = ink_clampf(0.40f + s->age / 0.10f, 0.0f, 1.0f);
    vfx_brush_loop(r, rim, n + TAIL, c, w * 1.55f, PAL_SUMI_SCORCH, 0.94f * a, 0.35f + 0.65f * fade,
                   s->seed, reveal);

    /* Gold runs in the groove of the stroke, thick where the brush was loaded. */
    Vector2 gilt[VFX_ENSO_LOOP_PTS + TAIL] = {0};
    const int gilt_n = (int)((0.74f + 0.05f * (float)st.tier) * (float)n);
    for (int i = 0; i < gilt_n; ++i) {
        const float in = 0.985f - 0.030f * sinf(3.14159f * (float)i / (float)gilt_n);
        gilt[i] = (Vector2){c.x + (rim[i].x - c.x) * in, c.y + (rim[i].y - c.y) * in};
    }
    ink_stroke(r, gilt, gilt_n, brush(1.8f + 0.16f * w, 0.12f, 0.10f, 0.45f, 0.5f, s->seed + 1u),
               tone(PAL_KIN, (st.tier >= 1 ? 0.96f : 0.75f) * a), reveal);
    if (clench > 0.02f) {
        ink_stroke(r, rim, n + 1, brush(1.4f + 4.6f * clench, 0.2f, 0.1f, 0.3f, 0.0f, s->seed),
                   tone(PAL_GOFUN, 0.96f * clench), 1.0f);
    }
    if (st.tier >= 2 && s->age > 0.06f) {
        const float u = ink_clampf((s->age - 0.06f) / 0.40f, 0.0f, 1.0f);
        const float out = vfx_ease_out(u);
        const int step = st.tier >= 3 ? 3 : 5;
        for (int i = 0; i < n; i += step) {
            const float luck = vfx_seed_f01(s->seed, (uint32_t)i);
            const float dx = rim[i].x - c.x;
            const float dy = rim[i].y - c.y;
            const float d = fmaxf(1.0f, hypotf(dx, dy));
            const float len = (st.tier >= 3 ? 86.0f : 54.0f) * (0.35f + 0.95f * luck * luck);
            const float from = w * 0.5f + len * 0.6f * u;
            const float to = w * 0.5f + len * out;
            vfx_ray(r, (Vector2){rim[i].x + dx / d * from, rim[i].y + dy / d * from},
                    (Vector2){rim[i].x + dx / d * to, rim[i].y + dy / d * to},
                    (2.6f + 3.4f * luck) * (1.0f - 0.5f * u),
                    tone((i / step) % 3 == 0 ? PAL_SUMI_DARK : PAL_KIN, 0.92f * (1.0f - u)), 0.2f,
                    s->seed + 60u + (uint32_t)i);
        }
    }
}

void vfx_scene_draw_pins(RenderState *r, const GameState *g)
{
    (void)g;
    for (int i = 0; i < RENDER_MAX_PINS; ++i) {
        const VfxPin *p = &r->pins[i];
        if (!p->active) {
            continue;
        }
        const float u = p->age / p->life;
        const float a = 1.0f - vfx_ease_in_out((u - 0.6f) / 0.4f);
        const float k = p->size * (1.0f + 0.9f * (1.0f - vfx_ease_out(p->age / 0.09f)));
        /* 〆: two binding strokes crossing over the foe, knotted with a dab of vermilion. */
        const Vector2 one[3] = {{p->x - k, p->y - k * 0.62f},
                                {p->x + k * 0.12f, p->y + k * 0.10f},
                                {p->x + k * 0.92f, p->y + k * 0.86f}};
        const Vector2 two[3] = {{p->x + k * 0.96f, p->y - k * 0.74f},
                                {p->x - k * 0.08f, p->y + k * 0.06f},
                                {p->x - k * 0.98f, p->y + k * 0.78f}};
        const BrushProfile wide = brush(8.5f, 0.3f, 0.18f, 0.40f, 0.0f, p->seed);
        const BrushProfile thin = brush(5.0f, 0.2f, 0.18f, 0.40f, 0.35f, p->seed);
        ink_stroke(r, one, 3, wide, tone(PAL_GOFUN, 0.80f * a), 1.0f);
        ink_stroke(r, two, 3, wide, tone(PAL_GOFUN, 0.80f * a), 1.0f);
        ink_stroke(r, one, 3, thin, tone(PAL_SUMI_SCORCH, 0.96f * a), 1.0f);
        ink_stroke(r, two, 3, thin, tone(PAL_SUMI_SCORCH, 0.96f * a), 1.0f);
        const float q = 5.2f;
        const Vector2 knot[4] = {{p->x - q, p->y - q * 0.8f},
                                 {p->x + q * 0.9f, p->y - q},
                                 {p->x + q, p->y + q * 0.9f},
                                 {p->x - q * 0.9f, p->y + q}};
        ink_fill_poly(r, knot, 4, pal_color_alpha(PAL_SHU, 0.95f * a));
    }
}

/* ---- 見切り ---- */

static void consume_just(RenderState *r, const GameState *g, const GameEvent *ev)
{
    /* A parried charge is a body, not an arrow: the same cut, deeper, with ink behind it. */
    const bool rusher = (ev->flags & EVF_DEFLECT_RUSHER) != 0u;
    VfxScene *s = vfx_push_scene(r, VFX_SCENE_JUST, ev->x, ev->y, rusher ? 164.0f : 132.0f, 0.34f);
    s->dx = ev->x2;
    s->dy = ev->y2;
    if (g->shrine_count > 0) {
        /* The blade runs along the ring, not along the shot: set out from the shrine and square to
         * it, so it never crosses the thing it defends. */
        const ShrineState *sh = &g->shrines[0];
        const float d = hypotf(ev->x - sh->x, ev->y - sh->y);
        if (d > 1.0f) {
            s->dx = (ev->x - sh->x) / d;
            s->dy = (ev->y - sh->y) / d;
            const float out = fmaxf(d + 12.0f, 106.0f);
            s->x = sh->x + s->dx * out;
            s->y = sh->y + s->dy * out;
        }
    }
    if (rusher) {
        vfx_spawn_splash(r, ev->x, ev->y, ev->x2, ev->y2, 92.0f, 4, 6, PAL_SUMI_DARK);
        vfx_add_shake(r, 3.5f, 0.12f);
    }
    vfx_spawn_flecks(r, ev->x, ev->y, 5, 210.0f, 0.55f);
    vfx_spawn_burst(r, ev->x, ev->y, ev->x2, ev->y2, 4, 330.0f, 5.0f, 0.26f, PAL_KIN_HOT, false);
    if (r->just_callout_cd > 0.0f) {
        return;
    }
    r->just_callout_cd = 0.50f;
    r->fx_hold_t = 0.085f;
    vfx_punch_add(&r->punch, ev->x, ev->y, 0.016f, 0.22f);
    vfx_push_callout(r, TEXT_CALLOUT_JUST, 0, ev->x, ev->y - 40.0f, PAL_KIN, false, 0.62f);
    const int32_t last = (r->callout_cursor + RENDER_MAX_CALLOUTS - 1) % RENDER_MAX_CALLOUTS;
    r->callouts[last].size = 40.0f;
}

/* A drawn-sword cut: complete on the first frame, held, then the two halves slide apart. */
static void draw_just(RenderState *r, const GameState *g, const VfxScene *s, bool ground)
{
    if (ground) {
        return;
    }
    const float u = s->age / s->life;
    const float open = vfx_ease_in(ink_clampf((u - 0.10f) / 0.90f, 0.0f, 1.0f));
    const float a = 1.0f - vfx_ease_in_out((u - 0.35f) / 0.65f);
    const float ang = atan2f(s->dy, s->dx) + 1.5708f - 0.16f;
    const Vector2 t = {cosf(ang), sinf(ang)};
    const float len = s->radius * (1.0f + 0.10f * u);
    for (int side = -1; side <= 1; side += 2) {
        const float off = (float)side * (0.6f + 15.0f * open);
        const Vector2 m = {s->x + s->dx * off + t.x * (float)side * 10.0f * open,
                           s->y + s->dy * off + t.y * (float)side * 10.0f * open};
        const Vector2 p0 = {m.x - t.x * len, m.y - t.y * len};
        const Vector2 p1 = {m.x + t.x * len, m.y + t.y * len};
        const float thin = 1.0f - 0.75f * open;
        vfx_lens(r, p0, p1, 12.0f * thin, tone(PAL_SUMI_SCORCH, 0.85f * a), s->seed);
        vfx_lens(r, p0, p1, 8.6f * thin, tone(PAL_KIN, 0.98f * a), s->seed + 1u);
        vfx_lens(r, p0, p1, 3.4f * thin, tone(PAL_GOFUN, 0.98f * a), s->seed + 2u);
    }
    for (int k = -1; k <= 1; ++k) {
        const float off = (float)k * 11.0f;
        const float start = 20.0f + 70.0f * vfx_ease_out(u);
        const Vector2 from = {s->x + s->dx * start - s->dy * off,
                              s->y + s->dy * start + s->dx * off};
        const float reach = (k == 0 ? 104.0f : 64.0f) * (1.0f - 0.6f * u);
        vfx_lens(r, from, (Vector2){from.x + s->dx * reach, from.y + s->dy * reach},
                 k == 0 ? 4.6f : 3.0f, tone(k == 0 ? PAL_KIN_HOT : PAL_KIN, 0.92f * a),
                 s->seed + 4u + (uint32_t)(k + 1));
    }
    if (g->shrine_count > 0) {
        /* The ring around the shrine answers where the shot was read. */
        const Vector2 c = {g->shrines[0].x, g->shrines[0].y};
        const float at = atan2f(s->y - c.y, s->x - c.x);
        const float span = 0.30f + 0.55f * vfx_ease_out(u);
        ink_arc_stroke(r, c, GAME_JUST_RING_PX, at - span, at + span,
                       brush(5.5f * (1.0f - 0.6f * u), 0.10f, 0.42f, 0.42f, 0.0f, s->seed + 9u),
                       tone(PAL_KIN, 0.90f * a));
    }
}

/* ---- 焙烙・鏡・達磨・宝狸 ---- */

static void consume_blast(RenderState *r, const GameEvent *ev)
{
    const float rad = ev->value > 20 ? (float)ev->value : 90.0f;
    (void)vfx_push_scene(r, VFX_SCENE_BLAST, ev->x, ev->y, rad, 0.70f);
    vfx_spawn_embers(r, ev->x, ev->y, rad * 0.55f, 12, 0.80f);
    vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 12, 360.0f, 8.5f, 0.50f, PAL_SUMI_SCORCH, false);
    /* Chained bombs go off 0.10 to 0.19 s apart. One camera push for the chain and a lighter knock
     * per bomb keeps them countable instead of blurring into a single rumble. */
    const bool chained = r->blast_chain_t > 0.0f;
    r->blast_chain_t = 0.30f;
    vfx_add_shake(r, chained ? 3.2f : 5.5f, chained ? 0.08f : 0.18f);
    if (!chained) {
        vfx_punch_add(&r->punch, ev->x, ev->y, 0.024f, 0.40f);
    }
    if (r->blast_callout_cd <= 0.0f) {
        r->blast_callout_cd = 1.0f;
        vfx_push_callout(r, TEXT_CALLOUT_BLAST, 0, ev->x, ev->y - rad * 0.7f, PAL_SHU, false,
                         0.80f);
    }
}

static void draw_blast(RenderState *r, const VfxScene *s, bool ground)
{
    const float u = s->age / s->life;
    const Vector2 c = {s->x, s->y};
    const float out = vfx_ease_out(s->age / 0.12f);
    VfxSplat sp = {.rad = s->radius * 1.12f, .spikes = 15, .grow = out, .seed = s->seed};
    if (ground) {
        vfx_splat(r, c, &sp, PAL_SUMI_SCORCH,
                  0.90f * (1.0f - vfx_ease_in_out((u - 0.08f) / 0.80f)));
        draw_puff(r, c, s->radius * 0.80f, u, PAL_SUMI_HEAVY, 0.55f, 6, s->seed + 5u);
        return;
    }
    /* Fire for a tenth of a second, then only what it threw. */
    const float hot = 1.0f - vfx_ease_in(s->age / 0.20f);
    if (hot > 0.01f) {
        sp.seed = s->seed + 3u;
        sp.rad = s->radius * 0.95f;
        vfx_splat(r, c, &sp, PAL_SHU, 0.95f * hot);
        sp.rad = s->radius * 0.66f;
        vfx_splat(r, c, &sp, PAL_SHU_HOT, 0.98f * hot);
        sp.rad = s->radius * 0.34f;
        vfx_splat(r, c, &sp, PAL_GOFUN, 0.98f * hot);
    }
    const float a = 1.0f - u * u;
    draw_rays(r, c, s->radius * (0.25f + 0.95f * vfx_ease_in_out(u)),
              s->radius * (0.35f + 1.15f * out), 9, 6.5f * (1.0f - 0.6f * u), PAL_SUMI_SCORCH,
              PAL_SHU, 0.92f * a, s->seed);
}

static void consume_guard(RenderState *r, const GameEvent *ev)
{
    const bool mirror = ev->value == (int32_t)ENEMY_MIRROR;
    VfxScene *s = vfx_push_scene(r, VFX_SCENE_GUARD, ev->x, ev->y, 62.0f, mirror ? 0.38f : 0.26f);
    s->dx = ev->x2;
    s->dy = ev->y2;
    s->value = ev->value;
    if (!mirror) {
        vfx_spawn_burst(r, ev->x, ev->y, ev->x2, ev->y2, 3, 130.0f, 4.2f, 0.26f, PAL_SUMI_HEAVY,
                        false);
        return;
    }
    vfx_spawn_burst(r, ev->x, ev->y, ev->x2, ev->y2, 5, 260.0f, 4.6f, 0.26f, PAL_GOFUN, false);
    if (r->guard_callout_cd <= 0.0f) {
        r->guard_callout_cd = 1.2f;
        vfx_push_callout(r, TEXT_CALLOUT_GUARD, 0, ev->x, ev->y - 34.0f, PAL_SUMI_HEAVY, false,
                         0.70f);
    }
}

static void draw_guard(RenderState *r, const VfxScene *s, bool ground)
{
    if (ground) {
        return;
    }
    const float u = s->age / s->life;
    const Vector2 c = {s->x, s->y};
    const float ang = atan2f(s->dy, s->dx);
    const float glint = 1.0f - vfx_ease_in_out(u * 1.6f);
    if (s->value != (int32_t)ENEMY_MIRROR) {
        /* Wood and plaster only thud: one flat mark across the shot, no shine. */
        const float half = 17.0f + 9.0f * vfx_ease_out(u);
        const Vector2 n = {-s->dy, s->dx};
        vfx_lens(r, (Vector2){c.x - n.x * half, c.y - n.y * half},
                 (Vector2){c.x + n.x * half, c.y + n.y * half}, 9.0f * (1.0f - u) + 1.2f,
                 tone(PAL_SUMI_DARK, 0.90f * (1.0f - u)), s->seed);
        return;
    }
    /* A flat, cold star: metal, not ink. */
    for (int k = 0; k < 2; ++k) {
        const float ra = ang + 1.5708f * (float)(1 - k) + 0.10f;
        const float len = s->radius * (k == 0 ? 1.0f : 0.62f) * (0.5f + 0.5f * glint);
        const Vector2 p0 = polar(c, ra, -len);
        const Vector2 p1 = polar(c, ra, len);
        vfx_lens(r, p0, p1, 11.0f * glint + 1.0f, tone(PAL_SUMI_DARK, 0.85f * glint), s->seed);
        vfx_lens(r, p0, p1, 7.0f * glint + 0.5f, tone(PAL_GOFUN, 0.98f * glint), s->seed + 1u);
    }
    for (int k = 0; k < 3; ++k) {
        const float ku = ink_clampf(u * 1.25f - 0.10f * (float)k, 0.0f, 1.0f);
        if (ku <= 0.0f) {
            continue;
        }
        const float rad = 18.0f + 15.0f * (float)k + 26.0f * vfx_ease_out(ku);
        ink_arc_stroke(
            r, c, rad, ang - 0.55f, ang + 0.55f,
            brush(5.0f - (float)k, 0.10f, 0.42f, 0.42f, 0.0f, s->seed + 3u + (uint32_t)k),
            tone(k == 1 ? PAL_GOFUN : PAL_SUMI_HEAVY, 0.90f * (1.0f - ku)));
    }
}

static void consume_layer_pop(RenderState *r, const GameEvent *ev)
{
    VfxScene *s = vfx_push_scene(r, VFX_SCENE_LAYER, ev->x, ev->y, 128.0f, 0.42f);
    s->dx = ev->x2;
    s->dy = ev->y2;
    s->value = ev->value;
    vfx_spawn_burst(r, ev->x, ev->y, ev->x2, ev->y2, 7, 300.0f, 6.5f, 0.34f, PAL_SUMI_DARK, false);
    vfx_add_shake(r, 3.2f, 0.12f);
    vfx_punch_add(&r->punch, ev->x, ev->y, 0.016f, 0.22f);
    if (r->layer_callout_cd <= 0.0f) {
        r->layer_callout_cd = 1.0f;
        vfx_push_callout(r, TEXT_CALLOUT_LAYER, 0, ev->x, ev->y - 46.0f, PAL_BENGARA, false, 0.80f);
    }
}

static void draw_layer_pop(RenderState *r, const VfxScene *s, bool ground)
{
    const float u = s->age / s->life;
    const Vector2 c = {s->x, s->y};
    if (ground) {
        draw_puff(r, c, 46.0f, u, PAL_SUMI_LIGHT, 0.50f, 5, s->seed);
        return;
    }
    const float out = vfx_ease_out(u / 0.45f);
    const float a = 1.0f - u * u;
    const Vector2 n = {-s->dy, s->dx};
    /* Mallet face on the struck side, then clean speed lines the way the layer flew. */
    const Vector2 face[2] = {
        {c.x - s->dx * 18.0f + n.x * 30.0f, c.y - s->dy * 18.0f + n.y * 30.0f},
        {c.x - s->dx * 18.0f - n.x * 30.0f, c.y - s->dy * 18.0f - n.y * 30.0f},
    };
    vfx_lens(r, face[0], face[1], 13.0f * (1.0f - u), tone(PAL_SUMI_SCORCH, 0.95f * a), s->seed);
    for (int k = -2; k <= 2; ++k) {
        const float off = (float)k * 9.0f;
        const float luck = vfx_seed_f01(s->seed, (uint32_t)(k + 2));
        const float reach = s->radius * (0.55f + 0.70f * luck) * out;
        const float lag = s->radius * 0.62f * vfx_ease_in_out(u) + 26.0f * luck * out;
        const Vector2 from = {c.x + s->dx * lag + n.x * off, c.y + s->dy * lag + n.y * off};
        const Vector2 to = {c.x + s->dx * (reach + 12.0f) + n.x * off,
                            c.y + s->dy * (reach + 12.0f) + n.y * off};
        vfx_lens(r, from, to, (k & 1) != 0 ? 3.0f : 5.0f,
                 tone((k & 1) != 0 ? PAL_BENGARA : PAL_SUMI_DARK, 0.90f * a),
                 s->seed + 3u + (uint32_t)(k + 2));
    }
}

static void consume_treasure(RenderState *r, const GameEvent *ev)
{
    VfxScene *s = vfx_push_scene(r, VFX_SCENE_TREASURE, ev->x, ev->y, 74.0f,
                                 ev->value == (int32_t)TREASURE_EV_CAUGHT ? 1.10f : 0.75f);
    s->value = ev->value;
    if (ev->value == (int32_t)TREASURE_EV_CAUGHT) {
        vfx_spawn_flecks(r, ev->x, ev->y, 44, 460.0f, 1.50f);
        vfx_push_callout(r, TEXT_CALLOUT_TREASURE, 0, ev->x, ev->y - 54.0f, PAL_KIN, true, 1.30f);
        vfx_punch_add(&r->punch, ev->x, ev->y, 0.032f, 0.50f);
        vfx_add_shake(r, 4.0f, 0.18f);
    } else if (ev->value == (int32_t)TREASURE_EV_APPEAR) {
        vfx_spawn_flecks(r, ev->x, ev->y, 12, 210.0f, 0.90f);
    } else {
        vfx_push_callout(r, TEXT_CALLOUT_TREASURE_ESCAPED, 0, ev->x, ev->y - 40.0f, PAL_SUMI_HEAVY,
                         false, 1.10f);
    }
}

static void draw_treasure(RenderState *r, const VfxScene *s, bool ground)
{
    const float u = s->age / s->life;
    const Vector2 c = {s->x, s->y};
    const bool caught = s->value == (int32_t)TREASURE_EV_CAUGHT;
    if (ground) {
        /* The tanuki comes and goes in a puff of smoke. */
        draw_puff(r, c, s->radius * (caught ? 1.2f : 1.0f), u, PAL_SUMI_CLEAR, 0.95f, 8, s->seed);
        draw_puff(r, c, s->radius * 0.6f, u, PAL_SUMI_LIGHT, 0.45f, 5, s->seed + 20u);
        return;
    }
    if (s->value == (int32_t)TREASURE_EV_ESCAPED) {
        const float sway = sinf(s->age * 7.0f);
        ink_teardrop(r, (Vector2){c.x + 16.0f * sway, c.y - 22.0f + 46.0f * u},
                     (Vector2){cosf(sway), 0.6f}, 12.0f, 8.0f,
                     pal_color_alpha(PAL_SUMI_HEAVY, 0.9f * (1.0f - u)));
        return;
    }
    const float a = 1.0f - vfx_ease_in_out(u);
    const float out = vfx_ease_out(u / 0.4f);
    const float flare = 1.0f - vfx_ease_in(s->age / 0.30f);
    const VfxSplat gold = {.rad = s->radius * (caught ? 1.55f : 0.70f),
                           .spikes = 14,
                           .grow = vfx_ease_out(s->age / 0.12f),
                           .seed = s->seed};
    if (flare > 0.01f) {
        vfx_splat(r, c, &gold, PAL_KIN, 0.92f * flare);
        const VfxSplat core = {
            .rad = gold.rad * 0.52f, .spikes = 11, .grow = gold.grow, .seed = s->seed + 2u};
        vfx_splat(r, c, &core, PAL_GOFUN, 0.95f * flare);
    }
    draw_rays(r, c, s->radius * (0.4f + 1.3f * vfx_ease_in_out(u)),
              s->radius * (caught ? 2.6f : 1.2f) * (0.3f + 0.7f * out), caught ? 12 : 6,
              caught ? 6.0f : 3.6f, PAL_KIN, PAL_KIN_HOT, 0.95f * a, s->seed);
}

/* ---- 幕の仕掛け ---- */

static void consume_torii(RenderState *r, const GameEvent *ev)
{
    VfxScene *s = vfx_push_scene(r, VFX_SCENE_TORII, ev->x, ev->y, 54.0f, 0.62f);
    s->dx = ev->x2;
    s->dy = ev->y2;
    vfx_spawn_flecks(r, ev->x, ev->y, 7, 170.0f, 0.70f);
    vfx_punch_add(&r->punch, ev->x, ev->y, 0.012f, 0.22f);
    if (r->torii_callout_cd <= 0.0f) {
        r->torii_callout_cd = 1.4f;
        vfx_push_callout(r, TEXT_CALLOUT_TORII, 0, ev->x, ev->y - 66.0f, PAL_KIN, false, 0.85f);
    }
}

static void draw_torii(RenderState *r, const VfxScene *s, bool ground)
{
    if (ground) {
        return;
    }
    const float u = s->age / s->life;
    const float a = 1.0f - vfx_ease_in_out((u - 0.30f) / 0.70f);
    const float k = s->radius * (0.62f + 0.42f * vfx_ease_out_back(u / 0.32f) + 0.12f * u);
    const Vector2 c = {s->x, s->y};
    const float in = vfx_ease_out(u / 0.16f);
    const Vector2 cap[3] = {{c.x - k * 1.12f, c.y - k * 0.92f},
                            {c.x, c.y - k * 0.70f},
                            {c.x + k * 1.12f, c.y - k * 0.94f}};
    const Vector2 beam[2] = {{c.x - k * 0.84f, c.y - k * 0.34f},
                             {c.x + k * 0.86f, c.y - k * 0.35f}};
    const Vector2 left[2] = {{c.x - k * 0.58f, c.y - k * 0.66f},
                             {c.x - k * 0.70f, c.y + k * 0.95f}};
    const Vector2 right[2] = {{c.x + k * 0.58f, c.y - k * 0.66f},
                              {c.x + k * 0.70f, c.y + k * 0.95f}};
    const struct {
        const Vector2 *pts;
        int n;
        float w;
    } parts[4] = {{cap, 3, 12.0f}, {beam, 2, 6.5f}, {left, 2, 8.5f}, {right, 2, 8.5f}};
    for (int i = 0; i < 4; ++i) {
        const BrushProfile gold =
            brush(parts[i].w, 0.32f, 0.16f, 0.22f, 0.25f, s->seed + (uint32_t)i);
        BrushProfile under = gold;
        under.w_max += 4.5f;
        ink_stroke(r, parts[i].pts, parts[i].n, under, tone(PAL_SUMI_SCORCH, 0.70f * a), in);
        ink_stroke(r, parts[i].pts, parts[i].n, gold, tone(PAL_KIN, 0.96f * a), in);
        ink_stroke(r, parts[i].pts, parts[i].n,
                   brush(parts[i].w * 0.30f, 0.35f, 0.2f, 0.3f, 0.0f, s->seed + 5u + (uint32_t)i),
                   tone(PAL_GOFUN, 0.90f * a), in);
    }
    const float run = 150.0f * vfx_ease_out(u);
    vfx_lens(r, (Vector2){c.x + s->dx * (run - 90.0f), c.y + s->dy * (run - 90.0f)},
             (Vector2){c.x + s->dx * (run + 90.0f), c.y + s->dy * (run + 90.0f)}, 7.0f * (1.0f - u),
             tone(PAL_KIN_HOT, 0.95f * a), s->seed + 12u);
}

static void consume_shishiodoshi(RenderState *r, const GameEvent *ev)
{
    VfxScene *s = vfx_push_scene(r, VFX_SCENE_SHISHIODOSHI, ev->x, ev->y, 360.0f, 0.85f);
    s->dx = ev->x2;
    s->dy = ev->y2;
    vfx_spawn_burst(r, ev->x, ev->y, ev->x2, ev->y2, 14, 420.0f, 8.5f, 0.55f, PAL_SUMI_DARK, true);
    vfx_add_shake(r, 3.5f, 0.14f);
    vfx_punch_add(&r->punch, ev->x, ev->y, 0.014f, 0.30f);
    vfx_push_callout(r, TEXT_CALLOUT_SHISHIODOSHI, 0, ev->x, ev->y - 60.0f, PAL_SUMI_SCORCH, false,
                     0.90f);
}

static void draw_shishiodoshi(RenderState *r, const VfxScene *s, bool ground)
{
    const float u = s->age / s->life;
    const Vector2 c = {s->x, s->y};
    const Vector2 n = {-s->dy, s->dx};
    if (ground) {
        const float run = vfx_ease_out(u / 0.45f);
        const float a = 1.0f - vfx_ease_in_out((u - 0.25f) / 0.75f);
        static const float k_w[4] = {30.0f, 17.0f, 17.0f, 8.0f};
        for (int k = 0; k < 4; ++k) {
            const float off = (float)((k + 1) / 2) * ((k & 1) != 0 ? 22.0f : -22.0f);
            const float reach = s->radius * (1.0f - 0.13f * (float)k) * run;
            Vector2 pts[6];
            for (int j = 0; j < 6; ++j) {
                const float ju = (float)j / 5.0f;
                const float wave = sinf(ju * 5.6f + (float)k * 1.3f - s->age * 9.0f) * 13.0f * ju;
                const float spread = off * (0.35f + 0.9f * ju) + wave;
                pts[j] = (Vector2){c.x + s->dx * reach * ju + n.x * spread,
                                   c.y + s->dy * reach * ju + n.y * spread};
            }
            ink_stroke(
                r, pts, 6,
                brush(k_w[k] * (1.0f - 0.4f * u), 0.2f, 0.06f, 0.45f, 0.75f, s->seed + (uint32_t)k),
                tone(k == 3 ? PAL_SUMI_LIGHT : PAL_SUMI_DARK, 0.80f * a), 1.0f);
        }
        return;
    }
    /* 「カコン」: two dry knocks ringing off the bamboo. */
    for (int k = 0; k < 2; ++k) {
        const float ku = ink_clampf((s->age - 0.05f * (float)k) / 0.30f, 0.0f, 1.0f);
        ink_arc_stroke(r, c, 20.0f + 34.0f * vfx_ease_out(ku) + 10.0f * (float)k, 3.5f, 5.9f,
                       brush(6.0f * (1.0f - ku) + 1.2f, 0.15f, 0.35f, 0.35f, 0.2f,
                             s->seed + 10u + (uint32_t)k),
                       tone(PAL_SUMI_SCORCH, 0.92f * (1.0f - ku)));
    }
}

static void consume_trinity(RenderState *r, const GameState *g, const GameEvent *ev)
{
    VfxScene *s = vfx_push_scene(r, VFX_SCENE_TRINITY, ev->x, ev->y, 210.0f, 1.10f);
    s->value = ev->value;
    for (uint32_t i = 0; i < g->ecs.high_water && s->path_n < 3; ++i) {
        const EntityId id = {.index = i, .gen = g->ecs.gen[i]};
        const GimmickComp *gim = g->ecs.alive[i] ? game_gimmick(g, id) : NULL;
        const TransformComp *tr = game_transform(g, id);
        if (gim != NULL && tr != NULL && gim->kind == (int32_t)GIMMICK_SPIRIT_PILLAR) {
            s->path[s->path_n++] = (GameVec2){tr->x, tr->y};
        }
    }
    if (s->path_n < 3) {
        for (int k = 0; k < 3; ++k) {
            const Vector2 p =
                polar((Vector2){ev->x, ev->y}, -1.5708f + (float)k * k_two_pi / 3.0f, s->radius);
            s->path[k] = (GameVec2){p.x, p.y};
        }
        s->path_n = 3;
    }
    (void)vfx_reserve_major(r, s);
    const PaletteId hot = ev->value == (int32_t)GIMMICK_ELEM_STORM ? PAL_AO_HOT : PAL_SHU_HOT;
    for (int k = 0; k < 3; ++k) {
        vfx_spawn_burst(r, s->path[k].x, s->path[k].y, 0.0f, 0.0f, 6, 200.0f, 6.0f, 0.45f, hot,
                        false);
    }
    vfx_push_callout(r, TEXT_CALLOUT_TRINITY, 0, ev->x, ev->y - 60.0f, PAL_KIN, true, 1.30f);
    vfx_add_shake(r, 7.0f, 0.30f);
    vfx_add_flash(r, 0.05f);
    vfx_punch_add(&r->punch, ev->x, ev->y, 0.034f, 0.46f);
}

static void draw_trinity(RenderState *r, const VfxScene *s, bool ground)
{
    const float u = s->age / s->life;
    const bool storm = s->value == (int32_t)GIMMICK_ELEM_STORM;
    const PaletteId base = storm ? PAL_AO : PAL_SHU;
    const PaletteId hot = storm ? PAL_AO_HOT : PAL_SHU_HOT;
    const float a = 1.0f - vfx_ease_in_out((u - 0.35f) / 0.65f);
    const Vector2 c = {(s->path[0].x + s->path[1].x + s->path[2].x) / 3.0f,
                       (s->path[0].y + s->path[1].y + s->path[2].y) / 3.0f};
    if (ground) {
        const float fill = vfx_pulse((s->age - 0.16f) / 0.80f, 0.10f);
        if (s->age > 0.16f) {
            const Vector2 tri[3] = {{s->path[0].x, s->path[0].y},
                                    {s->path[1].x, s->path[1].y},
                                    {s->path[2].x, s->path[2].y}};
            ink_fill_poly(r, tri, 3, pal_color_alpha(base, 0.26f * fill));
            const VfxSplat flare = {.rad = 210.0f,
                                    .spikes = 16,
                                    .grow = vfx_ease_out((s->age - 0.16f) / 0.22f),
                                    .seed = s->seed};
            vfx_splat(r, c, &flare, base, 0.42f * fill);
            vfx_splat(
                r, c,
                &(VfxSplat){.rad = 120.0f, .spikes = 13, .grow = flare.grow, .seed = s->seed + 1u},
                hot, 0.55f * fill);
        }
        return;
    }
    for (int k = 0; k < 3; ++k) {
        const GameVec2 p = s->path[k];
        const GameVec2 q = s->path[(k + 1) % 3];
        const float reveal = vfx_ease_out((s->age - 0.05f * (float)k) / 0.12f);
        /* Each side overshoots its corner, the way three quick strokes cross on paper. */
        const float ex = (q.x - p.x) * 0.07f;
        const float ey = (q.y - p.y) * 0.07f;
        const Vector2 edge[3] = {{p.x - ex, p.y - ey},
                                 {(p.x + q.x) * 0.5f - ey * 0.30f, (p.y + q.y) * 0.5f + ex * 0.30f},
                                 {q.x + ex, q.y + ey}};
        ink_stroke(r, edge, 3, brush(18.0f, 0.10f, 0.08f, 0.40f, 0.8f, s->seed + (uint32_t)k),
                   tone(PAL_SUMI_SCORCH, 0.85f * a), reveal);
        ink_stroke(r, edge, 3, brush(9.0f, 0.12f, 0.10f, 0.40f, 0.4f, s->seed + 4u + (uint32_t)k),
                   tone(base, 0.95f * a), reveal);
        ink_stroke(r, edge, 3, brush(3.4f, 0.2f, 0.12f, 0.35f, 0.0f, s->seed + 8u + (uint32_t)k),
                   tone(hot, 0.98f * a), reveal);
        ink_arc_stroke(r, (Vector2){p.x, p.y}, 30.0f + 22.0f * vfx_ease_out(u), (float)k,
                       (float)k + 5.3f, brush(5.5f, 0.2f, 0.15f, 0.35f, 0.3f, s->seed + 12u),
                       tone(PAL_KIN, 0.90f * a));
    }
}

static void consume_wall(RenderState *r, const GameEvent *ev)
{
    const bool sudden = ev->value == (int32_t)WALL_EV_RISE || ev->value == (int32_t)WALL_EV_CRUMBLE;
    VfxScene *s = vfx_push_scene(r, VFX_SCENE_WALL, ev->x, ev->y, fmaxf(ev->x2, 30.0f),
                                 sudden ? 0.75f : 0.55f);
    s->dx = ev->x2;
    s->dy = ev->y2;
    s->value = ev->value;
    if (ev->value == (int32_t)WALL_EV_RISE) {
        vfx_add_shake(r, 3.6f, 0.18f);
    } else if (ev->value == (int32_t)WALL_EV_CRUMBLE) {
        vfx_add_shake(r, 5.0f, 0.24f);
        vfx_punch_add(&r->punch, ev->x, ev->y, 0.022f, 0.34f);
        for (int side = -1; side <= 1; ++side) {
            vfx_spawn_burst(r, ev->x + ev->x2 * 0.6f * (float)side, ev->y, 0.35f * (float)side,
                            -1.0f, 5, 260.0f, 10.0f, 0.60f, PAL_SUMI_HEAVY, false);
        }
    }
}

/* Dust along the foot of the wall. The wall itself, its cracks and its warning are drawn with the
 * yokai; this is only what it does to the air and the paper. */
static void draw_wall(RenderState *r, const VfxScene *s, bool ground)
{
    const float u = s->age / s->life;
    const Vector2 foot = {s->x, s->y + s->dy};
    if (ground) {
        const float strength = s->value == (int32_t)WALL_EV_TELEGRAPH ? 0.30f : 0.62f;
        for (int k = -1; k <= 1; ++k) {
            draw_puff(r, (Vector2){foot.x + s->dx * 0.72f * (float)k, foot.y}, 34.0f, u,
                      k == 0 ? PAL_SUMI_LIGHT : PAL_SUMI_CLEAR, strength, 4,
                      s->seed + 10u * (uint32_t)(k + 1));
        }
        return;
    }
    if (s->value == (int32_t)WALL_EV_CRUMBLE) {
        vfx_splat(r, (Vector2){s->x, s->y},
                  &(VfxSplat){.rad = s->dx * 1.5f,
                              .spikes = 14,
                              .grow = vfx_ease_out(u / 0.18f),
                              .seed = s->seed},
                  PAL_SUMI_HEAVY, 0.70f * (1.0f - vfx_ease_in_out(u / 0.6f)));
    }
}

/* ---- ボス ---- */

static void draw_boss_death(RenderState *r, const VfxScene *s, bool ground)
{
    const VfxBossDeathPose bp = vfx_boss_death_pose(s->age);
    const Vector2 c = {s->x, s->y};
    if (ground) {
        const float a = 0.88f * (1.0f - vfx_ease_in_out(bp.burst * 1.4f));
        const float rad = s->radius * (0.50f + 1.25f * bp.bloom + 0.60f * vfx_ease_out(bp.burst));
        vfx_soft(r, c, rad * 1.25f, rad, PAL_SUMI_SCORCH, a * bp.bloom);
        vfx_splat(r, c,
                  &(VfxSplat){.rad = s->radius * 1.35f,
                              .spikes = 17,
                              .grow = 0.75f * bp.bloom + 0.35f * vfx_ease_out(bp.burst / 0.3f),
                              .seed = s->seed},
                  PAL_SUMI_SCORCH, a * 0.90f);
        /* Fingers of ink feeling their way across the paper. */
        for (int k = 0; k < 11; ++k) {
            const uint32_t kk = (uint32_t)k;
            const float ang = k_two_pi * ((float)k + 0.7f * vfx_seed_f01(s->seed, kk)) / 11.0f;
            const float reach =
                s->radius * (0.9f + 0.9f * vfx_seed_f01(s->seed, kk + 12u)) * bp.bloom;
            const float curl = (vfx_seed_f01(s->seed, kk + 24u) - 0.5f) * 0.9f;
            const Vector2 pts[4] = {
                polar(c, ang, 18.0f),
                polar(c, ang + curl * 0.3f, 18.0f + reach * 0.4f),
                polar(c, ang + curl * 0.2f, 18.0f + reach * 0.75f),
                polar(c, ang + curl, 18.0f + reach),
            };
            ink_stroke(r, pts, 4, brush(17.0f, 0.10f, 0.05f, 0.45f, 0.4f, s->seed + kk),
                       tone(PAL_SUMI_SCORCH, a), 1.0f);
        }
        return;
    }
    if (bp.burst <= 0.0f) {
        return;
    }
    const float out = vfx_ease_out(bp.burst / 0.26f);
    const float a = 1.0f - vfx_ease_in_out(bp.burst);
    const float flash = 1.0f - vfx_ease_in(bp.burst / 0.26f);
    if (flash > 0.01f) {
        const VfxSplat black = {.rad = 330.0f, .spikes = 18, .grow = out, .seed = s->seed + 3u};
        const VfxSplat gold = {.rad = 230.0f, .spikes = 16, .grow = out, .seed = s->seed + 3u};
        const VfxSplat white = {.rad = 150.0f, .spikes = 13, .grow = out, .seed = s->seed + 4u};
        vfx_splat(r, c, &black, PAL_SUMI_SCORCH, 0.95f * flash);
        vfx_splat(r, c, &gold, PAL_KIN, 0.95f * flash);
        vfx_splat(r, c, &white, PAL_GOFUN, 0.98f * flash);
    }
    draw_rays(r, c, 60.0f + 430.0f * vfx_ease_in_out(bp.burst), 90.0f + 470.0f * out, 19,
              13.0f * (1.0f - 0.6f * bp.burst), PAL_SUMI_SCORCH, PAL_KIN, 0.95f * a, s->seed);
}

/* The boss draws the ink around it in, holds it, and throws it off in its new shape. */
static void draw_boss_phase(RenderState *r, const VfxScene *s, bool ground)
{
    const float gather = SPRITE_PHASE_SECONDS * 0.38f;
    const Vector2 c = {s->x, s->y};
    if (s->age < gather) {
        const float u = s->age / gather;
        if (ground) {
            vfx_soft(r, c, 170.0f - 50.0f * u, 140.0f - 40.0f * u, PAL_SUMI_DARK, 0.75f * u);
            return;
        }
        for (int k = 0; k < 14; ++k) {
            const uint32_t kk = (uint32_t)k;
            const float cyc = u * 1.6f + vfx_seed_f01(s->seed, kk);
            const float ph = cyc - floorf(cyc);
            const float ang =
                k_two_pi * ((float)k + 0.5f * vfx_seed_f01(s->seed, kk + 20u)) / 14.0f;
            const float far = 250.0f - 190.0f * vfx_ease_in(ph);
            vfx_lens(r, polar(c, ang, far), polar(c, ang + 0.12f, far - 26.0f - 60.0f * ph), 4.6f,
                     tone(PAL_SUMI_DARK, 0.85f * u * sinf(3.14159f * ph)), s->seed + kk);
        }
        return;
    }
    const float u = ink_clampf((s->age - gather) / 0.80f, 0.0f, 1.0f);
    if (ground) {
        vfx_splat(
            r, c,
            &(VfxSplat){
                .rad = 250.0f, .spikes = 18, .grow = vfx_ease_out(u / 0.16f), .seed = s->seed},
            PAL_SUMI_SCORCH, 0.88f * (1.0f - vfx_ease_in_out(u)));
        return;
    }
    draw_rays(r, c, 90.0f + 230.0f * vfx_ease_in_out(u), 100.0f + 260.0f * vfx_ease_out(u), 13,
              8.0f * (1.0f - 0.6f * u), PAL_SUMI_SCORCH, PAL_BENGARA, 0.92f * (1.0f - u * u),
              s->seed + 2u);
}

/* ---- dispatch ---- */

static void raise_banner(RenderState *r, TextId text, bool left, int32_t omen)
{
    if (text == TEXT_NONE) {
        return;
    }
    r->tall_banner_text = text;
    r->tall_banner_t = 0.0f;
    r->tall_banner_left = left;
    r->tall_banner_omen = omen;
}

bool vfx_scene_consume(RenderState *r, const GameState *g, const GameEvent *ev)
{
    switch (ev->type) {
    case EV_ENSO:
        consume_enso(r, g, ev);
        return true;
    case EV_DEFLECT:
        consume_just(r, g, ev);
        return true;
    case EV_BLAST:
        consume_blast(r, ev);
        return true;
    case EV_ENEMY_GUARD:
        consume_guard(r, ev);
        return true;
    case EV_LAYER_POP:
        consume_layer_pop(r, ev);
        return true;
    case EV_TREASURE:
        consume_treasure(r, ev);
        return true;
    case EV_TORII_BLESS:
        consume_torii(r, ev);
        return true;
    case EV_SHISHIODOSHI:
        consume_shishiodoshi(r, ev);
        return true;
    case EV_PILLAR_TRINITY:
        consume_trinity(r, g, ev);
        return true;
    case EV_FORMATION:
        /* On the side the foes do not come from, so the name never covers them. */
        raise_banner(r, text_formation_name((FormationId)ev->value),
                     ev->x > (float)INK_SCREEN_W * 0.5f, -1);
        return true;
    case EV_OMEN_PICK:
        raise_banner(r, text_omen_name((OmenId)ev->value), false, ev->value);
        return true;
    case EV_OUGI:
        vfx_ougi_consume(r, g, ev);
        return true;
    case EV_WALL:
        consume_wall(r, ev);
        return true;
    default:
        return false;
    }
}

static void follow_boss(const RenderState *r, VfxScene *s)
{
    for (int i = 0; i < ECS_MAX_ENTITIES; ++i) {
        const CharAnim *a = &r->anim[i];
        const bool intruder = (a->en.elite_flags & ENEMY_FLAG_INTRUDER_BOSS) != 0u;
        if (a->live && game_is_boss_enemy(a->def_id) && intruder == (s->value != 0)) {
            s->x = a->tr.x;
            s->y = a->tr.y;
            return;
        }
    }
}

bool vfx_scene_is_major(const VfxScene *s)
{
    switch ((VfxSceneKind)s->kind) {
    case VFX_SCENE_ENSO:
        return vfx_enso_style(s->value).tier >= 3;
    case VFX_SCENE_TRINITY:
    case VFX_SCENE_BOSS_DEATH:
    case VFX_SCENE_BOSS_PHASE:
        return true;
    case VFX_SCENE_OUGI:
        return s->value >= (int32_t)OUGI_RAIJIN_CALL && s->value != (int32_t)OUGI_TENGU_HAIL &&
               s->value != (int32_t)OUGI_WALKING_TYPHOON;
    default:
        return false;
    }
}

/* Strokes last about half a second and leave their sparks behind, so cutting the oldest one short
 * is barely seen, while a dropped set piece would be missed. */
static bool retire_oldest_major_stroke(RenderState *r)
{
    VfxStroke *oldest = NULL;
    for (int i = 0; i < RENDER_MAX_STROKES; ++i) {
        VfxStroke *k = &r->strokes[i];
        const bool major =
            k->kind == (int32_t)VFX_STROKE_THUNDERBURST || k->kind == (int32_t)VFX_STROKE_CATACLYSM;
        if (k->active && major && (oldest == NULL || k->age > oldest->age)) {
            oldest = k;
        }
    }
    if (oldest == NULL) {
        return false;
    }
    oldest->active = false;
    --r->major_fx_active;
    return true;
}

bool vfx_reserve_major(RenderState *r, VfxScene *s)
{
    if (!vfx_scene_is_major(s)) {
        return true;
    }
    if (r->major_fx_active >= VFX_MAX_MAJOR && !retire_oldest_major_stroke(r)) {
        s->active = false;
        return false;
    }
    ++r->major_fx_active;
    return true;
}

static void fire_cues(RenderState *r, VfxScene *s)
{
    if (s->kind == (int32_t)VFX_SCENE_ENSO && s->stage == 0 && s->age >= 0.06f) {
        s->stage = 1;
        const Vector2 c = loop_centre(s);
        const float d = fmaxf(1.0f, hypotf(s->path[0].x - c.x, s->path[0].y - c.y));
        vfx_spawn_splash(
            r, s->path[0].x, s->path[0].y, (s->path[0].x - c.x) / d, (s->path[0].y - c.y) / d,
            46.0f + 8.0f * (float)vfx_enso_style(s->value).tier, 4, 6, PAL_SUMI_SCORCH);
    } else if (s->kind == (int32_t)VFX_SCENE_BOSS_DEATH && s->stage == 0 &&
               s->age >= VFX_BOSS_DEATH_BURST_SECONDS) {
        s->stage = 1;
        vfx_spawn_burst(r, s->x, s->y, 0.0f, 0.0f, 26, 620.0f, 14.0f, 0.95f, PAL_SUMI_SCORCH, true);
        vfx_spawn_flecks(r, s->x, s->y, 40, 520.0f, 1.50f);
        vfx_add_shake(r, 10.0f, 0.42f);
        vfx_add_flash(r, 0.06f);
        vfx_punch_add(&r->punch, s->x, s->y, 0.040f, 0.55f);
    } else if (s->kind == (int32_t)VFX_SCENE_BOSS_PHASE && s->stage == 0 &&
               s->age >= SPRITE_PHASE_SECONDS * 0.38f) {
        s->stage = 1;
        vfx_spawn_burst(r, s->x, s->y, 0.0f, 0.0f, 18, 420.0f, 11.0f, 0.75f, PAL_SUMI_DARK, true);
        vfx_add_shake(r, 7.0f, 0.26f);
        vfx_punch_add(&r->punch, s->x, s->y, 0.030f, 0.40f);
    }
}

void vfx_scene_update(RenderState *r, const GameState *g, float dt, float fx_dt)
{
    if (g->enso.count >= 8 && g->enso.count <= GAME_ENSO_PATH_CAP) {
        r->enso_path_n = g->enso.count;
        for (int32_t i = 0; i < g->enso.count; ++i) {
            r->enso_path[i] = g->enso.pts[(g->enso.head + i) % GAME_ENSO_PATH_CAP];
        }
    }
    for (int i = 0; i < RENDER_MAX_SCENES; ++i) {
        VfxScene *s = &r->scenes[i];
        if (!s->active) {
            continue;
        }
        /* The seal shuts inside its own hitstop, and a boss dies on its own clock. */
        const bool real_time =
            s->kind == (int32_t)VFX_SCENE_BOSS_DEATH || s->kind == (int32_t)VFX_SCENE_ENSO;
        s->age += real_time ? dt : fx_dt;
        if (s->age >= s->life) {
            s->active = false;
            continue;
        }
        fire_cues(r, s);
        if (s->kind == (int32_t)VFX_SCENE_OUGI) {
            vfx_ougi_update(r, g, s);
        } else if (s->kind == (int32_t)VFX_SCENE_BOSS_PHASE) {
            follow_boss(r, s);
        }
    }
    for (int i = 0; i < RENDER_MAX_PINS; ++i) {
        VfxPin *p = &r->pins[i];
        if (!p->active) {
            continue;
        }
        p->age += dt;
        p->active = p->age < p->life;
        const TransformComp *tr = game_transform(g, p->id);
        if (tr != NULL) {
            p->x = tr->x;
            p->y = tr->y;
        }
    }
}

void vfx_scene_draw(RenderState *r, const GameState *g, const VfxScene *s, bool ground)
{
    switch ((VfxSceneKind)s->kind) {
    case VFX_SCENE_ENSO:
        draw_enso(r, s, ground);
        break;
    case VFX_SCENE_JUST:
        draw_just(r, g, s, ground);
        break;
    case VFX_SCENE_BLAST:
        draw_blast(r, s, ground);
        break;
    case VFX_SCENE_GUARD:
        draw_guard(r, s, ground);
        break;
    case VFX_SCENE_LAYER:
        draw_layer_pop(r, s, ground);
        break;
    case VFX_SCENE_TREASURE:
        draw_treasure(r, s, ground);
        break;
    case VFX_SCENE_TORII:
        draw_torii(r, s, ground);
        break;
    case VFX_SCENE_SHISHIODOSHI:
        draw_shishiodoshi(r, s, ground);
        break;
    case VFX_SCENE_TRINITY:
        draw_trinity(r, s, ground);
        break;
    case VFX_SCENE_OUGI:
        vfx_ougi_draw(r, g, s, ground);
        break;
    case VFX_SCENE_BOSS_DEATH:
        draw_boss_death(r, s, ground);
        break;
    case VFX_SCENE_BOSS_PHASE:
        draw_boss_phase(r, s, ground);
        break;
    case VFX_SCENE_WALL:
        draw_wall(r, s, ground);
        break;
    case VFX_SCENE_COUNT:
    default:
        break;
    }
}
