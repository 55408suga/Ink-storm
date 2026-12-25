#include "combat/damage.h"
#include "core.h"
#include "fluid.h"
#include "game.h"
#include "roguelike/hints.h"
#include "roguelike/ougi.h"
#include "roguelike/rewards.h"
#include "roguelike/stage_gimmicks.h"
#include "roguelike/upgrades.h"
#include "test_shard.h"
#include "unity.h"

#include <math.h>
#include <string.h>

void setUp(void) {}

void tearDown(void) {}

/* A running wave of `act` that never spawns or ends by itself; only the act's fixtures remain. */
static GameState *quiet_arena(int32_t act)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(11));
    GameState *g = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(g);
    game_debug_start_act(g, act);
    game_debug_start_wave(g, 0);
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && !ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);
    g->internal.spawn_cd = 1e6f;
    g->internal.wind_timer = 1e6f;
    g->run.wave_quota = 100000;
    return g;
}

static void hold_cursor(GameState *g, float x, float y, int ticks)
{
    const BrushInput in = {.mx = x, .my = y, .pmx = x, .pmy = y};
    for (int t = 0; t < ticks; ++t) {
        game_step(g, &in, NULL);
    }
}

static int count_events(const GameState *g, GameEventType type)
{
    int n = 0;
    for (int32_t i = 0; i < g->event_count; ++i) {
        n += g->events[i].type == type ? 1 : 0;
    }
    return n;
}

static int count_ougi_events(const GameState *g, OugiId id)
{
    int n = 0;
    for (int32_t i = 0; i < g->event_count; ++i) {
        n += g->events[i].type == EV_OUGI && g->events[i].value == (int32_t)id ? 1 : 0;
    }
    return n;
}

static int count_look(const GameState *g, ProjLook look)
{
    int n = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const ProjComp *p = game_proj(g, ecs_entity_at(&g->ecs, i));
        n += p != NULL && p->look == look ? 1 : 0;
    }
    return n;
}

static EntityId find_gimmick(const GameState *g, GimmickKind kind, int nth)
{
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const GimmickComp *gim = game_gimmick(g, id);
        if (gim != NULL && gim->kind == (int32_t)kind && nth-- == 0) {
            return id;
        }
    }
    return (EntityId){ECS_INVALID_INDEX, 0};
}

static int count_gimmicks(const GameState *g, GimmickKind kind)
{
    int n = 0;
    while (find_gimmick(g, kind, n).index != ECS_INVALID_INDEX) {
        ++n;
    }
    return n;
}

/* Tough enough to survive the effect under test, so damage and position can be read afterwards. */
static EntityId spawn_tough(GameState *g, EnemyDefId def, float x, float y)
{
    const EntityId id = game_debug_spawn_enemy(g, def, x, y);
    HealthComp *hp = game_health_mut(g, id);
    TEST_ASSERT_NOT_NULL(hp);
    hp->max_hp = 5000;
    hp->hp = 5000;
    game_enemy_mut(g, id)->fire_cd = 1e6f;
    return id;
}

static EntityId spawn_returned(GameState *g, float x, float y, float vx, float vy)
{
    const EntityId id = game_debug_spawn_projectile(g, PROJ_ARROW, x, y, vx, vy);
    game_proj_mut(g, id)->deflected = true;
    return id;
}

/* ---------------------------------------------------------------- 奥義 */

static void test_a_new_foe_does_not_inherit_the_bite_of_the_one_before(void)
{
    GameState *g = quiet_arena(0);
    const EntityId first = game_debug_spawn_enemy(g, ENEMY_ARCHER, 300.0f, 200.0f);
    g->internal.dragon_bitten[first.index / 32u] |= UINT32_C(1) << (first.index % 32u);
    ecs_destroy(&g->ecs, first);
    ecs_flush_destroy(&g->ecs);
    const EntityId second = game_debug_spawn_enemy(g, ENEMY_ARCHER, 300.0f, 200.0f);
    TEST_ASSERT_EQUAL_UINT32(first.index, second.index);
    TEST_ASSERT_EQUAL_UINT32(0u, g->internal.dragon_bitten[second.index / 32u] &
                                     (UINT32_C(1) << (second.index % 32u)));
    game_destroy(g);
}

static void test_fire_kills_release_firebirds_that_hunt_the_next_foe(void)
{
    GameState *g = quiet_arena(0);
    TEST_ASSERT_TRUE(roguelike_grant_ougi(g, OUGI_PHOENIX_DANCE));
    const EntityId burnt = game_debug_spawn_enemy(g, ENEMY_ARCHER, 300.0f, 200.0f);
    const EntityId prey = spawn_tough(g, ENEMY_ARCHER, 500.0f, 200.0f);

    g->event_count = 0;
    (void)combat_apply_damage(g, burnt, 500, DMG_FIRE, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT(1, count_look(g, PROJ_LOOK_FIREBIRD));
    TEST_ASSERT_EQUAL_INT(1, count_ougi_events(g, OUGI_PHOENIX_DANCE));

    hold_cursor(g, 640.0f, 640.0f, 60);
    TEST_ASSERT_TRUE(game_health(g, prey)->hp < 5000);

    const EntityId crushed = game_debug_spawn_enemy(g, ENEMY_ARCHER, 300.0f, 200.0f);
    const int before = count_look(g, PROJ_LOOK_FIREBIRD);
    (void)combat_apply_damage(g, crushed, 500, DMG_PHYSICAL, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT(before, count_look(g, PROJ_LOOK_FIREBIRD));

    for (int k = 0; k < 40; ++k) {
        const EntityId id = game_debug_spawn_enemy(g, ENEMY_ARCHER, 300.0f, 400.0f);
        (void)combat_apply_damage(g, id, 500, DMG_FIRE, 0.0f, 0.0f);
    }
    TEST_ASSERT_EQUAL_INT(8, count_look(g, PROJ_LOOK_FIREBIRD));
    game_destroy(g);
}

static void test_burning_ink_incinerates_hostile_shots_and_refunds_ink(void)
{
    GameState *g = quiet_arena(0);
    TEST_ASSERT_TRUE(roguelike_grant_ougi(g, OUGI_SCORCHED_EARTH));
    static const float k_burning[FLUID_MAX_CHANNELS] = {1.2f, 1.2f, 0.0f, 0.0f};
    static const float k_plain[FLUID_MAX_CHANNELS] = {1.2f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, 300.0f, 200.0f, 8.0f, 0.0f, 0.0f, k_burning);
    fluid_splat(&g->fluid, 300.0f, 500.0f, 8.0f, 0.0f, 0.0f, k_plain);
    const EntityId in_fire = game_debug_spawn_projectile(g, PROJ_ARROW, 300.0f, 200.0f, 60.0f, 0);
    const EntityId in_ink = game_debug_spawn_projectile(g, PROJ_ARROW, 300.0f, 500.0f, 60.0f, 0);
    const EntityId returned = spawn_returned(g, 300.0f, 200.0f, 60.0f, 0.0f);
    g->player.ink = 50.0f;

    g->event_count = 0;
    ougi_on_tick(g, INK_FIXED_DT);
    TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, in_fire));
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, in_ink));
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, returned));
    TEST_ASSERT_TRUE(g->player.ink > 50.0f);
    TEST_ASSERT_EQUAL_INT(1, count_ougi_events(g, OUGI_SCORCHED_EARTH));
    game_destroy(g);
}

