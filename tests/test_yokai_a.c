#include "combat/damage.h"
#include "core.h"
#include "enemies/enemy_defs.h"
#include "game.h"
#include "test_shard.h"
#include "unity.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define SHRINE_X ((float)INK_SCREEN_W * 0.5f)
#define SHRINE_Y ((float)INK_SCREEN_H * 0.5f)

void setUp(void) {}

void tearDown(void) {}

/* A playing field with the act's terrain, no enemies and no reinforcements. */
static GameState *empty_field(int32_t act_index, uint64_t seed)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, seed);
    GameState *g = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(g);
    game_debug_start_act(g, act_index);
    game_debug_start_wave(g, 0);
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (ecs_has_mask(&g->ecs, id, COMP_ENEMY)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);
    fluid_reset(&g->fluid);
    /* What the wave itself drew must not change what these yokai do. */
    g->rng = seed;
    g->internal.spawn_cd = 9999.0f;
    g->run.wave_quota = 1000;
    g->event_count = 0;
    return g;
}

static int32_t count_alive(const GameState *g, EnemyDefId def_id)
{
    int32_t n = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EnemyComp *en = game_enemy(g, ecs_entity_at(&g->ecs, i));
        n += en != NULL && en->def_id == def_id ? 1 : 0;
    }
    return n;
}

/* Slot numbers are not stable across acts: stage props such as the bamboo spouts take the first
 * ones, so souls are looked up by order instead. */
static EntityId nth_soul(const GameState *g, int32_t nth)
{
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const EnemyComp *en = game_enemy(g, id);
        if (en != NULL && en->def_id == ENEMY_HITODAMA && nth-- == 0) {
            return id;
        }
    }
    return (EntityId){ECS_INVALID_INDEX, 0};
}

static int32_t count_orbs(const GameState *g)
{
    int32_t n = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        n += game_orb(g, ecs_entity_at(&g->ecs, i)) != NULL ? 1 : 0;
    }
    return n;
}

static int32_t count_events(const GameState *g, GameEventType type, int32_t value)
{
    int32_t n = 0;
    for (int32_t i = 0; i < g->event_count; ++i) {
        n += g->events[i].type == type && (value < 0 || g->events[i].value == value) ? 1 : 0;
    }
    return n;
}

static float dist_to_shrine(const TransformComp *tr)
{
    return hypotf(tr->x - SHRINE_X, tr->y - SHRINE_Y);
}

static void step_n(GameState *g, int32_t ticks)
{
    for (int32_t t = 0; t < ticks; ++t) {
        game_step(g, NULL, NULL);
    }
}

static void stroke(GameState *g, float x0, float y0, float x1, float y1, float speed_px_s)
{
    const float len = hypotf(x1 - x0, y1 - y0);
    const int32_t ticks = (int32_t)ceilf(len / (speed_px_s * INK_FIXED_DT));
    for (int32_t t = 0; t < ticks; ++t) {
        const float a = (float)t / (float)ticks;
        const float b = (float)(t + 1) / (float)ticks;
        const BrushInput in = {
            .pmx = x0 + (x1 - x0) * a,
            .pmy = y0 + (y1 - y0) * a,
            .mx = x0 + (x1 - x0) * b,
            .my = y0 + (y1 - y0) * b,
            .paint = true,
        };
        game_step(g, &in, NULL);
    }
}

static void cast_gale_at(GameState *g, float x, float y, float dir_x, float dir_y)
{
    g->player.aim_x = dir_x;
    g->player.aim_y = dir_y;
    const BrushInput in = {.pmx = x, .pmy = y, .mx = x, .my = y, .gale = true};
    game_step(g, &in, NULL);
}

static bool all_enemies_clear_of_solids(const GameState *g)
{
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const TransformComp *tr = game_transform(g, id);
        if (tr != NULL && game_enemy(g, id) != NULL &&
            (!isfinite(tr->x) || !isfinite(tr->y) || fluid_is_solid(&g->fluid, tr->x, tr->y))) {
            return false;
        }
    }
    return true;
}

/* ---- Hitodama ---------------------------------------------------------------------------- */

static void test_river_spawn_is_capped_and_rejects_bad_sources(void)
{
    GameState *g = empty_field(1, 1);
    TEST_ASSERT_EQUAL_INT32(0, hitodama_spawn_river(NULL, 76.0f, 300.0f, 1.0f, 0.0f, 8));
    TEST_ASSERT_EQUAL_INT32(0, hitodama_spawn_river(g, 76.0f, 300.0f, 1.0f, 0.0f, 0));
    TEST_ASSERT_EQUAL_INT32(0, hitodama_spawn_river(g, NAN, 300.0f, 1.0f, 0.0f, 8));
    TEST_ASSERT_EQUAL_INT32(0, hitodama_spawn_river(g, 340.0f, 190.0f, 1.0f, 0.0f, 8));
    TEST_ASSERT_EQUAL_INT32(0, count_alive(g, ENEMY_HITODAMA));

    TEST_ASSERT_EQUAL_INT32(HITODAMA_RIVER_MAX,
                            hitodama_spawn_river(g, 76.0f, 300.0f, 0.0f, 0.0f, 99));
    TEST_ASSERT_EQUAL_INT32(HITODAMA_RIVER_MAX, count_alive(g, ENEMY_HITODAMA));
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EnemyComp *en = game_enemy(g, ecs_entity_at(&g->ecs, i));
        if (en != NULL) {
            TEST_ASSERT_TRUE((en->elite_flags & ENEMY_FLAG_NO_QUOTA) != 0u);
            TEST_ASSERT_EQUAL_INT32(0, en->charge_shots);
        }
    }
    game_destroy(g);
}

static void test_river_flows_as_a_winding_unbroken_line(void)
{
    GameState *g = empty_field(0, 7);
    const float x0 = 76.0f;
    const float y0 = 360.0f;
    TEST_ASSERT_EQUAL_INT32(10, hitodama_spawn_river(g, x0, y0, 1.0f, 0.0f, 10));
    EntityId souls[10];
    for (int32_t i = 0; i < 10; ++i) {
        souls[i] = nth_soul(g, i);
    }
    float sway = 0.0f;
    for (int32_t t = 0; t < 270; ++t) {
        game_step(g, NULL, NULL);
        const TransformComp *lead = game_transform(g, souls[0]);
        TEST_ASSERT_NOT_NULL(lead);
        sway = fmaxf(sway, fabsf(lead->y - y0));
    }
    TEST_ASSERT_TRUE(sway > 18.0f);
    for (int32_t i = 1; i < 10; ++i) {
        const TransformComp *a = game_transform(g, souls[i - 1]);
        const TransformComp *b = game_transform(g, souls[i]);
        TEST_ASSERT_NOT_NULL(a);
        TEST_ASSERT_NOT_NULL(b);
        const float gap = hypotf(a->x - b->x, a->y - b->y);
        TEST_ASSERT_TRUE(gap > 6.0f && gap < 44.0f);
    }
    game_destroy(g);
}

