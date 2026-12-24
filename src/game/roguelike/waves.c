#include "roguelike/waves.h"

#include "core.h"
#include "enemies/enemy_defs.h"
#include "roguelike/difficulty.h"
#include "roguelike/stage_gimmicks.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define MAX_INITIAL_ROSTER 8

typedef struct {
    EnemyDefId def_id;
    int32_t count;
} RosterEntry;

typedef struct {
    int32_t quota;
    int32_t max_alive;
    float spawn_interval;
    RosterEntry initial[MAX_INITIAL_ROSTER];
    int32_t initial_entries;
    uint32_t weights[ENEMY_DEF_COUNT];
} WaveDef;

typedef struct {
    int32_t act_index;
    int32_t wave_count;
    EnemyDefId boss_def_id;
    WaveDef waves[GAME_BOSS_WAVE_INDEX + 1];
} ActDef;

static const ActDef
    k_act_defs[GAME_MAIN_ACT_COUNT] =
        {
            [0] =
                {
                    .act_index = 0,
                    .wave_count = 3,
                    .boss_def_id = ENEMY_BOSS_TENGU,
                    .waves =
                        {
                            [0] =
                                {
                                    .quota = 12,
                                    .max_alive = 6,
                                    .spawn_interval = 0.95f,
                                    .initial =
                                        {
                                            {.def_id = ENEMY_ARCHER, .count = 3},
                                            {.def_id = ENEMY_LANTERN_FIRE, .count = 1},
                                        },
                                    .initial_entries = 2,
                                    .weights =
                                        {
                                            [ENEMY_ARCHER] = 45u,
                                            [ENEMY_LANTERN_FIRE] = 30u,
                                        },
                                },
                            [1] =
                                {
                                    .quota = 16,
                                    .max_alive = 7,
                                    .spawn_interval = 0.88f,
                                    .initial =
                                        {
                                            {.def_id = ENEMY_ARCHER, .count = 2},
                                            {.def_id = ENEMY_LANTERN_FIRE, .count = 1},
                                            {.def_id = ENEMY_UMBRELLA, .count = 2},
                                        },
                                    .initial_entries = 3,
                                    .weights =
                                        {
                                            [ENEMY_ARCHER] = 45u,
                                            [ENEMY_LANTERN_FIRE] = 30u,
                                            [ENEMY_UMBRELLA] = 25u,
                                            [ENEMY_SHADOW_DASHER] = 12u,
                                        },
                                },
                            [2] =
                                {
                                    .quota = 20,
                                    .max_alive = 8,
                                    .spawn_interval = 0.82f,
                                    .initial =
                                        {
                                            {.def_id = ENEMY_ARCHER, .count = 2},
                                            {.def_id = ENEMY_LANTERN_FIRE, .count = 2},
                                            {.def_id = ENEMY_UMBRELLA, .count = 2},
                                            {.def_id = ENEMY_SHADOW_DASHER, .count = 1},
                                        },
                                    .initial_entries = 4,
                                    .weights =
                                        {
                                            [ENEMY_ARCHER] = 45u,
                                            [ENEMY_LANTERN_FIRE] = 30u,
                                            [ENEMY_UMBRELLA] = 25u,
                                            [ENEMY_SHADOW_DASHER] = 15u,
                                        },
                                },
                            [GAME_BOSS_WAVE_INDEX] =
                                {
                                    .quota = 0,
                                    .max_alive = 4,
                                    .spawn_interval = 2.4f,
                                    .initial =
                                        {
                                            {.def_id = ENEMY_BOSS_TENGU, .count = 1},
                                            {.def_id = ENEMY_ARCHER, .count = 1},
                                            {.def_id = ENEMY_LANTERN_FIRE, .count = 1},
                                        },
                                    .initial_entries = 3,
                                    .weights =
                                        {
                                            [ENEMY_ARCHER] = 45u,
                                            [ENEMY_LANTERN_FIRE] = 30u,
                                            [ENEMY_UMBRELLA] = 25u,
                                        },
                                },
                        },
                },
            [1] =
                {
                    .act_index = 1,
                    .wave_count = 3,
                    .boss_def_id = ENEMY_BOSS_NUE,
                    .waves =
                        {
                            [0] =
                                {
                                    .quota = 20,
                                    .max_alive = 8,
                                    .spawn_interval = 0.80f,
                                    .initial =
                                        {
                                            {.def_id = ENEMY_ARCHER, .count = 2},
                                            {.def_id = ENEMY_LANTERN_STORM, .count = 1},
                                            {.def_id = ENEMY_UMBRELLA, .count = 1},
                                            {.def_id = ENEMY_KAMAITACHI, .count = 1},
                                        },
                                    .initial_entries = 4,
                                    .weights =
                                        {
                                            [ENEMY_ARCHER] = 25u,
                                            [ENEMY_LANTERN_FIRE] = 15u,
                                            [ENEMY_LANTERN_STORM] = 15u,
                                            [ENEMY_UMBRELLA] = 20u,
                                            [ENEMY_KAMAITACHI] = 15u,
                                            [ENEMY_SHADOW_DASHER] = 12u,
                                        },
                                },
                            [1] =
                                {
                                    .quota = 24,
                                    .max_alive = 9,
                                    .spawn_interval = 0.76f,
                                    .initial =
                                        {
                                            {.def_id = ENEMY_ARCHER, .count = 2},
                                            {.def_id = ENEMY_LANTERN_FIRE, .count = 1},
                                            {.def_id = ENEMY_LANTERN_STORM, .count = 1},
                                            {.def_id = ENEMY_STONE_ONI, .count = 1},
                                        },
                                    .initial_entries = 4,
                                    .weights =
                                        {
                                            [ENEMY_ARCHER] = 25u,
                                            [ENEMY_LANTERN_FIRE] = 15u,
                                            [ENEMY_LANTERN_STORM] = 15u,
                                            [ENEMY_UMBRELLA] = 20u,
                                            [ENEMY_KAMAITACHI] = 15u,
                                            [ENEMY_SHADOW_DASHER] = 12u,
                                            [ENEMY_STONE_ONI] = 10u,
                                            [ENEMY_IRON_DIVER] = 8u,
                                        },
                                },
                            [2] =
                                {
                                    .quota = 28,
                                    .max_alive = 9,
                                    .spawn_interval = 0.72f,
                                    .initial =
                                        {
                                            {.def_id = ENEMY_ARCHER, .count = 2},
                                            {.def_id = ENEMY_LANTERN_FIRE, .count = 1},
                                            {.def_id = ENEMY_LANTERN_STORM, .count = 1},
                                            {.def_id = ENEMY_UMBRELLA, .count = 1},
                                            {.def_id = ENEMY_KAMAITACHI, .count = 1},
                                            {.def_id = ENEMY_SHADOW_DASHER, .count = 1},
                                            {.def_id = ENEMY_IRON_DIVER, .count = 1},
                                        },
                                    .initial_entries = 7,
                                    .weights =
                                        {
                                            [ENEMY_ARCHER] = 25u,
                                            [ENEMY_LANTERN_FIRE] = 15u,
                                            [ENEMY_LANTERN_STORM] = 15u,
                                            [ENEMY_UMBRELLA] = 20u,
                                            [ENEMY_KAMAITACHI] = 15u,
                                            [ENEMY_SHADOW_DASHER] = 12u,
                                            [ENEMY_STONE_ONI] = 10u,
                                            [ENEMY_IRON_DIVER] = 8u,
                                        },
                                },
                            [GAME_BOSS_WAVE_INDEX] =
                                {
                                    .quota = 0,
                                    .max_alive = 4,
                                    .spawn_interval = 2.4f,
                                    .initial =
                                        {
                                            {.def_id = ENEMY_BOSS_NUE, .count = 1},
                                            {.def_id = ENEMY_ARCHER, .count = 2},
                                        },
                                    .initial_entries = 2,
                                    .weights =
                                        {
                                            [ENEMY_ARCHER] = 25u,
                                            [ENEMY_LANTERN_FIRE] = 15u,
                                            [ENEMY_LANTERN_STORM] = 15u,
                                            [ENEMY_UMBRELLA] = 20u,
                                            [ENEMY_KAMAITACHI] = 15u,
                                            [ENEMY_SHADOW_DASHER] = 12u,
                                            [ENEMY_STONE_ONI] = 10u,
                                            [ENEMY_IRON_DIVER] = 6u,
                                        },
                                },
                        },
                },
            [2] =
                {
                    .act_index = 2,
                    .wave_count = 3,
                    .boss_def_id = ENEMY_BOSS_RYU,
                    .waves =
                        {
                            [0] =
                                {
                                    .quota = 26,
                                    .max_alive = 9,
                                    .spawn_interval = 0.72f,
                                    .initial =
                                        {
                                            {.def_id = ENEMY_ARCHER, .count = 2},
                                            {.def_id = ENEMY_LANTERN_FIRE, .count = 1},
                                            {.def_id = ENEMY_LANTERN_STORM, .count = 1},
                                            {.def_id = ENEMY_UMBRELLA, .count = 1},
                                            {.def_id = ENEMY_INK_LEECH, .count = 1},
                                            {.def_id = ENEMY_SHADOW_DASHER, .count = 1},
                                        },
                                    .initial_entries = 6,
                                    .weights =
                                        {
                                            [ENEMY_ARCHER] = 20u,
                                            [ENEMY_LANTERN_FIRE] = 12u,
                                            [ENEMY_LANTERN_STORM] = 12u,
                                            [ENEMY_UMBRELLA] = 16u,
                                            [ENEMY_KAMAITACHI] = 12u,
                                            [ENEMY_STONE_ONI] = 10u,
                                            [ENEMY_INK_LEECH] = 10u,
                                            [ENEMY_OFUDA_FOX] = 8u,
                                            [ENEMY_SHADOW_DASHER] = 10u,
                                            [ENEMY_IRON_DIVER] = 10u,
                                        },
                                },
                            [1] =
                                {
                                    .quota = 30,
                                    .max_alive = 10,
                                    .spawn_interval = 0.68f,
                                    .initial =
                                        {
                                            {.def_id = ENEMY_ARCHER, .count = 2},
                                            {.def_id = ENEMY_UMBRELLA, .count = 1},
                                            {.def_id = ENEMY_KAMAITACHI, .count = 1},
                                            {.def_id = ENEMY_STONE_ONI, .count = 1},
                                            {.def_id = ENEMY_OFUDA_FOX, .count = 1},
                                            {.def_id = ENEMY_IRON_DIVER, .count = 1},
                                        },
                                    .initial_entries = 6,
                                    .weights =
                                        {
                                            [ENEMY_ARCHER] = 20u,
                                            [ENEMY_LANTERN_FIRE] = 12u,
                                            [ENEMY_LANTERN_STORM] = 12u,
                                            [ENEMY_UMBRELLA] = 16u,
                                            [ENEMY_KAMAITACHI] = 12u,
                                            [ENEMY_STONE_ONI] = 10u,
                                            [ENEMY_INK_LEECH] = 10u,
                                            [ENEMY_OFUDA_FOX] = 8u,
                                            [ENEMY_SHADOW_DASHER] = 10u,
                                            [ENEMY_IRON_DIVER] = 10u,
                                        },
                                },
                            [2] =
                                {
                                    .quota = 34,
                                    .max_alive = 10,
                                    .spawn_interval = 0.65f,
                                    .initial =
                                        {
                                            {.def_id = ENEMY_ARCHER, .count = 2},
                                            {.def_id = ENEMY_LANTERN_FIRE, .count = 1},
                                            {.def_id = ENEMY_LANTERN_STORM, .count = 1},
                                            {.def_id = ENEMY_STONE_ONI, .count = 1},
                                            {.def_id = ENEMY_INK_LEECH, .count = 1},
                                            {.def_id = ENEMY_IRON_DIVER, .count = 1},
                                        },
                                    .initial_entries = 6,
                                    .weights =
                                        {
                                            [ENEMY_ARCHER] = 20u,
                                            [ENEMY_LANTERN_FIRE] = 12u,
                                            [ENEMY_LANTERN_STORM] = 12u,
                                            [ENEMY_UMBRELLA] = 16u,
                                            [ENEMY_KAMAITACHI] = 12u,
                                            [ENEMY_STONE_ONI] = 10u,
                                            [ENEMY_INK_LEECH] = 10u,
                                            [ENEMY_OFUDA_FOX] = 8u,
                                            [ENEMY_SHADOW_DASHER] = 10u,
                                            [ENEMY_IRON_DIVER] = 10u,
                                        },
                                },
                            [GAME_BOSS_WAVE_INDEX] =
                                {
                                    .quota = 0,
                                    .max_alive = 4,
                                    .spawn_interval = 2.4f,
                                    .initial =
                                        {
                                            {.def_id = ENEMY_BOSS_RYU, .count = 1},
                                        },
                                    .initial_entries = 1,
                                    .weights =
                                        {
                                            [ENEMY_ARCHER] = 20u,
                                            [ENEMY_LANTERN_FIRE] = 12u,
                                            [ENEMY_LANTERN_STORM] = 12u,
                                            [ENEMY_UMBRELLA] = 16u,
                                            [ENEMY_KAMAITACHI] = 12u,
                                            [ENEMY_STONE_ONI] = 10u,
                                            [ENEMY_INK_LEECH] = 10u,
                                            [ENEMY_OFUDA_FOX] = 8u,
                                            [ENEMY_SHADOW_DASHER] = 10u,
                                            [ENEMY_IRON_DIVER] = 8u,
                                        },
                                },
                        },
                },
};

