#include "roguelike/ougi.h"

#include "combat/damage.h"
#include "core.h"
#include "enemies/projectiles.h"
#include "player/player_skills.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define OUGI_EVENT_GAP_S 0.25f

#define FIREBIRD_MAX_ALIVE 8
#define FIREBIRD_SPEED 430.0f
#define FIREBIRD_RANGE_PX 620.0f

#define SCORCH_FIRE_MIN 0.30f
#define SCORCH_INK_MIN 0.12f
#define SCORCH_INK_REFUND 5.0f

#define RAIJIN_ZAPS 10
#define RAIJIN_DAMAGE 40
#define RAIJIN_GAP_S 1.5f
#define RAIJIN_MAX_BOLT_EVENTS 16

#define STORM_EYE_PULL_S 0.55f
#define STORM_EYE_PULL_PX 280.0f
#define STORM_EYE_PULL_SPEED 760.0f

#define HAIL_STONES 6
#define HAIL_MAX_ALIVE 36
#define HAIL_SPEED 430.0f
#define HAIL_LIFE_S 2.6f
#define HAIL_WALL_ARC_RAD 3.4906585f

#define TYPHOON_WALK_SPEED 300.0f

#define SELFLESS_PACE 0.7f

#define DRAGON_ORBS 12
#define DRAGON_SPEED 950.0f
#define DRAGON_DAMAGE 70
#define DRAGON_BITE_PX 78.0f
#define DRAGON_CLUSTER_PX 150.0f
#define DRAGON_EDGE_PX 90.0f
#define DRAGON_HEADINGS 12
#define DRAGON_SHOVE 460.0f
#define DRAGON_WAVE_PX 46.0f
#define DRAGON_WAVE_K 0.0145f

#define PROJ_MAX_AGE_S 7.5f

static const float k_pi = 3.14159265f;

bool roguelike_grant_ougi(GameState *g, OugiId id)
{
    if (g == NULL || (unsigned)id >= (unsigned)OUGI_COUNT || game_has_ougi(g, id)) {
        return false;
    }
    g->run.ougi_mask |= UINT32_C(1) << (unsigned)id;
    roguelike_recompute_modifiers(g);
    return true;
}

void ougi_apply_modifiers(const GameState *g, RunModifiers *mods)
{
    if (game_has_ougi(g, OUGI_WALKING_TYPHOON)) {
        mods->cyclone_duration_add =
            2.0f * mods->cyclone_duration_add + PLAYER_CYCLONE_BASE_DURATION_S;
    }
}

static void announce(GameState *g, OugiId id, float x, float y, float x2, float y2)
{
    (void)game_push_event(
        g, (GameEvent){.type = EV_OUGI, .x = x, .y = y, .x2 = x2, .y2 = y2, .value = (int32_t)id});
}

/* For arts that fire once per kill, slam or shot: the effect always lands, the cue is spaced. */
static void announce_spaced(GameState *g, OugiId id, float x, float y)
{
    if (g->internal.ougi_cd[id] <= 0.0f) {
        g->internal.ougi_cd[id] = OUGI_EVENT_GAP_S;
        announce(g, id, x, y, 0.0f, 0.0f);
    }
}

static EntityId nearest_foe(const GameState *g, float x, float y, float range)
{
    EntityId best = {ECS_INVALID_INDEX, 0};
    float best_d2 = range * range;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !game_enemy_is_targetable(g, id)) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        const float dx = tr->x - x;
        const float dy = tr->y - y;
        const float d2 = dx * dx + dy * dy;
        if (d2 < best_d2) {
            best_d2 = d2;
            best = id;
        }
    }
    return best;
}

static int32_t count_shots_with_look(const GameState *g, ProjLook look)
{
    int32_t n = 0;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const ProjComp *proj = game_proj(g, ecs_entity_at(&g->ecs, i));
        n += proj != NULL && proj->look == look ? 1 : 0;
    }
    return n;
}

static ProjComp *launch_returned_shot(GameState *g, ProjKind kind, ProjLook look, GameVec2 at,
                                      GameVec2 dir, float speed)
{
    const EntityId id = projectiles_spawn(g, kind, at.x, at.y, dir.x * speed, dir.y * speed);
    ProjComp *proj = game_proj_mut(g, id);
    if (proj != NULL) {
        proj->deflected = true;
        proj->look = look;
    }
    return proj;
}

