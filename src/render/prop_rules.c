#include "prop_rules.h"

#include "core.h"

#include <math.h>
#include <stddef.h>

static float unit(float v) { return isfinite(v) ? ink_clampf(v, 0.0f, 1.0f) : 0.0f; }

static float ease(float v)
{
    const float u = unit(v);
    return u * u * (3.0f - 2.0f * u);
}

float prop_ring_heat(float dist_px)
{
    if (!isfinite(dist_px)) {
        return 0.0f;
    }
    return ease(1.0f - (dist_px - GAME_JUST_RING_PX) / PROP_RING_APPROACH_PX);
}

/* 傾き・注ぎ始め・注ぐ長さは鹿威しの挙動（stage_gimmicks.c）と同じ秒割り */
#define SHISHI_REST_RAD (-0.44f)
#define SHISHI_DOWN_RAD 0.50f
#define SHISHI_FALL_S 0.20f
#define SHISHI_POUR_END_S 1.30f
#define SHISHI_COOLDOWN_S 5.0f

PropShishi prop_shishi_pose(const GimmickComp *gim, float time_s)
{
    PropShishi out = {.tilt = SHISHI_REST_RAD};
    if (gim == NULL) {
        return out;
    }
    if (gim->timer > 0.0f) {
        const float e = GIMMICK_SHISHI_TIP_S - gim->timer;
        if (e < SHISHI_FALL_S) {
            const float u = unit(e / SHISHI_FALL_S);
            out.tilt += (SHISHI_DOWN_RAD - SHISHI_REST_RAD) * u * u;
        } else if (e < SHISHI_POUR_END_S) {
            const float b = e - SHISHI_FALL_S;
            out.tilt = SHISHI_DOWN_RAD - 0.16f * expf(-7.0f * b) * fabsf(sinf(b * 20.0f));
            out.pour = ease(b / 0.10f) * unit(gim->param_a * 1.6f + 0.15f);
        } else {
            const float u =
                unit((e - SHISHI_POUR_END_S) / (GIMMICK_SHISHI_TIP_S - SHISHI_POUR_END_S));
            out.tilt = SHISHI_DOWN_RAD + (SHISHI_REST_RAD - SHISHI_DOWN_RAD) * u * u;
        }
        return out;
    }
    if (gim->param_b > 0.0f) {
        /* 尻が石を打って跳ね返る。石より下へは沈まないので片側にだけ弾む */
        const float age = SHISHI_COOLDOWN_S - gim->param_b;
        out.tilt += 0.24f * expf(-5.5f * age) * fabsf(sinf(age * 15.0f));
        out.idle = unit(gim->param_b / 0.6f);
        return out;
    }
    const float fill = unit(gim->param_a);
    out.tilt += 0.07f * fill + 0.030f * ease((fill - 0.72f) / 0.28f) * sinf(time_s * 41.0f);
    return out;
}

static GameVec2 path_point(const EnsoState *e, int32_t i)
{
    const int32_t k = (e->head + i) % GAME_ENSO_PATH_CAP;
    return e->pts[k < 0 ? k + GAME_ENSO_PATH_CAP : k];
}

static GameVec2 heading(GameVec2 a, GameVec2 b, GameVec2 fallback)
{
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float d = hypotf(dx, dy);
    return d > 1e-3f ? (GameVec2){dx / d, dy / d} : fallback;
}

static bool guide_ready(const EnsoState *e)
{
    return e != NULL && e->closable && e->count >= 4 && e->count <= GAME_ENSO_PATH_CAP &&
           isfinite(e->close_x) && isfinite(e->close_y);
}

