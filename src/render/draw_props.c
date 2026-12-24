#include "core.h"
#include "ink_prims.h"
#include "part_rig.h"
#include "prop_rules.h"
#include "render_internal.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static const float k_prop_pi = 3.14159265359f;
static const float k_prop_two_pi = 6.28318530718f;

static float unit(float v) { return isfinite(v) ? ink_clampf(v, 0.0f, 1.0f) : 0.0f; }

static float prop_time(const GameState *g)
{
    return (float)(g->ticks % UINT64_C(216000)) / (float)INK_TICK_HZ;
}

static BrushProfile profile(float w, float entry, float exit, float dry, uint32_t seed)
{
    return (BrushProfile){
        .w_max = w, .w_min_ratio = 0.28f, .entry = entry, .exit = exit, .dry = dry, .seed = seed};
}

static InkTone ink_tone(PaletteId pal, float a) { return (InkTone){.color = pal, .alpha = a}; }

static void stroke(RenderState *r, const Vector2 *pts, int n, BrushProfile prof, InkTone tone)
{
    ink_stroke(r, pts, n, prof, tone, 1.0f);
}

static void flush_rig(RenderState *r, Rig *rig, int act)
{
    rig_draw(r, rig, 0u, act);
    rig->n = 0;
}

static bool is_hostile_shot(const GameState *g, EntityId id, const TransformComp **tr,
                            const ProjComp **pr)
{
    *pr = game_proj(g, id);
    *tr = game_transform(g, id);
    return *pr != NULL && *tr != NULL && !(*pr)->deflected && !(*tr)->dissolving;
}

/* ---- 見切りの輪 ---- */

enum { RING_BINS = 24 };

static void draw_just_ring(RenderState *r, const GameState *g, const ShrineState *sh, uint32_t seed)
{
    float bin[RING_BINS] = {0.0f};
    float peak = 0.0f;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const TransformComp *tr = NULL;
        const ProjComp *pr = NULL;
        if (!is_hostile_shot(g, id, &tr, &pr)) {
            continue;
        }
        const float dx = tr->x - sh->x;
        const float dy = tr->y - sh->y;
        const VelocityComp *vel = game_velocity(g, id);
        const bool incoming = vel == NULL || vel->vx * dx + vel->vy * dy < 0.0f;
        const float heat = incoming ? prop_ring_heat(hypotf(dx, dy)) : 0.0f;
        if (heat <= 0.02f) {
            continue;
        }
        const float a = atan2f(dy, dx);
        const int k = (int)floorf((a + k_prop_pi) / k_prop_two_pi * RING_BINS) % RING_BINS;
        bin[k] = fmaxf(bin[k], heat);
        peak = fmaxf(peak, heat);
    }

    /* 普段は欠けた淡墨の弧だけ。閉じた円にすると、囲む技の円相と紛れる */
    static const float arc[5][2] = {
        {-2.85f, -1.95f}, {-1.62f, -0.70f}, {-0.36f, 0.62f}, {0.98f, 1.70f}, {2.02f, 3.02f}};
    const Vector2 c = {sh->x, sh->y};
    const float rest = 0.20f + 0.16f * peak;
    for (int i = 0; i < 5; ++i) {
        ink_arc_stroke(r, c, GAME_JUST_RING_PX, arc[i][0], arc[i][1],
                       profile(2.6f, 0.30f, 0.42f, 0.55f, seed + (uint32_t)i),
                       ink_tone(PAL_SUMI_HEAVY, rest));
    }
    for (int k = 0; k < RING_BINS; ++k) {
        if (bin[k] <= 0.0f) {
            continue;
        }
        const float a = ((float)k + 0.5f) / RING_BINS * k_prop_two_pi - k_prop_pi;
        const float half = 0.16f + 0.12f * bin[k];
        ink_arc_stroke(r, c, GAME_JUST_RING_PX, a - half, a + half,
                       profile(2.4f + 3.2f * bin[k], 0.35f, 0.35f, 0.10f, seed + 40u + (uint32_t)k),
                       ink_tone(PAL_KIN, 0.92f * bin[k]));
        if (bin[k] > 0.6f) {
            ink_arc_stroke(r, c, GAME_JUST_RING_PX, a - half * 0.7f, a + half * 0.7f,
                           profile(2.0f, 0.35f, 0.35f, 0.0f, seed + 70u + (uint32_t)k),
                           ink_tone(PAL_KIN_HOT, (bin[k] - 0.6f) * 2.4f));
        }
    }
}

/* ---- 鹿威し ---- */