void ougi_on_cyclone(GameState *g, float x, float y)
{
    if (game_has_ougi(g, OUGI_WALKING_TYPHOON)) {
        announce(g, OUGI_WALKING_TYPHOON, x, y, 0.0f, 0.0f);
    }
}

void ougi_on_kill(GameState *g, EntityId victim, float x, float y, uint32_t dmg_flags)
{
    (void)victim;
    if ((dmg_flags & DMG_FIRE) == 0u || !game_has_ougi(g, OUGI_PHOENIX_DANCE) ||
        count_shots_with_look(g, PROJ_LOOK_FIREBIRD) >= FIREBIRD_MAX_ALIVE) {
        return;
    }
    const EntityId prey = nearest_foe(g, x, y, FIREBIRD_RANGE_PX);
    const TransformComp *ptr = game_transform(g, prey);
    if (ptr == NULL) {
        return;
    }
    const float dx = ptr->x - x;
    const float dy = ptr->y - y;
    const float d = hypotf(dx, dy);
    const GameVec2 dir = d > 1e-4f ? (GameVec2){dx / d, dy / d} : (GameVec2){0.0f, -1.0f};
    ProjComp *bird = launch_returned_shot(g, PROJ_FIREBALL, PROJ_LOOK_FIREBIRD, (GameVec2){x, y},
                                          dir, FIREBIRD_SPEED);
    if (bird == NULL) {
        return;
    }
    /* Born burning: otherwise its own wake would ignite it a tick later and grant the full 不死鳥
     * の矢 pierce, letting one bird clear a wave on its own. */
    bird->burning = true;
    bird->pierce = 1;
    bird->preferred_target = prey;
    announce_spaced(g, OUGI_PHOENIX_DANCE, x, y);
}

static void step_scorched_earth(GameState *g)
{
    static const float k_ash_ink[FLUID_MAX_CHANNELS] = {0.35f, 0.0f, 0.0f, 0.0f};
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const ProjComp *proj = game_proj(g, id);
        const TransformComp *tr = game_transform(g, id);
        if (proj == NULL || tr == NULL || proj->deflected || tr->dissolving) {
            continue;
        }
        float dye[FLUID_MAX_CHANNELS] = {0};
        fluid_sample(&g->fluid, tr->x, tr->y, NULL, NULL, dye);
        if (!(dye[0] > SCORCH_INK_MIN && dye[1] > SCORCH_FIRE_MIN)) {
            continue;
        }
        const float x = tr->x;
        const float y = tr->y;
        ecs_destroy(&g->ecs, id);
        fluid_splat(&g->fluid, x, y, 3.0f, 0.0f, 0.0f, k_ash_ink);
        g->player.ink = ink_clampf(g->player.ink + SCORCH_INK_REFUND, 0.0f, g->player.ink_max);
        g->player.dry = g->player.ink < 20.0f;
        announce_spaced(g, OUGI_SCORCHED_EARTH, x, y);
    }
}

/* Every bolt on screen counts, hops included, so longer chains call Raijin sooner. */
static int32_t count_zaps_this_tick(const GameState *g)
{
    int32_t n = 0;
    for (int32_t i = 0; i < g->event_count; ++i) {
        n += g->events[i].type == EV_STORM_ZAP ? 1 : 0;
    }
    return n;
}

static void step_raijin(GameState *g)
{
    int32_t *zaps = &g->internal.ougi_counter[OUGI_RAIJIN_CALL];
    *zaps += count_zaps_this_tick(g);
    if (*zaps < RAIJIN_ZAPS || g->internal.ougi_cd[OUGI_RAIJIN_CALL] > 0.0f) {
        return;
    }

    EntityId marked[ECS_MAX_ENTITIES];
    int32_t n = 0;
    float cx = 0.0f;
    float cy = 0.0f;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const StatusComp *st = game_status(g, id);
        if (st == NULL || st->ink_mark_t <= 0.0f || !game_enemy_is_targetable(g, id)) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        cx += tr->x;
        cy += tr->y;
        marked[n++] = id;
    }
    if (n == 0) {
        *zaps = RAIJIN_ZAPS;
        return;
    }

    *zaps = 0;
    g->internal.ougi_cd[OUGI_RAIJIN_CALL] = RAIJIN_GAP_S;
    announce(g, OUGI_RAIJIN_CALL, cx / (float)n, cy / (float)n, (float)n, 0.0f);
    static const float k_bolt_dye[FLUID_MAX_CHANNELS] = {0.0f, 0.0f, 1.2f, 0.0f};
    for (int32_t k = 0; k < n; ++k) {
        const TransformComp *tr = game_transform(g, marked[k]);
        if (tr == NULL) {
            continue;
        }
        const float x = tr->x;
        const float y = tr->y;
        if (k < RAIJIN_MAX_BOLT_EVENTS) {
            (void)game_push_event(g, (GameEvent){
                                         .type = EV_STORM_ZAP,
                                         .x = x,
                                         .y = fmaxf(12.0f, y - 260.0f),
                                         .x2 = x,
                                         .y2 = y,
                                     });
        }
        fluid_splat(&g->fluid, x, y, 4.0f, 0.0f, 0.0f, k_bolt_dye);
        (void)combat_apply_damage(g, marked[k], RAIJIN_DAMAGE,
                                  DMG_STORM | DMG_REACTION | DMG_SECONDARY, 0.0f, 0.0f);
    }
}