static int32_t stage_act_index(int32_t act_index)
{
    return act_index < 0 ? 0 : (act_index % GAME_MAIN_ACT_COUNT);
}

static const ActDef *current_act_def(const GameState *g)
{
    return &k_act_defs[stage_act_index(g->run.act_index)];
}

static void clear_ryu_body(GameState *g)
{
    memset(&g->ryu_body, 0, sizeof g->ryu_body);
    g->ryu_body.head_id = (EntityId){ECS_INVALID_INDEX, 0};
    for (int32_t i = 0; i < GAME_RYU_ORB_COUNT; ++i) {
        g->ryu_body.orb_ids[i] = (EntityId){ECS_INVALID_INDEX, 0};
    }
    g->ryu_body.active_orb_slot = -1;
    g->internal.ryu_ward_ping_cd = 0.0f;
}

static uint8_t clamp_reroll_lv(const RunConfig *cfg)
{
    const uint8_t max_lv = meta_upgrade_max_level(META_UPG_REROLLS);
    const uint8_t lv = cfg->meta_upgrade_lv[META_UPG_REROLLS];
    return lv > max_lv ? max_lv : lv;
}

static float rng_range_f(uint64_t *rng, float lo, float hi)
{
    return lo + (hi - lo) * ink_rng_f01(rng);
}