static void push_zaps(GameState *g, int n)
{
    for (int i = 0; i < n; ++i) {
        (void)game_push_event(g, (GameEvent){.type = EV_STORM_ZAP, .x = 100.0f, .y = 100.0f});
    }
}

static void test_ten_zaps_call_raijin_onto_every_marked_foe(void)
{
    GameState *g = quiet_arena(0);
    TEST_ASSERT_TRUE(roguelike_grant_ougi(g, OUGI_RAIJIN_CALL));
    EntityId marked[3];
    for (int i = 0; i < 3; ++i) {
        marked[i] = spawn_tough(g, ENEMY_ARCHER, 200.0f + 300.0f * (float)i, 150.0f);
    }
    const EntityId clean = spawn_tough(g, ENEMY_ARCHER, 1000.0f, 600.0f);

    g->event_count = 0;
    push_zaps(g, 12);
    ougi_on_tick(g, INK_FIXED_DT);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, count_ougi_events(g, OUGI_RAIJIN_CALL),
                                  "nobody is marked yet, so the strike waits");

    for (int i = 0; i < 3; ++i) {
        game_status_mut(g, marked[i])->ink_mark_t = 3.0f;
    }
    g->event_count = 0;
    ougi_on_tick(g, INK_FIXED_DT);
    TEST_ASSERT_EQUAL_INT(1, count_ougi_events(g, OUGI_RAIJIN_CALL));
    for (int i = 0; i < 3; ++i) {
        TEST_ASSERT_TRUE(game_health(g, marked[i])->hp < 5000);
    }
    TEST_ASSERT_EQUAL_INT32(5000, game_health(g, clean)->hp);
    TEST_ASSERT_EQUAL_INT32_MESSAGE(0, g->internal.ougi_counter[OUGI_RAIJIN_CALL],
                                    "its own bolts must not feed the next strike");

    g->internal.ougi_cd[OUGI_RAIJIN_CALL] = 0.0f;
    g->event_count = 0;
    push_zaps(g, 9);
    ougi_on_tick(g, INK_FIXED_DT);
    TEST_ASSERT_EQUAL_INT(0, count_ougi_events(g, OUGI_RAIJIN_CALL));
    game_destroy(g);
}

static void test_every_cyclone_ends_in_a_burst_under_storm_eye(void)
{
    /* Corners, block borders, a rock pillar and the open field; block cooldowns are running. */
    static const GameVec2 k_spots[] = {{640.0f, 200.0f},  {512.0f, 256.0f}, {4.0f, 4.0f},
                                       {1276.0f, 716.0f}, {340.0f, 190.0f}, {895.0f, 575.0f}};
    for (size_t s = 0; s < sizeof k_spots / sizeof k_spots[0]; ++s) {
        GameState *g = quiet_arena(1);
        TEST_ASSERT_TRUE(roguelike_grant_ougi(g, OUGI_STORM_EYE));
        const EntityId foe = spawn_tough(g, ENEMY_KAMAITACHI, 640.0f, 390.0f);
        const float fx = ink_clampf(k_spots[s].x, 200.0f, 1080.0f) + 150.0f;
        const float fy = ink_clampf(k_spots[s].y, 150.0f, 550.0f);
        *game_transform_mut(g, foe) = (TransformComp){.x = fx, .y = fy, .radius = 18.0f};
        const float d0 = hypotf(fx - k_spots[s].x, fy - k_spots[s].y);

        BrushInput in = {.mx = k_spots[s].x,
                         .my = k_spots[s].y,
                         .pmx = k_spots[s].x,
                         .pmy = k_spots[s].y,
                         .cyclone = true};
        game_step(g, &in, NULL);
        in.cyclone = false;
        int cues = 0;
        int bursts_after_cue = 0;
        float nearest = d0;
        for (int t = 0; t < 90; ++t) {
            for (int b = 0; b < GAME_THUNDERBURST_BLOCKS; ++b) {
                if (g->internal.cyclones[0].active && g->internal.cyclones[0].life > 0.05f) {
                    g->internal.thunderburst_block_cd[b] = 0.8f;
                }
            }
            game_step(g, &in, NULL);
            cues += count_ougi_events(g, OUGI_STORM_EYE);
            bursts_after_cue +=
                cues > 0 ? count_events(g, EV_THUNDERBURST) + count_events(g, EV_CATACLYSM) : 0;
            const TransformComp *tr = game_transform(g, foe);
            nearest = fminf(nearest, hypotf(tr->x - k_spots[s].x, tr->y - k_spots[s].y));
        }
        TEST_ASSERT_EQUAL_INT(1, cues);
        TEST_ASSERT_TRUE(bursts_after_cue >= 1);
        if (d0 < 260.0f) {
            TEST_ASSERT_TRUE(nearest < 0.6f * d0);
        }
        game_destroy(g);
    }
}

