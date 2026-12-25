#include "ink_prims.h"
#include "render_internal.h"
#include "vfx_internal.h"
#include "vfx_rules.h"

#include "core.h"

#include <math.h>
#include <stddef.h>

static const float k_two_pi = 6.28318530718f;

/* Arts that answer single kills, slams or shots fire many times a wave; they stay small and name
 * themselves rarely. The others are the reason the build was made and take the stage. */
static bool is_light_art(OugiId id)
{
    return id == OUGI_PHOENIX_DANCE || id == OUGI_SCORCHED_EARTH || id == OUGI_TENGU_HAIL;
}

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

static float scene_life(OugiId id, const GameEvent *ev)
{
    switch (id) {
    case OUGI_PHOENIX_DANCE:
        return 0.55f;
    case OUGI_SCORCHED_EARTH:
        return 0.50f;
    case OUGI_TENGU_HAIL:
        return 0.45f;
    case OUGI_RAIJIN_CALL:
        return 1.00f;
    case OUGI_STORM_EYE:
        return ink_clampf(isfinite(ev->y2) ? ev->y2 : 0.0f, 0.30f, 2.00f);
    case OUGI_WALKING_TYPHOON:
        return 0.80f;
    case OUGI_SELFLESS_STATE:
        return 1.50f;
    case OUGI_INK_DRAGON:
        return 1.30f;
    case OUGI_COUNT:
    default:
        return 0.0f;
    }
}

static void name_the_art(RenderState *r, OugiId id, float x, float y)
{
    if (r->ougi_callout_cd[id] > 0.0f) {
        return;
    }
    const bool light = is_light_art(id);
    r->ougi_callout_cd[id] = light ? 9.0f : 2.5f;
    vfx_push_callout(r, text_ougi_name(id), 0, x, y, PAL_KIN, !light, light ? 0.80f : 1.50f);
    const int32_t last = (r->callout_cursor + RENDER_MAX_CALLOUTS - 1) % RENDER_MAX_CALLOUTS;
    r->callouts[last].size = light ? 30.0f : (id == OUGI_INK_DRAGON ? 64.0f : 48.0f);
}

void vfx_ougi_consume(RenderState *r, const GameState *g, const GameEvent *ev)
{
    if (ev->value < 0 || ev->value >= OUGI_COUNT) {
        return;
    }
    const OugiId id = (OugiId)ev->value;
    VfxScene *s = vfx_push_scene(r, VFX_SCENE_OUGI, ev->x, ev->y, 90.0f, scene_life(id, ev));
    s->value = ev->value;
    s->dx = ev->x2;
    s->dy = ev->y2;
    float word_y = ev->y - 52.0f;
    switch (id) {
    case OUGI_PHOENIX_DANCE:
        vfx_spawn_embers(r, ev->x, ev->y, 12.0f, 7, 0.80f);
        break;
    case OUGI_SCORCHED_EARTH:
        vfx_spawn_embers(r, ev->x, ev->y, 10.0f, 5, 0.60f);
        vfx_spawn_burst(r, ev->x, ev->y, 0.0f, -1.0f, 4, 90.0f, 4.0f, 0.55f, PAL_SUMI_SCORCH,
                        false);
        break;
    case OUGI_TENGU_HAIL:
        vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 9, 330.0f, 5.6f, 0.34f, PAL_SUMI_HEAVY, false);
        break;
    case OUGI_RAIJIN_CALL:
        s->radius = 150.0f;
        word_y = ev->y + 96.0f;
        vfx_add_shake(r, 7.5f, 0.30f);
        vfx_add_flash(r, 0.05f);
        vfx_punch_add(&r->punch, ev->x, ev->y, 0.034f, 0.45f);
        break;
    case OUGI_STORM_EYE:
        s->radius = ev->x2 > 40.0f ? ev->x2 : 200.0f;
        word_y = ev->y - 90.0f;
        vfx_punch_add(&r->punch, ev->x, ev->y, 0.030f, fmaxf(0.4f, s->life));
        break;
    case OUGI_WALKING_TYPHOON:
        s->radius = 150.0f;
        vfx_add_shake(r, 3.5f, 0.24f);
        vfx_punch_add(&r->punch, ev->x, ev->y, 0.018f, 0.36f);
        break;
    case OUGI_SELFLESS_STATE:
        s->radius = 620.0f;
        vfx_punch_add(&r->punch, ev->x, ev->y, 0.020f, 0.90f);
        break;
    case OUGI_INK_DRAGON:
        /* The body crosses the whole field, so the name waits high above its lane. */
        word_y = 168.0f;
        vfx_add_shake(r, 9.0f, 0.60f);
        vfx_add_flash(r, 0.05f);
        vfx_punch_add(&r->punch, ev->x, ev->y, 0.040f, 0.90f);
        break;
    case OUGI_COUNT:
    default:
        break;
    }
    (void)vfx_reserve_major(r, s);
    name_the_art(r, id, ev->x, word_y);
    (void)g;
}