static int32_t per_type_cap(int32_t act_index, EnemyDefId def_id)
{
    int32_t base = 0;
    if (def_id == ENEMY_KAMAITACHI) {
        base = 2;
    } else if (def_id == ENEMY_STONE_ONI) {
        base = stage_act_index(act_index) >= 2 ? 2 : 1;
    } else if (def_id == ENEMY_INK_LEECH) {
        base = 2;
    } else if (def_id == ENEMY_OFUDA_FOX) {
        base = 1;
    } else if (def_id == ENEMY_SHADOW_DASHER) {
        base = stage_act_index(act_index) >= 2 ? 3 : 2;
    } else if (def_id == ENEMY_IRON_DIVER) {
        base = stage_act_index(act_index) >= 2 ? 2 : 1;
    } else {
        return 0;
    }
    int32_t loop_n = act_index / GAME_MAIN_ACT_COUNT;
    if (loop_n < 0) {
        loop_n = 0;
    } else if (loop_n > 3) {
        loop_n = 3;
    }
    return base + loop_n;
}

static bool spawn_pos_is_valid(const GameState *g, float x, float y)
{
    if (fluid_is_solid(&g->fluid, x, y)) {
        return false;
    }
    if (g->shrine_count > 0) {
        const float sdx = x - g->shrines[0].x;
        const float sdy = y - g->shrines[0].y;
        if (sdx * sdx + sdy * sdy < 200.0f * 200.0f) {
            return false;
        }
    }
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
        const float dx = tr->x - x;
        const float dy = tr->y - y;
        if (dx * dx + dy * dy < 88.0f * 88.0f) {
            return false;
        }
    }
    return true;
}

