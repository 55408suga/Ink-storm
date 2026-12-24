#include "core.h"
#include "game.h"
#include "prop_rules.h"
#include "sumi_canvas.h"
#include "unity.h"
#include "yokai_parts.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static GameState *s_game;

void setUp(void)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(7));
    s_game = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(s_game);
    game_init(s_game, &cfg);
    for (uint32_t i = 0; i < s_game->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&s_game->ecs, i);
        if (id.index != ECS_INVALID_INDEX) {
            ecs_destroy(&s_game->ecs, id);
        }
    }
    ecs_flush_destroy(&s_game->ecs);
}

void tearDown(void)
{
    game_destroy(s_game);
    s_game = NULL;
}

/* ---- 見切り ring ---- */

static void test_ring_glows_only_once_a_shot_is_close_enough_to_turn(void)
{
    TEST_ASSERT_EQUAL_FLOAT(1.0f, prop_ring_heat(0.0f));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, prop_ring_heat(GAME_JUST_RING_PX));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, prop_ring_heat(GAME_JUST_RING_PX + PROP_RING_APPROACH_PX));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, prop_ring_heat(NAN));
    float last = 1.0f;
    for (float d = GAME_JUST_RING_PX; d < GAME_JUST_RING_PX + PROP_RING_APPROACH_PX; d += 4.0f) {
        const float heat = prop_ring_heat(d);
        TEST_ASSERT_TRUE(heat <= last);
        last = heat;
    }
}

/* ---- 鹿威し ---- */

static void test_spout_rests_mouth_up_and_pours_only_mouth_down(void)
{
    GimmickComp gim = {.kind = GIMMICK_SHISHIODOSHI};
    TEST_ASSERT_TRUE(prop_shishi_pose(&gim, 0.0f).tilt < -0.2f);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, prop_shishi_pose(&gim, 0.0f).pour);

    bool poured = false;
    for (float left = GIMMICK_SHISHI_TIP_S; left > 0.0f; left -= INK_FIXED_DT) {
        gim.timer = left;
        gim.param_a = 0.8f;
        const PropShishi pose = prop_shishi_pose(&gim, 0.0f);
        if (pose.pour > 0.0f) {
            poured = true;
            TEST_ASSERT_TRUE(pose.tilt > 0.2f);
        }
    }
    TEST_ASSERT_TRUE(poured);
}

static void test_spout_never_jumps_between_tipping_and_rest(void)
{
    GimmickComp gim = {
        .kind = GIMMICK_SHISHIODOSHI, .timer = GIMMICK_SHISHI_TIP_S, .param_b = 5.0f};
    float last = prop_shishi_pose(&gim, 0.0f).tilt;
    TEST_ASSERT_FLOAT_WITHIN(0.12f, -0.40f, last);
    for (int tick = 0; tick < 400; ++tick) {
        if (gim.timer > 0.0f) {
            gim.timer = fmaxf(0.0f, gim.timer - INK_FIXED_DT);
        } else {
            gim.param_b = fmaxf(0.0f, gim.param_b - INK_FIXED_DT);
        }
        const float tilt = prop_shishi_pose(&gim, 0.0f).tilt;
        TEST_ASSERT_FLOAT_WITHIN(0.18f, last, tilt);
        last = tilt;
    }
}

static void test_spout_trembles_only_when_nearly_full(void)
{
    float swing[2] = {0.0f, 0.0f};
    const float fill[2] = {0.4f, 0.98f};
    for (int k = 0; k < 2; ++k) {
        const GimmickComp gim = {.kind = GIMMICK_SHISHIODOSHI, .param_a = fill[k]};
        float lo = 9.0f;
        float hi = -9.0f;
        for (int i = 0; i < 60; ++i) {
            const float tilt = prop_shishi_pose(&gim, (float)i * INK_FIXED_DT).tilt;
            lo = fminf(lo, tilt);
            hi = fmaxf(hi, tilt);
        }
        swing[k] = hi - lo;
    }
    TEST_ASSERT_EQUAL_FLOAT(0.0f, swing[0]);
    TEST_ASSERT_TRUE(swing[1] > 0.02f);
}

/* ---- 円相 guide ---- */

