#include "enemies/enemy_defs.h"

#include "core.h"

#include <math.h>
#include <stddef.h>

static const EnemyDef k_enemy_defs[ENEMY_DEF_COUNT] = {
    [ENEMY_ARCHER] =
        {
            .id = ENEMY_ARCHER,
            .base_hp = 20,
            .radius = 16.0f,
            .mass_tier = MASS_TURRET,
            .fluid_coupling = 0.0f,
            .score = 120,
            .orb_count = 1,
            .spawn_fn = archer_spawn,
            .ai_step_fn = archer_step,
        },
    [ENEMY_LANTERN_FIRE] =
        {
            .id = ENEMY_LANTERN_FIRE,
            .base_hp = 20,
            .radius = 17.0f,
            .mass_tier = MASS_TURRET,
            .fluid_coupling = 0.0f,
            .score = 120,
            .orb_count = 2,
            .spawn_fn = lantern_fire_spawn,
            .ai_step_fn = lantern_fire_step,
        },
    [ENEMY_UMBRELLA] =
        {
            .id = ENEMY_UMBRELLA,
            .base_hp = 30,
            .radius = 18.0f,
            .mass_tier = MASS_LIGHT,
            .fluid_coupling = 3.8f,
            .score = 180,
            .orb_count = 2,
            .spawn_fn = umbrella_spawn,
            .ai_step_fn = umbrella_step,
        },
    [ENEMY_BOSS_TENGU] =
        {
            .id = ENEMY_BOSS_TENGU,
            .base_hp = 860,
            .radius = 44.0f,
            .mass_tier = MASS_BOSS,
            .fluid_coupling = 0.0f,
            .score = 1500,
            .orb_count = 8,
            .spawn_fn = boss_tengu_spawn,
            .ai_step_fn = boss_tengu_step,
        },
    [ENEMY_LANTERN_STORM] =
        {
            .id = ENEMY_LANTERN_STORM,
            .base_hp = 20,
            .radius = 17.0f,
            .mass_tier = MASS_TURRET,
            .fluid_coupling = 0.0f,
            .score = 140,
            .orb_count = 2,
            .spawn_fn = lantern_storm_spawn,
            .ai_step_fn = lantern_storm_step,
        },
    [ENEMY_KAMAITACHI] =
        {
            .id = ENEMY_KAMAITACHI,
            .base_hp = 30,
            .radius = 16.0f,
            .mass_tier = MASS_MEDIUM,
            .fluid_coupling = 1.5f,
            .score = 160,
            .orb_count = 1,
            .spawn_fn = kamaitachi_spawn,
            .ai_step_fn = kamaitachi_step,
        },
    [ENEMY_STONE_ONI] =
        {
            .id = ENEMY_STONE_ONI,
            .base_hp = 90,
            .radius = 24.0f,
            .mass_tier = MASS_HEAVY,
            .fluid_coupling = 0.3f,
            .score = 300,
            .orb_count = 3,
            .spawn_fn = stone_oni_spawn,
            .ai_step_fn = stone_oni_step,
        },
    [ENEMY_INK_LEECH] =
        {
            .id = ENEMY_INK_LEECH,
            .base_hp = 40,
            .radius = 19.0f,
            .mass_tier = MASS_MEDIUM,
            .fluid_coupling = 1.5f,
            .score = 220,
            .orb_count = 3,
            .spawn_fn = ink_leech_spawn,
            .ai_step_fn = ink_leech_step,
        },
    [ENEMY_BOSS_NUE] =
        {
            .id = ENEMY_BOSS_NUE,
            .base_hp = 2100,
            .radius = 40.0f,
            .mass_tier = MASS_BOSS,
            .fluid_coupling = 0.0f,
            .score = 1500,
            .orb_count = 8,
            .spawn_fn = boss_nue_spawn,
            .ai_step_fn = boss_nue_step,
        },
    [ENEMY_BOSS_RYU] =
        {
            .id = ENEMY_BOSS_RYU,
            .base_hp = 1000,
            .radius = 46.0f,
            .mass_tier = MASS_BOSS,
            .fluid_coupling = 0.0f,
            .score = 1500,
            .orb_count = 8,
            .spawn_fn = boss_ryu_spawn,
            .ai_step_fn = boss_ryu_step,
        },
    [ENEMY_OFUDA_FOX] =
        {
            .id = ENEMY_OFUDA_FOX,
            .base_hp = 30,
            .radius = 17.0f,
            .mass_tier = MASS_MEDIUM,
            .fluid_coupling = 1.5f,
            .score = 200,
            .orb_count = 2,
            .spawn_fn = ofuda_fox_spawn,
            .ai_step_fn = ofuda_fox_step,
        },
    [ENEMY_BOSS_RYU_ORB] =
        {
            .id = ENEMY_BOSS_RYU_ORB,
            .base_hp = 300,
            .radius = 30.0f,
            .mass_tier = MASS_BOSS,
            .fluid_coupling = 0.0f,
            .score = 300,
            .orb_count = 2,
            .spawn_fn = NULL,
            .ai_step_fn = NULL,
        },
    [ENEMY_SHADOW_DASHER] =
        {
            .id = ENEMY_SHADOW_DASHER,
            .base_hp = 26,
            .radius = 14.0f,
            .mass_tier = MASS_LIGHT,
            .fluid_coupling = 3.2f,
            .score = 170,
            .orb_count = 1,
            .spawn_fn = shadow_dasher_spawn,
            .ai_step_fn = shadow_dasher_step,
        },
    [ENEMY_IRON_DIVER] =
        {
            .id = ENEMY_IRON_DIVER,
            .base_hp = 110,
            .radius = 22.0f,
            .mass_tier = MASS_HEAVY,
            .fluid_coupling = 0.12f,
            .score = 380,
            .orb_count = 4,
            .spawn_fn = iron_diver_spawn,
            .ai_step_fn = iron_diver_step,
        },
    [ENEMY_HITODAMA] =
        {
            .id = ENEMY_HITODAMA,
            .base_hp = 1,
            .radius = 11.0f,
            .mass_tier = MASS_LIGHT,
            .fluid_coupling = 3.4f,
            .score = 40,
            .orb_count = 0,
            .spawn_fn = hitodama_spawn,
            .ai_step_fn = hitodama_step,
            .on_shrine_contact_fn = hitodama_on_shrine_contact,
            .on_solid_fn = hitodama_on_solid,
        },
    [ENEMY_HOROKU] =
        {
            .id = ENEMY_HOROKU,
            .base_hp = 24,
            .radius = 16.0f,
            .mass_tier = MASS_LIGHT,
            .fluid_coupling = 2.6f,
            .score = 200,
            .orb_count = 1,
            .spawn_fn = horoku_spawn,
            .ai_step_fn = horoku_step,
            .damage_mul_fn = horoku_damage_mul,
            .on_damaged_fn = horoku_on_damaged,
            .on_death_fn = horoku_on_death,
            .on_shrine_contact_fn = horoku_on_shrine_contact,
        },
    [ENEMY_TANUKI] =
        {
            .id = ENEMY_TANUKI,
            .base_hp = 60,
            .radius = 19.0f,
            .mass_tier = MASS_LIGHT,
            .fluid_coupling = 1.4f,
            .score = 600,
            .orb_count = 3,
            .spawn_fn = tanuki_spawn,
            .ai_step_fn = tanuki_step,
            .damage_mul_fn = tanuki_damage_mul,
            .on_death_fn = tanuki_on_death,
            .on_shrine_contact_fn = tanuki_on_shrine_contact,
            .on_solid_fn = tanuki_on_solid,
            .on_purify_fn = tanuki_on_purify,
        },
    [ENEMY_DARUMA] =
        {
            .id = ENEMY_DARUMA,
            .base_hp = 90,
            .radius = 24.0f,
            .mass_tier = MASS_HEAVY,
            .fluid_coupling = 0.3f,
            .score = 320,
            .orb_count = 3,
            .spawn_fn = daruma_spawn,
            .ai_step_fn = daruma_step,
            .damage_mul_fn = daruma_damage_mul,
            .on_damaged_fn = daruma_on_damaged,
            .on_shrine_contact_fn = daruma_on_shrine_contact,
        },
    [ENEMY_MIRROR] =
        {
            .id = ENEMY_MIRROR,
            .base_hp = 80,
            .radius = 21.0f,
            .mass_tier = MASS_MEDIUM,
            .fluid_coupling = 0.8f,
            .score = 280,
            .orb_count = 3,
            .spawn_fn = mirror_spawn,
            .ai_step_fn = mirror_step,
            .damage_mul_fn = mirror_damage_mul,
            .guard_proj_fn = mirror_guard_proj,
            .homing_weight_fn = mirror_homing_weight,
        },
    [ENEMY_NURIKABE] =
        {
            .id = ENEMY_NURIKABE,
            .base_hp = 200,
            .radius = 34.0f,
            .mass_tier = MASS_TURRET,
            .fluid_coupling = 0.0f,
            .score = 360,
            .orb_count = 4,
            .spawn_fn = nurikabe_spawn,
            .ai_step_fn = nurikabe_step,
            .damage_mul_fn = nurikabe_damage_mul,
            .on_damaged_fn = nurikabe_on_damaged,
            .on_death_fn = nurikabe_on_death,
            .homing_weight_fn = nurikabe_homing_weight,
            .shot_touch_fn = nurikabe_shot_touches,
        },
};

