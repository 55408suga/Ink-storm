#include "combat/damage.h"
#include "core.h"
#include "enemies/boss_break.h"
#include "enemies/enemy_defs.h"
#include "enemies/projectiles.h"
#include "game.h"
#include "player/player_skills.h"
#include "roguelike/relics.h"
#include "roguelike/stage_gimmicks.h"
#include "roguelike/wave_script.h"
#include "roguelike/waves.h"
#include "test_game_util.h"
#include "test_shard.h"
#include "unity.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

void setUp(void) {}

void tearDown(void) {}

static void advance_aftermath(GameState *g)
{
    for (int i = 0; i < 65 && g->phase == RUN_PHASE_WAVE_AFTERMATH; ++i) {
        game_step(g, NULL, NULL);
    }
}

/* A reaction or slam on the winning tick starts a hitstop, and the clear resolves when it ends. */
static void step_until_cleared(GameState *g)
{
    for (int i = 0; i < 10 && g->phase == RUN_PHASE_PLAYING; ++i) {
        game_step(g, NULL, NULL);
    }
}

static void advance_act_transition(GameState *g)
{
    for (int i = 0; i < 130 && g->phase == RUN_PHASE_ACT_TRANSITION; ++i) {
        game_step(g, NULL, NULL);
    }
}

static void assert_boss_alive_kind(const GameState *g, EnemyDefId expected_boss)
{
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, g->run.boss_id.index);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, g->run.boss_id));
    const EnemyComp *ben = game_enemy(g, g->run.boss_id);
    TEST_ASSERT_NOT_NULL(ben);
    TEST_ASSERT_EQUAL_INT(expected_boss, ben->def_id);
    const HealthComp *bhp = game_health(g, g->run.boss_id);
    TEST_ASSERT_NOT_NULL(bhp);
    TEST_ASSERT_GREATER_THAN_INT32(0, bhp->hp);
}

static int32_t count_projectiles(const GameState *g)
{
    int32_t n = 0;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
            ++n;
        }
    }
    return n;
}

static void clear_enemies_and_projs(GameState *g)
{
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        if (ecs_has_mask(&g->ecs, id, COMP_ENEMY) || ecs_has_mask(&g->ecs, id, COMP_PROJ) ||
            ecs_has_mask(&g->ecs, id, COMP_INK_ORB)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);
    g->internal.spawn_cd = 999.0f;
}

static void test_three_acts_boss_relic_and_transitions(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_EQUAL_INT32(GAME_MAIN_ACT_COUNT, g->run.act_count);
    TEST_ASSERT_EQUAL_INT32(0, g->run.act_index);
    TEST_ASSERT_EQUAL_INT32(0, g->run.relic_count);

    /* Act 1 boss (O-Tengu) defeat -> Shrine HP +3 (capped at max_hp) -> relic 3-choice. */
    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_PLAYING, g->phase);
    g->shrines[0].hp = g->shrines[0].max_hp - 4;
    game_debug_force_wave_clear(g);
    step_until_cleared(g);

    TEST_ASSERT_EQUAL_INT(RUN_PHASE_WAVE_AFTERMATH, g->phase);
    TEST_ASSERT_EQUAL_INT32(1, g->run.acts_cleared);
    TEST_ASSERT_EQUAL_INT32(g->shrines[0].max_hp - 1, g->shrines[0].hp);

    advance_aftermath(g);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_REWARD, g->phase);
    TEST_ASSERT_EQUAL_INT(REWARD_KIND_RELIC, g->run.reward.kind);
    TEST_ASSERT_EQUAL_INT32(GAME_MAX_REWARD_CHOICES, g->run.reward.choice_count);
    TEST_ASSERT_FALSE(g->run.reward.repair_available);

    const RelicId picked0 = (RelicId)g->run.reward.choice_ids[0];
    TEST_ASSERT_TRUE((unsigned)picked0 < (unsigned)RELIC_COUNT);
    TEST_ASSERT_NOT_EQUAL_INT32(g->run.reward.choice_ids[0], g->run.reward.choice_ids[1]);
    TEST_ASSERT_NOT_EQUAL_INT32(g->run.reward.choice_ids[0], g->run.reward.choice_ids[2]);
    TEST_ASSERT_NOT_EQUAL_INT32(g->run.reward.choice_ids[1], g->run.reward.choice_ids[2]);

    const GameCommand pick0 = {.type = CMD_PICK_REWARD, .arg = 0};
    game_step(g, NULL, &pick0);

    TEST_ASSERT_EQUAL_INT32(1, g->run.relic_count);
    TEST_ASSERT_TRUE(game_has_relic(g, picked0));
    TEST_ASSERT_EQUAL_INT32(1, g->run.act_index);
    TEST_ASSERT_EQUAL_INT32(0, g->run.wave_index);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_ACT_TRANSITION, g->phase);
    bool saw_relic_pick = false;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_REWARD_PICK && g->events[i].value == (int32_t)picked0 &&
            (g->events[i].flags & EVF_REWARD_RELIC) != 0u) {
            saw_relic_pick = true;
        }
    }
    TEST_ASSERT_TRUE(saw_relic_pick);

    /* Act 2 transition -> Act 2 boss (Nue) defeat -> relic reroll + pick -> Act 3 transition. */
    advance_act_transition(g);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_PLAYING, g->phase);
    TEST_ASSERT_EQUAL_INT32(1, g->run.act_index);

    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_NUE);
    g->shrines[0].hp = g->shrines[0].max_hp - 1;
    game_debug_force_wave_clear(g);
    step_until_cleared(g);
    TEST_ASSERT_EQUAL_INT32(g->shrines[0].max_hp, g->shrines[0].hp);
    TEST_ASSERT_EQUAL_INT32(2, g->run.acts_cleared);

    advance_aftermath(g);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_REWARD, g->phase);
    TEST_ASSERT_EQUAL_INT(REWARD_KIND_RELIC, g->run.reward.kind);

    const uint32_t serial_before = g->run.reward.serial;
    const GameCommand reroll = {.type = CMD_REROLL_REWARD, .arg = 0};
    game_step(g, NULL, &reroll);
    TEST_ASSERT_EQUAL_UINT32(serial_before + 1u, g->run.reward.serial);
    TEST_ASSERT_EQUAL_INT(REWARD_KIND_RELIC, g->run.reward.kind);

    const RelicId picked1 = (RelicId)g->run.reward.choice_ids[0];
    TEST_ASSERT_FALSE(game_has_relic(g, picked1));
    game_step(g, NULL, &pick0);
    TEST_ASSERT_EQUAL_INT32(2, g->run.relic_count);
    TEST_ASSERT_TRUE(game_has_relic(g, picked1));
    TEST_ASSERT_EQUAL_INT32(2, g->run.act_index);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_ACT_TRANSITION, g->phase);

    /* Act 3 transition -> Act 3 boss (Ippitsu-Ryu) defeat -> VICTORY. */
    advance_act_transition(g);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_PLAYING, g->phase);
    TEST_ASSERT_EQUAL_INT32(2, g->run.act_index);

    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_RYU);
    game_debug_force_wave_clear(g);
    step_until_cleared(g);
    TEST_ASSERT_EQUAL_INT32(3, g->run.acts_cleared);

    advance_aftermath(g);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_VICTORY, g->phase);
    TEST_ASSERT_TRUE(game_run_result(g).cleared);

    game_destroy(g);
}

static void test_boss_relic_fallback_advances_act(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    for (int i = 0; i < (int)RELIC_COUNT; ++i) {
        TEST_ASSERT_TRUE(roguelike_grant_relic(g, (RelicId)i));
    }
    TEST_ASSERT_EQUAL_INT32((int32_t)RELIC_COUNT, g->run.relic_count);

    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);
    game_debug_force_wave_clear(g);
    step_until_cleared(g);
    advance_aftermath(g);

    TEST_ASSERT_EQUAL_INT(RUN_PHASE_REWARD, g->phase);
    TEST_ASSERT_EQUAL_INT(REWARD_KIND_FALLBACK, g->run.reward.kind);
    TEST_ASSERT_EQUAL_INT32(0, g->run.reward.choice_count);
    TEST_ASSERT_TRUE(g->run.reward.repair_available);

    const GameCommand repair = {.type = CMD_REPAIR_SHRINE, .arg = 0};
    game_step(g, NULL, &repair);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_ACT_TRANSITION, g->phase);
    TEST_ASSERT_EQUAL_INT32(1, g->run.act_index);
    TEST_ASSERT_EQUAL_INT32(0, g->run.wave_index);

    game_destroy(g);
}

static void assert_no_solid_within_shrine_120px(const GameState *g)
{
    for (int gy = 1; gy < FLUID_H - 1; ++gy) {
        const float cy = ((float)gy + 0.5f) * FLUID_CELL_PX;
        const float dy = cy - 360.0f;
        for (int gx = 1; gx < FLUID_W - 1; ++gx) {
            const float cx = ((float)gx + 0.5f) * FLUID_CELL_PX;
            const float dx = cx - 640.0f;
            if (dx * dx + dy * dy <= 120.0f * 120.0f) {
                TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, cx, cy));
            }
        }
    }
}

static void test_act2_and_act3_terrain_solid_invariants(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* Act 2: Torii gates + 4 rock pillars. */
    stage_gimmicks_setup_act(g, 1);
    assert_no_solid_within_shrine_120px(g);

    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 384.0f, 328.0f));
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 384.0f, 392.0f));
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 896.0f, 328.0f));
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 896.0f, 392.0f));
    TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, 384.0f, 360.0f));
    TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, 896.0f, 360.0f));

    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 340.0f, 190.0f));
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 940.0f, 190.0f));
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 340.0f, 530.0f));
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 940.0f, 530.0f));

    /* Act 3: 2 upper rock pillars + 3 Spirit Pillars. */
    stage_gimmicks_setup_act(g, 2);
    assert_no_solid_within_shrine_120px(g);

    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 340.0f, 190.0f));
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 940.0f, 190.0f));
    TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, 340.0f, 530.0f));
    TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, 940.0f, 530.0f));

    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 640.0f, 130.0f));
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 441.0f, 475.0f));
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 839.0f, 475.0f));

    int32_t pillar_count = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            const GimmickComp *gim = game_gimmick(g, id);
            if (gim != NULL && gim->kind == (int32_t)GIMMICK_SPIRIT_PILLAR) {
                ++pillar_count;
            }
        }
    }
    TEST_ASSERT_EQUAL_INT32(3, pillar_count);

    game_destroy(g);
}

static void test_act3_spirit_pillar_and_mountain_wind(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    game_debug_start_act(g, 2);
    advance_act_transition(g);
    clear_enemies_and_projs(g);

    /* Find top spirit pillar at (640, 130). */
    EntityId top_pillar = {ECS_INVALID_INDEX, 0};
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        const GimmickComp *gim = game_gimmick(g, id);
        if (tr != NULL && gim != NULL && gim->kind == (int32_t)GIMMICK_SPIRIT_PILLAR &&
            fabsf(tr->x - 640.0f) < 2.0f && fabsf(tr->y - 130.0f) < 2.0f) {
            top_pillar = id;
            break;
        }
    }
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, top_pillar.index);

    /* Write fire = 0.5 into adjacent non-solid cell (640, 152) -> distance 22px in (16, 28]. */
    float *fire_ch = fluid_channel_mut(&g->fluid, 1);
    const int adj_x = (int)(640.0f / FLUID_CELL_PX);
    const int adj_y = (int)(152.0f / FLUID_CELL_PX);
    TEST_ASSERT_EQUAL_UINT8(0u, g->fluid.solid[adj_y * FLUID_W + adj_x]);
    fire_ch[adj_y * FLUID_W + adj_x] = 0.55f;

    stage_gimmicks_step(g);
    const GimmickComp *pgim = game_gimmick(g, top_pillar);
    TEST_ASSERT_NOT_NULL(pgim);
    TEST_ASSERT_EQUAL_INT((int)GIMMICK_ELEM_FIRE, pgim->elem_kind);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 6.0f, pgim->timer);

    /* Clear ambient fire and verify a 0.5s (30 ticks) pulse increases surrounding fire. */
    fluid_reset(&g->fluid);
    for (int t = 0; t < 29; ++t) {
        stage_gimmicks_step(g);
    }
    const float fire_before_pulse = fluid_channel_const(&g->fluid, 1)[adj_y * FLUID_W + adj_x];
    stage_gimmicks_step(g);
    const float fire_after_pulse = fluid_channel_const(&g->fluid, 1)[adj_y * FLUID_W + adj_x];
    TEST_ASSERT_TRUE(fire_after_pulse > fire_before_pulse + 0.05f);

    /* Switch to Storm while lit by bathing adjacent cell with storm = 0.6. */
    fluid_reset(&g->fluid);
    float *storm_ch = fluid_channel_mut(&g->fluid, 2);
    storm_ch[adj_y * FLUID_W + adj_x] = 0.65f;
    stage_gimmicks_step(g);
    TEST_ASSERT_EQUAL_INT((int)GIMMICK_ELEM_STORM, pgim->elem_kind);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 6.0f, pgim->timer);

    /* Mountain wind: advance until EV_WIND_TELEGRAPH fires, then 90 ticks later verify upwind band
     * velocity. */
    bool saw_telegraph = false;
    int32_t wind_dir = -1;
    for (int t = 0; t < 700; ++t) {
        game_step(g, NULL, NULL);
        TEST_ASSERT_TRUE(fluid_validate_finite(&g->fluid));
        for (int32_t e = 0; e < g->event_count; ++e) {
            if (g->events[e].type == EV_WIND_TELEGRAPH) {
                saw_telegraph = true;
                wind_dir = g->events[e].value;
                break;
            }
        }
        if (saw_telegraph) {
            break;
        }
    }
    TEST_ASSERT_TRUE(saw_telegraph);
    TEST_ASSERT_TRUE(wind_dir >= 0 && wind_dir < 4);

    /* Advance 90 ticks (1.5s telegraph) + 15 ticks into active blow. */
    for (int t = 0; t < 105; ++t) {
        game_step(g, NULL, NULL);
        TEST_ASSERT_TRUE(fluid_validate_finite(&g->fluid));
    }
    TEST_ASSERT_TRUE(g->internal.wind_active_t > 0.0f);

    float sample_u = 0.0f;
    float sample_v = 0.0f;
    if (wind_dir == 0) {
        fluid_sample(&g->fluid, 80.0f, 360.0f, &sample_u, &sample_v, NULL);
        TEST_ASSERT_TRUE(sample_u > 3.0f);
    } else if (wind_dir == 1) {
        fluid_sample(&g->fluid, (float)INK_SCREEN_W - 80.0f, 360.0f, &sample_u, &sample_v, NULL);
        TEST_ASSERT_TRUE(sample_u < -3.0f);
    } else if (wind_dir == 2) {
        fluid_sample(&g->fluid, 640.0f, 80.0f, &sample_u, &sample_v, NULL);
        TEST_ASSERT_TRUE(sample_v > 3.0f);
    } else {
        fluid_sample(&g->fluid, 640.0f, (float)INK_SCREEN_H - 80.0f, &sample_u, &sample_v, NULL);
        TEST_ASSERT_TRUE(sample_v < -3.0f);
    }

    game_destroy(g);
}

static void test_new_normal_enemies_and_projectiles(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    game_debug_start_act(g, 1);
    advance_act_transition(g);
    clear_enemies_and_projs(g);

    /* 1. Storm Lantern: fires PROJ_STORM_ORB and splashes storm on death. */
    fluid_reset(&g->fluid);
    const EntityId sl = game_debug_spawn_enemy(g, ENEMY_LANTERN_STORM, 100.0f, 300.0f);
    EnemyComp *slen = game_enemy_mut(g, sl);
    TEST_ASSERT_NOT_NULL(slen);
    slen->fire_cd = 0.01f;
    game_step(g, NULL, NULL);

    bool saw_storm_orb = false;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
            const ProjComp *p = game_proj(g, id);
            if (p != NULL && p->kind == PROJ_STORM_ORB) {
                saw_storm_orb = true;
            }
        }
    }
    TEST_ASSERT_TRUE(saw_storm_orb);

    fluid_reset(&g->fluid);
    (void)combat_apply_damage(g, sl, 50, DMG_PHYSICAL, 0.0f, 0.0f);
    float dye[FLUID_MAX_CHANNELS] = {0};
    fluid_sample(&g->fluid, 100.0f, 300.0f, NULL, NULL, dye);
    TEST_ASSERT_TRUE(dye[2] > 0.5f);
    ecs_flush_destroy(&g->ecs);

    /* 2. Kamaitachi: fires PROJ_WIND_SICKLE (coupling=1.5) & spawns GIMMICK_KAMAITACHI_VORTEX. */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const EntityId km = game_debug_spawn_enemy(g, ENEMY_KAMAITACHI, 460.0f, 200.0f);
    EnemyComp *kmen = game_enemy_mut(g, km);
    TEST_ASSERT_NOT_NULL(kmen);
    kmen->fire_cd = 0.01f;
    kmen->absorbed_ink = 0.01f;
    game_step(g, NULL, NULL);

    bool saw_sickle = false;
    bool saw_vortex = false;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        if (ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
            const ProjComp *p = game_proj(g, id);
            const VelocityComp *v = game_velocity(g, id);
            if (p != NULL && v != NULL && p->kind == PROJ_WIND_SICKLE) {
                saw_sickle = true;
                TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.5f, v->fluid_coupling);
            }
        } else if (ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            const GimmickComp *gim = game_gimmick(g, id);
            if (gim != NULL && gim->kind == (int32_t)GIMMICK_KAMAITACHI_VORTEX) {
                saw_vortex = true;
            }
        }
    }
    TEST_ASSERT_TRUE(saw_sickle);
    TEST_ASSERT_TRUE(saw_vortex);

    /* Step twice so Step 6 vortex injection is reflected in Step 4 fluid_step stats. */
    game_step(g, NULL, NULL);
    game_step(g, NULL, NULL);
    TEST_ASSERT_TRUE(g->fluid.stats.max_vel > 1.0f);

    /* 3. Stone Oni: 2 shrine damage + retreat, and 80 slam damage + 1.0s stun. */
    clear_enemies_and_projs(g);
    const int32_t hp_before = g->shrines[0].hp;
    const EntityId oni = game_debug_spawn_enemy(g, ENEMY_STONE_ONI, 640.0f + 30.0f, 360.0f);
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT32(hp_before - 2, g->shrines[0].hp);
    const EnemyComp *onien = game_enemy(g, oni);
    TEST_ASSERT_NOT_NULL(onien);
    TEST_ASSERT_EQUAL_INT32(1, onien->ai_state);

    /* Slam Stone Oni into Act 2 rock pillar at (940, 190). */
    fluid_reset(&g->fluid);
    TransformComp *onitr = game_transform_mut(g, oni);
    VelocityComp *onivel = game_velocity_mut(g, oni);
    StatusComp *onist = game_status_mut(g, oni);
    const HealthComp *onihp = game_health(g, oni);
    TEST_ASSERT_NOT_NULL(onitr);
    TEST_ASSERT_NOT_NULL(onivel);
    TEST_ASSERT_NOT_NULL(onist);
    TEST_ASSERT_NOT_NULL(onihp);
    onitr->x = 914.0f;
    onitr->y = 190.0f;
    onivel->vx = 360.0f;
    onivel->vy = 0.0f;
    onist->knockback_t = 1.0f;
    onist->ink_mark_t = 0.0f;
    const int32_t oni_hp0 = onihp->hp;
    for (int t = 0; t < 4 && onihp->hp == oni_hp0; ++t) {
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_EQUAL_INT32(oni_hp0 - 80, onihp->hp);
    TEST_ASSERT_TRUE(onist->stun_t >= 0.90f);

    /* 4. Ink Leech: absorbs ink, heals HP, swells radius, takes extra fire dmg, bursts ink on kill.
     */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const EntityId leech = game_debug_spawn_enemy(g, ENEMY_INK_LEECH, 500.0f, 200.0f);
    HealthComp *lhp = game_health_mut(g, leech);
    const TransformComp *ltr = game_transform(g, leech);
    const EnemyComp *len = game_enemy(g, leech);
    TEST_ASSERT_NOT_NULL(lhp);
    TEST_ASSERT_NOT_NULL(ltr);
    TEST_ASSERT_NOT_NULL(len);
    lhp->hp = 20;
    const float init_rad = ltr->radius;
    const float pool_dye[FLUID_MAX_CHANNELS] = {2.2f, 0.0f, 0.0f, 0.0f};
    for (int t = 0; t < 75; ++t) {
        fluid_splat(&g->fluid, ltr->x, ltr->y, 8.0f, 0.0f, 0.0f, pool_dye);
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_TRUE(len->absorbed_ink > 1.0f);
    TEST_ASSERT_GREATER_THAN_INT32(20, lhp->hp);
    TEST_ASSERT_TRUE(ltr->radius > init_rad + 1.0f);

    /* Verify fire damage bonus scales up (> base 10) and death releases dense ink. */
    StatusComp *lst = game_status_mut(g, leech);
    lst->ink_mark_t = 0.0f;
    const int32_t fire_dmg = combat_apply_damage(g, leech, 10, DMG_FIRE, 0.0f, 0.0f);
    TEST_ASSERT_GREATER_THAN_INT32(10, fire_dmg);
    const float lx = ltr->x;
    const float ly = ltr->y;
    fluid_reset(&g->fluid);
    (void)combat_apply_damage(g, leech, 500, DMG_PHYSICAL, 0.0f, 0.0f);
    fluid_sample(&g->fluid, lx, ly, NULL, NULL, dye);
    TEST_ASSERT_TRUE(dye[0] > 0.7f);
    ecs_flush_destroy(&g->ecs);

    /* 5. PROJ_BOUNCE_ORB: bounces twice off outer wall/solid without self-deflecting, dies on 3rd.
     */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    /* Place bounce orb moving left into the left outer wall from x=20, y=200. */
    const EntityId bo =
        game_debug_spawn_projectile(g, PROJ_BOUNCE_ORB, 20.0f, 200.0f, -230.0f, 0.0f);
    const ProjComp *bp = game_proj(g, bo);
    VelocityComp *bv = game_velocity_mut(g, bo);
    TransformComp *bt = game_transform_mut(g, bo);
    TEST_ASSERT_NOT_NULL(bp);
    TEST_ASSERT_EQUAL_INT32(2, bp->bounces_left);

    /* Bounce 1 off left wall (x < 8). */
    for (int t = 0; t < 10 && bp->bounces_left == 2; ++t) {
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, bo));
    TEST_ASSERT_EQUAL_INT32(1, bp->bounces_left);
    TEST_ASSERT_TRUE(bv->vx > 0.0f);
    TEST_ASSERT_FALSE(bp->deflected); /* Must not self-deflect without fluid flow! */

    /* Bounce 2 off Act 2 rock pillar at (340, 190). */
    bt->x = 308.0f;
    bt->y = 190.0f;
    bv->vx = 230.0f;
    bv->vy = 0.0f;
    for (int t = 0; t < 10 && bp->bounces_left == 1; ++t) {
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, bo));
    TEST_ASSERT_EQUAL_INT32(0, bp->bounces_left);
    TEST_ASSERT_FALSE(bp->deflected);

    /* 3rd impact destroys it. */
    bt->x = 14.0f;
    bt->y = 200.0f;
    bv->vx = -230.0f;
    bv->vy = 0.0f;
    for (int t = 0; t < 10 && ecs_is_alive(&g->ecs, bo); ++t) {
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, bo));

    game_destroy(g);
}

static void test_elite_mutations_and_summoned_exclusion(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    game_debug_start_act(g, 1);
    advance_act_transition(g);
    clear_enemies_and_projs(g);

    /* 1. Common elite stats: HP x2.5, radius x1.2, 5 orbs, score x3. */
    const EntityId e0 = game_debug_spawn_enemy(g, ENEMY_UMBRELLA, 250.0f, 200.0f);
    enemy_apply_elite(g, e0, ELITE_RIGID);
    const HealthComp *hp0 = game_health(g, e0);
    const TransformComp *tr0 = game_transform(g, e0);
    const VelocityComp *vel0 = game_velocity(g, e0);
    const EnemyComp *en0 = game_enemy(g, e0);
    TEST_ASSERT_EQUAL_INT32(75, hp0->max_hp); /* 30 * 2.5 */
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 18.0f * 1.2f, tr0->radius);
    TEST_ASSERT_EQUAL_INT(MASS_MEDIUM, vel0->mass_tier); /* LIGHT -> MEDIUM */
    TEST_ASSERT_TRUE(en0->is_elite);

    /* Rigid slam resistance: -50%. */
    const int32_t rigid_slam = combat_apply_damage(g, e0, 60, DMG_PHYSICAL | DMG_SLAM, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(30, rigid_slam);

    /* Kill elite -> score x3 (180*3=540) and 5 orbs spawned. */
    g->run.score = 0;
    g->run.chain = 0;
    g->run.chain_t = 0.0f;
    (void)combat_apply_damage(g, e0, 500, DMG_PHYSICAL, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(540, g->run.score);
    int32_t orb_n = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_INK_ORB)) {
            ++orb_n;
        }
    }
    TEST_ASSERT_EQUAL_INT32(5, orb_n);
    clear_enemies_and_projs(g);

    /* Turret stripped of ELITE_RIGID. */
    const EntityId turret = game_debug_spawn_enemy(g, ENEMY_ARCHER, 100.0f, 200.0f);
    enemy_apply_elite(g, turret, ELITE_RIGID | ELITE_FIREPROOF);
    TEST_ASSERT_EQUAL_UINT32(ELITE_FIREPROOF, game_enemy(g, turret)->elite_flags & ELITE_ALL_MASK);
    clear_enemies_and_projs(g);

    /* 2. ELITE_INK_REPEL: immune to ink mark + decays surrounding ink. */
    fluid_reset(&g->fluid);
    const EntityId repel = game_debug_spawn_enemy(g, ENEMY_STONE_ONI, 500.0f, 200.0f);
    enemy_apply_elite(g, repel, ELITE_INK_REPEL);
    const float ink_dye[FLUID_MAX_CHANNELS] = {2.0f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, 500.0f, 200.0f, 5.0f, 0.0f, 0.0f, ink_dye);
    float dye_before[FLUID_MAX_CHANNELS] = {0};
    fluid_sample(&g->fluid, 500.0f, 200.0f, NULL, NULL, dye_before);
    game_step(g, NULL, NULL);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, game_status(g, repel)->ink_mark_t);
    float dye_after[FLUID_MAX_CHANNELS] = {0};
    fluid_sample(&g->fluid, 500.0f, 200.0f, NULL, NULL, dye_after);
    TEST_ASSERT_TRUE(dye_after[0] < dye_before[0]);
    clear_enemies_and_projs(g);

    /* 3. ELITE_FIREPROOF / ELITE_STORMPROOF & dual-element lower-resistance rule. */
    const EntityId fp = game_debug_spawn_enemy(g, ENEMY_STONE_ONI, 500.0f, 200.0f);
    enemy_apply_elite(g, fp, ELITE_FIREPROOF);
    TEST_ASSERT_EQUAL_INT32(30, combat_apply_damage(g, fp, 100, DMG_FIRE, 0.0f, 0.0f));
    TEST_ASSERT_EQUAL_INT32(100, combat_apply_damage(g, fp, 100, DMG_FIRE | DMG_STORM, 0.0f, 0.0f));

    const EntityId sp = game_debug_spawn_enemy(g, ENEMY_STONE_ONI, 600.0f, 200.0f);
    enemy_apply_elite(g, sp, ELITE_STORMPROOF);
    TEST_ASSERT_EQUAL_INT32(30, combat_apply_damage(g, sp, 100, DMG_STORM, 0.0f, 0.0f));

    const EntityId both = game_debug_spawn_enemy(g, ENEMY_STONE_ONI, 700.0f, 200.0f);
    enemy_apply_elite(g, both, ELITE_FIREPROOF | ELITE_STORMPROOF);
    TEST_ASSERT_EQUAL_INT32(30,
                            combat_apply_damage(g, both, 100, DMG_FIRE | DMG_STORM, 0.0f, 0.0f));

    /* 4. Summoned escort kill does NOT count toward wave_kills. */
    clear_enemies_and_projs(g);
    g->run.wave_index = 0;
    g->run.wave_kills = 0;
    const int32_t kills_before = g->run.kills;
    const EntityId sum = waves_spawn_summoned_escort(g, ENEMY_KAMAITACHI, 300.0f, 200.0f);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, sum.index);
    (void)combat_apply_damage(g, sum, 500, DMG_PHYSICAL, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(kills_before + 1, g->run.kills);
    TEST_ASSERT_EQUAL_INT32(0, g->run.wave_kills);

    game_destroy(g);
}

