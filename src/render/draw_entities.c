#include "draw_entities_internal.h"
#include "enemies/boss_break.h"
#include "enemies/enemy_defs.h"
#include "ink_prims.h"
#include "render_internal.h"
#include "sprites.h"
#include "vfx_internal.h"
#include "vfx_rules.h"

#include "core.h"
#include "rlgl.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>

static const float k_ent_pi = 3.14159265359f;
static const float k_ent_two_pi = 6.28318530718f;
static const Vector2 k_shade_dir = {0.7071f, 0.7071f};

uint32_t render_entity_seed(EntityId id, uint32_t part, uint64_t boil_step)
{
    uint64_t h = ink_hash_u32(INK_HASH_INIT, id.index);
    h = ink_hash_u32(h, id.gen);
    h = ink_hash_u32(h, part);
    h = ink_hash_u32(h, (uint32_t)(boil_step & 0xffffffffu));
    return (uint32_t)(h ^ (h >> 32));
}

void render_draw_eye_brush(RenderState *r, Vector2 at, float size, PaletteId pal, float alpha)
{
    /* Slanted calligraphic almond eye (never a geometric circle) */
    const Vector2 pts[4] = {
        {at.x - size * 1.15f, at.y + size * 0.12f},
        {at.x - size * 0.10f, at.y - size * 0.58f},
        {at.x + size * 1.15f, at.y - size * 0.08f},
        {at.x + size * 0.12f, at.y + size * 0.52f},
    };
    ink_fill_poly(r, pts, 4, pal_color_alpha(pal, alpha));
}

int render_elite_palettes(const EnemyComp *en, PaletteId out[4])
{
    if (en == NULL || !en->is_elite) {
        return 0;
    }
    const uint32_t mask = en->elite_flags & ELITE_ALL_MASK;
    int count = 0;
    if ((mask & ELITE_RIGID) != 0u) {
        out[count++] = PAL_KIN;
    }
    if ((mask & ELITE_INK_REPEL) != 0u) {
        out[count++] = PAL_GOFUN;
    }
    if ((mask & ELITE_FIREPROOF) != 0u) {
        out[count++] = PAL_SHU;
    }
    if ((mask & ELITE_STORMPROOF) != 0u) {
        out[count++] = PAL_AO;
    }
    return count;
}

static void draw_elite_rim(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                           uint32_t seed)
{
    PaletteId pals[4];
    const int count = render_elite_palettes(en, pals);
    if (count == 0) {
        return;
    }

    const Vector2 c = {tr->x, tr->y};
    const float rad = (tr->radius > 6.0f ? tr->radius : 16.0f) + 6.5f;
    const BrushProfile prof = {.w_max = 2.4f,
                               .w_min_ratio = 0.40f,
                               .entry = 0.04f,
                               .exit = 0.04f,
                               .dry = 0.0f,
                               .seed = seed + 99u};
    if (count == 1) {
        /* Continuous solid ring (never dashed, distinct from crimson telegraph warnings) */
        ink_arc_stroke(r, c, rad, 0.0f, k_ent_two_pi + 0.08f, prof,
                       (InkTone){.color = pals[0], .alpha = 0.94f});
    } else {
        const float step = k_ent_two_pi / (float)count;
        for (int i = 0; i < count; ++i) {
            const float a0 = (float)i * step;
            const float a1 = a0 + step + 0.08f;
            ink_arc_stroke(r, c, rad, a0, a1, prof, (InkTone){.color = pals[i], .alpha = 0.94f});
        }
    }
}

static void draw_shrine(RenderState *r, const ShrineState *s, uint64_t ticks, int act_index)
{
    const uint64_t boil = ticks / 6u;
    const uint32_t seed =
        (uint32_t)(ink_hash_u32(INK_HASH_INIT, (uint32_t)(boil + 77u)) & 0xffffffffu);
    const float kick_u = 1.0f - r->shrine_kick_t / 0.42f;
    const float kick = r->shrine_kick_t > 0.0f
                           ? (1.0f - kick_u) * (1.0f - kick_u) * cosf(k_ent_two_pi * 1.1f * kick_u)
                           : 0.0f;
    const float cx = s->x + 8.0f * kick * r->shrine_kick_dx;
    const float cy = s->y + 6.0f * kick * r->shrine_kick_dy;
    const float hp_ratio =
        s->max_hp > 0 ? ink_clampf((float)s->hp / (float)s->max_hp, 0.0f, 1.0f) : 0.0f;
    const float beat =
        vfx_heartbeat((float)((double)ticks / INK_TICK_HZ), s->hp, s->max_hp, r->calm);
    if (s->hp > 0) {
        const float glow = 54.0f + 74.0f * hp_ratio + 26.0f * beat;
        vfx_soft(r, (Vector2){cx, cy + 10.0f}, glow, glow * 0.8f,
                 hp_ratio > 0.40f ? PAL_SHU_HOT : PAL_SHU, 0.10f + 0.30f * beat);
    }

    /* Asymmetric organic silhouette for knockout */
    const Vector2 ko_poly[8] = {
        {cx - 40.0f, cy - 10.0f}, {cx - 24.0f, cy - 30.0f}, {cx + 2.0f, cy - 34.0f},
        {cx + 27.0f, cy - 28.0f}, {cx + 42.0f, cy - 8.0f},  {cx + 28.0f, cy + 30.0f},
        {cx - 2.0f, cy + 34.0f},  {cx - 30.0f, cy + 28.0f},
    };
    ink_knockout(r, ko_poly, 8, 4.0f, act_index);

    ink_wash(r, (Vector2){cx, cy + 22.0f}, 34.0f, 13.0f, 0.04f,
             (InkTone){.color = PAL_SUMI_CLEAR, .alpha = 0.55f}, 2, seed + 1u);

    const Vector2 wall[4] = {
        {cx - 21.0f, cy - 8.0f},
        {cx + 23.0f, cy - 9.0f},
        {cx + 25.0f, cy + 24.0f},
        {cx - 24.0f, cy + 23.0f},
    };
    ink_fill_poly(r, wall, 4, pal_color_alpha(PAL_GOFUN, 0.94f));
    ink_wash(r, (Vector2){cx + 4.0f, cy + 8.0f}, 18.0f, 14.0f, 0.1f,
             (InkTone){.color = PAL_SUMI_LIGHT, .alpha = 0.22f}, 2, seed + 2u);
    ink_outline(r, wall, 4, true, 3.5f, k_shade_dir, seed + 3u);

    const Vector2 roof[5] = {
        {cx - 42.0f, cy - 8.0f},  {cx - 20.0f, cy - 22.0f}, {cx + 1.0f, cy - 31.0f},
        {cx + 22.0f, cy - 21.0f}, {cx + 44.0f, cy - 6.0f},
    };
    ink_stroke(r, roof, 5,
               (BrushProfile){.w_max = 8.5f,
                              .w_min_ratio = 0.25f,
                              .entry = 0.14f,
                              .exit = 0.18f,
                              .dry = 0.25f,
                              .seed = seed + 4u},
               (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.96f}, 1.0f);

    const Vector2 eave[3] = {{cx - 32.0f, cy - 7.0f}, {cx, cy - 11.0f}, {cx + 33.0f, cy - 6.0f}};
    ink_stroke(r, eave, 3,
               (BrushProfile){.w_max = 3.6f,
                              .w_min_ratio = 0.32f,
                              .entry = 0.15f,
                              .exit = 0.20f,
                              .dry = 0.15f,
                              .seed = seed + 5u},
               (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.90f}, 1.0f);

    const Vector2 rope[4] = {
        {cx - 19.0f, cy - 4.0f},
        {cx - 6.0f, cy + 1.0f},
        {cx + 7.0f, cy + 1.5f},
        {cx + 20.0f, cy - 4.5f},
    };
    ink_stroke(r, rope, 4,
               (BrushProfile){.w_max = 2.6f,
                              .w_min_ratio = 0.35f,
                              .entry = 0.15f,
                              .exit = 0.20f,
                              .dry = 0.10f,
                              .seed = seed + 6u},
               (InkTone){.color = PAL_SUMI_HEAVY, .alpha = 0.85f}, 1.0f);

    if (s->hp > 0) {
        const float flicker =
            sinf((float)ticks * 0.22f) * (r->shrine_flicker_t > 0.0f ? 4.5f : 1.2f);
        const float flame_h = 9.0f + hp_ratio * 11.0f;
        const float flame_w = 5.5f + hp_ratio * 5.0f;
        const Vector2 flame_pos = {cx + flicker * 0.3f, cy + 11.0f};
        ink_teardrop(r, flame_pos, (Vector2){flicker * 0.08f, -1.0f}, flame_h, flame_w,
                     pal_color_alpha(PAL_SHU, 0.90f));
        ink_teardrop(r, (Vector2){flame_pos.x, flame_pos.y + 1.5f}, (Vector2){0.0f, -1.0f},
                     flame_h * 0.58f, flame_w * 0.54f, pal_color_alpha(PAL_SHU_HOT, 0.94f));
    }

    if (s->invuln_t > 0.0f && ((ticks / 3u) & 1u) == 0u) {
        ink_outline_tone(r, ko_poly, 8, true, 3.0f, k_shade_dir,
                         (InkTone){.color = PAL_GOFUN, .alpha = 0.85f}, seed + 9u);
    }
}

static void draw_status_overlays(RenderState *r, const TransformComp *tr, const StatusComp *st,
                                 const HealthComp *hp, const CharAnim *hit, uint32_t seed)
{
    const Vector2 c = {tr->x, tr->y};
    const float rad = tr->radius > 6.0f ? tr->radius : 16.0f;
    if (hit != NULL && hit->age < 0.6f * SPRITE_SPAWN_SECONDS) {
        return;
    }

    if (st != NULL) {
        if (st->ink_mark_t > 0.0f) {
            const BrushProfile mp = {.w_max = 3.4f,
                                     .w_min_ratio = 0.3f,
                                     .entry = 0.2f,
                                     .exit = 0.3f,
                                     .dry = 0.3f,
                                     .seed = seed + 40u};
            ink_arc_stroke(r, c, rad + 6.0f, 0.4f, 4.9f, mp,
                           (InkTone){.color = PAL_SUMI_HEAVY, .alpha = 0.80f});
        }
        if (st->burn_acc > 0.01f) {
            for (int k = 0; k < 2; ++k) {
                const float ang = -k_ent_pi * 0.5f + ((k == 0) ? -0.45f : 0.45f);
                const Vector2 p = {c.x + cosf(ang) * rad * 0.7f, c.y + sinf(ang) * rad * 0.85f};
                ink_teardrop(r, p, (Vector2){0.15f * (float)(k * 2 - 1), -1.0f}, 9.0f, 4.5f,
                             pal_color_alpha(PAL_SHU, 0.85f));
                ink_teardrop(r, p, (Vector2){0.0f, -1.0f}, 5.0f, 2.5f,
                             pal_color_alpha(PAL_SHU_HOT, 0.92f));
            }
        }
        if (st->charge_t > 0.0f) {
            const Vector2 bolt[4] = {
                {c.x - rad * 0.8f, c.y - rad * 0.4f},
                {c.x - rad * 0.2f, c.y - rad * 0.9f},
                {c.x + rad * 0.3f, c.y - rad * 0.3f},
                {c.x + rad * 0.9f, c.y - rad * 0.75f},
            };
            ink_stroke(r, bolt, 4,
                       (BrushProfile){.w_max = 2.8f,
                                      .w_min_ratio = 0.35f,
                                      .entry = 0.15f,
                                      .exit = 0.25f,
                                      .dry = 0.0f,
                                      .seed = seed + 41u},
                       (InkTone){.color = PAL_AO, .alpha = 0.90f}, 1.0f);
            ink_stroke(r, bolt, 4,
                       (BrushProfile){.w_max = 1.4f,
                                      .w_min_ratio = 0.40f,
                                      .entry = 0.1f,
                                      .exit = 0.1f,
                                      .dry = 0.0f,
                                      .seed = seed + 42u},
                       (InkTone){.color = PAL_AO_HOT, .alpha = 0.95f}, 1.0f);
        }
        if (st->barrier_t > 0.0f) {
            const float rot = r->vfx_time * 1.6f;
            const float brad = rad + 9.5f;
            for (int k = 0; k < 2; ++k) {
                const float a0 = rot + (float)k * k_ent_pi;
                const float a1 = a0 + 1.85f;
                ink_arc_stroke(r, c, brad, a0, a1,
                               (BrushProfile){.w_max = 2.8f,
                                              .w_min_ratio = 0.32f,
                                              .entry = 0.16f,
                                              .exit = 0.28f,
                                              .dry = 0.18f,
                                              .seed = seed + 50u + (uint32_t)k},
                               (InkTone){.color = PAL_SUMI_LIGHT, .alpha = 0.85f});
                ink_arc_stroke(r, c, brad - 1.2f, a0 + 0.08f, a1 - 0.08f,
                               (BrushProfile){.w_max = 1.6f,
                                              .w_min_ratio = 0.38f,
                                              .entry = 0.14f,
                                              .exit = 0.22f,
                                              .dry = 0.0f,
                                              .seed = seed + 52u + (uint32_t)k},
                               (InkTone){.color = PAL_GOFUN, .alpha = 0.95f});

                /* Small orbiting gofun talisman slip */
                const float ta = a1 + 0.62f;
                const Vector2 tc = {c.x + cosf(ta) * (brad + 1.5f), c.y + sinf(ta) * (brad + 1.5f)};
                const Vector2 td = {-sinf(ta), cosf(ta)};
                const Vector2 tn = {cosf(ta), sinf(ta)};
                const Vector2 slip[4] = {
                    {tc.x - td.x * 5.0f - tn.x * 3.0f, tc.y - td.y * 5.0f - tn.y * 3.0f},
                    {tc.x + td.x * 5.0f - tn.x * 2.6f, tc.y + td.y * 5.0f - tn.y * 2.6f},
                    {tc.x + td.x * 4.6f + tn.x * 3.0f, tc.y + td.y * 4.6f + tn.y * 3.0f},
                    {tc.x - td.x * 4.8f + tn.x * 2.8f, tc.y - td.y * 4.8f + tn.y * 2.8f},
                };
                ink_fill_poly(r, slip, 4, pal_color_alpha(PAL_GOFUN, 0.96f));
                ink_outline_tone(r, slip, 4, true, 1.8f, k_shade_dir,
                                 (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.90f},
                                 seed + 54u + (uint32_t)k);
                const Vector2 glyph[2] = {
                    {tc.x - td.x * 2.6f, tc.y - td.y * 2.6f},
                    {tc.x + td.x * 2.6f, tc.y + td.y * 2.6f},
                };
                ink_stroke(r, glyph, 2,
                           (BrushProfile){.w_max = 1.4f,
                                          .w_min_ratio = 0.40f,
                                          .entry = 0.15f,
                                          .exit = 0.25f,
                                          .dry = 0.0f,
                                          .seed = seed + 56u + (uint32_t)k},
                           (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.92f}, 1.0f);
            }
        }
    }

    /* The blow leaves a cut along the way it travelled, gone before the next one lands. */
    if (hp != NULL && hp->flash_t > 0.0f && hit != NULL && hit->hit_t < 0.16f) {
        const float u = hit->hit_t / 0.16f;
        const Vector2 d = {hit->hit_dx, hit->hit_dy};
        const float reach = rad * (0.95f + 0.45f * hit->hit_amp);
        const Vector2 slash[3] = {
            {c.x - d.x * reach - d.y * rad * 0.35f, c.y - d.y * reach + d.x * rad * 0.35f},
            {c.x + d.x * reach * 0.1f, c.y + d.y * reach * 0.1f},
            {c.x + d.x * reach * 1.25f - d.y * rad * 0.2f,
             c.y + d.y * reach * 1.25f + d.x * rad * 0.2f},
        };
        const float a = 1.0f - u * u;
        ink_stroke(r, slash, 3,
                   (BrushProfile){.w_max = 5.4f * (1.0f - 0.5f * u),
                                  .w_min_ratio = 0.22f,
                                  .entry = 0.20f,
                                  .exit = 0.42f,
                                  .dry = 0.2f,
                                  .seed = seed + 45u},
                   (InkTone){.color = PAL_GOFUN, .alpha = 0.94f * a}, 1.0f);
        ink_stroke(r, slash, 3,
                   (BrushProfile){.w_max = 2.0f,
                                  .w_min_ratio = 0.3f,
                                  .entry = 0.18f,
                                  .exit = 0.40f,
                                  .dry = 0.0f,
                                  .seed = seed + 46u},
                   (InkTone){.color = PAL_SHU, .alpha = 0.88f * a}, 1.0f);
    }
}

static void draw_enemy_archer(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                              uint32_t seed, int act_index, float alpha)
{
    const float cx = tr->x;
    const float cy = tr->y;
    const float rad = tr->radius > 6.0f ? tr->radius : 16.0f;
    const float ang = tr->facing;
    const float ca = cosf(ang);
    const float sa = sinf(ang);

    const Vector2 body[7] = {
        {cx - rad * 0.55f, cy - rad * 0.95f}, {cx + rad * 0.32f, cy - rad * 1.05f},
        {cx + rad * 0.72f, cy - rad * 0.25f}, {cx + rad * 0.55f, cy + rad * 0.92f},
        {cx - rad * 0.10f, cy + rad * 1.05f}, {cx - rad * 0.76f, cy + rad * 0.78f},
        {cx - rad * 0.80f, cy - rad * 0.18f},
    };
    ink_knockout(r, body, 7, 3.0f, act_index);
    draw_elite_rim(r, tr, en, seed);
    ink_wash(r, (Vector2){cx, cy - rad * 0.15f}, rad * 0.72f, rad * 0.92f, 0.12f,
             (InkTone){.color = PAL_SUMI_LIGHT, .alpha = 0.52f * alpha}, 2, seed + 1u);
    ink_wash(r, (Vector2){cx - rad * 0.1f, cy - rad * 0.52f}, rad * 0.52f, rad * 0.42f, -0.15f,
             (InkTone){.color = PAL_SUMI_HEAVY, .alpha = 0.46f * alpha}, 2, seed + 2u);
    ink_outline_tone(r, body, 7, true, 3.0f, k_shade_dir,
                     (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.96f * alpha}, seed + 3u);

    const float pull = en != NULL ? ink_clampf(en->windup, 0.0f, 1.0f) : 0.0f;
    const float bow_r = rad * 1.15f;
    const Vector2 bow[4] = {
        {cx + ca * (bow_r * 0.45f) - sa * bow_r, cy + sa * (bow_r * 0.45f) + ca * bow_r},
        {cx + ca * (bow_r * (1.05f - 0.15f * pull)) - sa * (bow_r * 0.35f),
         cy + sa * (bow_r * (1.05f - 0.15f * pull)) + ca * (bow_r * 0.35f)},
        {cx + ca * (bow_r * (1.05f - 0.15f * pull)) + sa * (bow_r * 0.35f),
         cy + sa * (bow_r * (1.05f - 0.15f * pull)) - ca * (bow_r * 0.35f)},
        {cx + ca * (bow_r * 0.45f) + sa * bow_r, cy + sa * (bow_r * 0.45f) - ca * bow_r},
    };
    ink_stroke(r, bow, 4,
               (BrushProfile){.w_max = 3.2f,
                              .w_min_ratio = 0.25f,
                              .entry = 0.15f,
                              .exit = 0.30f,
                              .dry = 0.2f,
                              .seed = seed + 4u},
               (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.95f * alpha}, 1.0f);

    if (pull > 0.05f) {
        const Vector2 arr[2] = {
            {cx - ca * (rad * 0.3f * pull), cy - sa * (rad * 0.3f * pull)},
            {cx + ca * (rad * 1.35f), cy + sa * (rad * 1.35f)},
        };
        ink_stroke(r, arr, 2,
                   (BrushProfile){.w_max = 2.6f,
                                  .w_min_ratio = 0.3f,
                                  .entry = 0.1f,
                                  .exit = 0.35f,
                                  .dry = 0.0f,
                                  .seed = seed + 5u},
                   (InkTone){.color = PAL_SHU, .alpha = 0.85f * alpha}, 1.0f);
    }

    render_draw_eye_brush(r, (Vector2){cx + ca * 4.0f, cy - rad * 0.35f + sa * 3.0f}, 3.4f,
                          PAL_GOFUN, alpha);
}