static void test_each_slam_scatters_six_stones_up_to_a_cap(void)
{
    GameState *g = quiet_arena(0);
    TEST_ASSERT_TRUE(roguelike_grant_ougi(g, OUGI_TENGU_HAIL));
    const EntityId far_foe = spawn_tough(g, ENEMY_ARCHER, 420.0f, 220.0f);
    const EntityId flung = spawn_tough(g, ENEMY_STONE_ONI, 60.0f, 300.0f);
    game_velocity_mut(g, flung)->vx = -900.0f;
    game_status_mut(g, flung)->knockback_t = 1.0f;

    int stones = 0;
    for (int t = 0; t < 10 && stones == 0; ++t) {
        hold_cursor(g, 640.0f, 640.0f, 1);
        stones = count_look(g, PROJ_LOOK_STONE);
    }
    TEST_ASSERT_EQUAL_INT(6, stones);
    TEST_ASSERT_EQUAL_INT(1, count_ougi_events(g, OUGI_TENGU_HAIL));
    hold_cursor(g, 640.0f, 640.0f, 90);
    TEST_ASSERT_TRUE(game_health(g, far_foe)->hp < 5000);

    for (int k = 0; k < 20; ++k) {
        g->event_count = 0;
        (void)game_push_event(
            g, (GameEvent){
                   .type = EV_SLAM, .x = 300.0f, .y = 300.0f, .x2 = 1.0f, .flags = EVF_SLAM_ENEMY});
        ougi_on_tick(g, INK_FIXED_DT);
    }
    TEST_ASSERT_TRUE(count_look(g, PROJ_LOOK_STONE) <= 36);
    hold_cursor(g, 640.0f, 640.0f, 200);
    TEST_ASSERT_EQUAL_INT(0, count_look(g, PROJ_LOOK_STONE));
    game_destroy(g);
}

static int cyclone_ticks(GameState *g, float cast_x, float follow_x, float *end_x)
{
    BrushInput in = {.mx = cast_x, .my = 300.0f, .pmx = cast_x, .pmy = 300.0f, .cyclone = true};
    game_step(g, &in, NULL);
    in = (BrushInput){.mx = follow_x, .my = 300.0f, .pmx = follow_x, .pmy = 300.0f};
    int ticks = 0;
    while (g->internal.cyclones[0].active && ticks < 1000) {
        *end_x = g->internal.cyclones[0].x;
        game_step(g, &in, NULL);
        ++ticks;
    }
    return ticks;
}

static void test_walking_typhoon_doubles_duration_and_follows_the_brush(void)
{
    GameState *plain = quiet_arena(0);
    GameState *walker = quiet_arena(0);
    for (int k = 0; k < 2; ++k) {
        TEST_ASSERT_TRUE(roguelike_grant_upgrade(plain, UPG_GREAT_VORTEX));
        TEST_ASSERT_TRUE(roguelike_grant_upgrade(walker, UPG_GREAT_VORTEX));
    }
    TEST_ASSERT_TRUE(roguelike_grant_ougi(walker, OUGI_WALKING_TYPHOON));

    float plain_x = 0.0f;
    float walker_x = 0.0f;
    const int plain_ticks = cyclone_ticks(plain, 300.0f, 900.0f, &plain_x);
    const int walker_ticks = cyclone_ticks(walker, 300.0f, 900.0f, &walker_x);
    TEST_ASSERT_INT_WITHIN(2, 2 * plain_ticks, walker_ticks);
    TEST_ASSERT_EQUAL_FLOAT(300.0f, plain_x);
    TEST_ASSERT_TRUE(walker_x > 700.0f);
    game_destroy(walker);
    game_destroy(plain);
}

typedef struct {
    float hostile_px;
    float returned_px;
    float walker_px;
    float boss_cd_spent;
} PaceSample;

static PaceSample sample_pace(bool selfless)
{
    GameState *g = quiet_arena(0);
    if (selfless) {
        TEST_ASSERT_TRUE(roguelike_grant_ougi(g, OUGI_SELFLESS_STATE));
    }
    g->player.surge_t = 10.0f;
    const EntityId hostile = game_debug_spawn_projectile(g, PROJ_ARROW, 100.0f, 120.0f, 250.0f, 0);
    const EntityId returned = spawn_returned(g, 100.0f, 660.0f, 550.0f, 0.0f);
    const EntityId walker = spawn_tough(g, ENEMY_UMBRELLA, 200.0f, 360.0f);
    const EntityId boss = spawn_tough(g, ENEMY_BOSS_TENGU, 640.0f, 112.0f);
    /* Far from any foe the returned shot could curve toward. */
    game_proj_mut(g, returned)->preferred_target = boss;
    const float cd0 = 20.0f;
    game_enemy_mut(g, boss)->fire_cd = cd0;
    hold_cursor(g, 640.0f, 640.0f, 30);
    const PaceSample s = {
        .hostile_px = game_transform(g, hostile)->x - 100.0f,
        .returned_px = game_transform(g, returned)->x - 100.0f,
        .walker_px = game_transform(g, walker)->x - 200.0f,
        .boss_cd_spent = cd0 - game_enemy(g, boss)->fire_cd,
    };
    game_destroy(g);
    return s;
}

static void test_selfless_state_slows_foes_and_their_shots_only(void)
{
    const PaceSample normal = sample_pace(false);
    const PaceSample slowed = sample_pace(true);
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 0.70f, slowed.hostile_px / normal.hostile_px);
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 0.70f, slowed.boss_cd_spent / normal.boss_cd_spent);
    TEST_ASSERT_TRUE(slowed.walker_px < 0.80f * normal.walker_px);
    TEST_ASSERT_TRUE(slowed.walker_px > 0.40f * normal.walker_px);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, normal.returned_px, slowed.returned_px);
}

static void test_twelve_orbs_send_one_dragon_through_the_densest_group(void)
{
    GameState *g = quiet_arena(0);
    TEST_ASSERT_TRUE(roguelike_grant_ougi(g, OUGI_INK_DRAGON));
    EntityId pack[4];
    for (int i = 0; i < 4; ++i) {
        pack[i] = spawn_tough(g, ENEMY_ARCHER, 900.0f + 40.0f * (float)i, 180.0f);
    }

    g->event_count = 0;
    for (int i = 0; i < 30; ++i) {
        (void)game_push_event(g, (GameEvent){.type = EV_ORB_PICKUP, .flags = EVF_ORB_AUTO});
    }
    ougi_on_tick(g, INK_FIXED_DT);
    TEST_ASSERT_EQUAL_INT(0, count_gimmicks(g, GIMMICK_INK_DRAGON));

    g->event_count = 0;
    for (int i = 0; i < 60; ++i) {
        (void)game_push_event(g, (GameEvent){.type = EV_ORB_PICKUP});
    }
    ougi_on_tick(g, INK_FIXED_DT);
    TEST_ASSERT_EQUAL_INT(1, count_gimmicks(g, GIMMICK_INK_DRAGON));
    TEST_ASSERT_EQUAL_INT(1, count_ougi_events(g, OUGI_INK_DRAGON));
    TEST_ASSERT_EQUAL_INT32_MESSAGE(12, g->internal.ougi_counter[OUGI_INK_DRAGON],
                                    "surplus orbs bank at most one further dragon");

    const EntityId id = find_gimmick(g, GIMMICK_INK_DRAGON, 0);
    const GameVec2 head = game_ink_dragon_point(game_transform(g, id), game_gimmick(g, id), 0.0f);
    TEST_ASSERT_EQUAL_FLOAT(game_transform(g, id)->x, head.x);
    TEST_ASSERT_EQUAL_FLOAT(game_transform(g, id)->y, head.y);

    g->internal.ougi_counter[OUGI_INK_DRAGON] = 0;
    int hits[4] = {0};
    int32_t last[4] = {5000, 5000, 5000, 5000};
    for (int t = 0; t < 200; ++t) {
        hold_cursor(g, 640.0f, 640.0f, 1);
        for (int i = 0; i < 4; ++i) {
            const int32_t hp = game_health(g, pack[i])->hp;
            hits[i] += last[i] - hp >= 70 ? 1 : 0;
            last[i] = hp;
        }
    }
    for (int i = 0; i < 4; ++i) {
        TEST_ASSERT_EQUAL_INT(1, hits[i]);
    }
    TEST_ASSERT_EQUAL_INT(0, count_gimmicks(g, GIMMICK_INK_DRAGON));
    game_destroy(g);
}