static void test_boss_nue_and_boss_ryu(void)
{
    /* --- Act 2 Boss: Nue --- */
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    game_debug_start_act(g, 1);
    advance_act_transition(g);
    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_NUE);

    const EntityId nue = g->run.boss_id;
    TransformComp *ntr = game_transform_mut(g, nue);
    VelocityComp *nvel = game_velocity_mut(g, nue);
    StatusComp *nst = game_status_mut(g, nue);
    EnemyComp *nen = game_enemy_mut(g, nue);
    const HealthComp *nhp = game_health(g, nue);
    const BossComp *nboss = game_boss(g, nue);
    TEST_ASSERT_EQUAL_INT32(enemy_def_get(ENEMY_BOSS_NUE)->base_hp, nhp->max_hp);

    /* Dash leaves lightning trail; slamming during dash is immune. */
    nen->ai_state = 2; /* dashing */
    nen->fire_cd = 1.0f;
    ntr->x = 910.0f;
    ntr->y = 190.0f;
    nvel->vx = 360.0f;
    nvel->vy = 0.0f;
    nst->knockback_t = 1.0f;
    const int32_t hp_dash_before = nhp->hp;
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT32(hp_dash_before, nhp->hp);
    float dye[FLUID_MAX_CHANNELS] = {0};
    fluid_sample(&g->fluid, 910.0f, 190.0f, NULL, NULL, dye);
    TEST_ASSERT_TRUE(dye[2] > 0.2f);

    /* Stopped (ai_state == 1): slamming into rock pillar deals 110 dmg + 1.6s stun. */
    fluid_reset(&g->fluid);
    g->internal.nue_trail_t[0] = 0.0f;
    g->internal.nue_trail_t[1] = 0.0f;
    nen->ai_state = 1;
    nen->fire_cd = 2.2f;
    ntr->x = 914.0f;
    ntr->y = 190.0f;
    nvel->vx = 360.0f;
    nvel->vy = 0.0f;
    nst->knockback_t = 1.0f;
    nst->ink_mark_t = 0.0f;
    const int32_t hp_stop_before = nhp->hp;
    for (int t = 0; t < 4 && nhp->hp == hp_stop_before; ++t) {
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_EQUAL_INT32(hp_stop_before - 110, nhp->hp);
    TEST_ASSERT_TRUE(nst->stun_t >= 1.50f);

    /* Drop HP below 50% -> EV_BOSS_PHASE & phase_idx == 1. */
    g->event_count = 0;
    test_cross_boss_phase(g, nue);
    TEST_ASSERT_EQUAL_INT32(1, nboss->phase_idx);
    bool saw_nue_phase = false;
    for (int32_t e = 0; e < g->event_count; ++e) {
        if (g->events[e].type == EV_BOSS_PHASE && g->events[e].value == 2) {
            saw_nue_phase = true;
        }
    }
    TEST_ASSERT_TRUE(saw_nue_phase);
    game_destroy(g);

    /* --- Act 3 Boss: Ippitsu-Ryu (Multi-Part 3-Phase ECS) --- */
    g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    game_debug_start_act(g, 2);
    advance_act_transition(g);
    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_RYU);

    const EntityId ryu = g->run.boss_id;
    HealthComp *rhp = game_health_mut(g, ryu);
    const TransformComp *rtr = game_transform(g, ryu);
    const BossComp *rboss = game_boss(g, ryu);
    EnemyComp *ren = game_enemy_mut(g, ryu);
    TEST_ASSERT_EQUAL_INT32(enemy_def_get(ENEMY_BOSS_RYU)->base_hp, rhp->max_hp);
    TEST_ASSERT_EQUAL_INT32(0, rboss->phase_idx);
    TEST_ASSERT_EQUAL_UINT32(ryu.index, g->ryu_body.head_id.index);
    TEST_ASSERT_EQUAL_UINT8(0u, g->ryu_body.orb_broken_mask);
    TEST_ASSERT_EQUAL_INT32(0, g->ryu_body.active_orb_slot);
    TEST_ASSERT_EQUAL_INT32(80, g->ryu_body.trail_count);

    /* Phase 1: Head is untargetable and takes 0 damage; 3 Dragon Orbs placed at 0/450/900px. */
    TEST_ASSERT_FALSE(game_enemy_is_targetable(g, ryu));
    TEST_ASSERT_EQUAL_INT32(0, combat_apply_damage(g, ryu, 100, DMG_PHYSICAL, 0.0f, 0.0f));
    TEST_ASSERT_EQUAL_INT32(enemy_def_get(ENEMY_BOSS_RYU)->base_hp, rhp->hp);

    static const float k_expected_arc[GAME_RYU_ORB_COUNT] = {0.0f, 450.0f, 900.0f};
    EntityId orbs[GAME_RYU_ORB_COUNT];
    for (int32_t s = 0; s < GAME_RYU_ORB_COUNT; ++s) {
        orbs[s] = g->ryu_body.orb_ids[s];
        TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, orbs[s].index);
        TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, orbs[s]));
        TEST_ASSERT_TRUE(game_enemy_is_targetable(g, orbs[s]));
        const EnemyComp *oen = game_enemy(g, orbs[s]);
        const HealthComp *ohp = game_health(g, orbs[s]);
        const BossComp *oboss = game_boss(g, orbs[s]);
        const TransformComp *otr = game_transform(g, orbs[s]);
        TEST_ASSERT_NOT_NULL(oen);
        TEST_ASSERT_NOT_NULL(ohp);
        TEST_ASSERT_NOT_NULL(oboss);
        TEST_ASSERT_NOT_NULL(otr);
        TEST_ASSERT_EQUAL_INT(ENEMY_BOSS_RYU_ORB, oen->def_id);
        TEST_ASSERT_EQUAL_INT32(300, ohp->max_hp);
        TEST_ASSERT_EQUAL_INT32(s, oboss->part_id);
        TEST_ASSERT_EQUAL_UINT32(ryu.index, oboss->parent_id.index);
        TEST_ASSERT_FLOAT_WITHIN(4.0f, k_expected_arc[s], hypotf(rtr->x - otr->x, rtr->y - otr->y));
    }

    /* Fire Orb (slot 0) attacks with 2.2s CD and rotates active_orb_slot to Storm Orb (slot 1). */
    ren->fire_cd = 0.01f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 2.2f, ren->fire_cd);
    TEST_ASSERT_EQUAL_INT32(1, g->ryu_body.active_orb_slot);

    /* Storm Orb (slot 1) spawns lightning strikes and does not self-trigger Cataclysm/Thunderburst.
     */
    ren->fire_cd = 0.01f;
    for (int t = 0; t < 6; ++t) {
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_EQUAL_INT32(0, g->run.cataclysms);
    TEST_ASSERT_EQUAL_INT32(0, g->run.thunderbursts);
    int32_t strike_n = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            const GimmickComp *gim = game_gimmick(g, id);
            if (gim != NULL && gim->kind == (int32_t)GIMMICK_LIGHTNING_STRIKE) {
                ++strike_n;
            }
        }
    }
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(1, strike_n);

    /* Test Lightning Strike rod with ink > 0.3 vs no ink hitting shrine (must zap targetable orb).
     */
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    fluid_reset(&g->fluid);
    const EntityId rod_strike = game_spawn_entity(g, COMP_TRANSFORM | COMP_GIMMICK);
    game_transform_mut(g, rod_strike)->x = sx;
    game_transform_mut(g, rod_strike)->y = sy;
    GimmickComp *rgim = game_gimmick_mut(g, rod_strike);
    rgim->kind = (int32_t)GIMMICK_LIGHTNING_STRIKE;
    rgim->timer = INK_FIXED_DT * 0.5f;
    const float rod_ink[FLUID_MAX_CHANNELS] = {1.0f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, sx, sy, 5.0f, 0.0f, 0.0f, rod_ink);
    const int32_t shrine_hp0 = g->shrines[0].hp;
    const int32_t zaps0 = g->run.storm_zaps;
    stage_gimmicks_step(g);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT32(shrine_hp0, g->shrines[0].hp);
    TEST_ASSERT_GREATER_THAN_INT32(zaps0, g->run.storm_zaps);
    TEST_ASSERT_EQUAL_INT32(enemy_def_get(ENEMY_BOSS_RYU)->base_hp,
                            rhp->hp); /* Head stayed unharmed */

    /* Without ink, lightning strike inside shrine damages shrine by 1. */
    fluid_reset(&g->fluid);
    const EntityId hit_strike = game_spawn_entity(g, COMP_TRANSFORM | COMP_GIMMICK);
    game_transform_mut(g, hit_strike)->x = sx;
    game_transform_mut(g, hit_strike)->y = sy;
    GimmickComp *hgim = game_gimmick_mut(g, hit_strike);
    hgim->kind = (int32_t)GIMMICK_LIGHTNING_STRIKE;
    hgim->timer = INK_FIXED_DT * 0.5f;
    g->shrines[0].invuln_t = 0.0f;
    stage_gimmicks_step(g);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT32(shrine_hp0 - 1, g->shrines[0].hp);

    /* Destroy active Orb 0 (Fire) late in its telegraph -> EV_BOSS_PART_BREAK(value=0), mask=0x1,
     * replacement orb gets full >= 0.65s warning (fire_cd reset >= 0.75s), then CD scales x0.85. */
    g->ryu_body.active_orb_slot = 0;
    ren->fire_cd = 0.05f;
    g->event_count = 0;
    test_break_part(g, orbs[0]);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_UINT8(0x1u, g->ryu_body.orb_broken_mask);
    TEST_ASSERT_EQUAL_INT32(1, g->ryu_body.active_orb_slot);
    TEST_ASSERT_TRUE(ren->fire_cd >= 0.75f);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, game_boss(g, orbs[1])->telegraph);
    bool saw_break0 = false;
    for (int32_t e = 0; e < g->event_count; ++e) {
        if (g->events[e].type == EV_BOSS_PART_BREAK && g->events[e].value == 0) {
            saw_break0 = true;
        }
    }
    TEST_ASSERT_TRUE(saw_break0);
    /* Next tick must not immediately fire from replacement orb; it counts down full warning
     * (and holds during the 1.8s orb-break flinch). */
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT32(1, g->ryu_body.active_orb_slot);
    TEST_ASSERT_TRUE(ren->fire_cd > 0.65f);
    boss_break_end(g, ryu, false);
    ren->fire_cd = 0.01f;
    game_boss_mut(g, ryu)->combo = 0; /* away from the breath after every third volley */
    game_step(g, NULL, NULL);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 2.2f * 0.85f, ren->fire_cd);

    /* Destroy Orb 1 (Storm) -> EV_BOSS_PART_BREAK(value=1), mask=0x3, attack CD scales x0.85^2. */
    g->event_count = 0;
    test_break_part(g, orbs[1]);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_UINT8(0x3u, g->ryu_body.orb_broken_mask);
    bool saw_break1 = false;
    for (int32_t e = 0; e < g->event_count; ++e) {
        if (g->events[e].type == EV_BOSS_PART_BREAK && g->events[e].value == 1) {
            saw_break1 = true;
        }
    }
    TEST_ASSERT_TRUE(saw_break1);
    boss_break_end(g, ryu, false);
    ren->fire_cd = 0.01f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 2.2f * 0.85f * 0.85f, ren->fire_cd);

    /* The earlier on-screen orb volleys are real fire/storm sources that may legitimately react,
     * and breaking a third orb in one chain adds chain lightning storm onto its death splash (a
     * genuine Cataclysm). Clear both so only what the awakening itself injects is under test. */
    g->run.chain = 0;
    g->run.chain_t = 0.0f;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ)) {
            ecs_destroy(&g->ecs, pid);
        }
    }
    ecs_flush_destroy(&g->ecs);
    memset(fluid_channel_mut(&g->fluid, 1), 0, sizeof(float) * FLUID_N);
    memset(fluid_channel_mut(&g->fluid, 2), 0, sizeof(float) * FLUID_N);
    const int32_t cataclysms_before = g->run.cataclysms;
    const int32_t thunderbursts_before = g->run.thunderbursts;

    /* Destroy Orb 2 (Wind) late in countdown -> Phase 2 Awakening (EV_BOSS_PHASE value=2, head
     * targetable, wind 6s, head fire_cd clamped >= 0.90s so post-invuln attack keeps full warning).
     */
    ren->fire_cd = 0.05f;
    g->event_count = 0;
    test_break_part(g, orbs[2]);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_UINT8(0x7u, g->ryu_body.orb_broken_mask);
    TEST_ASSERT_EQUAL_INT32(-1, g->ryu_body.active_orb_slot);
    TEST_ASSERT_EQUAL_INT32(1, rboss->phase_idx);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.5f, rhp->invuln_t);
    TEST_ASSERT_TRUE(ren->fire_cd >= 0.90f);
    TEST_ASSERT_TRUE(game_enemy_is_targetable(g, ryu));
    bool saw_break2 = false;
    bool saw_ryu_p2 = false;
    for (int32_t e = 0; e < g->event_count; ++e) {
        if (g->events[e].type == EV_BOSS_PART_BREAK && g->events[e].value == 2) {
            saw_break2 = true;
        }
        if (g->events[e].type == EV_BOSS_PHASE && g->events[e].value == 2) {
            saw_ryu_p2 = true;
        }
    }
    TEST_ASSERT_TRUE(saw_break2);
    TEST_ASSERT_TRUE(saw_ryu_p2);

    /* Boss awakening swirl must not self-trigger Cataclysm or Thunderburst; mountain wind clamps to
     * 6s period (wind_timer <= 1.5s). Counters were sampled before the last orb broke, so any fire
     * or storm the awakening itself injects is still on the field here. */
    g->internal.wind_timer = 7.0f;
    g->internal.wind_telegraph_t = 0.0f;
    g->internal.wind_active_t = 0.0f;
    for (int t = 0; t < 6; ++t) {
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_EQUAL_INT32(cataclysms_before, g->run.cataclysms);
    TEST_ASSERT_EQUAL_INT32(thunderbursts_before, g->run.thunderbursts);
    TEST_ASSERT_TRUE(g->internal.wind_timer <= 1.5f);

    /* Let the full 1.5s Phase 2 invuln expire naturally, then verify the head counts down from
     * >= 0.90s without immediately firing (fire_cd decreases rather than resetting to 2.2s). */
    g->internal.spawn_cd = 999.0f;
    g->internal.ryu_coil_t = 0.0f;
    int invuln_ticks = 0;
    while (rhp->invuln_t > 0.0f && invuln_ticks < 100) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        ++invuln_ticks;
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, rhp->invuln_t);
    TEST_ASSERT_TRUE(invuln_ticks >= 80 && invuln_ticks <= 95);
    const float p2_cd_before = ren->fire_cd;
    TEST_ASSERT_TRUE(p2_cd_before >= 0.85f && p2_cd_before <= 0.90f);
    const int32_t p2_proj_before = count_projectiles(g);
    game_step(g, NULL, NULL);
    TEST_ASSERT_TRUE(ren->fire_cd < p2_cd_before);
    TEST_ASSERT_TRUE(ren->fire_cd >= 0.80f && ren->fire_cd <= 0.90f);
    TEST_ASSERT_EQUAL_INT32(p2_proj_before, count_projectiles(g));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, g->internal.ryu_coil_t);

    /* Phase 2 Cataclysm damage is 1x (80, NOT 160). */
    test_rest_boss_bar(g, ryu);
    game_status_mut(g, ryu)->ink_mark_t = 0.0f;
    const int32_t p2_cata =
        combat_apply_damage(g, ryu, 80, DMG_FIRE | DMG_STORM | DMG_CATACLYSM, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(80, p2_cata);

    /* Drop Dragon Eye HP to 40% late in countdown -> Phase 3 Ascension (EV_BOSS_PHASE
     * value=3, head fire_cd clamped >= 0.90s for full Breath/Coil warning after 1.5s invuln). */
    ren->fire_cd = 0.05f;
    g->event_count = 0;
    test_cross_boss_phase(g, ryu);
    TEST_ASSERT_EQUAL_INT32(rhp->max_hp * 2 / 5, rhp->hp);
    TEST_ASSERT_EQUAL_INT32(2, rboss->phase_idx);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.5f, rhp->invuln_t);
    TEST_ASSERT_TRUE(ren->fire_cd >= 0.90f);
    bool saw_ryu_p3 = false;
    for (int32_t e = 0; e < g->event_count; ++e) {
        if (g->events[e].type == EV_BOSS_PHASE && g->events[e].value == 3) {
            saw_ryu_p3 = true;
        }
    }
    TEST_ASSERT_TRUE(saw_ryu_p3);

    /* Let the full 1.5s Phase 3 invuln expire naturally, then verify no immediate attack (fire_cd
     * decreases from ~0.90s rather than resetting to 1.76s). */
    g->internal.spawn_cd = 999.0f;
    g->internal.ryu_coil_t = 0.0f;
    invuln_ticks = 0;
    while (rhp->invuln_t > 0.0f && invuln_ticks < 100) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        ++invuln_ticks;
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, rhp->invuln_t);
    TEST_ASSERT_TRUE(invuln_ticks >= 80 && invuln_ticks <= 95);
    const float p3_cd_before = ren->fire_cd;
    TEST_ASSERT_TRUE(p3_cd_before >= 0.85f && p3_cd_before <= 0.90f);
    const int32_t p3_proj_before = count_projectiles(g);
    game_step(g, NULL, NULL);
    TEST_ASSERT_TRUE(ren->fire_cd < p3_cd_before);
    TEST_ASSERT_TRUE(ren->fire_cd >= 0.80f && ren->fire_cd <= 0.90f);
    TEST_ASSERT_EQUAL_INT32(p3_proj_before, count_projectiles(g));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, g->internal.ryu_coil_t);

    /* Phase 3 Cataclysm damage x2: 40 -> 80; attack CD x0.8 (1.76s). */
    test_rest_boss_bar(g, ryu);
    game_status_mut(g, ryu)->ink_mark_t = 0.0f;
    const int32_t p3_cata =
        combat_apply_damage(g, ryu, 40, DMG_FIRE | DMG_STORM | DMG_CATACLYSM, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(80, p3_cata);

    ren->fire_cd = 0.01f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 2.2f * 0.8f, ren->fire_cd);

    game_destroy(g);
}

static void test_ofuda_fox_barrier_homing_and_act3_roster(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* 1. Act 3 Wave 2 (3-2) initial roster includes 1 Ofuda Fox. */
    game_debug_start_act(g, 2);
    advance_act_transition(g);
    test_start_neutral_wave(g, 1);

    int32_t fox_n = 0;
    EntityId fox_id = {ECS_INVALID_INDEX, 0};
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        const EnemyComp *en = game_enemy(g, id);
        if (en != NULL && en->def_id == ENEMY_OFUDA_FOX) {
            ++fox_n;
            fox_id = id;
        }
    }
    TEST_ASSERT_EQUAL_INT32(1, fox_n);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, fox_id.index);

    /* Elite exclusion: enemy_apply_elite must not turn Ofuda Fox into an elite. */
    enemy_apply_elite(g, fox_id, ELITE_RIGID | ELITE_FIREPROOF);
    TEST_ASSERT_FALSE(game_enemy(g, fox_id)->is_elite);

    /* Concurrent cap 1: spawning many Act 3 reinforcements with 1 Fox alive never spawns a 2nd Fox.
     */
    g->internal.mods.max_alive_add = 20;
    for (int t = 0; t < 40; ++t) {
        g->internal.spawn_cd = 0.0f;
        waves_step_spawns(g);
    }
    int32_t fox_after = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const EnemyComp *en = (id.index != ECS_INVALID_INDEX) ? game_enemy(g, id) : NULL;
        if (en != NULL && en->def_id == ENEMY_OFUDA_FOX) {
            ++fox_after;
            TEST_ASSERT_FALSE(en->is_elite);
        }
    }
    TEST_ASSERT_EQUAL_INT32(1, fox_after);

    /* 2. Ofuda Barrier: Fox grants 4.0s barrier (-50% dmg) to nearby ally within 360px. */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const EntityId fox = game_debug_spawn_enemy(g, ENEMY_OFUDA_FOX, 300.0f, 360.0f);
    const EntityId ally = game_debug_spawn_enemy(g, ENEMY_STONE_ONI, 420.0f, 360.0f);
    EnemyComp *fen = game_enemy_mut(g, fox);
    TEST_ASSERT_NOT_NULL(fen);
    fen->absorbed_ink = 0.01f;
    fen->fire_cd = 5.0f;
    game_step(g, NULL, NULL);

    const StatusComp *ast = game_status(g, ally);
    TEST_ASSERT_NOT_NULL(ast);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 4.0f, ast->barrier_t);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 6.0f, fen->absorbed_ink);

    /* Shielded ally takes -50% damage (40 -> 20). */
    game_status_mut(g, ally)->ink_mark_t = 0.0f;
    const int32_t shielded_dmg = combat_apply_damage(g, ally, 40, DMG_PHYSICAL, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(20, shielded_dmg);

    /* 3. Homing Ofuda: 140px/s floor exception, 90 deg/s homing steer, burns in fire > 0.30,
     *    and deals 20 physical damage after deflection. */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    /* Spawn 30 deg off-axis from shrine (cos 30 deg = 0.866 > 0.28 so it won't auto-deflect). */
    const float init_ang = 0.5235988f;
    const EntityId ofuda = game_debug_spawn_projectile(
        g, PROJ_HOMING_OFUDA, sx - 260.0f, sy, cosf(init_ang) * 140.0f, sinf(init_ang) * 140.0f);
    const VelocityComp *ovel = game_velocity(g, ofuda);
    const ProjComp *oproj = game_proj(g, ofuda);
    TEST_ASSERT_NOT_NULL(ovel);
    TEST_ASSERT_NOT_NULL(oproj);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.6f, ovel->fluid_coupling);

    game_step(g, NULL, NULL);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, ofuda));
    TEST_ASSERT_FALSE(oproj->deflected);
    const float speed_after = hypotf(ovel->vx, ovel->vy);
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 140.0f, speed_after); /* Must stay 140px/s, not 180px/s */
    const float ang_after = atan2f(ovel->vy, ovel->vx);
    TEST_ASSERT_TRUE(ang_after < init_ang - 0.01f); /* Steered back toward shrine (0 rad) */

    /* Passing through fire > 0.30 burns up undeflected ofuda with 0 shrine dmg & no EV_DEFLECT. */
    const TransformComp *otr = game_transform(g, ofuda);
    const int32_t shrine_hp_before = g->shrines[0].hp;
    const float fire_dye[FLUID_MAX_CHANNELS] = {0.0f, 0.90f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, otr->x, otr->y, 4.0f, 0.0f, 0.0f, fire_dye);
    game_step(g, NULL, NULL);
    TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, ofuda));
    TEST_ASSERT_EQUAL_INT32(shrine_hp_before, g->shrines[0].hp);
    for (int32_t e = 0; e < g->event_count; ++e) {
        TEST_ASSERT_NOT_EQUAL_INT(EV_DEFLECT, g->events[e].type);
    }

    /* Deflected Homing Ofuda deals 20 physical damage to an enemy. */
    clear_enemies_and_projs(g);
    const EntityId target = game_debug_spawn_enemy(g, ENEMY_STONE_ONI, 500.0f, 200.0f);
    fluid_reset(&g->fluid);
    game_status_mut(g, target)->ink_mark_t = 0.0f;
    const int32_t target_hp0 = game_health(g, target)->hp;
    const EntityId defl =
        game_debug_spawn_projectile(g, PROJ_HOMING_OFUDA, 485.0f, 200.0f, 220.0f, 0.0f);
    game_proj_mut(g, defl)->deflected = true;
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT32(target_hp0 - 20, game_health(g, target)->hp);

    game_destroy(g);
}

static void test_endless_loop_scaling_all_six_items(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* Act 4 (act_index=3, loop n=1): cycles Act 1 terrain + Tengu. */
    game_debug_start_act(g, 3);
    advance_act_transition(g);
    TEST_ASSERT_EQUAL_INT32(1, g->run.endless_loop);
    TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, 340.0f, 190.0f)); /* Act 1 open field */
    /* Quota: 12 + 5*1 + 2*0*1 = 17; the pause after the opening shrinks x0.82 per loop. */
    const float opening_s = wave_script_get(0, 0)->beats[0].interval;
    TEST_ASSERT_EQUAL_INT32(17, g->run.wave_quota);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, opening_s * 0.82f, g->internal.spawn_cd);

    /* Normal enemy HP x(1 + 0.25*1) = x1.25 -> Umbrella 30 -> 38; Elite x2.5 -> 94. */
    clear_enemies_and_projs(g);
    const EntityId u1 = game_debug_spawn_enemy(g, ENEMY_UMBRELLA, 250.0f, 200.0f);
    TEST_ASSERT_EQUAL_INT32(38, game_health(g, u1)->max_hp);
    enemy_apply_elite(g, u1, ELITE_FIREPROOF);
    TEST_ASSERT_EQUAL_INT32(94, game_health(g, u1)->max_hp);

    /* Act 4 Boss (Tengu): HP x1.35; attack CD x0.85; escort interval x0.82. */
    const float tengu_hp = (float)enemy_def_get(ENEMY_BOSS_TENGU)->base_hp;
    const float nue_hp = (float)enemy_def_get(ENEMY_BOSS_NUE)->base_hp;
    const float ryu_hp = (float)enemy_def_get(ENEMY_BOSS_RYU)->base_hp;
    const float escort_s = wave_script_boss(0)->interval;
    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);
    TEST_ASSERT_INT32_WITHIN(1, (int32_t)(tengu_hp * 1.35f),
                             game_health(g, g->run.boss_id)->max_hp);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, escort_s * 0.82f, g->internal.spawn_cd);
    game_enemy_mut(g, g->run.boss_id)->fire_cd = 0.01f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 2.25f * 0.85f, game_enemy(g, g->run.boss_id)->fire_cd);

    /* Act 5 (act_index=4, loop n=1): cycles Act 2 terrain (Torii + 4 rocks) + Nue. */
    game_debug_start_act(g, 4);
    advance_act_transition(g);
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 384.0f, 328.0f));
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 340.0f, 530.0f));
    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_NUE);
    TEST_ASSERT_INT32_WITHIN(1, (int32_t)(nue_hp * 1.35f), game_health(g, g->run.boss_id)->max_hp);

    /* Act 6 (act_index=5, loop n=1): cycles Act 3 terrain (2 rocks + 3 Spirit Pillars + Mountain
     * Wind) + Multi-Part Ryu (Orbs 405). */
    game_debug_start_act(g, 5);
    advance_act_transition(g);
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 340.0f, 190.0f));
    TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, 340.0f, 530.0f));
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 640.0f, 130.0f));
    /* Mountain wind runs on Act 6 (stage_act == 2). */
    g->internal.wind_timer = 0.01f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_TRUE(g->internal.wind_telegraph_t > 0.0f);

    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_RYU);
    TEST_ASSERT_INT32_WITHIN(1, (int32_t)(ryu_hp * 1.35f), game_health(g, g->run.boss_id)->max_hp);
    for (int32_t s = 0; s < GAME_RYU_ORB_COUNT; ++s) {
        TEST_ASSERT_EQUAL_INT32(405, game_health(g, g->ryu_body.orb_ids[s])->max_hp);
    }

    /* Act 7 (act_index=6, loop n=2): Umbrella 45, Tengu x1.7, Quota 12+10=22, interval x0.82^2. */
    game_debug_start_act(g, 6);
    advance_act_transition(g);
    TEST_ASSERT_EQUAL_INT32(2, g->run.endless_loop);
    TEST_ASSERT_EQUAL_INT32(22, g->run.wave_quota);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, opening_s * 0.82f * 0.82f, g->internal.spawn_cd);
    const EntityId u2 = game_debug_spawn_enemy(g, ENEMY_UMBRELLA, 250.0f, 200.0f);
    TEST_ASSERT_EQUAL_INT32(45, game_health(g, u2)->max_hp);
    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    TEST_ASSERT_INT32_WITHIN(1, (int32_t)(tengu_hp * 1.7f), game_health(g, g->run.boss_id)->max_hp);

    /* High loop (act_index=32, n=10, stage_act=2): spawn interval floor 0.28s (0.85s boss wave),
     * boss CD floor x0.55 with >= tele_dur + 0.10f guard, and elite rate capped at 55%. */
    game_debug_start_act(g, 32);
    advance_act_transition(g);
    TEST_ASSERT_EQUAL_INT32(10, g->run.endless_loop);
    TEST_ASSERT_FLOAT_WITHIN(
        0.005f, fmaxf(0.28f, wave_script_get(2, 0)->beats[0].interval * powf(0.82f, 10.0f)),
        g->internal.spawn_cd);
    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.85f, g->internal.spawn_cd);

    /* Check elite spawns on Act 4 (stage_act=0, n=1 -> 10% > 0%, unlike Act 1's 0%). */
    game_debug_start_act(g, 3);
    advance_act_transition(g);
    int32_t act4_elites = 0;
    for (int trial = 0; trial < 80; ++trial) {
        clear_enemies_and_projs(g);
        g->internal.wave_elites_spawned = 0;
        g->internal.spawn_cd = 0.0f;
        waves_step_spawns(g);
        if (g->internal.wave_elites_spawned > 0) {
            ++act4_elites;
        }
    }
    TEST_ASSERT_GREATER_THAN_INT32(0, act4_elites);

    /* Verify boss CD floor x0.55 and telegraph protection on Tengu at n=10 (act_index=30). */
    game_debug_start_act(g, 30);
    advance_act_transition(g);
    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);
    BossComp *tb = game_boss_mut(g, g->run.boss_id);
    EnemyComp *ten = game_enemy_mut(g, g->run.boss_id);
    tb->phase_idx = 1;
    /* Pattern B queues volley_t = 0.50s and, in Phase 2, a second fan 0.60s later, so the
     * anti-overlap floor raises fire_cd to 0.50+0.60+0.60+0.10. */
    tb->pattern = 1;
    ten->fire_cd = 0.01f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.80f, ten->fire_cd);
    /* Pattern D closes a round, so even at the x0.55 floor the breath before the next one stays. */
    tb->pattern = 3;
    tb->volley_t = 0.0f;
    ten->fire_cd = 0.01f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.7f + 0.6f, ten->fire_cd);
    TEST_ASSERT_TRUE(tb->combo_t > 1.6f);

    game_destroy(g);
}

static void start_act_wave(GameState *g, int32_t act_index, int32_t wave_index)
{
    game_debug_start_act(g, act_index);
    advance_act_transition(g);
    test_start_neutral_wave(g, wave_index);
}

static void test_wave_quotas_ramp_across_waves_and_acts(void)
{
    static const int32_t k_expected_quota[GAME_MAIN_ACT_COUNT][GAME_BOSS_WAVE_INDEX] = {
        {12, 16, 25},
        {25, 31, 33},
        {34, 36, 41},
    };

    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    int32_t quota[GAME_MAIN_ACT_COUNT][GAME_BOSS_WAVE_INDEX] = {{0}};
    for (int32_t a = 0; a < GAME_MAIN_ACT_COUNT; ++a) {
        for (int32_t w = 0; w < GAME_BOSS_WAVE_INDEX; ++w) {
            start_act_wave(g, a, w);
            quota[a][w] = g->run.wave_quota;
            TEST_ASSERT_EQUAL_INT32(k_expected_quota[a][w], quota[a][w]);
            TEST_ASSERT_FLOAT_WITHIN(1e-5f, wave_script_get(a, w)->beats[0].interval,
                                     g->internal.spawn_cd);
        }
        start_act_wave(g, a, GAME_BOSS_WAVE_INDEX);
        TEST_ASSERT_EQUAL_INT32(0, g->run.wave_quota);
        TEST_ASSERT_FLOAT_WITHIN(1e-5f, wave_script_boss(a)->interval, g->internal.spawn_cd);
    }
    for (int32_t a = 0; a < GAME_MAIN_ACT_COUNT; ++a) {
        for (int32_t w = 0; w < GAME_BOSS_WAVE_INDEX; ++w) {
            if (w > 0) {
                TEST_ASSERT_GREATER_THAN_INT32(quota[a][w - 1], quota[a][w]);
            }
            if (a > 0) {
                TEST_ASSERT_GREATER_THAN_INT32(quota[a - 1][w], quota[a][w]);
            }
        }
    }

    /* Verify live max_alive cap on the first build beat of Act 1 Wave 2 (opening 4, cap 6). */
    start_act_wave(g, 0, 1);
    TEST_ASSERT_EQUAL_INT32(4, waves_count_alive_escorts(g));
    g->internal.wave_beat_left = 100;
    for (int i = 0; i < 12; ++i) {
        g->internal.spawn_cd = 0.0f;
        waves_step_spawns(g);
    }
    TEST_ASSERT_EQUAL_INT32(6, waves_count_alive_escorts(g));

    /* Endless loop n replays the same act table with +5n + 2wn quota. */
    for (int32_t n = 1; n <= 2; ++n) {
        for (int32_t a = 0; a < GAME_MAIN_ACT_COUNT; ++a) {
            for (int32_t w = 0; w < GAME_BOSS_WAVE_INDEX; ++w) {
                start_act_wave(g, a + GAME_MAIN_ACT_COUNT * n, w);
                TEST_ASSERT_EQUAL_INT32(n, g->run.endless_loop);
                TEST_ASSERT_EQUAL_INT32(quota[a][w] + 5 * n + 2 * w * n, g->run.wave_quota);
            }
        }
    }

    game_destroy(g);
}

static void test_tengu_phase2_transition_preserves_telegraph_warning(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);

    const EntityId tengu = g->run.boss_id;
    EnemyComp *ten = game_enemy_mut(g, tengu);
    BossComp *tb = game_boss_mut(g, tengu);
    const HealthComp *thp = game_health(g, tengu);
    const int32_t pat_before = tb->pattern;
    ten->fire_cd = 0.05f;
    tb->telegraph = 0.9f;

    test_cross_boss_phase(g, tengu);
    TEST_ASSERT_EQUAL_INT32(1, tb->phase_idx);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.5f, thp->invuln_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, tb->telegraph);
    TEST_ASSERT_TRUE(ten->fire_cd >= 0.75f);

    g->internal.spawn_cd = 999.0f;
    int invuln_ticks = 0;
    while (thp->invuln_t > 0.0f && invuln_ticks < 100) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        ++invuln_ticks;
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, thp->invuln_t);
    TEST_ASSERT_EQUAL_INT32(pat_before, tb->pattern);
    TEST_ASSERT_TRUE(ten->fire_cd >= 0.70f && ten->fire_cd <= 0.95f);

    /* Must play a full telegraph before firing after invuln ends. */
    float max_telegraph = 0.0f;
    int tele_ticks = 0;
    for (int t = 0; t < 90; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        if (tb->pattern != pat_before) {
            break;
        }
        if (tb->telegraph > max_telegraph) {
            max_telegraph = tb->telegraph;
        }
        if (tb->telegraph > 0.0f) {
            ++tele_ticks;
        }
    }
    TEST_ASSERT_NOT_EQUAL_INT32(pat_before, tb->pattern);
    TEST_ASSERT_TRUE(max_telegraph > 0.90f);
    TEST_ASSERT_TRUE(tele_ticks >= 30);
    game_destroy(g);
}

static void test_nue_threshold_invuln_freezes_warned_stop_and_phase2_overlaps_two_trails(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 1, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_NUE);
    const EntityId nue = g->run.boss_id;
    EnemyComp *en = game_enemy_mut(g, nue);
    BossComp *bs = game_boss_mut(g, nue);
    HealthComp *hp = game_health_mut(g, nue);
    g->internal.spawn_cd = 999.0f;

    /* Put Nue in warned stop state, then cross Phase 2 threshold (<= 50% HP). */
    en->ai_state = 1;
    en->windup = 0.30f;
    en->fire_cd = 0.40f;
    test_cross_boss_phase(g, nue);
    TEST_ASSERT_EQUAL_INT32(1, bs->phase_idx);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.5f, hp->invuln_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.65f, en->windup);
    TEST_ASSERT_TRUE(en->fire_cd >= 0.75f - 1e-4f);

    /* During 1.5s invuln, windup & fire_cd stay frozen and Nue never dashes. */
    const float frozen_windup = en->windup;
    const float frozen_cd = en->fire_cd;
    for (int t = 0; t < 60; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
        TEST_ASSERT_FLOAT_WITHIN(1e-4f, frozen_windup, en->windup);
        TEST_ASSERT_FLOAT_WITHIN(1e-4f, frozen_cd, en->fire_cd);
    }

    /* Let invuln finish on a clean field (no escort lantern reactions) and run through consecutive
     * Phase 2 dashes: with the 2.2s grounded window + 0.5s telegraph against 3.5s trail lifetime,
     * two trails overlap live for ~0.8s (~48 ticks) after the second dash starts. */
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && id.index != nue.index) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);
    fluid_reset(&g->fluid);
    game_status_mut(g, nue)->ink_mark_t = 0.0f;
    game_status_mut(g, nue)->knockback_t = 0.0f;
    int overlap_ticks = 0;
    for (int t = 0; t < 540; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        if (g->internal.nue_trail_t[0] > 0.0f && g->internal.nue_trail_t[1] > 0.0f) {
            ++overlap_ticks;
        }
    }
    TEST_ASSERT_GREATER_THAN_INT32(40, overlap_ticks);
    game_destroy(g);
}