static void draw_enemy_lantern(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                               uint32_t seed, uint64_t ticks, int act_index, bool is_storm,
                               float alpha)
{
    const float cx = tr->x;
    const float cy = tr->y;
    const float rad = tr->radius > 6.0f ? tr->radius : 18.0f;
    const float pull = en != NULL ? ink_clampf(en->windup, 0.0f, 1.0f) : 0.0f;
    const float charge_boost = (en != NULL && en->charge_shots > 0) ? 0.22f * pull : 0.0f;
    const float pulse = 0.85f + 0.15f * sinf((float)ticks * 0.14f + (float)(seed & 15u)) +
                        0.28f * pull + charge_boost;

    const Vector2 body[8] = {
        {cx - rad * 0.42f, cy - rad * 1.08f}, {cx + rad * 0.48f, cy - rad * 1.02f},
        {cx + rad * 0.96f, cy - rad * 0.32f}, {cx + rad * 0.88f, cy + rad * 0.56f},
        {cx + rad * 0.38f, cy + rad * 1.04f}, {cx - rad * 0.46f, cy + rad * 0.96f},
        {cx - rad * 0.92f, cy + rad * 0.40f}, {cx - rad * 0.84f, cy - rad * 0.42f},
    };
    ink_knockout(r, body, 8, 3.0f, act_index);
    draw_elite_rim(r, tr, en, seed);
    ink_fill_poly(r, body, 8, pal_color_alpha(PAL_GOFUN, 0.88f * alpha));

    const PaletteId glow_outer = is_storm ? PAL_AO : PAL_SHU;
    const PaletteId glow_hot = is_storm ? PAL_AO_HOT : PAL_SHU_HOT;

    ink_wash(r, (Vector2){cx, cy + 1.0f}, rad * 0.56f * pulse, rad * 0.62f * pulse, 0.08f,
             (InkTone){.color = glow_outer, .alpha = 0.68f * alpha}, 2, seed + 1u);
    ink_wash(r, (Vector2){cx, cy + 1.0f}, rad * 0.30f * pulse, rad * 0.34f * pulse, -0.1f,
             (InkTone){.color = glow_hot, .alpha = 0.88f * alpha}, 1, seed + 2u);

    for (int rib = -1; rib <= 1; ++rib) {
        const float ry = cy + (float)rib * rad * 0.46f;
        const Vector2 pts[3] = {
            {cx - rad * 0.80f, ry},
            {cx, ry + (float)rib * 3.5f},
            {cx + rad * 0.82f, ry - 1.0f},
        };
        ink_stroke(r, pts, 3,
                   (BrushProfile){.w_max = 2.4f,
                                  .w_min_ratio = 0.35f,
                                  .entry = 0.15f,
                                  .exit = 0.25f,
                                  .dry = 0.2f,
                                  .seed = seed + 10u + (uint32_t)(rib + 1)},
                   (InkTone){.color = PAL_SUMI_HEAVY, .alpha = 0.72f * alpha}, 1.0f);
    }

    if (is_storm) {
        /* Flickering short azure lightning spark */
        const float jitter = ((ticks / 4u + seed) & 1u) ? 4.0f : -4.0f;
        const Vector2 spark[4] = {
            {cx - rad * 0.5f, cy + rad * 0.35f},
            {cx - 2.0f, cy + rad * 0.65f + jitter * 0.4f},
            {cx + 5.0f, cy + rad * 0.55f},
            {cx + rad * 0.65f, cy + rad * 1.05f + pull * 4.0f},
        };
        ink_stroke(r, spark, 4,
                   (BrushProfile){.w_max = 2.6f,
                                  .w_min_ratio = 0.30f,
                                  .entry = 0.1f,
                                  .exit = 0.35f,
                                  .dry = 0.0f,
                                  .seed = seed + 16u},
                   (InkTone){.color = PAL_AO_HOT, .alpha = 0.94f * alpha}, 1.0f);
    } else {
        const Vector2 tongue[3] = {
            {cx - 2.0f, cy + rad * 0.35f},
            {cx + 6.0f, cy + rad * 0.78f},
            {cx + 12.0f + pull * 5.0f, cy + rad * 1.18f},
        };
        ink_stroke(r, tongue, 3,
                   (BrushProfile){.w_max = 3.8f,
                                  .w_min_ratio = 0.22f,
                                  .entry = 0.1f,
                                  .exit = 0.45f,
                                  .dry = 0.1f,
                                  .seed = seed + 15u},
                   (InkTone){.color = PAL_SHU, .alpha = 0.92f * alpha}, 1.0f);
    }

    ink_outline_tone(r, body, 8, true, 3.0f, k_shade_dir,
                     (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.96f * alpha}, seed + 3u);
    render_draw_eye_brush(r, (Vector2){cx, cy - rad * 0.34f}, 5.0f, PAL_SUMI_SCORCH, alpha);
    render_draw_eye_brush(r, (Vector2){cx + 0.5f, cy - rad * 0.34f}, 2.2f, PAL_GOFUN, alpha);
}

static void draw_enemy_umbrella(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                                uint32_t seed, int act_index, float alpha)
{
    const float cx = tr->x;
    const float cy = tr->y;
    const float rad = tr->radius > 6.0f ? tr->radius : 20.0f;
    const float pull = en != NULL ? ink_clampf(en->windup, 0.0f, 1.0f) : 0.0f;
    const float squash = 1.0f - 0.16f * pull;

    const Vector2 canopy[7] = {
        {cx - rad * 1.12f, cy + rad * 0.10f * squash},
        {cx - rad * 0.65f, cy - rad * 0.72f * squash},
        {cx + rad * 0.06f, cy - rad * 1.08f * squash},
        {cx + rad * 0.78f, cy - rad * 0.62f * squash},
        {cx + rad * 1.06f, cy + rad * 0.18f * squash},
        {cx + rad * 0.28f, cy + rad * 0.32f * squash},
        {cx - rad * 0.36f, cy + rad * 0.36f * squash},
    };
    ink_knockout(r, canopy, 7, 3.2f, act_index);
    draw_elite_rim(r, tr, en, seed);
    ink_wash(r, (Vector2){cx, cy - rad * 0.22f}, rad * 0.98f, rad * 0.62f * squash, -0.08f,
             (InkTone){.color = PAL_SUMI_LIGHT, .alpha = 0.58f * alpha}, 2, seed + 1u);

    const Vector2 apex = {cx + rad * 0.04f, cy - rad * 1.04f * squash};
    for (int i = -2; i <= 2; ++i) {
        const Vector2 rib[2] = {apex, {cx + (float)i * rad * 0.44f, cy + rad * 0.22f * squash}};
        ink_stroke(r, rib, 2,
                   (BrushProfile){.w_max = 2.8f,
                                  .w_min_ratio = 0.30f,
                                  .entry = 0.12f,
                                  .exit = 0.35f,
                                  .dry = 0.22f,
                                  .seed = seed + 20u + (uint32_t)(i + 2)},
                   (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.85f * alpha}, 1.0f);
    }
    ink_outline_tone(r, canopy, 7, true, 3.5f, k_shade_dir,
                     (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.96f * alpha}, seed + 3u);

    const Vector2 leg[3] = {
        {cx - 1.0f, cy + rad * 0.24f},
        {cx - 4.0f, cy + rad * 0.78f},
        {cx + 5.0f, cy + rad * 1.15f},
    };
    ink_stroke(r, leg, 3,
               (BrushProfile){.w_max = 4.2f,
                              .w_min_ratio = 0.32f,
                              .entry = 0.1f,
                              .exit = 0.25f,
                              .dry = 0.1f,
                              .seed = seed + 28u},
               (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.94f * alpha}, 1.0f);

    render_draw_eye_brush(r, (Vector2){cx + rad * 0.08f, cy - rad * 0.24f}, 7.0f, PAL_GOFUN, alpha);
    render_draw_eye_brush(r, (Vector2){cx + rad * 0.10f, cy - rad * 0.24f}, 3.6f, PAL_SUMI_SCORCH,
                          alpha);
}

static void draw_enemy_kamaitachi(RenderState *r, const TransformComp *tr, const VelocityComp *vel,
                                  const EnemyComp *en, uint32_t seed, int act_index, float alpha)
{
    const float cx = tr->x;
    const float cy = tr->y;
    const float rad = tr->radius > 6.0f ? tr->radius : 16.0f;
    const float vx = vel != NULL ? vel->vx : cosf(tr->facing) * 120.0f;
    const float vy = vel != NULL ? vel->vy : sinf(tr->facing) * 120.0f;
    const float sp = sqrtf(vx * vx + vy * vy);
    const Vector2 dir = sp > 1.0f ? (Vector2){vx / sp, vy / sp} : (Vector2){1.0f, 0.0f};
    const Vector2 side = {-dir.y, dir.x};

    /* 0.3s pale-ink trailing afterimage behind motion */
    const Vector2 tail[4] = {
        {cx - dir.x * rad * 0.4f, cy - dir.y * rad * 0.4f},
        {cx - dir.x * rad * 1.4f + side.x * 7.0f, cy - dir.y * rad * 1.4f + side.y * 7.0f},
        {cx - dir.x * rad * 2.4f - side.x * 5.0f, cy - dir.y * rad * 2.4f - side.y * 5.0f},
        {cx - dir.x * rad * 3.1f, cy - dir.y * rad * 3.1f},
    };
    ink_stroke(r, tail, 4,
               (BrushProfile){.w_max = 5.0f,
                              .w_min_ratio = 0.18f,
                              .entry = 0.08f,
                              .exit = 0.65f,
                              .dry = 0.55f,
                              .seed = seed + 1u},
               (InkTone){.color = PAL_SUMI_CLEAR, .alpha = 0.58f * alpha}, 1.0f);

    /* Knockout polygon around sleek crescent body */
    const Vector2 ko[6] = {
        {cx + dir.x * rad * 1.15f, cy + dir.y * rad * 1.15f},
        {cx + side.x * rad * 0.95f, cy + side.y * rad * 0.95f},
        {cx - dir.x * rad * 0.95f + side.x * rad * 0.4f,
         cy - dir.y * rad * 0.95f + side.y * rad * 0.4f},
        {cx - dir.x * rad * 1.05f, cy - dir.y * rad * 1.05f},
        {cx - dir.x * rad * 0.7f - side.x * rad * 0.6f,
         cy - dir.y * rad * 0.7f - side.y * rad * 0.6f},
        {cx - side.x * rad * 0.85f, cy - side.y * rad * 0.85f},
    };
    ink_knockout(r, ko, 6, 3.0f, act_index);
    draw_elite_rim(r, tr, en, seed);

    ink_wash(r, (Vector2){cx, cy}, rad * 0.80f, rad * 0.52f, atan2f(dir.y, dir.x),
             (InkTone){.color = PAL_SUMI_LIGHT, .alpha = 0.48f * alpha}, 2, seed + 2u);

    /* 3 sharp sickle flick strokes (w_max = 3.0px) */
    for (int k = -1; k <= 1; ++k) {
        const float off = (float)k * rad * 0.42f;
        const Vector2 sickle[3] = {
            {cx - dir.x * rad * 0.85f + side.x * (off - 3.0f),
             cy - dir.y * rad * 0.85f + side.y * (off - 3.0f)},
            {cx + dir.x * rad * 0.15f + side.x * (off + (float)k * 6.0f),
             cy + dir.y * rad * 0.15f + side.y * (off + (float)k * 6.0f)},
            {cx + dir.x * rad * 1.15f + side.x * (off * 0.3f),
             cy + dir.y * rad * 1.15f + side.y * (off * 0.3f)},
        };
        ink_stroke(r, sickle, 3,
                   (BrushProfile){.w_max = 3.0f,
                                  .w_min_ratio = 0.20f,
                                  .entry = 0.15f,
                                  .exit = 0.55f,
                                  .dry = 0.25f,
                                  .seed = seed + 10u + (uint32_t)(k + 1)},
                   (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.96f * alpha}, 1.0f);
    }

    render_draw_eye_brush(r, (Vector2){cx + dir.x * rad * 0.35f, cy + dir.y * rad * 0.35f}, 3.2f,
                          PAL_GOFUN, alpha);
}

static void draw_enemy_stone_oni(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                                 uint32_t seed, int act_index, float alpha)
{
    const float cx = tr->x;
    const float cy = tr->y;
    const float rad = tr->radius > 8.0f ? tr->radius : 24.0f;

    /* Stocky angular rock-oni silhouette (thickest regular enemy: w_max = 6.0px) */
    const Vector2 body[8] = {
        {cx - rad * 0.88f, cy - rad * 0.42f}, {cx - rad * 0.48f, cy - rad * 0.98f},
        {cx + rad * 0.42f, cy - rad * 0.94f}, {cx + rad * 0.96f, cy - rad * 0.35f},
        {cx + rad * 0.86f, cy + rad * 0.68f}, {cx + rad * 0.30f, cy + rad * 0.98f},
        {cx - rad * 0.45f, cy + rad * 0.94f}, {cx - rad * 0.94f, cy + rad * 0.55f},
    };
    ink_knockout(r, body, 8, 4.0f, act_index);
    draw_elite_rim(r, tr, en, seed);

    ink_wash(r, (Vector2){cx, cy + 2.0f}, rad * 0.92f, rad * 0.88f, 0.06f,
             (InkTone){.color = PAL_SUMI_HEAVY, .alpha = 0.72f * alpha}, 2, seed + 1u);
    ink_wash(r, (Vector2){cx - 3.0f, cy - 3.0f}, rad * 0.65f, rad * 0.62f, -0.14f,
             (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.48f * alpha}, 2, seed + 2u);

    /* Angular Sesshu-style shunpo rock facets & cracks */
    const Vector2 cr1[3] = {{cx - rad * 0.55f, cy - rad * 0.15f},
                            {cx - rad * 0.08f, cy + rad * 0.08f},
                            {cx + rad * 0.50f, cy - rad * 0.22f}};
    const Vector2 cr2[2] = {{cx - rad * 0.22f, cy + rad * 0.24f},
                            {cx + rad * 0.32f, cy + rad * 0.60f}};
    ink_stroke(r, cr1, 3,
               (BrushProfile){.w_max = 3.2f,
                              .w_min_ratio = 0.28f,
                              .entry = 0.12f,
                              .exit = 0.35f,
                              .dry = 0.30f,
                              .seed = seed + 6u},
               (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.85f * alpha}, 1.0f);
    ink_stroke(r, cr2, 2,
               (BrushProfile){.w_max = 2.8f,
                              .w_min_ratio = 0.30f,
                              .entry = 0.12f,
                              .exit = 0.35f,
                              .dry = 0.30f,
                              .seed = seed + 7u},
               (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.80f * alpha}, 1.0f);

    /* Horns */
    const Vector2 lh[2] = {{cx - rad * 0.45f, cy - rad * 0.82f},
                           {cx - rad * 0.68f, cy - rad * 1.24f}};
    const Vector2 rh[2] = {{cx + rad * 0.42f, cy - rad * 0.78f},
                           {cx + rad * 0.66f, cy - rad * 1.20f}};
    const BrushProfile hp = {.w_max = 4.6f,
                             .w_min_ratio = 0.22f,
                             .entry = 0.10f,
                             .exit = 0.60f,
                             .dry = 0.15f,
                             .seed = seed + 8u};
    ink_stroke(r, lh, 2, hp, (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.96f * alpha}, 1.0f);
    ink_stroke(r, rh, 2, hp, (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.96f * alpha}, 1.0f);

    ink_outline_tone(r, body, 8, true, 6.0f, k_shade_dir,
                     (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.98f * alpha}, seed + 3u);

    const PaletteId eye_pal = (en != NULL && en->ai_state == 2) ? PAL_SHU_HOT : PAL_GOFUN;
    render_draw_eye_brush(r, (Vector2){cx - rad * 0.26f, cy - rad * 0.30f}, 4.8f, eye_pal, alpha);
    render_draw_eye_brush(r, (Vector2){cx + rad * 0.26f, cy - rad * 0.30f}, 4.8f, eye_pal, alpha);
    render_draw_stone_oni_quake(r, tr, en, seed, alpha);
}

void render_draw_charged_volley_cue(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                                    uint32_t seed, float alpha)
{
    if (tr == NULL || en == NULL || en->charge_shots <= 0) {
        return;
    }
    const float w = ink_clampf(en->windup, 0.0f, 1.0f);
    if (w <= 0.02f) {
        return;
    }
    const Vector2 c = {tr->x, tr->y};
    const float rad = tr->radius > 6.0f ? tr->radius : 16.0f;
    const float ring_r = rad * (1.75f - 0.35f * w);
    const float spin = r->vfx_time * 2.4f;
    for (int k = 0; k < 2; ++k) {
        const float a0 = spin + (float)k * k_ent_pi;
        ink_arc_stroke(r, c, ring_r, a0, a0 + 2.2f + 0.6f * w,
                       (BrushProfile){.w_max = 2.0f + 1.6f * w,
                                      .w_min_ratio = 0.30f,
                                      .entry = 0.12f,
                                      .exit = 0.35f,
                                      .dry = 0.25f,
                                      .seed = seed + 160u + (uint32_t)k},
                       (InkTone){.color = PAL_SHU, .alpha = (0.35f + 0.55f * w) * alpha});
    }

    const int n = en->charge_shots > 3 ? 3 : en->charge_shots;
    const float step = enemy_charged_volley_step_rad(en->def_id);
    const float reach = rad * (1.3f + 1.5f * w);
    for (int k = 0; k < n; ++k) {
        const float a = enemy_volley_ray_angle(tr->facing, k, n, step);
        const Vector2 dir = {cosf(a), sinf(a)};
        const Vector2 pts[2] = {
            {c.x + dir.x * rad * 1.15f, c.y + dir.y * rad * 1.15f},
            {c.x + dir.x * (rad * 1.15f + reach), c.y + dir.y * (rad * 1.15f + reach)},
        };
        ink_stroke(r, pts, 2,
                   (BrushProfile){.w_max = 2.6f,
                                  .w_min_ratio = 0.20f,
                                  .entry = 0.08f,
                                  .exit = 0.60f,
                                  .dry = 0.30f,
                                  .seed = seed + 170u + (uint32_t)k},
                   (InkTone){.color = w > 0.7f ? PAL_SHU_HOT : PAL_SHU,
                             .alpha = (0.30f + 0.60f * w) * alpha},
                   1.0f);
    }
}

void render_draw_stone_oni_quake(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                                 uint32_t seed, float alpha)
{
    if (tr == NULL || en == NULL) {
        return;
    }
    const Vector2 c = {tr->x, tr->y};
    const float rad = tr->radius > 8.0f ? tr->radius : 24.0f;
    const Vector2 dir = {cosf(tr->facing), sinf(tr->facing)};
    const Vector2 side = {-dir.y, dir.x};

    if (en->ai_state == 2) {
        const float w = ink_clampf(en->windup, 0.0f, 1.0f);
        const float closing = rad * (2.4f - 1.0f * w);
        ink_arc_stroke(r, c, closing, 0.0f, k_ent_two_pi,
                       (BrushProfile){.w_max = 2.2f + 2.0f * w,
                                      .w_min_ratio = 0.35f,
                                      .entry = 0.10f,
                                      .exit = 0.20f,
                                      .dry = 0.40f,
                                      .seed = seed + 180u},
                       (InkTone){.color = PAL_SUMI_DARK, .alpha = (0.25f + 0.45f * w) * alpha});
        ink_arc_stroke(r, c, rad * 1.30f, 0.0f, k_ent_two_pi,
                       (BrushProfile){.w_max = 1.8f + 2.4f * w,
                                      .w_min_ratio = 0.30f,
                                      .entry = 0.12f,
                                      .exit = 0.25f,
                                      .dry = 0.20f,
                                      .seed = seed + 181u},
                       (InkTone){.color = w > 0.75f ? PAL_SHU_HOT : PAL_SHU,
                                 .alpha = (0.30f + 0.60f * w) * alpha});

        /* Ground-crack lane shows the full charge reach so the lunge is never a surprise. */
        const float lane = 176.0f * (0.35f + 0.65f * w);
        const Vector2 a = {c.x + dir.x * rad * 1.2f, c.y + dir.y * rad * 1.2f};
        const Vector2 b = {a.x + dir.x * lane, a.y + dir.y * lane};
        ink_dashed_stroke(r, a, b, 14.0f, 9.0f, 2.4f + 1.4f * w,
                          (InkTone){.color = PAL_SHU, .alpha = (0.28f + 0.50f * w) * alpha},
                          seed + 182u);
        const float head = 12.0f + 6.0f * w;
        for (int k = -1; k <= 1; k += 2) {
            const Vector2 barb[2] = {
                b,
                {b.x - dir.x * head + side.x * head * 0.6f * (float)k,
                 b.y - dir.y * head + side.y * head * 0.6f * (float)k},
            };
            ink_stroke(r, barb, 2,
                       (BrushProfile){.w_max = 2.8f,
                                      .w_min_ratio = 0.25f,
                                      .entry = 0.10f,
                                      .exit = 0.45f,
                                      .dry = 0.20f,
                                      .seed = seed + 184u + (uint32_t)(k + 1)},
                       (InkTone){.color = PAL_SHU, .alpha = (0.35f + 0.55f * w) * alpha}, 1.0f);
        }
    } else if (en->ai_state == 3) {
        for (int k = -1; k <= 1; ++k) {
            const float off = (float)k * rad * 0.55f;
            const Vector2 streak[2] = {
                {c.x - dir.x * rad * 1.0f + side.x * off, c.y - dir.y * rad * 1.0f + side.y * off},
                {c.x - dir.x * rad * (2.4f - 0.4f * fabsf((float)k)) + side.x * off,
                 c.y - dir.y * rad * (2.4f - 0.4f * fabsf((float)k)) + side.y * off},
            };
            ink_stroke(r, streak, 2,
                       (BrushProfile){.w_max = 4.0f,
                                      .w_min_ratio = 0.18f,
                                      .entry = 0.08f,
                                      .exit = 0.65f,
                                      .dry = 0.55f,
                                      .seed = seed + 190u + (uint32_t)(k + 1)},
                       (InkTone){.color = PAL_SUMI_LIGHT, .alpha = 0.70f * alpha}, 1.0f);
        }
    }
}

static Vector2 dasher_point(Vector2 base, Vector2 fwd, Vector2 lat, float f, float l)
{
    return (Vector2){base.x + fwd.x * f + lat.x * l, base.y + fwd.y * f + lat.y * l};
}

