#include "player/enso.h"

#include "combat/damage.h"
#include "core.h"
#include "enemies/boss_break.h"
#include "enemies/enemy_defs.h"
#include "enemies/projectiles.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define ENSO_EDGE_GRACE_PX 12.0f
#define ENSO_REF_RADIUS_PX 90.0f
#define ENSO_BASE_DMG 22.0f
#define ENSO_BOSS_DMG_CAP 36.0f
#define ENSO_COUNT_CAP 7
#define ENSO_SHOT_SPEED 480.0f

static const float k_pi = 3.14159265f;
static const int32_t k_fire_grid = 5;
static const int32_t k_min_seg_gap = (int32_t)(ENSO_MIN_ARC_PX / ENSO_SPACING_PX);

typedef struct {
    GameVec2 pts[GAME_ENSO_PATH_CAP + 1];
    int32_t n;
    float area;
    float spin; /* +1 clockwise on screen, -1 counter-clockwise */
    float cx, cy;
    float min_x, max_x, min_y, max_y;
} EnsoLoop;

/* Running totals from each path point to the tip. */
typedef struct {
    float arc[GAME_ENSO_PATH_CAP];
    float cross[GAME_ENSO_PATH_CAP];
} PathSums;

/* A point on path segment `seg` where the tip could close the loop. */
typedef struct {
    int32_t seg;
    GameVec2 at;
    float gap2;
    float arc;
} Closure;

typedef struct {
    EntityId id;
    float x, y;
    bool is_shot;
} EnsoCaught;

typedef struct {
    EnsoCaught items[ECS_MAX_ENTITIES];
    int32_t n;
} EnsoCatch;

float enso_strength(float area_px2)
{
    const float ratio = ENSO_REF_RADIUS_PX / sqrtf(fmaxf(area_px2, 1.0f) / k_pi);
    return ink_clampf(ratio * sqrtf(ratio), 0.15f, 1.50f);
}

/* The crowd bonus shrinks with the strength too, or one lap around half the screen would earn it.
 */
static float crowd_mul(float strength, int32_t captured, float per_target)
{
    const int32_t n = captured < 1 ? 1 : (captured > ENSO_COUNT_CAP ? ENSO_COUNT_CAP : captured);
    return 1.0f + per_target * (float)(n - 1) * fminf(1.0f, strength);
}

float enso_damage(float strength, int32_t captured, bool boss_like)
{
    const float dmg = ENSO_BASE_DMG * strength * crowd_mul(strength, captured, 0.25f);
    return boss_like ? fminf(dmg, ENSO_BOSS_DMG_CAP) : dmg;
}

float enso_shot_power(float strength, int32_t captured)
{
    return ink_clampf(strength * crowd_mul(strength, captured, 0.10f), 0.25f, 1.60f);
}

float enso_hitstop(int32_t captured)
{
    if (captured < ENSO_SHOWCASE_COUNT) {
        return 0.0f;
    }
    return fminf(0.10f, 0.04f + 0.015f * (float)(captured - ENSO_SHOWCASE_COUNT));
}

void enso_reset(GameState *g)
{
    if (g != NULL) {
        memset(&g->enso, 0, sizeof g->enso);
    }
}

static GameVec2 path_at(const EnsoState *e, int32_t i)
{
    return e->pts[(e->head + i) % GAME_ENSO_PATH_CAP];
}

static void path_push(EnsoState *e, GameVec2 p)
{
    if (e->count == GAME_ENSO_PATH_CAP) {
        e->head = (e->head + 1) % GAME_ENSO_PATH_CAP;
        --e->count;
    }
    e->pts[(e->head + e->count) % GAME_ENSO_PATH_CAP] = p;
    ++e->count;
}

static void path_set_tip(EnsoState *e, GameVec2 p)
{
    e->pts[(e->head + e->count - 1) % GAME_ENSO_PATH_CAP] = p;
}

static void path_clear(EnsoState *e)
{
    e->head = 0;
    e->count = 0;
}

/* A loop needs a wet brush to begin, but may run dry on the way: fizzling at the last few pixels
 * because the gauge crossed the dry line reads as a dropped input. */
static void path_begin(GameState *g, GameVec2 p)
{
    EnsoState *e = &g->enso;
    path_clear(e);
    if (g->player.dry && g->internal.mods.dry_force_override <= 0.0f) {
        return;
    }
    path_push(e, p);
    path_push(e, p);
}