static void test_bounce_orb_reflects_off_torii_west_face_near_corner(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 1, 0);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);

    /* Act 2 west torii pillar [376, 392) x [320, 336). */
    const EntityId orb =
        game_debug_spawn_projectile(g, PROJ_BOUNCE_ORB, 375.0f, 327.0f, 60.0f, -220.0f);
    game_step(g, NULL, NULL);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, orb));
    TEST_ASSERT_EQUAL_INT32(1, game_proj(g, orb)->bounces_left);
    TEST_ASSERT_TRUE(game_velocity(g, orb)->vx < 0.0f);
    TEST_ASSERT_TRUE(game_transform(g, orb)->x < 376.0f);
    game_destroy(g);
}

static void test_ryu_coil_orbits_full_shrine_ring_below_y510(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_RYU);
    const EntityId ryu = g->run.boss_id;
    g->internal.spawn_cd = 999.0f;
    game_boss_mut(g, ryu)->phase_idx = 1;
    game_health_mut(g, ryu)->invuln_t = 0.0f;
    game_enemy_mut(g, ryu)->fire_cd = 99.0f;
    g->internal.ryu_coil_t = 2.0f;

    float max_y = 0.0f;
    float sum_r = 0.0f;
    int samples = 0;
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    for (int t = 0; t < 115; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        const TransformComp *tr = game_transform(g, ryu);
        TEST_ASSERT_NOT_NULL(tr);
        if (tr->y > max_y) {
            max_y = tr->y;
        }
        if (t >= 20 && g->internal.ryu_coil_t > 0.0f) {
            sum_r += hypotf(tr->x - sx, tr->y - sy);
            ++samples;
        }
    }
    TEST_ASSERT_TRUE(max_y > 540.0f);
    TEST_ASSERT_TRUE(max_y <= (float)INK_SCREEN_H - 96.0f + 1e-3f);
    TEST_ASSERT_TRUE(samples > 50);
    TEST_ASSERT_FLOAT_WITHIN(25.0f, 240.0f, sum_r / (float)samples);

    /* Exiting coil while deep below y=510 must glide back smoothly with no vertical snap. */
    g->internal.ryu_coil_t = 2.0f;
    for (int t = 0; t < 180; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_enemy_mut(g, ryu)->fire_cd = 99.0f;
        game_step(g, NULL, NULL);
        if (game_transform(g, ryu)->y > 550.0f) {
            break;
        }
    }
    TEST_ASSERT_TRUE(game_transform(g, ryu)->y > 550.0f);
    g->internal.ryu_coil_t = 0.0f;
    float prev_x = game_transform(g, ryu)->x;
    float prev_y = game_transform(g, ryu)->y;
    float max_exit_jump = 0.0f;
    bool returned_to_band = false;
    for (int t = 0; t < 240; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_enemy_mut(g, ryu)->fire_cd = 99.0f;
        game_step(g, NULL, NULL);
        const TransformComp *tr = game_transform(g, ryu);
        const float jump = hypotf(tr->x - prev_x, tr->y - prev_y);
        if (jump > max_exit_jump) {
            max_exit_jump = jump;
        }
        if (t == 0) {
            /* Must glide from y > 550 instead of snapping immediately to y = 510. */
            TEST_ASSERT_TRUE(tr->y > 530.0f);
        }
        if (tr->y <= 510.0f) {
            returned_to_band = true;
        }
        prev_x = tr->x;
        prev_y = tr->y;
    }
    TEST_ASSERT_TRUE(max_exit_jump < 20.0f);
    TEST_ASSERT_TRUE(returned_to_band);
    game_destroy(g);
}

static void test_a_held_first_fan_still_leaves_room_for_the_second(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    game_debug_start_act(g, 0);
    game_debug_start_wave(g, GAME_BOSS_WAVE_INDEX);
    const EntityId tengu = g->run.boss_id;
    BossComp *boss = game_boss_mut(g, tengu);
    EnemyComp *en = game_enemy_mut(g, tengu);
    game_health_mut(g, tengu)->invuln_t = 0.0f;
    game_transform_mut(g, tengu)->x = 200.0f;
    boss->phase_idx = 1;
    boss->pattern = 2;
    boss->volley_pattern = 1;
    boss->volley_t = INK_FIXED_DT;
    en->fire_cd = 0.63f;
    enemies_ai_step(g);
    TEST_ASSERT_TRUE(boss->volley_t > 0.5f);
    TEST_ASSERT_TRUE(en->fire_cd >= boss->volley_t + 0.6f);
    game_destroy(g);
}

static void test_tengu_patrol_oscillator_wraps_smoothly_both_sides_of_shrine(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);
    const EntityId tengu = g->run.boss_id;
    g->internal.spawn_cd = 999.0f;
    game_enemy_mut(g, tengu)->fire_cd = 999.0f;

    const float sx = g->shrines[0].x;
    float min_x = sx;
    float max_x = sx;
    float prev_x = game_transform(g, tengu)->x;
    float prev_y = game_transform(g, tengu)->y;
    float max_step = 0.0f;
    for (int t = 0; t < 600; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_enemy_mut(g, tengu)->fire_cd = 999.0f;
        game_step(g, NULL, NULL);
        const TransformComp *tr = game_transform(g, tengu);
        if (tr->x < min_x) {
            min_x = tr->x;
        }
        if (tr->x > max_x) {
            max_x = tr->x;
        }
        const float step = hypotf(tr->x - prev_x, tr->y - prev_y);
        if (step > max_step) {
            max_step = step;
        }
        prev_x = tr->x;
        prev_y = tr->y;
    }
    TEST_ASSERT_TRUE(min_x < sx - 130.0f);
    TEST_ASSERT_TRUE(max_x > sx + 130.0f);
    TEST_ASSERT_TRUE(max_step < 10.0f);
    game_destroy(g);
}

static void test_nue_stopped_telegraph_patterns_and_phase_transition(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 1, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_NUE);
    const EntityId nue = g->run.boss_id;
    TransformComp *tr = game_transform_mut(g, nue);
    EnemyComp *en = game_enemy_mut(g, nue);
    BossComp *bs = game_boss_mut(g, nue);
    g->internal.spawn_cd = 999.0f;

    /* Put Nue at top-right with a stale downward dash vector, then finish dash into pattern 1
     * (Shrine-directed volley). Telegraph must point toward the Shrine, not along (0, 1). */
    tr->x = 1040.0f;
    tr->y = 170.0f;
    en->ai_state = 2;
    en->phase = 1;
    en->fire_cd = 0.001f;
    bs->phase_idx = 0;
    bs->pattern = 0;
    bs->gale_dx = 0.0f;
    bs->gale_dy = 1.0f;
    enemies_ai_step(g);

    TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
    TEST_ASSERT_EQUAL_INT32(1, bs->telegraph_pattern);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    const float want_d = hypotf(sx - tr->x, sy - tr->y);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, (sx - tr->x) / want_d, bs->gale_dx);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, (sy - tr->y) / want_d, bs->gale_dy);

    /* Phase 2 transition mid-windup on odd pattern switches telegraph_pattern to Night Cry (3). */
    bs->pattern = 1;
    en->windup = 0.40f;
    test_cross_boss_phase(g, nue);
    TEST_ASSERT_EQUAL_INT32(1, bs->phase_idx);
    TEST_ASSERT_EQUAL_INT32(3, bs->telegraph_pattern);

    game_destroy(g);
}

static void test_ryu_breath_in_spirit_pillar_spawns_all_six_shots_outside_solid(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_RYU);
    const EntityId ryu = g->run.boss_id;
    clear_enemies_and_projs(g);
    /* Re-spawn Ryu after clearing escorts so only Ryu head is present in Phase 2. */
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    const EntityId head = g->run.boss_id;
    for (int s = 0; s < GAME_RYU_ORB_COUNT; ++s) {
        test_break_part(g, g->ryu_body.orb_ids[s]);
    }
    ecs_flush_destroy(&g->ecs);

    TransformComp *tr = game_transform_mut(g, head);
    EnemyComp *en = game_enemy_mut(g, head);
    BossComp *bs = game_boss_mut(g, head);
    HealthComp *hp = game_health_mut(g, head);
    g->internal.spawn_cd = 999.0f;
    hp->invuln_t = 0.0f;
    bs->phase_idx = 1;
    bs->pattern = 0;
    bs->pattern_timer = 10.0f;
    g->internal.ryu_coil_t = 0.0f;
    /* Place head directly inside the Act 3 top spirit pillar at (640, 130). */
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 640.0f, 130.0f));
    tr->x = 640.0f;
    tr->y = 130.0f;
    game_velocity_mut(g, head)->vx = 0.0f;
    game_velocity_mut(g, head)->vy = 0.0f;
    en->fire_cd = 0.001f;

    /* Remove any preexisting projectiles, fire Thunder-Fire Breath, then step projectiles. */
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);

    enemies_ai_step(g);
    projectiles_step(g);
    ecs_flush_destroy(&g->ecs);

    int32_t alive_shots = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
            ++alive_shots;
        }
    }
    TEST_ASSERT_EQUAL_INT32(6, alive_shots);

    /* Head at (632, 114.5) and (632.1, 118.5) exits into free cell (78, 14) before re-entering
     * solid (78, 15). Breath muzzle must stop at that first free point instead of skipping past
     * the pillar, even when the open gap is narrower than 2px. */
    static const float k_edge_pts[2][2] = {
        {632.0f, 114.5f},
        {632.1f, 118.5f},
    };
    for (int p = 0; p < 2; ++p) {
        for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
            const EntityId id = ecs_entity_at(&g->ecs, i);
            if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
                ecs_destroy(&g->ecs, id);
            }
        }
        ecs_flush_destroy(&g->ecs);
        fluid_reset(&g->fluid);
        const float px = k_edge_pts[p][0];
        const float py = k_edge_pts[p][1];
        TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, px, py));
        tr->x = px;
        tr->y = py;
        game_velocity_mut(g, head)->vx = 0.0f;
        game_velocity_mut(g, head)->vy = 0.0f;
        en->phase = 0;
        bs->pattern = 0;
        bs->pattern_timer = 10.0f;
        en->fire_cd = 0.001f;

        enemies_ai_step(g);
        bool saw_first_free_shot = false;
        for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
            const EntityId id = ecs_entity_at(&g->ecs, i);
            if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
                const TransformComp *ptr = game_transform(g, id);
                TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, ptr->x, ptr->y));
                if (ptr->x >= 624.0f && ptr->x < 632.0f && ptr->y >= 112.0f && ptr->y < 120.0f) {
                    saw_first_free_shot = true;
                }
            }
        }
        TEST_ASSERT_TRUE(saw_first_free_shot);

        /* Step 2 ticks so the shot spawned at y=114.5 (~3.3px/tick) crosses y=120 into solid
         * cell (78, 15) and is destroyed by the pillar rather than skipping past it. */
        for (int t = 0; t < 2; ++t) {
            projectiles_step(g);
            ecs_flush_destroy(&g->ecs);
        }
        int32_t post_step_shots = 0;
        for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
            const EntityId id = ecs_entity_at(&g->ecs, i);
            if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
                ++post_step_shots;
            }
        }
        TEST_ASSERT_LESS_THAN_INT32(6, post_step_shots);
    }
    (void)ryu;
    game_destroy(g);
}

static int32_t count_alive_mask(const GameState *g, uint64_t mask)
{
    int32_t count = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, mask)) {
            ++count;
        }
    }
    return count;
}

static void test_tengu_volley_spawns_after_gust_ends_and_is_not_tailwind_boosted(void)
{
    for (int32_t pat = 0; pat < 3; ++pat) {
        GameState *g = game_create(NULL);
        TEST_ASSERT_NOT_NULL(g);
        start_act_wave(g, 0, 0);
        clear_enemies_and_projs(g);
        fluid_reset(&g->fluid);
        g->internal.spawn_cd = 999.0f;

        const EntityId tengu = game_debug_spawn_enemy(g, ENEMY_BOSS_TENGU, 640.0f, 150.0f);
        fluid_reset(&g->fluid);
        EnemyComp *en = game_enemy_mut(g, tengu);
        BossComp *bs = game_boss_mut(g, tengu);
        bs->pattern = pat;
        en->fire_cd = 0.001f;

        /* Cast tick starts gust and queues volley, spawning zero projectiles immediately. */
        game_step(g, NULL, NULL);
        TEST_ASSERT_EQUAL_INT32(0, count_alive_mask(g, COMP_PROJ));
        TEST_ASSERT_TRUE(bs->gale_t > 0.0f);
        TEST_ASSERT_TRUE(bs->volley_t > bs->gale_t);

        bool saw_spawn = false;
        float max_speed_near_shrine = 0.0f;
        const float sx = g->shrines[0].x;
        const float sy = g->shrines[0].y;
        for (int t = 0; t < 240; ++t) {
            g->shrines[0].hp = g->shrines[0].max_hp;
            en->fire_cd = fmaxf(en->fire_cd, 5.0f);
            game_step(g, NULL, NULL);
            const int32_t projs = count_alive_mask(g, COMP_PROJ);
            if (!saw_spawn && projs > 0) {
                saw_spawn = true;
                /* Gust must already be finished when projectiles spawn. */
                TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, bs->gale_t);
            }
            for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
                const EntityId pid = ecs_entity_at(&g->ecs, i);
                if (pid.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, pid, COMP_PROJ)) {
                    continue;
                }
                const TransformComp *ptr = game_transform(g, pid);
                const VelocityComp *pvel = game_velocity(g, pid);
                const ProjComp *pr = game_proj(g, pid);
                if (ptr != NULL && pvel != NULL && pr != NULL && !pr->deflected) {
                    const float dist = hypotf(ptr->x - sx, ptr->y - sy);
                    if (dist <= 150.0f) {
                        const float sp = hypotf(pvel->vx, pvel->vy);
                        if (sp > max_speed_near_shrine) {
                            max_speed_near_shrine = sp;
                        }
                    }
                }
            }
        }
        TEST_ASSERT_TRUE(saw_spawn);
        TEST_ASSERT_TRUE(max_speed_near_shrine > 100.0f);
        TEST_ASSERT_TRUE(max_speed_near_shrine <= 300.0f);
        game_destroy(g);
    }
}

static void test_tengu_gust_leaves_a_calm_zone_around_the_shrine(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, 0);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    g->internal.spawn_cd = 999.0f;

    const EntityId tengu = game_debug_spawn_enemy(g, ENEMY_BOSS_TENGU, 640.0f, 150.0f);
    fluid_reset(&g->fluid);
    EnemyComp *en = game_enemy_mut(g, tengu);
    BossComp *bs = game_boss_mut(g, tengu);
    bs->pattern = 2;
    en->fire_cd = 0.001f;

    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    float max_ring_speed_px = 0.0f;
    float max_outer_speed_px = 0.0f;
    for (int t = 0; t < 60; ++t) {
        en->fire_cd = (t == 0) ? 0.001f : 99.0f;
        game_step(g, NULL, NULL);
        for (int k = 0; k < 8; ++k) {
            const float ang = (float)k * (6.2831853f / 8.0f);
            float u = 0.0f;
            float v = 0.0f;
            fluid_sample(&g->fluid, sx + cosf(ang) * 100.0f, sy + sinf(ang) * 100.0f, &u, &v, NULL);
            const float sp_px = hypotf(u, v) * FLUID_CELL_PX;
            if (sp_px > max_ring_speed_px) {
                max_ring_speed_px = sp_px;
            }
        }
        const TransformComp *ttr = game_transform(g, tengu);
        if (ttr != NULL) {
            for (int side = -1; side <= 1; side += 2) {
                float u = 0.0f;
                float v = 0.0f;
                fluid_sample(&g->fluid, ttr->x + (float)side * 114.0f, ttr->y, &u, &v, NULL);
                const float sp_px = hypotf(u, v) * FLUID_CELL_PX;
                if (sp_px > max_outer_speed_px) {
                    max_outer_speed_px = sp_px;
                }
            }
        }
    }
    TEST_ASSERT_TRUE(max_ring_speed_px < 20.0f);
    TEST_ASSERT_TRUE(max_outer_speed_px > 20.0f);
    game_destroy(g);
}

static void test_single_brush_stroke_deflects_tengu_volley_before_shrine(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, 0);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    g->internal.spawn_cd = 999.0f;

    const EntityId tengu = game_debug_spawn_enemy(g, ENEMY_BOSS_TENGU, 640.0f, 140.0f);
    EnemyComp *en = game_enemy_mut(g, tengu);
    BossComp *bs = game_boss_mut(g, tengu);
    bs->pattern = 0;
    en->fire_cd = 0.001f;
    const int32_t hp0 = g->shrines[0].hp;

    bool saw_fireballs = false;
    EntityId deflected_ids[16];
    int32_t deflected_count = 0;
    int stroke_ticks = 0;
    for (int t = 0; t < 160; ++t) {
        if (t > 0) {
            en->fire_cd = 99.0f;
        }
        /* Keep Tengu centered above the shrine so the volley lane is straight downward. */
        game_transform_mut(g, tengu)->x = 640.0f;
        game_transform_mut(g, tengu)->y = 140.0f;

        BrushInput in = {.mx = 540.0f, .my = 200.0f, .pmx = 540.0f, .pmy = 200.0f, .paint = false};
        if (count_alive_mask(g, COMP_PROJ) > 0) {
            saw_fireballs = true;
            if (stroke_ticks < 16) {
                /* Single perpendicular sweep across the volley lane 160px above the shrine. */
                const float x0 = 520.0f + (float)stroke_ticks * 16.0f;
                const float x1 = x0 + 28.0f;
                in = (BrushInput){.pmx = x0, .pmy = 200.0f, .mx = x1, .my = 200.0f, .paint = true};
                ++stroke_ticks;
            }
        }
        game_step(g, &in, NULL);
        for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
            const EntityId pid = ecs_entity_at(&g->ecs, i);
            if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ)) {
                const ProjComp *pr = game_proj(g, pid);
                if (pr != NULL && pr->deflected) {
                    bool seen = false;
                    for (int32_t j = 0; j < deflected_count; ++j) {
                        if (deflected_ids[j].index == pid.index &&
                            deflected_ids[j].gen == pid.gen) {
                            seen = true;
                            break;
                        }
                    }
                    if (!seen && deflected_count <
                                     (int32_t)(sizeof(deflected_ids) / sizeof(deflected_ids[0]))) {
                        deflected_ids[deflected_count++] = pid;
                    }
                }
            }
        }
    }
    TEST_ASSERT_TRUE(saw_fireballs);
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(2, deflected_count);
    TEST_ASSERT_EQUAL_INT32(hp0, g->shrines[0].hp);
    game_destroy(g);
}

static void test_tengu_returned_shots_build_stagger_into_a_2_8s_break(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);
    const EntityId tengu = g->run.boss_id;
    g->internal.spawn_cd = 999.0f;
    clear_enemies_and_projs(g);
    /* Respawn a clean Tengu for isolated orb/event counting. */
    const EntityId boss = game_debug_spawn_enemy(g, ENEMY_BOSS_TENGU, 640.0f, 160.0f);
    BossComp *bs = game_boss_mut(g, boss);
    EnemyComp *en = game_enemy_mut(g, boss);
    g->event_count = 0;

    const int32_t orbs_before = count_alive_mask(g, COMP_INK_ORB);
    for (int k = 0; k < 5; ++k) {
        (void)combat_apply_damage(g, boss, 20, DMG_DEFLECTED | DMG_PHYSICAL, 0.0f, 0.0f);
    }
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 2.8f, bs->break_t);
    TEST_ASSERT_EQUAL_INT32(BOSS_BREAK_STANCE, bs->break_kind);
    TEST_ASSERT_EQUAL_INT32(orbs_before + 3, count_alive_mask(g, COMP_INK_ORB));

    int start_events = 0;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_BOSS_BREAK && g->events[i].value == BOSS_BREAK_EV_START) {
            ++start_events;
        }
    }
    TEST_ASSERT_EQUAL_INT32(1, start_events);

    /* Next 20 base dmg hit during Break applies 30 dmg (x1.5). */
    test_rest_boss_bar(g, boss);
    const int32_t dealt = combat_apply_damage(g, boss, 20, DMG_PHYSICAL, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(30, dealt);

    /* Step through the entire 2.8s Break: no projectiles spawn, then END sets 3.0s guard. */
    int end_events = 0;
    en->fire_cd = 0.01f;
    for (int t = 0; t < 175 && bs->break_t > 0.0f; ++t) {
        game_step(g, NULL, NULL);
        TEST_ASSERT_EQUAL_INT32(0, count_alive_mask(g, COMP_PROJ));
        for (int32_t i = 0; i < g->event_count; ++i) {
            if (g->events[i].type == EV_BOSS_BREAK && g->events[i].value == BOSS_BREAK_EV_END) {
                ++end_events;
            }
        }
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, bs->break_t);
    TEST_ASSERT_EQUAL_INT32(1, end_events);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 3.0f, bs->break_guard_t);

    /* During guard, stagger gains are ignored. */
    boss_break_add_stagger(g, boss, 50.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, bs->stagger);
    (void)tengu;
    game_destroy(g);
}

static void test_tengu_phase_transition_ends_break_and_cancels_queued_volley(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    const EntityId tengu = g->run.boss_id;
    BossComp *bs = game_boss_mut(g, tengu);
    HealthComp *hp = game_health_mut(g, tengu);
    g->internal.spawn_cd = 999.0f;

    /* Put Tengu in active Break + queued volley near 50% HP threshold. */
    boss_break_start(g, tengu, BOSS_BREAK_STANCE, 2.8f, 0);
    bs->volley_t = 0.6f;
    bs->volley_pattern = 1;
    hp->hp = hp->max_hp / 2 + 10;
    g->event_count = 0;

    (void)combat_apply_damage(g, tengu, 20, DMG_DEFLECTED | DMG_PHYSICAL, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(1, bs->phase_idx);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.5f, hp->invuln_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, bs->break_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, bs->stagger);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, bs->volley_t);

    bool saw_end = false;
    bool saw_start = false;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_BOSS_BREAK) {
            if (g->events[i].value == BOSS_BREAK_EV_END) {
                saw_end = true;
            } else if (g->events[i].value == BOSS_BREAK_EV_START) {
                saw_start = true;
            }
        }
    }
    TEST_ASSERT_TRUE(saw_end);
    TEST_ASSERT_FALSE(saw_start);
    game_destroy(g);
}

static void test_tengu_break_cancels_active_reverse_vortex(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    const EntityId tengu = g->run.boss_id;
    EnemyComp *en = game_enemy_mut(g, tengu);
    BossComp *bs = game_boss_mut(g, tengu);
    HealthComp *hp = game_health_mut(g, tengu);
    TEST_ASSERT_NOT_NULL(en);
    TEST_ASSERT_NOT_NULL(bs);
    TEST_ASSERT_NOT_NULL(hp);
    g->internal.spawn_cd = 999.0f;

    /* Put Tengu in Phase 2 ready to trigger Pattern D (Reverse Vortex). */
    bs->phase_idx = 1;
    bs->pattern = 3;
    hp->hp = hp->max_hp / 3;
    hp->invuln_t = 0.0f;
    en->fire_cd = 0.001f;

    game_step(g, NULL, NULL);
    TEST_ASSERT_TRUE(g->internal.boss_vortex_t > 0.0f);

    /* Breaking Tengu clears the active reverse vortex immediately. */
    boss_break_add_stagger(g, tengu, boss_break_threshold(g));
    TEST_ASSERT_TRUE(bs->break_t > 0.0f);
    TEST_ASSERT_TRUE(g->internal.boss_vortex_t == 0.0f);

    /* Reverse vortex stays cleared across subsequent ticks while Tengu remains in Break. */
    for (int t = 0; t < 30; ++t) {
        game_step(g, NULL, NULL);
        TEST_ASSERT_TRUE(bs->break_t > 0.0f);
        TEST_ASSERT_TRUE(g->internal.boss_vortex_t == 0.0f);
    }

    game_destroy(g);
}

static void test_boss_stagger_threshold_scales_with_endless_loop_and_caps(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    g->run.act_index = 0;
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 100.0f, boss_break_threshold(g));
    g->run.act_index = 2 * GAME_MAIN_ACT_COUNT;
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 130.0f, boss_break_threshold(g));
    g->run.act_index = 10 * GAME_MAIN_ACT_COUNT;
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 145.0f, boss_break_threshold(g));

    game_destroy(g);
}

static void test_nue_grounded_window_is_2_2s_with_1_6s_endless_floor(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 1, GAME_BOSS_WAVE_INDEX);
    const EntityId nue = g->run.boss_id;
    EnemyComp *en = game_enemy_mut(g, nue);
    BossComp *bs = game_boss_mut(g, nue);
    g->internal.spawn_cd = 999.0f;

    /* Loop 0: grounded window = 2.2s. */
    en->ai_state = 2;
    en->fire_cd = 0.001f;
    enemies_ai_step(g);
    TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 2.2f, en->fire_cd);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 2.2f, bs->window_total);

    /* The next landing is skipped for a second dash, and the one after that tires it x1.4. */
    en->ai_state = 2;
    en->fire_cd = 0.001f;
    enemies_ai_step(g);
    TEST_ASSERT_EQUAL_INT32(0, en->ai_state);
    en->ai_state = 2;
    en->fire_cd = 0.001f;
    enemies_ai_step(g);
    TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 2.2f * 1.4f, bs->window_total);

    /* High Endless loop: floored at 1.6s. */
    g->run.act_index = 10 * GAME_MAIN_ACT_COUNT + 1;
    en->ai_state = 2;
    en->fire_cd = 0.001f;
    enemies_ai_step(g);
    TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 1.6f, en->fire_cd);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 1.6f, bs->window_total);

    game_destroy(g);
}

static void test_nue_grounded_wall_slam_deals_110_stuns_1_6s_and_breaks_cancelling_windup(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 1, GAME_BOSS_WAVE_INDEX);
    const EntityId nue = g->run.boss_id;
    g->internal.spawn_cd = 999.0f;
    TransformComp *tr = game_transform_mut(g, nue);
    VelocityComp *vel = game_velocity_mut(g, nue);
    HealthComp *hp = game_health_mut(g, nue);
    StatusComp *st = game_status_mut(g, nue);
    EnemyComp *en = game_enemy_mut(g, nue);
    BossComp *bs = game_boss_mut(g, nue);

    tr->x = 48.0f;
    tr->y = 360.0f;
    en->ai_state = 1;
    en->windup = 0.45f;
    en->fire_cd = 1.8f;
    bs->window_total = 2.2f;
    const int32_t pat_before = bs->pattern;
    const int32_t hp0 = hp->hp;
    vel->vx = -360.0f;
    vel->vy = 0.0f;
    st->knockback_t = 0.9f;
    const int32_t orbs_before = count_alive_mask(g, COMP_INK_ORB);

    combat_physics_and_slams_step(g);
    TEST_ASSERT_EQUAL_INT32(hp0 - 110, hp->hp);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.6f, st->stun_t);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 2.5f, bs->break_t);
    TEST_ASSERT_EQUAL_INT32(BOSS_BREAK_SLAM, bs->break_kind);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, en->windup);
    TEST_ASSERT_EQUAL_INT32(pat_before, bs->pattern);
    TEST_ASSERT_EQUAL_INT32(orbs_before + 2, count_alive_mask(g, COMP_INK_ORB));

    /* Slam damage is excluded from the x1.5 Break multiplier, whereas physical damage gets x1.5. */
    test_rest_boss_bar(g, nue);
    TEST_ASSERT_EQUAL_INT32(110, combat_apply_damage(g, nue, 110, DMG_PHYSICAL | DMG_SLAM, 0, 0));
    test_rest_boss_bar(g, nue);
    TEST_ASSERT_EQUAL_INT32(30, combat_apply_damage(g, nue, 20, DMG_PHYSICAL, 0, 0));

    /* While Break is active (2.5s), fire_cd stays frozen even after stun expires. */
    const float frozen_cd = en->fire_cd;
    for (int t = 0; t < 140; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        if (bs->break_t > 0.0f) {
            TEST_ASSERT_FLOAT_WITHIN(1e-4f, frozen_cd, en->fire_cd);
            TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
        }
    }
    game_destroy(g);
}

static void test_nue_ink_linked_storm_zap_extends_grounded_window_by_0_4s_up_to_0_8s(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 1, GAME_BOSS_WAVE_INDEX);
    const EntityId nue = g->run.boss_id;
    EnemyComp *en = game_enemy_mut(g, nue);
    BossComp *bs = game_boss_mut(g, nue);
    StatusComp *st = game_status_mut(g, nue);

    en->ai_state = 1;
    en->fire_cd = 2.2f;
    bs->window_total = 2.2f;
    bs->window_bonus = 0.0f;

    /* Negative case: without ink_mark_t, storm zap does NOT extend the window. */
    st->ink_mark_t = 0.0f;
    g->event_count = 0;
    (void)combat_apply_damage(g, nue, 20, DMG_STORM | DMG_REACTION, 0.0f, 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 2.2f, en->fire_cd);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, bs->window_bonus);

    /* With ink_mark_t > 0: extends by +0.4s twice up to +0.8s cap, then stops. */
    st->ink_mark_t = 3.0f;
    g->event_count = 0;
    (void)combat_apply_damage(g, nue, 20, DMG_STORM | DMG_REACTION, 0.0f, 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 2.6f, en->fire_cd);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 2.6f, bs->window_total);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.4f, bs->window_bonus);
    bool saw_extend = false;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_BOSS_BREAK && g->events[i].value == BOSS_BREAK_EV_EXTEND) {
            saw_extend = true;
        }
    }
    TEST_ASSERT_TRUE(saw_extend);

    (void)combat_apply_damage(g, nue, 20, DMG_STORM | DMG_REACTION, 0.0f, 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 3.0f, en->fire_cd);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.8f, bs->window_bonus);

    /* Third zap is capped at +0.8s total bonus. */
    (void)combat_apply_damage(g, nue, 20, DMG_STORM | DMG_REACTION, 0.0f, 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 3.0f, en->fire_cd);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.8f, bs->window_bonus);
    game_destroy(g);
}

static void test_ryu_shielded_head_pings_ward_at_most_every_0_5s_and_shot_passes_through(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    const EntityId head = g->ryu_body.head_id;
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, head));
    const TransformComp *htr = game_transform(g, head);
    const int32_t head_hp0 = game_health(g, head)->hp;
    g->internal.spawn_cd = 999.0f;

    /* Move orbs away so the deflected shot only overlaps the shielded head. */
    for (int k = 0; k < GAME_RYU_ORB_COUNT; ++k) {
        TransformComp *otr = game_transform_mut(g, g->ryu_body.orb_ids[k]);
        if (otr != NULL) {
            otr->x = 1100.0f;
            otr->y = 500.0f;
        }
    }

    const EntityId shot =
        game_debug_spawn_projectile(g, PROJ_ARROW, htr->x - 10.0f, htr->y, 120.0f, 0.0f);
    game_proj_mut(g, shot)->deflected = true;
    g->event_count = 0;

    projectiles_step(g);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, shot));
    TEST_ASSERT_EQUAL_INT32(head_hp0, game_health(g, head)->hp);
    int ward_pings = 0;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_BOSS_WARD) {
            ++ward_pings;
            TEST_ASSERT_EQUAL_INT32(3, g->events[i].value);
        }
    }
    TEST_ASSERT_EQUAL_INT32(1, ward_pings);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, g->internal.ryu_ward_ping_cd);

    /* Second tick immediately after must NOT emit a second ping. */
    g->event_count = 0;
    projectiles_step(g);
    for (int32_t i = 0; i < g->event_count; ++i) {
        TEST_ASSERT_NOT_EQUAL(EV_BOSS_WARD, g->events[i].type);
    }

    /* After 0.5s of Ryu steps, cd returns to 0 and another ping can fire. */
    for (int t = 0; t < 31; ++t) {
        boss_ryu_step(g, head);
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, g->internal.ryu_ward_ping_cd);
    game_destroy(g);
}