static float mass_drag_multiplier(const GameState *g, const VelocityComp *vel)
{
    switch (game_effective_mass_tier(g, vel->mass_tier)) {
    case MASS_LIGHT:
        return 1.0f;
    case MASS_MEDIUM:
        return 0.75f;
    case MASS_HEAVY:
        return 0.55f;
    default:
        return 0.0f;
    }
}

static void storm_eye_pull(GameState *g, const ActiveCyclone *ac, float dt)
{
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        VelocityComp *vel = game_velocity_mut(g, id);
        if (vel == NULL || !game_enemy_is_targetable(g, id)) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        const float dx = ac->x - tr->x;
        const float dy = ac->y - tr->y;
        const float d = hypotf(dx, dy);
        if (d > STORM_EYE_PULL_PX) {
            continue;
        }
        /* Easing off near the eye keeps foes from overshooting it and leaving the blast. */
        const float speed = fminf(STORM_EYE_PULL_SPEED, d * 10.0f) * mass_drag_multiplier(g, vel);
        if (speed <= 0.0f) {
            continue;
        }
        const float blend = ink_clampf(18.0f * dt, 0.0f, 1.0f);
        vel->vx += (dx / d * speed - vel->vx) * blend;
        vel->vy += (dy / d * speed - vel->vy) * blend;
    }
}

/* Fire and storm dropped into the eye let the ordinary reaction pass resolve the burst, so Fuse,
 * Seal of Trinity and a Cataclysm on dense ink all apply. Clearing the nearby block cooldowns is
 * what makes it certain. */
static void storm_eye_burst(GameState *g, float x, float y)
{
    const float cx = ink_clampf(x, 48.0f, (float)INK_SCREEN_W - 48.0f);
    const float cy = ink_clampf(y, 48.0f, (float)INK_SCREEN_H - 48.0f);
    static const float k_eye_dye[FLUID_MAX_CHANNELS] = {0.0f, 1.8f, 1.8f, 0.0f};
    fluid_splat(&g->fluid, cx, cy, 6.0f, 0.0f, 0.0f, k_eye_dye);
    const int bx = (int)(cx / (float)GAME_REACTION_BLOCK_PX);
    const int by = (int)(cy / (float)GAME_REACTION_BLOCK_PX);
    for (int gy = by - 1; gy <= by + 1; ++gy) {
        for (int gx = bx - 1; gx <= bx + 1; ++gx) {
            if (gx >= 0 && gx < GAME_THUNDERBURST_BLOCKS_X && gy >= 0 &&
                gy < GAME_THUNDERBURST_BLOCKS_Y) {
                g->internal.thunderburst_block_cd[gy * GAME_THUNDERBURST_BLOCKS_X + gx] = 0.0f;
            }
        }
    }
}

static void step_storm_eye(GameState *g, const ActiveCyclone *ac, float dt)
{
    const float window = fminf(STORM_EYE_PULL_S, 0.6f * ac->max_life);
    if (ac->life > window) {
        return;
    }
    if (ac->life + dt > window) {
        announce(g, OUGI_STORM_EYE, ac->x, ac->y, STORM_EYE_PULL_PX, window);
    }
    storm_eye_pull(g, ac, dt);
    const bool last_tick = ac->life - dt <= 1e-4f;
    if (last_tick) {
        storm_eye_burst(g, ac->x, ac->y);
    }
}