void vfx_ougi_update(RenderState *r, const GameState *g, VfxScene *s)
{
    if (s->value == (int32_t)OUGI_WALKING_TYPHOON || s->value == (int32_t)OUGI_SELFLESS_STATE) {
        s->x = g->player.cursor_x;
        s->y = g->player.cursor_y;
    } else if (s->value == (int32_t)OUGI_STORM_EYE) {
        CycloneView v;
        for (int32_t slot = 0; slot < GAME_MAX_ACTIVE_CYCLONES; ++slot) {
            if (game_cyclone_view(g, slot, &v) && hypotf(v.x - s->x, v.y - s->y) < 90.0f) {
                s->x = v.x;
                s->y = v.y;
                break;
            }
        }
    }
    (void)r;
}

/* ---- drawing ---- */

/* A wing opens on each side: longest feather on top, the rest folding under it. */
static void draw_phoenix(RenderState *r, const VfxScene *s, float u)
{
    const float a = 1.0f - vfx_ease_in_out((u - 0.25f) / 0.75f);
    const Vector2 c = {s->x, s->y - 26.0f * vfx_ease_out(u)};
    const float beat = vfx_ease_out_back(u / 0.40f);
    for (int side = -1; side <= 1; side += 2) {
        for (int k = 0; k < 4; ++k) {
            const float ku = (float)k;
            const float ang = -1.05f + 0.42f * ku + 0.55f * (1.0f - beat);
            const float len = (64.0f - 10.0f * ku) * (0.4f + 0.6f * beat);
            const Vector2 tip = {c.x + (float)side * cosf(ang) * len, c.y + sinf(ang) * len};
            vfx_flick(r, c, tip, 0.24f * (float)side, 10.0f - 1.6f * ku, tone(PAL_SHU, 0.92f * a),
                      0.25f, s->seed + (uint32_t)(k + side + 1), 1.0f);
            vfx_flick(r, c, (Vector2){c.x + (tip.x - c.x) * 0.72f, c.y + (tip.y - c.y) * 0.72f},
                      0.24f * (float)side, 4.0f, tone(PAL_SHU_HOT, 0.95f * a), 0.0f,
                      s->seed + 9u + (uint32_t)(k + side + 1), 1.0f);
        }
    }
    ink_teardrop(r, c, (Vector2){0.0f, -1.0f}, 20.0f, 13.0f, pal_color_alpha(PAL_SHU_HOT, a));
}

static void draw_scorch(RenderState *r, const VfxScene *s, float u)
{
    const float a = 1.0f - u;
    for (int k = 0; k < 5; ++k) {
        const float off = ((float)k - 2.0f) * 7.0f;
        const float h = (44.0f - 7.0f * fabsf((float)k - 2.0f)) * vfx_pulse(u, 0.22f);
        const Vector2 foot = {s->x + off, s->y + 8.0f};
        const float lean = 0.18f * sinf(s->age * 16.0f + (float)k * 1.9f);
        vfx_flick(r, foot, (Vector2){foot.x + off * 0.3f, foot.y - h - 6.0f}, lean, 9.0f,
                  tone((k & 1) != 0 ? PAL_SHU : PAL_SHU_HOT, 0.92f * a), 0.1f,
                  s->seed + (uint32_t)k, 1.0f);
    }
}