static void test_ryu_orb_break_flinches_1_8s_pausing_volleys_and_last_orb_awakens_instead(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    const EntityId head = g->ryu_body.head_id;
    BossComp *hb = game_boss_mut(g, head);
    EnemyComp *hen = game_enemy_mut(g, head);
    g->internal.spawn_cd = 999.0f;

    /* Break orb 0 -> head flinches for 1.8s, no guard, remaining orb takes x1.25. */
    const EntityId orb0 = g->ryu_body.orb_ids[0];
    const EntityId orb1 = g->ryu_body.orb_ids[1];
    test_break_part(g, orb0);
    ecs_flush_destroy(&g->ecs);

    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.8f, hb->break_t);
    TEST_ASSERT_EQUAL_INT32(BOSS_BREAK_FLINCH, hb->break_kind);
    TEST_ASSERT_EQUAL_INT32(25, combat_apply_damage(g, orb1, 20, DMG_PHYSICAL, 0.0f, 0.0f));

    /* During flinch, P1 volleys stay paused (no projectiles spawn). */
    hen->fire_cd = 0.01f;
    for (int t = 0; t < 30; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        TEST_ASSERT_EQUAL_INT32(0, count_alive_mask(g, COMP_PROJ));
    }

    /* Break orb 1 and orb 2 -> Awakening wins (phase 1, invuln 1.5s, break ended). */
    test_break_part(g, orb1);
    ecs_flush_destroy(&g->ecs);
    const EntityId orb2 = g->ryu_body.orb_ids[2];
    test_break_part(g, orb2);
    ecs_flush_destroy(&g->ecs);

    TEST_ASSERT_EQUAL_INT32(1, hb->phase_idx);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.5f, game_health(g, head)->invuln_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, hb->break_t);
    game_destroy(g);
}

static void test_ryu_stagger_break_cancels_dragon_coil_and_cataclysm_totals_x2_5_in_ascension(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    const EntityId head = g->ryu_body.head_id;
    BossComp *hb = game_boss_mut(g, head);
    HealthComp *hhp = game_health_mut(g, head);
    g->internal.spawn_cd = 999.0f;

    /* Move directly into Ascension (Phase 3) with Dragon Coil active. */
    g->ryu_body.orb_broken_mask = 0x7u;
    hb->phase_idx = 2;
    hhp->invuln_t = 0.0f;
    hhp->hp = 1000;
    hhp->max_hp = 2000;
    g->internal.ryu_coil_t = 1.8f;
    g->internal.ryu_coil_active = true;

    /* 2x Cataclysm (+45 each = 90) + 1x Deflected (+14 = 104 >= 100) triggers Stance Break. */
    (void)combat_apply_damage(g, head, 40, DMG_FIRE | DMG_STORM | DMG_CATACLYSM | DMG_REACTION, 0,
                              0);
    (void)combat_apply_damage(g, head, 40, DMG_FIRE | DMG_STORM | DMG_CATACLYSM | DMG_REACTION, 0,
                              0);
    (void)combat_apply_damage(g, head, 20, DMG_DEFLECTED | DMG_PHYSICAL, 0, 0);

    TEST_ASSERT_FLOAT_WITHIN(0.05f, 2.5f, hb->break_t);
    TEST_ASSERT_EQUAL_INT32(BOSS_BREAK_STANCE, hb->break_kind);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, g->internal.ryu_coil_t);
    TEST_ASSERT_FALSE(g->internal.ryu_coil_active);

    /* Ascension (x2.0) + Break Cataclysm exception (x1.25) = x2.5 total: 40 -> 100. */
    test_rest_boss_bar(g, head);
    const int32_t cata_dmg =
        combat_apply_damage(g, head, 40, DMG_FIRE | DMG_STORM | DMG_CATACLYSM | DMG_REACTION, 0, 0);
    TEST_ASSERT_EQUAL_INT32(100, cata_dmg);
    game_destroy(g);
}

static void test_ryu_flinch_clears_surviving_orb_gale_and_cancels_pending_lightning_strikes(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    const EntityId head = g->ryu_body.head_id;
    BossComp *hb = game_boss_mut(g, head);
    EnemyComp *hen = game_enemy_mut(g, head);
    g->internal.spawn_cd = 999.0f;

    const EntityId orb0 = g->ryu_body.orb_ids[0];
    const EntityId orb1 = g->ryu_body.orb_ids[1];
    const EntityId orb2 = g->ryu_body.orb_ids[2];
    BossComp *ob0 = game_boss_mut(g, orb0);
    BossComp *ob2 = game_boss_mut(g, orb2);
    TEST_ASSERT_NOT_NULL(ob0);
    TEST_ASSERT_NOT_NULL(ob2);

    /* Let Storm Orb (slot 1) queue lightning strikes including one on the shrine. */
    g->ryu_body.active_orb_slot = 1;
    hen->fire_cd = 0.005f;
    boss_ryu_step(g, head);

    /* Remove the Storm Orb projectiles so only pending lightning telegraphs threaten the shrine. */
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ)) {
            ecs_destroy(&g->ecs, pid);
        }
    }
    ecs_flush_destroy(&g->ecs);

    int32_t strikes_before = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId gid = ecs_entity_at(&g->ecs, i);
        if (gid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, gid, COMP_GIMMICK)) {
            const GimmickComp *gim = game_gimmick(g, gid);
            if (gim != NULL && gim->kind == (int32_t)GIMMICK_LIGHTNING_STRIKE) {
                ++strikes_before;
            }
        }
    }
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(1, strikes_before);

    /* Simulate surviving Fire and Wind Orbs mid-breath / mid-gust and clear ink from shrine. */
    ob0->gale_t = 0.7f;
    ob0->telegraph = 0.4f;
    ob2->gale_t = 1.5f;
    ob2->telegraph = 0.5f;
    fluid_reset(&g->fluid);
    const int32_t shrine_hp0 = g->shrines[0].hp;

    /* Break Storm Orb while Fire and Wind Orbs survive -> flinch cancels active orb attacks. */
    test_break_part(g, orb1);
    ecs_flush_destroy(&g->ecs);

    TEST_ASSERT_EQUAL_INT32(BOSS_BREAK_FLINCH, hb->break_kind);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.8f, hb->break_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, ob0->gale_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, ob0->telegraph);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, ob2->gale_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, ob2->telegraph);

    int32_t strikes_after = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId gid = ecs_entity_at(&g->ecs, i);
        if (gid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, gid, COMP_GIMMICK)) {
            const GimmickComp *gim = game_gimmick(g, gid);
            if (gim != NULL && gim->kind == (int32_t)GIMMICK_LIGHTNING_STRIKE) {
                ++strikes_after;
            }
        }
    }
    TEST_ASSERT_EQUAL_INT32(0, strikes_after);

    /* Step past the 0.8s lightning fuse while flinched; shrine must take zero lightning damage. */
    for (int t = 0; t < 60; ++t) {
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_EQUAL_INT32(shrine_hp0, g->shrines[0].hp);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, ob0->gale_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, ob2->gale_t);
    game_destroy(g);
}

static void test_nue_wall_slam_during_invuln_bounces_without_stun_slam_event_or_hitstop(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 1, GAME_BOSS_WAVE_INDEX);
    const EntityId nue = g->run.boss_id;
    g->internal.spawn_cd = 999.0f;
    TransformComp *tr = game_transform_mut(g, nue);
    VelocityComp *vel = game_velocity_mut(g, nue);
    HealthComp *hp = game_health_mut(g, nue);
    StatusComp *st = game_status_mut(g, nue);
    EnemyComp *en = game_enemy_mut(g, nue);
    BossComp *bs = game_boss_mut(g, nue);

    /* Wall impact during phase invulnerability: bounce stays, no damage/stun/EV_SLAM/hitstop. */
    tr->x = 48.0f;
    tr->y = 360.0f;
    en->ai_state = 1;
    hp->invuln_t = 1.5f;
    st->stun_t = 0.0f;
    st->knockback_t = 0.9f;
    vel->vx = -360.0f;
    vel->vy = 0.0f;
    g->hitstop_t = 0.0f;
    g->event_count = 0;
    const int32_t hp_invuln = hp->hp;

    combat_physics_and_slams_step(g);
    TEST_ASSERT_EQUAL_INT32(hp_invuln, hp->hp);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, st->stun_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, st->knockback_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, bs->break_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, g->hitstop_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 144.0f, vel->vx);
    for (int32_t i = 0; i < g->event_count; ++i) {
        TEST_ASSERT_NOT_EQUAL(EV_SLAM, g->events[i].type);
    }

    /* Slam crossing the 50% HP phase threshold lands damage/hitstop/EV_SLAM without 1.6s stun. */
    tr->x = 48.0f;
    tr->y = 360.0f;
    en->ai_state = 1;
    bs->phase_idx = 0;
    hp->invuln_t = 0.0f;
    hp->hp = hp->max_hp / 2 + 10;
    const int32_t hp_phase = hp->hp;
    st->stun_t = 0.0f;
    st->knockback_t = 0.9f;
    vel->vx = -360.0f;
    vel->vy = 0.0f;
    g->hitstop_t = 0.0f;
    g->event_count = 0;

    combat_physics_and_slams_step(g);
    /* The slam stops exactly at the phase line instead of eating into the next phase. */
    TEST_ASSERT_EQUAL_INT32(hp_phase - 10, hp->hp);
    TEST_ASSERT_EQUAL_INT32(1, bs->phase_idx);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.5f, hp->invuln_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, st->stun_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, bs->break_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.05f, g->hitstop_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-2f, 144.0f, vel->vx);
    bool saw_slam = false;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_SLAM) {
            saw_slam = true;
        }
    }
    TEST_ASSERT_TRUE(saw_slam);
    game_destroy(g);
}

static void test_ryu_awakening_break_cataclysm_gets_full_x1_5_while_ascension_gets_x2_5(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    const EntityId head = g->ryu_body.head_id;
    BossComp *hb = game_boss_mut(g, head);
    HealthComp *hhp = game_health_mut(g, head);
    g->internal.spawn_cd = 999.0f;

    /* Awakening (Phase 2) Break gets the full x1.5 multiplier even on Cataclysm: 40 -> 60. */
    g->ryu_body.orb_broken_mask = 0x7u;
    hb->phase_idx = 1;
    hhp->invuln_t = 0.0f;
    hhp->hp = 1400;
    hhp->max_hp = 2000;
    boss_break_start(g, head, BOSS_BREAK_STANCE, 2.5f, 0);

    const uint32_t cata_flags = DMG_FIRE | DMG_STORM | DMG_CATACLYSM | DMG_REACTION;
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.5f, boss_break_damage_mul(g, head, cata_flags));
    TEST_ASSERT_EQUAL_INT32(60, combat_apply_damage(g, head, 40, cata_flags, 0.0f, 0.0f));

    /* Ascension (Phase 3) Break gates Cataclysm to x1.25 on top of x2.0 (total x2.5: 40 -> 100). */
    hb->phase_idx = 2;
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.25f, boss_break_damage_mul(g, head, cata_flags));
    test_rest_boss_bar(g, head);
    TEST_ASSERT_EQUAL_INT32(100, combat_apply_damage(g, head, 40, cata_flags, 0.0f, 0.0f));
    game_destroy(g);
}

static void test_tengu_no_cheat_fairness_deflects_volleys_and_triggers_stance_break(void)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(0x7008));
    GameState *g = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(g);
    game_debug_start_act(g, 0);
    for (int t = 0; t < 130 && g->phase == RUN_PHASE_ACT_TRANSITION; ++t) {
        game_step(g, NULL, NULL);
    }
    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);

    int32_t deflects = 0;
    int32_t breaks = 0;
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    float max_undeflected_speed = 0.0f;

    /* Pure autoplay with NO shrine hold and NO ink refill for up to 45s (2700 ticks). */
    for (int t = 0; t < 2700 && g->phase == RUN_PHASE_PLAYING; ++t) {
        const BrushInput in = game_autoplay_input(g);
        game_step(g, &in, NULL);
        for (int32_t i = 0; i < g->event_count; ++i) {
            if (g->events[i].type == EV_DEFLECT) {
                ++deflects;
            } else if (g->events[i].type == EV_BOSS_BREAK &&
                       g->events[i].value == BOSS_BREAK_EV_START) {
                ++breaks;
            }
        }
        for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
            const EntityId pid = ecs_entity_at(&g->ecs, i);
            if (pid.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, pid, COMP_PROJ)) {
                continue;
            }
            const ProjComp *pr = game_proj(g, pid);
            const TransformComp *ptr = game_transform(g, pid);
            const VelocityComp *pvel = game_velocity(g, pid);
            if (pr != NULL && ptr != NULL && pvel != NULL && !pr->deflected &&
                hypotf(ptr->x - sx, ptr->y - sy) <= 150.0f) {
                const float sp = hypotf(pvel->vx, pvel->vy);
                if (sp > max_undeflected_speed) {
                    max_undeflected_speed = sp;
                }
            }
        }
        if (breaks >= 1 && deflects >= 5) {
            break;
        }
    }

    TEST_ASSERT_GREATER_THAN_INT32(0, g->shrines[0].hp);
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(5, deflects);
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(1, breaks);
    /* Undeflected shots never exceed the 365 px/s undeflected cap (never 640 px/s burning cap). */
    TEST_ASSERT_TRUE(max_undeflected_speed <= 366.0f);
    game_destroy(g);
}

static void test_tengu_no_cheat_fairness_clears_tengu_with_single_ultimate(void)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(0x7001));
    GameState *g = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(g);
    game_debug_start_act(g, 0);
    for (int t = 0; t < 130 && g->phase == RUN_PHASE_ACT_TRANSITION; ++t) {
        game_step(g, NULL, NULL);
    }
    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);

    int32_t deflects = 0;
    int32_t cyclones = 0;
    for (int t = 0; t < 6000 && g->phase == RUN_PHASE_PLAYING; ++t) {
        const BrushInput in = game_autoplay_input(g);
        game_step(g, &in, NULL);
        for (int32_t i = 0; i < g->event_count; ++i) {
            if (g->events[i].type == EV_DEFLECT) {
                ++deflects;
            } else if (g->events[i].type == EV_CYCLONE) {
                ++cyclones;
            }
        }
    }
    /* Pure autoplay defeats Tengu cleanly without relying on repeated Cyclone spam. */
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_WAVE_AFTERMATH, g->phase);
    for (int t = 0; t < 90 && g->phase == RUN_PHASE_WAVE_AFTERMATH; ++t) {
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_REWARD, g->phase);
    TEST_ASSERT_GREATER_THAN_INT32(0, g->shrines[0].hp);
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(10, deflects);
    TEST_ASSERT_TRUE(cyclones >= 1 && cyclones <= 2);
    game_destroy(g);
}

static void test_tengu_controlled_brush_deflected_volleys_trigger_stance_break(void)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(0x7010));
    GameState *g = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);

    const EntityId tengu = g->run.boss_id;
    const HealthComp *bhp = game_health(g, tengu);
    BossComp *bbs = game_boss_mut(g, tengu);
    TEST_ASSERT_NOT_NULL(bhp);
    TEST_ASSERT_NOT_NULL(bbs);

    /* Remove non-boss wave escorts so only Tengu's real volleys are present; no ink, HP, or
     * stagger cheats. Start on Pattern 1 (4-Arrow Fan -> Storm Orb + Twin Arrows) so returned
     * volleys reach 100 stagger in Phase 1 before the 50% HP phase transition. */
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && id.index != tengu.index &&
            (ecs_has_mask(&g->ecs, id, COMP_ENEMY) || ecs_has_mask(&g->ecs, id, COMP_PROJ))) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);
    bbs->pattern = 1;
    g->internal.spawn_cd = 999.0f;

    const int32_t shrine_hp0 = g->shrines[0].hp;
    const int32_t boss_hp0 = bhp->hp;
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;

    int32_t deflects = 0;
    bool saw_stagger_buildup = false;
    bool saw_stance_break = false;
    float max_stagger = 0.0f;
    float min_ink = g->player.ink;
    int t_end = 0;

    for (int t = 0; t < 1500 && g->phase == RUN_PHASE_PLAYING && !saw_stance_break; ++t) {
        t_end = t + 1;
        g->internal.spawn_cd = 999.0f;

        /* Find the highest-priority undeflected Tengu projectile approaching the shrine. */
        EntityId target_proj = {ECS_INVALID_INDEX, 0};
        float best_d = 1e9f;
        for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
            const EntityId pid = ecs_entity_at(&g->ecs, i);
            if (pid.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, pid, COMP_PROJ)) {
                continue;
            }
            const ProjComp *pr = game_proj(g, pid);
            const TransformComp *ptr = game_transform(g, pid);
            const VelocityComp *pvel = game_velocity(g, pid);
            if (pr == NULL || ptr == NULL || pvel == NULL || pr->deflected) {
                continue;
            }
            const float to_sx = sx - ptr->x;
            const float to_sy = sy - ptr->y;
            const float d = hypotf(to_sx, to_sy);
            const float psp = hypotf(pvel->vx, pvel->vy);
            if (d <= 1e-4f || psp <= 1e-4f) {
                continue;
            }
            const float toward = (pvel->vx * to_sx + pvel->vy * to_sy) / (psp * d);
            const float score = (pr->kind == PROJ_STORM_ORB && d > 130.0f) ? (d + 120.0f) : d;
            if (toward > 0.25f && d <= 260.0f && score < best_d) {
                best_d = score;
                target_proj = pid;
            }
        }

        BrushInput in = {.pmx = sx, .pmy = sy - 120.0f, .mx = sx, .my = sy - 120.0f};
        if (target_proj.index != ECS_INVALID_INDEX) {
            const TransformComp *ptr = game_transform(g, target_proj);
            const TransformComp *btr = game_transform(g, tengu);
            float tx = (btr != NULL ? btr->x : sx) - ptr->x;
            float ty = (btr != NULL ? btr->y : 160.0f) - ptr->y;
            const float dlen = hypotf(tx, ty);
            if (dlen > 1e-4f) {
                tx /= dlen;
                ty /= dlen;
            } else {
                tx = 0.0f;
                ty = -1.0f;
            }
            /* Angled return stroke across the incoming projectile breaks toward_center < 0.90
             * rapidly and returns the volley straight back into Tengu. 18 px per tick is an
             * ordinary hand speed; a whole-volley sweep would land break and phase change on one
             * tick. */
            const float dx = tx * 0.75f - ty * 0.66f;
            const float dy = ty * 0.75f + tx * 0.66f;
            in = (BrushInput){
                .pmx = ptr->x - dx * 8.0f,
                .pmy = ptr->y - dy * 8.0f,
                .mx = ptr->x + dx * 10.0f,
                .my = ptr->y + dy * 10.0f,
                .paint = true,
            };
        }

        game_step(g, &in, NULL);
        if (g->player.ink < min_ink) {
            min_ink = g->player.ink;
        }
        if (bbs->stagger > max_stagger) {
            max_stagger = bbs->stagger;
        }
        if (bbs->stagger > 0.0f && bbs->break_t <= 0.0f) {
            saw_stagger_buildup = true;
        }
        for (int32_t i = 0; i < g->event_count; ++i) {
            if (g->events[i].type == EV_DEFLECT) {
                ++deflects;
            } else if (g->events[i].type == EV_BOSS_BREAK &&
                       g->events[i].value == BOSS_BREAK_EV_START) {
                saw_stance_break = true;
            }
        }
    }

    char msg[192];
    snprintf(msg, sizeof msg,
             "t=%d phase=%d shrine=%d/%d deflects=%d hp=%d/%d boss_phase=%d stagger=%.1f/%.1f "
             "ink=%.1f",
             t_end, (int)g->phase, g->shrines[0].hp, shrine_hp0, deflects, bhp->hp, boss_hp0,
             bbs->phase_idx, bbs->stagger, max_stagger, min_ink);
    TEST_ASSERT_TRUE_MESSAGE(saw_stance_break, msg);
    TEST_ASSERT_EQUAL_INT32_MESSAGE(shrine_hp0, g->shrines[0].hp, msg);
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(5, deflects);
    TEST_ASSERT_TRUE(saw_stagger_buildup);
    TEST_ASSERT_EQUAL_INT32(BOSS_BREAK_STANCE, bbs->break_kind);
    TEST_ASSERT_TRUE(bbs->break_t > 2.5f);
    TEST_ASSERT_LESS_THAN_INT32(boss_hp0, bhp->hp);
    TEST_ASSERT_TRUE(min_ink < g->player.ink_max);
    TEST_ASSERT_TRUE(min_ink > 0.0f);
    game_destroy(g);
}

static int32_t count_events_of_type(const GameState *g, GameEventType type)
{
    int32_t n = 0;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == type) {
            ++n;
        }
    }
    return n;
}

static int32_t count_events_of_type_val(const GameState *g, GameEventType type, int32_t value)
{
    int32_t n = 0;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == type && g->events[i].value == value) {
            ++n;
        }
    }
    return n;
}

static void test_enemy_launch_events_regular_ecs_full_and_non_launch_paths(void)
{
    typedef struct {
        EnemyDefId enemy;
        ProjKind proj;
    } ShooterCase;
    static const ShooterCase k_shooters[] = {
        {ENEMY_ARCHER, PROJ_ARROW},
        {ENEMY_LANTERN_FIRE, PROJ_FIREBALL},
        {ENEMY_LANTERN_STORM, PROJ_STORM_ORB},
        {ENEMY_KAMAITACHI, PROJ_WIND_SICKLE},
        {ENEMY_OFUDA_FOX, PROJ_HOMING_OFUDA},
    };

    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    for (size_t i = 0; i < sizeof k_shooters / sizeof k_shooters[0]; ++i) {
        test_start_neutral_wave(g, 0);
        clear_enemies_and_projs(g);
        const EntityId eid = game_debug_spawn_enemy(g, k_shooters[i].enemy, 260.0f, 240.0f);
        TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, eid.index);
        EnemyComp *en = game_enemy_mut(g, eid);
        TEST_ASSERT_NOT_NULL(en);
        en->fire_cd = 0.001f;
        en->absorbed_ink = 99.0f;

        g->event_count = 0;
        enemies_ai_step(g);
        TEST_ASSERT_EQUAL_INT32(1, count_projectiles(g));
        TEST_ASSERT_EQUAL_INT32(1, count_events_of_type(g, EV_ENEMY_FIRE));
        TEST_ASSERT_EQUAL_INT32(
            1, count_events_of_type_val(g, EV_ENEMY_FIRE, (int32_t)k_shooters[i].proj));

        /* Full ECS prevents projectile spawn and emits zero EV_ENEMY_FIRE. */
        while (game_spawn_entity(g, COMP_TRANSFORM).index != ECS_INVALID_INDEX) {
        }
        en->fire_cd = 0.001f;
        g->event_count = 0;
        enemies_ai_step(g);
        TEST_ASSERT_EQUAL_INT32(1, count_projectiles(g));
        TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_ENEMY_FIRE));
    }

    /* Debug spawn, bounce, and deflect emit zero EV_ENEMY_FIRE. */
    test_start_neutral_wave(g, 0);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    g->event_count = 0;
    const EntityId dbg_orb =
        game_debug_spawn_projectile(g, PROJ_BOUNCE_ORB, 10.0f, 360.0f, -240.0f, 0.0f);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, dbg_orb.index);
    TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_ENEMY_FIRE));
    projectiles_step(g);
    TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_ENEMY_FIRE));
    TEST_ASSERT_EQUAL_INT32(1, game_proj(g, dbg_orb)->bounces_left);

    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    const EntityId shot = game_debug_spawn_projectile(g, PROJ_ARROW, sx - 160.0f, sy, 240.0f, 0.0f);
    static const float k_ink[FLUID_MAX_CHANNELS] = {0.8f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, sx - 160.0f, sy, 6.0f, -120.0f, -180.0f, k_ink);
    g->event_count = 0;
    projectiles_step(g);
    TEST_ASSERT_TRUE(game_proj(g, shot)->deflected);
    TEST_ASSERT_EQUAL_INT32(1, count_events_of_type(g, EV_DEFLECT));
    TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_ENEMY_FIRE));

    game_destroy(g);
}

static void test_boss_telegraph_and_volley_events_for_tengu_nue_and_ryu(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* 1. Tengu: single warning across full windup, 4 arrows with 1 launch cue, phase/Break reset.
     */
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);
    const EntityId tengu = g->run.boss_id;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && id.index != tengu.index &&
            ecs_has_mask(&g->ecs, id, COMP_ENEMY)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);
    g->internal.spawn_cd = 999.0f;

    EnemyComp *ten = game_enemy_mut(g, tengu);
    BossComp *tb = game_boss_mut(g, tengu);
    tb->pattern = 1;
    ten->fire_cd = 0.62f;

    int32_t warn_arrow = 0;
    int32_t launch_arrow = 0;
    int32_t arrow_projs_peak = 0;
    for (int t = 0; t < 90; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        warn_arrow += count_events_of_type_val(g, EV_BOSS_TELEGRAPH, BOSS_CUE_TENGU_ARROW);
        launch_arrow += count_events_of_type_val(g, EV_ENEMY_FIRE, PROJ_ARROW);
        const int32_t p = count_projectiles(g);
        if (p > arrow_projs_peak) {
            arrow_projs_peak = p;
        }
    }
    TEST_ASSERT_EQUAL_INT32(1, warn_arrow);
    TEST_ASSERT_EQUAL_INT32(1, launch_arrow);
    TEST_ASSERT_EQUAL_INT32(4, arrow_projs_peak);

    /* Break mid-windup clears latch so the resumed warning after Break fires one fresh cue. */
    tb->pattern = 0;
    ten->fire_cd = 0.55f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT32(1, count_events_of_type_val(g, EV_BOSS_TELEGRAPH, BOSS_CUE_TENGU_FIRE));
    boss_break_start(g, tengu, BOSS_BREAK_STANCE, 0.2f, 0);
    TEST_ASSERT_EQUAL_INT(BOSS_CUE_NONE, g->internal.boss_telegraph_cue);
    int32_t post_break_warn = 0;
    for (int t = 0; t < 70; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        post_break_warn += count_events_of_type_val(g, EV_BOSS_TELEGRAPH, BOSS_CUE_TENGU_FIRE);
    }
    TEST_ASSERT_EQUAL_INT32(1, post_break_warn);

    /* Phase transition mid-windup clears latch so post-invuln telegraph fires one fresh cue. */
    fluid_reset(&g->fluid);
    game_status_mut(g, tengu)->ink_mark_t = 0.0f;
    HealthComp *thp = game_health_mut(g, tengu);
    thp->hp = thp->max_hp;
    thp->invuln_t = 0.0f;
    tb->pattern = 0;
    ten->fire_cd = 0.55f;
    game_step(g, NULL, NULL);
    test_cross_boss_phase(g, tengu);
    TEST_ASSERT_EQUAL_INT32(1, tb->phase_idx);
    TEST_ASSERT_EQUAL_INT(BOSS_CUE_NONE, g->internal.boss_telegraph_cue);

    /* 2. Nue: dash warning survives stun, stopped volley emits 3 orbs + 1 cue, phase transition
     * preserves same attack latch but re-triggers when pattern switches from Orbs to Night Cry. */
    start_act_wave(g, 1, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_NUE);
    const EntityId nue = g->run.boss_id;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && id.index != nue.index &&
            ecs_has_mask(&g->ecs, id, COMP_ENEMY)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);
    g->internal.spawn_cd = 999.0f;

    EnemyComp *nen = game_enemy_mut(g, nue);
    BossComp *nb = game_boss_mut(g, nue);
    StatusComp *nst = game_status_mut(g, nue);
    nen->ai_state = 0;
    nen->fire_cd = 0.5f;
    int32_t dash_warns = 0;
    for (int t = 0; t < 45; ++t) {
        if (t == 5) {
            nst->stun_t = 0.1f;
        }
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        dash_warns += count_events_of_type_val(g, EV_BOSS_TELEGRAPH, BOSS_CUE_NUE_DASH);
        if (nen->ai_state == 2) {
            break;
        }
    }
    TEST_ASSERT_EQUAL_INT32(1, dash_warns);
    TEST_ASSERT_EQUAL_INT(BOSS_CUE_NONE, g->internal.boss_telegraph_cue);

    /* Stopped windup: even pattern replays Orbs across phase change without duplicate cue. */
    nen->ai_state = 1;
    nen->windup = 0.65f;
    nen->fire_cd = 2.0f;
    nb->pattern = 0;
    nb->phase_idx = 0;
    nb->pattern_timer = 99.0f;
    int32_t orb_warns = 0;
    int32_t bounce_launch = 0;
    for (int t = 0; t < 5; ++t) {
        game_step(g, NULL, NULL);
        orb_warns += count_events_of_type_val(g, EV_BOSS_TELEGRAPH, BOSS_CUE_NUE_ORBS);
    }
    TEST_ASSERT_EQUAL_INT32(1, orb_warns);
    test_cross_boss_phase(g, nue);
    TEST_ASSERT_EQUAL_INT32(1, nb->phase_idx);
    TEST_ASSERT_EQUAL_INT(BOSS_CUE_NUE_ORBS, g->internal.boss_telegraph_cue);
    for (int t = 0; t < 150; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        orb_warns += count_events_of_type_val(g, EV_BOSS_TELEGRAPH, BOSS_CUE_NUE_ORBS);
        bounce_launch += count_events_of_type_val(g, EV_ENEMY_FIRE, PROJ_BOUNCE_ORB);
        if (bounce_launch > 0) {
            break;
        }
    }
    TEST_ASSERT_EQUAL_INT32(1, orb_warns);
    TEST_ASSERT_EQUAL_INT32(1, bounce_launch);
    TEST_ASSERT_EQUAL_INT32(3, count_projectiles(g));

    /* Odd pattern switching Orbs -> Night Cry across Phase 2 emits one fresh BOSS_CUE_NUE_CRY. */
    start_act_wave(g, 1, GAME_BOSS_WAVE_INDEX);
    const EntityId nue2 = g->run.boss_id;
    g->internal.spawn_cd = 999.0f;
    EnemyComp *nen2 = game_enemy_mut(g, nue2);
    BossComp *nb2 = game_boss_mut(g, nue2);
    nen2->ai_state = 1;
    nen2->windup = 0.65f;
    nen2->fire_cd = 2.0f;
    nb2->pattern = 1;
    nb2->phase_idx = 0;
    nb2->pattern_timer = 99.0f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT32(1, count_events_of_type_val(g, EV_BOSS_TELEGRAPH, BOSS_CUE_NUE_ORBS));
    test_cross_boss_phase(g, nue2);
    TEST_ASSERT_EQUAL_INT32(1, nb2->phase_idx);
    int32_t cry_warns = 0;
    for (int t = 0; t < 120; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        cry_warns += count_events_of_type_val(g, EV_BOSS_TELEGRAPH, BOSS_CUE_NUE_CRY);
    }
    TEST_ASSERT_EQUAL_INT32(1, cry_warns);

    /* 3. Ryu: Phase 1 orb warning holds cooldown while offscreen and resumes onscreen without
     * re-emitting a latched cue; Phase 2 mixed breath spawns 6 shots with 2 family cues; Coil
     * emits warning and 0 launch cues. */
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_RYU);
    const EntityId ryu = g->run.boss_id;
    g->internal.spawn_cd = 999.0f;
    EnemyComp *ren = game_enemy_mut(g, ryu);
    BossComp *rb = game_boss_mut(g, ryu);
    ren->fire_cd = 0.60f;
    g->ryu_body.active_orb_slot = 0;
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT32(1,
                            count_events_of_type_val(g, EV_BOSS_TELEGRAPH, BOSS_CUE_RYU_ORB_FIRE));

    /* Break orb 0 -> flinch clears latch and selects orb 1 (450 px along ryu_body.trail). Stage
     * the trail offscreen so boss_ryu_step evaluates orb 1 offscreen and holds fire_cd. */
    const EntityId orb0 = g->ryu_body.orb_ids[0];
    test_break_part(g, orb0);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT(BOSS_CUE_NONE, g->internal.boss_telegraph_cue);
    rb->break_t = 0.0f;
    ren->fire_cd = 0.80f;
    const EntityId orb1 = g->ryu_body.orb_ids[1];
    const TransformComp *rtr = game_transform(g, ryu);
    TEST_ASSERT_NOT_NULL(rtr);
    g->ryu_body.trail[0] = (GameVec2){rtr->x, -600.0f};
    g->ryu_body.trail[1] = (GameVec2){rtr->x, rtr->y};
    g->ryu_body.trail_head = 1;
    g->ryu_body.trail_count = 2;
    for (int t = 0; t < 5; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        const TransformComp *o1tr = game_transform(g, orb1);
        TEST_ASSERT_NOT_NULL(o1tr);
        TEST_ASSERT_TRUE(o1tr->y < 0.0f);
        TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.80f, ren->fire_cd);
        TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_BOSS_TELEGRAPH));
        TEST_ASSERT_EQUAL_INT(BOSS_CUE_NONE, g->internal.boss_telegraph_cue);
    }

    /* Move trail onscreen -> orb 1 resumes cooldown and emits BOSS_CUE_RYU_ORB_STORM once. */
    rtr = game_transform(g, ryu);
    g->ryu_body.trail[0] = (GameVec2){1160.0f, rtr->y};
    g->ryu_body.trail[1] = (GameVec2){rtr->x, rtr->y};
    g->ryu_body.trail_head = 1;
    g->ryu_body.trail_count = 2;
    int32_t storm_orb_warns = 0;
    for (int t = 0; t < 15; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        storm_orb_warns += count_events_of_type_val(g, EV_BOSS_TELEGRAPH, BOSS_CUE_RYU_ORB_STORM);
    }
    const TransformComp *o1tr_on = game_transform(g, orb1);
    TEST_ASSERT_NOT_NULL(o1tr_on);
    TEST_ASSERT_TRUE(o1tr_on->x >= 0.0f && o1tr_on->x <= (float)INK_SCREEN_W &&
                     o1tr_on->y >= 0.0f && o1tr_on->y <= (float)INK_SCREEN_H);
    TEST_ASSERT_TRUE(ren->fire_cd < 0.65f);
    TEST_ASSERT_EQUAL_INT32(1, storm_orb_warns);
    TEST_ASSERT_EQUAL_INT(BOSS_CUE_RYU_ORB_STORM, g->internal.boss_telegraph_cue);

    /* Moving orb 1 offscreen mid-telegraph clamps fire_cd to 0.75f and preserves its cue latch. */
    rtr = game_transform(g, ryu);
    g->ryu_body.trail[0] = (GameVec2){rtr->x, -600.0f};
    g->ryu_body.trail[1] = (GameVec2){rtr->x, rtr->y};
    g->ryu_body.trail_head = 1;
    g->ryu_body.trail_count = 2;
    for (int t = 0; t < 2; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        TEST_ASSERT_TRUE(game_transform(g, orb1)->y < 0.0f);
        TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.75f, ren->fire_cd);
        TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_BOSS_TELEGRAPH));
        TEST_ASSERT_EQUAL_INT(BOSS_CUE_RYU_ORB_STORM, g->internal.boss_telegraph_cue);
    }
    rtr = game_transform(g, ryu);
    g->ryu_body.trail[0] = (GameVec2){1160.0f, rtr->y};
    g->ryu_body.trail[1] = (GameVec2){rtr->x, rtr->y};
    g->ryu_body.trail_head = 1;
    g->ryu_body.trail_count = 2;
    for (int t = 0; t < 12; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_BOSS_TELEGRAPH));
    }
    TEST_ASSERT_TRUE(ren->fire_cd < 0.65f);

    /* Break remaining orbs -> Awakening clears latch cleanly. */
    test_break_part(g, g->ryu_body.orb_ids[1]);
    test_break_part(g, g->ryu_body.orb_ids[2]);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT32(1, rb->phase_idx);
    TEST_ASSERT_EQUAL_INT(BOSS_CUE_NONE, g->internal.boss_telegraph_cue);

    /* Fresh Ryu for Phase 2 Breath/Coil/Ascension so patrol phase is decoupled from Phase 1 hold.
     */
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_RYU);
    const EntityId ryu2 = g->run.boss_id;
    g->internal.spawn_cd = 999.0f;
    EnemyComp *ren2 = game_enemy_mut(g, ryu2);
    BossComp *rb2 = game_boss_mut(g, ryu2);
    HealthComp *rhp2 = game_health_mut(g, ryu2);
    for (int s = 0; s < GAME_RYU_ORB_COUNT; ++s) {
        test_break_part(g, g->ryu_body.orb_ids[s]);
    }
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT32(1, rb2->phase_idx);
    TEST_ASSERT_EQUAL_INT(BOSS_CUE_NONE, g->internal.boss_telegraph_cue);

    fluid_reset(&g->fluid);
    rhp2->invuln_t = 0.0f;
    rb2->break_t = 0.0f;
    game_status_mut(g, ryu2)->ink_mark_t = 0.0f;
    rb2->pattern = 0;
    rb2->pattern_timer = 10.0f;
    ren2->fire_cd = 0.60f;
    ren2->absorbed_ink = 99.0f;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);
    int32_t breath_warns = 0;
    int32_t breath_fire = 0;
    int32_t breath_storm = 0;
    int32_t breath_shots_peak = 0;
    for (int t = 0; t < 70; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        breath_warns += count_events_of_type_val(g, EV_BOSS_TELEGRAPH, BOSS_CUE_RYU_BREATH);
        breath_fire += count_events_of_type_val(g, EV_ENEMY_FIRE, PROJ_FIREBALL);
        breath_storm += count_events_of_type_val(g, EV_ENEMY_FIRE, PROJ_STORM_ORB);
        const int32_t p = count_projectiles(g);
        if (p > breath_shots_peak) {
            breath_shots_peak = p;
        }
        if (breath_fire > 0) {
            break;
        }
    }
    TEST_ASSERT_EQUAL_INT32(1, breath_warns);
    TEST_ASSERT_EQUAL_INT32(1, breath_fire);
    TEST_ASSERT_EQUAL_INT32(1, breath_storm);
    TEST_ASSERT_EQUAL_INT32(6, breath_shots_peak);

    /* Ryu Coil: warning emits once, commit emits zero EV_ENEMY_FIRE. */
    game_status_mut(g, ryu2)->ink_mark_t = 0.0f;
    rb2->pattern = 1;
    rb2->pattern_timer = 0.0f;
    ren2->fire_cd = 0.70f;
    int32_t coil_warns = 0;
    int32_t coil_fires = 0;
    for (int t = 0; t < 70; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        game_step(g, NULL, NULL);
        coil_warns += count_events_of_type_val(g, EV_BOSS_TELEGRAPH, BOSS_CUE_RYU_COIL);
        coil_fires += count_events_of_type(g, EV_ENEMY_FIRE);
        if (g->internal.ryu_coil_t > 0.0f) {
            break;
        }
    }
    TEST_ASSERT_EQUAL_INT32(1, coil_warns);
    TEST_ASSERT_EQUAL_INT32(0, coil_fires);
    TEST_ASSERT_EQUAL_INT(BOSS_CUE_NONE, g->internal.boss_telegraph_cue);

    /* Ryu Ascension transition mid-windup clears latch cleanly. */
    fluid_reset(&g->fluid);
    game_status_mut(g, ryu2)->ink_mark_t = 0.0f;
    g->internal.ryu_coil_t = 0.0f;
    rhp2->hp = rhp2->max_hp;
    rhp2->invuln_t = 0.0f;
    rb2->pattern = 0;
    rb2->pattern_timer = 10.0f;
    ren2->fire_cd = 0.55f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT(BOSS_CUE_RYU_BREATH, g->internal.boss_telegraph_cue);
    test_cross_boss_phase(g, ryu2);
    TEST_ASSERT_EQUAL_INT32(2, rb2->phase_idx);
    TEST_ASSERT_EQUAL_INT(BOSS_CUE_NONE, g->internal.boss_telegraph_cue);

    game_destroy(g);
}