static void draw_shishiodoshi(RenderState *r, const GameState *g, const TransformComp *tr,
                              const GimmickComp *gim, uint32_t seed, int act)
{
    const float t = prop_time(g);
    const PropShishi pose = prop_shishi_pose(gim, t);
    const float side = cosf(tr->facing) < 0.0f ? -1.0f : 1.0f;
    const Aff base = aff(tr->x, tr->y, 0.0f, side, 1.0f);
    const Aff tube = aff_mul(base, aff(0.0f, 0.0f, pose.tilt, 1.0f, 1.0f));
    const float fill = unit(gim->param_a);
    Color bark = pal_white();
    if (pose.idle > 0.0f) {
        bark = pal_lerp(PAL_GOFUN, PAL_SUMI_CLEAR, 0.75f * pose.idle, 1.0f);
    }

    Rig rig = {.n = 0};
    rig_add_shadow(&rig, tr->x, tr->y + 25.0f, 34.0f, 0.30f);
    const float knock = gim->param_b > 4.75f && gim->timer <= 0.0f ? 1.5f * sinf(t * 90.0f) : 0.0f;
    rig_add(&rig, YP_BAMBOO_ROCK, aff_mul(base, aff(-27.0f, 21.0f + knock, 0.0f, 0.86f, 0.86f)),
            pal_white());
    rig_add(&rig, YP_BAMBOO_STAND, base, pal_white());
    rig_add(&rig, YP_BAMBOO, tube, bark);
    rig_draw_halo(r, &rig, 0.0f, rig_halo_color(act, 1.0f));
    rig_draw(r, &rig, seed, act);

    if (fill > 0.02f) {
        /* 割れ目に溜まる墨。閉じた尻から口へ向かって満ちる */
        const float x0 = -22.0f;
        const float x1 = x0 + 38.5f * fill;
        const float lap = 0.5f * sinf(t * 7.0f);
        const float h = 1.9f * fminf(1.0f, fill * 4.0f + 0.4f);
        const Vector2 ink[6] = {
            aff_point(tube, x0, 0.2f),     aff_point(tube, x0 + 2.0f, 0.3f - h),
            aff_point(tube, x1, 0.3f - h), aff_point(tube, x1 + 1.6f, 0.3f + lap),
            aff_point(tube, x1, 0.3f + h), aff_point(tube, x0 + 2.0f, 0.3f + h),
        };
        ink_fill_poly(r, ink, 6, pal_color_alpha(PAL_SUMI_SCORCH, 0.98f));
        const Vector2 lip[2] = {aff_point(tube, x1, 0.1f - h),
                                aff_point(tube, x1 + 0.6f, 0.5f + h)};
        stroke(r, lip, 2, profile(2.2f, 0.2f, 0.2f, 0.0f, seed + 3u),
               ink_tone(fill > 0.72f ? PAL_KIN_HOT : PAL_KIN, 0.95f));
    }

    Rig wet = {.n = 0};
    if (pose.pour > 0.01f) {
        const Vector2 m = aff_point(tube, 27.0f, 0.0f);
        const float dx = cosf(tr->facing);
        const float dy = sinf(tr->facing);
        for (int i = 0; i < 2; ++i) {
            const float reach = (i == 0 ? 64.0f : 42.0f) * pose.pour;
            const float off = i == 0 ? 0.0f : 6.0f;
            const Vector2 gush[4] = {
                m,
                {m.x + side * 8.0f, m.y + 5.0f + off},
                {m.x + dx * reach * 0.55f, m.y + 8.0f + dy * reach * 0.3f + off},
                {m.x + dx * reach, m.y + 5.0f + dy * reach + off},
            };
            stroke(r, gush, 4,
                   profile((i == 0 ? 11.0f : 6.0f) * pose.pour, 0.12f, 0.45f, 0.35f,
                           (uint32_t)(g->ticks / 4u) + (uint32_t)i),
                   ink_tone(PAL_SUMI_SCORCH, 0.95f));
        }
        for (int i = 0; i < 4; ++i) {
            const float u = fmodf(t * 3.1f + (float)i * 0.25f, 1.0f);
            rig_add(&wet, YP_DROP,
                    aff(m.x + dx * 58.0f * u + side * 3.0f, m.y - 7.0f + 26.0f * u * u - 9.0f * u,
                        -side * (1.2f + u), 1.1f, 1.1f),
                    pal_color_alpha(PAL_SUMI_DARK, pose.pour * (1.0f - u)));
        }
    } else if (gim->timer <= 0.0f && pose.idle <= 0.0f) {
        /* 口の上で渦を巻く薄い墨が、ここへ墨を注げと誘う */
        const Vector2 m = aff_point(tube, 29.0f, -3.0f);
        const float call = 0.30f + 0.12f * sinf(t * 2.6f);
        rig_add(&wet, YP_SWIRL, aff(m.x, m.y - 13.0f, -side * t * 1.8f, 1.15f, 1.15f),
                pal_color_alpha(PAL_SUMI_DARK, call * (1.0f - 0.6f * fill)));
        if (fill > 0.72f) {
            const float u = fmodf(t * 2.2f, 1.0f);
            rig_add(&wet, YP_DROP, aff(m.x, m.y + 4.0f + 22.0f * u * u, 0.0f, 0.9f, 0.9f),
                    pal_color_alpha(PAL_SUMI_DARK, 1.0f - u));
        }
    }
    flush_rig(r, &wet, act);
}

/* ---- 鳥居の神域 ---- */

static float gate_interest(const GameState *g, const TransformComp *tr)
{
    float best = 0.0f;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const ProjComp *pr = game_proj(g, id);
        const TransformComp *ptr = game_transform(g, id);
        const VelocityComp *vel = game_velocity(g, id);
        if (pr == NULL || ptr == NULL || vel == NULL || !pr->deflected || pr->blessed ||
            (tr->x - ptr->x) * vel->vx <= 0.0f) {
            continue;
        }
        best = fmaxf(best, 1.0f - hypotf(tr->x - ptr->x, tr->y - ptr->y) / 420.0f);
    }
    return unit(best);
}