/* One sweep of the feather fan; the stones themselves are real shots drawn elsewhere. */
static void draw_hail(RenderState *r, const VfxScene *s, float u)
{
    const float a = 1.0f - u * u;
    const float sweep = vfx_ease_out(u / 0.5f);
    const float base = vfx_seed_f01(s->seed, 3u) * k_two_pi;
    for (int k = 0; k < 7; ++k) {
        const float ang = base + 2.6f * sweep * ((float)k / 6.0f);
        vfx_flick(r, polar((Vector2){s->x, s->y}, ang, 16.0f),
                  polar((Vector2){s->x, s->y}, ang + 0.10f, 58.0f + 5.0f * (float)(k & 1)), 0.10f,
                  8.5f * (1.0f - 0.5f * u),
                  tone((k & 1) != 0 ? PAL_BENGARA : PAL_SUMI_DARK, 0.9f * a), 0.45f,
                  s->seed + (uint32_t)k, 1.0f);
    }
}

static void draw_drum(RenderState *r, Vector2 c, float rad, float hit, float a, uint32_t seed)
{
    Vector2 skin[18];
    for (int k = 0; k < 18; ++k) {
        skin[k] = polar(c, (float)k * k_two_pi / 18.0f,
                        rad * (0.99f + 0.05f * vfx_seed_f01(seed, (uint32_t)k)));
    }
    ink_fill_poly(r, skin, 18, pal_color_alpha(PAL_GOFUN, 0.96f * a));
    ink_arc_stroke(r, c, rad, 0.3f, 6.2f, brush(5.0f, 0.3f, 0.1f, 0.2f, 0.2f, seed),
                   tone(PAL_SUMI_SCORCH, 0.95f * a));
    for (int k = 0; k < 3; ++k) {
        const float ang = (float)k * k_two_pi / 3.0f + hit * 1.2f;
        const Vector2 head = polar(c, ang, rad * 0.36f);
        ink_teardrop(r, head, (Vector2){-sinf(ang), cosf(ang)}, rad * 0.55f, rad * 0.46f,
                     pal_color_alpha(hit > 0.05f ? PAL_AO : PAL_SUMI_DARK, 0.95f * a));
    }
}

/* Seven drums in an arc over the storm, struck one after another as the bolts fall. */
static void draw_raijin(RenderState *r, const VfxScene *s, bool ground)
{
    const float u = s->age / s->life;
    const float a = fminf(1.0f, s->age / 0.06f) * (1.0f - vfx_ease_in_out((u - 0.45f) / 0.55f));
    const Vector2 c = {s->x, s->y - 10.0f};
    if (ground) {
        for (int k = 0; k < 6; ++k) {
            const float ang = 3.4f + 0.45f * (float)k;
            const Vector2 at = polar(c, ang, s->radius * 1.02f);
            vfx_soft(r, at, 96.0f, 62.0f, PAL_SUMI_SCORCH, 0.72f * a);
        }
        return;
    }
    for (int k = 0; k < 7; ++k) {
        const float ang = 3.30f + 0.475f * (float)k;
        const float struck = vfx_pulse((s->age - 0.05f * (float)k) / 0.22f, 0.15f) *
                             (s->age >= 0.05f * (float)k ? 1.0f : 0.0f);
        const Vector2 at = polar(c, ang, s->radius + 7.0f * struck);
        draw_drum(r, at, 23.0f + 6.0f * struck, struck, a, s->seed + 20u + (uint32_t)k);
        if (struck > 0.30f) {
            vfx_flick(r, polar(c, ang, s->radius + 26.0f), polar(c, ang, s->radius + 58.0f), 0.0f,
                      6.0f * struck, tone(PAL_AO, 0.95f * a), 0.0f, s->seed + 40u + (uint32_t)k,
                      1.0f);
        }
    }
    const float bolt = vfx_pulse(s->age / 0.34f, 0.08f);
    if (s->age < 0.34f) {
        /* The god's own strike: one trunk from the top of the scroll. */
        Vector2 pts[9];
        for (int k = 0; k < 9; ++k) {
            const float ku = (float)k / 8.0f;
            const float side = (k & 1) != 0 ? 1.0f : -1.0f;
            const float jag =
                k == 8 ? 0.0f : side * (12.0f + 34.0f * vfx_seed_f01(s->seed, (uint32_t)k));
            pts[k] = (Vector2){s->x + jag * (1.0f - 0.4f * ku), -20.0f + (s->y + 20.0f) * ku};
        }
        vfx_zigzag(r, pts, 9, 24.0f * bolt + 1.0f, tone(PAL_SUMI_SCORCH, 0.80f * bolt), s->seed);
        vfx_zigzag(r, pts, 9, 15.0f * bolt + 1.0f, tone(PAL_AO, 0.98f * bolt), s->seed);
        vfx_zigzag(r, pts, 9, 6.0f * bolt + 1.0f, tone(PAL_GOFUN, 0.98f * bolt), s->seed);
        vfx_splat(r, (Vector2){s->x, s->y},
                  &(VfxSplat){.rad = 128.0f,
                              .spikes = 15,
                              .grow = vfx_ease_out(s->age / 0.10f),
                              .seed = s->seed + 6u},
                  PAL_AO, 0.88f * bolt);
        vfx_splat(r, (Vector2){s->x, s->y},
                  &(VfxSplat){.rad = 92.0f,
                              .spikes = 13,
                              .grow = vfx_ease_out(s->age / 0.10f),
                              .seed = s->seed + 5u},
                  PAL_AO_HOT, 0.85f * bolt);
    }
}