static void step_walking_typhoon(GameState *g, ActiveCyclone *ac, float dt)
{
    const float tx = ink_clampf(g->player.cursor_x, 24.0f, (float)INK_SCREEN_W - 24.0f);
    const float ty = ink_clampf(g->player.cursor_y, 24.0f, (float)INK_SCREEN_H - 24.0f);
    const float dx = tx - ac->x;
    const float dy = ty - ac->y;
    const float d = hypotf(dx, dy);
    const float step = fminf(d, TYPHOON_WALK_SPEED * dt);
    if (d > 1e-4f) {
        ac->x += dx / d * step;
        ac->y += dy / d * step;
    }
    /* An ordinary cyclone coasts through the last 45% of its life; a walking one keeps turning, or
     * the doubled duration would mostly be spent as still water. */
    if (ac->life <= ac->max_life * 0.45f) {
        const float dye[FLUID_MAX_CHANNELS] = {0.14f, 0.0f, ac->storm_sustain, 0.0f};
        fluid_swirl(&g->fluid, ac->x, ac->y, ac->rad_cells, ac->spin < 0.0f ? -18.0f : 18.0f, dye);
    }
}

static void step_cyclone_arts(GameState *g, float dt)
{
    const bool walks = game_has_ougi(g, OUGI_WALKING_TYPHOON);
    const bool collapses = game_has_ougi(g, OUGI_STORM_EYE);
    if (!walks && !collapses) {
        return;
    }
    for (int32_t i = 0; i < GAME_MAX_ACTIVE_CYCLONES; ++i) {
        ActiveCyclone *ac = &g->internal.cyclones[i];
        if (!ac->active) {
            continue;
        }
        if (walks) {
            step_walking_typhoon(g, ac, dt);
        }
        if (collapses) {
            step_storm_eye(g, ac, dt);
        }
    }
}

static void scatter_stones(GameState *g, const GameEvent *slam)
{
    const bool wall = (slam->flags & EVF_SLAM_WALL) != 0u;
    const float facing = atan2f(slam->y2, slam->x2);
    const EntityId slammed = nearest_foe(g, slam->x, slam->y, 40.0f);
    const EnemyComp *slammed_en = game_enemy(g, slammed);
    const bool spare_slammed = slammed_en != NULL && !game_is_boss_enemy(slammed_en->def_id);
    for (int32_t k = 0; k < HAIL_STONES; ++k) {
        const float u = (float)k / (float)HAIL_STONES;
        const float ang =
            wall ? facing + ((float)k / (float)(HAIL_STONES - 1) - 0.5f) * HAIL_WALL_ARC_RAD
                 : facing + 2.0f * k_pi * u;
        ProjComp *stone =
            launch_returned_shot(g, PROJ_ARROW, PROJ_LOOK_STONE, (GameVec2){slam->x, slam->y},
                                 (GameVec2){cosf(ang), sinf(ang)}, HAIL_SPEED);
        if (stone == NULL) {
            return;
        }
        stone->age = PROJ_MAX_AGE_S - HAIL_LIFE_S;
        if (spare_slammed) {
            /* The slam already paid out on this foe; without the skip all six bury themselves in
             * it instead of scattering. */
            stone->hit_ids[stone->hit_n++] = slammed;
        }
    }
    announce_spaced(g, OUGI_TENGU_HAIL, slam->x, slam->y);
}

static void step_tengu_hail(GameState *g)
{
    const int32_t events = g->event_count;
    int32_t alive = -1;
    for (int32_t i = 0; i < events; ++i) {
        if (g->events[i].type != EV_SLAM) {
            continue;
        }
        if (alive < 0) {
            alive = count_shots_with_look(g, PROJ_LOOK_STONE);
        }
        if (alive + HAIL_STONES > HAIL_MAX_ALIVE) {
            return;
        }
        const GameEvent slam = g->events[i];
        scatter_stones(g, &slam);
        alive += HAIL_STONES;
    }
}

static bool selfless_active(const GameState *g)
{
    return g != NULL && g->player.surge_t > 0.0f && game_has_ougi(g, OUGI_SELFLESS_STATE);
}

static void step_selfless_cue(GameState *g)
{
    int32_t *was_active = &g->internal.ougi_counter[OUGI_SELFLESS_STATE];
    const bool active = selfless_active(g);
    if (active && *was_active == 0) {
        announce(g, OUGI_SELFLESS_STATE, g->player.cursor_x, g->player.cursor_y, 0.0f, 0.0f);
    }
    *was_active = active ? 1 : 0;
}