static bool scan_perimeter_for_valid_spawn(const GameState *g, int32_t start_side, float *out_x,
                                           float *out_y)
{
    static const int32_t k_step_px = 16;
    for (int32_t s = 0; s < 4; ++s) {
        const int32_t side = (start_side + s) & 3;
        if (side == 0 || side == 1) {
            const float x = side == 0 ? 76.0f : (float)INK_SCREEN_W - 76.0f;
            const int32_t y_max = INK_SCREEN_H - 115;
            for (int32_t y_px = 130; y_px <= y_max; y_px += k_step_px) {
                const float y = (float)y_px;
                if (spawn_pos_is_valid(g, x, y)) {
                    *out_x = x;
                    *out_y = y;
                    return true;
                }
            }
        } else {
            const float y = side == 2 ? 96.0f : (float)INK_SCREEN_H - 86.0f;
            const int32_t x_max = INK_SCREEN_W - 210;
            for (int32_t x_px = 210; x_px <= x_max; x_px += k_step_px) {
                const float x = (float)x_px;
                if (spawn_pos_is_valid(g, x, y)) {
                    *out_x = x;
                    *out_y = y;
                    return true;
                }
            }
        }
    }
    return false;
}

static bool pick_spawn_position(GameState *g, EnemyDefId def_id, int32_t edge_hint, float *out_x,
                                float *out_y)
{
    if (def_id == ENEMY_BOSS_TENGU) {
        *out_x = (float)INK_SCREEN_W * 0.5f;
        *out_y = 112.0f;
        return true;
    }
    if (def_id == ENEMY_BOSS_NUE) {
        *out_x = (float)INK_SCREEN_W * 0.5f;
        *out_y = 140.0f;
        return true;
    }
    if (def_id == ENEMY_BOSS_RYU) {
        *out_x = 260.0f;
        *out_y = 150.0f;
        return true;
    }
    int32_t last_side = edge_hint >= 0 ? (edge_hint & 3) : 0;
    for (int32_t tries = 0; tries < 10; ++tries) {
        const int32_t side = edge_hint >= 0 ? (edge_hint + tries) % 4
                                            : (int32_t)(ink_rng_next(&g->rng) % UINT64_C(4));
        last_side = side;
        float cand_x;
        float cand_y;
        if (side == 0) {
            cand_x = 76.0f;
            cand_y = rng_range_f(&g->rng, 130.0f, (float)INK_SCREEN_H - 115.0f);
        } else if (side == 1) {
            cand_x = (float)INK_SCREEN_W - 76.0f;
            cand_y = rng_range_f(&g->rng, 130.0f, (float)INK_SCREEN_H - 115.0f);
        } else if (side == 2) {
            cand_x = rng_range_f(&g->rng, 210.0f, (float)INK_SCREEN_W - 210.0f);
            cand_y = 96.0f;
        } else {
            cand_x = rng_range_f(&g->rng, 210.0f, (float)INK_SCREEN_W - 210.0f);
            cand_y = (float)INK_SCREEN_H - 86.0f;
        }
        if (spawn_pos_is_valid(g, cand_x, cand_y)) {
            *out_x = cand_x;
            *out_y = cand_y;
            return true;
        }
    }
    return scan_perimeter_for_valid_spawn(g, last_side, out_x, out_y);
}

static void record_enemy_intro(GameState *g, EnemyDefId def_id)
{
    const uint32_t bit = UINT32_C(1) << (unsigned)def_id;
    if ((g->internal.seen_enemies_mask & bit) == 0u) {
        g->internal.seen_enemies_mask |= bit;
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_ENEMY_INTRO,
                                     .value = (int32_t)def_id,
                                     .flags = 0,
                                 });
    }
}