static EnsoState open_loop(int32_t head)
{
    EnsoState e = {.head = head, .count = 40, .closable = true, .preview_count = 2};
    for (int32_t i = 0; i < e.count; ++i) {
        const float a = 5.4f * (float)i / (float)(e.count - 1);
        e.pts[(head + i) % GAME_ENSO_PATH_CAP] =
            (GameVec2){640.0f + cosf(a) * 110.0f, 360.0f + sinf(a) * 110.0f};
    }
    e.close_x = e.pts[head % GAME_ENSO_PATH_CAP].x;
    e.close_y = e.pts[head % GAME_ENSO_PATH_CAP].y;
    return e;
}

static void test_enso_guide_hides_when_closing_would_do_nothing(void)
{
    GameVec2 pts[16];
    EnsoState e = open_loop(0);
    TEST_ASSERT_EQUAL_INT32(16, prop_enso_ghost(&e, pts, 16));
    e.preview_count = 0;
    TEST_ASSERT_EQUAL_INT32(0, prop_enso_ghost(&e, pts, 16));
    e.preview_count = 2;
    e.closable = false;
    TEST_ASSERT_EQUAL_INT32(0, prop_enso_ghost(&e, pts, 16));
    TEST_ASSERT_EQUAL_INT32(0, prop_enso_ghost(NULL, pts, 16));
}

static void test_enso_guide_joins_the_tip_to_the_closing_point(void)
{
    /* A head near the end of the ring buffer must read the path across the wrap. */
    const int32_t heads[2] = {0, GAME_ENSO_PATH_CAP - 7};
    for (int h = 0; h < 2; ++h) {
        const EnsoState e = open_loop(heads[h]);
        const GameVec2 tip = e.pts[(heads[h] + e.count - 1) % GAME_ENSO_PATH_CAP];
        GameVec2 pts[21];
        TEST_ASSERT_EQUAL_INT32(21, prop_enso_ghost(&e, pts, 21));
        TEST_ASSERT_FLOAT_WITHIN(0.01f, tip.x, pts[0].x);
        TEST_ASSERT_FLOAT_WITHIN(0.01f, tip.y, pts[0].y);
        TEST_ASSERT_FLOAT_WITHIN(0.01f, e.close_x, pts[20].x);
        TEST_ASSERT_FLOAT_WITHIN(0.01f, e.close_y, pts[20].y);
        for (int i = 0; i < 21; ++i) {
            /* The ghost continues the circle instead of cutting its chord or looping away. */
            const float r = hypotf(pts[i].x - 640.0f, pts[i].y - 360.0f);
            TEST_ASSERT_FLOAT_WITHIN(12.0f, 110.0f, r);
        }
    }
}

static void test_enso_badge_sits_outside_the_loop_and_on_screen(void)
{
    EnsoState e = open_loop(0);
    const GameVec2 at = prop_enso_badge_pos(&e);
    TEST_ASSERT_TRUE(hypotf(at.x - 640.0f, at.y - 360.0f) > 110.0f);
    for (int32_t i = 0; i < e.count; ++i) {
        e.pts[i].x -= 640.0f - 60.0f;
        e.pts[i].y -= 360.0f - 40.0f;
    }
    e.close_x = 2.0f;
    e.close_y = 2.0f;
    const GameVec2 edge = prop_enso_badge_pos(&e);
    TEST_ASSERT_TRUE(edge.x >= 20.0f && edge.y >= 80.0f);
}

/* ---- 鳥居 ---- */

static void test_gate_lights_up_only_for_shots_that_will_pass_through(void)
{
    const float half = 32.0f;
    const float near = prop_gate_approach(60.0f, 0.0f, 400.0f, 0.0f, half);
    TEST_ASSERT_TRUE(near > prop_gate_approach(240.0f, 0.0f, 400.0f, 0.0f, half));
    TEST_ASSERT_TRUE(near < 1.0f);
    TEST_ASSERT_EQUAL_FLOAT(near, prop_gate_approach(-60.0f, 0.0f, -400.0f, 0.0f, half));
    /* Flying away, missing the opening, out of range, or hanging still. */
    TEST_ASSERT_EQUAL_FLOAT(0.0f, prop_gate_approach(60.0f, 0.0f, -400.0f, 0.0f, half));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, prop_gate_approach(60.0f, 0.0f, 400.0f, 400.0f, half));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, prop_gate_approach(500.0f, 0.0f, 400.0f, 0.0f, half));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, prop_gate_approach(60.0f, 0.0f, 0.0f, 0.0f, half));
}