/* Everything drains into one point; the thunderburst that follows is the simulation's own. */
static void draw_storm_eye(RenderState *r, const VfxScene *s, bool ground)
{
    const float u = ink_clampf(s->age / s->life, 0.0f, 1.0f);
    const Vector2 c = {s->x, s->y};
    if (!ground) {
        const float rad = 26.0f * (1.0f - 0.7f * vfx_ease_in(u));
        ink_arc_stroke(r, c, rad, -s->age * 14.0f, -s->age * 14.0f + 5.2f,
                       brush(4.0f + 4.0f * u, 0.25f, 0.2f, 0.35f, 0.0f, s->seed + 30u),
                       tone(PAL_AO_HOT, 0.55f + 0.40f * u));
        return;
    }
    for (int arm = 0; arm < 7; ++arm) {
        const float cyc = u * 1.9f + (float)arm * 0.143f;
        const float ph = cyc - floorf(cyc);
        const float a0 = (float)arm * k_two_pi / 7.0f + s->age * 3.2f;
        const float far = s->radius * (1.0f - 0.45f * u) * (1.0f - ph * ph);
        Vector2 pts[6];
        for (int k = 0; k < 6; ++k) {
            const float ku = (float)k / 5.0f;
            pts[k] = polar(c, a0 + 1.5f * ph + ku * 1.0f, far * (1.0f - 0.42f * ku) + 12.0f);
        }
        const float a = sinf(3.14159f * fminf(1.0f, ph * 1.05f)) * (0.55f + 0.40f * u);
        ink_stroke(r, pts, 6, brush(14.0f, 0.12f, 0.40f, 0.35f, 0.5f, s->seed + (uint32_t)arm),
                   tone(PAL_SUMI_DARK, a), 1.0f);
        ink_stroke(r, pts, 6, brush(4.6f, 0.15f, 0.40f, 0.35f, 0.0f, s->seed + 9u + (uint32_t)arm),
                   tone((arm & 1) != 0 ? PAL_AO : PAL_AO_HOT, a), 1.0f);
    }
}