static float dist2(GameVec2 a, GameVec2 b)
{
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    return dx * dx + dy * dy;
}

static GameVec2 closest_on_segment(GameVec2 a, GameVec2 b, GameVec2 p)
{
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float len2 = dx * dx + dy * dy;
    const float t =
        len2 > 1e-6f ? ink_clampf(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.0f, 1.0f) : 0.0f;
    return (GameVec2){a.x + dx * t, a.y + dy * t};
}

static float cross_at(GameVec2 origin, GameVec2 a, GameVec2 b)
{
    return (a.x - origin.x) * (b.y - origin.y) - (b.x - origin.x) * (a.y - origin.y);
}

/* Length and signed area of the path from each point to the tip, so testing where the loop could
 * close costs the same at every older point. */
static void measure_path(const EnsoState *e, PathSums *sums)
{
    const int32_t last = e->count - 1;
    const GameVec2 tip = path_at(e, last);
    GameVec2 next = tip;
    sums->arc[last] = 0.0f;
    sums->cross[last] = 0.0f;
    for (int32_t i = last - 1; i >= 0; --i) {
        const GameVec2 p = path_at(e, i);
        sums->arc[i] = sums->arc[i + 1] + sqrtf(dist2(p, next));
        sums->cross[i] = sums->cross[i + 1] + cross_at(tip, p, next);
        next = p;
    }
}

/* The loop is only the part of the path between the closing point and the tip, so a tail drawn
 * before it never counts toward area or roundness. */
static bool closure_on(const EnsoState *e, const PathSums *sums, int32_t seg, Closure *out)
{
    const GameVec2 tip = path_at(e, e->count - 1);
    const GameVec2 next = path_at(e, seg + 1);
    out->seg = seg;
    out->at = closest_on_segment(path_at(e, seg), next, tip);
    out->gap2 = dist2(out->at, tip);
    out->arc = sums->arc[seg + 1] + sqrtf(dist2(out->at, next));
    if (out->arc < ENSO_MIN_ARC_PX) {
        return false;
    }
    const float area = 0.5f * fabsf(sums->cross[seg + 1] + cross_at(tip, out->at, next));
    const float perimeter = out->arc + sqrtf(out->gap2);
    return area >= ENSO_MIN_AREA_PX2 && area <= ENSO_MAX_AREA_PX2 &&
           4.0f * k_pi * area >= ENSO_MIN_ROUNDNESS * perimeter * perimeter;
}

static void build_loop(const EnsoState *e, const Closure *closure, EnsoLoop *loop)
{
    const GameVec2 at = closure->at;
    loop->n = 0;
    loop->pts[loop->n++] = at;
    loop->min_x = loop->max_x = at.x;
    loop->min_y = loop->max_y = at.y;
    float twice_area = 0.0f;
    float mx = 0.0f;
    float my = 0.0f;
    GameVec2 prev = at;
    for (int32_t i = closure->seg + 1; i < e->count; ++i) {
        const GameVec2 p = path_at(e, i);
        /* Relative to the closing point: screen coordinates lose precision in the products. */
        const float cross = cross_at(at, prev, p);
        twice_area += cross;
        mx += (prev.x + p.x - 2.0f * at.x) * cross;
        my += (prev.y + p.y - 2.0f * at.y) * cross;
        loop->min_x = fminf(loop->min_x, p.x);
        loop->max_x = fmaxf(loop->max_x, p.x);
        loop->min_y = fminf(loop->min_y, p.y);
        loop->max_y = fmaxf(loop->max_y, p.y);
        loop->pts[loop->n++] = p;
        prev = p;
    }
    loop->area = 0.5f * fabsf(twice_area);
    loop->spin = twice_area >= 0.0f ? 1.0f : -1.0f;
    const float inv = fabsf(twice_area) > 1.0f ? 1.0f / (3.0f * twice_area) : 0.0f;
    loop->cx = at.x + mx * inv;
    loop->cy = at.y + my * inv;
}