int32_t prop_enso_ghost(const EnsoState *e, GameVec2 *out, int32_t cap)
{
    if (!guide_ready(e) || out == NULL || cap < 2) {
        return 0;
    }
    const GameVec2 tip = path_point(e, e->count - 1);
    const GameVec2 end = {e->close_x, e->close_y};
    const float gap = hypotf(end.x - tip.x, end.y - tip.y);
    if (gap < 4.0f) {
        return 0;
    }
    int32_t near_i = 0;
    float near_d = 1e18f;
    for (int32_t i = 0; i + 2 < e->count; ++i) {
        const GameVec2 p = path_point(e, i);
        const float d = (p.x - end.x) * (p.x - end.x) + (p.y - end.y) * (p.y - end.y);
        if (d < near_d) {
            near_d = d;
            near_i = i;
        }
    }
    const GameVec2 chord = heading(tip, end, (GameVec2){1.0f, 0.0f});
    const GameVec2 leave = heading(path_point(e, e->count - 4), tip, chord);
    const GameVec2 join = heading(path_point(e, near_i), path_point(e, near_i + 1), chord);
    for (int32_t i = 0; i < cap; ++i) {
        const float t = (float)i / (float)(cap - 1);
        const float t2 = t * t;
        const float t3 = t2 * t;
        const float h0 = 2.0f * t3 - 3.0f * t2 + 1.0f;
        const float h1 = (t3 - 2.0f * t2 + t) * gap * 0.8f;
        const float h2 = -2.0f * t3 + 3.0f * t2;
        const float h3 = (t3 - t2) * gap * 0.8f;
        out[i] = (GameVec2){h0 * tip.x + h1 * leave.x + h2 * end.x + h3 * join.x,
                            h0 * tip.y + h1 * leave.y + h2 * end.y + h3 * join.y};
    }
    return cap;
}

GameVec2 prop_enso_badge_pos(const EnsoState *e)
{
    if (!guide_ready(e)) {
        return (GameVec2){0.0f, 0.0f};
    }
    GameVec2 mid = {0.0f, 0.0f};
    for (int32_t i = 0; i < e->count; ++i) {
        const GameVec2 p = path_point(e, i);
        mid.x += p.x / (float)e->count;
        mid.y += p.y / (float)e->count;
    }
    const GameVec2 end = {e->close_x, e->close_y};
    const GameVec2 out = heading(mid, end, (GameVec2){0.0f, -1.0f});
    return (GameVec2){ink_clampf(end.x + out.x * 30.0f, 24.0f, (float)INK_SCREEN_W - 24.0f),
                      ink_clampf(end.y + out.y * 30.0f, 84.0f, (float)INK_SCREEN_H - 24.0f)};
}

int32_t prop_lit_pillars(const GameState *g, GimmickElemKind elem, GameVec2 *out, int32_t cap)
{
    if (g == NULL || out == NULL) {
        return 0;
    }
    int32_t n = 0;
    for (uint32_t i = 0; i < g->ecs.high_water && n < cap; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const GimmickComp *gim = game_gimmick(g, id);
        const TransformComp *tr = game_transform(g, id);
        if (gim != NULL && tr != NULL && gim->kind == (int32_t)GIMMICK_SPIRIT_PILLAR &&
            gim->elem_kind == (int32_t)elem && gim->timer > 0.0f) {
            out[n++] = (GameVec2){tr->x, tr->y};
        }
    }
    return n;
}

static bool light_of_entity(const GameState *g, EntityId id, PropLight *out)
{
    const TransformComp *tr = game_transform(g, id);
    if (tr == NULL || tr->dissolving || !isfinite(tr->x) || !isfinite(tr->y)) {
        return false;
    }
    PropLight l = {.x = tr->x, .y = tr->y};
    const ProjComp *pr = game_proj(g, id);
    const EnemyComp *en = game_enemy(g, id);
    const GimmickComp *gim = game_gimmick(g, id);
    if (pr != NULL) {
        const bool fire = pr->burning || pr->kind == PROJ_FIREBALL;
        l.radius = pr->deflected ? 62.0f : 54.0f;
        l.strength = pr->deflected ? 0.70f : 0.86f;
        l.warmth = fire || pr->deflected ? 0.8f : 0.2f;
    } else if (en != NULL) {
        l.radius = 34.0f + tr->radius * 1.6f;
        l.strength = 0.42f;
        l.warmth = 0.2f;
        if (en->def_id == ENEMY_LANTERN_FIRE || en->def_id == ENEMY_LANTERN_STORM) {
            l.radius = 128.0f;
            l.strength = 0.88f;
            l.warmth = en->def_id == ENEMY_LANTERN_FIRE ? 1.0f : 0.1f;
        } else if (en->def_id == ENEMY_HITODAMA) {
            l.radius = 58.0f;
            l.strength = 0.62f;
            l.warmth = 0.0f;
        } else if (game_boss(g, id) != NULL) {
            l.radius = 150.0f;
            l.strength = 0.62f;
        }
        /* 予兆は闇の中でも必ず見えるようにする */
        l.strength = fmaxf(l.strength, 0.42f + 0.40f * unit(en->windup));
    } else if (gim != NULL) {
        if (gim->kind == (int32_t)GIMMICK_SPIRIT_PILLAR) {
            l.radius = gim->timer > 0.0f ? 120.0f : 44.0f;
            l.strength = gim->timer > 0.0f ? 0.85f : 0.35f;
            l.warmth = gim->elem_kind == (int32_t)GIMMICK_ELEM_FIRE ? 1.0f : 0.1f;
        } else if (gim->kind == (int32_t)GIMMICK_LIGHTNING_STRIKE) {
            l.radius = tr->radius * 2.2f;
            l.strength = 0.80f;
        } else if (gim->kind == (int32_t)GIMMICK_INK_DRAGON) {
            l.radius = 170.0f;
            l.strength = 0.75f;
            l.warmth = 0.6f;
        } else {
            l.radius = 56.0f;
            l.strength = 0.45f;
            l.warmth = 0.4f;
        }
    } else {
        l.radius = 30.0f; /* 墨玉の金の光 */
        l.strength = 0.45f;
        l.warmth = 0.7f;
    }
    *out = l;
    return true;
}