/* A single outward breath: no spikes, no colour, and the field goes quiet behind it. */
static void draw_selfless(RenderState *r, const VfxScene *s, bool ground)
{
    const float u = s->age / s->life;
    const Vector2 c = {s->x, s->y};
    if (!ground) {
        return;
    }
    for (int k = 0; k < 3; ++k) {
        const float ku = ink_clampf((s->age - 0.16f * (float)k) / (s->life - 0.32f), 0.0f, 1.0f);
        if (ku <= 0.0f) {
            continue;
        }
        const float rad = 30.0f + (s->radius - 90.0f * (float)k) * vfx_ease_out(ku);
        const float a = (1.0f - ku) * (1.0f - 0.22f * (float)k);
        for (int piece = 0; piece < 4; ++piece) {
            const float a0 = (float)piece * 1.5708f + 0.5f * (float)k;
            ink_arc_stroke(r, c, rad, a0, a0 + 1.50f,
                           brush(k == 0 ? 13.0f : 6.0f, 0.22f, 0.30f, 0.30f, 0.5f,
                                 s->seed + (uint32_t)(k * 4 + piece)),
                           tone(k == 0 ? PAL_GOFUN : PAL_SUMI_LIGHT, 0.85f * a));
        }
    }
    const float still = 1.0f - vfx_ease_in_out((u - 0.5f) / 0.5f);
    ink_arc_stroke(r, c, 46.0f, 1.2f, 1.2f + 5.7f * vfx_ease_out(u / 0.30f),
                   brush(8.0f, 0.18f, 0.10f, 0.35f, 0.55f, s->seed + 20u),
                   tone(PAL_SUMI_SCORCH, 0.85f * still));
}

static void draw_typhoon_cast(RenderState *r, const VfxScene *s)
{
    const float u = s->age / s->life;
    const Vector2 c = {s->x, s->y};
    const float a = 1.0f - vfx_ease_in_out(u);
    for (int arm = 0; arm < 3; ++arm) {
        Vector2 pts[9];
        for (int k = 0; k < 9; ++k) {
            const float ku = (float)k / 8.0f;
            pts[k] = polar(c, (float)arm * k_two_pi / 3.0f + ku * 3.6f + s->age * 8.0f,
                           s->radius * (0.16f + 0.84f * ku) * (0.55f + 0.55f * vfx_ease_out(u)));
        }
        ink_stroke(r, pts, 9, brush(17.0f, 0.15f, 0.12f, 0.45f, 0.7f, s->seed + (uint32_t)arm),
                   tone(PAL_SUMI_SCORCH, 0.80f * a), vfx_ease_out(u / 0.35f));
    }
}

/* The lane the dragon is about to take: one torn stroke the width of the scroll. It reads as wind
 * before the body arrives and as its wake afterwards. */
static void draw_dragon_lane(RenderState *r, const VfxScene *s)
{
    const float u = s->age / s->life;
    const float a = 1.0f - vfx_ease_in_out((u - 0.35f) / 0.65f);
    const float head = -780.0f + 1560.0f * vfx_ease_in_out(u / 0.62f);
    const Vector2 n = {-s->dy, s->dx};
    for (int k = -1; k <= 1; ++k) {
        Vector2 pts[7];
        const float len = 620.0f - 130.0f * fabsf((float)k);
        for (int j = 0; j < 7; ++j) {
            const float along = head - len * (1.0f - (float)j / 6.0f);
            const float off = (float)k * 48.0f + 22.0f * sinf(along * 0.010f + (float)k);
            pts[j] = (Vector2){s->x + s->dx * along + n.x * off, s->y + s->dy * along + n.y * off};
        }
        ink_stroke(
            r, pts, 7,
            brush(k == 0 ? 46.0f : 15.0f, 0.10f, 0.45f, 0.18f, 0.6f, s->seed + (uint32_t)(k + 1)),
            tone(k == 0 ? PAL_SUMI_HEAVY : PAL_SUMI_LIGHT, (k == 0 ? 0.42f : 0.62f) * a), 1.0f);
    }
}

void vfx_ougi_draw(RenderState *r, const GameState *g, const VfxScene *s, bool ground)
{
    (void)g;
    const float u = ink_clampf(s->age / s->life, 0.0f, 1.0f);
    switch ((OugiId)s->value) {
    case OUGI_PHOENIX_DANCE:
        if (!ground) {
            draw_phoenix(r, s, u);
        }
        break;
    case OUGI_SCORCHED_EARTH:
        if (!ground) {
            draw_scorch(r, s, u);
        }
        break;
    case OUGI_TENGU_HAIL:
        if (!ground) {
            draw_hail(r, s, u);
        }
        break;
    case OUGI_RAIJIN_CALL:
        draw_raijin(r, s, ground);
        break;
    case OUGI_STORM_EYE:
        draw_storm_eye(r, s, ground);
        break;
    case OUGI_SELFLESS_STATE:
        draw_selfless(r, s, ground);
        break;
    case OUGI_WALKING_TYPHOON:
        if (ground) {
            draw_typhoon_cast(r, s);
        }
        break;
    case OUGI_INK_DRAGON:
        if (ground) {
            draw_dragon_lane(r, s);
        }
        break;
    case OUGI_COUNT:
    default:
        break;
    }
}