static void draw_enemy_shadow_dasher(RenderState *r, const TransformComp *tr,
                                     const VelocityComp *vel, const EnemyComp *en, uint32_t seed,
                                     int act_index, float alpha)
{
    const float cx = tr->x;
    const float cy = tr->y;
    const float rad = tr->radius > 6.0f ? tr->radius : 14.0f;
    /* Visual scale matches the sprite-backed yokai (~46px swept cloak) while keeping hitbox 14px.
     */
    const float vr = rad * 1.45f;
    const bool dashing = en != NULL && en->ai_state == 2;
    const float w = (en != NULL && en->ai_state == 1) ? ink_clampf(en->windup, 0.0f, 1.0f) : 0.0f;
    const float vx = vel != NULL ? vel->vx : 0.0f;
    const float vy = vel != NULL ? vel->vy : 0.0f;
    const float sp = sqrtf(vx * vx + vy * vy);
    const Vector2 dir = (dashing || w > 0.0f || sp < 20.0f)
                            ? (Vector2){cosf(tr->facing), sinf(tr->facing)}
                            : (Vector2){vx / sp, vy / sp};
    const Vector2 side = {-dir.y, dir.x};

    if (dashing) {
        for (int k = 3; k >= 1; --k) {
            const float back = vr * 1.15f * (float)k;
            ink_wash(
                r, (Vector2){cx - dir.x * back, cy - dir.y * back}, vr * 0.95f, vr * 0.52f,
                atan2f(dir.y, dir.x),
                (InkTone){.color = PAL_SUMI_HEAVY, .alpha = (0.42f - 0.11f * (float)k) * alpha}, 1,
                seed + 200u + (uint32_t)k);
        }
    }

    /* Trailing torn shadow-cloak ribbons */
    const float trail_len = dashing ? 4.4f : (1.75f + ink_clampf(sp / 135.0f, 0.0f, 1.0f) * 1.15f);
    for (int k = -1; k <= 1; k += 2) {
        const Vector2 ribbon[3] = {
            {cx - dir.x * vr * 0.45f + side.x * vr * 0.36f * (float)k,
             cy - dir.y * vr * 0.45f + side.y * vr * 0.36f * (float)k},
            {cx - dir.x * vr * (trail_len * 0.55f) + side.x * vr * 0.58f * (float)k,
             cy - dir.y * vr * (trail_len * 0.55f) + side.y * vr * 0.58f * (float)k},
            {cx - dir.x * vr * trail_len + side.x * vr * 0.24f * (float)k,
             cy - dir.y * vr * trail_len + side.y * vr * 0.24f * (float)k},
        };
        ink_stroke(r, ribbon, 3,
                   (BrushProfile){.w_max = dashing ? 5.2f : 4.0f,
                                  .w_min_ratio = 0.14f,
                                  .entry = 0.08f,
                                  .exit = 0.68f,
                                  .dry = 0.48f,
                                  .seed = seed + 210u + (uint32_t)(k + 1)},
                   (InkTone){.color = PAL_SUMI_DARK, .alpha = (dashing ? 0.84f : 0.62f) * alpha},
                   1.0f);
    }

    /* Crouching squashes the body along the dash line and leans it back like a drawn bow. */
    const float stretch = dashing ? 1.24f : (1.0f - 0.20f * w);
    const float girth = dashing ? 0.80f : (1.0f + 0.14f * w);
    const float back_shift = w * vr * 0.26f;
    const Vector2 base = {cx - dir.x * back_shift, cy - dir.y * back_shift};
    const Vector2 fwd = {dir.x * vr * stretch, dir.y * vr * stretch};
    const Vector2 lat = {side.x * vr * girth, side.y * vr * girth};
    const Vector2 body[8] = {
        dasher_point(base, fwd, lat, 1.32f, 0.0f),    dasher_point(base, fwd, lat, 0.42f, 0.72f),
        dasher_point(base, fwd, lat, -0.52f, 0.88f),  dasher_point(base, fwd, lat, -1.12f, 0.44f),
        dasher_point(base, fwd, lat, -0.78f, 0.0f),   dasher_point(base, fwd, lat, -1.12f, -0.44f),
        dasher_point(base, fwd, lat, -0.52f, -0.88f), dasher_point(base, fwd, lat, 0.42f, -0.72f),
    };
    const Vector2 cowl[5] = {
        dasher_point(base, fwd, lat, 1.05f, 0.0f),   dasher_point(base, fwd, lat, 0.30f, 0.62f),
        dasher_point(base, fwd, lat, -0.48f, 0.56f), dasher_point(base, fwd, lat, -0.48f, -0.56f),
        dasher_point(base, fwd, lat, 0.30f, -0.62f),
    };
    const Vector2 sash[3] = {
        dasher_point(base, fwd, lat, -0.18f, -0.64f),
        dasher_point(base, fwd, lat, 0.08f, 0.0f),
        dasher_point(base, fwd, lat, -0.18f, 0.64f),
    };

    ink_knockout(r, body, 8, 3.8f, act_index);
    draw_elite_rim(r, tr, en, seed);
    ink_fill_poly(r, body, 8, pal_color_alpha(PAL_SUMI_DARK, 0.88f * alpha));
    ink_wash(r, base, vr * 0.92f * stretch, vr * 0.62f * girth, atan2f(dir.y, dir.x),
             (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.62f * alpha}, 2, seed + 220u);
    ink_fill_poly(r, cowl, 5, pal_color_alpha(PAL_SUMI_SCORCH, 0.94f * alpha));
    ink_stroke(r, sash, 3,
               (BrushProfile){.w_max = 3.2f,
                              .w_min_ratio = 0.30f,
                              .entry = 0.14f,
                              .exit = 0.24f,
                              .dry = 0.12f,
                              .seed = seed + 222u},
               (InkTone){.color = w > 0.05f ? PAL_SHU_HOT : PAL_SHU, .alpha = 0.88f * alpha}, 1.0f);
    ink_outline_tone(r, body, 8, true, 3.4f, k_shade_dir,
                     (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.98f * alpha}, seed + 221u);

    const Vector2 eye = dasher_point(base, fwd, lat, 0.56f, 0.0f);
    render_draw_eye_brush(r, eye, 4.0f + 1.6f * w, w > 0.05f ? PAL_SHU_HOT : PAL_GOFUN, alpha);

    if (w > 0.02f) {
        const float lane = vr * (2.2f + 4.8f * w);
        const Vector2 a = {cx + dir.x * vr * 1.45f, cy + dir.y * vr * 1.45f};
        const Vector2 b = {a.x + dir.x * lane, a.y + dir.y * lane};
        ink_dashed_stroke(r, a, b, 10.0f, 7.0f, 2.0f + 1.5f * w,
                          (InkTone){.color = PAL_SHU, .alpha = (0.35f + 0.55f * w) * alpha},
                          seed + 230u);
        const Vector2 glint[2] = {
            {eye.x - side.x * 6.5f * w - dir.x * 3.5f, eye.y - side.y * 6.5f * w - dir.y * 3.5f},
            {eye.x + side.x * 6.5f * w + dir.x * 3.5f, eye.y + side.y * 6.5f * w + dir.y * 3.5f},
        };
        ink_stroke(r, glint, 2,
                   (BrushProfile){.w_max = 2.0f + 1.4f * w,
                                  .w_min_ratio = 0.3f,
                                  .entry = 0.2f,
                                  .exit = 0.2f,
                                  .dry = 0.0f,
                                  .seed = seed + 231u},
                   (InkTone){.color = PAL_SHU_HOT, .alpha = 0.92f * w * alpha}, 1.0f);
    }
}

static void draw_enemy_iron_diver(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                                  uint32_t seed, int act_index, float alpha)
{
    const float rad = tr->radius > 8.0f ? tr->radius : 22.0f;
    const float vr = rad * 1.18f;
    const int32_t st = en != NULL ? en->ai_state : 0;
    const bool windup = st == 1;
    const bool diving = st == 2;
    const bool recover = st == 3;
    const bool broken = iron_diver_is_armor_broken(en);
    const float w = (en != NULL && windup) ? ink_clampf(en->windup, 0.0f, 1.0f) : 0.0f;
    const float dive_u =
        (en != NULL && diving) ? ink_clampf(1.0f - en->fire_cd / 0.42f, 0.0f, 1.0f) : 0.0f;
    const float lift = iron_diver_visual_lift_px(en);

    /* Landing target reticle & jump arc during windup and airborne dive. */
    if ((windup || diving) && en != NULL && isfinite(en->target_x) && isfinite(en->target_y)) {
        const Vector2 target = {en->target_x, en->target_y};
        const Vector2 ground = {tr->x, tr->y};
        const float cue = diving ? 1.0f : w;
        const PaletteId ring_pal = diving ? PAL_SHU_HOT : PAL_SHU;
        const float outer_r = rad * (diving ? 1.25f : (2.25f - 1.05f * w));
        ink_arc_stroke(r, target, outer_r, 0.0f, k_ent_two_pi,
                       (BrushProfile){.w_max = 2.4f + 2.2f * cue,
                                      .w_min_ratio = 0.30f,
                                      .entry = 0.10f,
                                      .exit = 0.18f,
                                      .dry = 0.22f,
                                      .seed = seed + 250u},
                       (InkTone){.color = ring_pal, .alpha = (0.42f + 0.50f * cue) * alpha});
        ink_arc_stroke(r, target, rad * 0.65f, 0.0f, k_ent_two_pi,
                       (BrushProfile){.w_max = 1.8f + 1.4f * cue,
                                      .w_min_ratio = 0.30f,
                                      .entry = 0.12f,
                                      .exit = 0.20f,
                                      .dry = 0.15f,
                                      .seed = seed + 251u},
                       (InkTone){.color = PAL_KIN, .alpha = (0.35f + 0.45f * cue) * alpha});
        ink_dashed_stroke(r, ground, target, 12.0f, 8.0f, 2.2f + 1.2f * cue,
                          (InkTone){.color = ring_pal, .alpha = (0.38f + 0.45f * cue) * alpha},
                          seed + 252u);
    }

    /* Ground shadow underneath when airborne. */
    if (diving) {
        const float sh_scale = 1.0f - 0.35f * sinf(k_ent_pi * dive_u);
        ink_wash(r, (Vector2){tr->x, tr->y}, vr * 1.05f * sh_scale, vr * 0.52f * sh_scale, 0.0f,
                 (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.48f * alpha}, 1, seed + 254u);
    }

    const float crouch = windup ? (vr * 0.16f * w) : (recover ? vr * 0.10f : 0.0f);
    const float cx = tr->x;
    const float cy = tr->y - lift + crouch;
    const float face_x = cosf(tr->facing) < 0.0f ? -1.0f : 1.0f;

    /* Sculpted samurai-oni kabuto & layered iron pauldrons (sode) silhouette. */
    const Vector2 armor[8] = {
        {cx, cy - vr * 1.06f},
        {cx + vr * 0.62f, cy - vr * 0.72f},
        {cx + vr * 1.14f, cy - vr * 0.10f},
        {cx + vr * 0.86f, cy + vr * 0.76f},
        {cx, cy + vr * 0.98f},
        {cx - vr * 0.86f, cy + vr * 0.76f},
        {cx - vr * 1.14f, cy - vr * 0.10f},
        {cx - vr * 0.62f, cy - vr * 0.72f},
    };
    const Vector2 torso[6] = {
        {cx - vr * 0.54f, cy - vr * 0.20f}, {cx + vr * 0.54f, cy - vr * 0.20f},
        {cx + vr * 0.62f, cy + vr * 0.34f}, {cx + vr * 0.42f, cy + vr * 0.74f},
        {cx - vr * 0.42f, cy + vr * 0.74f}, {cx - vr * 0.62f, cy + vr * 0.34f},
    };
    /* Sweeping crescent kabuto crest (kuwagata horns) with central maedate disk. */
    const Vector2 horn_l[3] = {
        {cx - vr * 0.12f, cy - vr * 0.84f},
        {cx - vr * 0.78f, cy - vr * 1.18f},
        {cx - vr * 1.08f, cy - vr * 1.66f},
    };
    const Vector2 horn_r[3] = {
        {cx + vr * 0.12f, cy - vr * 0.84f},
        {cx + vr * 0.78f, cy - vr * 1.18f},
        {cx + vr * 1.08f, cy - vr * 1.66f},
    };

    ink_knockout(r, armor, 8, 4.6f, act_index);
    if (!diving) {
        draw_elite_rim(r, tr, en, seed);
    }
    ink_fill_poly(r, armor, 8,
                  pal_color_alpha(broken ? PAL_SUMI_HEAVY : PAL_SUMI_SCORCH, 0.94f * alpha));
    ink_wash(r, (Vector2){cx, cy - vr * 0.20f}, vr * 0.86f, vr * 0.66f, 0.0f,
             (InkTone){.color = broken ? PAL_SUMI_LIGHT : PAL_SUMI_DARK, .alpha = 0.62f * alpha}, 2,
             seed + 255u);
    ink_fill_poly(r, torso, 6,
                  pal_color_alpha(broken ? PAL_SUMI_LIGHT : PAL_SUMI_DARK, 0.72f * alpha));
    ink_outline_tone(r, armor, 8, true, 4.4f, k_shade_dir,
                     (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.98f * alpha}, seed + 256u);

    /* Bold dark-rimmed crescent kabuto horns so they read sharply on both light and dark stages. */
    const PaletteId horn_pal = broken ? PAL_SHU : PAL_KIN;
    ink_stroke(r, horn_l, 3,
               (BrushProfile){.w_max = 6.8f,
                              .w_min_ratio = 0.22f,
                              .entry = 0.10f,
                              .exit = 0.55f,
                              .dry = 0.08f,
                              .seed = seed + 257u},
               (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.96f * alpha}, 1.0f);
    ink_stroke(r, horn_r, 3,
               (BrushProfile){.w_max = 6.8f,
                              .w_min_ratio = 0.22f,
                              .entry = 0.10f,
                              .exit = 0.55f,
                              .dry = 0.08f,
                              .seed = seed + 258u},
               (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.96f * alpha}, 1.0f);
    ink_stroke(r, horn_l, 3,
               (BrushProfile){.w_max = 3.8f,
                              .w_min_ratio = 0.20f,
                              .entry = 0.12f,
                              .exit = 0.60f,
                              .dry = 0.08f,
                              .seed = seed + 259u},
               (InkTone){.color = horn_pal, .alpha = 0.96f * alpha}, 1.0f);
    ink_stroke(r, horn_r, 3,
               (BrushProfile){.w_max = 3.8f,
                              .w_min_ratio = 0.20f,
                              .entry = 0.12f,
                              .exit = 0.60f,
                              .dry = 0.08f,
                              .seed = seed + 260u},
               (InkTone){.color = horn_pal, .alpha = 0.96f * alpha}, 1.0f);
    /* Central golden/vermilion maedate crest boss. */
    render_draw_eye_brush(r, (Vector2){cx, cy - vr * 0.84f}, 4.8f,
                          broken ? PAL_SHU_HOT : PAL_KIN_HOT, alpha);

    /* Curved kabuto visor brim & tiered lamellar chest plates (do). */
    const Vector2 brim[3] = {
        {cx - vr * 0.72f, cy - vr * 0.26f},
        {cx, cy - vr * 0.10f},
        {cx + vr * 0.72f, cy - vr * 0.26f},
    };
    const Vector2 plate_mid[3] = {
        {cx - vr * 0.58f, cy + vr * 0.22f},
        {cx, cy + vr * 0.34f},
        {cx + vr * 0.58f, cy + vr * 0.22f},
    };
    const Vector2 plate_low[3] = {
        {cx - vr * 0.44f, cy + vr * 0.56f},
        {cx, cy + vr * 0.66f},
        {cx + vr * 0.44f, cy + vr * 0.56f},
    };
    const PaletteId trim_pal = broken ? PAL_KIN_HOT : PAL_GOFUN;
    ink_stroke(r, brim, 3,
               (BrushProfile){.w_max = 2.8f,
                              .w_min_ratio = 0.32f,
                              .entry = 0.15f,
                              .exit = 0.15f,
                              .dry = 0.10f,
                              .seed = seed + 261u},
               (InkTone){.color = trim_pal, .alpha = 0.84f * alpha}, 1.0f);
    ink_stroke(r, plate_mid, 3,
               (BrushProfile){.w_max = 2.2f,
                              .w_min_ratio = 0.30f,
                              .entry = 0.15f,
                              .exit = 0.15f,
                              .dry = 0.18f,
                              .seed = seed + 262u},
               (InkTone){.color = broken ? PAL_SHU : PAL_KIN, .alpha = 0.74f * alpha}, 1.0f);
    ink_stroke(r, plate_low, 3,
               (BrushProfile){.w_max = 2.0f,
                              .w_min_ratio = 0.30f,
                              .entry = 0.15f,
                              .exit = 0.15f,
                              .dry = 0.18f,
                              .seed = seed + 263u},
               (InkTone){.color = broken ? PAL_SHU : PAL_KIN, .alpha = 0.68f * alpha}, 1.0f);

    /* Fierce glowing vermilion visor eyes under the kabuto brim. */
    const PaletteId eye_pal = (windup || diving) ? PAL_SHU_HOT : PAL_SHU;
    const float ex_base = cx + face_x * vr * 0.14f;
    render_draw_eye_brush(r, (Vector2){ex_base - vr * 0.28f, cy - vr * 0.46f}, 4.4f, eye_pal,
                          alpha);
    render_draw_eye_brush(r, (Vector2){ex_base + vr * 0.28f, cy - vr * 0.46f}, 4.4f, eye_pal,
                          alpha);
    if (windup || diving) {
        render_draw_eye_brush(r, (Vector2){ex_base - vr * 0.28f, cy - vr * 0.46f}, 2.0f, PAL_GOFUN,
                              alpha);
        render_draw_eye_brush(r, (Vector2){ex_base + vr * 0.28f, cy - vr * 0.46f}, 2.0f, PAL_GOFUN,
                              alpha);
    }

    /* Clear state signifiers: intact iron guard arcs vs shattered golden break arcs / parry ring.
     */
    const Vector2 body_c = {cx, cy};
    if (broken) {
        const float spin = r->vfx_time * 3.2f;
        for (int k = 0; k < 3; ++k) {
            const float a0 = spin + (float)k * (k_ent_two_pi / 3.0f);
            ink_arc_stroke(r, body_c, vr * 1.32f, a0, a0 + 1.15f,
                           (BrushProfile){.w_max = 3.8f,
                                          .w_min_ratio = 0.25f,
                                          .entry = 0.12f,
                                          .exit = 0.25f,
                                          .dry = 0.20f,
                                          .seed = seed + 264u + (uint32_t)k},
                           (InkTone){.color = PAL_KIN_HOT, .alpha = 0.94f * alpha});
        }
        const Vector2 crack[3] = {
            {cx - vr * 0.65f, cy - vr * 0.60f},
            {cx + vr * 0.08f, cy + vr * 0.04f},
            {cx + vr * 0.62f, cy + vr * 0.64f},
        };
        ink_stroke(r, crack, 3,
                   (BrushProfile){.w_max = 3.4f,
                                  .w_min_ratio = 0.20f,
                                  .entry = 0.10f,
                                  .exit = 0.30f,
                                  .dry = 0.0f,
                                  .seed = seed + 268u},
                   (InkTone){.color = PAL_SHU_HOT, .alpha = 0.94f * alpha}, 1.0f);
    } else if (recover) {
        ink_arc_stroke(r, body_c, vr * 1.30f, 0.0f, k_ent_two_pi,
                       (BrushProfile){.w_max = 3.4f,
                                      .w_min_ratio = 0.32f,
                                      .entry = 0.12f,
                                      .exit = 0.20f,
                                      .dry = 0.16f,
                                      .seed = seed + 269u},
                       (InkTone){.color = PAL_KIN_HOT, .alpha = 0.92f * alpha});
    } else {
        /* Two heavy curved iron-ward side brackets indicating fluid-resistant armor. */
        ink_arc_stroke(r, body_c, vr * 1.30f, -0.78f, 0.78f,
                       (BrushProfile){.w_max = 3.2f,
                                      .w_min_ratio = 0.35f,
                                      .entry = 0.15f,
                                      .exit = 0.15f,
                                      .dry = 0.15f,
                                      .seed = seed + 270u},
                       (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.78f * alpha});
        ink_arc_stroke(r, body_c, vr * 1.30f, k_ent_pi - 0.78f, k_ent_pi + 0.78f,
                       (BrushProfile){.w_max = 3.2f,
                                      .w_min_ratio = 0.35f,
                                      .entry = 0.15f,
                                      .exit = 0.15f,
                                      .dry = 0.15f,
                                      .seed = seed + 271u},
                       (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.78f * alpha});
    }
}

static void draw_enemy_ink_leech(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                                 uint32_t seed, int act_index, float alpha)
{
    /* Sole exception with NO ink_outline: knockout + 3-layer ink_wash + 2 gofun eyes */
    const float cx = tr->x;
    const float cy = tr->y;
    const float absorbed = en != NULL ? ink_clampf(en->absorbed_ink, 0.0f, 3.0f) : 0.0f;
    const float base_rad = tr->radius > 6.0f ? tr->radius : 18.0f;
    const float rad = base_rad * (1.0f + absorbed * 0.18f);

    Vector2 ko[8];
    for (int i = 0; i < 8; ++i) {
        const float a = k_ent_two_pi * (float)i / 8.0f;
        const float j = 0.88f + 0.24f * ((float)((seed + (uint32_t)i * 13u) & 7u) / 7.0f);
        ko[i] = (Vector2){cx + cosf(a) * rad * j, cy + sinf(a) * rad * j};
    }
    ink_knockout(r, ko, 8, 3.5f, act_index);
    draw_elite_rim(r, tr, en, seed);

    ink_wash(r, (Vector2){cx, cy}, rad * 1.05f, rad * 0.94f, 0.25f,
             (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.80f * alpha}, 3, seed + 1u);
    ink_wash(r, (Vector2){cx + 2.0f, cy - 1.5f}, rad * 0.68f, rad * 0.62f, -0.4f,
             (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.72f * alpha}, 2, seed + 2u);

    render_draw_eye_brush(r, (Vector2){cx - rad * 0.24f, cy - rad * 0.14f}, 4.2f, PAL_GOFUN, alpha);
    render_draw_eye_brush(r, (Vector2){cx + rad * 0.26f, cy - rad * 0.10f}, 3.6f, PAL_GOFUN, alpha);
}