static void test_queued_souls_cannot_be_hit_at_the_source(void)
{
    GameState *g = empty_field(0, 3);
    TEST_ASSERT_EQUAL_INT32(8, hitodama_spawn_river(g, 200.0f, 200.0f, 1.0f, 0.0f, 8));
    step_n(g, 2);
    TEST_ASSERT_EQUAL_INT32(0, g->run.kills);
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const EnemyComp *en = game_enemy(g, id);
        if (en != NULL && en->ai_state == HITODAMA_EMERGE) {
            TEST_ASSERT_EQUAL_INT32(0, combat_apply_damage(g, id, 500, DMG_PHYSICAL, 0.0f, 0.0f));
        }
    }
    TEST_ASSERT_EQUAL_INT32(8, count_alive(g, ENEMY_HITODAMA));
    game_destroy(g);
}

static void test_losing_the_leader_does_not_break_the_river(void)
{
    GameState *g = empty_field(0, 11);
    TEST_ASSERT_EQUAL_INT32(9, hitodama_spawn_river(g, 1204.0f, 220.0f, -1.0f, 0.2f, 9));
    const EntityId lead = nth_soul(g, 0);
    const EntityId middle = nth_soul(g, 4);
    step_n(g, 170);
    TEST_ASSERT_TRUE(combat_apply_damage(g, lead, 1, DMG_PHYSICAL, 0.0f, 0.0f) > 0);
    TEST_ASSERT_TRUE(combat_apply_damage(g, middle, 1, DMG_PHYSICAL, 0.0f, 0.0f) > 0);
    int32_t arrived = 0;
    for (int32_t t = 0; t < 1200 && count_alive(g, ENEMY_HITODAMA) > 0; ++t) {
        game_step(g, NULL, NULL);
        arrived += count_events(g, EV_PURIFY, ENEMY_HITODAMA) + count_events(g, EV_SHRINE_HIT, -1);
    }
    TEST_ASSERT_EQUAL_INT32(0, count_alive(g, ENEMY_HITODAMA));
    TEST_ASSERT_EQUAL_INT32(7, arrived);
    game_destroy(g);
}

static void run_full_river_untouched(int32_t act_index)
{
    static const float k_sources[3][2] = {{76.0f, 190.0f}, {900.0f, 634.0f}, {640.0f, 96.0f}};
    for (int32_t k = 0; k < 3; ++k) {
        GameState *g = empty_field(act_index, 40u + (uint64_t)k);
        const float x = k_sources[k][0];
        const float y = k_sources[k][1];
        TEST_ASSERT_EQUAL_INT32(12, hitodama_spawn_river(g, x, y, SHRINE_X - x, SHRINE_Y - y, 12));
        const int32_t hp0 = g->shrines[0].hp;
        int32_t first_hit = -1;
        for (int32_t t = 0; t < 1500 && count_alive(g, ENEMY_HITODAMA) > 0; ++t) {
            game_step(g, NULL, NULL);
            TEST_ASSERT_TRUE(all_enemies_clear_of_solids(g));
            if (first_hit < 0 && g->shrines[0].hp < hp0) {
                first_hit = t;
            }
        }
        TEST_ASSERT_EQUAL_INT32(0, count_alive(g, ENEMY_HITODAMA));
        /* The nearest source lies 264px away; the slowest-weaving river still needs 3.8s. */
        TEST_ASSERT_TRUE(first_hit > 38 * INK_TICK_HZ / 10);
        TEST_ASSERT_TRUE(hp0 - g->shrines[0].hp >= 1);
        TEST_ASSERT_TRUE(hp0 - g->shrines[0].hp <= 3);
        TEST_ASSERT_EQUAL_INT(RUN_PHASE_PLAYING, g->phase);
        game_destroy(g);
    }
}

static void test_full_river_costs_at_most_three_hp_act1(void) { run_full_river_untouched(0); }

static void test_full_river_passes_the_act2_pillars(void) { run_full_river_untouched(1); }

static void test_full_river_passes_the_act3_pillars(void) { run_full_river_untouched(2); }

static void test_soul_bite_does_not_shield_the_shrine_from_other_threats(void)
{
    GameState *g = empty_field(0, 5);
    (void)game_debug_spawn_enemy(g, ENEMY_HITODAMA, SHRINE_X + 50.0f, SHRINE_Y);
    const int32_t hp0 = g->shrines[0].hp;
    for (int32_t t = 0; t < 120 && g->shrines[0].hp == hp0; ++t) {
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_EQUAL_INT32(hp0 - 1, g->shrines[0].hp);
    TEST_ASSERT_TRUE(g->shrines[0].invuln_t < 1.0f);
    game_destroy(g);
}

static void test_firm_stroke_mows_souls_and_slow_brush_only_carries_them(void)
{
    static const float k_speed[2] = {260.0f, 1100.0f};
    int32_t kills[2] = {0, 0};
    float drift = 0.0f;
    for (int32_t k = 0; k < 2; ++k) {
        GameState *g = empty_field(0, 21);
        g->run.wave_kills = 0;
        TEST_ASSERT_EQUAL_INT32(10, hitodama_spawn_river(g, 76.0f, 360.0f, 1.0f, 0.0f, 10));
        step_n(g, 240);
        const EntityId near_lead = nth_soul(g, 2);
        const TransformComp *a = game_transform(g, near_lead);
        const TransformComp *b = game_transform(g, nth_soul(g, 8));
        TEST_ASSERT_NOT_NULL(a);
        TEST_ASSERT_NOT_NULL(b);
        const float ay = a->y;
        stroke(g, a->x, a->y - 40.0f, b->x, b->y, k_speed[k]);
        if (k == 0) {
            const TransformComp *after = game_transform(g, near_lead);
            TEST_ASSERT_NOT_NULL(after);
            drift = fabsf(after->y - ay);
        }
        kills[k] = g->run.kills;
        TEST_ASSERT_EQUAL_INT32(0, g->run.wave_kills);
        if (k == 1) {
            TEST_ASSERT_TRUE(g->run.max_chain >= kills[1]);
        }
        game_destroy(g);
    }
    TEST_ASSERT_TRUE(kills[0] <= 1);
    TEST_ASSERT_TRUE(drift > 4.0f);
    TEST_ASSERT_TRUE(kills[1] >= 5);
}

static void test_gale_and_a_single_burn_tick_kill_souls_even_deep_in_endless(void)
{
    GameState *g = empty_field(0, 9);
    g->run.act_index = 3 * 60;
    const EntityId burning = game_debug_spawn_enemy(g, ENEMY_HITODAMA, 300.0f, 200.0f);
    static const float k_fire[FLUID_MAX_CHANNELS] = {0.0f, 1.2f, 0.0f, 0.0f};
    for (int32_t t = 0; t < 30 && ecs_is_alive(&g->ecs, burning); ++t) {
        const TransformComp *tr = game_transform(g, burning);
        fluid_splat(&g->fluid, tr->x, tr->y, 5.0f, 0.0f, 0.0f, k_fire);
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, burning));

    const int32_t before = g->run.kills;
    const int32_t slams = g->run.stats.slam_kills;
    for (int32_t i = 0; i < 4; ++i) {
        (void)game_debug_spawn_enemy(g, ENEMY_HITODAMA, 950.0f + 22.0f * (float)i, 560.0f);
    }
    cast_gale_at(g, 880.0f, 560.0f, 1.0f, 0.0f);
    step_n(g, 6);
    TEST_ASSERT_EQUAL_INT32(before + 4, g->run.kills);
    TEST_ASSERT_EQUAL_INT32(slams, g->run.stats.slam_kills);
    game_destroy(g);
}

