#include "roguelike/relics.h"

#include "combat/damage.h"
#include "core.h"
#include "player/player_skills.h"

#include <math.h>
#include <stddef.h>

#define THUNDER_DRUM_BEAT_S 0.35f

typedef struct {
    RelicId id;
    void (*apply_mods_add)(RunModifiers *mods);
    void (*apply_mods_mul)(RunModifiers *mods);
    void (*on_stroke)(const StrokeHookArgs *a);
    void (*on_cyclone)(const CycloneHookArgs *a);
    void (*on_gale)(const GaleHookArgs *a);
    void (*on_hit)(const HitHookArgs *a);
    void (*on_kill)(const KillHookArgs *a);
    void (*on_reaction)(const ReactionHookArgs *a);
    void (*on_tick)(const TickHookArgs *a);
} RelicDef;

static void vermilion_inkstone_apply_add(RunModifiers *mods)
{
    mods->relic_ember_interval = 200.0f;
    mods->ink_damp_override -= 0.005f;
}

static void vermilion_inkstone_on_stroke(const StrokeHookArgs *a)
{
    GameState *g = a->g;
    const float interval = g->internal.mods.relic_ember_interval;
    if (g->player.dry || interval <= 0.0f) {
        return;
    }
    player_skills_emit_ember_trail(g, &g->internal.relic_ember_dist, interval,
                                   (EmberTrailSegment){
                                       .px = a->px,
                                       .py = a->py,
                                       .x = a->x,
                                       .y = a->y,
                                       .vx = a->vx * 0.35f,
                                       .vy = a->vy * 0.35f,
                                       .rad = 2.5f,
                                       .fire_amt = 0.5f,
                                   });
}

static void thunder_drum_apply_add(RunModifiers *mods) { mods->thunder_drum = true; }

static void thunder_drum_strike(GameState *g, float x, float y)
{
    static const float k_drum_dye[FLUID_MAX_CHANNELS] = {0.0f, 0.0f, 1.0f, 0.0f};
    fluid_splat(&g->fluid, x, y, 4.0f, 0.0f, 0.0f, k_drum_dye);

    (void)game_push_event(g, (GameEvent){
                                 .type = EV_STORM_ZAP,
                                 .x = x,
                                 .y = fmaxf(20.0f, y - 120.0f),
                                 .x2 = x,
                                 .y2 = y,
                                 .value = 0,
                                 .flags = 0,
                             });

    const float rad2 = 72.0f * 72.0f;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_is_alive(&g->ecs, id)) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        const EnemyComp *en = game_enemy(g, id);
        if (tr == NULL || en == NULL || tr->dissolving) {
            continue;
        }
        const float dx = tr->x - x;
        const float dy = tr->y - y;
        if (dx * dx + dy * dy <= rad2) {
            (void)combat_apply_damage(g, id, 40, DMG_STORM | DMG_SECONDARY, 0.0f, 0.0f);
        }
    }
}

static void thunder_drum_on_cyclone(const CycloneHookArgs *a)
{
    thunder_drum_strike(a->g, a->x, a->y);
}

/* The cast itself is the first beat; the drum keeps beating for as long as the cyclone lives. */
static void thunder_drum_on_tick(const TickHookArgs *a)
{
    GameState *g = a->g;
    for (int32_t i = 0; i < GAME_MAX_ACTIVE_CYCLONES; ++i) {
        const ActiveCyclone *ac = &g->internal.cyclones[i];
        if (!ac->active) {
            continue;
        }
        const float elapsed = ac->max_life - ac->life;
        if (floorf(elapsed / THUNDER_DRUM_BEAT_S) >
            floorf(fmaxf(0.0f, elapsed - a->dt) / THUNDER_DRUM_BEAT_S)) {
            thunder_drum_strike(g, ac->x, ac->y);
        }
    }
}

static void tengu_fan_apply_add(RunModifiers *mods)
{
    mods->tengu_fan = true;
    mods->gale_cost_add += 6.0f;
}

