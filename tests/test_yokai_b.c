#include "combat/damage.h"
#include "core.h"
#include "enemies/enemy_defs.h"
#include "enemies/projectiles.h"
#include "game.h"
#include "test_shard.h"
#include "unity.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define WALL_BURROW 0
#define WALL_TELEGRAPH 1
#define WALL_RAISED 2

static const float k_shrine_x = 640.0f;
static const float k_shrine_y = 360.0f;

static GameState *g_game;

void setUp(void) { g_game = NULL; }

void tearDown(void)
{
    game_destroy(g_game);
    g_game = NULL;
}

/* An act in play with the arena emptied, so only what a test spawns can act. */
static GameState *empty_arena(int32_t act)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(4242));
    GameState *g = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(g);
    g_game = g;
    game_debug_start_act(g, act);
    for (int i = 0; i < 200 && g->phase != RUN_PHASE_PLAYING; ++i) {
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_PLAYING, g->phase);
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && ecs_has_mask(&g->ecs, id, COMP_ENEMY)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);
    fluid_reset(&g->fluid);
    g->internal.spawn_cd = 1.0e6f;
    g->internal.wind_timer = 1.0e6f;
    g->run.wave_quota = 10000;
    return g;
}

static void step_n(GameState *g, int n)
{
    for (int i = 0; i < n; ++i) {
        game_step(g, NULL, NULL);
    }
}

static const GameEvent *find_event(const GameState *g, GameEventType type)
{
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == type) {
            return &g->events[i];
        }
    }
    return NULL;
}

static bool step_until_event(GameState *g, GameEventType type, int max_steps, GameEvent *out)
{
    for (int i = 0; i < max_steps; ++i) {
        game_step(g, NULL, NULL);
        const GameEvent *ev = find_event(g, type);
        if (ev != NULL) {
            *out = *ev;
            return true;
        }
    }
    return false;
}

static void gale_at(GameState *g, EntityId target, float dx, float dy)
{
    const TransformComp *tr = game_transform(g, target);
    TEST_ASSERT_NOT_NULL(tr);
    const float ox = tr->x - dx * 60.0f;
    const float oy = tr->y - dy * 60.0f;
    g->player.aim_x = dx;
    g->player.aim_y = dy;
    g->player.gale_charges = 1;
    g->player.ink = g->player.ink_max;
    const BrushInput in = {.mx = ox, .my = oy, .pmx = ox, .pmy = oy, .gale = true};
    game_step(g, &in, NULL);
}

static EntityId flung_layer(const GameState *g)
{
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const GimmickComp *gim = game_gimmick(g, id);
        if (id.index != ECS_INVALID_INDEX && gim != NULL &&
            gim->kind == (int32_t)GIMMICK_DARUMA_LAYER) {
            return id;
        }
    }
    return (EntityId){ECS_INVALID_INDEX, 0};
}

static int32_t hp_of(const GameState *g, EntityId id)
{
    const HealthComp *hp = game_health(g, id);
    return hp != NULL && ecs_is_alive(&g->ecs, id) ? hp->hp : 0;
}

/* Spawning yokai spill ink that marks them; damage checks need the unmarked baseline. */
static void wash_off(GameState *g, EntityId id)
{
    fluid_reset(&g->fluid);
    game_status_mut(g, id)->ink_mark_t = 0.0f;
}

static EntityId shoot(GameState *g, float x, float y, float vx, float vy)
{
    const EntityId id = projectiles_spawn(g, PROJ_ARROW, x, y, vx, vy);
    ProjComp *proj = game_proj_mut(g, id);
    TEST_ASSERT_NOT_NULL(proj);
    proj->deflected = true;
    return id;
}

/* --- 達磨 ---------------------------------------------------------------------------------- */

static void test_gale_knocks_out_the_lowest_layer_along_the_blow(void)
{
    GameState *g = empty_arena(0);
    const EntityId d = enemy_spawn(g, ENEMY_DARUMA, 300.0f, 200.0f);
    step_n(g, 30);
    const float x0 = game_transform(g, d)->x;
    const float y0 = game_transform(g, d)->y;
    TEST_ASSERT_EQUAL_INT32(3, daruma_layers_left(game_enemy(g, d)));

    gale_at(g, d, 0.0f, 1.0f);
    const GameEvent *pop = find_event(g, EV_LAYER_POP);
    TEST_ASSERT_NOT_NULL(pop);
    TEST_ASSERT_EQUAL_INT32(2, pop->value);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.0f, pop->x2);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 1.0f, pop->y2);
    TEST_ASSERT_EQUAL_INT32(2, daruma_layers_left(game_enemy(g, d)));

    const EntityId layer = flung_layer(g);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, layer.index);
    step_n(g, 12);
    TEST_ASSERT_GREATER_THAN_FLOAT(y0 + 40.0f, game_transform(g, layer)->y);
    /* The body drops in place and rolls on instead of being carried off. */
    TEST_ASSERT_FLOAT_WITHIN(16.0f, x0, game_transform(g, d)->x);
    TEST_ASSERT_FLOAT_WITHIN(16.0f, y0, game_transform(g, d)->y);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, game_status(g, d)->knockback_t);
}

static int32_t archer_loss_when_blown(float dx, float dy, bool right_archer)
{
    GameState *g = empty_arena(0);
    const EntityId d = enemy_spawn(g, ENEMY_DARUMA, 400.0f, 200.0f);
    const EntityId right = enemy_spawn(g, ENEMY_STONE_ONI, 640.0f, 200.0f);
    const EntityId below = enemy_spawn(g, ENEMY_STONE_ONI, 400.0f, 440.0f);
    const EntityId watched = right_archer ? right : below;
    const int32_t before = hp_of(g, watched);
    gale_at(g, d, dx, dy);
    step_n(g, 40);
    const int32_t loss = before - hp_of(g, watched);
    game_destroy(g);
    g_game = NULL;
    return loss;
}

static void test_the_aim_decides_who_the_layer_hits(void)
{
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(60, archer_loss_when_blown(1.0f, 0.0f, true));
    TEST_ASSERT_EQUAL_INT32(0, archer_loss_when_blown(1.0f, 0.0f, false));
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(60, archer_loss_when_blown(0.0f, 1.0f, false));
    TEST_ASSERT_EQUAL_INT32(0, archer_loss_when_blown(0.0f, 1.0f, true));
}