/* ---- 三柱結界 ---- */

static void add_pillar(GimmickElemKind elem, float timer, float x)
{
    const EntityId id = game_spawn_entity(s_game, COMP_TRANSFORM | COMP_GIMMICK);
    GimmickComp *gim = game_gimmick_mut(s_game, id);
    gim->kind = GIMMICK_SPIRIT_PILLAR;
    gim->elem_kind = elem;
    gim->timer = timer;
    game_transform_mut(s_game, id)->x = x;
}

static void test_bond_links_only_pillars_lit_by_the_same_element(void)
{
    GameVec2 lit[3];
    add_pillar(GIMMICK_ELEM_FIRE, 3.0f, 100.0f);
    add_pillar(GIMMICK_ELEM_STORM, 3.0f, 200.0f);
    add_pillar(GIMMICK_ELEM_FIRE, 0.0f, 300.0f);
    TEST_ASSERT_EQUAL_INT32(1, prop_lit_pillars(s_game, GIMMICK_ELEM_FIRE, lit, 3));
    TEST_ASSERT_EQUAL_FLOAT(100.0f, lit[0].x);
    add_pillar(GIMMICK_ELEM_FIRE, 1.0f, 400.0f);
    TEST_ASSERT_EQUAL_INT32(2, prop_lit_pillars(s_game, GIMMICK_ELEM_FIRE, lit, 3));
    TEST_ASSERT_EQUAL_INT32(1, prop_lit_pillars(s_game, GIMMICK_ELEM_FIRE, lit, 1));
}

/* ---- 宵闇 ---- */

static uint8_t s_dark[PROP_VEIL_W * PROP_VEIL_H];
static uint8_t s_warm[PROP_VEIL_W * PROP_VEIL_H];

static float veil_at(float x, float y)
{
    PropLight lights[PROP_MAX_LIGHTS];
    const int32_t n = prop_veil_lights(s_game, lights, PROP_MAX_LIGHTS);
    prop_veil_build(lights, n, &s_game->fluid, 1.0f, s_dark, s_warm);
    const int cx = (int)(x / FLUID_CELL_PX);
    const int cy = (int)(y / FLUID_CELL_PX);
    return (float)s_dark[cy * PROP_VEIL_W + cx] / 255.0f;
}

static void test_veil_stays_within_its_limit_and_vanishes_when_faded_out(void)
{
    const PropLight broken = {.x = NAN, .y = 10.0f, .radius = 90.0f, .strength = 1.0f};
    prop_veil_build(&broken, 1, &s_game->fluid, 1.0f, s_dark, s_warm);
    int darkest = 0;
    for (int i = 0; i < PROP_VEIL_W * PROP_VEIL_H; ++i) {
        darkest = s_dark[i] > darkest ? s_dark[i] : darkest;
    }
    TEST_ASSERT_TRUE((float)darkest / 255.0f <= PROP_VEIL_MAX + 0.003f);
    TEST_ASSERT_TRUE((float)darkest / 255.0f > PROP_VEIL_MAX * 0.9f);

    prop_veil_build(NULL, 0, NULL, 0.0f, s_dark, s_warm);
    for (int i = 0; i < PROP_VEIL_W * PROP_VEIL_H; ++i) {
        TEST_ASSERT_EQUAL_UINT8(0, s_dark[i]);
    }
}

static void test_hostile_shots_stay_readable_in_the_darkest_corner(void)
{
    s_game->player.cursor_x = 640.0f;
    s_game->player.cursor_y = 360.0f;
    TEST_ASSERT_TRUE(veil_at(1240.0f, 690.0f) > PROP_VEIL_MAX * 0.85f);
    const ProjKind kinds[] = {PROJ_ARROW,       PROJ_FIREBALL,   PROJ_STORM_ORB,
                              PROJ_WIND_SICKLE, PROJ_BOUNCE_ORB, PROJ_HOMING_OFUDA};
    for (size_t k = 0; k < sizeof kinds / sizeof kinds[0]; ++k) {
        const EntityId id =
            game_debug_spawn_projectile(s_game, kinds[k], 1240.0f, 690.0f, -50.0f, 0.0f);
        TEST_ASSERT_TRUE(veil_at(1240.0f, 690.0f) <= PROP_VEIL_SHOT_MAX);
        ecs_destroy(&s_game->ecs, id);
        ecs_flush_destroy(&s_game->ecs);
    }
}