/* ---- wakes of the things an art sets loose ---- */

void vfx_ougi_track(RenderState *r, const GameState *g)
{
    if (g->phase != RUN_PHASE_PLAYING || g->hitstop_t > 0.0f) {
        return;
    }
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        if (!g->ecs.alive[i]) {
            continue;
        }
        const EntityId id = {.index = i, .gen = g->ecs.gen[i]};
        const TransformComp *tr = game_transform(g, id);
        const ProjComp *pr = game_proj(g, id);
        if (tr != NULL && pr != NULL && pr->look == PROJ_LOOK_FIREBIRD &&
            (g->ticks + i) % 4u == 0u) {
            vfx_spawn_embers(r, tr->x, tr->y, 7.0f, 1, 0.55f);
            continue;
        }
        const GimmickComp *gim = game_gimmick(g, id);
        if (tr == NULL || gim == NULL || gim->kind != (int32_t)GIMMICK_INK_DRAGON) {
            continue;
        }
        const Vector2 dir = {cosf(tr->facing), sinf(tr->facing)};
        for (int side = -1; side <= 1; side += 2) {
            vfx_spawn_burst(
                r, tr->x - dir.y * 26.0f * (float)side, tr->y + dir.x * 26.0f * (float)side,
                -dir.x - dir.y * 0.8f * (float)side, -dir.y + dir.x * 0.8f * (float)side, 1, 260.0f,
                9.0f, 0.55f, PAL_SUMI_SCORCH, false);
        }
        if (g->ticks % 5u == 0u) {
            const GameVec2 tail = game_ink_dragon_point(tr, gim, GIMMICK_DRAGON_BODY_PX * 0.72f);
            vfx_push_stroke(r, VFX_STROKE_STAIN, tail.x, tail.y, dir.x, dir.y, 40.0f, 0.95f)->pal =
                (int32_t)PAL_SUMI_DARK;
            vfx_spawn_flecks(r, tr->x, tr->y, 1, 120.0f, 0.60f);
        }
    }
}

/* The cast stroke fades in under a second, but a cyclone keeps pulling: this shows where it is. */
void vfx_ougi_draw_cyclones(RenderState *r, const GameState *g)
{
    const bool walking = game_has_ougi(g, OUGI_WALKING_TYPHOON);
    CycloneView v;
    for (int32_t slot = 0; slot < GAME_MAX_ACTIVE_CYCLONES; ++slot) {
        if (!game_cyclone_view(g, slot, &v) || v.radius_px <= 4.0f) {
            continue;
        }
        const float spin = v.ccw ? -1.0f : 1.0f;
        const float a = ink_clampf(v.life_frac * 4.0f, 0.0f, 1.0f) * (walking ? 0.62f : 0.34f);
        const int arms = walking ? 3 : 2;
        for (int arm = 0; arm < arms; ++arm) {
            Vector2 pts[8];
            const float a0 = (float)arm * k_two_pi / (float)arms + r->vfx_time * 6.0f;
            for (int k = 0; k < 8; ++k) {
                const float ku = (float)k / 7.0f;
                pts[k] = polar((Vector2){v.x, v.y}, spin * (a0 + ku * 2.7f),
                               v.radius_px * (0.92f - 0.66f * ku));
            }
            ink_stroke(r, pts, 8,
                       brush(walking ? 13.0f : 7.0f, 0.14f, 0.40f, 0.30f, 0.6f,
                             560u + (uint32_t)(slot * 3 + arm)),
                       tone(PAL_SUMI_DARK, a), 1.0f);
        }
    }
}