static void test_event_queue_optional_eviction_and_determinism_hash(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    g->event_count = 0;
    g->dropped_events = 0;

    for (int32_t i = 0; i < 120; ++i) {
        TEST_ASSERT_TRUE(game_push_event(g, (GameEvent){.type = EV_KILL, .value = i}));
    }
    for (int rep = 0; rep < 4; ++rep) {
        for (int32_t k = 0; k < PROJ_KIND_COUNT; ++k) {
            (void)game_push_event(g, (GameEvent){.type = EV_ENEMY_FIRE, .value = k});
        }
        (void)game_push_event(g,
                              (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_TENGU_FIRE});
    }
    TEST_ASSERT_EQUAL_INT32(127, g->event_count);
    TEST_ASSERT_EQUAL_UINT32(0u, g->dropped_events);

    for (int32_t i = 120; i < 128; ++i) {
        TEST_ASSERT_TRUE(game_push_event(g, (GameEvent){.type = EV_KILL, .value = i}));
    }
    TEST_ASSERT_EQUAL_INT32(GAME_MAX_EVENTS, g->event_count);
    TEST_ASSERT_EQUAL_UINT32(0u, g->dropped_events);
    for (int32_t i = 0; i < GAME_MAX_EVENTS; ++i) {
        TEST_ASSERT_EQUAL_INT(EV_KILL, g->events[i].type);
        TEST_ASSERT_EQUAL_INT32(i, g->events[i].value);
    }
    TEST_ASSERT_FALSE(game_push_event(g, (GameEvent){.type = EV_KILL, .value = 999}));
    TEST_ASSERT_EQUAL_UINT32(1u, g->dropped_events);

    /* Same-seed repeatability across two identical runs emitting launch and warning events. */
    GameState *g2 = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g2);
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(0x47c0de01));
    game_init(g, &cfg);
    game_init(g2, &cfg);
    test_start_neutral_wave(g, GAME_BOSS_WAVE_INDEX);
    test_start_neutral_wave(g2, GAME_BOSS_WAVE_INDEX);
    int32_t total_launches = 0;
    int32_t total_warns = 0;
    for (int t = 0; t < 240; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        g2->shrines[0].hp = g2->shrines[0].max_hp;
        const BrushInput in = game_autoplay_input(g);
        const GameCommand cmd = game_autoplay_command(g);
        game_step(g, &in, &cmd);
        game_step(g2, &in, &cmd);
        total_launches += count_events_of_type(g, EV_ENEMY_FIRE);
        total_warns += count_events_of_type(g, EV_BOSS_TELEGRAPH);
    }
    TEST_ASSERT_GREATER_THAN_INT32(0, total_launches);
    TEST_ASSERT_GREATER_THAN_INT32(0, total_warns);
    TEST_ASSERT_EQUAL_HEX64(game_hash(g), game_hash(g2));

    game_destroy(g2);
    game_destroy(g);
}

static void test_cataclysm_within_blast_radius_adds_ryu_stagger_once(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_RYU);
    const EntityId ryu = g->run.boss_id;
    g->internal.spawn_cd = 999.0f;

    /* Break all 3 orbs to awaken Ryu (Phase 2), clear invulnerability, and give ample HP. */
    for (int s = 0; s < GAME_RYU_ORB_COUNT; ++s) {
        test_break_part(g, g->ryu_body.orb_ids[s]);
    }
    ecs_flush_destroy(&g->ecs);

    TransformComp *rtr = game_transform_mut(g, ryu);
    HealthComp *rhp = game_health_mut(g, ryu);
    BossComp *rb = game_boss_mut(g, ryu);
    StatusComp *rst = game_status_mut(g, ryu);
    TEST_ASSERT_NOT_NULL(rtr);
    TEST_ASSERT_NOT_NULL(rhp);
    TEST_ASSERT_NOT_NULL(rb);
    TEST_ASSERT_NOT_NULL(rst);
    TEST_ASSERT_EQUAL_INT32(1, rb->phase_idx);

    rtr->x = 420.0f;
    rtr->y = 220.0f;
    rhp->hp = 2000;
    rhp->max_hp = 2000;
    rhp->invuln_t = 0.0f;
    rb->stagger = 0.0f;
    rb->break_t = 0.0f;
    rb->break_guard_t = 0.0f;
    rst->ink_mark_t = 0.0f;
    g->internal.cataclysm_cd = 0.0f;
    memset(g->internal.thunderburst_block_cd, 0, sizeof g->internal.thunderburst_block_cd);

    /* Paint a dense 3-element (Ink + Fire + Storm) patch directly on Ryu's head (< 140px). */
    fluid_reset(&g->fluid);
    static const float k_tri[FLUID_MAX_CHANNELS] = {1.2f, 1.2f, 1.2f, 0.0f};
    fluid_splat(&g->fluid, rtr->x, rtr->y, 6.0f, 0.0f, 0.0f, k_tri);
    fluid_sanitize_channels(&g->fluid);

    const int32_t hp_before = rhp->hp;
    const int32_t cata_before = g->run.cataclysms;
    game_step(g, NULL, NULL);

    TEST_ASSERT_EQUAL_INT32(cata_before + 1, g->run.cataclysms);
    /* Single Cataclysm awards +45 stagger once (never +90 from blast + bolt double-count). */
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 45.0f, rb->stagger);
    /* Both blast (80) and follow-up bolt (30 * 0.5 boss storm resist = 15, boosted by ink mark
     * applied by the blast) still deal full combined damage (> 80). */
    TEST_ASSERT_GREATER_THAN_INT32(80, hp_before - rhp->hp);

    game_destroy(g);
}

static void test_ryu_awakening_clears_pending_lightning_and_ascension_clears_coil(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_RYU);
    const EntityId ryu = g->run.boss_id;
    g->internal.spawn_cd = 999.0f;

    /* Part A: Break first 2 orbs, spawn a pending Lightning Strike right on the shrine, then break
     * the final orb to enter Awakening invulnerability. */
    test_break_part(g, g->ryu_body.orb_ids[0]);
    test_break_part(g, g->ryu_body.orb_ids[1]);
    ecs_flush_destroy(&g->ecs);

    const EntityId strike = game_spawn_entity(g, COMP_TRANSFORM | COMP_GIMMICK);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, strike.index);
    game_transform_mut(g, strike)->x = g->shrines[0].x;
    game_transform_mut(g, strike)->y = g->shrines[0].y;
    game_transform_mut(g, strike)->radius = 40.0f;
    game_gimmick_mut(g, strike)->kind = (int32_t)GIMMICK_LIGHTNING_STRIKE;
    game_gimmick_mut(g, strike)->elem_kind = (int32_t)GIMMICK_ELEM_STORM;
    game_gimmick_mut(g, strike)->timer = 0.08f;

    const int32_t shrine_hp0 = g->shrines[0].hp;
    const EntityId final_orb = g->ryu_body.orb_ids[2];
    test_break_part(g, final_orb);
    ecs_flush_destroy(&g->ecs);

    BossComp *rb = game_boss_mut(g, ryu);
    HealthComp *rhp = game_health_mut(g, ryu);
    TEST_ASSERT_NOT_NULL(rb);
    TEST_ASSERT_NOT_NULL(rhp);
    TEST_ASSERT_EQUAL_INT32(1, rb->phase_idx);
    TEST_ASSERT_TRUE(rhp->invuln_t > 1.0f);
    TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, strike));

    for (int t = 0; t < 30; ++t) {
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_EQUAL_INT32(shrine_hp0, g->shrines[0].hp);

    /* Part B: Crossing 40% HP into Ascension cancels active Dragon Coil cleanly. */
    rhp->invuln_t = 0.0f;
    rhp->hp = (rhp->max_hp * 2) / 5 + 5;
    g->internal.ryu_coil_t = 1.8f;
    g->internal.ryu_coil_active = true;

    (void)combat_apply_damage(g, ryu, 40, DMG_PHYSICAL, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(2, rb->phase_idx);
    TEST_ASSERT_TRUE(rhp->invuln_t > 1.0f);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, g->internal.ryu_coil_t);
    TEST_ASSERT_FALSE(g->internal.ryu_coil_active);

    for (int t = 0; t < 15; ++t) {
        game_step(g, NULL, NULL);
        TEST_ASSERT_EQUAL_FLOAT(0.0f, g->internal.ryu_coil_t);
        TEST_ASSERT_FALSE(g->internal.ryu_coil_active);
    }

    game_destroy(g);
}

static void test_same_tick_phase_transition_strips_stale_boss_telegraph(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);
    const EntityId tengu = g->run.boss_id;
    g->internal.spawn_cd = 999.0f;

    /* Remove escorts so only Tengu + our deflected shot act on this tick. */
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && id.index != tengu.index &&
            ecs_has_mask(&g->ecs, id, COMP_ENEMY)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);

    TransformComp *ttr = game_transform_mut(g, tengu);
    HealthComp *thp = game_health_mut(g, tengu);
    EnemyComp *ten = game_enemy_mut(g, tengu);
    BossComp *tb = game_boss_mut(g, tengu);
    TEST_ASSERT_NOT_NULL(ttr);
    TEST_ASSERT_NOT_NULL(thp);
    TEST_ASSERT_NOT_NULL(ten);
    TEST_ASSERT_NOT_NULL(tb);

    /* Stage Tengu so enemies_ai_step begins its telegraph on this exact tick, while a deflected
     * fireball hits Tengu in projectiles_step (later on the same tick) and crosses 50% HP. */
    thp->invuln_t = 0.0f;
    thp->hp = thp->max_hp / 2 + 5;
    tb->phase_idx = 0;
    tb->telegraph = 0.0f;
    ten->fire_cd = 0.60f;
    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;

    const EntityId shot =
        game_debug_spawn_projectile(g, PROJ_FIREBALL, ttr->x, ttr->y, 200.0f, 0.0f);
    ProjComp *pr = game_proj_mut(g, shot);
    TEST_ASSERT_NOT_NULL(pr);
    pr->deflected = true;

    game_step(g, NULL, NULL);

    TEST_ASSERT_EQUAL_INT32(1, tb->phase_idx);
    TEST_ASSERT_EQUAL_INT(BOSS_CUE_NONE, g->internal.boss_telegraph_cue);
    TEST_ASSERT_EQUAL_INT32(1, count_events_of_type(g, EV_BOSS_PHASE));
    TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_BOSS_TELEGRAPH));

    game_destroy(g);
}

static void test_deflected_projectile_skips_invulnerable_boss_for_vulnerable_target(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);
    const EntityId tengu = g->run.boss_id;
    g->internal.spawn_cd = 999.0f;

    /* Clear escorts and place an invulnerable boss closer than a vulnerable archer. */
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && id.index != tengu.index &&
            ecs_has_mask(&g->ecs, id, COMP_ENEMY)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);

    TransformComp *ttr = game_transform_mut(g, tengu);
    HealthComp *thp = game_health_mut(g, tengu);
    TEST_ASSERT_NOT_NULL(ttr);
    TEST_ASSERT_NOT_NULL(thp);
    ttr->x = 400.0f;
    ttr->y = 240.0f;
    thp->invuln_t = 1.5f;

    const EntityId archer = game_debug_spawn_enemy(g, ENEMY_ARCHER, 480.0f, 320.0f);
    HealthComp *ahp = game_health_mut(g, archer);
    TEST_ASSERT_NOT_NULL(ahp);
    ahp->invuln_t = 0.0f;
    const int32_t archer_hp0 = ahp->hp;

    /* Spawn a deflected fireball overlapping the invulnerable boss moving toward the archer. */
    const EntityId shot =
        game_debug_spawn_projectile(g, PROJ_FIREBALL, 405.0f, 245.0f, 180.0f, 180.0f);
    ProjComp *pr = game_proj_mut(g, shot);
    TEST_ASSERT_NOT_NULL(pr);
    pr->deflected = true;

    fluid_reset(&g->fluid);
    bool archer_damaged = false;
    for (int t = 0; t < 45; ++t) {
        projectiles_step(g);
        ecs_flush_destroy(&g->ecs);
        if (!ecs_is_alive(&g->ecs, archer) || game_health(g, archer)->hp < archer_hp0) {
            archer_damaged = true;
            break;
        }
    }
    TEST_ASSERT_TRUE(archer_damaged);

    game_destroy(g);
}

static void test_vortex_clash_counters_tengu_and_ryu_with_refund_stagger_and_hitstop(void)
{
    /* 1. Countering O-Tengu reverse vortex with CW Cyclone within 140px. */
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_TENGU);
    const EntityId tengu = g->run.boss_id;
    game_health_mut(g, tengu)->invuln_t = 0.0f;
    game_boss_mut(g, tengu)->stagger = 10.0f;

    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    g->internal.boss_vortex_t = 1.2f;
    g->internal.boss_vortex_x = sx;
    g->internal.boss_vortex_y = sy;
    g->player.ink = 40.0f;
    g->player.cyclone_cd = 0.0f;
    g->player.cyclone_ccw_cd = 0.0f;

    /* CCW cyclone must NOT counter the reverse vortex. */
    const BrushInput ccw_in = {
        .mx = sx + 50.0f,
        .my = sy,
        .pmx = sx + 50.0f,
        .pmy = sy,
        .cyclone = true,
        .cyclone_ccw = true,
    };
    game_step(g, &ccw_in, NULL);
    TEST_ASSERT_TRUE(g->internal.boss_vortex_t > 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 10.0f, game_boss(g, tengu)->stagger);

    /* CW cyclone within 140px shatters the vortex, refunds +24 ink, clears the post-cast regen
     * pause, adds +45 stagger, sets 0.045s hitstop, and emits BOSS_BREAK_EV_COUNTER. */
    g->player.ink = 40.0f;
    g->player.cyclone_cd = 0.0f;
    const float ink_before = g->player.ink;
    const float cyc_cost = player_skills_cyclone_cost(g);
    const BrushInput cw_in = {
        .mx = sx + 80.0f,
        .my = sy,
        .pmx = sx + 80.0f,
        .pmy = sy,
        .cyclone = true,
        .cyclone_ccw = false,
    };
    g->event_count = 0;
    game_step(g, &cw_in, NULL);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, g->internal.boss_vortex_t);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 55.0f, game_boss(g, tengu)->stagger);
    TEST_ASSERT_TRUE(g->hitstop_t >= 0.045f - INK_FIXED_DT - 1e-4f);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, ink_before - cyc_cost + 24.0f, g->player.ink);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, g->internal.ink_regen_pause_t);
    bool saw_counter = false;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_BOSS_BREAK &&
            g->events[i].value == (int32_t)BOSS_BREAK_EV_COUNTER) {
            saw_counter = true;
        }
    }
    TEST_ASSERT_TRUE(saw_counter);
    game_destroy(g);

    /* 2. Countering awakened Ippitsu-Ryu Dragon Coil with CW Cyclone. */
    g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_RYU);
    const EntityId ryu = g->run.boss_id;
    game_boss_mut(g, ryu)->phase_idx = 1;
    game_boss_mut(g, ryu)->stagger = 0.0f;
    game_health_mut(g, ryu)->invuln_t = 0.0f;
    g->internal.ryu_coil_t = 1.8f;
    g->internal.ryu_coil_active = true;
    g->player.ink = 50.0f;
    g->player.cyclone_cd = 0.0f;
    const BrushInput ryu_cw = {
        .mx = g->shrines[0].x - 100.0f,
        .my = g->shrines[0].y,
        .pmx = g->shrines[0].x - 100.0f,
        .pmy = g->shrines[0].y,
        .cyclone = true,
        .cyclone_ccw = false,
    };
    g->event_count = 0;
    game_step(g, &ryu_cw, NULL);
    TEST_ASSERT_FALSE(g->internal.ryu_coil_active);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, g->internal.ryu_coil_t);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 45.0f, game_boss(g, ryu)->stagger);
    game_destroy(g);
}

static void test_break_jackpot_grants_hitstop_and_3s_surge_and_elemental_deflect_stagger(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    const EntityId tengu = g->run.boss_id;
    game_health_mut(g, tengu)->invuln_t = 0.0f;
    game_health_mut(g, tengu)->hp = 400;
    game_health_mut(g, tengu)->max_hp = 400;
    game_boss_mut(g, tengu)->stagger = 0.0f;
    g->player.surge_t = 0.0f;

    /* Physical deflect +20, fire deflect +26, fire+storm deflect +34 -> 80 total. */
    (void)combat_apply_damage(g, tengu, 10, DMG_PHYSICAL | DMG_DEFLECTED, 0.0f, 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 20.0f, game_boss(g, tengu)->stagger);
    (void)combat_apply_damage(g, tengu, 10, DMG_FIRE | DMG_DEFLECTED, 0.0f, 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 46.0f, game_boss(g, tengu)->stagger);
    (void)combat_apply_damage(g, tengu, 10, DMG_FIRE | DMG_STORM | DMG_DEFLECTED, 0.0f, 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 80.0f, game_boss(g, tengu)->stagger);

    /* Next physical deflect (+20 -> 100) triggers Break Jackpot: 0.05s hitstop + >= 3.0s surge. */
    g->event_count = 0;
    g->hitstop_t = 0.0f;
    (void)combat_apply_damage(g, tengu, 10, DMG_PHYSICAL | DMG_DEFLECTED, 0.0f, 0.0f);
    TEST_ASSERT_TRUE(game_boss(g, tengu)->break_t > 2.5f);
    TEST_ASSERT_TRUE(g->hitstop_t >= 0.05f - 1e-4f);
    TEST_ASSERT_TRUE(g->player.surge_t >= 3.0f - 1e-4f);
    bool saw_surge = false;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_SURGE_START) {
            saw_surge = true;
        }
    }
    TEST_ASSERT_TRUE(saw_surge);

    game_destroy(g);
}

static void clear_non_boss_enemies_and_projs(GameState *g, EntityId keep_boss)
{
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || id.index == keep_boss.index) {
            continue;
        }
        if (ecs_has_mask(&g->ecs, id, COMP_ENEMY) || ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);
}

static void test_tengu_feather_core_spawn_player_activation_and_timeout(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    const EntityId tengu = g->run.boss_id;
    clear_non_boss_enemies_and_projs(g, tengu);
    game_health_mut(g, tengu)->invuln_t = 0.0f;
    game_boss_mut(g, tengu)->stagger = 0.0f;

    /* Spawning respects max 2 cap and pushes cores >= 155px from shrine. */
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    stage_gimmicks_spawn_tengu_feather(g, tengu, sx + 10.0f, sy - 10.0f);
    stage_gimmicks_spawn_tengu_feather(g, tengu, 320.0f, 200.0f);
    stage_gimmicks_spawn_tengu_feather(g, tengu, 920.0f, 200.0f); /* capped at 2 */
    int32_t feather_n = 0;
    EntityId f0 = {ECS_INVALID_INDEX, 0};
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_GIMMICK) &&
            game_gimmick(g, id)->kind == (int32_t)GIMMICK_TENGU_FEATHER) {
            const TransformComp *tr = game_transform(g, id);
            TEST_ASSERT_TRUE(hypotf(tr->x - sx, tr->y - sy) >= 154.0f);
            if (feather_n == 0) {
                f0 = id;
            }
            ++feather_n;
        }
    }
    TEST_ASSERT_EQUAL_INT32(2, feather_n);

    /* Activating a feather core launches a burning deflected fireball at 420px/s, adds +20
     * stagger to Tengu immediately, and emits EV_DEFLECT with EVF_DEFLECT_FEATHER. */
    g->event_count = 0;
    TEST_ASSERT_TRUE(stage_gimmicks_activate_tengu_feather(g, f0));
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 20.0f, game_boss(g, tengu)->stagger);
    bool found_feather_ev = false;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_DEFLECT && (g->events[i].flags & EVF_DEFLECT_FEATHER) != 0u) {
            found_feather_ev = true;
        }
    }
    TEST_ASSERT_TRUE(found_feather_ev);
    bool found_deflected_fb = false;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ)) {
            const ProjComp *pr = game_proj(g, pid);
            const VelocityComp *vel = game_velocity(g, pid);
            if (pr->kind == PROJ_FIREBALL && pr->deflected && pr->burning) {
                TEST_ASSERT_FLOAT_WITHIN(5.0f, 420.0f, hypotf(vel->vx, vel->vy));
                found_deflected_fb = true;
            }
        }
    }
    TEST_ASSERT_TRUE(found_deflected_fb);

    /* Clearing feathers removes remaining core cleanly. */
    stage_gimmicks_clear_tengu_feathers(g);
    ecs_flush_destroy(&g->ecs);

    /* Timeout turns untouched feather core into a hostile 190px/s fireball toward shrine. */
    fluid_reset(&g->fluid);
    stage_gimmicks_spawn_tengu_feather(g, tengu, 300.0f, 180.0f);
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_GIMMICK) &&
            game_gimmick(g, id)->kind == (int32_t)GIMMICK_TENGU_FEATHER) {
            game_gimmick_mut(g, id)->timer = 0.01f;
        }
    }
    stage_gimmicks_step(g);
    ecs_flush_destroy(&g->ecs);
    bool found_hostile_fb = false;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ)) {
            const ProjComp *pr = game_proj(g, pid);
            const VelocityComp *vel = game_velocity(g, pid);
            if (pr->kind == PROJ_FIREBALL && !pr->deflected) {
                TEST_ASSERT_FLOAT_WITHIN(5.0f, 190.0f, hypotf(vel->vx, vel->vy));
                found_hostile_fb = true;
            }
        }
    }
    TEST_ASSERT_TRUE(found_hostile_fb);

    game_destroy(g);
}

static void test_nue_stagger_break_night_cry_diagonal_orbs_and_thunder_pin_stagger(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 1, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_NUE);
    const EntityId nue = g->run.boss_id;
    clear_non_boss_enemies_and_projs(g, nue);

    HealthComp *nhp = game_health_mut(g, nue);
    EnemyComp *nen = game_enemy_mut(g, nue);
    BossComp *nb = game_boss_mut(g, nue);
    StatusComp *nst = game_status_mut(g, nue);
    nhp->invuln_t = 0.0f;
    nb->stagger = 0.0f;
    nen->ai_state = 1; /* grounded */
    nen->fire_cd = 1.5f;
    nst->ink_mark_t = 3.0f;

    /* 1. Thunder-Pin (ink-marked + storm reaction) extends window AND adds +18 stagger. */
    (void)combat_apply_damage(g, nue, 10, DMG_STORM | DMG_REACTION, 0.0f, 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 18.0f, nb->stagger);

    /* 2. Cataclysm (+45) + elemental deflect (+28) + physical deflect (+20) -> 111 >= 100 ->
     *    triggers BOSS_BREAK_STANCE (2.5s, 2 orbs). Clear ink mark so Cataclysm doesn't also
     *    trigger a second Thunder-Pin here. */
    nst->ink_mark_t = 0.0f;
    (void)combat_apply_damage(g, nue, 20, DMG_FIRE | DMG_STORM | DMG_CATACLYSM | DMG_REACTION, 0.0f,
                              0.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 63.0f, nb->stagger);
    (void)combat_apply_damage(g, nue, 10, DMG_FIRE | DMG_DEFLECTED, 0.0f, 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 91.0f, nb->stagger);
    (void)combat_apply_damage(g, nue, 10, DMG_PHYSICAL | DMG_DEFLECTED, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32((int32_t)BOSS_BREAK_STANCE, nb->break_kind);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 2.5f, nb->break_t);

    /* 3. Phase 2 Night Cry emits 4 diagonal X-pattern PROJ_BOUNCE_ORB projectiles. */
    boss_break_end(g, nue, false);
    g->hitstop_t = 0.0f;
    nb->break_guard_t = 0.0f;
    nb->phase_idx = 1;
    nb->pattern = 3; /* Night Cry */
    nen->ai_state = 1;
    nen->windup = 0.01f;
    nen->fire_cd = 0.8f;
    clear_non_boss_enemies_and_projs(g, nue);
    game_step(g, NULL, NULL);
    int32_t bounce_orbs = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ) &&
            game_proj(g, pid)->kind == PROJ_BOUNCE_ORB) {
            ++bounce_orbs;
        }
    }
    TEST_ASSERT_EQUAL_INT32(4, bounce_orbs);

    game_destroy(g);
}