static void draw_torii_gate(RenderState *r, const GameState *g, const TransformComp *tr,
                            const GimmickComp *gim, uint32_t seed, int act)
{
    const float t = prop_time(g);
    const float flash = unit(gim->timer / GIMMICK_TORII_GLOW_S);
    const float want = gate_interest(g, tr);
    const float half = tr->radius > 8.0f ? tr->radius : 32.0f;
    const float breath = 0.5f + 0.5f * sinf(t * 1.9f + tr->x);
    const float glow = 0.26f + 0.08f * breath + 0.30f * want + 0.55f * flash;
    Rig rig = {.n = 0};
    rig_add(&rig, YP_SOFT, aff(tr->x, tr->y, 0.0f, 1.9f + 1.6f * flash, half * 1.18f / 15.0f),
            pal_color_alpha(PAL_KIN_HOT, glow));
    rig_add(&rig, YP_SOFT, aff(tr->x, tr->y, 0.0f, 0.75f, half * 0.95f / 15.0f),
            pal_color_alpha(PAL_GOFUN, unit(0.30f + 0.5f * want + 0.6f * flash)));
    /* 柱の間に張った紙垂。くぐる的の広さを示す */
    for (int i = 0; i < 3; ++i) {
        const float y = tr->y + ((float)i - 1.0f) * half * 0.46f;
        const float blow =
            0.20f * sinf(t * 2.7f + (float)i * 1.3f) + 1.1f * flash * sinf(t * 23.0f + (float)i);
        rig_add(&rig, YP_SHIDE, aff(tr->x - 1.0f, y - 5.0f, blow, 0.58f, 0.58f),
                rig_alpha(0.72f + 0.28f * want));
    }
    for (int i = 0; i < 4; ++i) {
        const float u = fmodf(t * 0.31f + (float)i * 0.25f, 1.0f);
        const float s = 0.16f + 0.10f * sinf(u * k_prop_pi);
        rig_add(&rig, YP_SPARK,
                aff(tr->x + 9.0f * sinf(u * 7.0f + (float)i * 2.0f),
                    tr->y + half * (0.9f - 1.8f * u), u * 3.0f, s, s),
                pal_color_alpha(PAL_KIN, (0.55f + 0.45f * want) * sinf(u * k_prop_pi)));
    }
    flush_rig(r, &rig, act);
    const Vector2 rope[4] = {{tr->x, tr->y - half + 6.0f},
                             {tr->x + 1.6f, tr->y - half * 0.35f},
                             {tr->x - 1.4f, tr->y + half * 0.35f},
                             {tr->x, tr->y + half - 6.0f}};
    stroke(r, rope, 4, profile(2.2f, 0.12f, 0.12f, 0.2f, seed + 5u),
           ink_tone(PAL_KIN, 0.55f + 0.40f * fmaxf(want, flash)));
    if (flash > 0.01f) {
        const float grow = half * (0.9f + 1.5f * (1.0f - flash));
        for (int s = -1; s <= 1; s += 2) {
            const float mid = s > 0 ? 0.0f : k_prop_pi;
            ink_arc_stroke(
                r, (Vector2){tr->x, tr->y}, grow, mid - 0.95f, mid + 0.80f,
                profile(5.0f * flash + 1.5f, 0.3f, 0.5f, 0.3f, seed + 9u + (uint32_t)(s + 1)),
                ink_tone(PAL_KIN, 0.95f * flash));
        }
    }
}

/* ---- 三柱結界 ---- */

static void bond_line(RenderState *r, Vector2 a, Vector2 b, PaletteId outer, PaletteId hot,
                      float power, float t, uint32_t seed)
{
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float d = hypotf(dx, dy);
    if (d < 60.0f) {
        return;
    }
    const float ux = dx / d;
    const float uy = dy / d;
    Vector2 pts[7];
    for (int i = 0; i < 7; ++i) {
        const float s = (float)i / 6.0f;
        const float along = 24.0f + (d - 48.0f) * s;
        const float sway =
            sinf(s * k_prop_pi) * (3.0f + 5.0f * power) * sinf(t * 3.2f + s * 9.0f + (float)seed);
        pts[i] = (Vector2){a.x + ux * along - uy * sway, a.y + uy * along + ux * sway};
    }
    stroke(r, pts, 7, profile(1.8f + 2.8f * power, 0.12f, 0.12f, 0.30f, seed),
           ink_tone(outer, 0.34f + 0.56f * power));
    stroke(r, pts, 7, profile(1.3f + 0.8f * power, 0.12f, 0.12f, 0.0f, seed + 1u),
           ink_tone(hot, 0.20f + 0.75f * power));
}

static void draw_pillar_bond(RenderState *r, const GameState *g, int act)
{
    static const GimmickElemKind k_elem[2] = {GIMMICK_ELEM_FIRE, GIMMICK_ELEM_STORM};
    const float t = prop_time(g);
    for (int e = 0; e < 2; ++e) {
        GameVec2 lit[3];
        const int32_t n = prop_lit_pillars(g, k_elem[e], lit, 3);
        if (n < 2) {
            continue;
        }
        const PaletteId outer = e == 0 ? PAL_SHU : PAL_AO;
        const PaletteId hot = e == 0 ? PAL_SHU_HOT : PAL_AO_HOT;
        const float power = n == 3 ? 1.0f : 0.40f;
        Rig beads = {.n = 0};
        for (int i = 0; i < (n == 3 ? 3 : 1); ++i) {
            const Vector2 a = {lit[i].x, lit[i].y};
            const Vector2 b = {lit[(i + 1) % n].x, lit[(i + 1) % n].y};
            bond_line(r, a, b, outer, hot, power, t, 3600u + (uint32_t)(e * 10 + i * 2));
            for (int k = 0; k < 3; ++k) {
                const float u = fmodf(t * (0.35f + 0.25f * power) + (float)k / 3.0f, 1.0f);
                const float s = (0.35f + 0.35f * power) * sinf(u * k_prop_pi);
                rig_add(&beads, YP_SOFT,
                        aff(a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, 0.0f, s, s),
                        pal_color_alpha(hot, 0.85f * power + 0.15f));
            }
        }
        flush_rig(r, &beads, act);
    }
}