static void draw_enemy_ofuda_fox(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                                 uint32_t seed, uint64_t ticks, int act_index, float alpha)
{
    const float cx = tr->x;
    const float cy = tr->y;
    const float rad = tr->radius > 6.0f ? tr->radius : 17.0f;
    const float pull = en != NULL ? ink_clampf(en->windup, 0.0f, 1.0f) : 0.0f;
    const float sway = sinf((float)ticks * 0.12f + (float)(seed & 31u)) * 6.5f;

    /* Gofun fox mask silhouette with tall pointed ears & tapered snout */
    const Vector2 mask[9] = {
        {cx - rad * 0.88f, cy - rad * 0.12f},
        {cx - rad * 0.72f, cy - rad * 1.18f}, /* left ear tip */
        {cx - rad * 0.22f, cy - rad * 0.62f},
        {cx + rad * 0.24f, cy - rad * 0.64f},
        {cx + rad * 0.76f, cy - rad * 1.14f}, /* right ear tip */
        {cx + rad * 0.92f, cy - rad * 0.06f},
        {cx + rad * 0.48f, cy + rad * 0.68f},
        {cx + rad * 0.04f, cy + rad * 1.04f}, /* pointed chin */
        {cx - rad * 0.48f, cy + rad * 0.62f},
    };
    ink_knockout(r, mask, 9, 3.5f, act_index);
    draw_elite_rim(r, tr, en, seed);

    /* Sweeping brush-flick fox tail swaying behind mask */
    const Vector2 tail[4] = {
        {cx + rad * 0.35f, cy + rad * 0.55f},
        {cx + rad * 1.05f, cy + rad * 0.72f + sway * 0.35f},
        {cx + rad * 1.62f, cy + rad * 0.22f + sway * 0.75f},
        {cx + rad * 1.95f, cy - rad * 0.38f + sway},
    };
    ink_wash(r, (Vector2){cx + rad * 1.15f, cy + rad * 0.42f + sway * 0.4f}, rad * 0.75f,
             rad * 0.34f, -0.35f, (InkTone){.color = PAL_SUMI_LIGHT, .alpha = 0.46f * alpha}, 2,
             seed + 1u);
    ink_stroke(r, tail, 4,
               (BrushProfile){.w_max = 8.2f,
                              .w_min_ratio = 0.16f,
                              .entry = 0.14f,
                              .exit = 0.58f,
                              .dry = 0.48f,
                              .seed = seed + 2u},
               (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.94f * alpha}, 1.0f);

    /* Mask fill + subtle pale shading + crisp 3px dark sumi outline */
    ink_fill_poly(r, mask, 9, pal_color_alpha(PAL_GOFUN, 0.96f * alpha));
    ink_wash(r, (Vector2){cx + 1.5f, cy + 2.0f}, rad * 0.52f, rad * 0.50f, 0.10f,
             (InkTone){.color = PAL_SUMI_CLEAR, .alpha = 0.30f * alpha}, 1, seed + 3u);
    ink_outline_tone(r, mask, 9, true, 3.0f, k_shade_dir,
                     (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.98f * alpha}, seed + 4u);

    /* Narrow fox eyes + single vermilion eye-corner brush accent */
    render_draw_eye_brush(r, (Vector2){cx - rad * 0.30f, cy - rad * 0.04f}, 4.2f, PAL_SUMI_SCORCH,
                          alpha);
    render_draw_eye_brush(r, (Vector2){cx + rad * 0.32f, cy - rad * 0.06f}, 4.2f, PAL_SUMI_SCORCH,
                          alpha);
    const Vector2 l_shu[2] = {
        {cx - rad * 0.44f, cy - rad * 0.08f},
        {cx - rad * 0.64f, cy - rad * 0.24f},
    };
    const Vector2 r_shu[2] = {
        {cx + rad * 0.46f, cy - rad * 0.10f},
        {cx + rad * 0.66f, cy - rad * 0.26f},
    };
    const BrushProfile shu_p = {.w_max = 2.4f,
                                .w_min_ratio = 0.22f,
                                .entry = 0.15f,
                                .exit = 0.55f,
                                .dry = 0.15f,
                                .seed = seed + 8u};
    ink_stroke(r, l_shu, 2, shu_p, (InkTone){.color = PAL_SHU, .alpha = 0.92f * alpha}, 1.0f);
    ink_stroke(r, r_shu, 2, shu_p, (InkTone){.color = PAL_SHU, .alpha = 0.92f * alpha}, 1.0f);

    /* Telegraph: floating pale talismans around the mask before barrier cast or shot */
    if (pull > 0.05f) {
        const float orbit = (float)ticks * 0.09f;
        const float orad = rad * (1.28f + 0.18f * pull);
        for (int k = 0; k < 2; ++k) {
            const float a = orbit + (float)k * k_ent_pi;
            const Vector2 fc = {cx + cosf(a) * orad, cy + sinf(a) * orad};
            const Vector2 slip[4] = {
                {fc.x - 4.0f, fc.y - 6.5f},
                {fc.x + 4.5f, fc.y - 5.8f},
                {fc.x + 3.8f, fc.y + 6.5f},
                {fc.x - 4.4f, fc.y + 5.8f},
            };
            ink_fill_poly(r, slip, 4, pal_color_alpha(PAL_GOFUN, (0.55f + 0.40f * pull) * alpha));
            ink_outline_tone(r, slip, 4, true, 1.8f, k_shade_dir,
                             (InkTone){.color = PAL_SHU, .alpha = (0.50f + 0.45f * pull) * alpha},
                             seed + 14u + (uint32_t)k);
        }
    }
}

void render_draw_tengu_telegraph(RenderState *r, const TransformComp *tr, const BossComp *boss,
                                 const ShrineState *shrine, uint32_t seed)
{
    const float cx = tr->x;
    const float cy = tr->y;
    if (boss != NULL && boss->telegraph > 0.01f) {
        const float tx = boss->gale_dx != 0.0f || boss->gale_dy != 0.0f ? boss->gale_dx : 0.0f;
        const float ty = boss->gale_dx != 0.0f || boss->gale_dy != 0.0f ? boss->gale_dy : 1.0f;
        const float len = 180.0f + boss->telegraph * 140.0f;
        const InkTone warn = {.color = PAL_SHU, .alpha = 0.55f + 0.35f * boss->telegraph};
        if (boss->telegraph_pattern == 3 && shrine != NULL) {
            const float vr = 14.0f * FLUID_CELL_PX;
            const int segs = 12;
            for (int k = 0; k < segs; ++k) {
                const float a0 = k_ent_two_pi * (float)k / (float)segs;
                const float a1 = k_ent_two_pi * ((float)k + 0.55f) / (float)segs;
                const Vector2 p0 = {shrine->x + cosf(a0) * vr, shrine->y + sinf(a0) * vr};
                const Vector2 p1 = {shrine->x + cosf(a1) * vr, shrine->y + sinf(a1) * vr};
                ink_dashed_stroke(r, p0, p1, 18.0f, 6.0f, 3.4f, warn, seed + 90u + (uint32_t)k);
            }
        }
        for (int k = -1; k <= 1; ++k) {
            const float a = atan2f(ty, tx) + (float)k * 0.24f;
            const Vector2 dst = {cx + cosf(a) * len, cy + sinf(a) * len};
            ink_dashed_stroke(r, (Vector2){cx, cy}, dst, 16.0f, 10.0f, 3.4f, warn,
                              seed + 80u + (uint32_t)(k + 1));
        }
    }
}

static void draw_boss_tengu(RenderState *r, const TransformComp *tr, const BossComp *boss,
                            const ShrineState *shrine, uint32_t seed, int act_index, float alpha)
{
    const float cx = tr->x;
    const float cy = tr->y;
    const float rad = tr->radius > 10.0f ? tr->radius : 44.0f;

    render_draw_tengu_telegraph(r, tr, boss, shrine, seed);

    const Vector2 ko[8] = {
        {cx - rad * 1.65f, cy - rad * 0.35f}, {cx - rad * 0.80f, cy - rad * 1.10f},
        {cx + rad * 0.08f, cy - rad * 1.05f}, {cx + rad * 0.90f, cy - rad * 1.08f},
        {cx + rad * 1.72f, cy - rad * 0.25f}, {cx + rad * 0.95f, cy + rad * 0.92f},
        {cx - rad * 0.04f, cy + rad * 1.15f}, {cx - rad * 0.98f, cy + rad * 0.88f},
    };
    ink_knockout(r, ko, 8, 5.0f, act_index);

    for (int side = -1; side <= 1; side += 2) {
        for (int f = 0; f < 6; ++f) {
            const float u = (float)f / 5.0f;
            const float span = rad * (1.75f - 0.32f * u);
            const float lift = rad * (-0.75f + 1.15f * u);
            const Vector2 wpts[3] = {
                {cx + (float)side * rad * 0.28f, cy - rad * 0.15f + (float)f * 4.5f},
                {cx + (float)side * span * 0.62f, cy + lift * 0.45f - rad * 0.25f},
                {cx + (float)side * span, cy + lift},
            };
            ink_stroke(r, wpts, 3,
                       (BrushProfile){.w_max = 10.5f - (float)f * 0.9f,
                                      .w_min_ratio = 0.20f,
                                      .entry = 0.12f,
                                      .exit = 0.48f,
                                      .dry = 0.55f,
                                      .seed = seed + 30u + (uint32_t)(side > 0 ? 10 + f : f)},
                       (InkTone){.color = (f % 2 == 0) ? PAL_SUMI_DARK : PAL_SUMI_HEAVY,
                                 .alpha = 0.90f * alpha},
                       1.0f);
        }
    }

    const Vector2 mask[7] = {
        {cx - rad * 0.56f, cy - rad * 0.68f}, {cx + rad * 0.04f, cy - rad * 0.82f},
        {cx + rad * 0.60f, cy - rad * 0.62f}, {cx + rad * 0.66f, cy + rad * 0.18f},
        {cx + rad * 0.22f, cy + rad * 0.84f}, {cx - rad * 0.26f, cy + rad * 0.80f},
        {cx - rad * 0.64f, cy + rad * 0.12f},
    };
    ink_wash(r, (Vector2){cx, cy}, rad * 0.66f, rad * 0.78f, 0.06f,
             (InkTone){.color = PAL_BENGARA, .alpha = 0.88f * alpha}, 2, seed + 2u);
    ink_outline_tone(r, mask, 7, true, 6.5f, k_shade_dir,
                     (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.98f * alpha}, seed + 3u);

    const Vector2 nose[3] = {
        {cx, cy - rad * 0.10f}, {cx + 2.0f, cy + rad * 0.24f}, {cx - 1.0f, cy + rad * 0.52f}};
    ink_stroke(r, nose, 3,
               (BrushProfile){.w_max = 6.2f,
                              .w_min_ratio = 0.28f,
                              .entry = 0.18f,
                              .exit = 0.30f,
                              .dry = 0.15f,
                              .seed = seed + 4u},
               (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.94f * alpha}, 1.0f);

    render_draw_eye_brush(r, (Vector2){cx - rad * 0.26f, cy - rad * 0.24f}, 7.2f, PAL_GOFUN, alpha);
    render_draw_eye_brush(r, (Vector2){cx + rad * 0.26f, cy - rad * 0.24f}, 7.2f, PAL_GOFUN, alpha);
    render_draw_eye_brush(r, (Vector2){cx - rad * 0.24f, cy - rad * 0.24f}, 3.6f, PAL_SUMI_SCORCH,
                          alpha);
    render_draw_eye_brush(r, (Vector2){cx + rad * 0.24f, cy - rad * 0.24f}, 3.6f, PAL_SUMI_SCORCH,
                          alpha);

    const Vector2 fan_base = {cx + rad * 0.55f, cy + rad * 0.52f};
    for (int k = -2; k <= 2; ++k) {
        const float fa = 0.35f + (float)k * 0.22f;
        const Vector2 fpts[2] = {
            fan_base, {fan_base.x + cosf(fa) * rad * 0.85f, fan_base.y + sinf(fa) * rad * 0.85f}};
        ink_stroke(r, fpts, 2,
                   (BrushProfile){.w_max = 4.6f,
                                  .w_min_ratio = 0.25f,
                                  .entry = 0.1f,
                                  .exit = 0.45f,
                                  .dry = 0.35f,
                                  .seed = seed + 60u + (uint32_t)(k + 2)},
                   (InkTone){.color = PAL_SUMI_HEAVY, .alpha = 0.88f * alpha}, 1.0f);
    }
}

void render_draw_nue_telegraph(RenderState *r, const TransformComp *tr, const BossComp *boss,
                               uint32_t seed)
{
    if (boss == NULL || boss->telegraph <= 0.01f) {
        return;
    }
    const float cx = tr->x;
    const float cy = tr->y;
    const InkTone warn = {.color = PAL_AO, .alpha = 0.65f + 0.30f * boss->telegraph};

    if (boss->telegraph_pattern == 3) {
        /* Night Cry radial shockwave telegraph (200px radius). */
        const float outer_r = 200.0f;
        const float pulse_r = 42.0f + 158.0f * boss->telegraph;
        const int segs = 6;
        const float seg_step = k_ent_two_pi / (float)segs;
        for (int k = 0; k < segs; ++k) {
            const float a0 = (float)k * seg_step + 0.08f;
            const float a1 = (float)(k + 1) * seg_step - 0.18f;
            ink_arc_stroke(r, (Vector2){cx, cy}, outer_r, a0, a1,
                           (BrushProfile){.w_max = 4.0f,
                                          .w_min_ratio = 0.35f,
                                          .entry = 0.12f,
                                          .exit = 0.20f,
                                          .dry = 0.12f,
                                          .seed = seed + 90u + (uint32_t)k},
                           warn);
        }
        ink_arc_stroke(r, (Vector2){cx, cy}, pulse_r, 0.0f, k_ent_two_pi,
                       (BrushProfile){.w_max = 2.4f,
                                      .w_min_ratio = 0.45f,
                                      .entry = 0.08f,
                                      .exit = 0.08f,
                                      .dry = 0.0f,
                                      .seed = seed + 98u},
                       (InkTone){.color = PAL_AO_HOT, .alpha = 0.80f});
        return;
    }

    const float dx = (boss->gale_dx != 0.0f || boss->gale_dy != 0.0f) ? boss->gale_dx : 1.0f;
    const float dy = (boss->gale_dx != 0.0f || boss->gale_dy != 0.0f) ? boss->gale_dy : 0.0f;

    if (boss->telegraph_pattern == 1) {
        /* Stopped Shrine-directed 3-way Bounce Storm Orb volley fan (+/-0.28 rad). */
        const float base_ang = atan2f(dy, dx);
        const float len = 185.0f;
        for (int k = -1; k <= 1; ++k) {
            const float ang = base_ang + (float)k * 0.28f;
            const Vector2 dst = {cx + cosf(ang) * len, cy + sinf(ang) * len};
            ink_dashed_stroke(r, (Vector2){cx, cy}, dst, 16.0f, 10.0f, k == 0 ? 3.8f : 3.0f, warn,
                              seed + 90u + (uint32_t)(k + 1));
        }
        ink_arc_stroke(r, (Vector2){cx, cy}, 64.0f + 96.0f * boss->telegraph, base_ang - 0.30f,
                       base_ang + 0.30f,
                       (BrushProfile){.w_max = 2.4f,
                                      .w_min_ratio = 0.40f,
                                      .entry = 0.12f,
                                      .exit = 0.18f,
                                      .dry = 0.0f,
                                      .seed = seed + 95u},
                       (InkTone){.color = PAL_AO_HOT, .alpha = 0.88f});
        return;
    }

    /* Pattern 0: Azure lightning dash telegraph */
    const float len = 240.0f;
    const Vector2 dst = {cx + dx * len, cy + dy * len};
    ink_dashed_stroke(r, (Vector2){cx, cy}, dst, 20.0f, 10.0f, 4.2f, warn, seed + 88u);
    const Vector2 core[3] = {
        {cx, cy},
        {cx + dx * len * 0.5f - dy * 10.0f, cy + dy * len * 0.5f + dx * 10.0f},
        dst,
    };
    ink_stroke(r, core, 3,
               (BrushProfile){.w_max = 2.0f,
                              .w_min_ratio = 0.4f,
                              .entry = 0.1f,
                              .exit = 0.2f,
                              .dry = 0.0f,
                              .seed = seed + 89u},
               (InkTone){.color = PAL_AO_HOT, .alpha = 0.90f}, 1.0f);
}

static void draw_boss_nue(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                          const BossComp *boss, uint32_t seed, int act_index, float alpha)
{
    const float cx = tr->x;
    const float cy = tr->y;
    const float rad = tr->radius > 10.0f ? tr->radius : 40.0f;
    const bool paused = en != NULL && en->ai_state == 1;
    const float crouch_y = paused ? 6.0f : 0.0f;
    const float outline_w = paused ? (5.8f * 1.3f) : 5.8f;

    render_draw_nue_telegraph(r, tr, boss, seed);

    const Vector2 ko[8] = {
        {cx - rad * 1.35f, cy - rad * 0.45f + crouch_y},
        {cx - rad * 0.55f, cy - rad * 1.05f + crouch_y},
        {cx + rad * 0.55f, cy - rad * 1.00f + crouch_y},
        {cx + rad * 1.40f, cy - rad * 0.35f + crouch_y},
        {cx + rad * 1.25f, cy + rad * 0.85f},
        {cx + rad * 0.20f, cy + rad * 1.08f},
        {cx - rad * 0.80f, cy + rad * 0.98f},
        {cx - rad * 1.35f, cy + rad * 0.42f},
    };
    ink_knockout(r, ko, 8, 5.0f, act_index);

    /* Black thundercloud aura */
    ink_wash(r, (Vector2){cx, cy + 4.0f}, rad * 1.32f, rad * 0.92f, -0.06f,
             (InkTone){.color = PAL_SUMI_LIGHT, .alpha = 0.45f * alpha}, 2, seed + 1u);

    /* Tanuki torso (mokkotsu wash + crouch when paused) */
    const Vector2 torso[7] = {
        {cx - rad * 0.82f, cy - rad * 0.25f + crouch_y},
        {cx - rad * 0.25f, cy - rad * 0.72f + crouch_y},
        {cx + rad * 0.65f, cy - rad * 0.52f + crouch_y},
        {cx + rad * 0.94f, cy + rad * 0.24f},
        {cx + rad * 0.55f, cy + rad * 0.76f},
        {cx - rad * 0.45f, cy + rad * 0.78f},
        {cx - rad * 0.92f, cy + rad * 0.32f},
    };
    ink_wash(r, (Vector2){cx + 4.0f, cy + crouch_y * 0.5f}, rad * 0.88f, rad * 0.66f, 0.05f,
             (InkTone){.color = PAL_SUMI_HEAVY, .alpha = 0.66f * alpha}, 2, seed + 2u);
    ink_outline_tone(r, torso, 7, true, outline_w, k_shade_dir,
                     (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.98f * alpha}, seed + 3u);

    /* Tiger-striped legs (bold dark sumi strokes) */
    for (int leg = 0; leg < 2; ++leg) {
        const float lx = cx + (leg == 0 ? -rad * 0.52f : rad * 0.46f);
        const Vector2 lpts[3] = {{lx, cy + rad * 0.42f},
                                 {lx + (leg == 0 ? -8.0f : 8.0f), cy + rad * 0.86f},
                                 {lx + (leg == 0 ? -14.0f : 12.0f), cy + rad * 1.12f}};
        ink_stroke(r, lpts, 3,
                   (BrushProfile){.w_max = paused ? 8.2f : 6.4f,
                                  .w_min_ratio = 0.28f,
                                  .entry = 0.12f,
                                  .exit = 0.30f,
                                  .dry = 0.15f,
                                  .seed = seed + 12u + (uint32_t)leg},
                   (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.95f * alpha}, 1.0f);
    }

    /* Snake tail sweeping behind */
    const Vector2 stail[4] = {
        {cx + rad * 0.78f, cy + rad * 0.25f},
        {cx + rad * 1.25f, cy + rad * 0.05f},
        {cx + rad * 1.48f, cy - rad * 0.42f},
        {cx + rad * 1.22f, cy - rad * 0.82f},
    };
    ink_stroke(r, stail, 4,
               (BrushProfile){.w_max = 4.6f,
                              .w_min_ratio = 0.22f,
                              .entry = 0.10f,
                              .exit = 0.55f,
                              .dry = 0.25f,
                              .seed = seed + 20u},
               (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.94f * alpha}, 1.0f);

    /* Gofun monkey face mask */
    const Vector2 face[6] = {
        {cx - rad * 0.66f, cy - rad * 0.52f + crouch_y},
        {cx - rad * 0.22f, cy - rad * 0.86f + crouch_y},
        {cx + rad * 0.20f, cy - rad * 0.62f + crouch_y},
        {cx + rad * 0.16f, cy - rad * 0.08f + crouch_y},
        {cx - rad * 0.28f, cy + rad * 0.06f + crouch_y},
        {cx - rad * 0.72f, cy - rad * 0.12f + crouch_y},
    };
    ink_fill_poly(r, face, 6, pal_color_alpha(PAL_GOFUN, 0.94f * alpha));
    ink_outline_tone(r, face, 6, true, outline_w * 0.72f, k_shade_dir,
                     (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.96f * alpha}, seed + 24u);
    const PaletteId eye_pal = paused ? PAL_KIN : PAL_AO_HOT;
    render_draw_eye_brush(r, (Vector2){cx - rad * 0.42f, cy - rad * 0.36f + crouch_y}, 4.8f,
                          eye_pal, alpha);
    render_draw_eye_brush(r, (Vector2){cx - rad * 0.08f, cy - rad * 0.36f + crouch_y}, 4.8f,
                          eye_pal, alpha);

    /* Crackling azure lightning arcs clinging to cloud */
    const Vector2 z1[4] = {
        {cx - rad * 1.10f, cy - rad * 0.20f},
        {cx - rad * 0.75f, cy - rad * 0.78f},
        {cx - rad * 0.30f, cy - rad * 0.58f},
        {cx + rad * 0.15f, cy - rad * 0.96f},
    };
    ink_stroke(r, z1, 4,
               (BrushProfile){.w_max = 3.2f,
                              .w_min_ratio = 0.32f,
                              .entry = 0.15f,
                              .exit = 0.30f,
                              .dry = 0.0f,
                              .seed = seed + 30u},
               (InkTone){.color = PAL_AO, .alpha = 0.90f * alpha}, 1.0f);
    ink_stroke(r, z1, 4,
               (BrushProfile){.w_max = 1.5f,
                              .w_min_ratio = 0.40f,
                              .entry = 0.10f,
                              .exit = 0.15f,
                              .dry = 0.0f,
                              .seed = seed + 31u},
               (InkTone){.color = PAL_AO_HOT, .alpha = 0.95f * alpha}, 1.0f);
}