/* Winding number, so a concave loop, either drawing direction and a doubled-over part all work. */
static bool loop_contains(const EnsoLoop *loop, float x, float y, float grace)
{
    if (x < loop->min_x - grace || x > loop->max_x + grace || y < loop->min_y - grace ||
        y > loop->max_y + grace) {
        return false;
    }
    const GameVec2 p = {x, y};
    int32_t winding = 0;
    GameVec2 a = loop->pts[loop->n - 1];
    for (int32_t i = 0; i < loop->n; ++i) {
        const GameVec2 b = loop->pts[i];
        if (a.y <= y ? b.y > y : b.y <= y) {
            const float side = cross_at(a, b, p);
            winding += b.y > a.y ? (side > 0.0f ? 1 : 0) : (side < 0.0f ? -1 : 0);
        }
        a = b;
    }
    if (winding != 0 || grace <= 0.0f) {
        return winding != 0;
    }
    a = loop->pts[loop->n - 1];
    for (int32_t i = 0; i < loop->n; ++i) {
        const GameVec2 b = loop->pts[i];
        const bool near_x = x >= fminf(a.x, b.x) - grace && x <= fmaxf(a.x, b.x) + grace;
        const bool near_y = y >= fminf(a.y, b.y) - grace && y <= fmaxf(a.y, b.y) + grace;
        if (near_x && near_y && dist2(p, closest_on_segment(a, b, p)) <= grace * grace) {
            return true;
        }
        a = b;
    }
    return false;
}

static void collect_catch(const GameState *g, const EnsoLoop *loop, EnsoCatch *out)
{
    out->n = 0;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        if (tr == NULL || tr->dissolving) {
            continue;
        }
        const ProjComp *proj = game_proj(g, id);
        bool inside = false;
        if (proj != NULL) {
            inside = !proj->deflected && loop_contains(loop, tr->x, tr->y, ENSO_EDGE_GRACE_PX);
        } else if (game_enemy_is_targetable(g, id)) {
            const HealthComp *hp = game_health(g, id);
            const float lift = iron_diver_visual_lift_px(game_enemy(g, id));
            inside =
                hp != NULL && hp->invuln_t <= 0.0f &&
                (loop_contains(loop, tr->x, tr->y, ENSO_EDGE_GRACE_PX) ||
                 (lift > 0.0f && loop_contains(loop, tr->x, tr->y - lift, ENSO_EDGE_GRACE_PX)));
        }
        if (inside && out->n < ECS_MAX_ENTITIES) {
            out->items[out->n++] =
                (EnsoCaught){.id = id, .x = tr->x, .y = tr->y, .is_shot = proj != NULL};
        }
    }
    /* Lapping the shrine catches every lone threat without aiming at any, and falloff by size still
     * left it the best defence. Such a loop only answers a real crowd. */
    if (out->n < ENSO_SHRINE_MIN_CATCH && g->shrine_count > 0 &&
        loop_contains(loop, g->shrines[0].x, g->shrines[0].y, 0.0f)) {
        out->n = 0;
    }
}

/* Finds where the tip could close the loop within `reach`, preferring the largest catch. Only the
 * nearest point of each approach is tried; its neighbours catch the same foes. A true
 * self-crossing needs no test of its own: checks are at most two spacings apart, so the crossing
 * lies within one spacing of a checked tip, and that is shorter than ENSO_CLOSE_PX. */
static bool find_seal(const GameState *g, float reach, EnsoLoop *best_loop, EnsoCatch *best)
{
    const EnsoState *e = &g->enso;
    const int32_t end = e->count - 1 - k_min_seg_gap;
    best->n = 0;
    if (e->cd > ENSO_CD_BUFFER_S || end <= 0) {
        return false;
    }
    PathSums sums;
    measure_path(e, &sums);
    Closure nearest = {.seg = -1};
    EnsoLoop loop;
    EnsoCatch caught;
    for (int32_t seg = 0; seg <= end; ++seg) {
        Closure c;
        const bool usable = seg < end && closure_on(e, &sums, seg, &c) && c.gap2 <= reach * reach;
        if (usable) {
            if (nearest.seg < 0 || c.gap2 < nearest.gap2) {
                nearest = c;
            }
            continue;
        }
        if (nearest.seg < 0) {
            continue;
        }
        build_loop(e, &nearest, &loop);
        nearest.seg = -1;
        collect_catch(g, &loop, &caught);
        if (caught.n > best->n) {
            *best_loop = loop;
            best->n = caught.n;
            memcpy(best->items, caught.items, (size_t)caught.n * sizeof caught.items[0]);
        }
    }
    return best->n > 0;
}