static void test_ryu_orb_resonance_dragon_vein_sky_strikes_and_lightning_rod_counter(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    assert_boss_alive_kind(g, ENEMY_BOSS_RYU);
    const EntityId ryu = g->run.boss_id;

    /* 1. Breaking P1 Fire Orb (slot 0) ignites the nearest unlit Spirit Pillar with Fire. */
    const EntityId orb0 = g->ryu_body.orb_ids[0];
    TEST_ASSERT_TRUE(orb0.index != ECS_INVALID_INDEX);
    game_health_mut(g, orb0)->invuln_t = 0.0f;
    test_break_part(g, orb0);
    ecs_flush_destroy(&g->ecs);
    int32_t lit_fire_pillars = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId gid = ecs_entity_at(&g->ecs, i);
        if (gid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, gid, COMP_GIMMICK)) {
            const GimmickComp *gim = game_gimmick(g, gid);
            if (gim->kind == (int32_t)GIMMICK_SPIRIT_PILLAR &&
                gim->elem_kind == (int32_t)GIMMICK_ELEM_FIRE && gim->timer > 0.0f) {
                ++lit_fire_pillars;
            }
        }
    }
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(1, lit_fire_pillars);

    /* 2. Awakened Ryu (Phase 2) Pattern 2 ("龍脈天雷・尾薙ぎ") emits BOSS_CUE_RYU_VEIN,
     *    spawns 3 lightning strikes + 2 flank storm orbs. */
    boss_break_end(g, ryu, false);
    BossComp *rb = game_boss_mut(g, ryu);
    EnemyComp *ren = game_enemy_mut(g, ryu);
    HealthComp *rhp = game_health_mut(g, ryu);
    rb->phase_idx = 1;
    rb->pattern = 2;
    rb->stagger = 0.0f;
    rb->break_guard_t = 0.0f;
    rhp->invuln_t = 0.0f;
    ren->fire_cd = 0.50f; /* inside 0.65s telegraph window */
    g->event_count = 0;
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT((int)BOSS_CUE_RYU_VEIN, (int)g->internal.boss_telegraph_cue);

    clear_non_boss_enemies_and_projs(g, ryu);
    ren->fire_cd = 0.01f;
    game_step(g, NULL, NULL);
    int32_t strikes = 0;
    int32_t storm_orbs = 0;
    EntityId first_strike = {ECS_INVALID_INDEX, 0};
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        if (ecs_has_mask(&g->ecs, id, COMP_GIMMICK) &&
            game_gimmick(g, id)->kind == (int32_t)GIMMICK_LIGHTNING_STRIKE) {
            if (strikes == 0) {
                first_strike = id;
            }
            ++strikes;
        } else if (ecs_has_mask(&g->ecs, id, COMP_PROJ) &&
                   game_proj(g, id)->kind == PROJ_STORM_ORB) {
            ++storm_orbs;
        }
    }
    TEST_ASSERT_EQUAL_INT32(3, strikes);
    TEST_ASSERT_EQUAL_INT32(2, storm_orbs);

    /* 3. Ink Lightning Rod counter prioritizes awakened Ryu, dealing storm dmg + +20 stagger. */
    TEST_ASSERT_TRUE(first_strike.index != ECS_INVALID_INDEX);
    const TransformComp *str = game_transform(g, first_strike);
    static const float k_ink_rod[FLUID_MAX_CHANNELS] = {0.9f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, str->x, str->y, 4.0f, 0.0f, 0.0f, k_ink_rod);
    game_gimmick_mut(g, first_strike)->timer = 0.01f;
    const int32_t hp_before = rhp->hp;
    const float stg_before = rb->stagger;
    g->event_count = 0;
    stage_gimmicks_step(g);
    TEST_ASSERT_LESS_THAN_INT32(hp_before, rhp->hp);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, stg_before + 20.0f, rb->stagger);
    bool found_rod_ev = false;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_STORM_ZAP &&
            (g->events[i].flags & EVF_STORM_LIGHTNING_ROD) != 0u) {
            found_rod_ev = true;
        }
    }
    TEST_ASSERT_TRUE(found_rod_ev);

    game_destroy(g);
}

static void test_endless_attack_move_scaling_elite_dual_fan_and_intruder_dual_bosses(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* 1. Main campaign (loop_n == 0) scaling functions remain strictly 1.0f. */
    start_act_wave(g, 0, 0);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, enemy_endless_boss_cd_mul(g));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, enemy_endless_attack_cd_mul(g));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, enemy_endless_move_speed_mul(g));

    /* 2. Endless loop_n == 2 scales attack CD, move speed, and enables Elite dual-fan shots. */
    start_act_wave(g, 6, 1); /* Act 7 Wave 2 (loop_n == 2, w == 1) */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.85f * 0.85f, enemy_endless_boss_cd_mul(g));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.80f * 0.80f * 0.97f, enemy_endless_attack_cd_mul(g));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.24f, enemy_endless_move_speed_mul(g));

    clear_enemies_and_projs(g);
    const EntityId archer = game_debug_spawn_enemy(g, ENEMY_ARCHER, 220.0f, 360.0f);
    enemy_apply_elite(g, archer, ELITE_RIGID);
    EnemyComp *aen = game_enemy_mut(g, archer);
    aen->ai_state = 1;
    aen->windup = 0.01f;
    aen->fire_cd = 0.0f;
    game_step(g, NULL, NULL);
    int32_t arrows = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ) &&
            game_proj(g, pid)->kind == PROJ_ARROW) {
            ++arrows;
        }
    }
    TEST_ASSERT_EQUAL_INT32(2, arrows);

    /* 3. Normal-wave Intruder Boss spawns at 40% quota in Endless (Act 4 Wave 2 -> off-species
     *    Nue with 50% HP, EVF_BOSS_INTRUDER, and rewards +4 wave_kills & +15 bonus crystals). */
    start_act_wave(g, 3, 1); /* Act 4 (stage_act=0, Tengu act) Wave 2 */
    clear_enemies_and_projs(g);
    g->run.wave_kills = (g->run.wave_quota * 2 + 4) / 5;
    g->event_count = 0;
    waves_step_spawns(g);
    const EntityId intr = g->internal.intruder_boss_id;
    TEST_ASSERT_TRUE(intr.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, intr));
    TEST_ASSERT_EQUAL_INT((int)ENEMY_BOSS_NUE, (int)game_enemy(g, intr)->def_id);
    TEST_ASSERT_TRUE((game_enemy(g, intr)->elite_flags & ENEMY_FLAG_INTRUDER_BOSS) != 0u);
    TEST_ASSERT_EQUAL_UINT32(ECS_INVALID_INDEX, g->run.boss_id.index);
    bool saw_intr_enter = false;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_BOSS_ENTER && (g->events[i].flags & EVF_BOSS_INTRUDER) != 0u) {
            saw_intr_enter = true;
        }
    }
    TEST_ASSERT_TRUE(saw_intr_enter);
    const int32_t kills_before = g->run.wave_kills;
    const int32_t bonus_before = g->run.bonus_crystals;
    game_health_mut(g, intr)->invuln_t = 0.0f;
    test_break_part(g, intr);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT32(kills_before + 4, g->run.wave_kills);
    TEST_ASSERT_EQUAL_INT32(bonus_before + 15, g->run.bonus_crystals);
    TEST_ASSERT_TRUE(g->player.surge_t > 0.0f);

    /* 4. Endless Boss Wave Phase 2 triggers Dual Boss ("双主降臨") without overwriting main boss.
     */
    start_act_wave(g, 3, GAME_BOSS_WAVE_INDEX); /* Act 4 Boss: Tengu */
    const EntityId main_tengu = g->run.boss_id;
    TEST_ASSERT_TRUE(main_tengu.index != ECS_INVALID_INDEX);
    game_health_mut(g, main_tengu)->invuln_t = 0.0f;
    test_cross_boss_phase(g, main_tengu);
    TEST_ASSERT_EQUAL_UINT32(main_tengu.index, g->run.boss_id.index);
    TEST_ASSERT_TRUE(g->internal.boss_wave_intruder_spawned);
    const EntityId dual = g->internal.intruder_boss_id;
    TEST_ASSERT_TRUE(dual.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, dual));
    TEST_ASSERT_EQUAL_INT((int)ENEMY_BOSS_NUE, (int)game_enemy(g, dual)->def_id);

    game_destroy(g);
}

static void test_nue_stance_break_during_dash_telegraph_and_dash_grounds_and_recovers(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 1, GAME_BOSS_WAVE_INDEX);
    const EntityId nue = g->run.boss_id;
    clear_non_boss_enemies_and_projs(g, nue);

    TransformComp *tr = game_transform_mut(g, nue);
    VelocityComp *vel = game_velocity_mut(g, nue);
    HealthComp *hp = game_health_mut(g, nue);
    EnemyComp *en = game_enemy_mut(g, nue);
    BossComp *boss = game_boss_mut(g, nue);
    hp->invuln_t = 0.0f;

    /* 1. Dashing (ai_state == 2) -> stagger cap immediately grounds Nue, stops dash & trail. */
    tr->x = 420.0f;
    tr->y = 240.0f;
    en->ai_state = 2;
    en->phase = 1;
    en->fire_cd = 0.30f;
    vel->vx = 600.0f;
    vel->vy = 0.0f;
    vel->mass_tier = MASS_BOSS;
    g->internal.nue_trail_x[0][0] = 220.0f;
    g->internal.nue_trail_y[0][0] = 240.0f;
    g->internal.nue_trail_x[0][1] = 350.0f;
    g->internal.nue_trail_y[0][1] = 240.0f;
    g->internal.nue_trail_t[0] = 2.0f;
    boss->stagger = 85.0f;
    boss->break_guard_t = 0.0f;

    boss_break_add_stagger(g, nue, 20.0f);
    TEST_ASSERT_EQUAL_INT32((int32_t)BOSS_BREAK_STANCE, boss->break_kind);
    TEST_ASSERT_TRUE(boss->break_t > 2.4f);
    TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
    TEST_ASSERT_EQUAL_INT((int)MASS_MEDIUM, (int)vel->mass_tier);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, vel->vx);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, vel->vy);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 420.0f, g->internal.nue_trail_x[0][1]);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 240.0f, g->internal.nue_trail_y[0][1]);
    TEST_ASSERT_TRUE(en->fire_cd >= 0.75f);
    TEST_ASSERT_EQUAL_INT((int)BOSS_CUE_NONE, boss->cue_latch);

    g->hitstop_t = 0.0f;
    const float locked_x = tr->x;
    const float locked_y = tr->y;
    for (int t = 0; t < 20; ++t) {
        game_step(g, NULL, NULL);
        TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
        TEST_ASSERT_FLOAT_WITHIN(1e-2f, locked_x, tr->x);
        TEST_ASSERT_FLOAT_WITHIN(1e-2f, locked_y, tr->y);
        TEST_ASSERT_FLOAT_WITHIN(1e-3f, locked_x, g->internal.nue_trail_x[0][1]);
        TEST_ASSERT_FLOAT_WITHIN(1e-3f, locked_y, g->internal.nue_trail_y[0][1]);
    }
    /* Finish break -> normal recovery with post-break cooldown floor before dashing again. */
    for (int t = 0; t < 160; ++t) {
        game_step(g, NULL, NULL);
        if (boss->break_t <= 0.0f) {
            break;
        }
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, boss->break_t);
    TEST_ASSERT_TRUE(boss->break_guard_t > 2.5f);
    TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
    TEST_ASSERT_TRUE(en->fire_cd >= 0.60f - 0.05f);

    /* 2. Dash telegraph (ai_state == 0) -> stagger cap grounds Nue and cancels pending cue. */
    boss->break_guard_t = 0.0f;
    boss->stagger = 85.0f;
    en->ai_state = 0;
    en->fire_cd = 0.25f;
    vel->mass_tier = MASS_BOSS;
    boss->cue_latch = (int32_t)BOSS_CUE_NUE_DASH;
    g->internal.boss_telegraph_cue = BOSS_CUE_NUE_DASH;
    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_TELEGRAPH,
                                 .value = (int32_t)BOSS_CUE_NUE_DASH,
                                 .flags = 0u,
                             });
    boss_break_add_stagger(g, nue, 20.0f);
    TEST_ASSERT_EQUAL_INT32((int32_t)BOSS_BREAK_STANCE, boss->break_kind);
    TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
    TEST_ASSERT_EQUAL_INT((int)MASS_MEDIUM, (int)vel->mass_tier);
    TEST_ASSERT_EQUAL_INT((int)BOSS_CUE_NONE, (int)g->internal.boss_telegraph_cue);
    TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_BOSS_TELEGRAPH));

    g->hitstop_t = 0.0f;
    const float pre_x = tr->x;
    const float pre_y = tr->y;
    for (int t = 0; t < 20; ++t) {
        game_step(g, NULL, NULL);
        TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
        TEST_ASSERT_FLOAT_WITHIN(1e-2f, pre_x, tr->x);
        TEST_ASSERT_FLOAT_WITHIN(1e-2f, pre_y, tr->y);
    }

    game_destroy(g);
}

static int32_t count_lightning_strikes(const GameState *g)
{
    int32_t n = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_GIMMICK) &&
            game_gimmick(g, id)->kind == (int32_t)GIMMICK_LIGHTNING_STRIKE) {
            ++n;
        }
    }
    return n;
}

static void test_ryu_pending_lightning_cleared_on_stance_break_and_ascension(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    const EntityId ryu = g->run.boss_id;
    clear_non_boss_enemies_and_projs(g, ryu);

    BossComp *rb = game_boss_mut(g, ryu);
    EnemyComp *ren = game_enemy_mut(g, ryu);
    HealthComp *rhp = game_health_mut(g, ryu);
    rb->phase_idx = 1;
    rhp->invuln_t = 0.0f;

    /* Case A: Pending P2 Dragon-Vein lightning strikes are cleared upon BOSS_BREAK_STANCE. */
    rb->pattern = 2;
    rb->stagger = 85.0f;
    rb->break_guard_t = 0.0f;
    ren->fire_cd = 0.01f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT32(3, count_lightning_strikes(g));

    const int32_t shrine_hp_a = g->shrines[0].hp;
    boss_break_add_stagger(g, ryu, 20.0f);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT32((int32_t)BOSS_BREAK_STANCE, rb->break_kind);
    TEST_ASSERT_EQUAL_INT32(0, count_lightning_strikes(g));
    g->hitstop_t = 0.0f;
    for (int t = 0; t < 60; ++t) {
        stage_gimmicks_step(g);
    }
    TEST_ASSERT_EQUAL_INT32(shrine_hp_a, g->shrines[0].hp);

    /* Case B: Pending P2 Dragon-Vein lightning strikes are cleared upon P2->P3 Ascension. */
    boss_break_end(g, ryu, false);
    rb->break_guard_t = 0.0f;
    rb->pattern = 2;
    ren->fire_cd = 0.01f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT32(3, count_lightning_strikes(g));

    const int32_t shrine_hp_b = g->shrines[0].hp;
    test_cross_boss_phase(g, ryu);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT32(2, rb->phase_idx);
    TEST_ASSERT_EQUAL_INT32(0, count_lightning_strikes(g));
    for (int t = 0; t < 60; ++t) {
        stage_gimmicks_step(g);
    }
    TEST_ASSERT_EQUAL_INT32(shrine_hp_b, g->shrines[0].hp);

    game_destroy(g);
}

static void test_cyclone_hitting_feather_and_vortex_prioritizes_vortex_clash(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    const EntityId tengu = g->run.boss_id;
    clear_non_boss_enemies_and_projs(g, tengu);

    HealthComp *hp = game_health_mut(g, tengu);
    BossComp *boss = game_boss_mut(g, tengu);
    hp->invuln_t = 0.0f;
    boss->phase_idx = 1;
    boss->stagger = 85.0f; /* <= 20 remaining: feather alone would break before clash */
    boss->break_guard_t = 0.0f;

    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    g->internal.boss_vortex_t = 1.0f;
    g->internal.boss_vortex_x = sx;
    g->internal.boss_vortex_y = sy;
    /* Place a feather core at 160px above shrine, and cast CW cyclone halfway between them
     * (80px above shrine: <= 140px from vortex AND <= 84px + 22px from feather). */
    stage_gimmicks_spawn_tengu_feather(g, tengu, sx, sy - 160.0f);
    fluid_reset(&g->fluid);

    g->player.ink = 80.0f;
    g->player.cyclone_cd = 0.0f;
    const BrushInput in = {
        .mx = sx,
        .my = sy - 80.0f,
        .pmx = sx,
        .pmy = sy - 80.0f,
        .cyclone = true,
        .cyclone_ccw = false,
    };
    g->event_count = 0;
    game_step(g, &in, NULL);

    bool saw_counter = false;
    bool saw_break_start = false;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_BOSS_BREAK &&
            g->events[i].value == (int32_t)BOSS_BREAK_EV_COUNTER) {
            saw_counter = true;
        }
        if (g->events[i].type == EV_BOSS_BREAK &&
            g->events[i].value == (int32_t)BOSS_BREAK_EV_START) {
            saw_break_start = true;
        }
    }
    TEST_ASSERT_TRUE(saw_counter);
    TEST_ASSERT_TRUE(saw_break_start);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, g->internal.boss_vortex_t);
    TEST_ASSERT_EQUAL_INT32((int32_t)BOSS_BREAK_STANCE, boss->break_kind);
    /* Cost 38, refund +24 -> net 66; the cast tick itself never regenerates. */
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 66.0f, g->player.ink);

    game_destroy(g);
}

static void test_nue_night_cry_orbs_ignore_static_ink_but_deflect_on_player_action(void)
{
    /* Case A: Static leftover ink at (1060, 170) never self-deflects Night Cry's 4 bounce orbs. */
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 1, GAME_BOSS_WAVE_INDEX);
    const EntityId nue = g->run.boss_id;
    clear_non_boss_enemies_and_projs(g, nue);

    TransformComp *ntr = game_transform_mut(g, nue);
    EnemyComp *nen = game_enemy_mut(g, nue);
    BossComp *nb = game_boss_mut(g, nue);
    game_health_mut(g, nue)->invuln_t = 0.0f;
    ntr->x = 1060.0f;
    ntr->y = 170.0f;
    nb->phase_idx = 1;
    nb->pattern = 3; /* Night Cry */
    nen->ai_state = 1;
    nen->windup = 0.01f;
    nen->fire_cd = 1.5f;

    fluid_reset(&g->fluid);
    float *ink_ch = fluid_channel_mut(&g->fluid, 0);
    for (int gy = 10; gy < 35; ++gy) {
        for (int gx = 120; gx < 145; ++gx) {
            if (g->fluid.solid[gy * FLUID_W + gx] == 0u) {
                ink_ch[gy * FLUID_W + gx] = 0.50f;
            }
        }
    }
    fluid_end_mut_borrow(&g->fluid);

    game_step(g, NULL, NULL);
    EntityId orbs[4];
    int32_t orb_n = 0;
    for (uint32_t i = 0; i < g->ecs.high_water && orb_n < 4; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ) &&
            game_proj(g, pid)->kind == PROJ_BOUNCE_ORB) {
            orbs[orb_n++] = pid;
            TEST_ASSERT_FALSE(game_proj(g, pid)->deflected);
        }
    }
    TEST_ASSERT_EQUAL_INT32(4, orb_n);

    for (int t = 0; t < 40; ++t) {
        game_step(g, NULL, NULL);
        for (int32_t k = 0; k < orb_n; ++k) {
            if (ecs_is_alive(&g->ecs, orbs[k])) {
                TEST_ASSERT_FALSE(game_proj(g, orbs[k])->deflected);
            }
        }
    }

    /* Case B: Active Cyclone immediately deflects Night Cry orb even during grace window. */
    clear_non_boss_enemies_and_projs(g, nue);
    ntr->x = 640.0f;
    ntr->y = 150.0f;
    nb->phase_idx = 1;
    nb->pattern = 3;
    nen->ai_state = 1;
    nen->windup = 0.01f;
    nen->fire_cd = 1.5f;
    fluid_reset(&g->fluid);
    game_step(g, NULL, NULL);
    /* Advance 14 ticks (~0.23s < 0.32s grace) so orbs clear Nue's 40px collision body while
     * remaining inside the grace window before testing active Cyclone and Gale deflection. */
    for (int t = 0; t < 14; ++t) {
        game_step(g, NULL, NULL);
    }

    EntityId target_orb = {ECS_INVALID_INDEX, 0};
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ) &&
            game_proj(g, pid)->kind == PROJ_BOUNCE_ORB) {
            target_orb = pid;
            break;
        }
    }
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, target_orb.index);
    TEST_ASSERT_TRUE(game_proj(g, target_orb)->auto_deflect_grace_t > 0.0f);
    const TransformComp *otr = game_transform(g, target_orb);
    g->player.ink = 100.0f;
    g->player.cyclone_cd = 0.0f;
    const BrushInput cyc_in = {
        .mx = otr->x + 12.0f,
        .my = otr->y + 12.0f,
        .pmx = otr->x + 12.0f,
        .pmy = otr->y + 12.0f,
        .cyclone = true,
    };
    game_step(g, &cyc_in, NULL);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, target_orb));
    TEST_ASSERT_TRUE(game_proj(g, target_orb)->deflected);

    /* Case C: Active Gale immediately deflects another Night Cry orb during grace window. */
    EntityId gale_orb = {ECS_INVALID_INDEX, 0};
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ) &&
            game_proj(g, pid)->kind == PROJ_BOUNCE_ORB && !game_proj(g, pid)->deflected) {
            gale_orb = pid;
            break;
        }
    }
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, gale_orb.index);
    const TransformComp *gtr = game_transform(g, gale_orb);
    g->player.ink = 100.0f;
    g->player.gale_charges = 1;
    g->player.gale_cd = 0.0f;
    g->player.aim_x = 1.0f;
    g->player.aim_y = 0.0f;
    const BrushInput gale_in = {
        .mx = gtr->x - 40.0f,
        .my = gtr->y,
        .pmx = gtr->x - 50.0f,
        .pmy = gtr->y,
        .gale = true,
    };
    game_step(g, &gale_in, NULL);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, gale_orb));
    TEST_ASSERT_TRUE(game_proj(g, gale_orb)->deflected);

    game_destroy(g);
}

static void test_tengu_feather_ignores_nearby_escort_and_avoids_act2_solids(void)
{
    /* 1. Escort 28px from feather (closer even under old 0.01x boss weight vs Tengu 350px away)
     *    never steals target, +20 stagger, or homing from owner Tengu. */
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    const EntityId tengu = g->run.boss_id;
    clear_non_boss_enemies_and_projs(g, tengu);

    TransformComp *ttr = game_transform_mut(g, tengu);
    ttr->x = 250.0f;
    ttr->y = 160.0f;
    game_health_mut(g, tengu)->invuln_t = 0.0f;
    game_boss_mut(g, tengu)->stagger = 0.0f;
    game_enemy_mut(g, tengu)->fire_cd = 5.0f;

    const float fx = 600.0f;
    const float fy = 160.0f;
    const EntityId escort = game_debug_spawn_enemy(g, ENEMY_ARCHER, fx + 28.0f, fy);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, escort.index);
    game_health_mut(g, escort)->invuln_t = 0.0f;
    game_enemy_mut(g, escort)->fire_cd = 5.0f;
    fluid_reset(&g->fluid);

    stage_gimmicks_spawn_tengu_feather(g, tengu, fx, fy);
    EntityId feather = {ECS_INVALID_INDEX, 0};
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_GIMMICK) &&
            game_gimmick(g, id)->kind == (int32_t)GIMMICK_TENGU_FEATHER) {
            feather = id;
            break;
        }
    }
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, feather.index);
    TEST_ASSERT_EQUAL_UINT32(tengu.index, game_gimmick(g, feather)->owner_id.index);

    const int32_t tengu_hp_before = game_health(g, tengu)->hp;
    TEST_ASSERT_TRUE(stage_gimmicks_activate_tengu_feather(g, feather));
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 20.0f, game_boss(g, tengu)->stagger);

    EntityId fb = {ECS_INVALID_INDEX, 0};
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ) &&
            game_proj(g, pid)->kind == PROJ_FIREBALL) {
            fb = pid;
            break;
        }
    }
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, fb.index);
    TEST_ASSERT_EQUAL_UINT32(tengu.index, game_proj(g, fb)->preferred_target.index);
    TEST_ASSERT_TRUE(game_velocity(g, fb)->vx <
                     0.0f); /* aimed left at Tengu, not right at escort */

    /* Stepping projectiles homes directly into Tengu without deviating toward the nearby escort. */
    for (int t = 0; t < 60; ++t) {
        projectiles_step(g);
        ecs_flush_destroy(&g->ecs);
        if (game_health(g, tengu)->hp < tengu_hp_before) {
            break;
        }
    }
    TEST_ASSERT_LESS_THAN_INT32(tengu_hp_before, game_health(g, tengu)->hp);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, escort));
    TEST_ASSERT_EQUAL_INT32(20, game_health(g, escort)->hp);

    /* 2. Act 2 terrain (solid rock pillar at 340, 190): feather relocates deterministically. */
    start_act_wave(g, 1, 0);
    clear_enemies_and_projs(g);
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 340.0f, 190.0f));
    stage_gimmicks_spawn_tengu_feather(g, (EntityId){ECS_INVALID_INDEX, 0}, 340.0f, 190.0f);
    bool spawned_clear = false;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_GIMMICK) &&
            game_gimmick(g, id)->kind == (int32_t)GIMMICK_TENGU_FEATHER) {
            const TransformComp *ftr = game_transform(g, id);
            TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, ftr->x, ftr->y));
            TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, ftr->x + 12.0f, ftr->y));
            TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, ftr->x - 12.0f, ftr->y));
            TEST_ASSERT_TRUE(hypotf(ftr->x - g->shrines[0].x, ftr->y - g->shrines[0].y) >= 154.0f);
            spawned_clear = true;
        }
    }
    TEST_ASSERT_TRUE(spawned_clear);

    game_destroy(g);
}

static void test_bosses_hold_their_fire_when_too_close_to_the_shrine(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    clear_non_boss_enemies_and_projs(g, g->run.boss_id);
    g->internal.spawn_cd = 999.0f;
    TransformComp *ttr = game_transform_mut(g, g->run.boss_id);
    BossComp *tb = game_boss_mut(g, g->run.boss_id);
    game_enemy_mut(g, g->run.boss_id)->fire_cd = 5.0f;
    tb->volley_t = 0.01f;
    tb->volley_pattern = 1;
    for (int t = 0; t < 20; ++t) {
        ttr->x = g->shrines[0].x;
        ttr->y = g->shrines[0].y - 140.0f;
        game_step(g, NULL, NULL);
        TEST_ASSERT_EQUAL_INT32(0, count_projectiles(g));
    }
    ttr->x = g->shrines[0].x + 300.0f;
    game_step(g, NULL, NULL);
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT32(4, count_projectiles(g));

    /* A Nue blown next to the shrine loses the volley instead. */
    start_act_wave(g, 1, GAME_BOSS_WAVE_INDEX);
    clear_non_boss_enemies_and_projs(g, g->run.boss_id);
    g->internal.spawn_cd = 999.0f;
    TransformComp *ntr = game_transform_mut(g, g->run.boss_id);
    EnemyComp *nen = game_enemy_mut(g, g->run.boss_id);
    ntr->x = g->shrines[0].x + 120.0f;
    ntr->y = g->shrines[0].y;
    nen->ai_state = 1;
    nen->windup = 0.01f;
    nen->fire_cd = 1.5f;
    game_boss_mut(g, g->run.boss_id)->pattern_timer = 9.0f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT32(0, count_projectiles(g));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, nen->windup);
    game_destroy(g);
}

static void test_dual_boss_event_isolation_and_ryu_vein_tail_invuln_filter(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* 1. Main boss and intruder boss EV_BOSS_TELEGRAPH coexist and drop independently. */
    g->event_count = 0;
    TEST_ASSERT_TRUE(game_push_event(g, (GameEvent){
                                            .type = EV_BOSS_TELEGRAPH,
                                            .value = (int32_t)BOSS_CUE_RYU_VEIN,
                                            .flags = 0u,
                                        }));
    TEST_ASSERT_TRUE(game_push_event(g, (GameEvent){
                                            .type = EV_BOSS_TELEGRAPH,
                                            .value = (int32_t)BOSS_CUE_TENGU_FIRE,
                                            .flags = EVF_BOSS_INTRUDER,
                                        }));
    TEST_ASSERT_FALSE(game_push_event(g, (GameEvent){
                                             .type = EV_BOSS_TELEGRAPH,
                                             .value = (int32_t)BOSS_CUE_NUE_CRY,
                                             .flags = EVF_BOSS_INTRUDER,
                                         }));
    TEST_ASSERT_EQUAL_INT32(2, count_events_of_type(g, EV_BOSS_TELEGRAPH));

    game_drop_pending_boss_telegraph_ex(g, true);
    TEST_ASSERT_EQUAL_INT32(1, count_events_of_type(g, EV_BOSS_TELEGRAPH));
    TEST_ASSERT_EQUAL_INT32((int32_t)BOSS_CUE_RYU_VEIN, g->events[0].value);
    TEST_ASSERT_EQUAL_UINT32(0u, g->events[0].flags & EVF_BOSS_INTRUDER);

    /* 2. Ryu Dragon-Vein tail sweep injects ink/fire/storm near tail arc, and lightning rod
     *    counter skips invulnerable Awakened Ryu to hit a vulnerable escort instead. */
    start_act_wave(g, 2, GAME_BOSS_WAVE_INDEX);
    const EntityId ryu = g->run.boss_id;
    clear_non_boss_enemies_and_projs(g, ryu);
    BossComp *rb = game_boss_mut(g, ryu);
    EnemyComp *ren = game_enemy_mut(g, ryu);
    HealthComp *rhp = game_health_mut(g, ryu);
    rb->phase_idx = 1;
    rb->pattern = 2;
    rhp->invuln_t = 0.0f;
    ren->fire_cd = 0.01f;
    fluid_reset(&g->fluid);
    game_step(g, NULL, NULL);

    /* Fire channel > 0 confirms tail sweep injected fire alongside ink/storm. */
    const float *fire_ch = fluid_channel_const(&g->fluid, 1);
    float peak_fire = 0.0f;
    for (int i = 0; i < FLUID_N; ++i) {
        if (fire_ch[i] > peak_fire) {
            peak_fire = fire_ch[i];
        }
    }
    TEST_ASSERT_TRUE(peak_fire > 0.05f);

    /* Make Ryu invulnerable and spawn a vulnerable escort; lightning rod must zap the escort. */
    rhp->invuln_t = 1.5f;
    const EntityId escort = game_debug_spawn_enemy(g, ENEMY_STONE_ONI, 640.0f, 240.0f);
    game_health_mut(g, escort)->invuln_t = 0.0f;
    const int32_t ryu_hp_before = rhp->hp;
    const int32_t escort_hp_before = game_health(g, escort)->hp;

    EntityId strike = {ECS_INVALID_INDEX, 0};
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_GIMMICK) &&
            game_gimmick(g, id)->kind == (int32_t)GIMMICK_LIGHTNING_STRIKE) {
            strike = id;
            break;
        }
    }
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, strike.index);
    const TransformComp *str = game_transform(g, strike);
    static const float k_rod_ink[FLUID_MAX_CHANNELS] = {0.9f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, str->x, str->y, 4.0f, 0.0f, 0.0f, k_rod_ink);
    game_gimmick_mut(g, strike)->timer = 0.01f;
    stage_gimmicks_step(g);

    TEST_ASSERT_EQUAL_INT32(ryu_hp_before, rhp->hp);
    TEST_ASSERT_LESS_THAN_INT32(escort_hp_before, game_health(g, escort)->hp);

    game_destroy(g);
}

static void test_ofuda_fox_endless_move_speed_and_feather_counter_event_ecs_full(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* 1. Ofuda Fox scales tangential seek speed on Endless loops (n >= 1). */
    start_act_wave(g, 2, 1); /* Act 3 (n = 0) */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const EntityId fox_main = game_debug_spawn_enemy(g, ENEMY_OFUDA_FOX, 940.0f, 360.0f);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, fox_main.index);
    game_enemy_mut(g, fox_main)->fire_cd = 99.0f;
    game_enemy_mut(g, fox_main)->absorbed_ink = 99.0f;
    for (int t = 0; t < 45; ++t) {
        enemies_ai_step(g);
    }
    const float sp_main = hypotf(game_velocity(g, fox_main)->vx, game_velocity(g, fox_main)->vy);

    start_act_wave(g, 8, 1); /* Act 9 (n = 2, move mul = 1.24) */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const EntityId fox_endless = game_debug_spawn_enemy(g, ENEMY_OFUDA_FOX, 940.0f, 360.0f);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, fox_endless.index);
    game_enemy_mut(g, fox_endless)->fire_cd = 99.0f;
    game_enemy_mut(g, fox_endless)->absorbed_ink = 99.0f;
    for (int t = 0; t < 45; ++t) {
        enemies_ai_step(g);
    }
    const float sp_endless =
        hypotf(game_velocity(g, fox_endless)->vx, game_velocity(g, fox_endless)->vy);
    TEST_ASSERT_TRUE(sp_endless > sp_main * 1.18f);

    /* 2. Feather counter activation preserves feather on ECS full, and emits EV_DEFLECT without
     * EV_ENEMY_FIRE when projectile spawn succeeds. */
    start_act_wave(g, 0, GAME_BOSS_WAVE_INDEX);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const EntityId tengu = game_debug_spawn_enemy(g, ENEMY_BOSS_TENGU, 640.0f, 160.0f);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, tengu.index);
    game_health_mut(g, tengu)->invuln_t = 0.0f;
    stage_gimmicks_spawn_tengu_feather(g, tengu, 860.0f, 180.0f);
    EntityId feather = {ECS_INVALID_INDEX, 0};
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_GIMMICK) &&
            game_gimmick(g, id)->kind == (int32_t)GIMMICK_TENGU_FEATHER) {
            feather = id;
            break;
        }
    }
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, feather.index);

    EntityId fillers[ECS_MAX_ENTITIES];
    int filler_n = 0;
    while (filler_n < ECS_MAX_ENTITIES) {
        const EntityId fid = game_spawn_entity(g, COMP_TRANSFORM);
        if (fid.index == ECS_INVALID_INDEX) {
            break;
        }
        fillers[filler_n++] = fid;
    }
    g->event_count = 0;
    TEST_ASSERT_FALSE(stage_gimmicks_activate_tengu_feather(g, feather));
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, feather));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, game_boss(g, tengu)->stagger);
    TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_DEFLECT));
    TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_ENEMY_FIRE));

    /* While ECS stays full under strong inked wind, stage_gimmicks_step must still tick timer. */
    static const float k_ink_dye[FLUID_MAX_CHANNELS] = {1.0f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, 860.0f, 180.0f, GAME_PX_TO_CELLS(32.0f), GAME_PX_TO_CELLS(120.0f), 0.0f,
                k_ink_dye);
    const float timer_before = game_gimmick(g, feather)->timer;
    stage_gimmicks_step(g);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, feather));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, timer_before - INK_FIXED_DT, game_gimmick(g, feather)->timer);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, game_boss(g, tengu)->stagger);
    TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_DEFLECT));

    TEST_ASSERT_GREATER_THAN_INT(0, filler_n);
    ecs_destroy(&g->ecs, fillers[0]);
    ecs_flush_destroy(&g->ecs);

    g->event_count = 0;
    TEST_ASSERT_TRUE(stage_gimmicks_activate_tengu_feather(g, feather));
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, feather));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 20.0f, game_boss(g, tengu)->stagger);
    TEST_ASSERT_EQUAL_INT32(1, count_events_of_type(g, EV_DEFLECT));
    TEST_ASSERT_EQUAL_INT32(0, count_events_of_type(g, EV_ENEMY_FIRE));

    game_destroy(g);
}