static int resample_ryu_body_trail(const RyuBodyState *body, Vector2 hx_hy,
                                   Vector2 out[RENDER_RYU_TRAIL_LEN])
{
    int cnt = body->trail_count;
    if (cnt < 2) {
        return 0;
    }
    if (cnt > GAME_RYU_TRAIL_CAP) {
        cnt = GAME_RYU_TRAIL_CAP;
    }
    int head = body->trail_head % GAME_RYU_TRAIL_CAP;
    if (head < 0) {
        head += GAME_RYU_TRAIL_CAP;
    }

    Vector2 raw[GAME_RYU_TRAIL_CAP];
    float cum[GAME_RYU_TRAIL_CAP];
    cum[0] = 0.0f;
    for (int k = 0; k < cnt; ++k) {
        const int idx = (head - k + GAME_RYU_TRAIL_CAP) % GAME_RYU_TRAIL_CAP;
        raw[k] = (Vector2){body->trail[idx].x, body->trail[idx].y};
        if (k == 0) {
            raw[0] = hx_hy;
        } else {
            const float dx = raw[k].x - raw[k - 1].x;
            const float dy = raw[k].y - raw[k - 1].y;
            cum[k] = cum[k - 1] + sqrtf(dx * dx + dy * dy);
        }
    }

    const float total_len = cum[cnt - 1];
    if (total_len <= 1e-3f) {
        return 0;
    }

    out[0] = raw[0];
    int seg = 0;
    for (int i = 1; i < RENDER_RYU_TRAIL_LEN; ++i) {
        const float target = total_len * ((float)i / (float)(RENDER_RYU_TRAIL_LEN - 1));
        while (seg < cnt - 2 && cum[seg + 1] < target) {
            ++seg;
        }
        const float seg_len = cum[seg + 1] - cum[seg];
        const float t =
            seg_len > 1e-4f ? ink_clampf((target - cum[seg]) / seg_len, 0.0f, 1.0f) : 0.0f;
        out[i] = (Vector2){
            raw[seg].x + (raw[seg + 1].x - raw[seg].x) * t,
            raw[seg].y + (raw[seg + 1].y - raw[seg].y) * t,
        };
    }
    return RENDER_RYU_TRAIL_LEN;
}

static void draw_boss_ryu_orb(RenderState *r, const TransformComp *tr, const BossComp *boss,
                              uint32_t seed, uint64_t ticks, int act_index, float alpha)
{
    const float cx = tr->x;
    const float cy = tr->y;
    const float base_rad = tr->radius > 10.0f ? tr->radius : 30.0f;
    const int32_t part = boss != NULL ? boss->part_id : 0;
    const float tele = boss != NULL ? ink_clampf(boss->telegraph, 0.0f, 1.0f) : 0.0f;
    const float pulse =
        1.0f + 0.05f * sinf((float)ticks * 0.16f + (float)part * 2.1f) + 0.22f * tele;
    const float rad = base_rad * pulse;

    /* Pointed-top hoju (sacred jewel) silhouette */
    const Vector2 jewel[7] = {
        {cx, cy - rad * 1.18f},
        {cx + rad * 0.72f, cy - rad * 0.42f},
        {cx + rad * 0.94f, cy + rad * 0.28f},
        {cx + rad * 0.46f, cy + rad * 0.88f},
        {cx - rad * 0.48f, cy + rad * 0.86f},
        {cx - rad * 0.92f, cy + rad * 0.24f},
        {cx - rad * 0.70f, cy - rad * 0.44f},
    };
    ink_knockout(r, jewel, 7, 4.5f, act_index);

    if (part == 0) {
        /* Fire Orb: Shu body + Shu Hot core + flame rim flicks */
        ink_wash(r, (Vector2){cx, cy + 2.0f}, rad * 1.08f, rad * 1.12f, 0.06f,
                 (InkTone){.color = PAL_SHU, .alpha = (0.62f + 0.28f * tele) * alpha}, 2,
                 seed + 1u);
        ink_fill_poly(r, jewel, 7, pal_color_alpha(PAL_SHU, 0.94f * alpha));
        ink_teardrop(r, (Vector2){cx, cy + rad * 0.12f}, (Vector2){0.0f, -1.0f},
                     rad * (0.85f + 0.35f * tele), rad * (0.68f + 0.22f * tele),
                     pal_color_alpha(PAL_SHU_HOT, 0.98f * alpha));
        for (int k = -1; k <= 1; k += 2) {
            const Vector2 rim[3] = {
                {cx + (float)k * rad * 0.82f, cy + rad * 0.28f},
                {cx + (float)k * rad * 1.12f, cy - rad * 0.36f},
                {cx + (float)k * rad * 0.42f, cy - rad * 1.24f},
            };
            ink_stroke(
                r, rim, 3,
                (BrushProfile){.w_max = 3.6f,
                               .w_min_ratio = 0.20f,
                               .entry = 0.14f,
                               .exit = 0.55f,
                               .dry = 0.22f,
                               .seed = seed + 12u + (uint32_t)(k + 1)},
                (InkTone){.color = tele > 0.01f ? PAL_SHU_HOT : PAL_SHU, .alpha = 0.94f * alpha},
                1.0f);
        }
    } else if (part == 1) {
        /* Storm Orb: Ao body + Ao Hot core + crackling lightning rim */
        ink_wash(r, (Vector2){cx, cy + 2.0f}, rad * 1.08f, rad * 1.12f, -0.06f,
                 (InkTone){.color = PAL_AO, .alpha = (0.62f + 0.28f * tele) * alpha}, 2, seed + 1u);
        ink_fill_poly(r, jewel, 7, pal_color_alpha(PAL_AO, 0.94f * alpha));
        ink_teardrop(r, (Vector2){cx, cy + rad * 0.12f}, (Vector2){0.0f, -1.0f},
                     rad * (0.85f + 0.35f * tele), rad * (0.68f + 0.22f * tele),
                     pal_color_alpha(PAL_AO_HOT, 0.98f * alpha));
        for (int k = -1; k <= 1; k += 2) {
            const Vector2 arc[4] = {
                {cx + (float)k * rad * 0.95f, cy + rad * 0.35f},
                {cx + (float)k * rad * 1.22f, cy - rad * 0.08f},
                {cx + (float)k * rad * 0.88f, cy - rad * 0.58f},
                {cx + (float)k * rad * 0.38f, cy - rad * 1.18f},
            };
            ink_stroke(r, arc, 4,
                       (BrushProfile){.w_max = 3.0f,
                                      .w_min_ratio = 0.28f,
                                      .entry = 0.12f,
                                      .exit = 0.42f,
                                      .dry = 0.0f,
                                      .seed = seed + 22u + (uint32_t)(k + 1)},
                       (InkTone){.color = PAL_AO_HOT, .alpha = 0.96f * alpha}, 1.0f);
        }
    } else {
        /* Wind Orb: Gofun body + pale/dark sumi vortex spiral (achromatic wind) */
        ink_wash(r, (Vector2){cx, cy + 2.0f}, rad * 1.08f, rad * 1.12f, 0.10f,
                 (InkTone){.color = PAL_SUMI_CLEAR, .alpha = (0.58f + 0.25f * tele) * alpha}, 2,
                 seed + 1u);
        ink_fill_poly(r, jewel, 7, pal_color_alpha(PAL_GOFUN, 0.97f * alpha));
        const float spin = r->vfx_time * 3.2f;
        ink_arc_stroke(r, (Vector2){cx, cy + 2.0f}, rad * 0.56f, spin, spin + 4.7f,
                       (BrushProfile){.w_max = 3.4f,
                                      .w_min_ratio = 0.24f,
                                      .entry = 0.14f,
                                      .exit = 0.42f,
                                      .dry = 0.20f,
                                      .seed = seed + 30u},
                       (InkTone){.color = tele > 0.01f ? PAL_SUMI_SCORCH : PAL_SUMI_LIGHT,
                                 .alpha = 0.94f * alpha});
        ink_arc_stroke(r, (Vector2){cx, cy + 2.0f}, rad * 0.28f, spin + 1.4f, spin + 5.6f,
                       (BrushProfile){.w_max = 2.2f,
                                      .w_min_ratio = 0.30f,
                                      .entry = 0.12f,
                                      .exit = 0.35f,
                                      .dry = 0.15f,
                                      .seed = seed + 31u},
                       (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.90f * alpha});
    }

    if (tele > 0.01f) {
        const PaletteId glow = (part == 0) ? PAL_SHU_HOT : ((part == 1) ? PAL_AO_HOT : PAL_GOFUN);
        ink_wash(r, (Vector2){cx, cy}, rad * 0.62f, rad * 0.62f, 0.0f,
                 (InkTone){.color = glow, .alpha = 0.65f * tele * alpha}, 1, seed + 40u);
    }

    ink_outline_tone(r, jewel, 7, true, 3.8f, k_shade_dir,
                     (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.96f * alpha}, seed + 5u);
}

void render_draw_ryu_telegraph(RenderState *r, const BossComp *boss, const ShrineState *shrine,
                               uint32_t seed)
{
    if (boss == NULL || boss->telegraph <= 0.01f || shrine == NULL) {
        return;
    }
    /* Dragon coil telegraph: crimson dashed circle radius 240px around shrine */
    if (boss->telegraph_pattern == 3) {
        const InkTone warn = {.color = PAL_SHU, .alpha = 0.62f + 0.30f * boss->telegraph};
        const float vr = 240.0f;
        const int segs = 16;
        for (int k = 0; k < segs; ++k) {
            const float a0 = k_ent_two_pi * (float)k / (float)segs;
            const float a1 = k_ent_two_pi * ((float)k + 0.58f) / (float)segs;
            const Vector2 p0 = {shrine->x + cosf(a0) * vr, shrine->y + sinf(a0) * vr};
            const Vector2 p1 = {shrine->x + cosf(a1) * vr, shrine->y + sinf(a1) * vr};
            ink_dashed_stroke(r, p0, p1, 18.0f, 8.0f, 3.8f, warn, seed + 120u + (uint32_t)k);
        }
    } else if (boss->telegraph_pattern == 2) {
        /* Dragon-Vein Sky-Strikes telegraph: pulsing azure-vermilion rune circle around shrine */
        const float alpha = 0.45f + 0.45f * boss->telegraph;
        const float vr = 148.0f - 18.0f * boss->telegraph;
        ink_arc_stroke(r, (Vector2){shrine->x, shrine->y}, vr, 0.0f, k_ent_two_pi - 0.12f,
                       (BrushProfile){.w_max = 3.4f,
                                      .w_min_ratio = 0.35f,
                                      .entry = 0.08f,
                                      .exit = 0.14f,
                                      .dry = 0.25f,
                                      .seed = seed + 145u},
                       (InkTone){.color = PAL_AO, .alpha = alpha});
    }
}

static void draw_boss_ryu(RenderState *r, const GameState *g, EntityId id, const TransformComp *tr,
                          const BossComp *boss, const ShrineState *shrine, uint32_t seed,
                          int act_index, float alpha)
{
    const float hx = tr->x;
    const float hy = tr->y;
    const float rad = tr->radius > 10.0f ? tr->radius : 44.0f;
    const bool awakened = boss != NULL && boss->phase_idx >= 1;
    const bool ascending = boss != NULL && boss->phase_idx >= 2;
    const int32_t orb_kind = boss != NULL ? boss->part_id : 0;

    render_draw_ryu_telegraph(r, boss, shrine, seed);

    /* Multi-part body trail (arc-length resampled 24 pts) or P1 render-side trail fallback */
    const bool has_body_trail = (g != NULL && g->ryu_body.head_id.index == id.index &&
                                 g->ryu_body.head_id.gen == id.gen && g->ryu_body.trail_count >= 2);
    const uint8_t broken_mask = has_body_trail ? g->ryu_body.orb_broken_mask : 0u;

    Vector2 spine[RENDER_RYU_TRAIL_LEN];
    int spine_n = 0;
    if (has_body_trail) {
        spine_n = resample_ryu_body_trail(&g->ryu_body, (Vector2){hx, hy}, spine);
    }
    if (spine_n < 4 && r->ryu_trail_id.index == id.index && r->ryu_trail_id.gen == id.gen &&
        r->ryu_trail_n >= 4) {
        spine_n = r->ryu_trail_n < RENDER_RYU_TRAIL_LEN ? r->ryu_trail_n : RENDER_RYU_TRAIL_LEN;
        for (int i = 0; i < spine_n; ++i) {
            spine[i] = r->ryu_trail[i];
        }
        spine[0] = (Vector2){hx, hy};
    }
    if (spine_n < 4) {
        spine_n = 18;
        for (int i = 0; i < spine_n; ++i) {
            const float u = (float)i / (float)(spine_n - 1);
            spine[i] = (Vector2){hx + u * 260.0f, hy + sinf(u * 5.2f) * 42.0f + u * 18.0f};
        }
    }

    /* Paper knockout behind spine & head so dragon never sinks into dark ink */
    for (int i = 0; i < spine_n; i += 2) {
        const float u = (float)i / (float)(spine_n > 1 ? spine_n - 1 : 1);
        const float r_seg = (1.0f - u * 0.65f) * 20.0f + 6.0f;
        const Vector2 p = spine[i];
        const Vector2 seg_ko[6] = {
            {p.x - r_seg, p.y - r_seg * 0.6f},
            {p.x, p.y - r_seg},
            {p.x + r_seg, p.y - r_seg * 0.6f},
            {p.x + r_seg, p.y + r_seg * 0.6f},
            {p.x, p.y + r_seg},
            {p.x - r_seg, p.y + r_seg * 0.6f},
        };
        ink_knockout(r, seg_ko, 6, 4.0f, act_index);
    }

    /* Continuous single-brush dragon body: w_max = 26px, dry = 0.6 on tail 30% */
    const PaletteId body_pal = awakened ? PAL_SUMI_SCORCH : PAL_SUMI_DARK;
    ink_stroke(r, spine, spine_n,
               (BrushProfile){.w_max = 26.0f,
                              .w_min_ratio = 0.14f,
                              .entry = 0.06f,
                              .exit = 0.35f,
                              .dry = 0.60f,
                              .seed = seed + 1u},
               (InkTone){.color = body_pal, .alpha = 0.96f * alpha}, 1.0f);

    /* Enhanced dry-brush fracture overlay on segments whose Dragon Orb has been shattered */
    if (broken_mask != 0u) {
        const PaletteId paper_pal = pal_paper_for_act(act_index);
        for (int seg = 0; seg < GAME_RYU_ORB_COUNT; ++seg) {
            if ((broken_mask & (uint8_t)(1u << (unsigned)seg)) == 0u) {
                continue;
            }
            const int i0 = (seg * (spine_n - 1)) / GAME_RYU_ORB_COUNT;
            int i1 = ((seg + 1) * (spine_n - 1)) / GAME_RYU_ORB_COUNT;
            if (i1 <= i0) {
                i1 = i0 + 1 < spine_n ? i0 + 1 : spine_n - 1;
            }
            const int count = i1 - i0 + 1;
            if (count >= 2) {
                const float seg_w = 18.0f - (float)seg * 3.5f;
                ink_stroke(r, &spine[i0], count,
                           (BrushProfile){.w_max = seg_w,
                                          .w_min_ratio = 0.18f,
                                          .entry = 0.12f,
                                          .exit = 0.35f,
                                          .dry = 0.95f,
                                          .seed = seed + 60u + (uint32_t)seg * 7u},
                           (InkTone){.color = paper_pal, .alpha = 0.56f * alpha}, 1.0f);
                ink_stroke(r, &spine[i0], count,
                           (BrushProfile){.w_max = seg_w * 0.48f,
                                          .w_min_ratio = 0.15f,
                                          .entry = 0.10f,
                                          .exit = 0.40f,
                                          .dry = 0.95f,
                                          .seed = seed + 90u + (uint32_t)seg * 11u},
                           (InkTone){.color = PAL_GOFUN, .alpha = 0.42f * alpha}, 1.0f);
            }
        }
    }

    /* 44 short shunpo scale ticks along the dragon body (thinned in broken orb segments) */
    const int scale_count = 44;
    for (int s = 0; s < scale_count; ++s) {
        const float norm_s = ((float)s + 0.5f) / (float)scale_count;
        const int third = (int)(norm_s * (float)GAME_RYU_ORB_COUNT);
        const int clamped_third = third < GAME_RYU_ORB_COUNT ? third : (GAME_RYU_ORB_COUNT - 1);
        if ((broken_mask & (uint8_t)(1u << (unsigned)clamped_third)) != 0u && (s % 2 == 0)) {
            continue;
        }
        const float pos_f = norm_s * (float)(spine_n - 1);
        int idx = (int)pos_f;
        if (idx >= spine_n - 1) {
            idx = spine_n - 2;
        }
        const float frac = pos_f - (float)idx;
        const Vector2 p0 = spine[idx];
        const Vector2 p1 = spine[idx + 1];
        const Vector2 p = {p0.x + (p1.x - p0.x) * frac, p0.y + (p1.y - p0.y) * frac};
        const float dx = p1.x - p0.x;
        const float dy = p1.y - p0.y;
        const float dl = sqrtf(dx * dx + dy * dy);
        const Vector2 nrm = dl > 1e-3f ? (Vector2){-dy / dl, dx / dl} : (Vector2){0.0f, 1.0f};
        const float side = (s & 1) ? 1.0f : -1.0f;
        const float taper = 1.0f - ((float)s / (float)scale_count) * 0.65f;
        const Vector2 tick[2] = {
            {p.x + nrm.x * side * 3.0f * taper, p.y + nrm.y * side * 3.0f * taper},
            {p.x + nrm.x * side * 12.0f * taper + (dl > 1e-3f ? (dx / dl) * 4.0f : 0.0f),
             p.y + nrm.y * side * 12.0f * taper + (dl > 1e-3f ? (dy / dl) * 4.0f : 0.0f)},
        };
        ink_stroke(r, tick, 2,
                   (BrushProfile){.w_max = 2.6f,
                                  .w_min_ratio = 0.25f,
                                  .entry = 0.15f,
                                  .exit = 0.45f,
                                  .dry = 0.35f,
                                  .seed = seed + 200u + (uint32_t)s},
                   (InkTone){.color = (s % 2 == 0) ? PAL_SUMI_LIGHT : PAL_SUMI_HEAVY,
                             .alpha = 0.72f * alpha},
                   1.0f);
    }

    /* Dragon head silhouette */
    const Vector2 head_poly[7] = {
        {hx - rad * 0.85f, hy - rad * 0.25f}, {hx - rad * 0.35f, hy - rad * 0.72f},
        {hx + rad * 0.52f, hy - rad * 0.68f}, {hx + rad * 0.86f, hy - rad * 0.05f},
        {hx + rad * 0.45f, hy + rad * 0.62f}, {hx - rad * 0.38f, hy + rad * 0.56f},
        {hx - rad * 0.88f, hy + rad * 0.22f},
    };
    ink_knockout(r, head_poly, 7, 5.0f, act_index);
    ink_wash(r, (Vector2){hx, hy}, rad * 0.76f, rad * 0.58f, -0.05f,
             (InkTone){.color = body_pal, .alpha = 0.88f * alpha}, 2, seed + 5u);
    ink_outline_tone(r, head_poly, 7, true, awakened ? 7.4f : 5.6f, k_shade_dir,
                     (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.98f * alpha}, seed + 6u);

    /* 2 horns + 2 whiskers (subtle gold aura highlights during Phase 3 Ascending Dragon) */
    const Vector2 horn1[3] = {{hx + rad * 0.18f, hy - rad * 0.55f},
                              {hx + rad * 0.62f, hy - rad * 1.15f},
                              {hx + rad * 1.05f, hy - rad * 1.32f}};
    const Vector2 horn2[3] = {{hx + rad * 0.36f, hy - rad * 0.42f},
                              {hx + rad * 0.82f, hy - rad * 0.88f},
                              {hx + rad * 1.20f, hy - rad * 0.94f}};
    const Vector2 whisk1[3] = {{hx - rad * 0.65f, hy + rad * 0.10f},
                               {hx - rad * 1.18f, hy + rad * 0.32f},
                               {hx - rad * 1.55f, hy + rad * 0.12f}};
    const Vector2 whisk2[3] = {{hx - rad * 0.58f, hy + rad * 0.28f},
                               {hx - rad * 1.08f, hy + rad * 0.66f},
                               {hx - rad * 1.44f, hy + rad * 0.54f}};
    const BrushProfile fine_p = {.w_max = 3.8f,
                                 .w_min_ratio = 0.20f,
                                 .entry = 0.12f,
                                 .exit = 0.55f,
                                 .dry = 0.30f,
                                 .seed = seed + 18u};
    ink_stroke(r, horn1, 3, fine_p, (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.95f * alpha},
               1.0f);
    ink_stroke(r, horn2, 3, fine_p, (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.92f * alpha},
               1.0f);
    ink_stroke(r, whisk1, 3, fine_p, (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.88f * alpha},
               1.0f);
    ink_stroke(r, whisk2, 3, fine_p, (InkTone){.color = PAL_SUMI_HEAVY, .alpha = 0.84f * alpha},
               1.0f);
    if (ascending) {
        const BrushProfile gold_p = {.w_max = 2.0f,
                                     .w_min_ratio = 0.25f,
                                     .entry = 0.18f,
                                     .exit = 0.55f,
                                     .dry = 0.20f,
                                     .seed = seed + 22u};
        const InkTone gold_t = {.color = PAL_KIN_HOT, .alpha = 0.82f * alpha};
        ink_stroke(r, horn1, 3, gold_p, gold_t, 1.0f);
        ink_stroke(r, horn2, 3, gold_p, gold_t, 1.0f);
        ink_stroke(r, whisk1, 3, gold_p, gold_t, 1.0f);
        ink_stroke(r, whisk2, 3, gold_p, gold_t, 1.0f);
    }

    /* Eye: blank gofun outline before awakening; large vermilion dot painted on awakening */
    const Vector2 eye_pos = {hx - rad * 0.18f, hy - rad * 0.16f};
    render_draw_eye_brush(r, eye_pos, 8.2f, PAL_GOFUN, alpha);
    ink_arc_stroke(r, eye_pos, 6.2f, 0.0f, k_ent_two_pi + 0.1f,
                   (BrushProfile){.w_max = 2.4f,
                                  .w_min_ratio = 0.35f,
                                  .entry = 0.1f,
                                  .exit = 0.1f,
                                  .dry = 0.0f,
                                  .seed = seed + 25u},
                   (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.95f * alpha});
    if (awakened || r->ryu_awaken_t > 0.0f) {
        const float dot_scale =
            r->ryu_awaken_t > 0.0f ? (1.6f - 0.6f * (1.0f - r->ryu_awaken_t / 1.5f)) : 1.15f;
        render_draw_eye_brush(r, eye_pos, 5.2f * dot_scale, PAL_SHU, alpha);
        render_draw_eye_brush(r, eye_pos, 2.5f * dot_scale, PAL_SHU_HOT, alpha);
    }

    /* Legacy P1 snout orb (omitted when multi-part ECS Dragon Orb entities are active) */
    if (!has_body_trail) {
        const Vector2 orb_pos = {hx - rad * 0.92f, hy - rad * 0.42f};
        const bool tele = boss != NULL && boss->telegraph > 0.01f;
        const float orb_r = tele ? 16.5f : 13.0f;
        if (orb_kind == 0) {
            ink_teardrop(r, orb_pos, (Vector2){0.0f, -1.0f}, orb_r * 1.45f, orb_r * 1.2f,
                         pal_color_alpha(PAL_SHU, 0.94f * alpha));
            ink_teardrop(r, orb_pos, (Vector2){0.0f, -1.0f}, orb_r * (tele ? 0.95f : 0.72f),
                         orb_r * 0.72f, pal_color_alpha(PAL_SHU_HOT, 0.98f * alpha));
        } else if (orb_kind == 1) {
            ink_teardrop(r, orb_pos, (Vector2){0.0f, -1.0f}, orb_r * 1.45f, orb_r * 1.2f,
                         pal_color_alpha(PAL_AO, 0.94f * alpha));
            ink_teardrop(r, orb_pos, (Vector2){0.0f, -1.0f}, orb_r * (tele ? 0.95f : 0.72f),
                         orb_r * 0.72f, pal_color_alpha(PAL_AO_HOT, 0.98f * alpha));
        } else {
            ink_teardrop(r, orb_pos, (Vector2){0.0f, -1.0f}, orb_r * 1.45f, orb_r * 1.2f,
                         pal_color_alpha(PAL_GOFUN, 0.96f * alpha));
            ink_arc_stroke(
                r, orb_pos, orb_r * 0.58f, 0.2f, 5.2f,
                (BrushProfile){.w_max = 2.6f,
                               .w_min_ratio = 0.35f,
                               .entry = 0.1f,
                               .exit = 0.3f,
                               .dry = 0.15f,
                               .seed = seed + 33u},
                (InkTone){.color = tele ? PAL_SUMI_SCORCH : PAL_SUMI_LIGHT, .alpha = 0.90f});
        }
    }
}