bool ougi_foes_held(const GameState *g)
{
    /* Three evenly spaced ticks out of ten. */
    return selfless_active(g) && (g->ticks * UINT64_C(3)) % UINT64_C(10) < UINT64_C(3);
}

void ougi_pace_begin(const GameState *g, OugiPace *pace)
{
    pace->active = selfless_active(g);
    pace->count = 0;
    if (!pace->active) {
        return;
    }
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const TransformComp *tr = game_transform(g, id);
        const ProjComp *proj = game_proj(g, id);
        /* Boss bodies move inside their AI step, which the held ticks already slow. */
        const bool walker = game_enemy(g, id) != NULL && game_boss(g, id) == NULL;
        if (tr != NULL && !tr->dissolving && (walker || (proj != NULL && !proj->deflected))) {
            pace->ids[pace->count] = id;
            pace->from[pace->count] = (GameVec2){tr->x, tr->y};
            ++pace->count;
        }
    }
}

void ougi_pace_end(GameState *g, const OugiPace *pace)
{
    if (!pace->active) {
        return;
    }
    for (uint32_t k = 0; k < pace->count; ++k) {
        const EntityId id = pace->ids[k];
        TransformComp *tr = game_transform_mut(g, id);
        ProjComp *proj = game_proj_mut(g, id);
        const StatusComp *st = game_status(g, id);
        if (tr == NULL || (proj != NULL && proj->deflected) ||
            (st != NULL && st->knockback_t > 0.0f)) {
            continue;
        }
        const float x = pace->from[k].x + (tr->x - pace->from[k].x) * SELFLESS_PACE;
        const float y = pace->from[k].y + (tr->y - pace->from[k].y) * SELFLESS_PACE;
        if (fluid_is_solid(&g->fluid, x, y)) {
            continue;
        }
        tr->x = x;
        tr->y = y;
        if (proj != NULL && proj->trail_n > 0) {
            proj->trail[proj->trail_n - 1] = (GameVec2){x, y};
        }
    }
}

static float dragon_sway(float s) { return DRAGON_WAVE_PX * sinf(DRAGON_WAVE_K * s); }

GameVec2 game_ink_dragon_point(const TransformComp *tr, const GimmickComp *gim, float back_px)
{
    if (tr == NULL || gim == NULL) {
        return (GameVec2){0.0f, 0.0f};
    }
    const float ax = cosf(gim->param_b);
    const float ay = sinf(gim->param_b);
    const float off = dragon_sway(gim->param_a - back_px) - dragon_sway(gim->param_a);
    return (GameVec2){tr->x - ax * back_px - ay * off, tr->y - ay * back_px + ax * off};
}

static float foe_weight(const EnemyComp *en)
{
    return game_is_boss_enemy(en->def_id) ? 3.0f : (en->is_elite ? 2.0f : 1.0f);
}

typedef struct {
    int32_t n;
    GameVec2 pos[ECS_MAX_ENTITIES];
    float weight[ECS_MAX_ENTITIES];
} FoeMap;

static void map_foes(const GameState *g, FoeMap *map)
{
    map->n = 0;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !game_enemy_is_targetable(g, id)) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        map->pos[map->n] = (GameVec2){tr->x, tr->y};
        map->weight[map->n] = foe_weight(game_enemy(g, id));
        ++map->n;
    }
}

static GameVec2 densest_foe_cluster(const FoeMap *map)
{
    GameVec2 best = map->pos[0];
    float best_sum = -1.0f;
    for (int32_t i = 0; i < map->n; ++i) {
        float sum = 0.0f;
        float mx = 0.0f;
        float my = 0.0f;
        for (int32_t k = 0; k < map->n; ++k) {
            const float dx = map->pos[k].x - map->pos[i].x;
            const float dy = map->pos[k].y - map->pos[i].y;
            if (dx * dx + dy * dy <= DRAGON_CLUSTER_PX * DRAGON_CLUSTER_PX) {
                sum += map->weight[k];
                mx += map->weight[k] * map->pos[k].x;
                my += map->weight[k] * map->pos[k].y;
            }
        }
        if (sum > best_sum) {
            best_sum = sum;
            best = (GameVec2){mx / sum, my / sum};
        }
    }
    return best;
}