static void test_lightning_strike_is_primed_boundaries_solids_and_nonfinite(void)
{
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(NULL, 320.0f, 240.0f));

    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    fluid_reset(&g->fluid);

    const int gx = 40;
    const int gy = 30;
    const int idx = gy * FLUID_W + gx;
    const float cell_x = ((float)gx + 0.5f) * FLUID_CELL_PX;
    const float cell_y = ((float)gy + 0.5f) * FLUID_CELL_PX;
    float *ink_ch = fluid_channel_mut(&g->fluid, 0);
    TEST_ASSERT_NOT_NULL(ink_ch);

    /* Ink density threshold boundary: <= 0.30f is not primed; > 0.30f is primed. */
    ink_ch[idx] = 0.30f;
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, cell_x, cell_y));
    ink_ch[idx] = 0.301f;
    TEST_ASSERT_TRUE(game_lightning_strike_is_primed(g, cell_x, cell_y));

    /* Radius boundary (rod_r == 40.0f, inclusive): <= 40.0f primed, > 40.0f not primed. */
    TEST_ASSERT_TRUE(game_lightning_strike_is_primed(g, cell_x + 40.0f, cell_y));
    TEST_ASSERT_TRUE(game_lightning_strike_is_primed(g, cell_x - 40.0f, cell_y));
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, cell_x + 40.01f, cell_y));
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, cell_x, cell_y + 40.01f));

    /* Solid cell with dense ink is ignored. */
    ink_ch[idx] = 2.0f;
    g->fluid.solid[idx] = 1;
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, cell_x, cell_y));
    g->fluid.solid[idx] = 0;

    /* Non-finite fluid cell values are ignored safely. */
    ink_ch[idx] = (float)NAN;
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, cell_x, cell_y));
    ink_ch[idx] = (float)INFINITY;
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, cell_x, cell_y));
    ink_ch[idx] = -(float)INFINITY;
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, cell_x, cell_y));

    /* Valid dense ink cell with non-finite or extreme finite query coordinates returns false. */
    ink_ch[idx] = 1.5f;
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, (float)NAN, cell_y));
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, cell_x, (float)NAN));
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, (float)INFINITY, cell_y));
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, -(float)INFINITY, cell_y));
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, 1e30f, cell_y));
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, -1e30f, cell_y));
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, cell_x, 1e30f));
    TEST_ASSERT_FALSE(game_lightning_strike_is_primed(g, cell_x, -1e30f));
    TEST_ASSERT_TRUE(game_lightning_strike_is_primed(g, cell_x, cell_y));

    game_destroy(g);
}

typedef struct {
    int32_t n;
    float speed[4];
    float angle[4];
    ProjKind kind[4];
} VolleyShot;

static VolleyShot fire_enemy_once(GameState *g, EntityId id)
{
    VolleyShot shot = {0};
    const uint32_t hw_before = g->ecs.high_water;
    for (uint32_t i = 0; i < hw_before; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ)) {
            ecs_destroy(&g->ecs, pid);
        }
    }
    ecs_flush_destroy(&g->ecs);
    EnemyComp *en = game_enemy_mut(g, id);
    TEST_ASSERT_NOT_NULL(en);
    en->fire_cd = 0.001f;
    en->absorbed_ink = 99.0f;
    enemies_ai_step(g);
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, pid, COMP_PROJ)) {
            continue;
        }
        const VelocityComp *vel = game_velocity(g, pid);
        if (shot.n < 4) {
            shot.speed[shot.n] = hypotf(vel->vx, vel->vy);
            shot.angle[shot.n] = atan2f(vel->vy, vel->vx);
            shot.kind[shot.n] = game_proj(g, pid)->kind;
        }
        ++shot.n;
    }
    return shot;
}

static float angle_to_shrine(const GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    return atan2f(g->shrines[0].y - tr->y, g->shrines[0].x - tr->x);
}

static float max_abs_angle_offset(const VolleyShot *shot, float base)
{
    float worst = 0.0f;
    for (int32_t k = 0; k < shot->n && k < 4; ++k) {
        worst = fmaxf(worst, fabsf(remainderf(shot->angle[k] - base, 6.2831853f)));
    }
    return worst;
}

static EntityId fresh_shooter(GameState *g, int32_t act, int32_t wave, EnemyDefId def, bool elite)
{
    start_act_wave(g, act, wave);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const EntityId id = game_debug_spawn_enemy(g, def, 260.0f, 240.0f);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, id.index);
    if (elite) {
        enemy_apply_elite(g, id, ELITE_INK_REPEL);
        TEST_ASSERT_TRUE(game_enemy(g, id)->is_elite);
    }
    return id;
}

static void test_archer_every_third_shot_becomes_charged_fan_from_act2(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* Act 1 stays welcoming to its last wave: every shot is a single arrow. */
    EntityId archer = fresh_shooter(g, 0, 2, ENEMY_ARCHER, false);
    for (int k = 0; k < 6; ++k) {
        TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, archer).n);
    }

    /* Act 2: shots 1-2 single, shot 3 a 3-arrow fan (+-0.16 rad, 265px/s). */
    archer = fresh_shooter(g, 1, 0, ENEMY_ARCHER, false);
    TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, archer).n);
    TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, archer).n);
    VolleyShot shot = fire_enemy_once(g, archer);
    TEST_ASSERT_EQUAL_INT32(3, shot.n);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 265.0f, shot.speed[0]);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.16f, max_abs_angle_offset(&shot, angle_to_shrine(g, archer)));
    TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, archer).n);

    /* Act 3 Wave 1: the charged shot is a faster 3-arrow fan (285px/s). */
    archer = fresh_shooter(g, 2, 0, ENEMY_ARCHER, false);
    (void)fire_enemy_once(g, archer);
    (void)fire_enemy_once(g, archer);
    shot = fire_enemy_once(g, archer);
    TEST_ASSERT_EQUAL_INT32(3, shot.n);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 285.0f, shot.speed[0]);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.16f, max_abs_angle_offset(&shot, angle_to_shrine(g, archer)));

    /* Elites charge even in Act 1 Wave 1, with the faster 3-arrow fan. */
    archer = fresh_shooter(g, 0, 0, ENEMY_ARCHER, true);
    (void)fire_enemy_once(g, archer);
    (void)fire_enemy_once(g, archer);
    shot = fire_enemy_once(g, archer);
    TEST_ASSERT_EQUAL_INT32(3, shot.n);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 285.0f, shot.speed[0]);

    game_destroy(g);
}

static void test_charged_shots_use_a_longer_readable_windup(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    const EntityId archer = fresh_shooter(g, 2, 0, ENEMY_ARCHER, false);
    EnemyComp *en = game_enemy_mut(g, archer);

    /* 0.5s before a normal shot there is no cue yet (normal windup is 0.35s). */
    en->shot_count = 0;
    en->fire_cd = 0.5f + INK_FIXED_DT;
    enemies_ai_step(g);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, en->windup);
    TEST_ASSERT_EQUAL_INT32(0, en->charge_shots);

    /* 0.5s before a charged volley the 0.65s cue is already running and names its fan size. */
    en->shot_count = 2;
    en->fire_cd = 0.5f + INK_FIXED_DT;
    enemies_ai_step(g);
    TEST_ASSERT_TRUE(en->windup > 0.2f && en->windup < 0.3f);
    TEST_ASSERT_EQUAL_INT32(3, en->charge_shots);

    /* Firing clears the cue and advances the shot counter. */
    (void)fire_enemy_once(g, archer);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, en->windup);
    TEST_ASSERT_EQUAL_INT32(0, en->charge_shots);
    TEST_ASSERT_EQUAL_INT32(0, en->shot_count % 3);
    game_destroy(g);
}

static void test_lanterns_fire_twin_elemental_spread_from_act2(void)
{
    typedef struct {
        EnemyDefId def;
        ProjKind kind;
        float twin_speed;
    } LanternCase;
    static const LanternCase k_cases[] = {
        {ENEMY_LANTERN_FIRE, PROJ_FIREBALL, 195.0f * 1.12f},
        {ENEMY_LANTERN_STORM, PROJ_STORM_ORB, 210.0f * 1.12f},
    };
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* Act 1 lanterns keep the single shot on every cadence. */
    EntityId lantern = fresh_shooter(g, 0, 2, ENEMY_LANTERN_FIRE, false);
    for (int k = 0; k < 6; ++k) {
        TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, lantern).n);
    }

    for (size_t c = 0; c < sizeof k_cases / sizeof k_cases[0]; ++c) {
        lantern = fresh_shooter(g, 1, 0, k_cases[c].def, false);
        TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, lantern).n);
        TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, lantern).n);
        const VolleyShot shot = fire_enemy_once(g, lantern);
        TEST_ASSERT_EQUAL_INT32(3, shot.n);
        TEST_ASSERT_EQUAL_INT(k_cases[c].kind, shot.kind[0]);
        TEST_ASSERT_EQUAL_INT(k_cases[c].kind, shot.kind[1]);
        TEST_ASSERT_EQUAL_INT(k_cases[c].kind, shot.kind[2]);
        TEST_ASSERT_FLOAT_WITHIN(0.5f, k_cases[c].twin_speed, shot.speed[0]);
        TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.18f,
                                 max_abs_angle_offset(&shot, angle_to_shrine(g, lantern)));
    }
    game_destroy(g);
}

static void test_kamaitachi_twin_sickles_every_third_attack_and_every_second_as_elite(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    EntityId kama = fresh_shooter(g, 1, 0, ENEMY_KAMAITACHI, false);
    TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, kama).n);
    TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, kama).n);
    const VolleyShot fan = fire_enemy_once(g, kama);
    TEST_ASSERT_EQUAL_INT32(3, fan.n);
    TEST_ASSERT_EQUAL_INT(PROJ_WIND_SICKLE, fan.kind[0]);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 320.0f, fan.speed[0]);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 320.0f, fan.speed[1]);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 320.0f, fan.speed[2]);

    kama = fresh_shooter(g, 1, 0, ENEMY_KAMAITACHI, true);
    TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, kama).n);
    TEST_ASSERT_EQUAL_INT32(3, fire_enemy_once(g, kama).n);
    TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, kama).n);
    TEST_ASSERT_EQUAL_INT32(3, fire_enemy_once(g, kama).n);
    game_destroy(g);
}

static void test_ofuda_fox_alternates_single_and_flanking_twin_homing_pair(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    const EntityId fox = fresh_shooter(g, 2, 1, ENEMY_OFUDA_FOX, false);

    TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, fox).n);
    const VolleyShot twin = fire_enemy_once(g, fox);
    TEST_ASSERT_EQUAL_INT32(2, twin.n);
    TEST_ASSERT_EQUAL_INT(PROJ_HOMING_OFUDA, twin.kind[0]);
    TEST_ASSERT_EQUAL_INT(PROJ_HOMING_OFUDA, twin.kind[1]);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 140.0f, twin.speed[0]);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.45f, max_abs_angle_offset(&twin, angle_to_shrine(g, fox)));
    TEST_ASSERT_EQUAL_INT32(1, fire_enemy_once(g, fox).n);

    /* Both flanking slips still curve back toward the shrine ... */
    const VolleyShot again = fire_enemy_once(g, fox);
    TEST_ASSERT_EQUAL_INT32(2, again.n);
    const float base = angle_to_shrine(g, fox);
    const float start_off = max_abs_angle_offset(&again, base);
    game_enemy_mut(g, fox)->fire_cd = 99.0f;
    for (int t = 0; t < 12; ++t) {
        projectiles_step(g);
    }
    VolleyShot curved = {0};
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId pid = ecs_entity_at(&g->ecs, i);
        if (pid.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, pid, COMP_PROJ) &&
            curved.n < 4) {
            const VelocityComp *v = game_velocity(g, pid);
            const TransformComp *ptr = game_transform(g, pid);
            curved.angle[curved.n] =
                atan2f(v->vy, v->vx) - atan2f(g->shrines[0].y - ptr->y, g->shrines[0].x - ptr->x);
            ++curved.n;
        }
    }
    TEST_ASSERT_EQUAL_INT32(2, curved.n);
    TEST_ASSERT_TRUE(max_abs_angle_offset(&curved, 0.0f) < start_off - 0.1f);

    /* ... and both burn up in fire, preserving the paper counterplay. */
    float *fire = fluid_channel_mut(&g->fluid, 1);
    for (int i = 0; i < FLUID_W * FLUID_H; ++i) {
        if (g->fluid.solid[i] == 0u) {
            fire[i] = 0.6f;
        }
    }
    fluid_end_mut_borrow(&g->fluid);
    projectiles_step(g);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT32(0, count_projectiles(g));
    game_destroy(g);
}

static void step_ai_and_physics(GameState *g, int ticks)
{
    for (int t = 0; t < ticks; ++t) {
        ++g->ticks;
        enemies_ai_step(g);
        combat_physics_and_slams_step(g);
        for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
            const EntityId id = ecs_entity_at(&g->ecs, i);
            StatusComp *st = id.index != ECS_INVALID_INDEX ? game_status_mut(g, id) : NULL;
            if (st != NULL) {
                st->knockback_t = fmaxf(0.0f, st->knockback_t - INK_FIXED_DT);
                st->stun_t = fmaxf(0.0f, st->stun_t - INK_FIXED_DT);
            }
        }
    }
}

static void test_stone_oni_quake_charge_telegraphs_stomps_and_rushes_the_shrine(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, 0);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;

    const EntityId oni = game_debug_spawn_enemy(g, ENEMY_STONE_ONI, sx - 300.0f, sy);
    EnemyComp *en = game_enemy_mut(g, oni);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 3.2f, en->absorbed_ink);
    en->absorbed_ink = INK_FIXED_DT * 0.5f;
    step_ai_and_physics(g, 1);
    TEST_ASSERT_EQUAL_INT32(2, en->ai_state);

    /* 0.85s windup: the cue ramps 0 -> 1 while the Oni plants its feet. */
    float last_w = en->windup;
    for (int t = 0; t < 49; ++t) {
        step_ai_and_physics(g, 1);
        TEST_ASSERT_EQUAL_INT32(2, en->ai_state);
        TEST_ASSERT_TRUE(en->windup >= last_w);
        last_w = en->windup;
    }
    TEST_ASSERT_TRUE(last_w > 0.9f);
    const VelocityComp *vel = game_velocity(g, oni);
    TEST_ASSERT_TRUE(hypotf(vel->vx, vel->vy) < 10.0f);

    const float x_before = game_transform(g, oni)->x;
    for (int t = 0; t < 4 && en->ai_state == 2; ++t) {
        step_ai_and_physics(g, 1);
    }
    TEST_ASSERT_EQUAL_INT32(3, en->ai_state);
    TEST_ASSERT_EQUAL_INT32(1, en->shot_count);
    TEST_ASSERT_TRUE(en->absorbed_ink >= 5.0f);
    float dye[FLUID_MAX_CHANNELS] = {0};
    fluid_sample(&g->fluid, x_before, sy, NULL, NULL, dye);
    TEST_ASSERT_TRUE(dye[0] > 0.2f);

    step_ai_and_physics(g, 6);
    TEST_ASSERT_TRUE(hypotf(vel->vx, vel->vy) > 200.0f);
    step_ai_and_physics(g, 30);
    TEST_ASSERT_TRUE(game_transform(g, oni)->x - x_before > 120.0f);

    /* Rushing into the shrine deals the heavy 2 damage and starts the retreat. */
    const int32_t hp_before = g->shrines[0].hp;
    for (int t = 0; t < 240 && en->ai_state != 1; ++t) {
        if (en->ai_state == 0) {
            en->absorbed_ink = 0.0f;
        }
        step_ai_and_physics(g, 1);
    }
    TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
    TEST_ASSERT_EQUAL_INT32(hp_before - 2, g->shrines[0].hp);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, en->windup);
    game_destroy(g);
}

static void test_stone_oni_quake_is_interrupted_by_knockback_and_stun(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, 0);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;

    const EntityId oni = game_debug_spawn_enemy(g, ENEMY_STONE_ONI, sx - 300.0f, sy);
    EnemyComp *en = game_enemy_mut(g, oni);
    en->absorbed_ink = 0.0f;
    step_ai_and_physics(g, 20);
    TEST_ASSERT_EQUAL_INT32(2, en->ai_state);
    TEST_ASSERT_TRUE(en->windup > 0.2f);

    game_status_mut(g, oni)->knockback_t = 0.5f;
    enemies_ai_step(g);
    TEST_ASSERT_EQUAL_INT32(0, en->ai_state);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, en->windup);
    TEST_ASSERT_TRUE(en->absorbed_ink >= 2.0f);
    TEST_ASSERT_EQUAL_INT32(0, en->shot_count);

    /* Out of range (too far) the cooldown waits instead of winding up. */
    game_status_mut(g, oni)->knockback_t = 0.0f;
    game_transform_mut(g, oni)->x = sx - 520.0f;
    en->absorbed_ink = 0.0f;
    enemies_ai_step(g);
    TEST_ASSERT_EQUAL_INT32(0, en->ai_state);

    /* A stun mid-charge also cancels it. */
    game_transform_mut(g, oni)->x = sx - 300.0f;
    enemies_ai_step(g);
    TEST_ASSERT_EQUAL_INT32(2, en->ai_state);
    en->fire_cd = INK_FIXED_DT * 0.5f;
    enemies_ai_step(g);
    TEST_ASSERT_EQUAL_INT32(3, en->ai_state);
    game_status_mut(g, oni)->stun_t = 1.0f;
    enemies_ai_step(g);
    TEST_ASSERT_EQUAL_INT32(0, en->ai_state);
    game_destroy(g);
}

static void test_shadow_dasher_def_weaves_crouches_and_dashes_into_shrine(void)
{
    const EnemyDef *def = enemy_def_get(ENEMY_SHADOW_DASHER);
    TEST_ASSERT_NOT_NULL(def);
    TEST_ASSERT_EQUAL_INT32(26, def->base_hp);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 14.0f, def->radius);
    TEST_ASSERT_EQUAL_INT(MASS_LIGHT, def->mass_tier);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 3.2f, def->fluid_coupling);
    TEST_ASSERT_FALSE(game_is_boss_enemy(ENEMY_SHADOW_DASHER));
    TEST_ASSERT_FALSE(game_is_boss_part(ENEMY_SHADOW_DASHER));

    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, 0);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;

    const EntityId dasher = game_debug_spawn_enemy(g, ENEMY_SHADOW_DASHER, sx + 260.0f, sy);
    EnemyComp *en = game_enemy_mut(g, dasher);
    TEST_ASSERT_EQUAL_INT32(0, en->ai_state);
    TEST_ASSERT_TRUE(en->fire_cd >= 0.75f && en->fire_cd <= 1.35f);

    /* Weaving approach is fast but non-lethal. */
    step_ai_and_physics(g, 30);
    const VelocityComp *vel = game_velocity(g, dasher);
    TEST_ASSERT_TRUE(hypotf(vel->vx, vel->vy) > 100.0f);
    TEST_ASSERT_EQUAL_INT32(0, en->ai_state);

    en->fire_cd = 0.0f;
    game_transform_mut(g, dasher)->x = sx + 265.0f;
    game_transform_mut(g, dasher)->y = sy;
    step_ai_and_physics(g, 1);
    TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
    for (int t = 0; t < 23; ++t) {
        step_ai_and_physics(g, 1);
    }
    TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
    TEST_ASSERT_TRUE(en->windup > 0.85f);
    TEST_ASSERT_TRUE(hypotf(vel->vx, vel->vy) < 30.0f);

    for (int t = 0; t < 4 && en->ai_state == 1; ++t) {
        step_ai_and_physics(g, 1);
    }
    TEST_ASSERT_EQUAL_INT32(2, en->ai_state);
    TEST_ASSERT_TRUE(hypotf(vel->vx, vel->vy) >= 400.0f);

    const int32_t hp_before = g->shrines[0].hp;
    for (int t = 0; t < 50 && en->ai_state == 2; ++t) {
        step_ai_and_physics(g, 1);
    }
    TEST_ASSERT_EQUAL_INT32(hp_before - 1, g->shrines[0].hp);
    TEST_ASSERT_EQUAL_INT32(0, en->ai_state);
    TEST_ASSERT_TRUE(en->fire_cd >= 0.65f);
    const TransformComp *tr = game_transform(g, dasher);
    const float d_after = hypotf(tr->x - sx, tr->y - sy);
    step_ai_and_physics(g, 6);
    TEST_ASSERT_TRUE(hypotf(tr->x - sx, tr->y - sy) > d_after);
    game_destroy(g);
}

static void test_shadow_dasher_is_flung_by_brush_flow_and_one_shot_by_wall_slam(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, 0);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;

    /* Strong brush flow cancels a crouch and knocks the Light dasher back. */
    const EntityId dasher = game_debug_spawn_enemy(g, ENEMY_SHADOW_DASHER, sx + 220.0f, sy);
    EnemyComp *en = game_enemy_mut(g, dasher);
    en->fire_cd = 0.0f;
    enemies_ai_step(g);
    TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
    for (int k = 0; k < 4; ++k) {
        fluid_splat(&g->fluid, sx + 220.0f, sy, 5.0f, 0.0f, -40.0f, NULL);
    }
    enemies_ai_step(g);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.9f, game_status(g, dasher)->knockback_t);
    enemies_ai_step(g);
    TEST_ASSERT_EQUAL_INT32(0, en->ai_state);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, en->windup);

    /* Flung into the arena border at speed, the Light dasher dies to the slam. */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const EntityId flung = game_debug_spawn_enemy(g, ENEMY_SHADOW_DASHER, 70.0f, sy);
    game_status_mut(g, flung)->knockback_t = 0.9f;
    game_velocity_mut(g, flung)->vx = -420.0f;
    game_velocity_mut(g, flung)->vy = 0.0f;
    g->event_count = 0;
    for (int t = 0; t < 10 && ecs_is_alive(&g->ecs, flung) && !game_transform(g, flung)->dissolving;
         ++t) {
        combat_physics_and_slams_step(g);
    }
    bool slammed = false;
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == EV_SLAM && g->events[i].value == (int32_t)ENEMY_SHADOW_DASHER) {
            slammed = true;
        }
    }
    TEST_ASSERT_TRUE(slammed);
    TEST_ASSERT_TRUE(!ecs_is_alive(&g->ecs, flung) || game_transform(g, flung)->dissolving);
    game_destroy(g);
}

static int32_t count_alive_def(const GameState *g, EnemyDefId def)
{
    int32_t n = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const EnemyComp *en = id.index != ECS_INVALID_INDEX ? game_enemy(g, id) : NULL;
        const TransformComp *tr = id.index != ECS_INVALID_INDEX ? game_transform(g, id) : NULL;
        if (en != NULL && tr != NULL && !tr->dissolving && en->def_id == def) {
            ++n;
        }
    }
    return n;
}

static bool script_uses(int32_t act, int32_t wave, EnemyDefId def)
{
    const WaveScript *ws = wave_script_get(act, wave);
    for (int32_t b = 0; b < WAVE_MAX_BEATS && ws->beats[b].kind != BEAT_END; ++b) {
        for (int32_t k = 0; k < ws->beats[b].seq_n; ++k) {
            if (ws->beats[b].seq[k] == def) {
                return true;
            }
        }
    }
    return false;
}

/* Holds the wave in a build beat that offers `def` and returns how many were ever alive at once. */
static int32_t peak_alive_while_building(GameState *g, EnemyDefId def, int rolls)
{
    const WaveScript *ws =
        wave_script_get(g->run.act_index % GAME_MAIN_ACT_COUNT, g->run.wave_index);
    int32_t beat = -1;
    for (int32_t b = 1; b < WAVE_MAX_BEATS && ws->beats[b].kind != BEAT_END; ++b) {
        for (int32_t k = 0; k < ws->beats[b].seq_n; ++k) {
            beat = ws->beats[b].seq[k] == def ? b : beat;
        }
    }
    TEST_ASSERT_TRUE(beat > 0);
    g->internal.wave_beat = beat;
    g->internal.wave_beat_left = 1000;
    g->internal.mods.max_alive_add = 200;
    int32_t peak = 0;
    for (int t = 0; t < rolls; ++t) {
        g->internal.spawn_cd = 0.0f;
        waves_step_spawns(g);
        const int32_t n = count_alive_def(g, def);
        peak = n > peak ? n : peak;
        for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
            const EntityId id = ecs_entity_at(&g->ecs, i);
            const EnemyComp *en = game_enemy(g, id);
            if (en != NULL && en->def_id != def) {
                ecs_destroy(&g->ecs, id);
            }
        }
        ecs_flush_destroy(&g->ecs);
    }
    return peak;
}

static void test_shadow_dasher_debuts_in_act1_wave3_and_respects_its_cap(void)
{
    TEST_ASSERT_FALSE(script_uses(0, 0, ENEMY_SHADOW_DASHER));
    TEST_ASSERT_FALSE(script_uses(0, 1, ENEMY_SHADOW_DASHER));

    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, 2);
    TEST_ASSERT_EQUAL_INT32(1, count_alive_def(g, ENEMY_SHADOW_DASHER));
    TEST_ASSERT_TRUE((g->internal.seen_enemies_mask & (UINT32_C(1) << ENEMY_SHADOW_DASHER)) != 0u);
    TEST_ASSERT_EQUAL_INT32(2, peak_alive_while_building(g, ENEMY_SHADOW_DASHER, 40));
    start_act_wave(g, 1, 2);
    TEST_ASSERT_EQUAL_INT32(2, peak_alive_while_building(g, ENEMY_SHADOW_DASHER, 40));
    start_act_wave(g, 2, 0);
    TEST_ASSERT_EQUAL_INT32(3, peak_alive_while_building(g, ENEMY_SHADOW_DASHER, 40));
    game_destroy(g);
}

static void test_autoplay_hunts_shadow_dasher_as_slam_target(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, 0);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;

    const EntityId dasher = game_debug_spawn_enemy(g, ENEMY_SHADOW_DASHER, sx + 300.0f, sy);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, dasher.index);
    g->player.cursor_x = sx + 230.0f;
    g->player.cursor_y = sy;
    g->player.ink = g->player.ink_max;
    g->player.idle_t = 0.0f;
    g->player.gale_charges = 1;
    TEST_ASSERT_TRUE(game_autoplay_input(g).gale);

    /* The same spot holding a turret Archer is not a slam target. */
    clear_enemies_and_projs(g);
    (void)game_debug_spawn_enemy(g, ENEMY_ARCHER, sx + 300.0f, sy);
    TEST_ASSERT_FALSE(game_autoplay_input(g).gale);
    game_destroy(g);
}

static void test_upgraded_attacks_and_dasher_stay_deterministic(void)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(0xda5e));
    GameState *a = game_create(&cfg);
    GameState *b = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(b);
    start_act_wave(a, 2, 1);
    start_act_wave(b, 2, 1);
    (void)game_debug_spawn_enemy(a, ENEMY_SHADOW_DASHER, 1100.0f, 200.0f);
    (void)game_debug_spawn_enemy(b, ENEMY_SHADOW_DASHER, 1100.0f, 200.0f);

    bool saw_charge = false;
    bool saw_dash = false;
    for (int t = 0; t < 600 && a->phase == RUN_PHASE_PLAYING; ++t) {
        if (a->shrines[0].hp <= 2) {
            a->shrines[0].hp = a->shrines[0].max_hp;
            b->shrines[0].hp = b->shrines[0].max_hp;
        }
        game_step(a, NULL, NULL);
        game_step(b, NULL, NULL);
        TEST_ASSERT_EQUAL_HEX64(game_hash(a), game_hash(b));
        for (uint32_t i = 0; i < a->ecs.high_water; ++i) {
            const EntityId id = ecs_entity_at(&a->ecs, i);
            const EnemyComp *en = id.index != ECS_INVALID_INDEX ? game_enemy(a, id) : NULL;
            if (en == NULL) {
                continue;
            }
            saw_charge = saw_charge || en->charge_shots > 0;
            saw_dash = saw_dash || (en->def_id == ENEMY_SHADOW_DASHER && en->ai_state == 2);
        }
    }
    TEST_ASSERT_TRUE(saw_charge);
    TEST_ASSERT_TRUE(saw_dash);
    game_destroy(b);
    game_destroy(a);
}

static void test_charged_volleys_threaten_shrine_and_match_preview_angles(void)
{
    typedef struct {
        EnemyDefId def;
        int32_t act;
        int32_t wave;
        int32_t charge_shot_idx;
        int32_t expected_n;
        float spawn_x;
        float spawn_y;
    } VolleyThreatCase;

    static const VolleyThreatCase k_cases[] = {
        {ENEMY_ARCHER, 1, 0, 2, 3, 90.0f, 360.0f},
        {ENEMY_LANTERN_FIRE, 1, 0, 2, 3, 90.0f, 360.0f},
        {ENEMY_LANTERN_STORM, 1, 0, 2, 3, 90.0f, 360.0f},
        {ENEMY_KAMAITACHI, 1, 0, 2, 3, 880.0f, 360.0f},
        {ENEMY_OFUDA_FOX, 2, 1, 1, 2, 940.0f, 360.0f},
    };

    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    for (size_t c = 0; c < sizeof k_cases / sizeof k_cases[0]; ++c) {
        start_act_wave(g, k_cases[c].act, k_cases[c].wave);
        clear_enemies_and_projs(g);
        fluid_reset(&g->fluid);
        g->shrines[0].invuln_t = 0.0f;
        const EntityId id =
            game_debug_spawn_enemy(g, k_cases[c].def, k_cases[c].spawn_x, k_cases[c].spawn_y);
        TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, id.index);
        game_enemy_mut(g, id)->shot_count = k_cases[c].charge_shot_idx;

        const VolleyShot shot = fire_enemy_once(g, id);
        TEST_ASSERT_EQUAL_INT32(k_cases[c].expected_n, shot.n);

        const float base = angle_to_shrine(g, id);
        const float step = enemy_charged_volley_step_rad(k_cases[c].def);
        for (int32_t k = 0; k < shot.n; ++k) {
            const float expected_ang = enemy_volley_ray_angle(base, k, shot.n, step);
            TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f,
                                     remainderf(shot.angle[k] - expected_ang, 6.2831853f));
        }

        /* With zero player input, the charged volley must hit the shrine. */
        const int32_t hp_before = g->shrines[0].hp;
        for (int t = 0; t < 240 && g->shrines[0].hp == hp_before; ++t) {
            projectiles_step(g);
            ecs_flush_destroy(&g->ecs);
        }
        TEST_ASSERT_LESS_THAN_INT32(hp_before, g->shrines[0].hp);
    }

    game_destroy(g);
}