static void draw_dark_pillar(RenderState *r, const TransformComp *tr, const GimmickComp *gim,
                             uint32_t seed)
{
    /* 結界を放った後は灯らない。残り時間の墨を柱に溜めて見せる */
    const float left = unit(gim->param_b / 3.0f);
    ink_radial_glow(r, (Vector2){tr->x, tr->y}, 20.0f, 20.0f,
                    pal_color_alpha(PAL_SUMI_SCORCH, 0.60f * fminf(1.0f, left * 3.0f)),
                    pal_color_alpha(PAL_SUMI_DARK, 0.0f));
    ink_arc_stroke(r, (Vector2){tr->x, tr->y}, 22.0f, -k_prop_pi * 0.5f,
                   -k_prop_pi * 0.5f + k_prop_two_pi * fmaxf(left, 0.02f),
                   profile(2.4f, 0.1f, 0.2f, 0.35f, seed), ink_tone(PAL_SUMI_DARK, 0.75f));
}

void render_draw_ground_props(RenderState *r, const GameState *g, int act_index)
{
    if (r == NULL || g == NULL) {
        return;
    }
    render_set_blend(r, BLEND_ALPHA);
    if (g->phase == RUN_PHASE_PLAYING) {
        for (int32_t s = 0; s < g->shrine_count && s < GAME_MAX_SHRINES; ++s) {
            if (g->shrines[s].hp > 0) {
                draw_just_ring(r, g, &g->shrines[s], 3700u + (uint32_t)s * 100u);
            }
        }
    }
    draw_pillar_bond(r, g, act_index);
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const GimmickComp *gim = game_gimmick(g, id);
        const TransformComp *tr = game_transform(g, id);
        if (gim == NULL || tr == NULL) {
            continue;
        }
        const uint32_t seed = 3800u + i * 13u;
        if (gim->kind == GIMMICK_SHISHIODOSHI) {
            draw_shishiodoshi(r, g, tr, gim, seed, act_index);
        } else if (gim->kind == GIMMICK_TORII_GATE) {
            draw_torii_gate(r, g, tr, gim, seed, act_index);
        } else if (gim->kind == GIMMICK_SPIRIT_PILLAR && gim->param_b > 0.0f) {
            draw_dark_pillar(r, tr, gim, seed);
        }
    }
}

/* ---- 円相の誘導 ---- */

void render_draw_enso_guide(RenderState *r, const GameState *g, const UiView *ui)
{
    enum { GHOST_N = 19 };
    if (r == NULL || g == NULL || g->phase != RUN_PHASE_PLAYING) {
        return;
    }
    GameVec2 ghost[GHOST_N];
    const int32_t n = prop_enso_ghost(&g->enso, ghost, GHOST_N);
    if (n < 2) {
        return;
    }
    const bool still = ui != NULL && ui->reduce_flash;
    const float t = prop_time(g);
    const int32_t caught = g->enso.preview_count;
    const bool feat = caught >= 3; /* 3 体以上は 1 体ごとの効きも上がる見せ場 */
    /* 点線は筆先から閉じる点へ流れ、どちらへ引けば閉じるかを示す */
    const int shift = still ? 0 : (int)(g->ticks / 5u) % 3;
    for (int i = -shift; i + 1 < n; i += 3) {
        const int a = i < 0 ? 0 : i;
        const int b = i + 2 < n ? i + 2 : n - 1;
        if (b <= a) {
            continue;
        }
        Vector2 dash[3];
        const int m = b - a + 1;
        for (int k = 0; k < m; ++k) {
            dash[k] = (Vector2){ghost[a + k].x, ghost[a + k].y};
        }
        stroke(r, dash, m, profile(5.0f, 0.2f, 0.3f, 0.0f, 3500u + (uint32_t)a),
               ink_tone(PAL_GOFUN, 0.62f));
        stroke(r, dash, m, profile(2.6f, 0.2f, 0.3f, 0.0f, 3501u + (uint32_t)a),
               ink_tone(feat ? PAL_KIN : PAL_SUMI_DARK, 0.88f));
    }
    const Vector2 end = {g->enso.close_x, g->enso.close_y};
    const float beat = still ? 0.0f : 0.5f + 0.5f * sinf(t * 9.0f);
    ink_arc_stroke(r, end, 8.0f + 2.0f * beat, 0.5f, 5.9f, profile(2.4f, 0.15f, 0.35f, 0.1f, 3540u),
                   ink_tone(PAL_KIN, 0.92f));

    const GameVec2 at = prop_enso_badge_pos(&g->enso);
    const Vector2 badge = {at.x, at.y};
    const float rad = feat ? 14.0f : 12.0f;
    ink_radial_glow(r, badge, rad * 1.5f, rad * 1.5f, pal_color_alpha(PAL_GOFUN, 0.95f),
                    pal_color_alpha(PAL_GOFUN, 0.0f));
    ink_arc_stroke(r, badge, rad, 0.9f, 6.6f, profile(feat ? 2.6f : 1.8f, 0.2f, 0.4f, 0.25f, 3550u),
                   ink_tone(feat ? PAL_KIN : PAL_SUMI_DARK, 0.92f));
    char label[12];
    snprintf(label, sizeof label, "%d", (int)(caught > 99 ? 99 : caught));
    render_draw_text_centered(r, label, badge, feat ? 21.0f : 19.0f, PAL_SUMI_SCORCH, 0.98f, false);
}

/* ---- 飛ぶもの: 達磨の段・墨龍 ---- */

enum { DRAGON_PTS = 30, DRAGON_TILE_SEGS = 4 };

static float dragon_width(float s, float t)
{
    const float neck = 0.80f + 0.36f * unit(s / 0.16f);
    const float taper = 1.0f - 0.74f * powf(unit((s - 0.22f) / 0.78f), 1.35f);
    return neck * taper * (1.0f + 0.03f * sinf(t * 9.0f - s * 14.0f));
}