/* ---- Horoku ------------------------------------------------------------------------------ */

static void test_ignored_bomb_warns_for_two_seconds_then_costs_two_hp(void)
{
    static const int32_t k_acts[3] = {0, 2, 9};
    for (int32_t k = 0; k < 3; ++k) {
        GameState *g = empty_field(k_acts[k], 60u + (uint64_t)k);
        const EntityId id = game_debug_spawn_enemy(g, ENEMY_HOROKU, 90.0f, 280.0f);
        const int32_t hp0 = g->shrines[0].hp;
        int32_t lit_at = -1;
        int32_t blast_at = -1;
        float prev = 0.0f;
        for (int32_t t = 0; t < 900 && blast_at < 0; ++t) {
            game_step(g, NULL, NULL);
            const EnemyComp *en = game_enemy(g, id);
            if (en != NULL) {
                TEST_ASSERT_TRUE(en->windup >= prev && en->windup <= 1.0f);
                TEST_ASSERT_EQUAL_INT32(0, en->charge_shots);
                prev = en->windup;
                if (lit_at < 0 && en->ai_state == HOROKU_LIT) {
                    lit_at = t;
                }
            }
            if (count_events(g, EV_BLAST, 110) > 0) {
                blast_at = t;
            }
        }
        TEST_ASSERT_TRUE(lit_at >= 0);
        TEST_ASSERT_TRUE(blast_at - lit_at >= (int32_t)(1.9f * (float)INK_TICK_HZ));
        TEST_ASSERT_EQUAL_INT32(hp0 - 2, g->shrines[0].hp);
        TEST_ASSERT_EQUAL_INT32(0, g->run.kills);
        TEST_ASSERT_EQUAL_INT32(0, count_alive(g, ENEMY_HOROKU));
        game_destroy(g);
    }
}

static EntityId spawn_lit_bomb(GameState *g, float x, float y, float fuse_s)
{
    const EntityId id = game_debug_spawn_enemy(g, ENEMY_HOROKU, x, y);
    EnemyComp *en = game_enemy_mut(g, id);
    TEST_ASSERT_NOT_NULL(en);
    en->ai_state = HOROKU_LIT;
    en->fire_cd = fuse_s;
    return id;
}

static void test_fuse_end_blast_hits_the_crowd_hard_and_spares_the_shrine(void)
{
    GameState *g = empty_field(0, 2);
    (void)spawn_lit_bomb(g, SHRINE_X + 90.0f, SHRINE_Y, 0.05f);
    const EntityId light = game_debug_spawn_enemy(g, ENEMY_UMBRELLA, SHRINE_X + 160.0f, SHRINE_Y);
    const EntityId heavy =
        game_debug_spawn_enemy(g, ENEMY_STONE_ONI, SHRINE_X + 120.0f, SHRINE_Y + 80.0f);
    const EntityId outside = game_debug_spawn_enemy(g, ENEMY_UMBRELLA, SHRINE_X + 320.0f, SHRINE_Y);
    fluid_reset(&g->fluid);
    const int32_t hp0 = g->shrines[0].hp;
    const int32_t heavy_hp = game_health(g, heavy)->hp;
    int32_t blasts = 0;
    for (int32_t t = 0; t < 8 && blasts == 0; ++t) {
        game_step(g, NULL, NULL);
        blasts += count_events(g, EV_BLAST, 110);
    }
    TEST_ASSERT_EQUAL_INT32(1, blasts);
    TEST_ASSERT_EQUAL_INT32(hp0, g->shrines[0].hp);
    TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, light));
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, outside));
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, heavy));
    TEST_ASSERT_TRUE(game_health(g, heavy)->hp <= heavy_hp - 60);
    TEST_ASSERT_TRUE(game_status(g, heavy)->knockback_t > 0.5f);
    TEST_ASSERT_TRUE(game_velocity(g, heavy)->vy > 100.0f);
    TEST_ASSERT_TRUE(g->run.kills >= 2);
    TEST_ASSERT_TRUE(g->pending_impulse_count >= 1);
    game_destroy(g);
}

static void test_bomb_lights_on_a_hit_and_burns_three_seconds(void)
{
    GameState *g = empty_field(0, 6);
    const EntityId id = game_debug_spawn_enemy(g, ENEMY_HOROKU, 90.0f, 110.0f);
    fluid_reset(&g->fluid);
    step_n(g, 10);
    TEST_ASSERT_EQUAL_INT32(HOROKU_FRESH, game_enemy(g, id)->ai_state);
    TEST_ASSERT_EQUAL_INT32(5, combat_apply_damage(g, id, 5, DMG_PHYSICAL, 0.0f, 0.0f));
    TEST_ASSERT_EQUAL_INT32(HOROKU_LIT, game_enemy(g, id)->ai_state);
    int32_t ticks = 0;
    while (ecs_is_alive(&g->ecs, id) && ticks < 400) {
        game_step(g, NULL, NULL);
        ++ticks;
    }
    TEST_ASSERT_INT32_WITHIN(3, 3 * INK_TICK_HZ, ticks);
    TEST_ASSERT_EQUAL_INT32(g->shrines[0].max_hp, g->shrines[0].hp);
    game_destroy(g);
}