const EnemyDef *enemy_def_get(EnemyDefId id)
{
    if ((unsigned)id >= (unsigned)ENEMY_DEF_COUNT) {
        return NULL;
    }
    return &k_enemy_defs[id];
}

int32_t enemy_endless_loop_n(const GameState *g)
{
    if (g == NULL) {
        return 0;
    }
    int32_t n = g->run.act_index / GAME_MAIN_ACT_COUNT;
    if (n < 0) {
        n = 0;
    } else if (n > ENDLESS_MAX_LOOP_N) {
        n = ENDLESS_MAX_LOOP_N;
    }
    return n;
}

/* A zeroed multiplier only happens before the first difficulty_recompute(). */
static float difficulty_mul(float mul) { return mul > 0.0f ? mul : 1.0f; }

int32_t enemy_scaled_max_hp(const GameState *g, EnemyDefId def_id)
{
    const EnemyDef *def = enemy_def_get(def_id);
    if (g == NULL || def == NULL) {
        return 1;
    }
    const bool boss_like = game_is_boss_enemy(def_id) || game_is_boss_part(def_id);
    const float loop_mul = 1.0f + (boss_like ? 0.35f : 0.25f) * (float)enemy_endless_loop_n(g);
    const float rank_mul =
        difficulty_mul(boss_like ? g->internal.diff.boss_hp_mul : g->internal.diff.enemy_hp_mul);
    const int32_t hp = (int32_t)floorf((float)def->base_hp * loop_mul * rank_mul + 0.5f);
    return hp > 0 ? hp : 1;
}