static void paint_ring(GameState *g, const EnsoLoop *loop, float strength)
{
    static const float k_ring_dye[BRUSH_STYLE_COUNT][FLUID_MAX_CHANNELS] = {
        [BRUSH_STYLE_HEAVY] = {0.62f, 0.0f, 0.0f, 0.0f},
        [BRUSH_STYLE_EMBER] = {0.38f, 0.42f, 0.0f, 0.0f},
        [BRUSH_STYLE_QUILL] = {0.42f, 0.0f, 0.44f, 0.0f},
    };
    const BrushStyleId style = (unsigned)g->config.brush_style < (unsigned)BRUSH_STYLE_COUNT
                                   ? g->config.brush_style
                                   : BRUSH_STYLE_HEAVY;
    const int32_t stride = loop->n > 48 ? 2 : 1;
    const float rad = stride > 1 ? 4.0f : 3.2f;
    const float outward = style == BRUSH_STYLE_HEAVY ? 26.0f * strength : 0.0f;
    for (int32_t i = 0; i < loop->n; i += stride) {
        const GameVec2 a = loop->pts[i];
        const GameVec2 b = loop->pts[(i + stride) % loop->n];
        const float tx = b.x - a.x;
        const float ty = b.y - a.y;
        const float len = hypotf(tx, ty);
        if (len < 1e-3f) {
            continue;
        }
        const float nx = ty / len * loop->spin;
        const float ny = -tx / len * loop->spin;
        fluid_splat(&g->fluid, 0.5f * (a.x + b.x), 0.5f * (a.y + b.y), rad,
                    tx / len * 12.0f + nx * outward, ty / len * 12.0f + ny * outward,
                    k_ring_dye[style]);
    }

    const float r_cells = GAME_PX_TO_CELLS(sqrtf(loop->area / k_pi));
    if (style == BRUSH_STYLE_HEAVY) {
        fluid_add_radial_impulse(&g->fluid, loop->cx, loop->cy, ink_clampf(r_cells, 5.0f, 16.0f),
                                 34.0f * strength);
        return;
    }
    fluid_swirl(&g->fluid, loop->cx, loop->cy, ink_clampf(0.8f * r_cells, 4.0f, 14.0f),
                20.0f * strength * loop->spin, NULL);
    if (style == BRUSH_STYLE_EMBER) {
        const float fire_dye[FLUID_MAX_CHANNELS] = {0.26f, 0.80f * strength, 0.0f, 0.0f};
        /* About 30 px apart in a small loop; wider ones burn in patches, as their strength says. */
        const float w = loop->max_x - loop->min_x;
        const float h = loop->max_y - loop->min_y;
        for (int32_t i = 0; i < k_fire_grid * k_fire_grid; ++i) {
            const float x =
                loop->min_x + w * ((float)(i % k_fire_grid) + 0.5f) / (float)k_fire_grid;
            const float y = loop->min_y +
                            h * (floorf((float)i / (float)k_fire_grid) + 0.5f) / (float)k_fire_grid;
            if (loop_contains(loop, x, y, 0.0f)) {
                fluid_splat(&g->fluid, x, y, 3.2f, 0.0f, 0.0f, fire_dye);
            }
        }
    }
}

static void return_shot(GameState *g, EntityId id, float power)
{
    VelocityComp *vel = game_velocity_mut(g, id);
    ProjComp *proj = game_proj_mut(g, id);
    if (vel == NULL || proj == NULL || proj->deflected) {
        return;
    }
    const float sp = hypotf(vel->vx, vel->vy);
    vel->vx = sp > 1e-6f ? -vel->vx / sp * ENSO_SHOT_SPEED : 0.0f;
    vel->vy = sp > 1e-6f ? -vel->vy / sp * ENSO_SHOT_SPEED : -ENSO_SHOT_SPEED;
    projectiles_mark_deflected(g, id, DEFLECT_BY_ENSO);
    proj->seal_power = power;
}