static void test_fire_shortens_the_fuse_unless_fireproof(void)
{
    int32_t ticks[3] = {0, 0, 0};
    for (int32_t k = 0; k < 3; ++k) {
        GameState *g = empty_field(0, 6);
        const EntityId id = spawn_lit_bomb(g, 200.0f, 150.0f, 3.0f);
        if (k == 2) {
            enemy_apply_elite(g, id, ELITE_FIREPROOF);
        }
        HealthComp *hp = game_health_mut(g, id);
        hp->max_hp = 1000;
        hp->hp = 1000;
        static const float k_fire[FLUID_MAX_CHANNELS] = {0.0f, 0.5f, 0.0f, 0.0f};
        while (ecs_is_alive(&g->ecs, id) && ticks[k] < 400) {
            const TransformComp *tr = game_transform(g, id);
            if (k > 0) {
                fluid_splat(&g->fluid, tr->x, tr->y, 5.0f, 0.0f, 0.0f, k_fire);
            }
            game_step(g, NULL, NULL);
            ++ticks[k];
        }
        game_destroy(g);
    }
    TEST_ASSERT_TRUE(ticks[1] * 2 < ticks[0]);
    TEST_ASSERT_TRUE(ticks[2] * 10 > ticks[0] * 9);
}

static void soak_until_wet(GameState *g, EntityId id)
{
    static const float k_ink[FLUID_MAX_CHANNELS] = {0.6f, 0.0f, 0.0f, 0.0f};
    for (int32_t t = 0; t < 60 && game_enemy(g, id)->ai_state != HOROKU_WET; ++t) {
        const TransformComp *tr = game_transform(g, id);
        fluid_splat(&g->fluid, tr->x, tr->y, 6.0f, 0.0f, 0.0f, k_ink);
        game_step(g, NULL, NULL);
        TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, id));
    }
    TEST_ASSERT_EQUAL_INT32(HOROKU_WET, game_enemy(g, id)->ai_state);
}

static void test_ink_pool_snuffs_the_fuse_but_it_relights_with_a_warning(void)
{
    GameState *g = empty_field(0, 4);
    const EntityId id = spawn_lit_bomb(g, 250.0f, 200.0f, 0.8f);
    soak_until_wet(g, id);
    const float kept = game_enemy(g, id)->fire_cd;
    step_n(g, 20);
    TEST_ASSERT_EQUAL_INT32(HOROKU_WET, game_enemy(g, id)->ai_state);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, kept, game_enemy(g, id)->fire_cd);
    int32_t t = 0;
    while (t < 600 && game_enemy(g, id)->ai_state == HOROKU_WET) {
        game_step(g, NULL, NULL);
        ++t;
    }
    TEST_ASSERT_EQUAL_INT32(HOROKU_LIT, game_enemy(g, id)->ai_state);
    TEST_ASSERT_TRUE(game_enemy(g, id)->fire_cd >= 1.1f);
    int32_t burn = 0;
    while (burn < 600 && ecs_is_alive(&g->ecs, id)) {
        game_step(g, NULL, NULL);
        ++burn;
    }
    TEST_ASSERT_TRUE(burn >= INK_TICK_HZ);
    TEST_ASSERT_TRUE(burn < 3 * INK_TICK_HZ);
    game_destroy(g);
}

static void test_wet_bomb_bounces_off_the_shrine_and_dies_as_a_dud(void)
{
    GameState *g = empty_field(0, 4);
    const EntityId id = game_debug_spawn_enemy(g, ENEMY_HOROKU, SHRINE_X + 120.0f, SHRINE_Y);
    EnemyComp *en = game_enemy_mut(g, id);
    en->ai_state = HOROKU_WET;
    en->fire_cd = 2.0f;
    const int32_t hp0 = g->shrines[0].hp;
    bool bounced = false;
    for (int32_t t = 0; t < 240 && !bounced; ++t) {
        en->absorbed_ink = 1.0f;
        game_step(g, NULL, NULL);
        bounced = game_velocity(g, id)->vx > 120.0f;
    }
    TEST_ASSERT_TRUE(bounced);
    TEST_ASSERT_EQUAL_INT32(hp0, g->shrines[0].hp);

    g->event_count = 0;
    TEST_ASSERT_TRUE(combat_apply_damage(g, id, 999, DMG_PHYSICAL, 0.0f, 0.0f) > 0);
    TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, id));
    TEST_ASSERT_EQUAL_INT32(0, count_events(g, EV_BLAST, -1));
    TEST_ASSERT_EQUAL_INT32(1, count_events(g, EV_KILL, ENEMY_HOROKU));
    game_destroy(g);
}

static void test_blast_chain_reads_as_a_sequence(void)
{
    GameState *g = empty_field(0, 8);
    /* The chain-kill lightning would otherwise set the last bombs off through reactions. */
    g->internal.mods.chain_storm_mul = 0.0f;
    enum { BOMBS = 5 };
    for (int32_t i = 0; i < BOMBS; ++i) {
        (void)spawn_lit_bomb(g, 260.0f + 95.0f * (float)i, 140.0f, i == 0 ? 0.02f : 3.0f);
    }
    int32_t blast_ticks[BOMBS] = {0};
    int32_t n = 0;
    for (int32_t t = 0; t < 150; ++t) {
        game_step(g, NULL, NULL);
        const int32_t now = count_events(g, EV_BLAST, -1);
        for (int32_t k = 0; k < now && n < BOMBS; ++k) {
            blast_ticks[n++] = t;
        }
    }
    TEST_ASSERT_EQUAL_INT32(BOMBS, n);
    for (int32_t i = 1; i < BOMBS; ++i) {
        TEST_ASSERT_TRUE(blast_ticks[i] - blast_ticks[i - 1] >= 4);
    }
    TEST_ASSERT_TRUE(blast_ticks[BOMBS - 1] - blast_ticks[0] < 2 * INK_TICK_HZ);
    TEST_ASSERT_EQUAL_INT32(BOMBS, g->run.kills);
    game_destroy(g);
}