float enemy_endless_boss_cd_mul(const GameState *g)
{
    const float rank_mul = difficulty_mul(g != NULL ? g->internal.diff.boss_cd_mul : 1.0f);
    const int32_t n = enemy_endless_loop_n(g);
    if (n <= 0) {
        return rank_mul;
    }
    return fmaxf(0.55f, powf(0.85f, (float)n) * rank_mul);
}

float enemy_endless_attack_cd_mul(const GameState *g)
{
    if (g == NULL) {
        return 1.0f;
    }
    const float rank_mul = difficulty_mul(g->internal.diff.attack_cd_mul);
    const int32_t n = enemy_endless_loop_n(g);
    if (n <= 0) {
        return rank_mul;
    }
    int32_t w = g->run.wave_index;
    if (w < 0) {
        w = 0;
    } else if (w > GAME_BOSS_WAVE_INDEX) {
        w = GAME_BOSS_WAVE_INDEX;
    }
    return fmaxf(0.38f, powf(0.80f, (float)n) * (1.0f - 0.03f * (float)w) * rank_mul);
}

float enemy_endless_move_speed_mul(const GameState *g)
{
    const int32_t n = enemy_endless_loop_n(g);
    if (n <= 0) {
        return 1.0f;
    }
    return fminf(1.60f, 1.0f + 0.12f * (float)n);
}