static void ink_dyed_shrine_apply_add(RunModifiers *mods) { mods->ink_dyed_shrine = true; }

static void ink_dyed_shrine_on_tick(const TickHookArgs *a)
{
    GameState *g = a->g;
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    static const float k_shrine_ink[FLUID_MAX_CHANNELS] = {0.04f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, sx, sy, 6.0f, 0.0f, 0.0f, k_shrine_ink);
}

static void twin_brush_apply_add(RunModifiers *mods) { mods->twin_brush = true; }

static void twin_brush_apply_mul(RunModifiers *mods) { mods->stroke_cost_mul *= 1.30f; }

static void rosary_swirl_apply_add(RunModifiers *mods) { mods->rosary_swirl = true; }

static void pact_of_fire_apply_add(RunModifiers *mods) { mods->shrine_max_hp_delta -= 2; }

static void pact_of_fire_apply_mul(RunModifiers *mods) { mods->fire_dmg_mul *= 2.0f; }

static void lingering_ink_apply_add(RunModifiers *mods)
{
    mods->ink_damp_override += 0.008f;
    mods->ink_mark_duration += 2.0f;
}

static void wind_return_apply_add(RunModifiers *mods) { mods->wind_return = true; }

static void wind_return_on_tick(const TickHookArgs *a)
{
    GameState *g = a->g;
    if (g->internal.wind_return_cd > 0.0f) {
        g->internal.wind_return_cd -= a->dt;
        if (g->internal.wind_return_cd <= 1e-4f) {
            g->internal.wind_return_cd = 0.0f;
        }
    }
    if (g->internal.wind_return_cd > 0.0f) {
        return;
    }

    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float shrine_proj_r = g->shrine_count > 0 ? g->shrines[0].hit_radius_proj : 32.0f;
    const float shrine_proj_r2 = shrine_proj_r * shrine_proj_r;
    const float contact_r = g->shrine_count > 0 ? g->shrines[0].hit_radius_contact : 42.0f;
    const float proj_rad2 = 54.0f * 54.0f;
    const float melee_rad = contact_r + 24.0f;
    const float melee_rad2 = melee_rad * melee_rad;
    const uint32_t hw = g->ecs.high_water;

    bool found = false;
    float best_d2 = fmaxf(proj_rad2, melee_rad2) + 1.0f;
    float best_x = 0.0f;
    float best_y = 0.0f;

    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        if (tr == NULL || tr->dissolving) {
            continue;
        }
        const float dx = tr->x - sx;
        const float dy = tr->y - sy;
        const float d2 = dx * dx + dy * dy;
        const ProjComp *proj = game_proj(g, id);
        bool threat = false;
        if (proj != NULL) {
            const VelocityComp *vel = game_velocity(g, id);
            if (!proj->deflected && d2 <= proj_rad2 && vel != NULL) {
                const float inward = -(dx * vel->vx + dy * vel->vy);
                const float v2 = vel->vx * vel->vx + vel->vy * vel->vy;
                if (inward > 0.0f && v2 > 1e-6f) {
                    const float t_close = fminf(inward / v2, 0.5f);
                    const float cx = dx + vel->vx * t_close;
                    const float cy = dy + vel->vy * t_close;
                    threat = (cx * cx + cy * cy) < shrine_proj_r2;
                }
            }
        } else if (d2 <= melee_rad2 && game_enemy_is_targetable(g, id)) {
            const VelocityComp *vel = game_velocity(g, id);
            const EnemyComp *en = game_enemy(g, id);
            const bool walker = vel != NULL && en != NULL && vel->mass_tier != MASS_TURRET &&
                                vel->mass_tier != MASS_BOSS && !game_is_boss_enemy(en->def_id) &&
                                !game_is_boss_part(en->def_id);
            threat = walker && (vel->vx * -dx + vel->vy * -dy) > 0.0f;
        }
        if (threat && d2 < best_d2) {
            best_d2 = d2;
            best_x = tr->x;
            best_y = tr->y;
            found = true;
        }
    }

    if (found) {
        player_skills_cast_free_gale(g, sx, sy, best_x - sx, best_y - sy);
        g->internal.wind_return_cd = 12.0f;
    }
}