static void test_a_layer_never_strikes_a_foe_behind_a_gate_post(void)
{
    /* The upper post of the left gate spans x 376..392, y 320..336. */
    GameState *g = empty_arena(1);
    const EntityId d = enemy_spawn(g, ENEMY_DARUMA, 250.0f, 328.0f);
    const EntityId hidden = enemy_spawn(g, ENEMY_LANTERN_STORM, 412.0f, 328.0f);
    game_enemy_mut(g, hidden)->fire_cd = 100.0f;
    game_health_mut(g, hidden)->hp = 500;
    gale_at(g, d, 1.0f, 0.0f);
    for (int i = 0; i < 40; ++i) {
        fluid_reset(&g->fluid);
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_EQUAL_UINT32(ECS_INVALID_INDEX, flung_layer(g).index);
    TEST_ASSERT_EQUAL_INT32(500, hp_of(g, hidden));
}

static void test_a_layer_passes_through_one_enemy_and_stops_in_the_second(void)
{
    GameState *g = empty_arena(0);
    const EntityId d = enemy_spawn(g, ENEMY_DARUMA, 250.0f, 180.0f);
    EntityId row[3];
    for (int i = 0; i < 3; ++i) {
        row[i] = enemy_spawn(g, ENEMY_LANTERN_STORM, 400.0f + 110.0f * (float)i, 180.0f);
        game_enemy_mut(g, row[i])->fire_cd = 100.0f;
        game_health_mut(g, row[i])->hp = 500;
    }
    gale_at(g, d, 1.0f, 0.0f);
    step_n(g, 60);
    TEST_ASSERT_LESS_THAN_INT32(500, hp_of(g, row[0]));
    TEST_ASSERT_LESS_THAN_INT32(500, hp_of(g, row[1]));
    TEST_ASSERT_EQUAL_INT32(500, hp_of(g, row[2]));
}

static void test_a_layer_knocks_the_next_daruma_apart(void)
{
    GameState *g = empty_arena(0);
    const EntityId a = enemy_spawn(g, ENEMY_DARUMA, 250.0f, 180.0f);
    const EntityId b = enemy_spawn(g, ENEMY_DARUMA, 560.0f, 180.0f);
    gale_at(g, a, 1.0f, 0.0f);
    step_n(g, 45);
    TEST_ASSERT_EQUAL_INT32(2, daruma_layers_left(game_enemy(g, a)));
    TEST_ASSERT_EQUAL_INT32(2, daruma_layers_left(game_enemy(g, b)));
}

static void test_a_body_thrown_into_a_daruma_pops_a_layer_but_a_shot_does_not(void)
{
    GameState *g = empty_arena(0);
    const EntityId d = enemy_spawn(g, ENEMY_DARUMA, 300.0f, 200.0f);
    TEST_ASSERT_GREATER_THAN_INT32(
        0, combat_apply_damage(g, d, 20, DMG_PHYSICAL | DMG_DEFLECTED, 480.0f, 0.0f));
    TEST_ASSERT_EQUAL_INT32(3, daruma_layers_left(game_enemy(g, d)));
    TEST_ASSERT_NOT_NULL(find_event(g, EV_ENEMY_GUARD));
    (void)combat_apply_damage(g, d, 40, DMG_PHYSICAL, 400.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(2, daruma_layers_left(game_enemy(g, d)));
}

static void test_layers_pad_damage_and_the_bare_face_is_fragile(void)
{
    static const int32_t k_expected[4] = {60, 30, 24, 20};
    for (int32_t layers = 0; layers <= 3; ++layers) {
        GameState *g = empty_arena(0);
        const EntityId d = enemy_spawn(g, ENEMY_DARUMA, 300.0f, 200.0f);
        game_enemy_mut(g, d)->ai_state = layers;
        game_step(g, NULL, NULL);
        TEST_ASSERT_EQUAL_INT(layers > 0 ? MASS_HEAVY : MASS_LIGHT, game_velocity(g, d)->mass_tier);
        wash_off(g, d);
        TEST_ASSERT_EQUAL_INT32(k_expected[layers],
                                combat_apply_damage(g, d, 40, DMG_PHYSICAL | DMG_DEFLECTED, 0, 0));
        TEST_ASSERT_GREATER_THAN_INT32(0, combat_apply_damage(g, d, 1, DMG_STORM, 0, 0));
        game_destroy(g);
        g_game = NULL;
    }
}

static void test_the_bare_face_dies_against_a_wall_and_a_rigid_elite_does_not(void)
{
    for (int rigid = 0; rigid < 2; ++rigid) {
        GameState *g = empty_arena(0);
        const EntityId d = enemy_spawn(g, ENEMY_DARUMA, 200.0f, 360.0f);
        if (rigid != 0) {
            enemy_apply_elite(g, d, ELITE_RIGID);
        }
        game_enemy_mut(g, d)->ai_state = 0;
        game_step(g, NULL, NULL);
        gale_at(g, d, -1.0f, 0.0f);
        step_n(g, 60);
        TEST_ASSERT_EQUAL(rigid != 0, ecs_is_alive(&g->ecs, d));
        game_destroy(g);
        g_game = NULL;
    }
}

static void test_daruma_shrine_damage_depends_on_its_stack(void)
{
    for (int32_t layers = 0; layers <= 3; layers += 3) {
        GameState *g = empty_arena(0);
        const EntityId d = enemy_spawn(g, ENEMY_DARUMA, k_shrine_x + 60.0f, k_shrine_y);
        game_enemy_mut(g, d)->ai_state = layers;
        const int32_t before = g->shrines[0].hp;
        GameEvent hit;
        TEST_ASSERT_TRUE(step_until_event(g, EV_SHRINE_HIT, 120, &hit));
        TEST_ASSERT_EQUAL_INT32(layers > 0 ? 2 : 1, before - g->shrines[0].hp);
        game_step(g, NULL, NULL);
        const float d1 = game_transform(g, d)->x - k_shrine_x;
        step_n(g, 20);
        TEST_ASSERT_GREATER_THAN_FLOAT(d1, game_transform(g, d)->x - k_shrine_x);
        game_destroy(g);
        g_game = NULL;
    }
}

static void test_flung_layers_catch_fire_and_vanish_with_the_wave(void)
{
    GameState *g = empty_arena(0);
    const EntityId d = enemy_spawn(g, ENEMY_DARUMA, 300.0f, 200.0f);
    static const float k_fire[FLUID_MAX_CHANNELS] = {0.0f, 1.0f, 0.0f, 0.0f};
    gale_at(g, d, 1.0f, 0.0f);
    for (int i = 0; i < 20; ++i) {
        fluid_splat(&g->fluid, 420.0f, 200.0f, 6.0f, 0.0f, 0.0f, k_fire);
        game_step(g, NULL, NULL);
    }
    const EntityId layer = flung_layer(g);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, layer.index);
    TEST_ASSERT_EQUAL_INT32(GIMMICK_ELEM_FIRE, game_gimmick(g, layer)->elem_kind);
    game_debug_force_wave_clear(g);
    step_n(g, 4);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_WAVE_AFTERMATH, g->phase);
    TEST_ASSERT_EQUAL_UINT32(ECS_INVALID_INDEX, flung_layer(g).index);
}