/* Every art, every card at its maximum and an endless act: the worst case for feedback loops. */
static void test_all_arts_together_stay_bounded_and_deterministic(void)
{
    uint64_t hashes[2] = {0, 0};
    for (int pass = 0; pass < 2; ++pass) {
        RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_EMBER, UINT64_C(0x0ca6));
        cfg.endless_loop = 2;
        GameState *g = game_create(&cfg);
        TEST_ASSERT_NOT_NULL(g);
        for (int id = 0; id < (int)UPG_COUNT; ++id) {
            for (int lv = 0; lv < 3; ++lv) {
                (void)roguelike_grant_upgrade(g, (UpgradeId)id);
            }
        }
        for (int id = 0; id < (int)OUGI_COUNT; ++id) {
            TEST_ASSERT_TRUE(roguelike_grant_ougi(g, (OugiId)id));
        }
        game_debug_start_act(g, 8);
        game_debug_start_wave(g, 2);
        g->run.wave_quota = 100000;
        for (int t = 0; t < 900; ++t) {
            g->shrines[0].hp = g->shrines[0].max_hp;
            const BrushInput in = game_autoplay_input(g);
            game_step(g, &in, NULL);
            TEST_ASSERT_TRUE(ecs_alive_count(&g->ecs) < ECS_MAX_ENTITIES / 2);
            TEST_ASSERT_TRUE(count_events(g, EV_OUGI) <= (int)OUGI_COUNT + 2);
        }
        TEST_ASSERT_EQUAL_UINT32(0, g->dropped_events);
        TEST_ASSERT_TRUE(fluid_validate_finite(&g->fluid));
        hashes[pass] = game_hash(g);
        game_destroy(g);
    }
    TEST_ASSERT_EQUAL_HEX64(hashes[0], hashes[1]);
}

/* ---------------------------------------------------------------- rewards */

static GameState *reward_game(BrushStyleId brush, uint64_t seed)
{
    const RunConfig cfg = meta_run_config_preset(brush, seed);
    GameState *g = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(g);
    game_debug_start_wave(g, 0);
    g->phase = RUN_PHASE_REWARD;
    return g;
}

static void own_recipe(GameState *g, OugiId id)
{
    UpgradeId parts[2];
    TEST_ASSERT_TRUE(game_ougi_recipe(id, parts));
    for (int p = 0; p < 2; ++p) {
        for (int lv = 0; lv < GAME_OUGI_RECIPE_LEVEL; ++lv) {
            TEST_ASSERT_TRUE(roguelike_grant_upgrade(g, parts[p]));
        }
    }
}

static void test_ready_ougi_takes_slot_zero_and_waits_until_taken(void)
{
    for (uint64_t seed = 1; seed <= 60; ++seed) {
        GameState *g = reward_game((BrushStyleId)(seed % 3), seed);
        own_recipe(g, OUGI_PHOENIX_DANCE);
        own_recipe(g, OUGI_INK_DRAGON);
        bool shown[OUGI_COUNT] = {false};
        for (int offer = 0; offer < 4; ++offer) {
            rewards_generate_offer(g);
            const RewardOffer *off = &g->run.reward;
            TEST_ASSERT_EQUAL_INT32(3, off->choice_count);
            TEST_ASSERT_TRUE(off->choice_is_ougi[0]);
            TEST_ASSERT_FALSE(off->choice_gold[0]);
            TEST_ASSERT_FALSE(off->choice_is_ougi[1] || off->choice_is_ougi[2]);
            TEST_ASSERT_NOT_EQUAL_INT32(off->choice_ids[1], off->choice_ids[2]);
            TEST_ASSERT_TRUE_MESSAGE(game_ougi_axis((OugiId)off->choice_ids[0]) !=
                                             game_upgrade_axis((UpgradeId)off->choice_ids[1]) ||
                                         game_ougi_axis((OugiId)off->choice_ids[0]) !=
                                             game_upgrade_axis((UpgradeId)off->choice_ids[2]),
                                     "the offer must still span two axes");
            shown[off->choice_ids[0]] = true;
            if (offer == 1) {
                TEST_ASSERT_TRUE(shown[OUGI_PHOENIX_DANCE] && shown[OUGI_INK_DRAGON]);
            }
        }

        const OugiId taken = (OugiId)g->run.reward.choice_ids[0];
        const GameCommand pick = {.type = CMD_PICK_REWARD, .arg = 0};
        game_step(g, NULL, &pick);
        TEST_ASSERT_TRUE(game_has_ougi(g, taken));
        TEST_ASSERT_EQUAL_INT32((int32_t)taken, g->events[0].value);
        TEST_ASSERT_EQUAL_HEX32(EVF_REWARD_OUGI, g->events[0].flags);

        g->phase = RUN_PHASE_REWARD;
        rewards_generate_offer(g);
        TEST_ASSERT_TRUE(g->run.reward.choice_is_ougi[0]);
        TEST_ASSERT_NOT_EQUAL_INT32((int32_t)taken, g->run.reward.choice_ids[0]);
        game_destroy(g);
    }
}