static void draw_ink_dragon(RenderState *r, const GameState *g, const TransformComp *tr,
                            const GimmickComp *gim, uint32_t seed, int act)
{
    const float t = prop_time(g);
    Vector2 spine[DRAGON_PTS];
    float width[DRAGON_PTS];
    const float flip =
        cosf(gim->param_b) < 0.0f ? -1.0f : 1.0f; /* 左へ飛ぶときも背びれを上にする */
    for (int i = 0; i < DRAGON_PTS; ++i) {
        const float s = (float)i / (float)(DRAGON_PTS - 1);
        const GameVec2 p = game_ink_dragon_point(tr, gim, s * GIMMICK_DRAGON_BODY_PX);
        spine[i] = (Vector2){p.x, p.y};
        width[i] = dragon_width(s, t) * flip;
    }
    const float head_a = tr->facing;
    const Aff head = aff(tr->x, tr->y, head_a + 0.05f * sinf(t * 8.0f), 1.0f, flip);

    /* 胴の周りに金の光を敷き、敵の墨と味方の龍を一目で分ける */
    Rig glow = {.n = 0};
    for (int i = 0; i < DRAGON_PTS; i += 3) {
        const float k = 3.2f * fabsf(width[i]) + 0.6f;
        rig_add(&glow, YP_SOFT, aff(spine[i].x, spine[i].y, 0.0f, k, k),
                pal_color_alpha(PAL_KIN_HOT, 0.30f));
    }
    rig_add(&glow, YP_SOFT,
            aff(tr->x + cosf(head_a) * 20.0f, tr->y + sinf(head_a) * 20.0f, 0.0f, 5.4f, 5.4f),
            pal_color_alpha(PAL_KIN_HOT, 0.42f));
    flush_rig(r, &glow, act);

    Rig limbs = {.n = 0};
    static const float claw_at[2] = {0.24f, 0.60f};
    for (int i = 0; i < 2; ++i) {
        for (int s = 0; s < 2; ++s) {
            const int k = (int)(claw_at[i] * (float)(DRAGON_PTS - 1)) + s;
            const float a =
                atan2f(spine[k - 1].y - spine[k + 1].y, spine[k - 1].x - spine[k + 1].x);
            const float paddle = 0.55f * sinf(t * 10.0f + (float)i * 2.0f + (float)s * k_prop_pi);
            const float size = i == 0 ? 0.92f : 0.74f;
            rig_add(&limbs, YP_DRAGON_CLAW,
                    aff_mul(aff(spine[k].x, spine[k].y, a, size, size * flip),
                            aff(s == 0 ? 10.0f : -6.0f, 9.0f, paddle + (s == 0 ? -0.5f : 0.35f),
                                1.0f, 1.0f)),
                    pal_white());
        }
    }
    const Vector2 end = spine[DRAGON_PTS - 1];
    const Vector2 before = spine[DRAGON_PTS - 3];
    rig_add(&limbs, YP_DRAGON_TAIL,
            aff(end.x, end.y, atan2f(before.y - end.y, before.x - end.x) + 0.25f * sinf(t * 7.0f),
                0.95f, 0.95f * flip),
            pal_white());
    const Color paper = rig_halo_color(act, 1.0f);
    Rig front = {.n = 0};
    rig_add(&front, YP_DRAGON_HEAD, head, pal_white());
    const RigBand halo = {.id = YP_DRAGON_BODY,
                          .halo = true,
                          .spine = spine,
                          .widths = width,
                          .n = DRAGON_PTS,
                          .tile_segs = DRAGON_TILE_SEGS,
                          .tint = paper,
                          .tail_alpha = 1.0f};
    RigBand body = halo;
    body.halo = false;
    body.tint = pal_white();
    rig_draw_halo(r, &limbs, 0.0f, paper);
    rig_draw_band(r, &halo);
    rig_draw_halo(r, &front, 0.0f, paper);
    rig_draw(r, &limbs, seed, act);
    if (r->yokai.atlas.id != 0) {
        rig_draw_band(r, &body);
    } else {
        stroke(r, spine, DRAGON_PTS, profile(34.0f, 0.05f, 0.45f, 0.4f, seed),
               ink_tone(PAL_SUMI_SCORCH, 0.96f));
        stroke(r, spine, DRAGON_PTS, profile(3.0f, 0.05f, 0.45f, 0.2f, seed + 1u),
               ink_tone(PAL_KIN, 0.9f));
    }
    rig_draw(r, &front, seed, act);

    /* 髭は金の細い払い。頭の動きに遅れて波打つ */
    for (int s = 0; s < 2; ++s) {
        Vector2 w[5];
        for (int i = 0; i < 5; ++i) {
            const float u = (float)i / 4.0f;
            const float lash = sinf(t * 8.0f - u * 4.0f + (float)s * 1.7f) * 13.0f * u;
            const float y = (s == 0 ? -12.0f - 26.0f * u : 2.0f + 32.0f * u) + lash;
            w[i] = aff_point(head, 56.0f - 88.0f * u * u - 8.0f * u, y);
        }
        stroke(r, w, 5, profile(5.0f, 0.05f, 0.45f, 0.0f, seed + 11u + (uint32_t)s),
               ink_tone(PAL_SUMI_SCORCH, 0.95f));
        stroke(r, w, 5, profile(2.4f, 0.05f, 0.45f, 0.0f, seed + 13u + (uint32_t)s),
               ink_tone(PAL_KIN_HOT, 0.98f));
    }
    Rig eye = {.n = 0};
    const Vector2 e = aff_point(head, 26.0f, -13.0f);
    const float shine = 0.55f + 0.10f * sinf(t * 20.0f);
    rig_add(&eye, YP_SOFT, aff(e.x, e.y, 0.0f, 0.95f, 0.95f), pal_color_alpha(PAL_KIN_HOT, 0.70f));
    rig_add(&eye, YP_SPARK, aff(e.x, e.y, head_a, shine, shine * 0.6f),
            pal_color_alpha(PAL_GOFUN, 0.95f));
    flush_rig(r, &eye, act);
}