int32_t prop_veil_lights(const GameState *g, PropLight *out, int32_t cap)
{
    if (g == NULL || out == NULL || cap <= 0) {
        return 0;
    }
    int32_t n = 0;
    for (int32_t s = 0; s < g->shrine_count && s < GAME_MAX_SHRINES && n < cap; ++s) {
        out[n++] = (PropLight){g->shrines[s].x, g->shrines[s].y, 236.0f, 0.97f, 1.0f};
    }
    if (n < cap) {
        out[n++] =
            (PropLight){g->player.cursor_x, g->player.cursor_y, 176.0f, 0.90f, 0.35f};
    }
    for (uint32_t i = 0; i < g->ecs.high_water && n < cap; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && light_of_entity(g, id, &out[n])) {
            ++n;
        }
    }
    return n;
}

enum { GLOW_DIV = 4, GLOW_W = PROP_VEIL_W / GLOW_DIV, GLOW_H = PROP_VEIL_H / GLOW_DIV + 1 };

typedef struct {
    float fire[GLOW_H][GLOW_W];
    float storm[GLOW_H][GLOW_W];
} FluidGlow;

static void blur_glow(float v[GLOW_H][GLOW_W])
{
    float tmp[GLOW_H][GLOW_W];
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < GLOW_H; ++y) {
            for (int x = 0; x < GLOW_W; ++x) {
                const float l = v[y][x > 0 ? x - 1 : x];
                const float r = v[y][x + 1 < GLOW_W ? x + 1 : x];
                tmp[y][x] = 0.25f * l + 0.5f * v[y][x] + 0.25f * r;
            }
        }
        for (int y = 0; y < GLOW_H; ++y) {
            for (int x = 0; x < GLOW_W; ++x) {
                const float u = tmp[y > 0 ? y - 1 : y][x];
                const float d = tmp[y + 1 < GLOW_H ? y + 1 : y][x];
                v[y][x] = 0.25f * u + 0.5f * tmp[y][x] + 0.25f * d;
            }
        }
    }
}

static void collect_glow(const FluidState *fluid, FluidGlow *glow)
{
    const float *fire = fluid_channel_const(fluid, 1);
    const float *storm = fluid_channel_const(fluid, 2);
    for (int y = 0; y < GLOW_H; ++y) {
        for (int x = 0; x < GLOW_W; ++x) {
            float f = 0.0f;
            float s = 0.0f;
            for (int k = 0; k < GLOW_DIV * GLOW_DIV; ++k) {
                const int cy = y * GLOW_DIV + k / GLOW_DIV;
                const int cx = x * GLOW_DIV + k % GLOW_DIV;
                if (cy < FLUID_H) {
                    f += fire != NULL ? unit(fire[cy * FLUID_W + cx]) : 0.0f;
                    s += storm != NULL ? unit(storm[cy * FLUID_W + cx]) : 0.0f;
                }
            }
            glow->fire[y][x] = unit(f / 9.0f);
            glow->storm[y][x] = unit(s / 9.0f);
        }
    }
    blur_glow(glow->fire);
    blur_glow(glow->storm);
}