static void draw_projectile(RenderState *r, const GameState *g, EntityId id,
                            const TransformComp *tr, const VelocityComp *vel, const ProjComp *pr,
                            uint32_t seed, int act_index)
{
    const float vx = vel != NULL ? vel->vx : 1.0f;
    const float vy = vel != NULL ? vel->vy : 0.0f;
    const float speed = sqrtf(vx * vx + vy * vy);
    const Vector2 dir = speed > 1e-3f ? (Vector2){vx / speed, vy / speed} : (Vector2){1.0f, 0.0f};
    const Vector2 pos = {tr->x, tr->y};
    const float rad = tr->radius > 3.0f ? tr->radius : 7.0f;
    if (render_draw_shot(r, g, id, pos, dir, rad, act_index)) {
        return;
    }

    if (pr->trail_n >= 2) {
        Vector2 tpts[PROJ_TRAIL_LEN];
        const int tn = pr->trail_n < PROJ_TRAIL_LEN ? pr->trail_n : PROJ_TRAIL_LEN;
        for (int i = 0; i < tn; ++i) {
            tpts[i] = (Vector2){pr->trail[i].x, pr->trail[i].y};
        }
        PaletteId trail_pal = PAL_SUMI_LIGHT;
        float trail_w = 3.0f;
        if (pr->burning) {
            trail_pal = PAL_SHU;
            trail_w = 5.2f;
        } else if (pr->electrified) {
            trail_pal = PAL_AO;
            trail_w = 4.8f;
        } else if (pr->deflected) {
            trail_pal = PAL_KIN;
            trail_w = 4.6f;
        }
        ink_stroke(r, tpts, tn,
                   (BrushProfile){.w_max = trail_w,
                                  .w_min_ratio = 0.25f,
                                  .entry = 0.55f,
                                  .exit = 0.12f,
                                  .dry = 0.35f,
                                  .seed = seed + 1u},
                   (InkTone){.color = trail_pal, .alpha = 0.80f}, 1.0f);
    }

    /* The paper margin follows the shot: long for an arrow, round for the rest. */
    const bool slender = pr->kind == PROJ_ARROW;
    const float ko_l = slender ? 17.0f : rad + 3.0f;
    const float ko_w = slender ? 6.0f : rad + 2.5f;
    Vector2 ko[8];
    for (int i = 0; i < 8; ++i) {
        const float a = k_ent_two_pi * (float)i / 8.0f;
        const float l = cosf(a) * ko_l;
        const float w = sinf(a) * ko_w;
        ko[i] = (Vector2){pos.x + dir.x * l - dir.y * w, pos.y + dir.y * l + dir.x * w};
    }
    ink_knockout(r, ko, 8, 2.5f, act_index);

    if (pr->deflected) {
        ink_outline_tone(r, ko, 8, true, 3.0f, k_shade_dir,
                         (InkTone){.color = PAL_KIN, .alpha = 0.94f}, seed + 2u);
    }

    if (pr->kind == PROJ_ARROW) {
        const Vector2 shaft[2] = {
            {pos.x - dir.x * 16.0f, pos.y - dir.y * 16.0f},
            {pos.x + dir.x * 12.0f, pos.y + dir.y * 12.0f},
        };
        const PaletteId col = pr->burning ? PAL_SHU : (pr->electrified ? PAL_AO : PAL_SUMI_SCORCH);
        ink_stroke(r, shaft, 2,
                   (BrushProfile){.w_max = 3.2f,
                                  .w_min_ratio = 0.3f,
                                  .entry = 0.12f,
                                  .exit = 0.35f,
                                  .dry = 0.0f,
                                  .seed = seed + 3u},
                   (InkTone){.color = col, .alpha = 0.96f}, 1.0f);
        const Vector2 side = {-dir.y, dir.x};
        for (int f = -1; f <= 1; ++f) {
            const Vector2 base = {pos.x - dir.x * (12.0f + (float)f * 2.5f),
                                  pos.y - dir.y * (12.0f + (float)f * 2.5f)};
            const Vector2 tip = {base.x - dir.x * 5.0f + side.x * (float)(f == 0 ? 5 : f * 6),
                                 base.y - dir.y * 5.0f + side.y * (float)(f == 0 ? 5 : f * 6)};
            const Vector2 fpts[2] = {base, tip};
            ink_stroke(r, fpts, 2,
                       (BrushProfile){.w_max = 2.0f,
                                      .w_min_ratio = 0.4f,
                                      .entry = 0.1f,
                                      .exit = 0.4f,
                                      .dry = 0.0f,
                                      .seed = seed + 10u + (uint32_t)(f + 1)},
                       (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.85f}, 1.0f);
        }
    } else if (pr->kind == PROJ_FIREBALL) {
        ink_teardrop(r, pos, dir, rad * 1.9f, rad * 1.35f, pal_color_alpha(PAL_SHU, 0.94f));
        ink_teardrop(r, pos, dir, rad * 1.1f, rad * 0.78f, pal_color_alpha(PAL_SHU_HOT, 0.98f));
        if (pr->electrified) {
            ink_outline_tone(r, ko, 8, true, 2.4f, k_shade_dir,
                             (InkTone){.color = PAL_AO_HOT, .alpha = 0.90f}, seed + 8u);
        }
    } else if (pr->kind == PROJ_WIND_SICKLE) {
        /* Crescent flick (pale sumi blade + gofun bright rim) */
        const Vector2 side = {-dir.y, dir.x};
        const Vector2 arc[3] = {
            {pos.x - dir.x * 6.0f - side.x * (rad * 1.55f),
             pos.y - dir.y * 6.0f - side.y * (rad * 1.55f)},
            {pos.x + dir.x * (rad * 1.15f), pos.y + dir.y * (rad * 1.15f)},
            {pos.x - dir.x * 6.0f + side.x * (rad * 1.55f),
             pos.y - dir.y * 6.0f + side.y * (rad * 1.55f)},
        };
        ink_stroke(r, arc, 3,
                   (BrushProfile){.w_max = 5.4f,
                                  .w_min_ratio = 0.18f,
                                  .entry = 0.25f,
                                  .exit = 0.25f,
                                  .dry = 0.20f,
                                  .seed = seed + 14u},
                   (InkTone){.color = pr->burning ? PAL_SHU : PAL_SUMI_HEAVY, .alpha = 0.94f},
                   1.0f);
        ink_stroke(r, arc, 3,
                   (BrushProfile){.w_max = 2.0f,
                                  .w_min_ratio = 0.30f,
                                  .entry = 0.20f,
                                  .exit = 0.20f,
                                  .dry = 0.0f,
                                  .seed = seed + 15u},
                   (InkTone){.color = PAL_GOFUN, .alpha = 0.92f}, 1.0f);
    } else if (pr->kind == PROJ_HOMING_OFUDA) {
        /* Tilted gofun paper talisman slip + dark calligraphy strokes + crimson scorch in fire */
        const Vector2 side = {-dir.y, dir.x};
        const float half_l = rad * 1.45f;
        const float half_w = rad * 0.80f;
        const Vector2 slip[4] = {
            {pos.x - dir.x * half_l - side.x * half_w, pos.y - dir.y * half_l - side.y * half_w},
            {pos.x + dir.x * half_l - side.x * (half_w * 0.90f),
             pos.y + dir.y * half_l - side.y * (half_w * 0.90f)},
            {pos.x + dir.x * (half_l * 0.95f) + side.x * half_w,
             pos.y + dir.y * (half_l * 0.95f) + side.y * half_w},
            {pos.x - dir.x * (half_l * 1.04f) + side.x * (half_w * 0.92f),
             pos.y - dir.y * (half_l * 1.04f) + side.y * (half_w * 0.92f)},
        };
        ink_fill_poly(r, slip, 4, pal_color_alpha(PAL_GOFUN, 0.96f));
        ink_outline_tone(r, slip, 4, true, 3.0f, k_shade_dir,
                         (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.95f}, seed + 16u);

        /* 3 short dark calligraphy ticks down the slip */
        for (int k = -1; k <= 1; ++k) {
            const float off = (float)k * (half_l * 0.45f);
            const Vector2 stroke_pts[2] = {
                {pos.x + dir.x * (off - 2.2f) - side.x * (half_w * 0.45f),
                 pos.y + dir.y * (off - 2.2f) - side.y * (half_w * 0.45f)},
                {pos.x + dir.x * (off + 2.2f) + side.x * (half_w * 0.45f),
                 pos.y + dir.y * (off + 2.2f) + side.y * (half_w * 0.45f)},
            };
            ink_stroke(r, stroke_pts, 2,
                       (BrushProfile){.w_max = 1.9f,
                                      .w_min_ratio = 0.30f,
                                      .entry = 0.14f,
                                      .exit = 0.35f,
                                      .dry = 0.15f,
                                      .seed = seed + 18u + (uint32_t)(k + 1)},
                       (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.94f}, 1.0f);
        }

        /* Scorched crimson edge when surrounded by high fire concentration */
        float dye[FLUID_MAX_CHANNELS] = {0.0f};
        if (g != NULL) {
            fluid_sample(&g->fluid, pos.x, pos.y, NULL, NULL, dye);
        }
        if (pr->burning || dye[1] > 0.15f) {
            const float scorch_a = pr->burning ? 0.95f : ink_clampf(dye[1] * 2.4f, 0.35f, 0.95f);
            const Vector2 edge[3] = {slip[1], slip[2], slip[3]};
            ink_stroke(r, edge, 3,
                       (BrushProfile){.w_max = 3.2f,
                                      .w_min_ratio = 0.25f,
                                      .entry = 0.12f,
                                      .exit = 0.38f,
                                      .dry = 0.25f,
                                      .seed = seed + 22u},
                       (InkTone){.color = PAL_SHU, .alpha = scorch_a}, 1.0f);
            ink_teardrop(r, slip[1], dir, 5.5f, 3.6f, pal_color_alpha(PAL_SHU_HOT, scorch_a));
        }
    } else {
        /* PROJ_STORM_ORB and PROJ_BOUNCE_ORB */
        ink_teardrop(r, pos, (Vector2){0.0f, -1.0f}, rad * 1.45f, rad * 1.35f,
                     pal_color_alpha(PAL_AO, 0.94f));
        ink_teardrop(r, pos, (Vector2){0.0f, -1.0f}, rad * 0.80f, rad * 0.75f,
                     pal_color_alpha(PAL_AO_HOT, 0.98f));
        const Vector2 z1[3] = {{pos.x - rad * 1.3f, pos.y - 3.0f},
                               {pos.x - rad * 0.6f, pos.y - rad * 1.1f},
                               {pos.x + 2.0f, pos.y - rad * 0.8f}};
        ink_stroke(r, z1, 3,
                   (BrushProfile){.w_max = 2.2f,
                                  .w_min_ratio = 0.35f,
                                  .entry = 0.15f,
                                  .exit = 0.35f,
                                  .dry = 0.0f,
                                  .seed = seed + 12u},
                   (InkTone){.color = PAL_AO_HOT, .alpha = 0.92f}, 1.0f);
        if (pr->kind == PROJ_BOUNCE_ORB) {
            const Vector2 z2[3] = {{pos.x + rad * 1.25f, pos.y + 3.0f},
                                   {pos.x + rad * 0.65f, pos.y + rad * 1.15f},
                                   {pos.x - 2.0f, pos.y + rad * 0.85f}};
            ink_stroke(r, z2, 3,
                       (BrushProfile){.w_max = 2.2f,
                                      .w_min_ratio = 0.35f,
                                      .entry = 0.15f,
                                      .exit = 0.35f,
                                      .dry = 0.0f,
                                      .seed = seed + 13u},
                       (InkTone){.color = PAL_AO, .alpha = 0.92f}, 1.0f);
        }
    }
}

static void draw_ink_orb(RenderState *r, const TransformComp *tr, const InkOrbComp *orb,
                         uint32_t seed, int act_index)
{
    if (orb != NULL && orb->age > 9.5f && ((int)(orb->age * 10.0f) & 1) == 0) {
        return;
    }
    const float cx = tr->x;
    const float cy = tr->y;
    const float rad = tr->radius > 3.0f ? tr->radius : 7.0f;

    Vector2 body[7];
    for (int i = 0; i < 7; ++i) {
        const float a = k_ent_two_pi * (float)i / 7.0f;
        const float j = 0.88f + 0.22f * ((float)((seed + (uint32_t)i * 19u) & 7u) / 7.0f);
        body[i] = (Vector2){cx + cosf(a) * rad * j, cy + sinf(a) * rad * j};
    }
    ink_knockout(r, body, 7, 3.0f, act_index);
    ink_fill_poly(r, body, 7, pal_color_alpha(PAL_SUMI_SCORCH, 0.96f));
    ink_teardrop(r, (Vector2){cx - rad * 0.28f, cy - rad * 0.28f}, (Vector2){0.7f, -0.7f}, 3.6f,
                 2.6f, pal_color_alpha(PAL_KIN_HOT, 0.96f));
}