/* --- 雲外鏡 -------------------------------------------------------------------------------- */

static EntityId still_mirror(GameState *g, float x, float y, float facing)
{
    const EntityId m = enemy_spawn(g, ENEMY_MIRROR, x, y);
    game_transform_mut(g, m)->facing = facing;
    return m;
}

static void test_the_glass_throws_a_returned_shot_back_as_a_plain_hostile_one(void)
{
    GameState *g = empty_arena(0);
    const EntityId m = still_mirror(g, 900.0f, k_shrine_y, 3.14159265f);
    const EntityId shot = shoot(g, 820.0f, k_shrine_y, 480.0f, 0.0f);
    ProjComp *proj = game_proj_mut(g, shot);
    proj->just = true;
    proj->blessed = true;
    proj->burning = true;
    proj->pierce = 2;
    const int32_t hp = hp_of(g, m);

    GameEvent guard;
    TEST_ASSERT_TRUE(step_until_event(g, EV_ENEMY_GUARD, 20, &guard));
    TEST_ASSERT_EQUAL_INT32(ENEMY_MIRROR, guard.value);
    TEST_ASSERT_LESS_THAN_FLOAT(-0.9f, guard.x2);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, shot));
    TEST_ASSERT_FALSE(proj->deflected || proj->just || proj->blessed || proj->burning);
    TEST_ASSERT_EQUAL_INT32(0, proj->pierce);
    TEST_ASSERT_GREATER_THAN_FLOAT(0.2f, proj->auto_deflect_grace_t);
    TEST_ASSERT_EQUAL_INT32(hp, hp_of(g, m));
    const VelocityComp *vel = game_velocity(g, shot);
    TEST_ASSERT_LESS_THAN_FLOAT(0.0f, vel->vx);
    TEST_ASSERT_LESS_OR_EQUAL_FLOAT(330.0f, hypotf(vel->vx, vel->vy));

    const int32_t shrine_hp = g->shrines[0].hp;
    GameEvent hit;
    TEST_ASSERT_TRUE(step_until_event(g, EV_SHRINE_HIT, 120, &hit));
    TEST_ASSERT_EQUAL_INT32(1, shrine_hp - g->shrines[0].hp);
}

static void test_a_thrown_back_shot_can_be_returned_again(void)
{
    GameState *g = empty_arena(0);
    (void)still_mirror(g, 900.0f, k_shrine_y, 3.14159265f);
    const EntityId shot = shoot(g, 820.0f, k_shrine_y, 480.0f, 0.0f);
    GameEvent guard;
    TEST_ASSERT_TRUE(step_until_event(g, EV_ENEMY_GUARD, 20, &guard));
    step_n(g, 10);
    gale_at(g, shot, 1.0f, 0.0f);
    TEST_ASSERT_TRUE(game_proj(g, shot)->deflected);
}

static void test_the_third_return_of_a_rally_cracks_the_glass(void)
{
    GameState *g = empty_arena(0);
    const EntityId m = still_mirror(g, 900.0f, k_shrine_y, 3.14159265f);
    const int32_t hp = hp_of(g, m);
    const EntityId shot = shoot(g, 820.0f, k_shrine_y, 480.0f, 0.0f);
    int32_t guards = 0;
    for (int i = 0; i < 400 && ecs_is_alive(&g->ecs, shot); ++i) {
        game_step(g, NULL, NULL);
        guards += find_event(g, EV_ENEMY_GUARD) != NULL ? 1 : 0;
        ProjComp *proj = game_proj_mut(g, shot);
        VelocityComp *vel = game_velocity_mut(g, shot);
        const TransformComp *mtr = game_transform(g, m);
        const TransformComp *ptr = game_transform(g, shot);
        if (proj != NULL && !proj->deflected && ptr->x < 800.0f) {
            const float dx = mtr->x - ptr->x;
            const float dy = mtr->y - ptr->y;
            const float d = hypotf(dx, dy);
            proj->deflected = true;
            vel->vx = dx / d * 480.0f;
            vel->vy = dy / d * 480.0f;
        }
    }
    TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, shot));
    TEST_ASSERT_EQUAL_INT32(2, guards);
    TEST_ASSERT_LESS_THAN_INT32(hp, hp_of(g, m));
    TEST_ASSERT_FALSE(mirror_is_clear(game_enemy(g, m)));
}

static void test_dense_ink_fogs_the_glass_for_a_while(void)
{
    GameState *g = empty_arena(0);
    const EntityId m = still_mirror(g, 900.0f, k_shrine_y, 3.14159265f);
    static const float k_ink[FLUID_MAX_CHANNELS] = {2.0f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, 900.0f, k_shrine_y, 6.0f, 0.0f, 0.0f, k_ink);
    game_step(g, NULL, NULL);
    TEST_ASSERT_FALSE(mirror_is_clear(game_enemy(g, m)));
    TEST_ASSERT_GREATER_THAN_FLOAT(3.9f, game_enemy(g, m)->absorbed_ink);

    wash_off(g, m);
    const int32_t hp = hp_of(g, m);
    (void)shoot(g, 830.0f, k_shrine_y, 480.0f, 0.0f);
    step_n(g, 12);
    TEST_ASSERT_EQUAL_INT32(40, hp - hp_of(g, m));

    step_n(g, 220);
    TEST_ASSERT_FALSE(mirror_is_clear(game_enemy(g, m)));
    step_n(g, 20);
    TEST_ASSERT_TRUE(mirror_is_clear(game_enemy(g, m)));
}