static uint32_t roll_elite_flags(GameState *g, EnemyDefId def_id)
{
    const EnemyDef *def = enemy_def_get(def_id);
    uint32_t pool[4];
    int32_t pool_n = 0;
    if (def != NULL && def->mass_tier != MASS_TURRET) {
        pool[pool_n++] = ELITE_RIGID;
    }
    pool[pool_n++] = ELITE_INK_REPEL;
    pool[pool_n++] = ELITE_FIREPROOF;
    pool[pool_n++] = ELITE_STORMPROOF;

    const int32_t mut_count =
        (g->run.act_index >= 2 && (ink_rng_next(&g->rng) & UINT64_C(1)) != 0u) ? 2 : 1;

    uint32_t picked = 0u;
    for (int32_t attempt = 0; attempt < 8; ++attempt) {
        const int32_t i0 = (int32_t)(ink_rng_next(&g->rng) % (uint64_t)pool_n);
        picked = pool[i0];
        if (mut_count == 2 && pool_n >= 2) {
            int32_t i1 = (int32_t)(ink_rng_next(&g->rng) % (uint64_t)(pool_n - 1));
            if (i1 >= i0) {
                ++i1;
            }
            picked |= pool[i1];
        }
        if (picked != g->internal.last_elite_flags) {
            return picked;
        }
    }

    /* Deterministic fallback if random attempts collided with last_elite_flags. */
    for (int32_t i = 0; i < pool_n; ++i) {
        if (mut_count == 1) {
            if (pool[i] != g->internal.last_elite_flags) {
                return pool[i];
            }
        } else {
            for (int32_t j = i + 1; j < pool_n; ++j) {
                const uint32_t combo = pool[i] | pool[j];
                if (combo != g->internal.last_elite_flags) {
                    return combo;
                }
            }
        }
    }
    return picked;
}

static EntityId spawn_wave_enemy(GameState *g, EnemyDefId def_id, int32_t edge_hint)
{
    float x = 0.0f;
    float y = 0.0f;
    if (!pick_spawn_position(g, def_id, edge_hint, &x, &y)) {
        return (EntityId){ECS_INVALID_INDEX, 0};
    }
    const EntityId id = enemy_spawn(g, def_id, x, y);
    if (id.index == ECS_INVALID_INDEX) {
        return id;
    }
    record_enemy_intro(g, def_id);
    if (game_is_boss_enemy(def_id)) {
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_BOSS_ENTER,
                                     .x = x,
                                     .y = y,
                                     .value = (int32_t)def_id,
                                     .flags = 0,
                                 });
    }
    return id;
}

static float effective_spawn_interval(const GameState *g, float base_interval, bool is_boss_wave)
{
    const int32_t loop_n = enemy_endless_loop_n(g);
    float scaled = base_interval;
    if (loop_n > 0) {
        const float floor_s = is_boss_wave ? 0.85f : 0.28f;
        scaled = fmaxf(floor_s, base_interval * powf(0.82f, (float)loop_n));
    }
    const float mul =
        g->internal.mods.spawn_interval_mul > 0.0f ? g->internal.mods.spawn_interval_mul : 1.0f;
    const float eff = scaled * mul;
    const float min_floor = is_boss_wave ? 0.60f : 0.22f;
    return eff < min_floor ? min_floor : eff;
}

static EnemyDefId pick_intruder_boss_def(const GameState *g, bool is_boss_wave)
{
    const int32_t stage_act = stage_act_index(g->run.act_index);
    const int32_t loop_n = enemy_endless_loop_n(g);
    const int32_t nth = g->internal.wave_intruders_spawned;
    if (is_boss_wave) {
        if (stage_act == 0) {
            return ENEMY_BOSS_NUE;
        }
        if (stage_act == 1) {
            return ENEMY_BOSS_TENGU;
        }
        return (loop_n & 1) == 1 ? ENEMY_BOSS_TENGU : ENEMY_BOSS_NUE;
    }
    EnemyDefId first_def = ENEMY_BOSS_NUE;
    if (stage_act == 0) {
        first_def = ENEMY_BOSS_NUE;
    } else if (stage_act == 1) {
        first_def = ENEMY_BOSS_TENGU;
    } else {
        first_def = ((loop_n + g->run.wave_index) & 1) == 0 ? ENEMY_BOSS_TENGU : ENEMY_BOSS_NUE;
    }
    if (nth > 0) {
        return first_def == ENEMY_BOSS_TENGU ? ENEMY_BOSS_NUE : ENEMY_BOSS_TENGU;
    }
    return first_def;
}