bool enemy_attack_is_charged(const EnemyComp *en, int32_t period)
{
    return en != NULL && period > 0 && en->shot_count % period == period - 1;
}

void enemy_track_windup(EnemyComp *en, float windup_s, int32_t charge_shots)
{
    if (en->fire_cd <= windup_s && windup_s > 0.0f) {
        en->windup = ink_clampf((windup_s - en->fire_cd) / windup_s, 0.0f, 1.0f);
        en->charge_shots = charge_shots;
    } else {
        en->windup = 0.0f;
        en->charge_shots = 0;
    }
}

void enemy_finish_attack(EnemyComp *en)
{
    /* 60 keeps every attack period (2, 3, 4, 5, 6) aligned across the wrap. */
    en->shot_count = (en->shot_count + 1) % 60;
    en->windup = 0.0f;
    en->charge_shots = 0;
}

float enemy_charged_volley_step_rad(EnemyDefId def_id)
{
    switch (def_id) {
    case ENEMY_ARCHER:
        return 0.16f;
    case ENEMY_LANTERN_FIRE:
    case ENEMY_LANTERN_STORM:
        return 0.18f;
    case ENEMY_KAMAITACHI:
        return 0.22f;
    case ENEMY_OFUDA_FOX:
        return 0.90f;
    default:
        return 0.18f;
    }
}

float enemy_volley_ray_angle(float base_ang, int32_t idx, int32_t count, float step_rad)
{
    if (count <= 1) {
        return base_ang;
    }
    return base_ang + ((float)idx - 0.5f * (float)(count - 1)) * step_rad;
}

void enemy_on_solid_collision(GameState *g, EntityId id)
{
    if (g == NULL) {
        return;
    }
    EnemyComp *en = game_enemy_mut(g, id);
    if (en == NULL) {
        return;
    }
    if (en->def_id == ENEMY_STONE_ONI) {
        stone_oni_on_solid_hit(en);
    } else if (en->def_id == ENEMY_SHADOW_DASHER) {
        shadow_dasher_on_solid_hit(g, en);
    }
    const EnemyDef *def = enemy_def_get(en->def_id);
    if (def != NULL && def->on_solid_fn != NULL) {
        def->on_solid_fn(g, id);
    }
}

EntityId enemy_spawn(GameState *g, EnemyDefId def_id, float x, float y)
{
    const EntityId invalid = {ECS_INVALID_INDEX, 0};
    if (g == NULL || (unsigned)def_id >= (unsigned)ENEMY_DEF_COUNT) {
        return invalid;
    }
    const EnemyDef *def = &k_enemy_defs[def_id];
    const bool is_boss = game_is_boss_enemy(def_id);
    const bool is_boss_part = game_is_boss_part(def_id);
    uint64_t mask = COMP_TRANSFORM | COMP_VELOCITY | COMP_HEALTH | COMP_STATUS | COMP_ENEMY;
    if (is_boss || is_boss_part) {
        mask |= COMP_BOSS;
    }
    const EntityId id = game_spawn_entity(g, mask);
    if (id.index == ECS_INVALID_INDEX) {
        return invalid;
    }

    TransformComp *tr = game_transform_mut(g, id);
    if (tr != NULL) {
        tr->x = x;
        tr->y = y;
        tr->radius = def->radius;
    }
    VelocityComp *vel = game_velocity_mut(g, id);
    if (vel != NULL) {
        vel->mass_tier = def->mass_tier;
        vel->fluid_coupling = def->fluid_coupling;
    }
    HealthComp *hp = game_health_mut(g, id);
    if (hp != NULL) {
        hp->max_hp = enemy_scaled_max_hp(g, def_id);
        hp->hp = hp->max_hp;
        hp->flash_t = 0.45f;
    }
    EnemyComp *en = game_enemy_mut(g, id);
    if (en != NULL) {
        en->def_id = def_id;
    }
    if (is_boss) {
        g->run.boss_id = id;
        g->internal.last_boss_x = x;
        g->internal.last_boss_y = y;
    }
    if (def->spawn_fn != NULL) {
        def->spawn_fn(g, id);
    }
    return id;
}