static void test_shrine_cursor_and_fire_push_the_night_back(void)
{
    const float corner = veil_at(1240.0f, 690.0f);
    TEST_ASSERT_TRUE(veil_at(s_game->shrines[0].x, s_game->shrines[0].y) < 0.1f);
    s_game->player.cursor_x = 1200.0f;
    s_game->player.cursor_y = 660.0f;
    TEST_ASSERT_TRUE(veil_at(1200.0f, 660.0f) < corner * 0.4f);

    s_game->player.cursor_x = 640.0f;
    s_game->player.cursor_y = 360.0f;
    float *fire = fluid_channel_mut(&s_game->fluid, 1);
    for (int y = 78; y < 88; ++y) {
        for (int x = 146; x < 158; ++x) {
            fire[y * FLUID_W + x] = 1.0f;
        }
    }
    fluid_end_mut_borrow(&s_game->fluid);
    TEST_ASSERT_TRUE(veil_at(1216.0f, 664.0f) < corner * 0.5f);
}

static void test_a_winding_up_enemy_shows_more_than_an_idle_one(void)
{
    const EntityId id = game_debug_spawn_enemy(s_game, ENEMY_ARCHER, 1200.0f, 640.0f);
    game_enemy_mut(s_game, id)->windup = 0.0f;
    const float idle = veil_at(1200.0f, 640.0f);
    game_enemy_mut(s_game, id)->windup = 1.0f;
    TEST_ASSERT_TRUE(veil_at(1200.0f, 640.0f) < idle - 0.1f);
}

static void test_veil_fade_reaches_both_ends(void)
{
    float fade = 0.0f;
    for (int i = 0; i < 120; ++i) {
        fade = prop_veil_fade_step(fade, true, INK_FIXED_DT);
    }
    TEST_ASSERT_EQUAL_FLOAT(1.0f, fade);
    for (int i = 0; i < 120; ++i) {
        fade = prop_veil_fade_step(fade, false, INK_FIXED_DT);
    }
    TEST_ASSERT_EQUAL_FLOAT(0.0f, fade);
    TEST_ASSERT_EQUAL_FLOAT(0.5f, prop_veil_fade_step(0.5f, true, NAN));
}

/* ---- Part atlas ---- */

typedef struct {
    int x, y, w, h;
} Box;