static void test_reroll_keeps_an_ougi_on_offer(void)
{
    for (uint64_t seed = 1; seed <= 60; ++seed) {
        GameState *g = reward_game((BrushStyleId)(seed % 3), seed);
        own_recipe(g, OUGI_SCORCHED_EARTH);
        rewards_generate_offer(g);
        const RewardOffer before = g->run.reward;
        const GameCommand reroll = {.type = CMD_REROLL_REWARD, .arg = 0};
        game_step(g, NULL, &reroll);
        const RewardOffer *after = &g->run.reward;
        TEST_ASSERT_EQUAL_INT32(0, g->run.rerolls_left);
        TEST_ASSERT_TRUE(after->choice_is_ougi[0]);
        TEST_ASSERT_EQUAL_INT32((int32_t)OUGI_SCORCHED_EARTH, after->choice_ids[0]);
        TEST_ASSERT_EQUAL_INT32(3, after->choice_count);
        TEST_ASSERT_TRUE(after->choice_ids[1] != before.choice_ids[1] ||
                         after->choice_ids[2] != before.choice_ids[2]);
        TEST_ASSERT_TRUE(after->choice_ids[1] != before.choice_ids[1] &&
                         after->choice_ids[1] != before.choice_ids[2]);
        game_destroy(g);
    }
}

static void test_ougi_is_still_offered_when_every_card_is_maxed(void)
{
    GameState *g = reward_game(BRUSH_STYLE_HEAVY, 5);
    for (int id = 0; id < (int)UPG_COUNT; ++id) {
        for (int lv = 0; lv < 3; ++lv) {
            TEST_ASSERT_TRUE(roguelike_grant_upgrade(g, (UpgradeId)id));
        }
    }
    g->run.rerolls_left = 2;
    for (int n = 0; n < (int)OUGI_COUNT; ++n) {
        rewards_generate_offer(g);
        TEST_ASSERT_EQUAL_INT(REWARD_KIND_UPGRADE, g->run.reward.kind);
        TEST_ASSERT_EQUAL_INT32(1, g->run.reward.choice_count);
        TEST_ASSERT_TRUE(g->run.reward.choice_is_ougi[0]);
        TEST_ASSERT_EQUAL(n + 1 < (int)OUGI_COUNT, rewards_can_reroll(g));
        TEST_ASSERT_TRUE(roguelike_grant_ougi(g, (OugiId)g->run.reward.choice_ids[0]));
    }
    rewards_generate_offer(g);
    TEST_ASSERT_EQUAL_INT(REWARD_KIND_FALLBACK, g->run.reward.kind);
    game_destroy(g);
}

static int gold_slot(const GameState *g)
{
    int slot = -1;
    for (int i = 0; i < g->run.reward.choice_count; ++i) {
        if (g->run.reward.choice_gold[i]) {
            TEST_ASSERT_EQUAL_INT_MESSAGE(-1, slot, "at most one gold card per offer");
            slot = i;
        }
    }
    return slot;
}

static void test_gold_boon_guarantees_one_two_level_card_once(void)
{
    int lucky = 0;
    for (uint64_t seed = 1; seed <= 300; ++seed) {
        GameState *g = reward_game((BrushStyleId)(seed % 3), seed);
        own_recipe(g, OUGI_TENGU_HAIL);
        g->run.pending_boon = BOON_GOLD_CARD;
        rewards_generate_offer(g);
        TEST_ASSERT_EQUAL_INT(BOON_NONE, g->run.pending_boon);
        TEST_ASSERT_TRUE(gold_slot(g) >= 0);

        const GameCommand reroll = {.type = CMD_REROLL_REWARD, .arg = 0};
        game_step(g, NULL, &reroll);
        const int slot = gold_slot(g);
        TEST_ASSERT_TRUE_MESSAGE(slot >= 0, "a reroll must not eat the boon");
        TEST_ASSERT_FALSE(g->run.reward.choice_is_ougi[slot]);
        const UpgradeId card = (UpgradeId)g->run.reward.choice_ids[slot];
        const uint8_t level = game_upgrade_level(g, card);
        TEST_ASSERT_EQUAL_UINT8(level + 2u, g->run.reward.choice_next_level[slot]);
        TEST_ASSERT_TRUE(level + 2u <= game_upgrade_max_level(card));

        const GameCommand pick = {.type = CMD_PICK_REWARD, .arg = slot};
        game_step(g, NULL, &pick);
        TEST_ASSERT_EQUAL_UINT8(level + 2u, game_upgrade_level(g, card));
        TEST_ASSERT_EQUAL_HEX32(EVF_REWARD_GOLD, g->events[0].flags);

        g->phase = RUN_PHASE_REWARD;
        rewards_generate_offer(g);
        lucky += gold_slot(g) >= 0 ? 1 : 0;
        game_destroy(g);
    }
    TEST_ASSERT_INT_WITHIN_MESSAGE(12, 18, lucky, "about 6% of ordinary offers carry a gold card");
}

static void test_a_reroll_keeps_gold_when_only_the_shown_card_can_be_gold(void)
{
    for (uint64_t seed = 1; seed <= 40; ++seed) {
        GameState *g = reward_game(BRUSH_STYLE_HEAVY, seed);
        for (int id = 0; id < (int)UPG_COUNT; ++id) {
            const int levels = id == (int)UPG_TAILWIND ? 1 : 2;
            for (int lv = 0; lv < levels; ++lv) {
                TEST_ASSERT_TRUE(roguelike_grant_upgrade(g, (UpgradeId)id));
            }
        }
        g->run.ougi_mask = (UINT32_C(1) << OUGI_COUNT) - 1u;
        g->run.pending_boon = BOON_GOLD_CARD;
        g->run.rerolls_left = 1;
        rewards_generate_offer(g);
        TEST_ASSERT_TRUE(gold_slot(g) >= 0);
        const GameCommand reroll = {.type = CMD_REROLL_REWARD, .arg = 0};
        game_step(g, NULL, &reroll);
        const int slot = gold_slot(g);
        TEST_ASSERT_TRUE(slot >= 0);
        TEST_ASSERT_EQUAL_INT32(UPG_TAILWIND, g->run.reward.choice_ids[slot]);
        game_destroy(g);
    }
}