static void test_endless_charged_cooldown_preserves_full_windup_duration(void)
{
    typedef struct {
        EnemyDefId def;
        int32_t pre_charge_shot;
        float min_windup_s;
    } EndlessFloorCase;

    static const EndlessFloorCase k_cases[] = {
        {ENEMY_ARCHER, 1, 0.65f},        {ENEMY_LANTERN_FIRE, 1, 0.60f},
        {ENEMY_LANTERN_STORM, 1, 0.60f}, {ENEMY_KAMAITACHI, 1, 0.55f},
        {ENEMY_OFUDA_FOX, 0, 0.60f},
    };

    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    for (size_t c = 0; c < sizeof k_cases / sizeof k_cases[0]; ++c) {
        /* Act 15 (Endless loop 5, attack_cd_mul = 0.38): next shot after firing is charged. */
        const EntityId id = fresh_shooter(g, 15, 2, k_cases[c].def, false);
        EnemyComp *en = game_enemy_mut(g, id);
        en->shot_count = k_cases[c].pre_charge_shot;
        (void)fire_enemy_once(g, id);
        TEST_ASSERT_TRUE(en->fire_cd >= k_cases[c].min_windup_s);
    }

    game_destroy(g);
}

static void test_oblique_solid_pillar_hit_cancels_oni_charge_and_dasher_dash(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* Act 2 rock pillar covers (340, 190). Find its exact west face in free space. */
    start_act_wave(g, 1, 0);
    clear_enemies_and_projs(g);
    TEST_ASSERT_TRUE(fluid_is_solid(&g->fluid, 340.0f, 190.0f));
    float free_x = 340.0f;
    while (free_x > 80.0f && fluid_is_solid(&g->fluid, free_x, 190.0f)) {
        free_x -= 2.0f;
    }
    TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, free_x, 190.0f));

    /* Oblique hit (facing +0.6 rad -> east-southeast): tangent slide keeps positive dot product
     * with facing, yet physics solid-hit callback must still terminate Oni charge. */
    const EntityId oni = game_debug_spawn_enemy(g, ENEMY_STONE_ONI, free_x - 2.0f, 190.0f);
    TransformComp *otr = game_transform_mut(g, oni);
    VelocityComp *ovel = game_velocity_mut(g, oni);
    EnemyComp *oen = game_enemy_mut(g, oni);
    otr->facing = 0.6f;
    oen->ai_state = 3;
    oen->fire_cd = 0.70f;
    ovel->vx = cosf(otr->facing) * 235.0f;
    ovel->vy = sinf(otr->facing) * 235.0f;
    for (int t = 0; t < 6 && oen->ai_state == 3; ++t) {
        combat_physics_and_slams_step(g);
    }
    TEST_ASSERT_EQUAL_INT32(0, oen->ai_state);

    /* Same oblique solid hit must terminate Shadow Dasher dash and set recovery cooldown. */
    clear_enemies_and_projs(g);
    const EntityId dasher = game_debug_spawn_enemy(g, ENEMY_SHADOW_DASHER, free_x - 2.0f, 190.0f);
    TransformComp *dtr = game_transform_mut(g, dasher);
    VelocityComp *dvel = game_velocity_mut(g, dasher);
    EnemyComp *den = game_enemy_mut(g, dasher);
    dtr->facing = 0.6f;
    den->ai_state = 2;
    den->fire_cd = 0.45f;
    dvel->vx = cosf(dtr->facing) * 320.0f;
    dvel->vy = sinf(dtr->facing) * 320.0f;
    for (int t = 0; t < 6 && den->ai_state == 2; ++t) {
        combat_physics_and_slams_step(g);
    }
    TEST_ASSERT_EQUAL_INT32(0, den->ai_state);
    TEST_ASSERT_TRUE(den->fire_cd >= 0.65f);

    game_destroy(g);
}

static void test_stunned_shadow_dasher_brakes_before_shrine_while_knockback_still_flings(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, 0);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);

    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    const int32_t hp_before = g->shrines[0].hp;

    /* Pure stun during a 320 px/s dash just outside contact range must brake before the shrine. */
    const EntityId dasher = game_debug_spawn_enemy(g, ENEMY_SHADOW_DASHER, sx + 75.0f, sy);
    EnemyComp *en = game_enemy_mut(g, dasher);
    VelocityComp *vel = game_velocity_mut(g, dasher);
    StatusComp *st = game_status_mut(g, dasher);
    en->ai_state = 2;
    en->fire_cd = 0.45f;
    game_transform_mut(g, dasher)->facing = 3.14159265f;
    vel->vx = -320.0f;
    vel->vy = 0.0f;
    st->stun_t = 0.8f;
    st->knockback_t = 0.0f;

    step_ai_and_physics(g, 20);
    TEST_ASSERT_EQUAL_INT32(hp_before, g->shrines[0].hp);
    TEST_ASSERT_EQUAL_INT32(0, en->ai_state);
    TEST_ASSERT_TRUE(hypotf(vel->vx, vel->vy) < 5.0f);

    /* When knockback IS active alongside stun, stun braking must not kill the fling impulse. */
    vel->vx = 350.0f;
    vel->vy = 0.0f;
    st->stun_t = 0.8f;
    st->knockback_t = 0.8f;
    enemies_ai_step(g);
    TEST_ASSERT_TRUE(vel->vx > 300.0f);

    game_destroy(g);
}

static void test_projectile_deflection_rejects_faint_graze_and_collision_course(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, 0);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    static const float k_ink[FLUID_MAX_CHANNELS] = {0.6f, 0.0f, 0.0f, 0.0f};

    /* 1. Faint inked residual breeze (~55 px/s) grazing an arrow aimed at the shrine must NOT
     *    strip its hostile hitbox; the arrow still hits and damages the shrine. */
    const int32_t hp0 = g->shrines[0].hp;
    const EntityId grazed =
        game_debug_spawn_projectile(g, PROJ_ARROW, sx - 120.0f, sy, 250.0f, 0.0f);
    fluid_splat(&g->fluid, sx - 90.0f, sy, 5.0f, 0.0f, 7.0f, k_ink);
    for (int t = 0; t < 45 && g->shrines[0].hp == hp0; ++t) {
        projectiles_step(g);
        ecs_flush_destroy(&g->ecs);
    }
    TEST_ASSERT_EQUAL_INT32(hp0 - 1, g->shrines[0].hp);
    (void)grazed;

    /* 2. Even stronger inked cross-flow (~110 px/s) must NOT deflect while the arrow is still
     *    on a direct collision course through the shrine radius. */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    g->shrines[0].invuln_t = 0.0f;
    const EntityId still_on_target =
        game_debug_spawn_projectile(g, PROJ_ARROW, sx - 44.0f, sy, 240.0f, 55.0f);
    fluid_splat(&g->fluid, sx - 44.0f, sy, 5.0f, 0.0f, 14.0f, k_ink);
    projectiles_step(g);
    TEST_ASSERT_FALSE(game_proj(g, still_on_target)->deflected);

    /* 3. A strong inked cross-stroke that turns a shot ~15 deg at 200 px (~52 px miss, cos > 0.90)
     *    still deflects cleanly because it genuinely bent the path away from the shrine. */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    g->shrines[0].invuln_t = 0.0f;
    const int32_t hp_before = g->shrines[0].hp;
    const EntityId redirected =
        game_debug_spawn_projectile(g, PROJ_ARROW, sx - 200.0f, sy, 250.0f, 0.0f);
    for (int t = 0;
         t < 20 && ecs_is_alive(&g->ecs, redirected) && !game_proj(g, redirected)->deflected; ++t) {
        const TransformComp *rtr = game_transform(g, redirected);
        fluid_splat(&g->fluid, rtr->x, rtr->y, 5.0f, 0.0f, -20.0f, k_ink);
        projectiles_step(g);
        ecs_flush_destroy(&g->ecs);
    }
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, redirected) && game_proj(g, redirected)->deflected);
    TEST_ASSERT_EQUAL_INT32(hp_before, g->shrines[0].hp);

    /* 4. A straight headwind in ink (~80 px/s) slowing an already-wide arrow (40 px off center)
     *    without turning it must NOT latch fluid_pushed or flip it friendly as it passes beside the
     *    shrine in clear air. */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const EntityId wide =
        game_debug_spawn_projectile(g, PROJ_ARROW, sx - 160.0f, sy - 40.0f, 250.0f, 0.0f);
    fluid_splat(&g->fluid, sx - 160.0f, sy - 40.0f, 4.0f, -10.0f, 0.0f, k_ink);
    projectiles_step(g);
    TEST_ASSERT_FALSE(game_proj(g, wide)->fluid_pushed);
    fluid_reset(&g->fluid);
    for (int t = 0; t < 60 && ecs_is_alive(&g->ecs, wide); ++t) {
        projectiles_step(g);
        ecs_flush_destroy(&g->ecs);
    }
    if (ecs_is_alive(&g->ecs, wide)) {
        TEST_ASSERT_FALSE(game_proj(g, wide)->deflected);
    }

    /* 5. A latched Homing Ofuda just outside 32 px whose pending 90 deg/s homing turn bends it
     *    onto a collision course must stay hostile and hit the shrine instead of flipping friendly.
     */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    g->shrines[0].invuln_t = 0.0f;
    const int32_t hp_ofuda = g->shrines[0].hp;
    const EntityId ofuda =
        game_debug_spawn_projectile(g, PROJ_HOMING_OFUDA, sx - 32.3f, sy, 36.0f, 297.8f);
    game_proj_mut(g, ofuda)->fluid_pushed = true;
    for (int t = 0; t < 6 && g->shrines[0].hp == hp_ofuda; ++t) {
        projectiles_step(g);
        ecs_flush_destroy(&g->ecs);
    }
    TEST_ASSERT_EQUAL_INT32(hp_ofuda - 1, g->shrines[0].hp);

    game_destroy(g);
}

static void test_shadow_dasher_resists_weak_residual_flow_mid_dash_and_yields_to_strong_flow(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 0, 0);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;

    /* Weak residual flow (~135 px/s, below dash knock threshold 220) must not abort an active dash,
     * so a dasher launched from near max range (270px) still pierces through to hit the shrine. */
    const EntityId dasher = game_debug_spawn_enemy(g, ENEMY_SHADOW_DASHER, sx + 270.0f, sy);
    EnemyComp *en = game_enemy_mut(g, dasher);
    en->ai_state = 2;
    en->fire_cd = 0.72f;
    game_transform_mut(g, dasher)->facing = 3.14159265f;
    game_velocity_mut(g, dasher)->vx = -420.0f;
    game_velocity_mut(g, dasher)->vy = 0.0f;
    fluid_splat(&g->fluid, sx + 180.0f, sy, 6.0f, 0.0f, 17.0f, NULL);

    const int32_t hp0 = g->shrines[0].hp;
    for (int t = 0; t < 50 && g->shrines[0].hp == hp0; ++t) {
        step_ai_and_physics(g, 1);
    }
    TEST_ASSERT_EQUAL_INT32(hp0 - 1, g->shrines[0].hp);

    /* Strong deliberate cross-flow (> 220 px/s) cancels the dash, strips inward lunge momentum,
     * and prevents the dasher from coasting into the shrine through the full knockback window. */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    g->shrines[0].invuln_t = 0.0f;
    const int32_t hp_blocked = g->shrines[0].hp;
    const EntityId blocked = game_debug_spawn_enemy(g, ENEMY_SHADOW_DASHER, sx + 200.0f, sy);
    EnemyComp *ben = game_enemy_mut(g, blocked);
    ben->ai_state = 2;
    ben->fire_cd = 0.72f;
    game_transform_mut(g, blocked)->facing = 3.14159265f;
    game_velocity_mut(g, blocked)->vx = -420.0f;
    fluid_splat(&g->fluid, sx + 200.0f, sy, 6.0f, 0.0f, -32.0f, NULL);
    step_ai_and_physics(g, 1);
    TEST_ASSERT_EQUAL_INT32(0, ben->ai_state);
    TEST_ASSERT_TRUE(game_status(g, blocked)->knockback_t >= 0.85f);
    TEST_ASSERT_TRUE(game_velocity(g, blocked)->vx > -50.0f);
    fluid_reset(&g->fluid);
    step_ai_and_physics(g, 55);
    TEST_ASSERT_EQUAL_INT32(hp_blocked, g->shrines[0].hp);

    game_destroy(g);
}

static void test_iron_diver_armor_dive_landing_trap_gale_parry_and_elemental_shatter(void)
{
    const EnemyDef *def = enemy_def_get(ENEMY_IRON_DIVER);
    TEST_ASSERT_NOT_NULL(def);
    TEST_ASSERT_EQUAL_INT32(110, def->base_hp);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 22.0f, def->radius);
    TEST_ASSERT_EQUAL_INT(MASS_HEAVY, def->mass_tier);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.12f, def->fluid_coupling);
    TEST_ASSERT_FALSE(game_is_boss_enemy(ENEMY_IRON_DIVER));
    TEST_ASSERT_FALSE(game_is_boss_part(ENEMY_IRON_DIVER));

    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* 1. Armored Iron Diver resists wind flow and reduces plain physical damage by -45%. */
    start_act_wave(g, 1, 2);
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    const EntityId diver = game_debug_spawn_enemy(g, ENEMY_IRON_DIVER, sx + 220.0f, sy);
    EnemyComp *en = game_enemy_mut(g, diver);
    TEST_ASSERT_FALSE(iron_diver_is_armor_broken(en));
    en->fire_cd = 99.0f;
    for (int k = 0; k < 4; ++k) {
        fluid_splat(&g->fluid, sx + 220.0f, sy, 5.0f, 0.0f, 32.0f, NULL);
    }
    enemies_ai_step(g);
    TEST_ASSERT_TRUE(fabsf(game_velocity(g, diver)->vy) < 12.0f);
    const int32_t dealt_armored = combat_apply_damage(g, diver, 20, DMG_PHYSICAL, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(11, dealt_armored);

    /* 2. Uncountered leap dives fluid-free into the shrine for 2 damage and enters recovery. */
    fluid_reset(&g->fluid);
    en->fire_cd = 0.0f;
    step_ai_and_physics(g, 1);
    TEST_ASSERT_EQUAL_INT32(1, en->ai_state);
    TEST_ASSERT_TRUE(hypotf(en->target_x - sx, en->target_y - sy) < 42.0f);
    for (int t = 0; t < 50 && en->ai_state == 1; ++t) {
        step_ai_and_physics(g, 1);
    }
    TEST_ASSERT_EQUAL_INT32(2, en->ai_state);
    TEST_ASSERT_TRUE(iron_diver_is_airborne(en));

    const int32_t hp_before = g->shrines[0].hp;
    for (int t = 0; t < 35 && en->ai_state == 2; ++t) {
        step_ai_and_physics(g, 1);
    }
    TEST_ASSERT_EQUAL_INT32(hp_before - 2, g->shrines[0].hp);
    TEST_ASSERT_EQUAL_INT32(3, en->ai_state);
    TEST_ASSERT_TRUE(iron_diver_can_gale_parry(en));

    /* 3. Counterplay #1: laying Fire on the landing ring shatters armor, stuns, deals 35 dmg,
     *    and completely prevents shrine damage on touchdown. */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    g->shrines[0].invuln_t = 0.0f;
    const EntityId trapped = game_debug_spawn_enemy(g, ENEMY_IRON_DIVER, sx + 210.0f, sy);
    EnemyComp *ten = game_enemy_mut(g, trapped);
    ten->fire_cd = 0.0f;
    step_ai_and_physics(g, 1);
    TEST_ASSERT_EQUAL_INT32(1, ten->ai_state);
    static const float k_fire_trap[FLUID_MAX_CHANNELS] = {0.0f, 1.2f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, ten->target_x, ten->target_y, 5.0f, 0.0f, 0.0f, k_fire_trap);
    const int32_t shrine_hp_trap = g->shrines[0].hp;
    const int32_t diver_hp_trap = game_health(g, trapped)->hp;
    for (int t = 0; t < 90 && !iron_diver_is_armor_broken(ten); ++t) {
        step_ai_and_physics(g, 1);
    }
    TEST_ASSERT_TRUE(iron_diver_is_armor_broken(ten));
    TEST_ASSERT_EQUAL_INT32(shrine_hp_trap, g->shrines[0].hp);
    TEST_ASSERT_TRUE(game_status(g, trapped)->stun_t >= 1.2f);
    TEST_ASSERT_EQUAL_INT32(diver_hp_trap - 35, game_health(g, trapped)->hp);

    /* 3b. Landing trap with Fire below threshold (0.34) and Storm above (0.31) on an
     *     ELITE_FIREPROOF diver must attribute the trap to Storm and deal full 35 damage. */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    g->shrines[0].invuln_t = 0.0f;
    const EntityId fp_diver = game_debug_spawn_enemy(g, ENEMY_IRON_DIVER, sx + 210.0f, sy);
    enemy_apply_elite(g, fp_diver, ELITE_FIREPROOF);
    EnemyComp *fpen = game_enemy_mut(g, fp_diver);
    fpen->ai_state = 2;
    fpen->fire_cd = INK_FIXED_DT * 0.5f;
    fpen->target_x = sx + 24.0f;
    fpen->target_y = sy;
    game_transform_mut(g, fp_diver)->x = sx + 32.0f;
    game_transform_mut(g, fp_diver)->y = sy;
    /* Splat a smooth patch so bilinear sample lands strictly at Fire ~0.34 (< 0.35) and Storm
     * ~0.32 (> 0.30) with raw Fire > Storm. */
    static const float k_storm_only_trap[FLUID_MAX_CHANNELS] = {0.0f, 0.345f, 0.330f, 0.0f};
    fluid_splat(&g->fluid, fpen->target_x, fpen->target_y, 5.0f, 0.0f, 0.0f, k_storm_only_trap);
    float check_dye[FLUID_MAX_CHANNELS] = {0};
    fluid_sample(&g->fluid, fpen->target_x, fpen->target_y, NULL, NULL, check_dye);
    TEST_ASSERT_TRUE(check_dye[1] < 0.35f && check_dye[2] > 0.30f && check_dye[1] > check_dye[2]);
    const int32_t fp_hp0 = game_health(g, fp_diver)->hp;
    const int32_t fp_shrine0 = g->shrines[0].hp;
    step_ai_and_physics(g, 1);
    TEST_ASSERT_TRUE(iron_diver_is_armor_broken(fpen));
    TEST_ASSERT_EQUAL_INT32(fp_shrine0, g->shrines[0].hp);
    TEST_ASSERT_EQUAL_INT32(fp_hp0 - 35, game_health(g, fp_diver)->hp);

    /* 4. Counterplay #2: Gale parry during leap windup shatters armor, lightens mass to Medium,
     *    flings the diver, and a wall slam deals lethal 112 damage (80 x 1.4). */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    const EntityId parried = game_debug_spawn_enemy(g, ENEMY_IRON_DIVER, 130.0f, sy);
    EnemyComp *pen = game_enemy_mut(g, parried);
    pen->ai_state = 1;
    pen->fire_cd = 0.40f;
    pen->windup = 0.45f;
    player_skills_cast_free_gale(g, 210.0f, sy, -1.0f, 0.0f);
    TEST_ASSERT_TRUE(iron_diver_is_armor_broken(pen));
    TEST_ASSERT_EQUAL_INT(MASS_MEDIUM, game_velocity(g, parried)->mass_tier);
    TEST_ASSERT_TRUE(game_velocity(g, parried)->vx < -300.0f);
    for (int t = 0;
         t < 20 && ecs_is_alive(&g->ecs, parried) && !game_transform(g, parried)->dissolving; ++t) {
        combat_physics_and_slams_step(g);
    }
    TEST_ASSERT_TRUE(!ecs_is_alive(&g->ecs, parried) || game_transform(g, parried)->dissolving);

    /* 4b. Late airborne Gale parry just before touchdown (dist 26 px inside shrine contact_r 42)
     *     grounds the diver safely outside shrine contact and leaves shrine HP untouched. */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    g->shrines[0].invuln_t = 0.0f;
    const int32_t late_shrine0 = g->shrines[0].hp;
    const EntityId late_diver = game_debug_spawn_enemy(g, ENEMY_IRON_DIVER, sx + 26.0f, sy);
    EnemyComp *len = game_enemy_mut(g, late_diver);
    len->ai_state = 2;
    len->fire_cd = 0.03f;
    len->target_x = sx + 24.0f;
    len->target_y = sy;
    game_velocity_mut(g, late_diver)->vx = -500.0f;
    game_velocity_mut(g, late_diver)->vy = 0.0f;
    player_skills_cast_free_gale(g, sx - 20.0f, sy, 1.0f, 0.0f);
    TEST_ASSERT_TRUE(iron_diver_is_armor_broken(len));
    step_ai_and_physics(g, 15);
    TEST_ASSERT_EQUAL_INT32(late_shrine0, g->shrines[0].hp);

    /* 5. Counterplay #3: burning deflected shot hits airborne body at visual lift height, shatters
     *    armor once (without double-refresh on a second shot), and unlocks x1.4 follow-up dmg. */
    clear_enemies_and_projs(g);
    fluid_reset(&g->fluid);
    g->shrines[0].invuln_t = 0.0f;
    const int32_t air_shrine0 = g->shrines[0].hp;
    const EntityId burned = game_debug_spawn_enemy(g, ENEMY_IRON_DIVER, sx + 26.0f, sy);
    EnemyComp *ben = game_enemy_mut(g, burned);
    ben->ai_state = 2;
    ben->fire_cd = 0.21f; /* Peak of dive arc (~58 px visual lift). */
    ben->target_x = sx + 24.0f;
    ben->target_y = sy;
    const float lift = iron_diver_visual_lift_px(ben);
    TEST_ASSERT_TRUE(lift > 50.0f);
    const EntityId shot =
        game_debug_spawn_projectile(g, PROJ_FIREBALL, sx + 26.0f, sy - lift, 320.0f, 0.0f);
    game_proj_mut(g, shot)->deflected = true;
    game_proj_mut(g, shot)->burning = true;
    projectiles_step(g);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, burned));
    TEST_ASSERT_TRUE(iron_diver_is_armor_broken(ben));
    step_ai_and_physics(g, 10);
    TEST_ASSERT_EQUAL_INT32(air_shrine0, g->shrines[0].hp);

    /* Second elemental deflect while already armor-broken must not refresh break timer or stun. */
    ben->absorbed_ink = 1.0f;
    game_status_mut(g, burned)->stun_t = 0.0f;
    const TransformComp *btr = game_transform(g, burned);
    const EntityId shot2 =
        game_debug_spawn_projectile(g, PROJ_STORM_ORB, btr->x, btr->y, 320.0f, 0.0f);
    game_proj_mut(g, shot2)->deflected = true;
    projectiles_step(g);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, burned));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.0f, ben->absorbed_ink);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, game_status(g, burned)->stun_t);

    const int32_t dealt_broken = combat_apply_damage(g, burned, 20, DMG_PHYSICAL, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(28, dealt_broken);

    game_destroy(g);
}

static void test_iron_diver_wave_roster_caps_and_determinism(void)
{
    /* Reserved for the last wave of Act 2 onward. */
    for (int32_t w = 0; w < GAME_BOSS_WAVE_INDEX; ++w) {
        TEST_ASSERT_FALSE(script_uses(0, w, ENEMY_IRON_DIVER));
    }
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    start_act_wave(g, 1, 2);
    TEST_ASSERT_EQUAL_INT32(1, count_alive_def(g, ENEMY_IRON_DIVER));
    TEST_ASSERT_TRUE((g->internal.seen_enemies_mask & (UINT32_C(1) << ENEMY_IRON_DIVER)) != 0u);
    TEST_ASSERT_EQUAL_INT32(1, peak_alive_while_building(g, ENEMY_IRON_DIVER, 40));
    start_act_wave(g, 2, 2);
    TEST_ASSERT_EQUAL_INT32(1, count_alive_def(g, ENEMY_IRON_DIVER));
    TEST_ASSERT_EQUAL_INT32(2, peak_alive_while_building(g, ENEMY_IRON_DIVER, 40));
    game_destroy(g);

    /* Determinism check with Act 2 Wave 3 (Iron Diver + buffed Shadow Dasher + strict deflect). */
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_EMBER, UINT64_C(0x10d1e));
    GameState *a = game_create(&cfg);
    GameState *b = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(b);
    start_act_wave(a, 1, 2);
    start_act_wave(b, 1, 2);
    for (int t = 0; t < 420 && a->phase == RUN_PHASE_PLAYING; ++t) {
        if (a->shrines[0].hp <= 2) {
            a->shrines[0].hp = a->shrines[0].max_hp;
            b->shrines[0].hp = b->shrines[0].max_hp;
        }
        const BrushInput in = game_autoplay_input(a);
        const GameCommand cmd = game_autoplay_command(a);
        game_step(a, &in, &cmd);
        game_step(b, &in, &cmd);
        TEST_ASSERT_EQUAL_HEX64(game_hash(a), game_hash(b));
    }
    game_destroy(b);
    game_destroy(a);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_three_acts_boss_relic_and_transitions);
    RUN_TEST(test_boss_relic_fallback_advances_act);
    RUN_TEST(test_act2_and_act3_terrain_solid_invariants);
    RUN_TEST(test_act3_spirit_pillar_and_mountain_wind);
    RUN_TEST(test_new_normal_enemies_and_projectiles);
    RUN_TEST(test_elite_mutations_and_summoned_exclusion);
    RUN_TEST(test_boss_nue_and_boss_ryu);
    RUN_TEST(test_ofuda_fox_barrier_homing_and_act3_roster);
    RUN_TEST(test_endless_loop_scaling_all_six_items);
    RUN_TEST(test_wave_quotas_ramp_across_waves_and_acts);
    RUN_TEST(test_tengu_phase2_transition_preserves_telegraph_warning);
    RUN_TEST(test_nue_threshold_invuln_freezes_warned_stop_and_phase2_overlaps_two_trails);
    RUN_TEST(test_bounce_orb_reflects_off_torii_west_face_near_corner);
    RUN_TEST(test_ryu_coil_orbits_full_shrine_ring_below_y510);
    RUN_TEST(test_tengu_patrol_oscillator_wraps_smoothly_both_sides_of_shrine);
    RUN_TEST(test_a_held_first_fan_still_leaves_room_for_the_second);
    RUN_TEST(test_nue_stopped_telegraph_patterns_and_phase_transition);
    RUN_TEST(test_ryu_breath_in_spirit_pillar_spawns_all_six_shots_outside_solid);
    RUN_TEST(test_tengu_volley_spawns_after_gust_ends_and_is_not_tailwind_boosted);
    RUN_TEST(test_tengu_gust_leaves_a_calm_zone_around_the_shrine);
    RUN_TEST(test_single_brush_stroke_deflects_tengu_volley_before_shrine);
    RUN_TEST(test_tengu_returned_shots_build_stagger_into_a_2_8s_break);
    RUN_TEST(test_tengu_phase_transition_ends_break_and_cancels_queued_volley);
    RUN_TEST(test_tengu_break_cancels_active_reverse_vortex);
    RUN_TEST(test_boss_stagger_threshold_scales_with_endless_loop_and_caps);
    RUN_TEST(test_nue_grounded_window_is_2_2s_with_1_6s_endless_floor);
    RUN_TEST(test_nue_grounded_wall_slam_deals_110_stuns_1_6s_and_breaks_cancelling_windup);
    RUN_TEST(test_nue_ink_linked_storm_zap_extends_grounded_window_by_0_4s_up_to_0_8s);
    RUN_TEST(test_ryu_shielded_head_pings_ward_at_most_every_0_5s_and_shot_passes_through);
    RUN_TEST(test_ryu_orb_break_flinches_1_8s_pausing_volleys_and_last_orb_awakens_instead);
    RUN_TEST(test_ryu_stagger_break_cancels_dragon_coil_and_cataclysm_totals_x2_5_in_ascension);
    RUN_TEST(test_ryu_flinch_clears_surviving_orb_gale_and_cancels_pending_lightning_strikes);
    RUN_TEST(test_nue_wall_slam_during_invuln_bounces_without_stun_slam_event_or_hitstop);
    RUN_TEST(test_ryu_awakening_break_cataclysm_gets_full_x1_5_while_ascension_gets_x2_5);
    RUN_TEST(test_tengu_no_cheat_fairness_deflects_volleys_and_triggers_stance_break);
    RUN_TEST(test_tengu_no_cheat_fairness_clears_tengu_with_single_ultimate);
    RUN_TEST(test_tengu_controlled_brush_deflected_volleys_trigger_stance_break);
    RUN_TEST(test_enemy_launch_events_regular_ecs_full_and_non_launch_paths);
    RUN_TEST(test_boss_telegraph_and_volley_events_for_tengu_nue_and_ryu);
    RUN_TEST(test_event_queue_optional_eviction_and_determinism_hash);
    RUN_TEST(test_cataclysm_within_blast_radius_adds_ryu_stagger_once);
    RUN_TEST(test_ryu_awakening_clears_pending_lightning_and_ascension_clears_coil);
    RUN_TEST(test_same_tick_phase_transition_strips_stale_boss_telegraph);
    RUN_TEST(test_deflected_projectile_skips_invulnerable_boss_for_vulnerable_target);
    RUN_TEST(test_vortex_clash_counters_tengu_and_ryu_with_refund_stagger_and_hitstop);
    RUN_TEST(test_break_jackpot_grants_hitstop_and_3s_surge_and_elemental_deflect_stagger);
    RUN_TEST(test_tengu_feather_core_spawn_player_activation_and_timeout);
    RUN_TEST(test_nue_stagger_break_night_cry_diagonal_orbs_and_thunder_pin_stagger);
    RUN_TEST(test_ryu_orb_resonance_dragon_vein_sky_strikes_and_lightning_rod_counter);
    RUN_TEST(test_endless_attack_move_scaling_elite_dual_fan_and_intruder_dual_bosses);
    RUN_TEST(test_nue_stance_break_during_dash_telegraph_and_dash_grounds_and_recovers);
    RUN_TEST(test_ryu_pending_lightning_cleared_on_stance_break_and_ascension);
    RUN_TEST(test_cyclone_hitting_feather_and_vortex_prioritizes_vortex_clash);
    RUN_TEST(test_nue_night_cry_orbs_ignore_static_ink_but_deflect_on_player_action);
    RUN_TEST(test_tengu_feather_ignores_nearby_escort_and_avoids_act2_solids);
    RUN_TEST(test_bosses_hold_their_fire_when_too_close_to_the_shrine);
    RUN_TEST(test_dual_boss_event_isolation_and_ryu_vein_tail_invuln_filter);
    RUN_TEST(test_ofuda_fox_endless_move_speed_and_feather_counter_event_ecs_full);
    RUN_TEST(test_lightning_strike_is_primed_boundaries_solids_and_nonfinite);
    RUN_TEST(test_archer_every_third_shot_becomes_charged_fan_from_act2);
    RUN_TEST(test_charged_shots_use_a_longer_readable_windup);
    RUN_TEST(test_lanterns_fire_twin_elemental_spread_from_act2);
    RUN_TEST(test_kamaitachi_twin_sickles_every_third_attack_and_every_second_as_elite);
    RUN_TEST(test_ofuda_fox_alternates_single_and_flanking_twin_homing_pair);
    RUN_TEST(test_stone_oni_quake_charge_telegraphs_stomps_and_rushes_the_shrine);
    RUN_TEST(test_stone_oni_quake_is_interrupted_by_knockback_and_stun);
    RUN_TEST(test_shadow_dasher_def_weaves_crouches_and_dashes_into_shrine);
    RUN_TEST(test_shadow_dasher_is_flung_by_brush_flow_and_one_shot_by_wall_slam);
    RUN_TEST(test_shadow_dasher_debuts_in_act1_wave3_and_respects_its_cap);
    RUN_TEST(test_autoplay_hunts_shadow_dasher_as_slam_target);
    RUN_TEST(test_upgraded_attacks_and_dasher_stay_deterministic);
    RUN_TEST(test_charged_volleys_threaten_shrine_and_match_preview_angles);
    RUN_TEST(test_endless_charged_cooldown_preserves_full_windup_duration);
    RUN_TEST(test_oblique_solid_pillar_hit_cancels_oni_charge_and_dasher_dash);
    RUN_TEST(test_stunned_shadow_dasher_brakes_before_shrine_while_knockback_still_flings);
    RUN_TEST(test_projectile_deflection_rejects_faint_graze_and_collision_course);
    RUN_TEST(test_shadow_dasher_resists_weak_residual_flow_mid_dash_and_yields_to_strong_flow);
    RUN_TEST(test_iron_diver_armor_dive_landing_trap_gale_parry_and_elemental_shatter);
    RUN_TEST(test_iron_diver_wave_roster_caps_and_determinism);
    return UNITY_END();
}