static void seal_of_trinity_apply_add(RunModifiers *mods)
{
    mods->cataclysm_thresh = 0.22f;
    mods->cataclysm_cd_base = 1.2f;
}

static void inkstorm_secret_apply_add(RunModifiers *mods)
{
    if (mods->surge_min_chain < 8) {
        mods->surge_min_chain = 8;
    }
}

static void inkstorm_secret_apply_mul(RunModifiers *mods) { mods->surge_reaction_dmg_mul *= 1.5f; }

static void thunderfire_gem_apply_add(RunModifiers *mods) { mods->thunderfire_gem = true; }

static void thunderfire_gem_on_tick(const TickHookArgs *a)
{
    GameState *g = a->g;
    if (g->internal.thunderfire_gem_cd > 0.0f) {
        g->internal.thunderfire_gem_cd -= a->dt;
        if (g->internal.thunderfire_gem_cd <= 1e-4f) {
            g->internal.thunderfire_gem_cd = 0.0f;
        }
    }
}

static void thunderfire_gem_on_reaction(const ReactionHookArgs *a)
{
    GameState *g = a->g;
    if (a->kind == REACT_THUNDERBURST && g->internal.thunderfire_gem_cd <= 0.0f) {
        (void)combat_spawn_orb(g, a->x, a->y);
        g->internal.thunderfire_gem_cd = 1.5f;
    }
}

static void oni_tile_apply_add(RunModifiers *mods) { mods->oni_tile = true; }

static void endless_brush_apply_add(RunModifiers *mods) { mods->ink_max_add -= 40.0f; }

static void endless_brush_apply_mul(RunModifiers *mods) { mods->ink_regen_mul *= 2.5f; }

static void night_parade_scroll_apply_add(RunModifiers *mods)
{
    mods->night_parade_scroll = true;
    mods->bonus_kill_orbs += 1;
    mods->max_alive_add += 2;
}

static void night_parade_scroll_apply_mul(RunModifiers *mods) { mods->spawn_interval_mul *= 0.75f; }

static const RelicDef k_relic_defs[RELIC_COUNT] = {
    [RELIC_VERMILION_INKSTONE] =
        {
            .id = RELIC_VERMILION_INKSTONE,
            .apply_mods_add = vermilion_inkstone_apply_add,
            .on_stroke = vermilion_inkstone_on_stroke,
        },
    [RELIC_THUNDER_DRUM] =
        {
            .id = RELIC_THUNDER_DRUM,
            .apply_mods_add = thunder_drum_apply_add,
            .on_cyclone = thunder_drum_on_cyclone,
            .on_tick = thunder_drum_on_tick,
        },
    [RELIC_TENGU_FAN] =
        {
            .id = RELIC_TENGU_FAN,
            .apply_mods_add = tengu_fan_apply_add,
        },
    [RELIC_INK_DYED_SHRINE] =
        {
            .id = RELIC_INK_DYED_SHRINE,
            .apply_mods_add = ink_dyed_shrine_apply_add,
            .on_tick = ink_dyed_shrine_on_tick,
        },
    [RELIC_TWIN_BRUSH] =
        {
            .id = RELIC_TWIN_BRUSH,
            .apply_mods_add = twin_brush_apply_add,
            .apply_mods_mul = twin_brush_apply_mul,
        },
    [RELIC_ROSARY_SWIRL] =
        {
            .id = RELIC_ROSARY_SWIRL,
            .apply_mods_add = rosary_swirl_apply_add,
        },
    [RELIC_PACT_OF_FIRE] =
        {
            .id = RELIC_PACT_OF_FIRE,
            .apply_mods_add = pact_of_fire_apply_add,
            .apply_mods_mul = pact_of_fire_apply_mul,
        },
    [RELIC_LINGERING_INK] =
        {
            .id = RELIC_LINGERING_INK,
            .apply_mods_add = lingering_ink_apply_add,
        },
    [RELIC_WIND_RETURN] =
        {
            .id = RELIC_WIND_RETURN,
            .apply_mods_add = wind_return_apply_add,
            .on_tick = wind_return_on_tick,
        },
    [RELIC_SEAL_OF_TRINITY] =
        {
            .id = RELIC_SEAL_OF_TRINITY,
            .apply_mods_add = seal_of_trinity_apply_add,
        },
    [RELIC_INKSTORM_SECRET] =
        {
            .id = RELIC_INKSTORM_SECRET,
            .apply_mods_add = inkstorm_secret_apply_add,
            .apply_mods_mul = inkstorm_secret_apply_mul,
        },
    [RELIC_THUNDERFIRE_GEM] =
        {
            .id = RELIC_THUNDERFIRE_GEM,
            .apply_mods_add = thunderfire_gem_apply_add,
            .on_reaction = thunderfire_gem_on_reaction,
            .on_tick = thunderfire_gem_on_tick,
        },
    [RELIC_ONI_TILE] =
        {
            .id = RELIC_ONI_TILE,
            .apply_mods_add = oni_tile_apply_add,
        },
    [RELIC_ENDLESS_BRUSH] =
        {
            .id = RELIC_ENDLESS_BRUSH,
            .apply_mods_add = endless_brush_apply_add,
            .apply_mods_mul = endless_brush_apply_mul,
        },
    [RELIC_NIGHT_PARADE_SCROLL] =
        {
            .id = RELIC_NIGHT_PARADE_SCROLL,
            .apply_mods_add = night_parade_scroll_apply_add,
            .apply_mods_mul = night_parade_scroll_apply_mul,
        },
};