static void test_packed_bombs_never_blow_on_the_same_call_stack(void)
{
    GameState *g = empty_field(0, 8);
    const EntityId first = spawn_lit_bomb(g, 300.0f, 200.0f, 3.0f);
    EntityId others[24];
    for (int32_t i = 0; i < 24; ++i) {
        others[i] =
            spawn_lit_bomb(g, 300.0f + 3.0f * (float)(i % 5), 200.0f + 4.0f * (float)i, 3.0f);
    }
    g->event_count = 0;
    TEST_ASSERT_TRUE(combat_apply_damage(g, first, 999, DMG_PHYSICAL, 0.0f, 0.0f) > 0);
    TEST_ASSERT_EQUAL_INT32(1, count_events(g, EV_BLAST, -1));
    TEST_ASSERT_EQUAL_INT32(1, g->run.kills);
    int32_t chained = 0;
    for (int32_t i = 0; i < 24; ++i) {
        const EnemyComp *en = game_enemy(g, others[i]);
        TEST_ASSERT_NOT_NULL(en);
        if (en->ai_state == HOROKU_CHAINED) {
            ++chained;
            TEST_ASSERT_EQUAL_FLOAT(1.0f, en->windup);
        }
    }
    TEST_ASSERT_TRUE(chained >= 20);
    step_n(g, 240);
    TEST_ASSERT_EQUAL_INT32(0, count_alive(g, ENEMY_HOROKU));
    TEST_ASSERT_EQUAL_INT32(25, g->run.kills);
    game_destroy(g);
}

static void test_dying_bomb_cannot_be_killed_a_second_time(void)
{
    GameState *g = empty_field(0, 8);
    const EntityId id = spawn_lit_bomb(g, 300.0f, 200.0f, 3.0f);
    horoku_on_death(g, id, DMG_PHYSICAL, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(0, combat_apply_damage(g, id, 999, DMG_PHYSICAL, 0.0f, 0.0f));
    TEST_ASSERT_EQUAL_INT32(0, g->run.kills);
    game_destroy(g);
}

static void test_bomb_thrown_into_a_crowd_blows_on_impact(void)
{
    int32_t kills[2] = {0, 0};
    for (int32_t with_bomb = 0; with_bomb < 2; ++with_bomb) {
        GameState *g = empty_field(0, 31);
        if (with_bomb != 0) {
            (void)game_debug_spawn_enemy(g, ENEMY_HOROKU, SHRINE_X + 200.0f, SHRINE_Y);
        }
        for (int32_t i = 0; i < 4; ++i) {
            (void)game_debug_spawn_enemy(g, ENEMY_KAMAITACHI, SHRINE_X + 400.0f,
                                         SHRINE_Y - 60.0f + 40.0f * (float)i);
        }
        const float x0 = SHRINE_X + 120.0f;
        stroke(g, x0, SHRINE_Y, x0 + 260.0f, SHRINE_Y, 1100.0f);
        step_n(g, 60);
        kills[with_bomb] = 4 - count_alive(g, ENEMY_KAMAITACHI);
        TEST_ASSERT_EQUAL_INT32(0, count_alive(g, ENEMY_HOROKU));
        TEST_ASSERT_EQUAL_INT32(g->shrines[0].max_hp, g->shrines[0].hp);
        game_destroy(g);
    }
    TEST_ASSERT_TRUE(kills[1] >= kills[0] + 2);
}

static void test_stun_pins_a_bomb_without_stopping_its_fuse(void)
{
    GameState *g = empty_field(0, 6);
    const EntityId id = spawn_lit_bomb(g, 300.0f, 200.0f, 1.0f);
    int32_t ticks = 0;
    while (ecs_is_alive(&g->ecs, id) && ticks < 200) {
        game_status_mut(g, id)->stun_t = 0.5f;
        TEST_ASSERT_TRUE(
            hypotf(game_transform(g, id)->x - 300.0f, game_transform(g, id)->y - 200.0f) < 8.0f);
        game_step(g, NULL, NULL);
        ++ticks;
    }
    TEST_ASSERT_TRUE(ticks >= INK_TICK_HZ - 2 && ticks < 2 * INK_TICK_HZ);
    game_destroy(g);
}

static void test_elite_bomb_is_bigger_and_rigid_survives_one_slam(void)
{
    GameState *g = empty_field(1, 6);
    const EntityId id = game_debug_spawn_enemy(g, ENEMY_HOROKU, 90.0f, 120.0f);
    enemy_apply_elite(g, id, ELITE_RIGID);
    TEST_ASSERT_TRUE(game_enemy(g, id)->is_elite);
    TEST_ASSERT_EQUAL_FLOAT(140.0f, horoku_blast_radius_px(game_enemy(g, id)));
    VelocityComp *vel = game_velocity_mut(g, id);
    vel->vx = -500.0f;
    game_status_mut(g, id)->knockback_t = 1.0f;
    step_n(g, 12);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, id));
    TEST_ASSERT_TRUE(game_health(g, id)->hp < game_health(g, id)->max_hp);
    TEST_ASSERT_EQUAL_INT32(HOROKU_LIT, game_enemy(g, id)->ai_state);
    int32_t blasts = 0;
    for (int32_t t = 0; t < 260; ++t) {
        game_step(g, NULL, NULL);
        blasts += count_events(g, EV_BLAST, 140);
    }
    TEST_ASSERT_EQUAL_INT32(1, blasts);
    game_destroy(g);
}

/* ---- Tanuki ------------------------------------------------------------------------------ */

static void test_untouched_tanuki_escapes_after_nine_seconds_without_harm(void)
{
    for (int32_t act = 0; act < 3; ++act) {
        GameState *g = empty_field(act, 70u + (uint64_t)act);
        const EntityId id = game_debug_spawn_enemy(g, ENEMY_TANUKI, 76.0f, 300.0f);
        TEST_ASSERT_EQUAL_INT32(1, count_events(g, EV_TREASURE, TREASURE_EV_APPEAR));
        TEST_ASSERT_TRUE((game_enemy(g, id)->elite_flags & ENEMY_FLAG_NO_QUOTA) != 0u);
        int32_t escaped_at = -1;
        int32_t dashes = 0;
        int32_t prev_state = -1;
        float smoke = 0.0f;
        for (int32_t t = 1; t <= 700 && escaped_at < 0; ++t) {
            game_step(g, NULL, NULL);
            const EnemyComp *en = game_enemy(g, id);
            if (en != NULL) {
                TEST_ASSERT_TRUE(all_enemies_clear_of_solids(g));
                dashes += en->ai_state == TANUKI_DASH && prev_state != TANUKI_DASH ? 1 : 0;
                prev_state = en->ai_state;
                if (en->ai_state == TANUKI_VANISH) {
                    TEST_ASSERT_TRUE(tanuki_is_panicking(en));
                    smoke = en->windup;
                }
            }
            if (count_events(g, EV_TREASURE, TREASURE_EV_ESCAPED) == 1) {
                escaped_at = t;
            }
        }
        TEST_ASSERT_EQUAL_INT32(9 * INK_TICK_HZ, escaped_at);
        TEST_ASSERT_TRUE(dashes >= 5);
        TEST_ASSERT_TRUE(smoke > 0.9f);
        TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, id));
        TEST_ASSERT_EQUAL_INT32(1, g->run.stats.treasure_escaped);
        TEST_ASSERT_EQUAL_INT32(0, g->run.stats.treasure_caught);
        TEST_ASSERT_EQUAL_INT32(0, g->run.bonus_crystals);
        TEST_ASSERT_EQUAL_INT32(0, g->run.stats.shrine_damage_total);
        game_destroy(g);
    }
}