static void test_gold_boon_waits_when_no_card_has_two_levels_left(void)
{
    GameState *g = reward_game(BRUSH_STYLE_HEAVY, 9);
    for (int id = 0; id < (int)UPG_COUNT; ++id) {
        for (int lv = 0; lv < 2; ++lv) {
            TEST_ASSERT_TRUE(roguelike_grant_upgrade(g, (UpgradeId)id));
        }
    }
    g->run.ougi_mask = (UINT32_C(1) << OUGI_COUNT) - 1u;
    g->run.pending_boon = BOON_GOLD_CARD;
    rewards_generate_offer(g);
    TEST_ASSERT_EQUAL_INT(-1, gold_slot(g));
    TEST_ASSERT_EQUAL_INT(BOON_GOLD_CARD, g->run.pending_boon);
    game_destroy(g);
}

static void test_double_pick_boon_grants_two_picks_then_starts_the_wave(void)
{
    GameState *g = reward_game(BRUSH_STYLE_QUILL, 21);
    g->run.pending_boon = BOON_DOUBLE_PICK;
    rewards_generate_offer(g);
    TEST_ASSERT_EQUAL_INT(BOON_NONE, g->run.pending_boon);
    TEST_ASSERT_EQUAL_INT32(1, g->run.extra_picks);

    const GameCommand pick = {.type = CMD_PICK_REWARD, .arg = 1};
    game_step(g, NULL, &pick);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_REWARD, g->phase);
    TEST_ASSERT_EQUAL_INT(REWARD_KIND_UPGRADE, g->run.reward.kind);
    TEST_ASSERT_EQUAL_INT32(0, g->run.extra_picks);
    game_step(g, NULL, &pick);
    TEST_ASSERT_TRUE(g->phase == RUN_PHASE_PLAYING || g->run.reward.kind == REWARD_KIND_OMEN);

    int32_t levels = 0;
    for (int32_t i = 0; i < g->run.upgrade_count; ++i) {
        levels += g->run.upgrades[i].level;
    }
    TEST_ASSERT_TRUE(levels >= 2);
    game_destroy(g);
}

static int recipe_progress_after(const GameState *g, UpgradeId id, int add)
{
    int best = 0;
    for (int o = 0; o < (int)OUGI_COUNT; ++o) {
        UpgradeId p[2];
        if (!game_ougi_recipe((OugiId)o, p) || (p[0] != id && p[1] != id)) {
            continue;
        }
        const UpgradeId partner = p[0] == id ? p[1] : p[0];
        const int own = game_upgrade_level(g, id);
        const int other = game_upgrade_level(g, partner);
        if (own >= GAME_OUGI_RECIPE_LEVEL) {
            continue;
        }
        const int capped = own + add > GAME_OUGI_RECIPE_LEVEL ? GAME_OUGI_RECIPE_LEVEL : own + add;
        const int progress =
            capped + (other > GAME_OUGI_RECIPE_LEVEL ? GAME_OUGI_RECIPE_LEVEL : other);
        best = progress > best ? progress : best;
    }
    return best;
}

static int runs_reaching_ougi(int runs, bool attentive)
{
    GameState *g = reward_game(BRUSH_STYLE_HEAVY, 1);
    int reached = 0;
    for (int r = 0; r < runs; ++r) {
        g->config.brush_style = (BrushStyleId)(r % 3);
        g->rng = (uint64_t)r * UINT64_C(7919) + 1u;
        uint64_t whim = g->rng ^ UINT64_C(0x9e37);
        memset(&g->run, 0, sizeof g->run);
        g->internal.first_reward_offered = false;
        g->internal.ougi_offer_next = 0;
        for (int reward = 0; reward < 9 && g->run.ougi_mask == 0u; ++reward) {
            rewards_generate_offer(g);
            const RewardOffer *off = &g->run.reward;
            int pick = (int)(ink_rng_next(&whim) % (uint64_t)off->choice_count);
            int best = 0;
            for (int i = 0; attentive && i < off->choice_count; ++i) {
                const int value = recipe_progress_after(g, (UpgradeId)off->choice_ids[i],
                                                        off->choice_gold[i] ? 2 : 1);
                if (!off->choice_is_ougi[i] && value > best) {
                    best = value;
                    pick = i;
                }
            }
            if (off->choice_is_ougi[0]) {
                pick = 0;
            }
            if (off->choice_is_ougi[pick]) {
                TEST_ASSERT_TRUE(roguelike_grant_ougi(g, (OugiId)off->choice_ids[pick]));
            } else {
                const int levels = off->choice_gold[pick] ? 2 : 1;
                for (int lv = 0; lv < levels; ++lv) {
                    TEST_ASSERT_TRUE(roguelike_grant_upgrade(g, (UpgradeId)off->choice_ids[pick]));
                }
            }
        }
        reached += g->run.ougi_mask != 0u ? 1 : 0;
    }
    game_destroy(g);
    return reached;
}

static void test_nine_rewards_reach_an_ougi_for_attentive_players_more_than_random_ones(void)
{
    const int runs = 900;
    const int attentive = runs_reaching_ougi(runs, true);
    const int random = runs_reaching_ougi(runs, false);
    TEST_ASSERT_TRUE(attentive >= runs * 60 / 100 && attentive <= runs * 80 / 100);
    TEST_ASSERT_TRUE(random >= runs * 8 / 100 && random <= runs * 25 / 100);
}

/* ---------------------------------------------------------------- stage mechanisms */

/* Scribbles over a point; returns the tick on which `type` fired, or -1. */
static int scribble_until(GameState *g, float x, float y, GameEventType type, int max_ticks)
{
    float px = x;
    float py = y;
    for (int t = 0; t < max_ticks; ++t) {
        const float a = (float)t * 0.24f;
        const BrushInput in = {.mx = x + cosf(a) * 20.0f,
                               .my = y + sinf(a) * 20.0f,
                               .pmx = px,
                               .pmy = py,
                               .paint = true};
        px = in.mx;
        py = in.my;
        game_step(g, &in, NULL);
        if (count_events(g, type) > 0) {
            return t;
        }
    }
    return -1;
}