static int32_t clamped_relic_count(const GameState *g)
{
    if (g == NULL || g->run.relic_count <= 0) {
        return 0;
    }
    return g->run.relic_count <= GAME_MAX_OWNED_RELICS ? g->run.relic_count : GAME_MAX_OWNED_RELICS;
}

bool roguelike_grant_relic(GameState *g, RelicId id)
{
    if (g == NULL || (unsigned)id >= (unsigned)RELIC_COUNT || game_has_relic(g, id) ||
        g->run.relic_count < 0 || g->run.relic_count >= GAME_MAX_OWNED_RELICS) {
        return false;
    }
    g->run.relics[g->run.relic_count++] = id;
    roguelike_recompute_modifiers(g);
    return true;
}

void relics_apply_modifiers_add(const GameState *g, RunModifiers *mods)
{
    if (g == NULL || mods == NULL) {
        return;
    }
    const int32_t count = clamped_relic_count(g);
    for (int32_t i = 0; i < count; ++i) {
        const RelicId id = g->run.relics[i];
        if ((unsigned)id < (unsigned)RELIC_COUNT && k_relic_defs[id].apply_mods_add != NULL) {
            k_relic_defs[id].apply_mods_add(mods);
        }
    }
}

void relics_apply_modifiers_mul(const GameState *g, RunModifiers *mods)
{
    if (g == NULL || mods == NULL) {
        return;
    }
    const int32_t count = clamped_relic_count(g);
    for (int32_t i = 0; i < count; ++i) {
        const RelicId id = g->run.relics[i];
        if ((unsigned)id < (unsigned)RELIC_COUNT && k_relic_defs[id].apply_mods_mul != NULL) {
            k_relic_defs[id].apply_mods_mul(mods);
        }
    }
}

void relics_fire_on_stroke(GameState *g, float px, float py, float x, float y, float vx, float vy,
                           float dist)
{
    const int32_t count = clamped_relic_count(g);
    for (int32_t i = 0; i < count; ++i) {
        const RelicId id = g->run.relics[i];
        if ((unsigned)id < (unsigned)RELIC_COUNT && k_relic_defs[id].on_stroke != NULL) {
            const StrokeHookArgs args = {
                .g = g,
                .lv = 1,
                .px = px,
                .py = py,
                .x = x,
                .y = y,
                .vx = vx,
                .vy = vy,
                .dist = dist,
            };
            k_relic_defs[id].on_stroke(&args);
        }
    }
}