static void draw_gimmick_effects(RenderState *r, const GameState *g, uint64_t boil,
                                 bool reduce_flash)
{
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        if (!g->ecs.alive[i]) {
            continue;
        }
        const EntityId id = {.index = i, .gen = g->ecs.gen[i]};
        const GimmickComp *gim = game_gimmick(g, id);
        const TransformComp *tr = game_transform(g, id);
        if (gim == NULL || tr == NULL) {
            continue;
        }
        const uint32_t seed = render_entity_seed(id, 4u, boil);
        if (gim->kind == GIMMICK_LIGHTNING_STRIKE) {
            const float rad = tr->radius > 8.0f ? tr->radius : 32.0f;
            const Vector2 center = {tr->x, tr->y};
            const float time_frac = ink_clampf(gim->timer / 0.80f, 0.0f, 1.0f);
            if (game_lightning_strike_is_primed(g, tr->x, tr->y)) {
                /* Primed Ink Lightning Rod Seal: crackling blue-gold lock-on + upward bolt glyph */
                const float spin = reduce_flash ? 0.0f : (r->vfx_time * 3.2f);
                const float pulse =
                    reduce_flash ? 0.94f : (0.86f + 0.14f * sinf(r->vfx_time * 18.0f));
                ink_radial_glow(r, center, rad * 1.12f, rad * 1.12f,
                                pal_color_alpha(PAL_AO_HOT, 0.32f * pulse),
                                pal_color_alpha(PAL_AO, 0.0f));
                ink_arc_stroke(r, center, rad, spin, spin + k_ent_two_pi - 0.14f,
                               (BrushProfile){.w_max = 3.8f,
                                              .w_min_ratio = 0.45f,
                                              .entry = 0.08f,
                                              .exit = 0.12f,
                                              .dry = 0.08f,
                                              .seed = seed + 12u},
                               (InkTone){.color = PAL_AO_HOT, .alpha = 0.96f});
                if (time_frac > 0.01f) {
                    const float a0 = -k_ent_pi * 0.5f;
                    ink_arc_stroke(r, center, rad * 0.72f, a0, a0 + time_frac * k_ent_two_pi,
                                   (BrushProfile){.w_max = 3.0f,
                                                  .w_min_ratio = 0.55f,
                                                  .entry = 0.06f,
                                                  .exit = 0.08f,
                                                  .dry = 0.0f,
                                                  .seed = seed + 13u},
                                   (InkTone){.color = PAL_KIN_HOT, .alpha = 0.95f});
                }
                for (int k = 0; k < 6; ++k) {
                    const float ang = spin * 0.5f + (float)k * (k_ent_two_pi / 6.0f);
                    const float ca = cosf(ang);
                    const float sa = sinf(ang);
                    const Vector2 spark_tick[2] = {
                        {center.x + ca * (rad * 0.82f), center.y + sa * (rad * 0.82f)},
                        {center.x + ca * (rad * 1.18f), center.y + sa * (rad * 1.18f)},
                    };
                    ink_stroke(
                        r, spark_tick, 2,
                        (BrushProfile){.w_max = 2.4f,
                                       .w_min_ratio = 0.35f,
                                       .entry = 0.10f,
                                       .exit = 0.30f,
                                       .dry = 0.0f,
                                       .seed = seed + 16u + (uint32_t)k},
                        (InkTone){.color = (k & 1) ? PAL_KIN_HOT : PAL_AO_HOT, .alpha = 0.92f},
                        1.0f);
                }
                const Vector2 rod_bolt[4] = {
                    {center.x - 1.0f, center.y + 13.0f},
                    {center.x - 4.5f, center.y + 3.0f},
                    {center.x + 4.5f, center.y - 3.5f},
                    {center.x, center.y - 13.0f},
                };
                ink_stroke(r, rod_bolt, 4,
                           (BrushProfile){.w_max = 4.2f,
                                          .w_min_ratio = 0.35f,
                                          .entry = 0.10f,
                                          .exit = 0.12f,
                                          .dry = 0.0f,
                                          .seed = seed + 24u},
                           (InkTone){.color = PAL_AO_HOT, .alpha = 0.95f}, 1.0f);
                ink_stroke(r, rod_bolt, 4,
                           (BrushProfile){.w_max = 2.0f,
                                          .w_min_ratio = 0.45f,
                                          .entry = 0.08f,
                                          .exit = 0.10f,
                                          .dry = 0.0f,
                                          .seed = seed + 25u},
                           (InkTone){.color = PAL_KIN_HOT, .alpha = 0.98f}, 1.0f);
                ink_teardrop(r, (Vector2){center.x, center.y - 14.0f}, (Vector2){0.0f, -1.0f}, 7.0f,
                             4.8f, pal_color_alpha(PAL_KIN_HOT, 0.98f));
            } else {
                /* Unprimed crimson dashed warning ring + inner shrinking timing arc */
                const InkTone warn = {.color = PAL_SHU, .alpha = 0.88f};
                const int segs = 10;
                for (int k = 0; k < segs; ++k) {
                    const float a0 = k_ent_two_pi * (float)k / (float)segs;
                    const float a1 = k_ent_two_pi * ((float)k + 0.55f) / (float)segs;
                    const Vector2 p0 = {tr->x + cosf(a0) * rad, tr->y + sinf(a0) * rad};
                    const Vector2 p1 = {tr->x + cosf(a1) * rad, tr->y + sinf(a1) * rad};
                    ink_dashed_stroke(r, p0, p1, 10.0f, 5.0f, 2.8f, warn, seed + (uint32_t)k);
                }
                if (time_frac > 0.01f) {
                    const float inner_r = rad * (0.34f + 0.44f * time_frac);
                    const float a0 = -k_ent_pi * 0.5f;
                    ink_arc_stroke(r, center, inner_r, a0, a0 + time_frac * k_ent_two_pi,
                                   (BrushProfile){.w_max = 2.2f,
                                                  .w_min_ratio = 0.45f,
                                                  .entry = 0.08f,
                                                  .exit = 0.10f,
                                                  .dry = 0.10f,
                                                  .seed = seed + 28u},
                                   (InkTone){.color = PAL_SHU_HOT, .alpha = 0.82f});
                }
                const Vector2 tick[2] = {{tr->x - 5.0f, tr->y - 9.0f},
                                         {tr->x + 5.0f, tr->y + 9.0f}};
                ink_stroke(r, tick, 2,
                           (BrushProfile){.w_max = 3.2f,
                                          .w_min_ratio = 0.25f,
                                          .entry = 0.15f,
                                          .exit = 0.35f,
                                          .dry = 0.1f,
                                          .seed = seed + 30u},
                           (InkTone){.color = PAL_SHU, .alpha = 0.94f}, 1.0f);
            }
        } else if (gim->kind == GIMMICK_KAMAITACHI_VORTEX) {
            const float rad = tr->radius > 10.0f ? tr->radius : 72.0f;
            const float dir = gimmick_kamaitachi_spin_dir(gim);
            const float spin = r->vfx_time * 6.0f * dir;
            ink_arc_stroke(r, (Vector2){tr->x, tr->y}, rad * 0.72f, spin, spin - dir * 4.2f,
                           (BrushProfile){.w_max = 4.2f,
                                          .w_min_ratio = 0.25f,
                                          .entry = 0.15f,
                                          .exit = 0.45f,
                                          .dry = 0.45f,
                                          .seed = seed + 40u},
                           (InkTone){.color = PAL_SUMI_HEAVY, .alpha = 0.65f});
        } else if (gim->kind == GIMMICK_TENGU_FEATHER) {
            /* Crimson Feather-Core: wind-catch arcs, owner pointer & fast danger pulse near expiry
             */
            const float rad = tr->radius > 8.0f ? tr->radius : 22.0f;
            const Vector2 center = {tr->x, tr->y};
            const float life_ratio =
                gim->param_a > 1e-4f ? ink_clampf(gim->timer / gim->param_a, 0.0f, 1.0f) : 1.0f;
            const bool urgent = (life_ratio < 0.28f);
            const float spin = reduce_flash ? 0.0f : (r->vfx_time * (urgent ? 7.2f : 4.5f));
            const float pulse = reduce_flash
                                    ? (urgent ? 0.94f : 0.90f)
                                    : (urgent ? (0.72f + 0.28f * sinf(r->vfx_time * 22.0f))
                                              : (0.88f + 0.12f * sinf(r->vfx_time * 8.0f)));
            ink_wash(r, center, rad * 1.15f, rad * 1.15f, 0.0f,
                     (InkTone){.color = urgent ? PAL_SHU_HOT : PAL_SHU,
                               .alpha = (urgent ? 0.42f : 0.28f) * pulse},
                     1, seed + 50u);
            ink_arc_stroke(r, center, rad * 1.10f, spin,
                           spin + k_ent_two_pi * (0.25f + 0.75f * life_ratio),
                           (BrushProfile){.w_max = urgent ? 4.0f : 3.2f,
                                          .w_min_ratio = 0.30f,
                                          .entry = 0.12f,
                                          .exit = 0.35f,
                                          .dry = 0.20f,
                                          .seed = seed + 51u},
                           (InkTone){.color = urgent ? PAL_SHU_HOT : PAL_KIN,
                                     .alpha = urgent ? (0.82f + 0.16f * pulse) : 0.90f});

            /* 2 orbiting wind-current arcs with leading chevrons ("hit me with wind") */
            const float wind_r = rad * 1.44f;
            for (int k = 0; k < 2; ++k) {
                const float wa0 = -spin * 0.85f + (float)k * k_ent_pi;
                const float wa1 = wa0 + 1.18f;
                ink_arc_stroke(r, center, wind_r, wa0, wa1,
                               (BrushProfile){.w_max = 2.6f,
                                              .w_min_ratio = 0.28f,
                                              .entry = 0.18f,
                                              .exit = 0.22f,
                                              .dry = 0.22f,
                                              .seed = seed + 54u + (uint32_t)k},
                               (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.68f});
                ink_arc_stroke(
                    r, center, wind_r - 1.5f, wa0 + 0.12f, wa1 - 0.06f,
                    (BrushProfile){.w_max = 1.6f,
                                   .w_min_ratio = 0.35f,
                                   .entry = 0.15f,
                                   .exit = 0.18f,
                                   .dry = 0.10f,
                                   .seed = seed + 56u + (uint32_t)k},
                    (InkTone){.color = urgent ? PAL_SHU_HOT : PAL_KIN_HOT, .alpha = 0.88f});
                const Vector2 tip = {center.x + cosf(wa1) * wind_r, center.y + sinf(wa1) * wind_r};
                const Vector2 tan = {-sinf(wa1), cosf(wa1)};
                const Vector2 nrm = {cosf(wa1), sinf(wa1)};
                const Vector2 chev[3] = {
                    {tip.x - tan.x * 6.0f + nrm.x * 4.2f, tip.y - tan.y * 6.0f + nrm.y * 4.2f},
                    tip,
                    {tip.x - tan.x * 6.0f - nrm.x * 4.2f, tip.y - tan.y * 6.0f - nrm.y * 4.2f},
                };
                ink_stroke(r, chev, 3,
                           (BrushProfile){.w_max = 2.2f,
                                          .w_min_ratio = 0.45f,
                                          .entry = 0.10f,
                                          .exit = 0.10f,
                                          .dry = 0.0f,
                                          .seed = seed + 58u + (uint32_t)k},
                           (InkTone){.color = urgent ? PAL_SHU_HOT : PAL_KIN_HOT, .alpha = 0.92f},
                           1.0f);
            }

            /* Subtle golden directional pointer aimed toward owner O-Tengu */
            if (gim->owner_id.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, gim->owner_id)) {
                const TransformComp *otr = game_transform(g, gim->owner_id);
                if (otr != NULL) {
                    const float odx = otr->x - center.x;
                    const float ody = otr->y - center.y;
                    const float odist = hypotf(odx, ody);
                    if (odist > 1e-3f) {
                        const float ux = odx / odist;
                        const float uy = ody / odist;
                        const float px = -uy;
                        const float py = ux;
                        const float tip_r = rad * 1.98f;
                        const float base_r = rad * 1.58f;
                        const Vector2 ptr[3] = {
                            {center.x + ux * base_r + px * 5.5f,
                             center.y + uy * base_r + py * 5.5f},
                            {center.x + ux * tip_r, center.y + uy * tip_r},
                            {center.x + ux * base_r - px * 5.5f,
                             center.y + uy * base_r - py * 5.5f},
                        };
                        ink_stroke(r, ptr, 3,
                                   (BrushProfile){.w_max = 3.2f,
                                                  .w_min_ratio = 0.45f,
                                                  .entry = 0.10f,
                                                  .exit = 0.10f,
                                                  .dry = 0.0f,
                                                  .seed = seed + 62u},
                                   (InkTone){.color = PAL_KIN, .alpha = 0.90f}, 1.0f);
                        ink_stroke(r, ptr, 3,
                                   (BrushProfile){.w_max = 1.6f,
                                                  .w_min_ratio = 0.50f,
                                                  .entry = 0.08f,
                                                  .exit = 0.08f,
                                                  .dry = 0.0f,
                                                  .seed = seed + 63u},
                                   (InkTone){.color = PAL_KIN_HOT, .alpha = 0.96f}, 1.0f);
                    }
                }
            }

            const Vector2 dir = {cosf(spin * 0.45f), sinf(spin * 0.45f)};
            ink_teardrop(r, center, dir, rad * 0.85f, rad * 0.42f, pal_color_alpha(PAL_SHU, 0.94f));
            ink_teardrop(r, center, dir, rad * 0.48f, rad * 0.24f,
                         pal_color_alpha(PAL_KIN_HOT, 0.96f));
        }
    }
}

void render_draw_boss_stagger_arc(RenderState *r, const GameState *g, const TransformComp *tr,
                                  const EnemyComp *en, const BossComp *boss, uint32_t seed)
{
    if (r == NULL || g == NULL || tr == NULL || en == NULL || boss == NULL) {
        return;
    }
    const bool eligible = (en->def_id == ENEMY_BOSS_TENGU) || (en->def_id == ENEMY_BOSS_NUE) ||
                          (en->def_id == ENEMY_BOSS_RYU && boss->phase_idx >= 1);
    if (!eligible || boss->stagger <= 0.0f || boss->break_t > 0.0f) {
        return;
    }
    const float thresh = boss_break_threshold(g);
    const float frac = thresh > 1e-4f ? ink_clampf(boss->stagger / thresh, 0.0f, 1.0f) : 0.0f;
    if (frac <= 1e-4f) {
        return;
    }
    const float rad = (tr->radius > 10.0f ? tr->radius : 36.0f) + 22.0f;
    const Vector2 center = {tr->x, tr->y};
    const float a0 = -k_ent_pi * 0.5f;
    ink_arc_stroke(r, center, rad, a0, a0 + k_ent_two_pi,
                   (BrushProfile){.w_max = 2.6f,
                                  .w_min_ratio = 0.55f,
                                  .entry = 0.05f,
                                  .exit = 0.05f,
                                  .dry = 0.15f,
                                  .seed = seed + 301u},
                   (InkTone){.color = PAL_SUMI_CLEAR, .alpha = 0.30f});
    ink_arc_stroke(r, center, rad, a0, a0 + frac * k_ent_two_pi,
                   (BrushProfile){.w_max = 3.2f,
                                  .w_min_ratio = 0.65f,
                                  .entry = 0.08f,
                                  .exit = 0.08f,
                                  .dry = 0.0f,
                                  .seed = seed + 302u},
                   (InkTone){.color = PAL_KIN, .alpha = 0.70f});
}

void render_draw_boss_break_ring(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                                 const BossComp *boss, bool reduce_flash, uint32_t seed)
{
    if (r == NULL || tr == NULL || en == NULL || boss == NULL || boss->break_t <= 0.0f) {
        return;
    }
    const float rad = tr->radius > 10.0f ? tr->radius : 36.0f;
    const float dur = boss_break_duration_for(en->def_id, (BossBreakKind)boss->break_kind);
    const float frac = dur > 1e-4f ? ink_clampf(boss->break_t / dur, 0.0f, 1.0f) : 0.0f;
    const float rot = reduce_flash ? 0.0f : (r->vfx_time * 1.2f);
    const Vector2 center = {tr->x, tr->y};

    /* Inner gold brush ring (r + 18) and outer sumi ring (r + 28). */
    ink_arc_stroke(r, center, rad + 18.0f, rot, rot + k_ent_two_pi - 0.18f,
                   (BrushProfile){.w_max = 3.2f,
                                  .w_min_ratio = 0.55f,
                                  .entry = 0.08f,
                                  .exit = 0.12f,
                                  .dry = 0.05f,
                                  .seed = seed + 310u},
                   (InkTone){.color = PAL_KIN_HOT, .alpha = 0.92f});
    ink_arc_stroke(r, center, rad + 28.0f, -rot, -rot + k_ent_two_pi - 0.24f,
                   (BrushProfile){.w_max = 2.4f,
                                  .w_min_ratio = 0.45f,
                                  .entry = 0.08f,
                                  .exit = 0.14f,
                                  .dry = 0.15f,
                                  .seed = seed + 311u},
                   (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.85f});

    /* Closing remaining-duration arc between the two rings. */
    if (frac > 0.01f) {
        const float a0 = -k_ent_pi * 0.5f;
        ink_arc_stroke(r, center, rad + 23.0f, a0, a0 + frac * k_ent_two_pi,
                       (BrushProfile){.w_max = 4.0f,
                                      .w_min_ratio = 0.70f,
                                      .entry = 0.06f,
                                      .exit = 0.06f,
                                      .dry = 0.0f,
                                      .seed = seed + 312u},
                       (InkTone){.color = PAL_KIN, .alpha = 0.94f});
    }

    /* 6 rotating radial ticks highlighting the Break state. */
    for (int k = 0; k < 6; ++k) {
        const float ang = rot + (float)k * (k_ent_two_pi / 6.0f);
        const float ca = cosf(ang);
        const float sa = sinf(ang);
        const Vector2 tick[2] = {
            {center.x + ca * (rad + 14.0f), center.y + sa * (rad + 14.0f)},
            {center.x + ca * (rad + 33.0f), center.y + sa * (rad + 33.0f)},
        };
        ink_stroke(r, tick, 2,
                   (BrushProfile){.w_max = 2.4f,
                                  .w_min_ratio = 0.40f,
                                  .entry = 0.12f,
                                  .exit = 0.25f,
                                  .dry = 0.0f,
                                  .seed = seed + 315u + (uint32_t)k},
                   (InkTone){.color = PAL_KIN_HOT, .alpha = 0.90f}, 1.0f);
    }
}

void render_draw_nue_grounded_ring(RenderState *r, const TransformComp *tr, const EnemyComp *en,
                                   const BossComp *boss, const HealthComp *hp, uint32_t seed)
{
    if (r == NULL || tr == NULL || en == NULL || boss == NULL || hp == NULL) {
        return;
    }
    if (en->def_id != ENEMY_BOSS_NUE || en->ai_state != 1 || hp->invuln_t > 0.0f) {
        return;
    }
    const float rad = tr->radius > 10.0f ? tr->radius : 40.0f;
    const Vector2 center = {tr->x, tr->y};

    /* Grounded indigo-bright ring signaling slam vulnerability. */
    ink_arc_stroke(r, center, rad + 16.0f, 0.0f, k_ent_two_pi - 0.12f,
                   (BrushProfile){.w_max = 2.8f,
                                  .w_min_ratio = 0.55f,
                                  .entry = 0.08f,
                                  .exit = 0.10f,
                                  .dry = 0.05f,
                                  .seed = seed + 330u},
                   (InkTone){.color = PAL_AO_HOT, .alpha = 0.85f});

    /* Remaining grounded window arc. */
    if (boss->window_total > 1e-4f && en->fire_cd > 0.0f) {
        const float frac = ink_clampf(en->fire_cd / boss->window_total, 0.0f, 1.0f);
        const float a0 = -k_ent_pi * 0.5f;
        ink_arc_stroke(r, center, rad + 21.0f, a0, a0 + frac * k_ent_two_pi,
                       (BrushProfile){.w_max = 3.4f,
                                      .w_min_ratio = 0.65f,
                                      .entry = 0.06f,
                                      .exit = 0.06f,
                                      .dry = 0.0f,
                                      .seed = seed + 331u},
                       (InkTone){.color = PAL_AO, .alpha = 0.88f});
    }

    /* 4 short grounding pin ticks beneath the body. */
    static const float k_pin_angles[4] = {0.785398f, 1.308997f, 1.832596f, 2.356194f};
    for (int k = 0; k < 4; ++k) {
        const float ca = cosf(k_pin_angles[k]);
        const float sa = sinf(k_pin_angles[k]);
        const Vector2 pin[2] = {
            {center.x + ca * (rad + 11.0f), center.y + sa * (rad + 11.0f)},
            {center.x + ca * (rad + 25.0f), center.y + sa * (rad + 25.0f)},
        };
        ink_stroke(r, pin, 2,
                   (BrushProfile){.w_max = 2.6f,
                                  .w_min_ratio = 0.45f,
                                  .entry = 0.10f,
                                  .exit = 0.25f,
                                  .dry = 0.0f,
                                  .seed = seed + 334u + (uint32_t)k},
                   (InkTone){.color = PAL_AO_HOT, .alpha = 0.90f}, 1.0f);
    }
}

void render_draw_ryu_ward(RenderState *r, const GameState *g, const TransformComp *tr,
                          const BossComp *boss, uint32_t seed)
{
    if (r == NULL || g == NULL || tr == NULL || boss == NULL || boss->phase_idx != 0) {
        return;
    }
    const Vector2 center = {tr->x, tr->y};
    const float ward_r = 62.0f;
    const float alpha = r->ryu_ward_flash_t > 0.0f ? 0.95f : 0.55f;

    /* 12-dash sumi ward circle indicating invulnerable Phase 1 head. */
    for (int k = 0; k < 12; ++k) {
        const float a0 = (float)k * (k_ent_two_pi / 12.0f);
        ink_arc_stroke(r, center, ward_r, a0, a0 + 0.30f,
                       (BrushProfile){.w_max = 2.8f,
                                      .w_min_ratio = 0.55f,
                                      .entry = 0.10f,
                                      .exit = 0.12f,
                                      .dry = 0.10f,
                                      .seed = seed + 340u + (uint32_t)k},
                       (InkTone){.color = PAL_SUMI_DARK, .alpha = alpha});
    }

    /* 3 seal dots at 120 deg in orb colors (alive filled, broken hollow). */
    static const PaletteId k_seal_pal[GAME_RYU_ORB_COUNT] = {PAL_SHU, PAL_AO, PAL_GOFUN};
    for (int k = 0; k < GAME_RYU_ORB_COUNT; ++k) {
        const float ang = -k_ent_pi * 0.5f + (float)k * (k_ent_two_pi / 3.0f);
        const Vector2 sp = {center.x + cosf(ang) * ward_r, center.y + sinf(ang) * ward_r};
        const bool broken = (g->ryu_body.orb_broken_mask & (uint8_t)(1u << (unsigned)k)) != 0u;
        if (broken) {
            ink_arc_stroke(r, sp, 5.2f, 0.0f, k_ent_two_pi - 0.15f,
                           (BrushProfile){.w_max = 1.8f,
                                          .w_min_ratio = 0.50f,
                                          .entry = 0.10f,
                                          .exit = 0.10f,
                                          .dry = 0.25f,
                                          .seed = seed + 360u + (uint32_t)k},
                           (InkTone){.color = PAL_SUMI_CLEAR, .alpha = 0.80f});
        } else {
            ink_teardrop(r, sp, (Vector2){0.0f, -1.0f}, 7.2f, 6.4f,
                         pal_color_alpha(k_seal_pal[k], 0.94f));
            ink_arc_stroke(r, sp, 5.6f, 0.0f, k_ent_two_pi,
                           (BrushProfile){.w_max = 1.6f,
                                          .w_min_ratio = 0.50f,
                                          .entry = 0.10f,
                                          .exit = 0.10f,
                                          .dry = 0.0f,
                                          .seed = seed + 365u + (uint32_t)k},
                           (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.88f});
        }
    }
}

void render_draw_ryu_orb_target(RenderState *r, const GameState *g, const TransformComp *tr,
                                const BossComp *boss, bool reduce_flash, uint32_t seed)
{
    if (r == NULL || g == NULL || tr == NULL || boss == NULL) {
        return;
    }
    const Vector2 center = {tr->x, tr->y};
    const bool is_active = (g->ryu_body.active_orb_slot == boss->part_id);
    if (!is_active) {
        ink_arc_stroke(r, center, 36.0f, 0.0f, k_ent_two_pi - 0.12f,
                       (BrushProfile){.w_max = 2.2f,
                                      .w_min_ratio = 0.50f,
                                      .entry = 0.10f,
                                      .exit = 0.10f,
                                      .dry = 0.10f,
                                      .seed = seed + 370u},
                       (InkTone){.color = PAL_GOFUN, .alpha = 0.45f});
        return;
    }

    ink_arc_stroke(r, center, 40.0f, 0.0f, k_ent_two_pi - 0.08f,
                   (BrushProfile){.w_max = 3.0f,
                                  .w_min_ratio = 0.60f,
                                  .entry = 0.08f,
                                  .exit = 0.08f,
                                  .dry = 0.0f,
                                  .seed = seed + 372u},
                   (InkTone){.color = PAL_KIN, .alpha = 0.90f});

    /* 3 inward chevrons pulsing at 2 Hz toward the active Dragon Orb. */
    const float pulse = reduce_flash ? 0.0f : (4.0f * sinf(k_ent_two_pi * 2.0f * r->vfx_time));
    const float tip_r = 42.0f + pulse;
    const float tail_r = 52.0f + pulse;
    for (int k = 0; k < 3; ++k) {
        const float ang = -k_ent_pi * 0.5f + (float)k * (k_ent_two_pi / 3.0f);
        const float ca = cosf(ang);
        const float sa = sinf(ang);
        const float px = -sa;
        const float py = ca;
        const Vector2 chev[3] = {
            {center.x + ca * tail_r + px * 6.5f, center.y + sa * tail_r + py * 6.5f},
            {center.x + ca * tip_r, center.y + sa * tip_r},
            {center.x + ca * tail_r - px * 6.5f, center.y + sa * tail_r - py * 6.5f},
        };
        ink_stroke(r, chev, 3,
                   (BrushProfile){.w_max = 2.6f,
                                  .w_min_ratio = 0.55f,
                                  .entry = 0.10f,
                                  .exit = 0.10f,
                                  .dry = 0.0f,
                                  .seed = seed + 375u + (uint32_t)k},
                   (InkTone){.color = PAL_KIN_HOT, .alpha = 0.94f}, 1.0f);
    }
}