static void test_a_shot_from_behind_lands_with_a_bonus(void)
{
    GameState *g = empty_arena(0);
    const EntityId m = still_mirror(g, 900.0f, k_shrine_y, 3.14159265f);
    wash_off(g, m);
    const int32_t hp = hp_of(g, m);
    (void)shoot(g, 980.0f, k_shrine_y, -480.0f, 0.0f);
    step_n(g, 14);
    TEST_ASSERT_EQUAL_INT32(40, hp - hp_of(g, m));
}

static void test_a_gale_turns_the_back_to_the_shrine_without_hurling_the_mirror(void)
{
    GameState *g = empty_arena(0);
    const EntityId m = still_mirror(g, 900.0f, k_shrine_y, 3.14159265f);
    const int32_t hp = hp_of(g, m);
    gale_at(g, m, 1.0f, 0.0f);
    TEST_ASSERT_FALSE(mirror_is_clear(game_enemy(g, m)));
    for (int i = 0; i < 44; ++i) {
        game_step(g, NULL, NULL);
    }
    const TransformComp *tr = game_transform(g, m);
    const float to_shrine = atan2f(k_shrine_y - tr->y, k_shrine_x - tr->x);
    TEST_ASSERT_LESS_THAN_FLOAT(-0.8f, cosf(tr->facing - to_shrine));
    step_n(g, 60);
    TEST_ASSERT_EQUAL_INT32(hp, hp_of(g, m));

    float prev = tr->facing;
    for (int i = 0; i < 180; ++i) {
        game_step(g, NULL, NULL);
        const float turned = fabsf(remainderf(tr->facing - prev, 6.2831853f));
        TEST_ASSERT_LESS_OR_EQUAL_FLOAT(1.5f * INK_FIXED_DT + 1e-3f, turned);
        prev = tr->facing;
    }
    TEST_ASSERT_GREATER_THAN_FLOAT(
        0.9f, cosf(tr->facing - atan2f(k_shrine_y - tr->y, k_shrine_x - tr->x)));
}

static void test_homing_leaves_the_clear_glass_alone_and_takes_the_open_back(void)
{
    GameState *g = empty_arena(0);
    const EntityId m = still_mirror(g, 860.0f, 300.0f, 2.86f);
    const EntityId far_foe = enemy_spawn(g, ENEMY_STONE_ONI, 1100.0f, 560.0f);
    (void)far_foe;
    const EntityId shot = shoot(g, 700.0f, k_shrine_y, 300.0f, 0.0f);
    step_n(g, 3);
    TEST_ASSERT_GREATER_THAN_FLOAT(0.0f, game_velocity(g, shot)->vy);
    ecs_destroy(&g->ecs, shot);
    ecs_flush_destroy(&g->ecs);

    game_enemy_mut(g, m)->absorbed_ink = 4.0f;
    const EntityId drawn = shoot(g, 700.0f, k_shrine_y, 300.0f, 0.0f);
    step_n(g, 3);
    TEST_ASSERT_LESS_THAN_FLOAT(0.0f, game_velocity(g, drawn)->vy);
}

static void test_two_facing_mirrors_never_trade_a_shot_between_them(void)
{
    GameState *g = empty_arena(0);
    const EntityId a = still_mirror(g, 440.0f, k_shrine_y, 0.0f);
    const EntityId b = still_mirror(g, 840.0f, k_shrine_y, 3.14159265f);
    (void)a;
    (void)b;
    const EntityId shot = shoot(g, 780.0f, k_shrine_y, 480.0f, 0.0f);
    int32_t guards = 0;
    for (int i = 0; i < 60 * 5; ++i) {
        game_step(g, NULL, NULL);
        guards += find_event(g, EV_ENEMY_GUARD) != NULL ? 1 : 0;
    }
    TEST_ASSERT_EQUAL_INT32(1, guards);
    TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, shot));
}

/* The ward stands across the shrine, so the patrol has to work its way around the act's terrain. */
static void check_patrol(int32_t act)
{
    GameState *g = empty_arena(act);
    float px = 380.0f;
    float py = 260.0f;
    const EntityId m = enemy_spawn(g, ENEMY_MIRROR, px, py);
    const EntityId ward = enemy_spawn(g, ENEMY_ARCHER, 1204.0f, 500.0f);
    game_enemy_mut(g, ward)->fire_cd = 1.0e6f;
    float travelled = 0.0f;
    for (int i = 0; i < 60 * 13; ++i) {
        game_step(g, NULL, NULL);
        const TransformComp *tr = game_transform(g, m);
        travelled += hypotf(tr->x - px, tr->y - py);
        px = tr->x;
        py = tr->y;
        TEST_ASSERT_FLOAT_WITHIN(130.0f, 260.0f, hypotf(px - k_shrine_x, py - k_shrine_y));
    }
    TEST_ASSERT_GREATER_THAN_FLOAT(500.0f, travelled);
    TEST_ASSERT_GREATER_THAN_FLOAT(k_shrine_x, px);
}

static void test_the_mirror_patrols_to_its_ward_in_act_one(void) { check_patrol(0); }

static void test_the_mirror_patrols_to_its_ward_in_act_two(void) { check_patrol(1); }

static void test_the_mirror_patrols_to_its_ward_in_act_three(void) { check_patrol(2); }

/* --- 塗壁 ---------------------------------------------------------------------------------- */

static int32_t solid_count(const GameState *g)
{
    int32_t n = 0;
    for (int i = 0; i < FLUID_N; ++i) {
        n += g->fluid.solid[i] != 0 ? 1 : 0;
    }
    return n;
}

static void lead_cursor(GameState *g, float x, float y)
{
    const BrushInput in = {.mx = x, .my = y, .pmx = x, .pmy = y};
    game_step(g, &in, NULL);
}

static EntityId raised_wall(GameState *g, float x, float y)
{
    const EntityId w = enemy_spawn(g, ENEMY_NURIKABE, x, y);
    for (int i = 0; i < 60 * 6 && game_enemy(g, w)->ai_state != WALL_RAISED; ++i) {
        lead_cursor(g, x, y);
    }
    TEST_ASSERT_EQUAL_INT32(WALL_RAISED, game_enemy(g, w)->ai_state);
    return w;
}