static void seal_enemy(GameState *g, const EnsoLoop *loop, const EnsoCaught *c, int32_t captured,
                       float strength)
{
    const EnemyComp *en = game_enemy(g, c->id);
    if (en == NULL || !game_enemy_is_targetable(g, c->id)) {
        return;
    }
    const bool boss_like = game_is_boss_enemy(en->def_id) || game_is_boss_part(en->def_id);
    float ox = c->x - loop->cx;
    float oy = c->y - loop->cy;
    const float od = hypotf(ox, oy);
    ox = od > 1e-3f ? ox / od : 0.0f;
    oy = od > 1e-3f ? oy / od : -1.0f;

    (void)combat_apply_damage_f(g, c->id, enso_damage(strength, captured, boss_like), DMG_PHYSICAL,
                                ox * 200.0f, oy * 200.0f);
    StatusComp *st = game_status_mut(g, c->id);
    VelocityComp *vel = game_velocity_mut(g, c->id);
    if (st == NULL || vel == NULL || !game_enemy_is_targetable(g, c->id)) {
        return;
    }
    /* Marked after the hit: marking first would silently double every seal. */
    if ((en->elite_flags & ELITE_INK_REPEL) == 0u) {
        st->ink_mark_t =
            fmaxf(st->ink_mark_t, g->internal.mods.ink_mark_duration * fminf(1.0f, strength));
    }
    if (boss_like) {
        boss_break_add_stagger(g, c->id, 14.0f * strength);
        return;
    }
    const MassTier tier = game_effective_mass_tier(g, vel->mass_tier);
    if (tier == MASS_HEAVY || tier == MASS_BOSS) {
        return;
    }
    st->stun_t = fmaxf(st->stun_t, 1.1f * strength);
    if (tier == MASS_TURRET) {
        return;
    }
    /* Stunned walkers skip their own steering, so leftover speed would carry them into the shrine.
     */
    vel->vx = 0.0f;
    vel->vy = 0.0f;
    if (g->config.brush_style == BRUSH_STYLE_HEAVY) {
        const float push = 460.0f * strength * (tier == MASS_MEDIUM ? 0.6f : 1.0f);
        vel->vx = ox * push;
        vel->vy = oy * push;
        st->knockback_t = fmaxf(st->knockback_t, 0.90f);
    }
}

static void arc_lightning(GameState *g, const EnsoCatch *caught, float strength)
{
    static const float k_node_dye[FLUID_MAX_CHANNELS] = {0.30f, 0.0f, 0.55f, 0.0f};
    int32_t nodes[ECS_MAX_ENTITIES];
    int32_t n = 0;
    for (int32_t i = 0; i < caught->n; ++i) {
        if (!caught->items[i].is_shot) {
            nodes[n++] = i;
            fluid_splat(&g->fluid, caught->items[i].x, caught->items[i].y, 2.6f, 0.0f, 0.0f,
                        k_node_dye);
        }
    }
    for (int32_t k = 0; n >= 2 && k < n; ++k) {
        const EnsoCaught *from = &caught->items[nodes[k]];
        const EnsoCaught *to = &caught->items[nodes[(k + 1) % n]];
        if (g->run.storm_zaps < META_MAX_COUNTERS) {
            ++g->run.storm_zaps;
        }
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_STORM_ZAP,
                                     .x = from->x,
                                     .y = from->y,
                                     .x2 = to->x,
                                     .y2 = to->y,
                                 });
        (void)combat_apply_damage_f(g, to->id, 10.0f * strength, DMG_STORM, 0.0f, 0.0f);
    }
}

static void seal(GameState *g, const EnsoLoop *loop, const EnsoCatch *caught)
{
    EnsoState *e = &g->enso;
    const float strength = enso_strength(loop->area);
    e->cd += ENSO_CD_S;
    ++g->run.stats.enso_count;
    g->run.stats.enso_captures += caught->n;
    if (caught->n > g->run.stats.enso_best_capture) {
        g->run.stats.enso_best_capture = caught->n;
    }
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_ENSO,
                                 .x = loop->cx,
                                 .y = loop->cy,
                                 .x2 = sqrtf(loop->area / k_pi),
                                 .value = caught->n,
                             });

    const int32_t first_ev = g->event_count;
    paint_ring(g, loop, strength);
    for (int32_t i = 0; i < caught->n; ++i) {
        if (caught->items[i].is_shot) {
            return_shot(g, caught->items[i].id, enso_shot_power(strength, caught->n));
        } else {
            seal_enemy(g, loop, &caught->items[i], caught->n, strength);
        }
    }
    if (g->config.brush_style == BRUSH_STYLE_QUILL) {
        arc_lightning(g, caught, strength);
    }
    for (int32_t i = first_ev; i < g->event_count && i < GAME_MAX_EVENTS; ++i) {
        if (g->events[i].type == EV_KILL) {
            g->events[i].flags |= EVF_ENSO;
        }
    }
    g->hitstop_t = fmaxf(g->hitstop_t, enso_hitstop(caught->n));
}