/* Heading through `focus` that crosses the most foes. */
static float dragon_heading(const FoeMap *map, GameVec2 focus)
{
    float best_ang = 0.0f;
    float best_sum = -1.0f;
    for (int32_t a = 0; a < DRAGON_HEADINGS; ++a) {
        const float ang = k_pi * (float)a / (float)DRAGON_HEADINGS;
        const float nx = -sinf(ang);
        const float ny = cosf(ang);
        float sum = 0.0f;
        for (int32_t k = 0; k < map->n; ++k) {
            const float off =
                fabsf((map->pos[k].x - focus.x) * nx + (map->pos[k].y - focus.y) * ny);
            sum += off <= DRAGON_BITE_PX ? map->weight[k] : 0.0f;
        }
        if (sum > best_sum + 1e-4f) {
            best_sum = sum;
            best_ang = ang;
        }
    }
    return best_ang;
}

/* Distance from an on-screen point along `dir` until DRAGON_EDGE_PX beyond the screen. */
static float distance_off_screen(GameVec2 from, GameVec2 dir)
{
    float best = 1e9f;
    if (fabsf(dir.x) > 1e-4f) {
        const float edge = dir.x > 0.0f ? (float)INK_SCREEN_W + DRAGON_EDGE_PX : -DRAGON_EDGE_PX;
        best = fminf(best, (edge - from.x) / dir.x);
    }
    if (fabsf(dir.y) > 1e-4f) {
        const float edge = dir.y > 0.0f ? (float)INK_SCREEN_H + DRAGON_EDGE_PX : -DRAGON_EDGE_PX;
        best = fminf(best, (edge - from.y) / dir.y);
    }
    return fmaxf(0.0f, best);
}

static bool summon_dragon(GameState *g)
{
    FoeMap map;
    map_foes(g, &map);
    if (map.n == 0) {
        return false;
    }
    const GameVec2 focus = densest_foe_cluster(&map);
    float ang = dragon_heading(&map, focus);
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    /* The dragon shoves what it bites along its heading, so it must always run away from the
     * shrine. */
    if (cosf(ang) * (focus.x - sx) + sinf(ang) * (focus.y - sy) < 0.0f) {
        ang -= k_pi;
    }
    const GameVec2 dir = {cosf(ang), sinf(ang)};
    const float back = distance_off_screen(focus, (GameVec2){-dir.x, -dir.y});
    const float ahead = distance_off_screen(focus, dir);

    const EntityId id = game_spawn_entity(g, COMP_TRANSFORM | COMP_GIMMICK);
    TransformComp *tr = game_transform_mut(g, id);
    GimmickComp *gim = game_gimmick_mut(g, id);
    if (tr == NULL || gim == NULL) {
        return false;
    }
    tr->x = focus.x - dir.x * back;
    tr->y = focus.y - dir.y * back;
    tr->facing = ang;
    tr->radius = DRAGON_BITE_PX;
    gim->kind = (int32_t)GIMMICK_INK_DRAGON;
    gim->param_b = ang;
    gim->timer = (back + ahead + GIMMICK_DRAGON_BODY_PX) / DRAGON_SPEED;
    memset(g->internal.dragon_bitten, 0, sizeof g->internal.dragon_bitten);
    announce(g, OUGI_INK_DRAGON, focus.x, focus.y, dir.x, dir.y);
    return true;
}

static void dragon_bite(GameState *g, EntityId foe, GameVec2 dir)
{
    const float kx = dir.x * DRAGON_SHOVE;
    const float ky = dir.y * DRAGON_SHOVE;
    (void)combat_apply_damage(g, foe, DRAGON_DAMAGE, DMG_PHYSICAL | DMG_SECONDARY, kx, ky);
    VelocityComp *vel = game_velocity_mut(g, foe);
    StatusComp *st = game_status_mut(g, foe);
    const EnemyComp *en = game_enemy(g, foe);
    if (vel == NULL || st == NULL || en == NULL) {
        return;
    }
    if ((en->elite_flags & ELITE_INK_REPEL) == 0u) {
        st->ink_mark_t = fmaxf(st->ink_mark_t, g->internal.mods.ink_mark_duration);
    }
    const float mul = mass_drag_multiplier(g, vel);
    if (mul > 0.0f) {
        vel->vx += kx * mul;
        vel->vy += ky * mul;
        st->knockback_t = fmaxf(st->knockback_t, 0.9f);
    }
}