EntityId waves_spawn_intruder_boss(GameState *g, bool is_boss_wave)
{
    const EntityId invalid = {ECS_INVALID_INDEX, 0};
    if (g == NULL || enemy_endless_loop_n(g) <= 0) {
        return invalid;
    }
    if (g->internal.intruder_boss_id.index != ECS_INVALID_INDEX &&
        ecs_is_alive(&g->ecs, g->internal.intruder_boss_id)) {
        return invalid;
    }
    if (is_boss_wave && g->internal.boss_wave_intruder_spawned) {
        return invalid;
    }

    const EnemyDefId chosen = pick_intruder_boss_def(g, is_boss_wave);
    bool spawn_left =
        ((g->run.act_index + g->run.wave_index + g->internal.wave_intruders_spawned) & 1) == 0;
    if (g->run.boss_id.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, g->run.boss_id)) {
        const TransformComp *btr = game_transform(g, g->run.boss_id);
        if (btr != NULL) {
            spawn_left = btr->x >= (float)INK_SCREEN_W * 0.5f;
        }
    }
    const float sx_pos = (chosen == ENEMY_BOSS_TENGU)
                             ? (spawn_left ? 260.0f : (float)INK_SCREEN_W - 260.0f)
                             : (spawn_left ? 220.0f : (float)INK_SCREEN_W - 220.0f);
    const float sy_pos = (chosen == ENEMY_BOSS_TENGU) ? 120.0f : 170.0f;

    /* Preserve main boss tracking fields while enemy_spawn runs the boss spawn hook. */
    const EntityId saved_boss_id = g->run.boss_id;
    const float saved_last_x = g->internal.last_boss_x;
    const float saved_last_y = g->internal.last_boss_y;
    const BossTelegraphCue saved_cue = g->internal.boss_telegraph_cue;

    const EntityId id = enemy_spawn(g, chosen, sx_pos, sy_pos);

    g->run.boss_id = saved_boss_id;
    g->internal.last_boss_x = saved_last_x;
    g->internal.last_boss_y = saved_last_y;
    g->internal.boss_telegraph_cue = saved_cue;

    if (id.index == ECS_INVALID_INDEX) {
        return invalid;
    }

    EnemyComp *en = game_enemy_mut(g, id);
    HealthComp *hp = game_health_mut(g, id);
    if (en != NULL) {
        en->elite_flags |= ENEMY_FLAG_INTRUDER_BOSS;
    }
    if (hp != NULL) {
        const float hp_frac = is_boss_wave ? 0.45f : 0.50f;
        const int32_t scaled_hp = (int32_t)floorf((float)hp->max_hp * hp_frac + 0.5f);
        hp->max_hp = scaled_hp > 1 ? scaled_hp : 1;
        hp->hp = hp->max_hp;
    }

    g->internal.intruder_boss_id = id;
    if (is_boss_wave) {
        g->internal.boss_wave_intruder_spawned = true;
    } else {
        ++g->internal.wave_intruders_spawned;
    }

    record_enemy_intro(g, chosen);
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_ENTER,
                                 .x = sx_pos,
                                 .y = sy_pos,
                                 .value = (int32_t)chosen,
                                 .flags = EVF_BOSS_INTRUDER,
                             });
    return id;
}

int32_t waves_count_alive_escorts(const GameState *g)
{
    if (g == NULL) {
        return 0;
    }
    int32_t escorts = 0;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        const EnemyComp *en = game_enemy(g, id);
        if (tr != NULL && en != NULL && !tr->dissolving && !game_is_boss_enemy(en->def_id) &&
            !game_is_boss_part(en->def_id)) {
            ++escorts;
        }
    }
    return escorts;
}

EntityId waves_spawn_summoned_escort(GameState *g, EnemyDefId def_id, float x, float y)
{
    const EntityId invalid = {ECS_INVALID_INDEX, 0};
    if (g == NULL || game_is_boss_enemy(def_id) || game_is_boss_part(def_id)) {
        return invalid;
    }
    const int32_t max_escorts = 4 + g->internal.mods.max_alive_add;
    if (waves_count_alive_escorts(g) >= max_escorts) {
        return invalid;
    }
    const EntityId id = enemy_spawn(g, def_id, x, y);
    if (id.index == ECS_INVALID_INDEX) {
        return invalid;
    }
    EnemyComp *en = game_enemy_mut(g, id);
    if (en != NULL) {
        en->elite_flags |= ENEMY_FLAG_SUMMONED;
    }
    record_enemy_intro(g, def_id);
    return id;
}

static void clear_transient_field_state(GameState *g)
{
    memset(g->internal.cyclones, 0, sizeof g->internal.cyclones);
    memset(g->internal.maelstrom_bind_t, 0, sizeof g->internal.maelstrom_bind_t);
    memset(g->internal.maelstrom_hit_cd, 0, sizeof g->internal.maelstrom_hit_cd);
    g->internal.wind_telegraph_t = 0.0f;
    g->internal.wind_active_t = 0.0f;
    g->internal.thunderburst_hitstop_cd = 0.0f;
    g->internal.stroke_active = false;
    g->internal.stroke_x0 = 0.0f;
    g->internal.stroke_y0 = 0.0f;
    g->internal.stroke_x1 = 0.0f;
    g->internal.stroke_y1 = 0.0f;
    g->internal.stroke_rad_px = 0.0f;
    g->internal.ink_regen_pause_t = 0.0f;
    g->internal.cyclone_pair_t = 0.0f;
    g->internal.cyclone_pair_spin = 0;
    if (stage_act_index(g->run.act_index) == 2) {
        g->internal.wind_timer = 12.0f - 1.5f;
    }
}