static void test_shishiodoshi_fills_tips_and_returns_shots(void)
{
    for (int b = 0; b < (int)BRUSH_STYLE_COUNT; ++b) {
        GameState *g = quiet_arena(0);
        game_sandbox_set_brush(g, (BrushStyleId)b);
        const EntityId spout = find_gimmick(g, GIMMICK_SHISHIODOSHI, 0);
        const TransformComp *tr = game_transform(g, spout);
        TEST_ASSERT_TRUE(hypotf(tr->x - 640.0f, tr->y - 360.0f) >= 120.0f);

        const int tip = scribble_until(g, tr->x, tr->y, EV_SHISHIODOSHI, 300);
        TEST_ASSERT_TRUE(tip >= 110 && tip <= 260);
        TEST_ASSERT_EQUAL_INT32(1, g->run.stats.shishiodoshi_tips);

        int returned = 0;
        for (int t = 0; t < 110; ++t) {
            if (t >= 10 && t <= 50 && t % 10 == 0) {
                (void)game_debug_spawn_projectile(g, PROJ_ARROW, 640.0f, 600.0f, 0.0f, -250.0f);
            }
            game_step(g, NULL, NULL);
            returned += count_events(g, EV_DEFLECT);
        }
        TEST_ASSERT_TRUE(returned >= 4);
        TEST_ASSERT_EQUAL_INT32(g->shrines[0].max_hp, g->shrines[0].hp);

        /* Cooldown: ink straight after the tip is refused, later it fills again. */
        TEST_ASSERT_EQUAL_FLOAT(0.0f, game_gimmick(g, spout)->param_a);
        TEST_ASSERT_TRUE(game_gimmick(g, spout)->param_b > 0.0f);
        game_destroy(g);
    }
}

static void test_neglected_shishiodoshi_leaks_slowly(void)
{
    GameState *g = quiet_arena(0);
    const EntityId spout = find_gimmick(g, GIMMICK_SHISHIODOSHI, 1);
    game_gimmick_mut(g, spout)->param_a = 0.5f;
    hold_cursor(g, 640.0f, 200.0f, 120);
    TEST_ASSERT_TRUE(game_gimmick(g, spout)->param_a < 0.45f);
    TEST_ASSERT_TRUE(game_gimmick(g, spout)->param_a > 0.25f);
    game_destroy(g);
}

static void test_torii_blesses_each_returned_shot_once(void)
{
    GameState *g = quiet_arena(1);
    TEST_ASSERT_EQUAL_INT(2, count_gimmicks(g, GIMMICK_TORII_GATE));
    const EntityId target = spawn_tough(g, ENEMY_ARCHER, 100.0f, 360.0f);
    const EntityId through = spawn_returned(g, 460.0f, 360.0f, -500.0f, 0.0f);
    const EntityId above = spawn_returned(g, 460.0f, 270.0f, -500.0f, 0.0f);
    const EntityId hostile = game_debug_spawn_projectile(g, PROJ_ARROW, 300.0f, 352.0f, 250.0f, 0);
    (void)target;
    int blessings = 0;
    for (int t = 0; t < 26; ++t) {
        hold_cursor(g, 640.0f, 640.0f, 1);
        blessings += count_events(g, EV_TORII_BLESS);
    }
    TEST_ASSERT_EQUAL_INT(1, blessings);
    TEST_ASSERT_EQUAL_INT32(1, g->run.stats.torii_blessings);
    TEST_ASSERT_TRUE(game_proj(g, through)->blessed);
    TEST_ASSERT_EQUAL_INT32(1, game_proj(g, through)->pierce);
    TEST_ASSERT_FALSE(game_proj(g, above)->blessed);
    TEST_ASSERT_FALSE(game_proj(g, hostile)->blessed);

    game_velocity_mut(g, through)->vx = 500.0f;
    game_transform_mut(g, through)->x = 340.0f;
    ProjComp *p = game_proj_mut(g, through);
    p->trail_n = 0;
    hold_cursor(g, 640.0f, 640.0f, 12);
    TEST_ASSERT_EQUAL_INT32(1, g->run.stats.torii_blessings);
    game_destroy(g);
}

static void test_a_foe_right_behind_the_gate_still_meets_the_blessed_shot(void)
{
    GameState *g = quiet_arena(1);
    const EntityId foe = spawn_tough(g, ENEMY_ARCHER, 350.0f, 360.0f);
    (void)spawn_returned(g, 460.0f, 360.0f, -500.0f, 0.0f);
    int32_t blessed = 0;
    for (int t = 0; t < 20 && game_health(g, foe)->hp == 5000; ++t) {
        hold_cursor(g, 640.0f, 640.0f, 1);
        blessed += count_events(g, EV_TORII_BLESS);
    }
    TEST_ASSERT_EQUAL_INT32(1, blessed);
    TEST_ASSERT_TRUE(game_health(g, foe)->hp < 5000);
    game_destroy(g);
}

static void light_pillar(GameState *g, int nth, int ch)
{
    const TransformComp *tr = game_transform(g, find_gimmick(g, GIMMICK_SPIRIT_PILLAR, nth));
    float dye[FLUID_MAX_CHANNELS] = {0};
    dye[ch] = 1.6f;
    fluid_splat(&g->fluid, tr->x, tr->y, 5.0f, 0.0f, 0.0f, dye);
}

static void test_three_pillars_of_one_element_burst_the_triangle(void)
{
    for (int ch = 1; ch <= 2; ++ch) {
        GameState *g = quiet_arena(2);
        const EntityId inside = spawn_tough(g, ENEMY_ARCHER, 640.0f, 250.0f);
        const EntityId outside = spawn_tough(g, ENEMY_ARCHER, 150.0f, 200.0f);
        light_pillar(g, 0, ch);
        light_pillar(g, 1, ch);
        light_pillar(g, 2, 3 - ch);
        hold_cursor(g, 640.0f, 640.0f, 3);
        TEST_ASSERT_EQUAL_INT32_MESSAGE(0, g->run.stats.pillar_trinities, "mixed elements");

        for (int t = 0; t < 20; ++t) {
            hold_cursor(g, 640.0f, 640.0f, 1);
        }
        const EntityId shot = game_debug_spawn_projectile(g, PROJ_ARROW, 700.0f, 430.0f, 0, 180.0f);
        light_pillar(g, 2, ch);
        hold_cursor(g, 640.0f, 640.0f, 1);
        TEST_ASSERT_EQUAL_INT(1, count_events(g, EV_PILLAR_TRINITY));
        TEST_ASSERT_EQUAL_INT32(1, g->run.stats.pillar_trinities);
        TEST_ASSERT_TRUE(game_health(g, inside)->hp <= 5000 - 90);
        TEST_ASSERT_EQUAL_INT32(5000, game_health(g, outside)->hp);
        TEST_ASSERT_TRUE(game_proj(g, shot)->deflected);

        for (int k = 0; k < 3; ++k) {
            light_pillar(g, k, ch);
        }
        hold_cursor(g, 640.0f, 640.0f, 60);
        for (int k = 0; k < 3; ++k) {
            const GimmickComp *gim = game_gimmick(g, find_gimmick(g, GIMMICK_SPIRIT_PILLAR, k));
            TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0.0f, gim->timer, "pillars stay dark after the burst");
        }
        TEST_ASSERT_TRUE(g->internal.pillar_trinity_cd > 8.0f);
        game_destroy(g);
    }
}