static void step_dragon(GameState *g, EntityId id, float dt)
{
    TransformComp *tr = game_transform_mut(g, id);
    GimmickComp *gim = game_gimmick_mut(g, id);
    const GameVec2 dir = {cosf(gim->param_b), sinf(gim->param_b)};
    const float step = DRAGON_SPEED * dt;
    const float sway0 = dragon_sway(gim->param_a);
    const float ax = tr->x + dir.y * sway0;
    const float ay = tr->y - dir.x * sway0;

    gim->param_a += step;
    const float sway1 = dragon_sway(gim->param_a);
    tr->x = ax + dir.x * step - dir.y * sway1;
    tr->y = ay + dir.y * step + dir.x * sway1;
    const float slope = DRAGON_WAVE_PX * DRAGON_WAVE_K * cosf(DRAGON_WAVE_K * gim->param_a);
    tr->facing = atan2f(dir.y + dir.x * slope, dir.x - dir.y * slope);

    static const float k_dragon_ink[FLUID_MAX_CHANNELS] = {0.85f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 6.0f, cosf(tr->facing) * 44.0f, sinf(tr->facing) * 44.0f,
                k_dragon_ink);

    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId foe = ecs_entity_at(&g->ecs, i);
        if (foe.index == ECS_INVALID_INDEX || !game_enemy_is_targetable(g, foe)) {
            continue;
        }
        uint32_t *word = &g->internal.dragon_bitten[i / 32u];
        const uint32_t bit = UINT32_C(1) << (i % 32u);
        const TransformComp *ftr = game_transform(g, foe);
        const float dx = ftr->x - tr->x;
        const float dy = ftr->y - tr->y;
        if ((*word & bit) == 0u && dx * dx + dy * dy <= tr->radius * tr->radius) {
            *word |= bit;
            dragon_bite(g, foe, dir);
        }
    }

    gim->timer -= dt;
    if (gim->timer <= 1e-4f) {
        ecs_destroy(&g->ecs, id);
    }
}

static void step_ink_dragon(GameState *g, float dt)
{
    int32_t *orbs = &g->internal.ougi_counter[OUGI_INK_DRAGON];
    for (int32_t i = 0; i < g->event_count; ++i) {
        const GameEvent *ev = &g->events[i];
        *orbs += ev->type == EV_ORB_PICKUP && (ev->flags & EVF_ORB_AUTO) == 0u ? 1 : 0;
    }

    bool flying = false;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const GimmickComp *gim = game_gimmick(g, id);
        if (gim != NULL && gim->kind == (int32_t)GIMMICK_INK_DRAGON) {
            step_dragon(g, id, dt);
            flying = true;
        }
    }
    if (!flying && *orbs >= DRAGON_ORBS && summon_dragon(g)) {
        *orbs -= DRAGON_ORBS;
    }
    /* Orbs its own kills drop may bank one more dragon, never a queue of them. */
    if (*orbs > DRAGON_ORBS) {
        *orbs = DRAGON_ORBS;
    }
}

void ougi_on_tick(GameState *g, float dt)
{
    if (g == NULL || g->run.ougi_mask == 0u) {
        return;
    }
    for (int32_t i = 0; i < (int32_t)OUGI_COUNT; ++i) {
        float *cd = &g->internal.ougi_cd[i];
        *cd = *cd > dt ? *cd - dt : 0.0f;
    }
    step_cyclone_arts(g, dt);
    if (game_has_ougi(g, OUGI_SCORCHED_EARTH)) {
        step_scorched_earth(g);
    }
    if (game_has_ougi(g, OUGI_TENGU_HAIL)) {
        step_tengu_hail(g);
    }
    if (game_has_ougi(g, OUGI_SELFLESS_STATE)) {
        step_selfless_cue(g);
    }
    if (game_has_ougi(g, OUGI_INK_DRAGON)) {
        step_ink_dragon(g, dt);
    }
    /* Last, so its own bolts are never counted as this tick's zaps. */
    if (game_has_ougi(g, OUGI_RAIJIN_CALL)) {
        step_raijin(g);
    }
}

float game_ougi_charge(const GameState *g, OugiId id)
{
    if (g == NULL || (id != OUGI_RAIJIN_CALL && id != OUGI_INK_DRAGON)) {
        return -1.0f;
    }
    const int32_t full = id == OUGI_RAIJIN_CALL ? RAIJIN_ZAPS : DRAGON_ORBS;
    return ink_clampf((float)g->internal.ougi_counter[id] / (float)full, 0.0f, 1.0f);
}