static void draw_intruder_boss_hud(RenderState *r, const GameState *g, const TransformComp *tr,
                                   const EnemyComp *en, const BossComp *boss, const HealthComp *hp,
                                   uint32_t seed)
{
    if (hp == NULL || hp->max_hp <= 0 || boss == NULL) {
        return;
    }
    const float rad = tr->radius > 10.0f ? tr->radius : 40.0f;
    const float bar_w = 112.0f;
    const float half_panel_w = bar_w * 0.5f + 4.0f;
    const float cx =
        ink_clampf(tr->x, bar_w * 0.5f + 16.0f, (float)INK_SCREEN_W - bar_w * 0.5f - 16.0f);
    const float screen_cx = (float)INK_SCREEN_W * 0.5f;
    const bool has_main_boss =
        g->run.boss_id.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, g->run.boss_id);
    const bool has_cue_strip = has_main_boss || (vfx_boss_cue(g) != VFX_BOSS_CUE_NONE);
    const float top_hud_bottom = has_main_boss ? 124.0f : (has_cue_strip ? 102.0f : 72.0f);
    const float top_hud_half_w = has_cue_strip ? 350.0f : 260.0f;
    const float above_top_y = tr->y - rad - 34.0f;
    const float above_panel_top = above_top_y - 16.0f;
    const bool overlaps_center_hud = (fabsf(cx - screen_cx) < top_hud_half_w + half_panel_w) &&
                                     (above_panel_top < top_hud_bottom);
    const bool overlaps_side_hud =
        (cx + half_panel_w > (float)INK_SCREEN_W - 240.0f && above_panel_top < 112.0f) ||
        (cx - half_panel_w < 240.0f && above_panel_top < 84.0f);
    const bool flip_below = overlaps_center_hud || overlaps_side_hud || (above_panel_top < 12.0f);
    const float top_y = flip_below
                            ? ink_clampf(tr->y + rad + 32.0f, 30.0f, (float)INK_SCREEN_H - 28.0f)
                            : above_top_y;
    const Rectangle bg = {cx - bar_w * 0.5f - 4.0f, top_y - 16.0f, bar_w + 8.0f, 30.0f};
    ink_fill_panel(r, bg, PAL_GOFUN, 0.90f, PAL_SHU, 0.92f, seed + 360u);

    const char *tag = text_get(TEXT_HUD_INTRUDER_TAG, r->use_ja);
    const char *name = text_get(text_enemy_name(en->def_id), r->use_ja);
    char label[64];
    snprintf(label, sizeof label, "%s %s", tag, name);
    render_draw_text_fit(r, label, (Vector2){cx, top_y - 9.0f}, bar_w, 12.0f, 10.0f, PAL_SHU, 0.98f,
                         false);

    const float hp_frac = ink_clampf((float)hp->hp / (float)hp->max_hp, 0.0f, 1.0f);
    const Vector2 hp_bg[4] = {{cx - bar_w * 0.5f, top_y},
                              {cx + bar_w * 0.5f, top_y},
                              {cx + bar_w * 0.5f, top_y + 6.0f},
                              {cx - bar_w * 0.5f, top_y + 6.0f}};
    ink_fill_poly(r, hp_bg, 4, pal_color_alpha(PAL_SUMI_CLEAR, 0.85f));
    if (hp_frac > 0.005f) {
        const Vector2 hp_fg[4] = {{cx - bar_w * 0.5f, top_y},
                                  {cx - bar_w * 0.5f + bar_w * hp_frac, top_y},
                                  {cx - bar_w * 0.5f + bar_w * hp_frac, top_y + 6.0f},
                                  {cx - bar_w * 0.5f, top_y + 6.0f}};
        ink_fill_poly(r, hp_fg, 4, pal_color_alpha(PAL_BENGARA, 0.96f));
    }

    const float thresh = boss_break_threshold(g);
    const float st_frac =
        boss->break_t > 0.0f
            ? ink_clampf(boss->break_t /
                             fmaxf(0.1f, boss_break_duration_for(en->def_id,
                                                                 (BossBreakKind)boss->break_kind)),
                         0.0f, 1.0f)
            : (thresh > 1e-4f ? ink_clampf(boss->stagger / thresh, 0.0f, 1.0f) : 0.0f);
    const Vector2 st_bg[4] = {{cx - bar_w * 0.5f, top_y + 8.0f},
                              {cx + bar_w * 0.5f, top_y + 8.0f},
                              {cx + bar_w * 0.5f, top_y + 11.0f},
                              {cx - bar_w * 0.5f, top_y + 11.0f}};
    ink_fill_poly(r, st_bg, 4, pal_color_alpha(PAL_SUMI_CLEAR, 0.55f));
    if (st_frac > 0.005f) {
        const Vector2 st_fg[4] = {{cx - bar_w * 0.5f, top_y + 8.0f},
                                  {cx - bar_w * 0.5f + bar_w * st_frac, top_y + 8.0f},
                                  {cx - bar_w * 0.5f + bar_w * st_frac, top_y + 11.0f},
                                  {cx - bar_w * 0.5f, top_y + 11.0f}};
        ink_fill_poly(r, st_fg, 4,
                      pal_color_alpha(boss->break_t > 0.0f ? PAL_KIN_HOT : PAL_KIN, 0.95f));
    }
}

static void draw_boss_signifiers(RenderState *r, const GameState *g, const TransformComp *tr,
                                 const EnemyComp *en, const BossComp *boss, const HealthComp *hp,
                                 bool reduce_flash, uint32_t seed)
{
    if (boss == NULL || en == NULL) {
        return;
    }
    if (en->def_id == ENEMY_BOSS_TENGU) {
        render_draw_boss_stagger_arc(r, g, tr, en, boss, seed);
        render_draw_boss_break_ring(r, tr, en, boss, reduce_flash, seed);
    } else if (en->def_id == ENEMY_BOSS_NUE) {
        render_draw_nue_grounded_ring(r, tr, en, boss, hp, seed);
        render_draw_boss_stagger_arc(r, g, tr, en, boss, seed);
        render_draw_boss_break_ring(r, tr, en, boss, reduce_flash, seed);
    } else if (en->def_id == ENEMY_BOSS_RYU) {
        render_draw_ryu_ward(r, g, tr, boss, seed);
        render_draw_boss_stagger_arc(r, g, tr, en, boss, seed);
        render_draw_boss_break_ring(r, tr, en, boss, reduce_flash, seed);
    }
    if ((en->elite_flags & ENEMY_FLAG_INTRUDER_BOSS) != 0u) {
        draw_intruder_boss_hud(r, g, tr, en, boss, hp, seed);
    }
}

static void draw_shot(RenderState *r, const GameState *g, EntityId id, const TransformComp *tr,
                      const ProjComp *pr, uint64_t boil, int act_index)
{
    const uint32_t seed = render_entity_seed(id, 2u, boil);
    if (tr->dissolving) {
        const float u = ink_clampf(tr->dissolve_t / 0.6f, 0.0f, 1.0f);
        const float rad = (tr->radius > 3.0f ? tr->radius : 7.0f) * (1.1f + 0.8f * u);
        ink_wash(r, (Vector2){tr->x, tr->y}, rad, rad * 0.88f, u * 0.8f,
                 (InkTone){.color = PAL_SUMI_LIGHT, .alpha = (1.0f - u) * 0.65f}, 1, seed);
        return;
    }
    draw_projectile(r, g, id, tr, game_velocity(g, id), pr, seed, act_index);
}

static void draw_shots(RenderState *r, const GameState *g, int act_index, bool hostile)
{
    const uint64_t boil = g->ticks / 6u;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        if (!g->ecs.alive[i]) {
            continue;
        }
        const EntityId id = {.index = i, .gen = g->ecs.gen[i]};
        const TransformComp *tr = game_transform(g, id);
        const ProjComp *pr = game_proj(g, id);
        if (tr != NULL && pr != NULL && (!pr->deflected && !tr->dissolving) == hostile) {
            draw_shot(r, g, id, tr, pr, boil, act_index);
        }
    }
}

/* Two closing brackets on the few threats that will land next; gold once they can be read as a
 * 見切り. Capped at VFX_MAX_URGENT so a crowded field still has one obvious answer. */
static void draw_urgent_cues(RenderState *r, const GameState *g)
{
    if (g->shrine_count <= 0 || g->phase != RUN_PHASE_PLAYING) {
        return;
    }
    const ShrineState *sh = &g->shrines[0];
    VfxThreat threats[ECS_MAX_ENTITIES];
    int32_t n = 0;
    for (uint32_t i = 0; i < g->ecs.high_water && i < ECS_MAX_ENTITIES; ++i) {
        if (!g->ecs.alive[i]) {
            continue;
        }
        const EntityId id = {.index = i, .gen = g->ecs.gen[i]};
        const TransformComp *tr = game_transform(g, id);
        const VelocityComp *vel = game_velocity(g, id);
        const ProjComp *pr = game_proj(g, id);
        if (tr != NULL && vel != NULL && pr != NULL && !pr->deflected && !tr->dissolving) {
            threats[n++] = (VfxThreat){tr->x, tr->y, vel->vx, vel->vy, tr->radius};
        }
    }
    VfxUrgent urgent[VFX_MAX_URGENT];
    const int32_t picked = vfx_rank_urgent(threats, n, sh->x, sh->y, sh->hit_radius_proj, urgent);
    for (int32_t k = 0; k < picked; ++k) {
        const VfxThreat *t = &threats[urgent[k].index];
        const float w = urgent[k].urgent;
        const float d = hypotf(t->x - sh->x, t->y - sh->y);
        const bool ripe = d <= GAME_JUST_RING_PX;
        const float ang = atan2f(t->vy, t->vx);
        const float rad = fmaxf(t->radius, 7.0f) + 24.0f - 12.0f * w;
        for (int side = -1; side <= 1; side += 2) {
            const float mid = ang + (float)side * k_ent_pi * 0.5f;
            const BrushProfile prof = {.w_max = 2.2f + 1.8f * w,
                                       .w_min_ratio = 0.25f,
                                       .entry = 0.28f,
                                       .exit = 0.28f,
                                       .seed = 71u + (uint32_t)(k * 2 + side)};
            ink_arc_stroke(r, (Vector2){t->x, t->y}, rad, mid - 0.62f, mid + 0.62f, prof,
                           (InkTone){.color = ripe ? PAL_KIN : PAL_SHU,
                                     .alpha = (k == 0 ? 0.95f : 0.62f) * (0.35f + 0.65f * w)});
        }
    }
}

void render_draw_hostile_shots(RenderState *r, const GameState *g, int act_index)
{
    if (r == NULL || g == NULL) {
        return;
    }
    render_set_blend(r, BLEND_ALPHA);
    draw_shots(r, g, act_index, true);
    draw_urgent_cues(r, g);
}

/* Procedural figures take their pose through the matrix stack, so whatever they draw follows. */
static bool push_pose(const SpritePose *pose, float foot_x, float foot_y)
{
    if (sprite_pose_is_identity(pose)) {
        return false;
    }
    rlPushMatrix();
    rlTranslatef(foot_x + pose->dx, foot_y + pose->dy, 0.0f);
    rlRotatef(pose->rot * RAD2DEG, 0.0f, 0.0f, 1.0f);
    rlScalef(pose->sx, pose->sy, 1.0f);
    rlTranslatef(-foot_x, -foot_y, 0.0f);
    return true;
}

/* A drop of ink falls first and spreads; the figure then stands up out of it. */
static void draw_spawn_pools(RenderState *r, const GameState *g)
{
    for (uint32_t i = 0; i < g->ecs.high_water && i < ECS_MAX_ENTITIES; ++i) {
        const CharAnim *a = &r->anim[i];
        if (!a->live || a->def_id == ENEMY_BOSS_RYU || a->def_id == ENEMY_BOSS_RYU_ORB) {
            continue;
        }
        const float k = sprite_spawn_pool(a->age, a->weight);
        if (k <= 0.01f) {
            continue;
        }
        const float rad = fmaxf(a->tr.radius, 14.0f);
        const Vector2 at = {a->tr.x, a->tr.y + rad * 0.95f};
        vfx_soft(r, at, rad * 2.3f * k, rad * 0.95f * k, PAL_SUMI_SCORCH, 0.90f * k);
        vfx_soft(r, at, rad * 1.5f * k, rad * 0.55f * k, PAL_SUMI_SCORCH, 0.95f * k);
    }
}

static void draw_ghosts(RenderState *r, int act_index)
{
    for (int i = 0; i < RENDER_MAX_GHOSTS; ++i) {
        const VfxGhost *ghost = &r->ghosts[i];
        if (!ghost->active) {
            continue;
        }
        if (ghost->painted) {
            render_sprite_draw_ghost(r, ghost, act_index);
            continue;
        }
        const float u = ink_clampf(ghost->age / ghost->life, 0.0f, 1.0f);
        const float go = vfx_ease_out(u);
        const bool heavy = sprite_weight(ghost->def_id) >= SPR_WEIGHT_HEAVY;
        TransformComp tr = ghost->tr;
        tr.x += ghost->dx * go * (heavy ? 16.0f : 54.0f);
        tr.y += ghost->dy * go * (heavy ? 16.0f : 54.0f);
        const float a = 1.0f - vfx_ease_in_out(u * 1.5f);
        const float rad = fmaxf(tr.radius, 12.0f) * (1.0f + 0.7f * go);
        vfx_splat(r, (Vector2){tr.x, tr.y},
                  &(VfxSplat){.rad = rad * 1.5f,
                              .dir = {ghost->dx, ghost->dy},
                              .bias = 0.75f,
                              .spikes = 9,
                              .grow = 0.4f + 0.6f * go,
                              .seed = ghost->seed},
                  PAL_SUMI_DARK, (1.0f - u) * 0.85f);
        if (a <= 0.02f) {
            continue;
        }
        const SpritePose pose = {.rot = ghost->dx * go * (heavy ? 0.30f : 0.9f),
                                 .sx = 1.0f + 0.25f * go,
                                 .sy = 1.0f - 0.35f * go,
                                 .alpha = 1.0f};
        const bool posed = push_pose(&pose, tr.x, tr.y);
        if (ghost->def_id == ENEMY_SHADOW_DASHER) {
            draw_enemy_shadow_dasher(r, &tr, &ghost->vel, &(EnemyComp){0}, ghost->seed, act_index,
                                     a);
        } else if (ghost->def_id == ENEMY_IRON_DIVER) {
            draw_enemy_iron_diver(r, &tr, &(EnemyComp){.def_id = ENEMY_IRON_DIVER}, ghost->seed,
                                  act_index, a);
        }
        if (posed) {
            rlPopMatrix();
        }
    }
}

void render_draw_entities(RenderState *r, const GameState *g, int act_index, bool reduce_flash)
{
    if (r == NULL || g == NULL) {
        return;
    }
    const uint64_t boil = g->ticks / 6u;
    const uint32_t hw = g->ecs.high_water;

    render_set_blend(r, BLEND_ALPHA);
    r->calm = reduce_flash;
    /* Large effects soak into the paper under everything that can hurt or be hurt. */
    render_vfx_draw_ground(r, g);
    draw_gimmick_effects(r, g, boil, reduce_flash);

    /* Layer 5: Ink orbs & projectiles */
    for (uint32_t i = 0; i < hw; ++i) {
        if (!g->ecs.alive[i]) {
            continue;
        }
        const EntityId id = {.index = i, .gen = g->ecs.gen[i]};
        const TransformComp *tr = game_transform(g, id);
        if (tr == NULL) {
            continue;
        }
        const InkOrbComp *orb = game_orb(g, id);
        if (orb != NULL) {
            draw_ink_orb(r, tr, orb, render_entity_seed(id, 1u, boil), act_index);
        }
    }

    draw_shots(r, g, act_index, false);
    draw_spawn_pools(r, g);

    /* Layer 6: Shrines, enemies, bosses. Painted characters lay every paper halo first so no
     * neighbour's halo cuts into another body. */
    render_sprite_draw_halos(r, g, act_index);
    render_draw_yokai_halos(r, g, act_index);
    for (int32_t s = 0; s < g->shrine_count && s < GAME_MAX_SHRINES; ++s) {
        if (!render_sprite_draw_shrine(r, g, s, act_index)) {
            draw_shrine(r, &g->shrines[s], g->ticks, act_index);
        }
    }

    const ShrineState *primary_shrine = g->shrine_count > 0 ? &g->shrines[0] : NULL;
    for (uint32_t i = 0; i < hw; ++i) {
        if (!g->ecs.alive[i]) {
            continue;
        }
        const EntityId id = {.index = i, .gen = g->ecs.gen[i]};
        const TransformComp *tr = game_transform(g, id);
        const EnemyComp *en = game_enemy(g, id);
        if (tr == NULL || en == NULL) {
            continue;
        }

        const uint32_t seed = render_entity_seed(id, 3u, boil);
        if (render_draw_yokai(r, g, id, seed, act_index, 1.0f)) {
            if (!tr->dissolving) {
                const TransformComp body = render_yokai_status_body(g, id);
                draw_status_overlays(r, &body, game_status(g, id), game_health(g, id),
                                     char_anim_get(r, id), seed);
            }
            continue;
        }
        if (tr->dissolving) {
            if (!render_sprite_draw_enemy(r, g, id, primary_shrine, act_index)) {
                const float u = ink_clampf(tr->dissolve_t / 0.6f, 0.0f, 1.0f);
                const float rad = (tr->radius > 6.0f ? tr->radius : 18.0f) * (1.0f + 0.55f * u);
                ink_wash(r, (Vector2){tr->x, tr->y}, rad, rad * 0.86f, u * 0.6f,
                         (InkTone){.color = PAL_SUMI_HEAVY, .alpha = (1.0f - u) * 0.72f}, 2, seed);
            }
            continue;
        }
        if (en->def_id != ENEMY_BOSS_RYU_ORB &&
            render_sprite_draw_enemy(r, g, id, primary_shrine, act_index)) {
            draw_boss_signifiers(r, g, tr, en, game_boss(g, id), game_health(g, id), reduce_flash,
                                 seed);
            draw_status_overlays(r, tr, game_status(g, id), game_health(g, id),
                                 char_anim_get(r, id), seed);
            continue;
        }

        const SpritePose pose = char_anim_pose(r, g, id);
        const float body_a = pose.alpha;
        const bool posed = body_a > 0.0f && push_pose(&pose, tr->x, tr->y + tr->radius * 0.9f);
        switch (en->def_id) {
        case ENEMY_ARCHER:
            draw_enemy_archer(r, tr, en, seed, act_index, body_a);
            break;
        case ENEMY_LANTERN_FIRE:
            draw_enemy_lantern(r, tr, en, seed, g->ticks, act_index, false, body_a);
            break;
        case ENEMY_LANTERN_STORM:
            draw_enemy_lantern(r, tr, en, seed, g->ticks, act_index, true, body_a);
            break;
        case ENEMY_UMBRELLA:
            draw_enemy_umbrella(r, tr, en, seed, act_index, body_a);
            break;
        case ENEMY_KAMAITACHI:
            draw_enemy_kamaitachi(r, tr, game_velocity(g, id), en, seed, act_index, body_a);
            break;
        case ENEMY_STONE_ONI:
            draw_enemy_stone_oni(r, tr, en, seed, act_index, body_a);
            break;
        case ENEMY_INK_LEECH:
            draw_enemy_ink_leech(r, tr, en, seed, act_index, body_a);
            break;
        case ENEMY_BOSS_TENGU:
            draw_boss_tengu(r, tr, game_boss(g, id), primary_shrine, seed, act_index, body_a);
            break;
        case ENEMY_BOSS_NUE:
            draw_boss_nue(r, tr, en, game_boss(g, id), seed, act_index, body_a);
            break;
        case ENEMY_BOSS_RYU:
            draw_boss_ryu(r, g, id, tr, game_boss(g, id), primary_shrine, seed, act_index, body_a);
            break;
        case ENEMY_OFUDA_FOX:
            draw_enemy_ofuda_fox(r, tr, en, seed, g->ticks, act_index, body_a);
            break;
        case ENEMY_BOSS_RYU_ORB:
            /* Drawn in a second pass after enemies so orbs always sit crisply atop Ryu's body */
            break;
        case ENEMY_SHADOW_DASHER:
            draw_enemy_shadow_dasher(r, tr, game_velocity(g, id), en, seed, act_index, body_a);
            break;
        case ENEMY_IRON_DIVER:
            draw_enemy_iron_diver(r, tr, en, seed, act_index, body_a);
            break;
        default:
            break;
        }
        if (posed) {
            rlPopMatrix();
        }
        if (en->def_id == ENEMY_BOSS_RYU_ORB) {
            continue;
        }

        render_draw_charged_volley_cue(r, tr, en, seed, 1.0f);
        draw_boss_signifiers(r, g, tr, en, game_boss(g, id), game_health(g, id), reduce_flash,
                             seed);
        draw_status_overlays(r, tr, game_status(g, id), game_health(g, id), char_anim_get(r, id),
                             seed);
    }

    render_sprite_draw_ryu_death(r, act_index);
    draw_ghosts(r, act_index);

    /* Pass 6b: Independent Dragon Orbs rendered over Ryu body */
    for (uint32_t i = 0; i < hw; ++i) {
        if (!g->ecs.alive[i]) {
            continue;
        }
        const EntityId id = {.index = i, .gen = g->ecs.gen[i]};
        const TransformComp *tr = game_transform(g, id);
        const EnemyComp *en = game_enemy(g, id);
        if (tr == NULL || en == NULL || en->def_id != ENEMY_BOSS_RYU_ORB || tr->dissolving) {
            continue;
        }
        const uint32_t seed = render_entity_seed(id, 3u, boil);
        if (!render_sprite_draw_enemy(r, g, id, primary_shrine, act_index)) {
            draw_boss_ryu_orb(r, tr, game_boss(g, id), seed, g->ticks, act_index, 1.0f);
        }
        render_draw_ryu_orb_target(r, g, tr, game_boss(g, id), reduce_flash, seed);
        draw_status_overlays(r, tr, game_status(g, id), game_health(g, id), char_anim_get(r, id),
                             seed);
    }

    /* Paper stains multiply under the ink lines; hot cores go on after so they stay bright. */
    render_sprite_draw_tints(r, g, reduce_flash);
    render_sprite_draw_cores(r, g, reduce_flash);

    /* 宵闇 must be able to hide shots, so there they stay under the veil. Everywhere else they are
     * drawn last, above every effect (render_vfx_draw_world). */
    if (g->run.omen == OMEN_DARKNESS) {
        render_draw_hostile_shots(r, g, act_index);
    }
}