static void test_tanuki_steals_orbs_grows_and_pays_back_with_interest(void)
{
    GameState *g = empty_field(0, 15);
    g->player.cursor_x = 60.0f;
    g->player.cursor_y = 60.0f;
    const EntityId id = game_debug_spawn_enemy(g, ENEMY_TANUKI, 400.0f, 200.0f);
    for (int32_t i = 0; i < 6; ++i) {
        (void)game_debug_spawn_orb(g, 480.0f + 14.0f * (float)i, 220.0f);
    }
    const float slim = game_transform(g, id)->radius;
    for (int32_t t = 0; t < 420 && game_enemy(g, id)->shot_count < 6; ++t) {
        const BrushInput idle = {.mx = 60.0f, .my = 60.0f, .pmx = 60.0f, .pmy = 60.0f};
        game_step(g, &idle, NULL);
    }
    TEST_ASSERT_EQUAL_INT32(6, game_enemy(g, id)->shot_count);
    TEST_ASSERT_EQUAL_INT32(0, count_orbs(g));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, slim + 9.0f, game_transform(g, id)->radius);

    g->event_count = 0;
    const int32_t wave_kills = g->run.wave_kills;
    TEST_ASSERT_TRUE(combat_apply_damage(g, id, 9999, DMG_PHYSICAL | DMG_SLAM, 0.0f, 0.0f) > 0);
    TEST_ASSERT_EQUAL_INT32(1, count_events(g, EV_TREASURE, TREASURE_EV_CAUGHT));
    TEST_ASSERT_EQUAL_INT32(12, g->run.bonus_crystals);
    TEST_ASSERT_EQUAL_INT32(1, g->run.stats.treasure_caught);
    TEST_ASSERT_EQUAL_INT32(wave_kills, g->run.wave_kills);
    TEST_ASSERT_TRUE(count_orbs(g) >= 6 + 3 + 7);
    game_destroy(g);
}

static void test_catching_respects_the_crystal_and_orb_caps(void)
{
    GameState *g = empty_field(0, 15);
    const EntityId id = game_debug_spawn_enemy(g, ENEMY_TANUKI, 400.0f, 200.0f);
    step_n(g, 45);
    game_enemy_mut(g, id)->shot_count = 200;
    g->run.bonus_crystals = META_MAX_COUNTERS - 5;
    TEST_ASSERT_TRUE(combat_apply_damage(g, id, 9999, DMG_PHYSICAL | DMG_SLAM, 0.0f, 0.0f) > 0);
    TEST_ASSERT_EQUAL_INT32(META_MAX_COUNTERS, g->run.bonus_crystals);
    TEST_ASSERT_TRUE(count_orbs(g) <= 28 + 3);
    game_destroy(g);
}

static void run_scribbling_after_the_tanuki(uint64_t seed)
{
    GameState *g = empty_field(0, 80u + seed);
    /* The ember brush is the worst case: its trail keeps the chased tanuki burning. */
    game_sandbox_set_brush(g, (seed & 1u) != 0u ? BRUSH_STYLE_EMBER : BRUSH_STYLE_HEAVY);
    const EntityId id = game_debug_spawn_enemy(g, ENEMY_TANUKI, 76.0f, 300.0f);
    float bx = SHRINE_X;
    float by = SHRINE_Y;
    for (int32_t t = 0; t < 660 && ecs_is_alive(&g->ecs, id); ++t) {
        const TransformComp *tr = game_transform(g, id);
        const float dx = tr->x - bx;
        const float dy = tr->y - by;
        const float d = fmaxf(1.0f, hypotf(dx, dy));
        const float run = fminf(24.0f, d + 8.0f);
        const BrushInput in = {
            .pmx = bx,
            .pmy = by,
            .mx = bx + dx / d * run,
            .my = by + dy / d * run,
            .paint = true,
        };
        bx = in.mx;
        by = in.my;
        game_step(g, &in, NULL);
    }
    TEST_ASSERT_EQUAL_INT32(0, g->run.stats.treasure_caught);
    TEST_ASSERT_EQUAL_INT32(1, g->run.stats.treasure_escaped);
    game_destroy(g);
}

static void test_scribbling_after_the_tanuki_does_not_catch_it_heavy_a(void)
{
    run_scribbling_after_the_tanuki(0);
}

static void test_scribbling_after_the_tanuki_does_not_catch_it_ember_a(void)
{
    run_scribbling_after_the_tanuki(1);
}

static void test_scribbling_after_the_tanuki_does_not_catch_it_heavy_b(void)
{
    run_scribbling_after_the_tanuki(2);
}

static void test_scribbling_after_the_tanuki_does_not_catch_it_ember_b(void)
{
    run_scribbling_after_the_tanuki(3);
}

static void place_at_rest(GameState *g, EntityId id, float x, float y)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    tr->x = x;
    tr->y = y;
    vel->vx = 0.0f;
    vel->vy = 0.0f;
    en->ai_state = TANUKI_SNIFF;
    en->fire_cd = 0.7f;
    game_health_mut(g, id)->invuln_t = 0.0f;
}