void relics_fire_on_cyclone(GameState *g, float x, float y, float *storm_add,
                            float *storm_sustain_add)
{
    const int32_t count = clamped_relic_count(g);
    for (int32_t i = 0; i < count; ++i) {
        const RelicId id = g->run.relics[i];
        if ((unsigned)id < (unsigned)RELIC_COUNT && k_relic_defs[id].on_cyclone != NULL) {
            const CycloneHookArgs args = {
                .g = g,
                .lv = 1,
                .x = x,
                .y = y,
                .storm_add = storm_add,
                .storm_sustain_add = storm_sustain_add,
            };
            k_relic_defs[id].on_cyclone(&args);
        }
    }
}

void relics_fire_on_gale(GameState *g, float x, float y, float dx, float dy)
{
    const int32_t count = clamped_relic_count(g);
    for (int32_t i = 0; i < count; ++i) {
        const RelicId id = g->run.relics[i];
        if ((unsigned)id < (unsigned)RELIC_COUNT && k_relic_defs[id].on_gale != NULL) {
            const GaleHookArgs args = {
                .g = g,
                .lv = 1,
                .x = x,
                .y = y,
                .dx = dx,
                .dy = dy,
            };
            k_relic_defs[id].on_gale(&args);
        }
    }
}

void relics_fire_on_hit(GameState *g, EntityId target, float *dmg_inout, uint32_t dmg_flags)
{
    if ((dmg_flags & DMG_SECONDARY) != 0) {
        return;
    }
    const int32_t count = clamped_relic_count(g);
    for (int32_t i = 0; i < count; ++i) {
        const RelicId id = g->run.relics[i];
        if ((unsigned)id < (unsigned)RELIC_COUNT && k_relic_defs[id].on_hit != NULL) {
            const HitHookArgs args = {
                .g = g,
                .lv = 1,
                .target = target,
                .dmg_inout = dmg_inout,
                .dmg_flags = dmg_flags,
            };
            k_relic_defs[id].on_hit(&args);
        }
    }
}

void relics_fire_on_kill(GameState *g, EntityId victim, float x, float y, uint32_t dmg_flags)
{
    if ((dmg_flags & DMG_SECONDARY) != 0) {
        return;
    }
    const int32_t count = clamped_relic_count(g);
    for (int32_t i = 0; i < count; ++i) {
        const RelicId id = g->run.relics[i];
        if ((unsigned)id < (unsigned)RELIC_COUNT && k_relic_defs[id].on_kill != NULL) {
            const KillHookArgs args = {
                .g = g,
                .lv = 1,
                .victim = victim,
                .x = x,
                .y = y,
                .dmg_flags = dmg_flags,
            };
            k_relic_defs[id].on_kill(&args);
        }
    }
}

void relics_fire_on_reaction(GameState *g, ReactionKind kind, float x, float y, float intensity)
{
    const int32_t count = clamped_relic_count(g);
    for (int32_t i = 0; i < count; ++i) {
        const RelicId id = g->run.relics[i];
        if ((unsigned)id < (unsigned)RELIC_COUNT && k_relic_defs[id].on_reaction != NULL) {
            const ReactionHookArgs args = {
                .g = g,
                .lv = 1,
                .kind = kind,
                .x = x,
                .y = y,
                .intensity = intensity,
            };
            k_relic_defs[id].on_reaction(&args);
        }
    }
}

void relics_fire_on_tick(GameState *g, float dt)
{
    const int32_t count = clamped_relic_count(g);
    for (int32_t i = 0; i < count; ++i) {
        const RelicId id = g->run.relics[i];
        if ((unsigned)id < (unsigned)RELIC_COUNT && k_relic_defs[id].on_tick != NULL) {
            const TickHookArgs args = {
                .g = g,
                .lv = 1,
                .dt = dt,
            };
            k_relic_defs[id].on_tick(&args);
        }
    }
}