static void test_act_fixtures_survive_wave_changes_and_act_changes_replace_them(void)
{
    static const struct {
        GimmickKind kind;
        int count;
    } k_fixtures[GAME_MAIN_ACT_COUNT] = {
        {GIMMICK_SHISHIODOSHI, 2}, {GIMMICK_TORII_GATE, 2}, {GIMMICK_SPIRIT_PILLAR, 3}};
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    for (int32_t act = 0; act < 6; ++act) {
        game_debug_start_act(g, act);
        for (int32_t wave = 0; wave < GAME_BOSS_WAVE_INDEX; ++wave) {
            game_debug_start_wave(g, wave);
            game_debug_force_wave_clear(g);
            for (int t = 0; t < 70; ++t) {
                game_step(g, NULL, NULL);
            }
            TEST_ASSERT_EQUAL_INT(RUN_PHASE_REWARD, g->phase);
            for (int k = 0; k < GAME_MAIN_ACT_COUNT; ++k) {
                const int want = k == act % GAME_MAIN_ACT_COUNT ? k_fixtures[k].count : 0;
                TEST_ASSERT_EQUAL_INT(want, count_gimmicks(g, k_fixtures[k].kind));
            }
        }
    }
    game_destroy(g);
}

/* ---------------------------------------------------------------- hints */

static int count_hint(const GameState *g, HintId id)
{
    int n = 0;
    for (int32_t i = 0; i < g->event_count; ++i) {
        n += g->events[i].type == EV_HINT_TRIGGER && g->events[i].value == (int32_t)id ? 1 : 0;
    }
    return n;
}

static void test_mechanism_hints_appear_once_when_first_relevant(void)
{
    GameState *g = quiet_arena(0);
    hold_cursor(g, 640.0f, 640.0f, 10);
    TEST_ASSERT_EQUAL_INT(0, count_hint(g, HINT_SHISHIODOSHI));
    game_gimmick_mut(g, find_gimmick(g, GIMMICK_SHISHIODOSHI, 0))->param_a = 0.4f;
    hold_cursor(g, 640.0f, 640.0f, 1);
    TEST_ASSERT_EQUAL_INT(1, count_hint(g, HINT_SHISHIODOSHI));
    hold_cursor(g, 640.0f, 640.0f, 1);
    TEST_ASSERT_EQUAL_INT(0, count_hint(g, HINT_SHISHIODOSHI));

    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){.type = EV_TREASURE, .value = TREASURE_EV_ESCAPED});
    hints_check_tick(g);
    TEST_ASSERT_EQUAL_INT(0, count_hint(g, HINT_TREASURE));
    (void)game_push_event(g, (GameEvent){.type = EV_TREASURE, .value = TREASURE_EV_APPEAR});
    hints_check_tick(g);
    TEST_ASSERT_EQUAL_INT(1, count_hint(g, HINT_TREASURE));

    own_recipe(g, OUGI_RAIJIN_CALL);
    g->phase = RUN_PHASE_REWARD;
    g->event_count = 0;
    rewards_generate_offer(g);
    TEST_ASSERT_EQUAL_INT(1, count_hint(g, HINT_OUGI));

    g->run.reward.kind = REWARD_KIND_OMEN;
    hints_check_offer(g);
    hints_check_offer(g);
    TEST_ASSERT_EQUAL_INT(1, count_hint(g, HINT_OMEN));
    game_destroy(g);

    g = quiet_arena(1);
    hold_cursor(g, 640.0f, 640.0f, 5);
    TEST_ASSERT_EQUAL_INT(0, count_hint(g, HINT_TORII));
    (void)spawn_returned(g, 700.0f, 200.0f, 200.0f, 0.0f);
    hold_cursor(g, 640.0f, 640.0f, 1);
    TEST_ASSERT_EQUAL_INT(1, count_hint(g, HINT_TORII));
    game_destroy(g);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_fire_kills_release_firebirds_that_hunt_the_next_foe);
    RUN_TEST(test_a_new_foe_does_not_inherit_the_bite_of_the_one_before);
    RUN_TEST(test_burning_ink_incinerates_hostile_shots_and_refunds_ink);
    RUN_TEST(test_ten_zaps_call_raijin_onto_every_marked_foe);
    RUN_TEST(test_every_cyclone_ends_in_a_burst_under_storm_eye);
    RUN_TEST(test_each_slam_scatters_six_stones_up_to_a_cap);
    RUN_TEST(test_walking_typhoon_doubles_duration_and_follows_the_brush);
    RUN_TEST(test_selfless_state_slows_foes_and_their_shots_only);
    RUN_TEST(test_twelve_orbs_send_one_dragon_through_the_densest_group);
    RUN_TEST(test_all_arts_together_stay_bounded_and_deterministic);
    RUN_TEST(test_ready_ougi_takes_slot_zero_and_waits_until_taken);
    RUN_TEST(test_reroll_keeps_an_ougi_on_offer);
    RUN_TEST(test_ougi_is_still_offered_when_every_card_is_maxed);
    RUN_TEST(test_gold_boon_guarantees_one_two_level_card_once);
    RUN_TEST(test_gold_boon_waits_when_no_card_has_two_levels_left);
    RUN_TEST(test_a_reroll_keeps_gold_when_only_the_shown_card_can_be_gold);
    RUN_TEST(test_double_pick_boon_grants_two_picks_then_starts_the_wave);
    RUN_TEST(test_nine_rewards_reach_an_ougi_for_attentive_players_more_than_random_ones);
    RUN_TEST(test_shishiodoshi_fills_tips_and_returns_shots);
    RUN_TEST(test_neglected_shishiodoshi_leaks_slowly);
    RUN_TEST(test_torii_blesses_each_returned_shot_once);
    RUN_TEST(test_a_foe_right_behind_the_gate_still_meets_the_blessed_shot);
    RUN_TEST(test_three_pillars_of_one_element_burst_the_triangle);
    RUN_TEST(test_act_fixtures_survive_wave_changes_and_act_changes_replace_them);
    RUN_TEST(test_mechanism_hints_appear_once_when_first_relevant);
    return UNITY_END();
}