static void test_gale_catches_it_only_when_the_wall_is_close_behind(void)
{
    static const float k_x[2] = {560.0f, 1140.0f};
    for (int32_t k = 0; k < 2; ++k) {
        GameState *g = empty_field(0, 17);
        const EntityId id = game_debug_spawn_enemy(g, ENEMY_TANUKI, 400.0f, 200.0f);
        place_at_rest(g, id, k_x[k], 200.0f);
        if (k == 1) {
            /* Flung with only three ticks to live: it must hit the wall before it may vanish. */
            game_enemy_mut(g, id)->phase = 3;
        }
        cast_gale_at(g, k_x[k] - 130.0f, 200.0f, 1.0f, 0.0f);
        step_n(g, 50);
        TEST_ASSERT_EQUAL_INT32(k, g->run.stats.treasure_caught);
        TEST_ASSERT_EQUAL_INT32(k, g->run.stats.slam_kills);
        game_destroy(g);
    }
}

static void test_vortex_dazes_it_and_a_far_wall_is_then_enough(void)
{
    GameState *g = empty_field(0, 17);
    const EntityId id = game_debug_spawn_enemy(g, ENEMY_TANUKI, 400.0f, 200.0f);
    place_at_rest(g, id, 800.0f, 220.0f);
    const BrushInput cast = {
        .mx = 60.0f,
        .my = 640.0f,
        .pmx = 60.0f,
        .pmy = 640.0f,
        .cyclone = true,
        .has_cyclone_pos = true,
        .cyclone_x = 830.0f,
        .cyclone_y = 240.0f,
    };
    game_step(g, &cast, NULL);
    TEST_ASSERT_EQUAL_INT32(TANUKI_DIZZY, game_enemy(g, id)->ai_state);
    TEST_ASSERT_EQUAL_FLOAT(2.0f, tanuki_damage_mul(g, id, DMG_PHYSICAL, 0.0f, 0.0f));
    step_n(g, 60);
    TEST_ASSERT_EQUAL_INT32(TANUKI_DIZZY, game_enemy(g, id)->ai_state);
    const TransformComp *tr = game_transform(g, id);
    cast_gale_at(g, tr->x - 110.0f, tr->y, 1.0f, 0.0f);
    step_n(g, 70);
    TEST_ASSERT_EQUAL_INT32(1, g->run.stats.treasure_caught);
    game_destroy(g);
}

static void test_tanuki_dodges_the_first_stroke_but_not_the_second(void)
{
    GameState *g = empty_field(0, 19);
    const EntityId id = game_debug_spawn_enemy(g, ENEMY_TANUKI, 400.0f, 200.0f);
    place_at_rest(g, id, 800.0f, 220.0f);
    const BrushInput near_brush = {
        .mx = 690.0f, .my = 220.0f, .pmx = 686.0f, .pmy = 220.0f, .paint = true};
    game_step(g, &near_brush, NULL);
    TEST_ASSERT_EQUAL_INT32(TANUKI_DASH, game_enemy(g, id)->ai_state);
    TEST_ASSERT_TRUE(game_enemy(g, id)->target_x > 800.0f);

    place_at_rest(g, id, 800.0f, 220.0f);
    game_step(g, &near_brush, NULL);
    TEST_ASSERT_EQUAL_INT32(TANUKI_SNIFF, game_enemy(g, id)->ai_state);
    game_destroy(g);
}

static void test_tanuki_never_vanishes_while_dazed(void)
{
    GameState *g = empty_field(0, 19);
    const EntityId id = game_debug_spawn_enemy(g, ENEMY_TANUKI, 400.0f, 200.0f);
    game_enemy_mut(g, id)->phase = 5;
    for (int32_t t = 0; t < 90; ++t) {
        game_status_mut(g, id)->stun_t = 0.2f;
        game_step(g, NULL, NULL);
        TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, id));
    }
    step_n(g, 30);
    TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, id));
    TEST_ASSERT_EQUAL_INT32(1, g->run.stats.treasure_escaped);
    game_destroy(g);
}

static void test_tanuki_on_the_shrine_does_no_damage(void)
{
    GameState *g = empty_field(0, 19);
    const EntityId id = game_debug_spawn_enemy(g, ENEMY_TANUKI, SHRINE_X + 20.0f, SHRINE_Y);
    step_n(g, 3);
    TEST_ASSERT_TRUE(dist_to_shrine(game_transform(g, id)) >=
                     g->shrines[0].hit_radius_contact - 2.0f);
    TEST_ASSERT_EQUAL_INT32(0, g->run.stats.shrine_damage_total);
    game_destroy(g);
}

/* ---- Shared rules ------------------------------------------------------------------------ */

static void test_wave_clear_purifies_all_three_and_counts_the_tanuki_as_escaped(void)
{
    GameState *g = empty_field(0, 23);
    (void)game_debug_spawn_enemy(g, ENEMY_TANUKI, 300.0f, 200.0f);
    (void)spawn_lit_bomb(g, 800.0f, 200.0f, 0.4f);
    TEST_ASSERT_EQUAL_INT32(8, hitodama_spawn_river(g, 76.0f, 500.0f, 1.0f, 0.0f, 8));
    step_n(g, 3);
    game_debug_force_wave_clear(g);
    int32_t escaped = 0;
    int32_t blasts = 0;
    for (int32_t t = 0; t < 55; ++t) {
        game_step(g, NULL, NULL);
        escaped += count_events(g, EV_TREASURE, TREASURE_EV_ESCAPED);
        blasts += count_events(g, EV_BLAST, -1);
    }
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_WAVE_AFTERMATH, g->phase);
    TEST_ASSERT_EQUAL_INT32(1, escaped);
    TEST_ASSERT_EQUAL_INT32(1, g->run.stats.treasure_escaped);
    TEST_ASSERT_EQUAL_INT32(0, blasts);
    TEST_ASSERT_EQUAL_INT32(0, count_alive(g, ENEMY_TANUKI));
    TEST_ASSERT_EQUAL_INT32(0, count_alive(g, ENEMY_HITODAMA));
    TEST_ASSERT_EQUAL_INT32(0, count_alive(g, ENEMY_HOROKU));
    game_destroy(g);
}

static void test_souls_and_tanuki_are_never_elite(void)
{
    static const EnemyDefId k_defs[2] = {ENEMY_HITODAMA, ENEMY_TANUKI};
    GameState *g = empty_field(0, 23);
    for (int32_t k = 0; k < 2; ++k) {
        const EntityId id = game_debug_spawn_enemy(g, k_defs[k], 300.0f, 200.0f);
        const int32_t hp0 = game_health(g, id)->max_hp;
        enemy_apply_elite(g, id, ELITE_RIGID | ELITE_INK_REPEL);
        TEST_ASSERT_FALSE(game_enemy(g, id)->is_elite);
        TEST_ASSERT_EQUAL_INT32(hp0, game_health(g, id)->max_hp);
    }
    game_destroy(g);
}