static void draw_flung_layer(RenderState *r, const GameState *g, const TransformComp *tr,
                             const GimmickComp *gim, int act)
{
    const float t = prop_time(g);
    const Vector2 at = {tr->x, tr->y};
    const Vector2 dir = {cosf(tr->facing), sinf(tr->facing)};
    if (gim->elem_kind != GIMMICK_ELEM_NONE) {
        const bool fire = gim->elem_kind == GIMMICK_ELEM_FIRE;
        Rig aura = {.n = 0};
        rig_add(&aura, YP_SOFT, aff(at.x, at.y, 0.0f, 2.9f, 2.9f),
                pal_color_alpha(fire ? PAL_SHU : PAL_AO, 0.62f));
        rig_add(&aura, YP_SOFT, aff(at.x, at.y, 0.0f, 2.0f, 2.0f),
                pal_color_alpha(fire ? PAL_SHU_HOT : PAL_AO_HOT, 0.75f));
        flush_rig(r, &aura, act);
    }
    const float spin = t * 15.0f * (dir.x < 0.0f ? -1.0f : 1.0f);
    render_draw_daruma_layer(r, at, dir, (int)lroundf(gim->param_a), spin, act,
                             unit(gim->timer / 0.12f));
}

/* 歩む颱風: 唱えた場所ではなく、いま居る場所に目の壁を立てる */
static void draw_walking_typhoon(RenderState *r, const GameState *g, int act)
{
    if (!game_has_ougi(g, OUGI_WALKING_TYPHOON)) {
        return;
    }
    const float t = prop_time(g);
    CycloneView v;
    for (int32_t slot = 0; slot < GAME_MAX_ACTIVE_CYCLONES; ++slot) {
        if (!game_cyclone_view(g, slot, &v)) {
            continue;
        }
        const float a =
            fminf(1.0f, v.life_frac * 5.0f) * fminf(1.0f, (1.0f - v.life_frac) * 14.0f + 0.25f);
        const float dir = v.ccw ? -1.0f : 1.0f;
        const float base = v.radius_px / 34.0f;
        Rig rig = {.n = 0};
        for (int ring = 0; ring < 3; ++ring) {
            const float k = base * (0.30f + 0.17f * (float)ring);
            const float spin = dir * t * (7.0f - 1.7f * (float)ring) + (float)ring * 1.1f;
            for (int i = 0; i < 3; ++i) {
                const Aff m = aff(v.x, v.y, spin + (float)i * k_prop_two_pi / 3.0f, k, k * dir);
                rig_add(&rig, YP_CRESCENT, m,
                        pal_color_alpha(ring == 1 ? PAL_GOFUN : PAL_SUMI_DARK,
                                        (0.70f - 0.14f * (float)ring) * a));
            }
        }
        rig_add(&rig, YP_SOFT, aff(v.x, v.y, 0.0f, base * 0.55f, base * 0.55f),
                pal_color_alpha(PAL_GOFUN, 0.55f * a));
        flush_rig(r, &rig, act);
    }
}

void render_draw_flying_props(RenderState *r, const GameState *g, int act_index)
{
    if (r == NULL || g == NULL) {
        return;
    }
    draw_walking_typhoon(r, g, act_index);
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const GimmickComp *gim = game_gimmick(g, id);
        const TransformComp *tr = game_transform(g, id);
        if (gim == NULL || tr == NULL) {
            continue;
        }
        if (gim->kind == GIMMICK_DARUMA_LAYER) {
            draw_flung_layer(r, g, tr, gim, act_index);
        } else if (gim->kind == GIMMICK_INK_DRAGON) {
            draw_ink_dragon(r, g, tr, gim, 3900u + i, act_index);
        }
    }
}

/* ---- 返し弾の飾り ---- */

static void draw_stone(RenderState *r, const GameState *g, Vector2 pos, Vector2 dir, uint32_t key,
                       int act)
{
    const float t = prop_time(g);
    for (int i = -1; i <= 1; i += 2) {
        const Vector2 n = {-dir.y * 5.0f * (float)i, dir.x * 5.0f * (float)i};
        const Vector2 streak[2] = {{pos.x + n.x, pos.y + n.y},
                                   {pos.x - dir.x * 34.0f + n.x, pos.y - dir.y * 34.0f + n.y}};
        stroke(r, streak, 2, profile(3.0f, 0.1f, 0.45f, 0.5f, key + (uint32_t)(i + 1)),
               ink_tone(PAL_SUMI_HEAVY, 0.62f));
    }
    Rig rig = {.n = 0};
    const float spin =
        t * (9.0f + (float)(key % 5u)) * ((key & 1u) != 0u ? 1.0f : -1.0f) + (float)(key % 7u);
    const float size = 0.95f + 0.05f * (float)(key % 6u);
    rig_add(&rig, YP_STONE, aff(pos.x, pos.y, spin, size, size), pal_white());
    rig_draw_halo(r, &rig, 3.0f, pal_color_alpha(PAL_KIN, 0.95f));
    rig_draw_halo(r, &rig, 0.0f, rig_halo_color(act, 1.0f));
    rig_draw(r, &rig, key, act);
}