static void test_the_wall_burrows_warns_then_rises_and_sinks_without_a_trace(void)
{
    GameState *g = empty_arena(1);
    uint8_t before[FLUID_N];
    memcpy(before, g->fluid.solid, sizeof before);
    const EntityId w = enemy_spawn(g, ENEMY_NURIKABE, 640.0f, 600.0f);
    int32_t telegraph = 0;
    int32_t raised = 0;
    bool sank = false;
    for (int i = 0; i < 60 * 14 && !sank; ++i) {
        lead_cursor(g, 640.0f, 560.0f);
        const int32_t state = game_enemy(g, w)->ai_state;
        if (state == WALL_RAISED) {
            ++raised;
            TEST_ASSERT_TRUE(game_enemy_is_targetable(g, w));
            TEST_ASSERT_TRUE(
                fluid_is_solid(&g->fluid, game_transform(g, w)->x, game_transform(g, w)->y));
        } else {
            telegraph += state == WALL_TELEGRAPH ? 1 : 0;
            TEST_ASSERT_FALSE(game_enemy_is_targetable(g, w));
            TEST_ASSERT_EQUAL_MEMORY(before, g->fluid.solid, sizeof before);
            sank = raised > 0;
        }
    }
    TEST_ASSERT_TRUE(sank);
    TEST_ASSERT_INT32_WITHIN(2, 60, telegraph);
    TEST_ASSERT_INT32_WITHIN(2, 420, raised);
}

typedef enum {
    EXIT_DEATH = 0,
    EXIT_WAVE_CLEAR,
    EXIT_WAVE_START,
    EXIT_ACT_CHANGE,
    EXIT_RAW_DESTROY,
    EXIT_RESET,
    EXIT_COUNT
} ExitPath;

static void leave_by(GameState *g, EntityId w, ExitPath path)
{
    switch (path) {
    case EXIT_DEATH:
        (void)combat_apply_damage(g, w, 100000, DMG_FIRE, 0.0f, 0.0f);
        break;
    case EXIT_WAVE_CLEAR:
        game_debug_force_wave_clear(g);
        for (int i = 0; i < 10 && g->phase == RUN_PHASE_PLAYING; ++i) {
            game_step(g, NULL, NULL);
        }
        TEST_ASSERT_EQUAL_INT(RUN_PHASE_WAVE_AFTERMATH, g->phase);
        break;
    case EXIT_WAVE_START:
        game_debug_start_wave(g, 1);
        break;
    case EXIT_ACT_CHANGE:
        game_debug_start_act(g, g->run.act_index);
        break;
    case EXIT_RAW_DESTROY:
        ecs_destroy(&g->ecs, w);
        ecs_flush_destroy(&g->ecs);
        game_step(g, NULL, NULL);
        break;
    default: {
        const RunConfig cfg = g->config;
        game_init(g, &cfg);
        break;
    }
    }
}

static void test_every_exit_gives_the_solid_grid_back(void)
{
    for (int32_t act = 0; act < GAME_MAIN_ACT_COUNT; ++act) {
        for (int path = 0; path < (int)EXIT_COUNT; ++path) {
            GameState *g = empty_arena(act);
            uint8_t before[FLUID_N];
            memcpy(before, g->fluid.solid, sizeof before);
            const EntityId w = raised_wall(g, 640.0f, 570.0f);
            TEST_ASSERT_NOT_EQUAL(0, memcmp(before, g->fluid.solid, sizeof before));
            leave_by(g, w, (ExitPath)path);
            if (path == (int)EXIT_RESET) {
                TEST_ASSERT_EQUAL_INT32(2 * (FLUID_W + FLUID_H) - 4, solid_count(g));
            } else {
                TEST_ASSERT_EQUAL_MEMORY(before, g->fluid.solid, sizeof before);
            }
            for (int i = 0; i < GAME_MAX_RAISED_WALLS; ++i) {
                TEST_ASSERT_EQUAL_INT32(0, g->internal.raised_walls[i].cells_w);
            }
            game_destroy(g);
            g_game = NULL;
        }
    }
}

static void assert_spot_is_fair(const GameState *g, const EnemyComp *en, const uint8_t *terrain)
{
    const float hw = en->charge_shots != 0 ? 36.0f : 20.0f;
    const float hh = en->charge_shots != 0 ? 20.0f : 36.0f;
    const float sdx = fmaxf(fabsf(k_shrine_x - en->target_x) - hw, 0.0f);
    const float sdy = fmaxf(fabsf(k_shrine_y - en->target_y) - hh, 0.0f);
    TEST_ASSERT_GREATER_OR_EQUAL_FLOAT(120.0f, hypotf(sdx, sdy));
    int32_t added = 0;
    for (int y = 0; y < FLUID_H; ++y) {
        for (int x = 0; x < FLUID_W; ++x) {
            const float px = ((float)x + 0.5f) * FLUID_CELL_PX;
            const float py = ((float)y + 0.5f) * FLUID_CELL_PX;
            const bool inside = fabsf(px - en->target_x) < hw && fabsf(py - en->target_y) < hh;
            const int i = y * FLUID_W + x;
            added += inside && g->fluid.solid[i] != 0 ? 1 : 0;
            if (terrain[i] != 0) {
                const bool roomy =
                    fabsf(px - en->target_x) > hw + 48.0f || fabsf(py - en->target_y) > hh + 48.0f;
                TEST_ASSERT_TRUE(roomy);
            }
        }
    }
    TEST_ASSERT_EQUAL_INT32(45, added);
}

static void test_wherever_the_brush_leads_it_the_wall_rises_on_a_fair_spot(void)
{
    static const float k_leads[6][2] = {
        {640.0f, 360.0f}, {384.0f, 360.0f}, {340.0f, 190.0f},
        {839.0f, 475.0f}, {20.0f, 20.0f},   {1270.0f, 700.0f},
    };
    for (int32_t act = 0; act < GAME_MAIN_ACT_COUNT; ++act) {
        GameState *g = empty_arena(act);
        uint8_t terrain[FLUID_N];
        memcpy(terrain, g->fluid.solid, sizeof terrain);
        for (int k = 0; k < 6; ++k) {
            const EntityId w = raised_wall(g, k_leads[k][0], k_leads[k][1]);
            assert_spot_is_fair(g, game_enemy(g, w), terrain);
            (void)combat_apply_damage(g, w, 100000, DMG_FIRE, 0.0f, 0.0f);
            step_n(g, 10);
        }
        game_destroy(g);
        g_game = NULL;
    }
}