static bool overlap(Box a, Box b)
{
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

static void test_every_part_gets_its_own_room_in_the_atlas(void)
{
    YokaiPartCell cells[YP_COUNT];
    TEST_ASSERT_TRUE(yokai_parts_layout(cells));
    Box boxes[YP_COUNT * 2];
    int n = 0;
    for (int i = 0; i < YP_COUNT; ++i) {
        boxes[n++] = (Box){cells[i].tx, cells[i].ty, cells[i].tw, cells[i].th};
        if (cells[i].hw > 0) {
            boxes[n++] = (Box){cells[i].hx, cells[i].hy, cells[i].hw, cells[i].hh};
        }
    }
    for (int i = 0; i < n; ++i) {
        TEST_ASSERT_TRUE(boxes[i].w > 0 && boxes[i].h > 0);
        TEST_ASSERT_TRUE(boxes[i].x >= 0 && boxes[i].x + boxes[i].w <= YOKAI_ATLAS_W);
        TEST_ASSERT_TRUE(boxes[i].y >= 0 && boxes[i].y + boxes[i].h <= YOKAI_ATLAS_H);
        for (int k = i + 1; k < n; ++k) {
            TEST_ASSERT_FALSE(overlap(boxes[i], boxes[k]));
        }
    }
}

static unsigned char *paint_atlas(const YokaiPartCell cells[YP_COUNT])
{
    unsigned char *atlas = calloc(1, (size_t)YOKAI_ATLAS_W * YOKAI_ATLAS_H * 4u);
    float *grain = malloc((size_t)SUMI_GRAIN_PX * SUMI_GRAIN_PX * sizeof *grain);
    TEST_ASSERT_NOT_NULL(atlas);
    TEST_ASSERT_NOT_NULL(grain);
    sumi_canvas_grain_init(grain);
    for (int i = 0; i < YP_COUNT; ++i) {
        TEST_ASSERT_TRUE(yokai_part_paint((YokaiPartId)i, &cells[i], grain, atlas));
    }
    free(grain);
    return atlas;
}

static int alpha_at(const unsigned char *atlas, int x, int y)
{
    return atlas[((size_t)y * YOKAI_ATLAS_W + (size_t)x) * 4u + 3u];
}

static void test_parts_are_painted_inside_their_cells_with_whole_halos(void)
{
    YokaiPartCell cells[YP_COUNT];
    TEST_ASSERT_TRUE(yokai_parts_layout(cells));
    unsigned char *atlas = paint_atlas(cells);
    for (int i = 0; i < YP_COUNT; ++i) {
        const YokaiPartCell *c = &cells[i];
        int peak = 0;
        for (int y = 0; y < c->th; ++y) {
            for (int x = 0; x < c->tw; ++x) {
                const int a = alpha_at(atlas, c->tx + x, c->ty + y);
                peak = a > peak ? a : peak;
            }
        }
        TEST_ASSERT_TRUE_MESSAGE(peak > 200, "part has no ink");
        /* A halo cut off at its cell shows as a straight paper edge around the character. */
        /* The dragon's body tile meets its neighbours at both sides, so its halo must not fade. */
        for (int y = 0; i != YP_DRAGON_BODY && y < c->hh; ++y) {
            TEST_ASSERT_TRUE_MESSAGE(alpha_at(atlas, c->hx, c->hy + y) < 24, "halo clipped left");
            TEST_ASSERT_TRUE_MESSAGE(alpha_at(atlas, c->hx + c->hw - 1, c->hy + y) < 24,
                                     "halo clipped right");
        }
        for (int x = 0; x < c->hw; ++x) {
            TEST_ASSERT_TRUE_MESSAGE(alpha_at(atlas, c->hx + x, c->hy) < 24, "halo clipped top");
            TEST_ASSERT_TRUE_MESSAGE(alpha_at(atlas, c->hx + x, c->hy + c->hh - 1) < 24,
                                     "halo clipped bottom");
        }
    }
    unsigned char *again = paint_atlas(cells);
    TEST_ASSERT_EQUAL_INT(0, memcmp(atlas, again, (size_t)YOKAI_ATLAS_W * YOKAI_ATLAS_H * 4u));
    free(again);
    free(atlas);
}

static void test_canvas_rejects_sizes_it_cannot_hold(void)
{
    float mem[64];
    float grain[4];
    SumiCanvas c = {.grain = grain};
    TEST_ASSERT_FALSE(sumi_canvas_begin(&c, mem, 64u, 8, 8, 1.0f, 0.0f, 0.0f, 1u));
    TEST_ASSERT_FALSE(sumi_canvas_begin(&c, mem, 64u, 0, 4, 1.0f, 0.0f, 0.0f, 1u));
    TEST_ASSERT_FALSE(yokai_part_paint(YP_COUNT, NULL, grain, NULL));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_ring_glows_only_once_a_shot_is_close_enough_to_turn);
    RUN_TEST(test_spout_rests_mouth_up_and_pours_only_mouth_down);
    RUN_TEST(test_spout_never_jumps_between_tipping_and_rest);
    RUN_TEST(test_spout_trembles_only_when_nearly_full);
    RUN_TEST(test_enso_guide_hides_when_closing_would_do_nothing);
    RUN_TEST(test_enso_guide_joins_the_tip_to_the_closing_point);
    RUN_TEST(test_enso_badge_sits_outside_the_loop_and_on_screen);
    RUN_TEST(test_gate_lights_up_only_for_shots_that_will_pass_through);
    RUN_TEST(test_bond_links_only_pillars_lit_by_the_same_element);
    RUN_TEST(test_veil_stays_within_its_limit_and_vanishes_when_faded_out);
    RUN_TEST(test_hostile_shots_stay_readable_in_the_darkest_corner);
    RUN_TEST(test_shrine_cursor_and_fire_push_the_night_back);
    RUN_TEST(test_a_winding_up_enemy_shows_more_than_an_idle_one);
    RUN_TEST(test_veil_fade_reaches_both_ends);
    RUN_TEST(test_every_part_gets_its_own_room_in_the_atlas);
    RUN_TEST(test_parts_are_painted_inside_their_cells_with_whole_halos);
    RUN_TEST(test_canvas_rejects_sizes_it_cannot_hold);
    return UNITY_END();
}