static void draw_firebird(RenderState *r, const GameState *g, Vector2 pos, Vector2 dir,
                          uint32_t key, int act)
{
    const float t = prop_time(g) + (float)(key % 97u) * 0.13f;
    const float a = atan2f(dir.y, dir.x);
    const float flip = dir.x < 0.0f ? -1.0f : 1.0f;
    const float beat = sinf(t * 17.0f);
    const Aff body = aff(pos.x, pos.y - 1.5f * beat, a, 1.0f, flip);
    Rig rig = {.n = 0};
    rig_add(&rig, YP_SOFT, aff(pos.x, pos.y, 0.0f, 2.5f, 2.5f), pal_color_alpha(PAL_SHU, 0.42f));
    rig_add(&rig, YP_SOFT, aff(pos.x + dir.x * 4.0f, pos.y + dir.y * 4.0f, 0.0f, 1.5f, 1.5f),
            pal_color_alpha(PAL_SHU_HOT, 0.62f));
    /* 奥の翼は手前より半拍遅らせ、羽ばたきに奥行きを出す */
    const float far = sinf(t * 17.0f - 0.5f);
    rig_add(&rig, YP_BIRD_WING,
            aff_mul(body, aff(3.0f, -3.0f, 0.35f + 0.25f * far, 0.86f, 0.25f + 0.75f * far)),
            pal_lerp(PAL_GOFUN, PAL_SUMI_CLEAR, 0.6f, 1.0f));
    rig_add(&rig, YP_BIRD_TAIL,
            aff_mul(body, aff(-9.0f, 0.4f, 0.12f * sinf(t * 11.0f), 1.0f, 1.0f)), pal_white());
    rig_add(&rig, YP_BIRD, body, pal_white());
    rig_add(&rig, YP_BIRD_WING,
            aff_mul(body, aff(-1.0f, -1.0f, 0.12f * beat, 1.0f, 0.20f + 0.85f * beat)),
            pal_white());
    rig_draw_halo(r, &rig, 0.0f, rig_halo_color(act, 0.95f));
    rig_draw(r, &rig, key, act);
}

bool render_draw_shot_look(RenderState *r, const GameState *g, EntityId id, Vector2 pos,
                           Vector2 dir, int act_index)
{
    const ProjComp *pr = game_proj(g, id);
    if (r == NULL || pr == NULL || pr->look == PROJ_LOOK_SHOT) {
        return false;
    }
    const uint32_t key = id.index * 31u + id.gen * 7u;
    if (pr->look == PROJ_LOOK_FIREBIRD) {
        draw_firebird(r, g, pos, dir, key, act_index);
    } else {
        draw_stone(r, g, pos, dir, key, act_index);
    }
    return true;
}

void render_draw_shot_aura(RenderState *r, const GameState *g, const ProjComp *pr, Vector2 pos,
                           Vector2 dir, float radius, uint32_t seed, int act_index)
{
    if (r == NULL || g == NULL || pr == NULL || !pr->deflected) {
        return;
    }
    const float t = prop_time(g);
    Rig rig = {.n = 0};
    if (pr->just) {
        /* 見切り: 白い芯の通った槍。普通の返し弾より細く長く鋭い */
        const Vector2 lance[3] = {{pos.x + dir.x * 20.0f, pos.y + dir.y * 20.0f},
                                  {pos.x - dir.x * 26.0f, pos.y - dir.y * 26.0f},
                                  {pos.x - dir.x * 78.0f, pos.y - dir.y * 78.0f}};
        stroke(r, lance, 3, profile(9.0f, 0.18f, 0.45f, 0.15f, seed + 71u),
               ink_tone(PAL_KIN, 0.80f));
        stroke(r, lance, 3, profile(3.8f, 0.18f, 0.45f, 0.0f, seed + 72u),
               ink_tone(PAL_GOFUN, 0.98f));
        rig_add(
            &rig, YP_SPARK,
            aff(pos.x + dir.x * 12.0f, pos.y + dir.y * 12.0f, atan2f(dir.y, dir.x), 1.05f, 0.62f),
            pal_color_alpha(PAL_KIN_HOT, 0.95f));
    }
    if (pr->blessed) {
        /* 神域の加護: 金の後光と、弾を回る二枚の紙垂 */
        rig_add(&rig, YP_SOFT, aff(pos.x, pos.y, 0.0f, 2.3f, 2.3f),
                pal_color_alpha(PAL_KIN_HOT, 0.72f));
        const float k = (radius + 10.0f) / 32.0f;
        for (int i = 0; i < 2; ++i) {
            const float a = t * 5.5f + (float)i * k_prop_pi;
            rig_add(&rig, YP_CRESCENT, aff(pos.x, pos.y, a, k, k), pal_color_alpha(PAL_KIN, 0.95f));
            const float s = a + 1.57f;
            rig_add(&rig, YP_SHIDE,
                    aff(pos.x + cosf(s) * (radius + 9.0f), pos.y + sinf(s) * (radius + 9.0f),
                        s - 1.2f, 0.62f, 0.62f),
                    pal_white());
        }
    } else if (pr->seal_power > 0.0f) {
        /* 円相で返した弾は、欠けた小さな円相を帯びる */
        const float k = (radius + 7.0f) / 32.0f;
        rig_add(&rig, YP_CRESCENT, aff(pos.x, pos.y, t * 7.0f, k, k),
                pal_color_alpha(PAL_SUMI_DARK, 0.85f));
        rig_add(&rig, YP_CRESCENT, aff(pos.x, pos.y, t * 7.0f + 2.2f, k, k),
                pal_color_alpha(PAL_SUMI_DARK, 0.85f));
    }
    flush_rig(r, &rig, act_index);
}