static float sample_glow(const float v[GLOW_H][GLOW_W], float x, float y)
{
    const float gx = ink_clampf((x + 0.5f) / GLOW_DIV - 0.5f, 0.0f, (float)(GLOW_W - 1));
    const float gy = ink_clampf((y + 0.5f) / GLOW_DIV - 0.5f, 0.0f, (float)(GLOW_H - 1));
    const int x0 = (int)gx;
    const int y0 = (int)gy;
    const int x1 = x0 + 1 < GLOW_W ? x0 + 1 : x0;
    const int y1 = y0 + 1 < GLOW_H ? y0 + 1 : y0;
    const float u = gx - (float)x0;
    const float w = gy - (float)y0;
    const float a = v[y0][x0] + (v[y0][x1] - v[y0][x0]) * u;
    const float b = v[y1][x0] + (v[y1][x1] - v[y1][x0]) * u;
    return a + (b - a) * w;
}

void prop_veil_build(const PropLight *lights, int32_t n, const FluidState *fluid, float fade,
                     uint8_t *dark, uint8_t *warm)
{
    if (dark == NULL || warm == NULL) {
        return;
    }
    static const float k_cell = FLUID_CELL_PX;
    float keep[PROP_VEIL_H][PROP_VEIL_W];
    float heat[PROP_VEIL_H][PROP_VEIL_W];
    FluidGlow glow = {0};
    if (fluid != NULL) {
        collect_glow(fluid, &glow);
    }
    for (int y = 0; y < PROP_VEIL_H; ++y) {
        for (int x = 0; x < PROP_VEIL_W; ++x) {
            const float f = sample_glow(glow.fire, (float)x, (float)y);
            const float s = sample_glow(glow.storm, (float)x, (float)y);
            /* 月は左上。隅まで真っ黒にせず、地形の見当を残す */
            const float moon = 0.16f * (1.0f - ((float)x + (float)y * 1.4f) /
                                                   ((float)PROP_VEIL_W + (float)PROP_VEIL_H * 1.4f));
            keep[y][x] = (1.0f - moon) * (1.0f - 0.92f * unit(f + s));
            heat[y][x] = f;
        }
    }
    for (int32_t i = 0; lights != NULL && i < n; ++i) {
        const PropLight *l = &lights[i];
        if (!(l->radius > 1.0f) || !isfinite(l->x) || !isfinite(l->y)) {
            continue;
        }
        const float cx = l->x / k_cell - 0.5f;
        const float cy = l->y / k_cell - 0.5f;
        const float rad = l->radius / k_cell;
        const int x0 = (int)fmaxf(0.0f, ceilf(cx - rad));
        const int x1 = (int)fminf((float)(PROP_VEIL_W - 1), floorf(cx + rad));
        const int y0 = (int)fmaxf(0.0f, ceilf(cy - rad));
        const int y1 = (int)fminf((float)(PROP_VEIL_H - 1), floorf(cy + rad));
        const float inv = 1.0f / (rad * rad);
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const float dx = (float)x - cx;
                const float dy = (float)y - cy;
                const float q = 1.0f - (dx * dx + dy * dy) * inv;
                if (q <= 0.0f) {
                    continue;
                }
                const float lit = l->strength * (q > 0.5f ? 1.0f - 2.0f * (1.0f - q) * (1.0f - q)
                                                          : 2.0f * q * q);
                keep[y][x] *= 1.0f - lit;
                heat[y][x] += lit * l->warmth;
            }
        }
    }
    const float depth = PROP_VEIL_MAX * unit(fade);
    for (int y = 0; y < PROP_VEIL_H; ++y) {
        for (int x = 0; x < PROP_VEIL_W; ++x) {
            const int i = y * PROP_VEIL_W + x;
            dark[i] = (uint8_t)(depth * unit(keep[y][x]) * 255.0f + 0.5f);
            warm[i] = (uint8_t)(unit(heat[y][x]) * 255.0f + 0.5f);
        }
    }
}

float prop_veil_fade_step(float fade, bool active, float dt)
{
    const float step = isfinite(dt) ? ink_clampf(dt, 0.0f, 0.25f) / 1.2f : 0.0f;
    return ink_clampf(unit(fade) + (active ? step : -step), 0.0f, 1.0f);
}