static void test_loose_bodies_are_pushed_aside_and_rooted_ones_veto_the_spot(void)
{
    GameState *g = empty_arena(0);
    const EntityId w = enemy_spawn(g, ENEMY_NURIKABE, 640.0f, 570.0f);
    while (game_enemy(g, w)->ai_state != WALL_TELEGRAPH) {
        lead_cursor(g, 640.0f, 570.0f);
    }
    const float tx = game_enemy(g, w)->target_x;
    const float ty = game_enemy(g, w)->target_y;
    while (game_enemy(g, w)->fire_cd > 2.0f * INK_FIXED_DT) {
        lead_cursor(g, 640.0f, 570.0f);
    }
    const EntityId oni = enemy_spawn(g, ENEMY_STONE_ONI, tx + 8.0f, ty);
    const EntityId orb = combat_spawn_orb(g, tx, ty);
    game_transform_mut(g, orb)->x = tx;
    game_transform_mut(g, orb)->y = ty;
    const BrushInput away = {.mx = 60.0f, .my = 60.0f, .pmx = 60.0f, .pmy = 60.0f};
    for (int i = 0; i < 4; ++i) {
        game_step(g, &away, NULL);
    }
    TEST_ASSERT_EQUAL_INT32(WALL_RAISED, game_enemy(g, w)->ai_state);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, oni));
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, orb));
    const TransformComp *otr = game_transform(g, oni);
    const TransformComp *btr = game_transform(g, orb);
    TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, otr->x, otr->y));
    TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, btr->x, btr->y));

    game_destroy(g);
    g = empty_arena(0);
    const EntityId v = enemy_spawn(g, ENEMY_NURIKABE, 640.0f, 570.0f);
    while (game_enemy(g, v)->ai_state != WALL_TELEGRAPH) {
        lead_cursor(g, 640.0f, 570.0f);
    }
    const EntityId archer = enemy_spawn(g, ENEMY_LANTERN_FIRE, 640.0f, 570.0f);
    for (int i = 0; i < 70; ++i) {
        game_transform_mut(g, archer)->x = game_enemy(g, v)->target_x;
        game_transform_mut(g, archer)->y = game_enemy(g, v)->target_y;
        lead_cursor(g, 640.0f, 570.0f);
        TEST_ASSERT_NOT_EQUAL_INT32(WALL_RAISED, game_enemy(g, v)->ai_state);
        if (game_enemy(g, v)->ai_state == WALL_BURROW) {
            break;
        }
    }
    TEST_ASSERT_EQUAL_INT32(WALL_BURROW, game_enemy(g, v)->ai_state);
}

static void test_an_enemy_thrown_into_the_wall_hurts_both_from_any_side(void)
{
    static const float k_dirs[4][2] = {{1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f}};
    for (int k = 0; k < 4; ++k) {
        GameState *g = empty_arena(0);
        const EntityId w = raised_wall(g, 640.0f, 540.0f);
        fluid_reset(&g->fluid);
        const int32_t wall_hp = hp_of(g, w);
        const TransformComp *wtr = game_transform(g, w);
        const EntityId foe = enemy_spawn(g, ENEMY_UMBRELLA, wtr->x - k_dirs[k][0] * 95.0f,
                                         wtr->y - k_dirs[k][1] * 80.0f);
        gale_at(g, foe, k_dirs[k][0], k_dirs[k][1]);
        step_n(g, 25);
        TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, foe));
        TEST_ASSERT_LESS_THAN_INT32(wall_hp, hp_of(g, w));
        game_destroy(g);
        g_game = NULL;
    }
}

static void test_blowing_an_enemy_off_the_wall_is_not_a_slam(void)
{
    GameState *g = empty_arena(0);
    const EntityId w = raised_wall(g, 640.0f, 540.0f);
    const TransformComp *wtr = game_transform(g, w);
    const EntityId foe = enemy_spawn(g, ENEMY_UMBRELLA, wtr->x, wtr->y + 26.0f);
    const int32_t wall_hp = hp_of(g, w);
    VelocityComp *vel = game_velocity_mut(g, foe);
    vel->vx = 0.0f;
    vel->vy = 420.0f;
    game_status_mut(g, foe)->knockback_t = 1.0f;
    step_n(g, 3);
    TEST_ASSERT_TRUE(ecs_is_alive(&g->ecs, foe));
    TEST_ASSERT_EQUAL_INT32(wall_hp, hp_of(g, w));
}

static void test_the_wall_stops_and_feels_shots_from_all_four_sides(void)
{
    static const float k_dirs[4][2] = {{1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f}};
    GameState *g = empty_arena(0);
    const EntityId w = raised_wall(g, 640.0f, 540.0f);
    const TransformComp *wtr = game_transform(g, w);
    for (int k = 0; k < 4; ++k) {
        wash_off(g, w);
        const int32_t hp = hp_of(g, w);
        const EntityId shot =
            shoot(g, wtr->x - k_dirs[k][0] * 100.0f, wtr->y - k_dirs[k][1] * 80.0f,
                  k_dirs[k][0] * 660.0f, k_dirs[k][1] * 660.0f);
        g->internal.mods.deflected_max_speed_mul = 1.2f;
        step_n(g, 14);
        TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, shot));
        TEST_ASSERT_EQUAL_INT32(12, hp - hp_of(g, w));
    }
    const EntityId hostile =
        projectiles_spawn(g, PROJ_ARROW, wtr->x, wtr->y + 90.0f, 0.0f, -250.0f);
    const int32_t hp = hp_of(g, w);
    step_n(g, 30);
    TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, hostile));
    TEST_ASSERT_EQUAL_INT32(hp, hp_of(g, w));
}

static int32_t wall_loss_in_two_seconds(int channel)
{
    GameState *g = empty_arena(0);
    const EntityId w = raised_wall(g, 640.0f, 540.0f);
    const TransformComp *wtr = game_transform(g, w);
    const int32_t hp = hp_of(g, w);
    for (int i = 0; i < 120; ++i) {
        if (channel >= 0 && i % 5 == 0) {
            float dye[FLUID_MAX_CHANNELS] = {0};
            dye[channel] = 1.0f;
            fluid_splat(&g->fluid, wtr->x, wtr->y + 40.0f, 4.0f, 0.0f, 0.0f, dye);
        }
        game_step(g, NULL, NULL);
    }
    const int32_t loss = hp - hp_of(g, w);
    if (channel == 0) {
        TEST_ASSERT_GREATER_THAN_FLOAT(0.0f, game_status(g, w)->ink_mark_t);
    }
    game_destroy(g);
    g_game = NULL;
    return loss;
}