static float travel_after(EnemyDefId def_id, int32_t act_index, bool marked)
{
    GameState *g = empty_field(act_index, 29);
    const EntityId id = game_debug_spawn_enemy(g, def_id, 90.0f, 500.0f);
    fluid_reset(&g->fluid);
    TransformComp *tr = game_transform_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    en->phase = def_id == ENEMY_TANUKI ? 540 : 0;
    if (def_id == ENEMY_TANUKI) {
        en->target_x = 900.0f;
        en->target_y = 560.0f;
        en->fire_cd = 5.0f;
    }
    const float x0 = tr->x;
    const float y0 = tr->y;
    for (int32_t t = 0; t < 60; ++t) {
        game_status_mut(g, id)->ink_mark_t = marked ? 3.0f : 0.0f;
        game_step(g, NULL, NULL);
    }
    const float run = hypotf(tr->x - x0, tr->y - y0);
    game_destroy(g);
    return run;
}

static void test_ink_mark_slows_and_endless_quickens_all_three(void)
{
    static const EnemyDefId k_defs[3] = {ENEMY_HITODAMA, ENEMY_HOROKU, ENEMY_TANUKI};
    for (int32_t k = 0; k < 3; ++k) {
        const float base = travel_after(k_defs[k], 0, false);
        const float slowed = travel_after(k_defs[k], 0, true);
        const float endless = travel_after(k_defs[k], 9, false);
        TEST_ASSERT_TRUE(base > 40.0f);
        TEST_ASSERT_TRUE(slowed < 0.80f * base);
        TEST_ASSERT_TRUE(endless > 1.12f * base);
    }
}

static void test_mixed_yokai_run_is_deterministic(void)
{
    uint64_t hashes[2] = {0, 0};
    for (int32_t run = 0; run < 2; ++run) {
        GameState *g = empty_field(2, 99);
        g->internal.spawn_cd = 0.5f;
        (void)hitodama_spawn_river(g, 1204.0f, 500.0f, -1.0f, -0.3f, 12);
        for (int32_t i = 0; i < 4; ++i) {
            (void)game_debug_spawn_enemy(g, ENEMY_HOROKU, 90.0f, 150.0f + 100.0f * (float)i);
        }
        (void)game_debug_spawn_enemy(g, ENEMY_TANUKI, 640.0f, 640.0f);
        for (int32_t t = 0; t < 600; ++t) {
            const BrushInput in = game_autoplay_input(g);
            game_step(g, &in, NULL);
            TEST_ASSERT_FALSE(fluid_has_open_mut_borrow(&g->fluid));
        }
        TEST_ASSERT_TRUE(fluid_validate_finite(&g->fluid));
        hashes[run] = game_hash(g);
        game_destroy(g);
    }
    TEST_ASSERT_EQUAL_UINT64(hashes[0], hashes[1]);
}

int main(void)
{
    UNITY_BEGIN();
    /* The slowest eight come first so that each lands in its own CTest shard. */
    RUN_TEST(test_full_river_passes_the_act3_pillars);
    RUN_TEST(test_scribbling_after_the_tanuki_does_not_catch_it_heavy_a);
    RUN_TEST(test_scribbling_after_the_tanuki_does_not_catch_it_ember_a);
    RUN_TEST(test_scribbling_after_the_tanuki_does_not_catch_it_heavy_b);
    RUN_TEST(test_scribbling_after_the_tanuki_does_not_catch_it_ember_b);
    RUN_TEST(test_full_river_passes_the_act2_pillars);
    RUN_TEST(test_full_river_costs_at_most_three_hp_act1);
    RUN_TEST(test_mixed_yokai_run_is_deterministic);
    RUN_TEST(test_untouched_tanuki_escapes_after_nine_seconds_without_harm);
    RUN_TEST(test_ignored_bomb_warns_for_two_seconds_then_costs_two_hp);
    RUN_TEST(test_ink_mark_slows_and_endless_quickens_all_three);
    RUN_TEST(test_river_spawn_is_capped_and_rejects_bad_sources);
    RUN_TEST(test_river_flows_as_a_winding_unbroken_line);
    RUN_TEST(test_queued_souls_cannot_be_hit_at_the_source);
    RUN_TEST(test_losing_the_leader_does_not_break_the_river);
    RUN_TEST(test_soul_bite_does_not_shield_the_shrine_from_other_threats);
    RUN_TEST(test_firm_stroke_mows_souls_and_slow_brush_only_carries_them);
    RUN_TEST(test_gale_and_a_single_burn_tick_kill_souls_even_deep_in_endless);
    RUN_TEST(test_fuse_end_blast_hits_the_crowd_hard_and_spares_the_shrine);
    RUN_TEST(test_bomb_lights_on_a_hit_and_burns_three_seconds);
    RUN_TEST(test_fire_shortens_the_fuse_unless_fireproof);
    RUN_TEST(test_ink_pool_snuffs_the_fuse_but_it_relights_with_a_warning);
    RUN_TEST(test_wet_bomb_bounces_off_the_shrine_and_dies_as_a_dud);
    RUN_TEST(test_blast_chain_reads_as_a_sequence);
    RUN_TEST(test_packed_bombs_never_blow_on_the_same_call_stack);
    RUN_TEST(test_dying_bomb_cannot_be_killed_a_second_time);
    RUN_TEST(test_bomb_thrown_into_a_crowd_blows_on_impact);
    RUN_TEST(test_stun_pins_a_bomb_without_stopping_its_fuse);
    RUN_TEST(test_elite_bomb_is_bigger_and_rigid_survives_one_slam);
    RUN_TEST(test_tanuki_steals_orbs_grows_and_pays_back_with_interest);
    RUN_TEST(test_catching_respects_the_crystal_and_orb_caps);
    RUN_TEST(test_gale_catches_it_only_when_the_wall_is_close_behind);
    RUN_TEST(test_vortex_dazes_it_and_a_far_wall_is_then_enough);
    RUN_TEST(test_tanuki_dodges_the_first_stroke_but_not_the_second);
    RUN_TEST(test_tanuki_never_vanishes_while_dazed);
    RUN_TEST(test_tanuki_on_the_shrine_does_no_damage);
    RUN_TEST(test_wave_clear_purifies_all_three_and_counts_the_tanuki_as_escaped);
    RUN_TEST(test_souls_and_tanuki_are_never_elite);
    return UNITY_END();
}