void waves_prepare_act(GameState *g)
{
    if (g == NULL) {
        return;
    }
    nurikabe_lower_all_walls(g);
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        if (ecs_has_mask(&g->ecs, id, COMP_ENEMY) || ecs_has_mask(&g->ecs, id, COMP_PROJ) ||
            ecs_has_mask(&g->ecs, id, COMP_INK_ORB) || ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);

    g->run.boss_id = (EntityId){ECS_INVALID_INDEX, 0};
    g->internal.intruder_boss_id = (EntityId){ECS_INVALID_INDEX, 0};
    g->internal.wave_intruders_spawned = 0;
    g->internal.boss_wave_intruder_spawned = false;
    g->internal.boss_deflect_hitstop_cd = 0.0f;
    clear_ryu_body(g);
    g->hitstop_t = 0.0f;
    g->pending_impulse_count = 0;
    g->internal.boss_vortex_t = 0.0f;
    g->internal.ryu_coil_t = 0.0f;
    g->internal.ryu_coil_angle = 0.0f;
    g->internal.ryu_coil_active = false;
    g->internal.ryu_ward_ping_cd = 0.0f;
    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
    g->internal.nue_trail_t[0] = 0.0f;
    g->internal.nue_trail_t[1] = 0.0f;
    clear_transient_field_state(g);

    fluid_reset(&g->fluid);
    stage_gimmicks_setup_act(g, g->run.act_index);
    g->run.rerolls_left = 1 + (int32_t)clamp_reroll_lv(&g->config);
    g->internal.act_prepared = true;
}

void waves_start_wave(GameState *g, int32_t wave_index)
{
    if (g == NULL || wave_index < 0 || wave_index > GAME_BOSS_WAVE_INDEX) {
        return;
    }
    const WaveDef *wdef = &current_act_def(g)->waves[wave_index];
    nurikabe_lower_all_walls(g);

    /* Clear leftover enemies, projectiles, and non-pillar gimmicks before starting cleanly. */
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        if (ecs_has_mask(&g->ecs, id, COMP_ENEMY) || ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
            ecs_destroy(&g->ecs, id);
        } else if (ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            const GimmickComp *gim = game_gimmick(g, id);
            if (gim != NULL && gim->kind != (int32_t)GIMMICK_SPIRIT_PILLAR) {
                ecs_destroy(&g->ecs, id);
            }
        }
    }
    ecs_flush_destroy(&g->ecs);

    const int32_t loop_n = enemy_endless_loop_n(g);
    difficulty_recompute(g);
    g->run.stats.shrine_damage_wave = 0;
    g->run.wave_index = wave_index;
    g->run.wave_kills = 0;
    g->run.wave_quota = wave_index < GAME_BOSS_WAVE_INDEX
                            ? (wdef->quota + 5 * loop_n + 2 * wave_index * loop_n)
                            : wdef->quota;
    g->run.boss_id = (EntityId){ECS_INVALID_INDEX, 0};
    g->internal.intruder_boss_id = (EntityId){ECS_INVALID_INDEX, 0};
    g->internal.wave_intruders_spawned = 0;
    g->internal.boss_wave_intruder_spawned = false;
    g->internal.boss_deflect_hitstop_cd = 0.0f;
    clear_ryu_body(g);
    g->hitstop_t = 0.0f;
    g->pending_impulse_count = 0;
    g->phase = RUN_PHASE_PLAYING;
    g->phase_t = 0.0f;
    g->internal.spawn_cd =
        effective_spawn_interval(g, wdef->spawn_interval, wave_index == GAME_BOSS_WAVE_INDEX);
    g->internal.boss_vortex_t = 0.0f;
    g->internal.wave_elites_spawned = 0;
    g->internal.last_elite_flags = 0u;
    g->internal.nue_trail_t[0] = 0.0f;
    g->internal.nue_trail_t[1] = 0.0f;
    g->internal.ryu_coil_t = 0.0f;
    g->internal.ryu_coil_angle = 0.0f;
    g->internal.ryu_coil_active = false;
    g->internal.ryu_ward_ping_cd = 0.0f;
    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
    clear_transient_field_state(g);

    g->player.ink = g->player.ink_max;
    g->player.dry = false;
    g->player.cyclone_cd = 0.0f;
    g->player.cyclone_ccw_cd = 0.0f;

    int32_t edge = 0;
    for (int32_t e = 0; e < wdef->initial_entries; ++e) {
        const RosterEntry *entry = &wdef->initial[e];
        for (int32_t c = 0; c < entry->count; ++c) {
            (void)spawn_wave_enemy(g, entry->def_id, edge);
            edge = (edge + 1) % 4;
        }
    }
}