static void test_fire_and_storm_on_its_faces_eat_the_wall(void)
{
    TEST_ASSERT_EQUAL_INT32(0, wall_loss_in_two_seconds(-1));
    TEST_ASSERT_EQUAL_INT32(0, wall_loss_in_two_seconds(0));
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(60, wall_loss_in_two_seconds(1));
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(45, wall_loss_in_two_seconds(2));
}

static void test_rising_into_fire_costs_the_wall_health(void)
{
    GameState *g = empty_arena(0);
    const EntityId w = enemy_spawn(g, ENEMY_NURIKABE, 640.0f, 540.0f);
    const int32_t hp = hp_of(g, w);
    static const float k_fire[FLUID_MAX_CHANNELS] = {0.0f, 1.0f, 0.0f, 0.0f};
    while (game_enemy(g, w)->ai_state != WALL_RAISED) {
        fluid_splat(&g->fluid, 640.0f, 540.0f, 3.0f, 0.0f, 0.0f, k_fire);
        lead_cursor(g, 640.0f, 540.0f);
    }
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(45, hp - hp_of(g, w));
}

static void test_walkers_get_around_a_raised_wall(void)
{
    GameState *g = empty_arena(0);
    const EntityId w = raised_wall(g, 640.0f, 540.0f);
    game_enemy_mut(g, w)->fire_cd = 1.0e6f;
    for (int k = 0; k < 5; ++k) {
        const EntityId oni = enemy_spawn(g, ENEMY_STONE_ONI, 620.0f + 10.0f * (float)k, 610.0f);
        game_enemy_mut(g, oni)->absorbed_ink = 1.0e6f;
        int t = 0;
        for (; t < 60 * 14 && game_transform(g, oni)->y > 430.0f; ++t) {
            game_step(g, NULL, NULL);
        }
        TEST_ASSERT_LESS_THAN_INT32(60 * 14, t);
        ecs_destroy(&g->ecs, oni);
        ecs_flush_destroy(&g->ecs);
    }
}

/* --- Shared rules -------------------------------------------------------------------------- */

static float travel_in_two_seconds(EnemyDefId def, bool marked, int32_t loop)
{
    GameState *g = empty_arena(0);
    g->run.act_index = loop * GAME_MAIN_ACT_COUNT;
    const EntityId id = enemy_spawn(g, def, 150.0f, 200.0f);
    float path = 0.0f;
    float px = 150.0f;
    float py = 200.0f;
    for (int i = 0; i < 120; ++i) {
        if (marked) {
            const TransformComp *tr = game_transform(g, id);
            static const float k_ink[FLUID_MAX_CHANNELS] = {0.4f, 0.0f, 0.0f, 0.0f};
            fluid_splat(&g->fluid, tr->x, tr->y, 4.0f, 0.0f, 0.0f, k_ink);
        } else {
            wash_off(g, id);
        }
        lead_cursor(g, 1100.0f, 560.0f);
        const TransformComp *tr = game_transform(g, id);
        path += hypotf(tr->x - px, tr->y - py);
        px = tr->x;
        py = tr->y;
    }
    game_destroy(g);
    g_game = NULL;
    return path;
}

static void test_ink_slows_all_three_and_endless_loops_hurry_them(void)
{
    static const EnemyDefId k_defs[3] = {ENEMY_DARUMA, ENEMY_MIRROR, ENEMY_NURIKABE};
    for (int i = 0; i < 3; ++i) {
        const float plain = travel_in_two_seconds(k_defs[i], false, 0);
        TEST_ASSERT_GREATER_THAN_FLOAT(30.0f, plain);
        TEST_ASSERT_LESS_THAN_FLOAT(plain * 0.8f, travel_in_two_seconds(k_defs[i], true, 0));
        TEST_ASSERT_GREATER_THAN_FLOAT(plain * 1.1f, travel_in_two_seconds(k_defs[i], false, 2));
    }
}

static void test_stun_stops_walkers_and_keeps_a_raised_wall_standing(void)
{
    GameState *g = empty_arena(0);
    const EntityId w = raised_wall(g, 640.0f, 560.0f);
    const EntityId d = enemy_spawn(g, ENEMY_DARUMA, 200.0f, 200.0f);
    const EntityId m = enemy_spawn(g, ENEMY_MIRROR, 1000.0f, 200.0f);
    const float cd = game_enemy(g, w)->fire_cd;
    step_n(g, 20);
    const EntityId all[3] = {w, d, m};
    for (int i = 0; i < 3; ++i) {
        game_status_mut(g, all[i])->stun_t = 2.0f;
    }
    step_n(g, 40);
    TEST_ASSERT_LESS_THAN_FLOAT(4.0f, hypotf(game_velocity(g, d)->vx, game_velocity(g, d)->vy));
    TEST_ASSERT_LESS_THAN_FLOAT(4.0f, hypotf(game_velocity(g, m)->vx, game_velocity(g, m)->vy));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, cd - 20.0f * INK_FIXED_DT, game_enemy(g, w)->fire_cd);
}

static void test_elites_keep_their_rules(void)
{
    static const EnemyDefId k_defs[3] = {ENEMY_DARUMA, ENEMY_MIRROR, ENEMY_NURIKABE};
    static const uint32_t k_flags[4] = {ELITE_RIGID, ELITE_INK_REPEL, ELITE_FIREPROOF,
                                        ELITE_STORMPROOF};
    for (int f = 0; f < 4; ++f) {
        GameState *g = empty_arena(2);
        EntityId ids[3];
        for (int i = 0; i < 3; ++i) {
            ids[i] = enemy_spawn(g, k_defs[i], 200.0f + 300.0f * (float)i, 610.0f);
            const int32_t base = game_health(g, ids[i])->max_hp;
            enemy_apply_elite(g, ids[i], k_flags[f]);
            TEST_ASSERT_TRUE(game_enemy(g, ids[i])->is_elite);
            TEST_ASSERT_EQUAL_INT32(base * 5 / 2, game_health(g, ids[i])->max_hp);
        }
        TEST_ASSERT_EQUAL_INT32(3, daruma_layers_left(game_enemy(g, ids[0])));
        for (int t = 0; t < 60 * 6; ++t) {
            lead_cursor(g, 640.0f, 600.0f);
        }
        TEST_ASSERT_TRUE(fluid_validate_finite(&g->fluid));
        gale_at(g, ids[0], 1.0f, 0.0f);
        TEST_ASSERT_EQUAL_INT32(2, daruma_layers_left(game_enemy(g, ids[0])));
        game_destroy(g);
        g_game = NULL;
    }
}