static bool try_seal(GameState *g, float reach)
{
    EnsoLoop loop;
    EnsoCatch caught;
    if (!find_seal(g, reach, &loop, &caught)) {
        return false;
    }
    seal(g, &loop, &caught);
    return true;
}

/* Points are laid at an exact chord length, not every N pixels of travel, so hand jitter smaller
 * than the spacing neither lengthens the path nor roughens the loop. */
static void extend_path(GameState *g, GameVec2 to)
{
    EnsoState *e = &g->enso;
    /* The longest accepted move is a screen diagonal with slack, about 300 steps. */
    for (int32_t guard = 0; guard < 512; ++guard) {
        if (e->count < 2) {
            path_begin(g, to);
            return;
        }
        const GameVec2 tip = path_at(e, e->count - 1);
        const GameVec2 last = path_at(e, e->count - 2);
        const float dx = to.x - tip.x;
        const float dy = to.y - tip.y;
        const float len = hypotf(dx, dy);
        GameVec2 next = to;
        bool commit = false;
        if (dist2(last, to) >= ENSO_SPACING_PX * ENSO_SPACING_PX && len > 1e-4f) {
            const float ux = dx / len;
            const float uy = dy / len;
            const float ox = tip.x - last.x;
            const float oy = tip.y - last.y;
            const float b = ox * ux + oy * uy;
            const float c = ox * ox + oy * oy - ENSO_SPACING_PX * ENSO_SPACING_PX;
            const float t = ink_clampf(-b + sqrtf(fmaxf(0.0f, b * b - c)), 0.0f, len);
            next = (GameVec2){tip.x + ux * t, tip.y + uy * t};
            commit = true;
        }
        path_set_tip(e, next);
        if (commit) {
            path_push(e, next);
        }
        if (try_seal(g, ENSO_CLOSE_PX)) {
            path_begin(g, next);
        }
        if (!commit) {
            return;
        }
    }
}

static void update_guide(GameState *g)
{
    EnsoState *e = &g->enso;
    const int32_t end = e->count - 1 - k_min_seg_gap;
    if (e->cd > ENSO_CD_BUFFER_S || end <= 0) {
        return;
    }
    PathSums sums;
    measure_path(e, &sums);
    Closure best = {.seg = -1};
    for (int32_t seg = 0; seg < end; ++seg) {
        Closure c;
        if (!closure_on(e, &sums, seg, &c) || (best.seg >= 0 && c.gap2 >= best.gap2)) {
            continue;
        }
        const float reach = fmaxf(ENSO_GUIDE_MIN_PX, ENSO_GUIDE_ARC_SHARE * c.arc);
        if (c.gap2 <= reach * reach) {
            best = c;
        }
    }
    if (best.seg < 0) {
        return;
    }
    EnsoLoop loop;
    EnsoCatch caught;
    build_loop(e, &best, &loop);
    collect_catch(g, &loop, &caught);
    e->closable = true;
    e->close_x = best.at.x;
    e->close_y = best.at.y;
    e->preview_count = caught.n;
}

void enso_step(GameState *g, float px, float py, float x, float y, bool painting)
{
    if (g == NULL) {
        return;
    }
    EnsoState *e = &g->enso;
    e->cd_total = ENSO_CD_S;
    if (e->cd > 0.0f) {
        e->cd -= INK_FIXED_DT;
        if (e->cd <= 1e-4f) {
            e->cd = 0.0f;
        }
    }
    e->closable = false;
    e->close_x = 0.0f;
    e->close_y = 0.0f;
    e->preview_count = 0;

    if (!painting) {
        (void)try_seal(g, ENSO_LIFT_PX);
        path_clear(e);
        return;
    }
    if (!isfinite(px) || !isfinite(py) || !isfinite(x) || !isfinite(y)) {
        path_clear(e);
        return;
    }
    const GameVec2 from = {px, py};
    if (e->count < 2 || dist2(path_at(e, e->count - 1), from) > ENSO_CLOSE_PX * ENSO_CLOSE_PX) {
        path_begin(g, from);
    } else {
        extend_path(g, from);
    }
    extend_path(g, (GameVec2){x, y});
    update_guide(g);
}