void waves_step_spawns(GameState *g)
{
    if (g == NULL || g->run.wave_index < 0 || g->run.wave_index > GAME_BOSS_WAVE_INDEX ||
        game_wave_goal_met(g)) {
        return;
    }
    const bool is_boss_wave = g->run.wave_index == GAME_BOSS_WAVE_INDEX;
    const int32_t loop_n = enemy_endless_loop_n(g);

    /* Endless normal-wave Intruder Boss triggers (evaluated every tick before spawn_cd). */
    if (!is_boss_wave && loop_n >= 1 && g->run.wave_quota > 0) {
        const bool intruder_alive = g->internal.intruder_boss_id.index != ECS_INVALID_INDEX &&
                                    ecs_is_alive(&g->ecs, g->internal.intruder_boss_id);
        if (!intruder_alive) {
            if (g->internal.wave_intruders_spawned == 0) {
                const bool eligible_wave = (loop_n == 1 && g->run.wave_index >= 1) || (loop_n >= 2);
                if (eligible_wave && g->run.wave_kills * 5 >= g->run.wave_quota * 2) {
                    (void)waves_spawn_intruder_boss(g, false);
                }
            } else if (g->internal.wave_intruders_spawned == 1 && loop_n >= 3 &&
                       g->run.wave_index == 2 && g->run.wave_kills * 4 >= g->run.wave_quota * 3) {
                (void)waves_spawn_intruder_boss(g, false);
            }
        }
    }

    const WaveDef *wdef = &current_act_def(g)->waves[g->run.wave_index];
    g->internal.spawn_cd -= INK_FIXED_DT;
    if (g->internal.spawn_cd > 1e-4f) {
        return;
    }
    g->internal.spawn_cd = effective_spawn_interval(g, wdef->spawn_interval, is_boss_wave);

    int32_t alive_count = 0;
    int32_t alive_elites = 0;
    int32_t type_counts[ENEMY_DEF_COUNT] = {0};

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
        if ((unsigned)en->def_id < (unsigned)ENEMY_DEF_COUNT) {
            ++type_counts[en->def_id];
        }
        if (en->is_elite) {
            ++alive_elites;
        }
        const bool is_intruder = (en->elite_flags & ENEMY_FLAG_INTRUDER_BOSS) != 0u;
        if (!is_intruder && !game_is_boss_part(en->def_id) &&
            (!is_boss_wave || !game_is_boss_enemy(en->def_id))) {
            ++alive_count;
        }
    }
    const int32_t endless_alive_bonus =
        loop_n > 0
            ? (is_boss_wave ? (loop_n < 6 ? loop_n : 6) : (2 * loop_n < 10 ? 2 * loop_n : 10))
            : 0;
    const int32_t max_alive =
        wdef->max_alive + endless_alive_bonus + g->internal.mods.max_alive_add;
    if (alive_count >= max_alive) {
        return;
    }

    uint64_t total_w = 0;
    uint32_t eff_weights[ENEMY_DEF_COUNT] = {0};
    for (int32_t i = 0; i < (int32_t)ENEMY_DEF_COUNT; ++i) {
        if (wdef->weights[i] == 0u) {
            continue;
        }
        const int32_t cap = per_type_cap(g->run.act_index, (EnemyDefId)i);
        if (cap > 0 && type_counts[i] >= cap) {
            continue;
        }
        eff_weights[i] = wdef->weights[i];
        total_w += eff_weights[i];
    }
    if (total_w == 0) {
        return;
    }

    const uint64_t roll = ink_rng_next(&g->rng) % total_w;
    uint64_t acc = 0;
    EnemyDefId chosen = ENEMY_ARCHER;
    for (int32_t i = 0; i < (int32_t)ENEMY_DEF_COUNT; ++i) {
        acc += eff_weights[i];
        if (roll < acc && eff_weights[i] > 0u) {
            chosen = (EnemyDefId)i;
            break;
        }
    }

    const EntityId spawned = spawn_wave_enemy(g, chosen, -1);
    if (spawned.index == ECS_INVALID_INDEX) {
        return;
    }

    /* Elite mutation roll: normal waves only, excluding Ofuda Fox; endless scales +10n% (cap 55%).
     */
    if (!is_boss_wave && chosen != ENEMY_OFUDA_FOX) {
        const int32_t stage_act = stage_act_index(g->run.act_index);
        const float base_prob = stage_act == 0 ? 0.0f : (stage_act == 1 ? 0.08f : 0.12f);
        const float prob = loop_n > 0 ? fminf(0.55f, base_prob + 0.10f * (float)loop_n) : base_prob;
        if (prob > 0.0f) {
            const int32_t base_conc = stage_act == 2 ? 2 : 1;
            const int32_t base_wave = stage_act == 2 ? 3 : 2;
            const int32_t max_concurrent =
                loop_n > 0 ? ((base_conc + loop_n) < 6 ? (base_conc + loop_n) : 6) : base_conc;
            const int32_t max_per_wave =
                loop_n > 0 ? ((base_wave + loop_n) < 6 ? (base_wave + loop_n) : 6) : base_wave;
            if (alive_elites < max_concurrent && g->internal.wave_elites_spawned < max_per_wave &&
                ink_rng_f01(&g->rng) < prob) {
                const uint32_t flags = roll_elite_flags(g, chosen);
                enemy_apply_elite(g, spawned, flags);
                ++g->internal.wave_elites_spawned;
                g->internal.last_elite_flags = flags & ELITE_ALL_MASK;
            }
        }
    }
}