static void spawn_crowd(GameState *g, int t)
{
    static const EnemyDefId k_defs[5] = {ENEMY_DARUMA, ENEMY_MIRROR, ENEMY_NURIKABE, ENEMY_ARCHER,
                                         ENEMY_UMBRELLA};
    if (t % 50 != 0 || g->ecs.alive_count > 40u) {
        return;
    }
    const EnemyDefId def = k_defs[(t / 50) % 5];
    const float x = (t / 50) % 2 == 0 ? 90.0f : 1190.0f;
    const EntityId id = enemy_spawn(g, def, x, 130.0f + (float)(t % 450));
    if (id.index != ECS_INVALID_INDEX && t % 150 == 0) {
        enemy_apply_elite(g, id, UINT32_C(1) << ((unsigned)t / 150u % 4u));
    }
}

/* The crowd rises and dies in every combination; the terrain has to come out untouched and two
 * identical runs have to agree to the bit. */
static void check_crowd(int32_t act)
{
    GameState *a = empty_arena(act);
    uint8_t terrain[FLUID_N];
    memcpy(terrain, a->fluid.solid, sizeof terrain);
    a->shrines[0].hp = a->shrines[0].max_hp = 1000000;
    GameState *b = game_create(&a->config);
    TEST_ASSERT_NOT_NULL(b);
    *b = *a;
    int32_t max_walls = 0;
    for (int t = 0; t < 60 * 20; ++t) {
        spawn_crowd(a, t);
        spawn_crowd(b, t);
        BrushInput in = game_autoplay_input(a);
        in.gale = in.gale || t % 75 == 0;
        game_step(a, &in, NULL);
        game_step(b, &in, NULL);
        int32_t walls = 0;
        for (int i = 0; i < GAME_MAX_RAISED_WALLS; ++i) {
            walls += a->internal.raised_walls[i].cells_w > 0 ? 1 : 0;
        }
        max_walls = walls > max_walls ? walls : max_walls;
        if (t % 30 == 0) {
            TEST_ASSERT_TRUE(fluid_validate_finite(&a->fluid));
            TEST_ASSERT_EQUAL_HEX64(game_hash(a), game_hash(b));
        }
    }
    TEST_ASSERT_EQUAL_HEX64(game_hash(a), game_hash(b));
    TEST_ASSERT_GREATER_THAN_INT32(0, max_walls);
    game_debug_start_wave(a, 1);
    TEST_ASSERT_EQUAL_MEMORY(terrain, a->fluid.solid, sizeof terrain);
    game_destroy(b);
}

static void test_a_crowd_is_deterministic_in_act_one(void) { check_crowd(0); }

static void test_a_crowd_is_deterministic_in_act_two(void) { check_crowd(1); }

static void test_a_crowd_is_deterministic_in_act_three(void) { check_crowd(2); }

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_gale_knocks_out_the_lowest_layer_along_the_blow);
    RUN_TEST(test_the_aim_decides_who_the_layer_hits);
    RUN_TEST(test_a_layer_passes_through_one_enemy_and_stops_in_the_second);
    RUN_TEST(test_a_layer_never_strikes_a_foe_behind_a_gate_post);
    RUN_TEST(test_a_layer_knocks_the_next_daruma_apart);
    RUN_TEST(test_a_body_thrown_into_a_daruma_pops_a_layer_but_a_shot_does_not);
    RUN_TEST(test_layers_pad_damage_and_the_bare_face_is_fragile);
    RUN_TEST(test_the_bare_face_dies_against_a_wall_and_a_rigid_elite_does_not);
    RUN_TEST(test_daruma_shrine_damage_depends_on_its_stack);
    RUN_TEST(test_flung_layers_catch_fire_and_vanish_with_the_wave);
    RUN_TEST(test_the_glass_throws_a_returned_shot_back_as_a_plain_hostile_one);
    RUN_TEST(test_a_thrown_back_shot_can_be_returned_again);
    RUN_TEST(test_the_third_return_of_a_rally_cracks_the_glass);
    RUN_TEST(test_dense_ink_fogs_the_glass_for_a_while);
    RUN_TEST(test_a_shot_from_behind_lands_with_a_bonus);
    RUN_TEST(test_a_gale_turns_the_back_to_the_shrine_without_hurling_the_mirror);
    RUN_TEST(test_homing_leaves_the_clear_glass_alone_and_takes_the_open_back);
    RUN_TEST(test_two_facing_mirrors_never_trade_a_shot_between_them);
    RUN_TEST(test_the_mirror_patrols_to_its_ward_in_act_one);
    RUN_TEST(test_the_mirror_patrols_to_its_ward_in_act_two);
    RUN_TEST(test_the_mirror_patrols_to_its_ward_in_act_three);
    RUN_TEST(test_the_wall_burrows_warns_then_rises_and_sinks_without_a_trace);
    RUN_TEST(test_every_exit_gives_the_solid_grid_back);
    RUN_TEST(test_wherever_the_brush_leads_it_the_wall_rises_on_a_fair_spot);
    RUN_TEST(test_loose_bodies_are_pushed_aside_and_rooted_ones_veto_the_spot);
    RUN_TEST(test_an_enemy_thrown_into_the_wall_hurts_both_from_any_side);
    RUN_TEST(test_blowing_an_enemy_off_the_wall_is_not_a_slam);
    RUN_TEST(test_the_wall_stops_and_feels_shots_from_all_four_sides);
    RUN_TEST(test_fire_and_storm_on_its_faces_eat_the_wall);
    RUN_TEST(test_rising_into_fire_costs_the_wall_health);
    RUN_TEST(test_walkers_get_around_a_raised_wall);
    RUN_TEST(test_ink_slows_all_three_and_endless_loops_hurry_them);
    RUN_TEST(test_stun_stops_walkers_and_keeps_a_raised_wall_standing);
    RUN_TEST(test_elites_keep_their_rules);
    RUN_TEST(test_a_crowd_is_deterministic_in_act_one);
    RUN_TEST(test_a_crowd_is_deterministic_in_act_two);
    RUN_TEST(test_a_crowd_is_deterministic_in_act_three);
    return UNITY_END();
}