/* ---- 宵闇 ---- */

void render_props_init(RenderState *r)
{
    if (r == NULL) {
        return;
    }
    memset(&r->props, 0, sizeof r->props);
    for (int i = 0; i < 2; ++i) {
        const Image img = {.data = r->props.veil_px,
                           .width = PROP_VEIL_W,
                           .height = PROP_VEIL_H,
                           .mipmaps = 1,
                           .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        r->props.veil_tex[i] = LoadTextureFromImage(img);
        if (r->props.veil_tex[i].id != 0) {
            SetTextureFilter(r->props.veil_tex[i], TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(r->props.veil_tex[i], TEXTURE_WRAP_CLAMP);
        }
    }
    /* 夜の色は焦墨へ藍をわずかに寄せ、灯の際だけ弁柄へ傾ける */
    for (int i = 0; i < 256; ++i) {
        const float w = (float)i / 255.0f;
        const Color night = pal_lerp(PAL_SUMI_SCORCH, PAL_AO, 0.16f, 1.0f);
        const Color ember = pal_lerp(PAL_SUMI_SCORCH, PAL_BENGARA, 0.80f, 1.0f);
        r->props.veil_ramp[i] =
            (Color){(unsigned char)((float)night.r + ((float)ember.r - (float)night.r) * w),
                    (unsigned char)((float)night.g + ((float)ember.g - (float)night.g) * w),
                    (unsigned char)((float)night.b + ((float)ember.b - (float)night.b) * w), 255};
    }
}

void render_props_close(RenderState *r)
{
    if (r == NULL) {
        return;
    }
    for (int i = 0; i < 2; ++i) {
        if (r->props.veil_tex[i].id != 0) {
            UnloadTexture(r->props.veil_tex[i]);
        }
    }
    memset(&r->props, 0, sizeof r->props);
}

static void draw_veil_glints(RenderState *r, const GameState *g, float fade)
{
    const float t = prop_time(g);
    Rig rig = {.n = 0};
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const TransformComp *tr = NULL;
        const ProjComp *pr = NULL;
        if (!is_hostile_shot(g, id, &tr, &pr)) {
            continue;
        }
        if (rig.n + 2 > RIG_CAP) {
            flush_rig(r, &rig, 0);
        }
        const bool storm = pr->kind == PROJ_STORM_ORB || pr->kind == PROJ_BOUNCE_ORB;
        const PaletteId pal =
            pr->kind == PROJ_FIREBALL ? PAL_SHU_HOT : (storm ? PAL_AO_HOT : PAL_GOFUN);
        const float s = 0.62f + 0.12f * sinf(t * 7.0f + (float)i);
        rig_add(&rig, YP_SOFT, aff(tr->x, tr->y, 0.0f, 1.5f, 1.5f),
                pal_color_alpha(pal, 0.34f * fade));
        rig_add(&rig, YP_SPARK, aff(tr->x, tr->y, 0.4f, s, s), pal_color_alpha(pal, 0.90f * fade));
    }
    flush_rig(r, &rig, 0);
}

void render_draw_darkness(RenderState *r, const GameState *g)
{
    if (r == NULL || g == NULL) {
        return;
    }
    PropsBank *bank = &r->props;
    const bool active = g->run.omen == OMEN_DARKNESS &&
                        (g->phase == RUN_PHASE_PLAYING || g->phase == RUN_PHASE_WAVE_AFTERMATH);
    const uint64_t dt = g->ticks > bank->veil_tick ? g->ticks - bank->veil_tick : 0u;
    bank->veil_tick = g->ticks;
    bank->veil_fade =
        prop_veil_fade_step(bank->veil_fade, active, (float)(dt > 15u ? 15u : dt) * INK_FIXED_DT);
    if (bank->veil_fade <= 0.001f || bank->veil_tex[0].id == 0 || bank->veil_tex[1].id == 0) {
        return;
    }
    PropLight lights[PROP_MAX_LIGHTS];
    const int32_t n = prop_veil_lights(g, lights, PROP_MAX_LIGHTS);
    uint8_t dark[PROP_VEIL_W * PROP_VEIL_H];
    uint8_t warm[PROP_VEIL_W * PROP_VEIL_H];
    prop_veil_build(lights, n, &g->fluid, bank->veil_fade, dark, warm);
    for (int i = 0; i < PROP_VEIL_W * PROP_VEIL_H; ++i) {
        Color c = bank->veil_ramp[warm[i]];
        c.a = dark[i];
        bank->veil_px[i] = c;
    }
    bank->veil_slot ^= 1;
    const Texture2D tex = bank->veil_tex[bank->veil_slot];
    UpdateTexture(tex, bank->veil_px);
    render_set_blend(r, BLEND_ALPHA);
    /* 画面揺れで端が剥き出しにならないよう、背景と同じ余白まで伸ばす */
    const float pad_u = (float)RENDER_BG_PAD / FLUID_CELL_PX;
    const Rectangle src = {-pad_u, -pad_u, (float)PROP_VEIL_W + 2.0f * pad_u,
                           (float)PROP_VEIL_H + 2.0f * pad_u};
    const Rectangle dst = {-(float)RENDER_BG_PAD, -(float)RENDER_BG_PAD,
                           (float)(INK_SCREEN_W + 2 * RENDER_BG_PAD),
                           (float)(INK_SCREEN_H + 2 * RENDER_BG_PAD)};
    DrawTexturePro(tex, src, dst, (Vector2){0.0f, 0.0f}, 0.0f, pal_white());
    draw_veil_glints(r, g, bank->veil_fade);
}