void enemy_apply_elite(GameState *g, EntityId id, uint32_t elite_flags)
{
    if (g == NULL || !ecs_is_alive(&g->ecs, id)) {
        return;
    }
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    HealthComp *hp = game_health_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || hp == NULL || en == NULL) {
        return;
    }
    const EnemyDef *def = enemy_def_get(en->def_id);
    if (def == NULL || game_is_boss_enemy(en->def_id) || game_is_boss_part(en->def_id) ||
        en->def_id == ENEMY_OFUDA_FOX || en->def_id == ENEMY_HITODAMA ||
        en->def_id == ENEMY_TANUKI) {
        return;
    }

    uint32_t flags = elite_flags & ELITE_ALL_MASK;
    if (def->mass_tier == MASS_TURRET) {
        flags &= ~ELITE_RIGID;
    }

    en->is_elite = true;
    en->elite_flags = (en->elite_flags & ~ELITE_ALL_MASK) | flags;

    const float normal_hp = (float)def->base_hp * (1.0f + 0.25f * (float)enemy_endless_loop_n(g)) *
                            difficulty_mul(g->internal.diff.enemy_hp_mul);
    const int32_t elite_hp = (int32_t)floorf(normal_hp * 2.5f + 0.5f);
    hp->max_hp = elite_hp > 0 ? elite_hp : 1;
    hp->hp = hp->max_hp;
    tr->radius = def->radius * 1.2f;

    vel->mass_tier = def->mass_tier;
    if ((flags & ELITE_RIGID) != 0u) {
        if (vel->mass_tier == MASS_LIGHT) {
            vel->mass_tier = MASS_MEDIUM;
        } else if (vel->mass_tier == MASS_MEDIUM) {
            vel->mass_tier = MASS_HEAVY;
        }
    }
}

static void step_elite_ink_repel(GameState *g, float ex, float ey)
{
    float *ink_ch = fluid_channel_mut(&g->fluid, 0);
    if (ink_ch == NULL) {
        return;
    }
    const float repel_r = 48.0f;
    const int reach = fluid_cell_reach(repel_r);
    const int cx = (int)(ex / FLUID_CELL_PX);
    const int cy = (int)(ey / FLUID_CELL_PX);
    const int x0 = cx - reach < 1 ? 1 : cx - reach;
    const int x1 = cx + reach > FLUID_W - 2 ? FLUID_W - 2 : cx + reach;
    const int y0 = cy - reach < 1 ? 1 : cy - reach;
    const int y1 = cy + reach > FLUID_H - 2 ? FLUID_H - 2 : cy + reach;
    const float keep = 1.0f - 0.20f * INK_FIXED_DT;

    for (int gy = y0; gy <= y1; ++gy) {
        const float cell_y = ((float)gy + 0.5f) * FLUID_CELL_PX;
        const float dy = cell_y - ey;
        const int row = gy * FLUID_W;
        for (int gx = x0; gx <= x1; ++gx) {
            const int idx = row + gx;
            if (g->fluid.solid[idx] != 0) {
                continue;
            }
            const float cell_x = ((float)gx + 0.5f) * FLUID_CELL_PX;
            const float dx = cell_x - ex;
            if (dx * dx + dy * dy <= repel_r * repel_r && isfinite(ink_ch[idx])) {
                ink_ch[idx] *= keep;
            }
        }
    }
    fluid_end_mut_borrow(&g->fluid);
}

void enemies_ai_step(GameState *g)
{
    if (g == NULL) {
        return;
    }
    nurikabe_reconcile_walls(g);
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        const EnemyComp *en = game_enemy(g, id);
        if (tr == NULL || en == NULL || tr->dissolving) {
            continue;
        }
        if ((en->elite_flags & ELITE_INK_REPEL) != 0u) {
            step_elite_ink_repel(g, tr->x, tr->y);
        }
        const EnemyDef *def = enemy_def_get(en->def_id);
        if (def != NULL && def->ai_step_fn != NULL) {
            def->ai_step_fn(g, id);
        }
    }
    daruma_step_flung_layers(g);
}
