#include "combat/damage.h"
#include "core.h"
#include "enemies/enemy_defs.h"
#include "enemies/projectiles.h"
#include "game.h"
#include "player/enso.h"
#include "player/player_skills.h"
#include "roguelike/hints.h"
#include "roguelike/upgrades.h"
#include "test_shard.h"
#include "unity.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define TWO_PI 6.2831853f

void setUp(void) {}

void tearDown(void) {}

static void clear_entities(GameState *g)
{
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);
    g->run.boss_id = (EntityId){ECS_INVALID_INDEX, 0};
}

static GameState *arena(BrushStyleId brush)
{
    const RunConfig cfg = meta_run_config_preset(brush, UINT64_C(77));
    GameState *g = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(g);
    game_debug_start_wave(g, 0);
    clear_entities(g);
    fluid_reset(&g->fluid);
    g->internal.spawn_cd = 999.0f;
    g->event_count = 0;
    return g;
}

static EntityId sturdy(GameState *g, EnemyDefId def, float x, float y)
{
    const EntityId id = game_debug_spawn_enemy(g, def, x, y);
    TEST_ASSERT_NOT_EQUAL_UINT32(ECS_INVALID_INDEX, id.index);
    HealthComp *h = game_health_mut(g, id);
    h->hp = 100000;
    h->max_hp = 100000;
    game_velocity_mut(g, id)->vx = 0.0f;
    game_velocity_mut(g, id)->vy = 0.0f;
    return id;
}

static const GameEvent *find_event(const GameState *g, GameEventType type, uint32_t flags)
{
    for (int32_t i = 0; i < g->event_count; ++i) {
        if (g->events[i].type == type && (g->events[i].flags & flags) == flags) {
            return &g->events[i];
        }
    }
    return NULL;
}

static int count_events(const GameState *g, GameEventType type, uint32_t flags)
{
    int n = 0;
    for (int32_t i = 0; i < g->event_count; ++i) {
        n += g->events[i].type == type && (g->events[i].flags & flags) == flags ? 1 : 0;
    }
    return n;
}

/* Feeds the loop detector alone; every seal is recorded as it happens. */
typedef struct {
    GameState *g;
    float x, y;
    bool down;
    int seals;
    int32_t captured;
    float radius;
} Pen;

static void pen_step(Pen *p, float x, float y, bool paint)
{
    if (!p->down) {
        p->x = x;
        p->y = y;
    }
    p->g->event_count = 0;
    enso_step(p->g, p->x, p->y, x, y, paint);
    p->x = x;
    p->y = y;
    p->down = paint;
    const GameEvent *ev = find_event(p->g, EV_ENSO, 0u);
    if (ev != NULL) {
        ++p->seals;
        p->captured = ev->value;
        p->radius = ev->x2;
    }
}

static void pen_to(Pen *p, float x, float y) { pen_step(p, x, y, true); }

static void pen_lift(Pen *p) { pen_step(p, p->x, p->y, false); }

static void pen_line(Pen *p, float x, float y, float step)
{
    const float x0 = p->x;
    const float y0 = p->y;
    const int n = (int)ceilf(hypotf(x - x0, y - y0) / step);
    for (int i = 1; i <= n && p->seals == 0; ++i) {
        const float t = (float)i / (float)n;
        pen_to(p, x0 + (x - x0) * t, y0 + (y - y0) * t);
    }
}

static void pen_arc(Pen *p, float cx, float cy, float r, float from, float sweep, float step)
{
    const int n = (int)ceilf(fabsf(sweep) * r / step);
    for (int i = 0; i <= n && p->seals == 0; ++i) {
        const float a = from + sweep * (float)i / (float)n;
        pen_to(p, cx + r * cosf(a), cy + r * sinf(a));
    }
}

static void test_closed_loop_seals_everything_inside_once(void)
{
    static const float k_dir[2] = {1.0f, -1.0f};
    for (int d = 0; d < 2; ++d) {
        GameState *g = arena(BRUSH_STYLE_QUILL);
        const EntityId in_a = sturdy(g, ENEMY_ARCHER, 380.0f, 300.0f);
        const EntityId in_b = sturdy(g, ENEMY_UMBRELLA, 430.0f, 320.0f);
        const EntityId in_c = sturdy(g, ENEMY_KAMAITACHI, 400.0f, 260.0f);
        const EntityId out = sturdy(g, ENEMY_ARCHER, 540.0f, 300.0f);
        Pen p = {.g = g};
        pen_arc(&p, 400.0f, 300.0f, 90.0f, 0.4f, k_dir[d] * TWO_PI, 14.0f);

        TEST_ASSERT_EQUAL_INT(1, p.seals);
        TEST_ASSERT_EQUAL_INT32(3, p.captured);
        TEST_ASSERT_FLOAT_WITHIN(4.0f, 90.0f, p.radius);
        const GameEvent *ev = find_event(g, EV_ENSO, 0u);
        TEST_ASSERT_FLOAT_WITHIN(4.0f, 400.0f, ev->x);
        TEST_ASSERT_FLOAT_WITHIN(4.0f, 300.0f, ev->y);
        TEST_ASSERT_LESS_THAN_INT32(100000, game_health(g, in_a)->hp);
        TEST_ASSERT_LESS_THAN_INT32(100000, game_health(g, in_b)->hp);
        TEST_ASSERT_LESS_THAN_INT32(100000, game_health(g, in_c)->hp);
        TEST_ASSERT_EQUAL_INT32(100000, game_health(g, out)->hp);
        TEST_ASSERT_TRUE(game_status(g, in_a)->stun_t > 0.9f);
        TEST_ASSERT_TRUE(game_status(g, in_a)->ink_mark_t > 0.0f);
        TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.04f, g->hitstop_t);
        TEST_ASSERT_FLOAT_WITHIN(1e-4f, ENSO_CD_S, g->enso.cd);
        TEST_ASSERT_EQUAL_INT32(1, g->run.stats.enso_count);
        TEST_ASSERT_EQUAL_INT32(3, g->run.stats.enso_captures);
        TEST_ASSERT_EQUAL_INT32(3, g->run.stats.enso_best_capture);
        TEST_ASSERT_LESS_THAN_INT32(3, g->enso.count);

        /* The same trail is spent: ending the cooldown does not seal it again. */
        g->enso.cd = 0.0f;
        p.seals = 0;
        pen_to(&p, p.x, p.y);
        pen_lift(&p);
        TEST_ASSERT_EQUAL_INT(0, p.seals);
        game_destroy(g);
    }
}

static void test_concave_loop_leaves_the_notch_out(void)
{
    static const float k_shape[][2] = {
        {300.0f, 200.0f}, {600.0f, 200.0f}, {600.0f, 400.0f},
        {450.0f, 330.0f}, {300.0f, 400.0f}, {300.0f, 210.0f},
    };
    const int n = (int)(sizeof k_shape / sizeof k_shape[0]);
    for (int reverse = 0; reverse < 2; ++reverse) {
        GameState *g = arena(BRUSH_STYLE_QUILL);
        const EntityId left = sturdy(g, ENEMY_ARCHER, 360.0f, 320.0f);
        const EntityId right = sturdy(g, ENEMY_ARCHER, 540.0f, 320.0f);
        const EntityId notch = sturdy(g, ENEMY_ARCHER, 450.0f, 385.0f);
        Pen p = {.g = g};
        for (int i = 0; i < n; ++i) {
            const float *v = k_shape[reverse ? n - 1 - i : i];
            if (i == 0) {
                pen_to(&p, v[0], v[1]);
            } else {
                pen_line(&p, v[0], v[1], 20.0f);
            }
        }
        TEST_ASSERT_EQUAL_INT(1, p.seals);
        TEST_ASSERT_EQUAL_INT32(2, p.captured);
        TEST_ASSERT_LESS_THAN_INT32(100000, game_health(g, left)->hp);
        TEST_ASSERT_LESS_THAN_INT32(100000, game_health(g, right)->hp);
        TEST_ASSERT_EQUAL_INT32(100000, game_health(g, notch)->hp);
        game_destroy(g);
    }
}

static void test_empty_loop_is_free_and_keeps_the_path(void)
{
    GameState *g = arena(BRUSH_STYLE_HEAVY);
    const EntityId far_foe = sturdy(g, ENEMY_ARCHER, 900.0f, 300.0f);
    Pen p = {.g = g};
    pen_arc(&p, 400.0f, 300.0f, 80.0f, 0.0f, TWO_PI * 1.1f, 14.0f);
    TEST_ASSERT_EQUAL_INT(0, p.seals);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, g->enso.cd);
    TEST_ASSERT_EQUAL_INT32(0, g->run.stats.enso_count);
    TEST_ASSERT_TRUE(g->enso.closable);
    TEST_ASSERT_EQUAL_INT32(0, g->enso.preview_count);
    TEST_ASSERT_EQUAL_INT32(100000, game_health(g, far_foe)->hp);
    game_destroy(g);
}

static void test_too_small_loops_and_straight_strokes_do_nothing(void)
{
    GameState *g = arena(BRUSH_STYLE_HEAVY);
    (void)sturdy(g, ENEMY_ARCHER, 400.0f, 300.0f);
    Pen p = {.g = g};
    pen_arc(&p, 400.0f, 300.0f, 30.0f, 0.0f, TWO_PI * 1.05f, 8.0f);
    pen_lift(&p);
    pen_to(&p, 250.0f, 300.0f);
    pen_line(&p, 550.0f, 306.0f, 20.0f);
    pen_line(&p, 250.0f, 312.0f, 20.0f);
    pen_lift(&p);
    TEST_ASSERT_EQUAL_INT(0, p.seals);
    game_destroy(g);
}

typedef enum {
    SHAPE_ELLIPSE = 0,
    SHAPE_SPIRAL_IN,
    SHAPE_SPIRAL_OUT,
    SHAPE_TRIANGLE,
    SHAPE_FIGURE_EIGHT,
    SHAPE_COUNT
} LoopShape;

static float rnd(uint64_t *rng, float lo, float hi) { return lo + (hi - lo) * ink_rng_f01(rng); }

/* Mouse positions are whole pixels with a couple of pixels of tremor. */
static void hand_to(Pen *p, uint64_t *rng, float jitter, float x, float y)
{
    if (p->seals == 0) {
        pen_to(p, roundf(x + rnd(rng, -jitter, jitter)), roundf(y + rnd(rng, -jitter, jitter)));
    }
}

static bool draw_human_loop(GameState *g, LoopShape shape, uint64_t *rng)
{
    clear_entities(g);
    enso_reset(g);
    g->hitstop_t = 0.0f;
    Pen p = {.g = g};
    const float cx = rnd(rng, 300.0f, 980.0f);
    const float cy = rnd(rng, 220.0f, 500.0f);
    const float r = rnd(rng, 60.0f, 190.0f);
    const float dir = ink_rng_f01(rng) < 0.5f ? -1.0f : 1.0f;
    const float phase = rnd(rng, 0.0f, TWO_PI);
    const float speed = rnd(rng, 8.0f, 34.0f);
    const float jitter = rnd(rng, 0.5f, 2.5f);
    if (shape == SHAPE_FIGURE_EIGHT) {
        (void)sturdy(g, ENEMY_ARCHER, cx - r, cy);
        for (float t = 0.2f; t < TWO_PI * 1.05f; t += speed / (2.2f * r)) {
            hand_to(&p, rng, jitter, cx + 2.0f * r * sinf(t), cy + 1.1f * r * sinf(2.0f * t));
        }
    } else if (shape == SHAPE_TRIANGLE) {
        (void)sturdy(g, ENEMY_ARCHER, cx, cy);
        GameVec2 v[4];
        for (int k = 0; k < 3; ++k) {
            const float a = phase + dir * (float)k * TWO_PI / 3.0f + rnd(rng, -0.35f, 0.35f);
            v[k] = (GameVec2){cx + 1.35f * r * cosf(a), cy + 1.35f * r * sinf(a)};
        }
        v[3] = (GameVec2){v[0].x + rnd(rng, -16.0f, 16.0f), v[0].y + rnd(rng, -16.0f, 16.0f)};
        for (int k = 0; k < 3; ++k) {
            const float len = hypotf(v[k + 1].x - v[k].x, v[k + 1].y - v[k].y);
            for (float d = 0.0f; d < len; d += speed) {
                const float t = d / len;
                hand_to(&p, rng, jitter, v[k].x + (v[k + 1].x - v[k].x) * t,
                        v[k].y + (v[k + 1].y - v[k].y) * t);
            }
        }
        hand_to(&p, rng, 0.0f, v[3].x, v[3].y);
    } else {
        (void)sturdy(g, ENEMY_ARCHER, cx, cy);
        const float aspect = rnd(rng, 0.55f, 1.0f);
        const float rot = rnd(rng, 0.0f, TWO_PI);
        const float wob2 = rnd(rng, 0.0f, 0.09f);
        const float wob3 = rnd(rng, 0.0f, 0.06f);
        float drift = rnd(rng, -0.10f, 0.10f);
        float turns = rnd(rng, 0.97f, 1.08f);
        if (shape != SHAPE_ELLIPSE) {
            drift = (shape == SHAPE_SPIRAL_IN ? -1.0f : 1.0f) * rnd(rng, 0.10f, 0.35f);
            turns = rnd(rng, 1.15f, 1.6f);
        }
        for (float t = 0.0f; t < TWO_PI * turns; t += speed / (0.9f * r)) {
            const float rr = r * (1.0f + drift * t / TWO_PI) *
                             (1.0f + wob2 * sinf(2.0f * t) + wob3 * sinf(3.0f * t + phase));
            const float ex = rr * cosf(dir * t + phase);
            const float ey = rr * aspect * sinf(dir * t + phase);
            hand_to(&p, rng, jitter, cx + ex * cosf(rot) - ey * sinf(rot),
                    cy + ex * sinf(rot) + ey * cosf(rot));
        }
    }
    if (p.seals == 0) {
        pen_lift(&p);
    }
    return p.seals == 1 && p.captured == 1;
}

static void test_wobbly_human_loops_seal(void)
{
    static const char *const k_names[SHAPE_COUNT] = {"ellipse", "spiral in", "spiral out",
                                                     "triangle", "figure eight"};
    GameState *g = arena(BRUSH_STYLE_QUILL);
    g->shrine_count = 0; /* loops around the shrine follow a stricter rule, tested on its own */
    uint64_t rng = UINT64_C(0x656e736f);
    for (int shape = 0; shape < SHAPE_COUNT; ++shape) {
        int sealed = 0;
        for (int i = 0; i < 60; ++i) {
            sealed += draw_human_loop(g, (LoopShape)shape, &rng) ? 1 : 0;
        }
        TEST_ASSERT_GREATER_OR_EQUAL_INT_MESSAGE(59, sealed, k_names[shape]);
    }
    game_destroy(g);
}

/* Two seconds of back-and-forth over a drifting group, the way players swat shots. */
static bool draw_deflection_strokes(GameState *g, bool guard_arc, uint64_t *rng)
{
    clear_entities(g);
    enso_reset(g);
    Pen p = {.g = g};
    const float cx = rnd(rng, 400.0f, 880.0f);
    const float cy = rnd(rng, 240.0f, 480.0f);
    for (int i = 0; i < 4; ++i) {
        (void)sturdy(g, ENEMY_ARCHER, cx + rnd(rng, -60.0f, 60.0f), cy + rnd(rng, -60.0f, 60.0f));
    }
    const float rot = rnd(rng, 0.0f, TWO_PI);
    const float amp = rnd(rng, 35.0f, 150.0f);
    const float hz = rnd(rng, 1.6f, 4.5f);
    const float width = rnd(rng, 0.0f, 0.20f);
    const float phase = rnd(rng, 0.0f, TWO_PI);
    const float drift = rnd(rng, 0.0f, 130.0f);
    const float drift_a = rnd(rng, 0.0f, TWO_PI);
    const float span = rnd(rng, 0.5f, 1.5f);
    const float guard_r = rnd(rng, 85.0f, 160.0f);
    for (int k = 0; k < 120; ++k) {
        const float t = (float)k / 60.0f;
        const float w = TWO_PI * hz * t;
        if (guard_arc) {
            const float a = rot + span * sinf(0.4f * w);
            const float rr = guard_r + 14.0f * sinf(TWO_PI * 0.7f * t + phase);
            hand_to(&p, rng, 2.0f, 640.0f + rr * cosf(a), 360.0f + rr * sinf(a));
        } else {
            const float x = amp * sinf(w);
            const float y = amp * width * cosf(w + phase);
            hand_to(&p, rng, 2.0f, cx + x * cosf(rot) - y * sinf(rot) + cosf(drift_a) * drift * t,
                    cy + x * sinf(rot) + y * cosf(rot) + sinf(drift_a) * drift * t);
        }
    }
    if (p.seals == 0) {
        pen_lift(&p);
    }
    return p.seals > 0;
}

static void test_ordinary_deflection_strokes_rarely_seal(void)
{
    GameState *g = arena(BRUSH_STYLE_QUILL);
    g->shrine_count = 0;
    uint64_t rng = UINT64_C(0x7a69677a);
    int zigzag = 0;
    int guard = 0;
    for (int i = 0; i < 200; ++i) {
        zigzag += draw_deflection_strokes(g, false, &rng) ? 1 : 0;
        guard += draw_deflection_strokes(g, true, &rng) ? 1 : 0;
    }
    TEST_ASSERT_LESS_OR_EQUAL_INT(6, zigzag);
    TEST_ASSERT_LESS_OR_EQUAL_INT(1, guard);
    game_destroy(g);
}

static void test_preview_matches_what_closing_now_captures(void)
{
    GameState *g = arena(BRUSH_STYLE_HEAVY);
    uint64_t rng = UINT64_C(0x70726576);
    int checked = 0;
    for (int run = 0; run < 40; ++run) {
        clear_entities(g);
        enso_reset(g);
        for (int i = 0; i < 9; ++i) {
            (void)sturdy(g, ENEMY_ARCHER, rnd(&rng, 260.0f, 560.0f), rnd(&rng, 160.0f, 460.0f));
        }
        const float r = rnd(&rng, 60.0f, 120.0f);
        Pen p = {.g = g};
        for (float a = 0.0f; a < TWO_PI && p.seals == 0; a += 12.0f / r) {
            pen_to(&p, 410.0f + r * cosf(a), 310.0f + r * sinf(a));
            const EnsoState *e = &g->enso;
            if (e->closable && hypotf(e->close_x - p.x, e->close_y - p.y) < 0.8f * ENSO_LIFT_PX) {
                const int32_t preview = e->preview_count;
                pen_lift(&p);
                TEST_ASSERT_EQUAL_INT(preview > 0 ? 1 : 0, p.seals);
                TEST_ASSERT_EQUAL_INT32(preview, p.captured);
                ++checked;
                break;
            }
        }
    }
    TEST_ASSERT_GREATER_THAN_INT(30, checked);
    game_destroy(g);
}

static void test_fast_flicks_and_long_tails_still_close(void)
{
    GameState *g = arena(BRUSH_STYLE_QUILL);
    (void)sturdy(g, ENEMY_ARCHER, 420.0f, 320.0f);
    Pen p = {.g = g};
    /* A whole triangle in three pointer jumps of more than 250 px each. */
    pen_to(&p, 300.0f, 420.0f);
    pen_to(&p, 420.0f, 180.0f);
    pen_to(&p, 560.0f, 420.0f);
    pen_to(&p, 290.0f, 416.0f);
    TEST_ASSERT_EQUAL_INT(1, p.seals);
    TEST_ASSERT_EQUAL_INT32(1, p.captured);

    /* A tail far longer than the path buffer, then a loop. */
    clear_entities(g);
    enso_reset(g);
    (void)sturdy(g, ENEMY_ARCHER, 900.0f, 480.0f);
    p = (Pen){.g = g};
    pen_to(&p, 100.0f, 90.0f);
    for (int row = 0; row < 4; ++row) {
        pen_line(&p, (row & 1) ? 100.0f : 1180.0f, 90.0f + 60.0f * (float)row, 40.0f);
        pen_line(&p, p.x, p.y + 60.0f, 40.0f);
    }
    TEST_ASSERT_EQUAL_INT32(GAME_ENSO_PATH_CAP, g->enso.count);
    TEST_ASSERT_NOT_EQUAL_INT32(0, g->enso.head);
    pen_line(&p, 980.0f, 340.0f, 40.0f);
    pen_line(&p, 980.0f, 480.0f, 40.0f);
    pen_arc(&p, 900.0f, 480.0f, 80.0f, 0.0f, TWO_PI, 25.0f);
    TEST_ASSERT_EQUAL_INT(1, p.seals);
    TEST_ASSERT_FLOAT_WITHIN(6.0f, 80.0f, p.radius);
    game_destroy(g);
}

static void test_lifting_the_pen_only_closes_a_nearly_finished_loop(void)
{
    GameState *g = arena(BRUSH_STYLE_QUILL);
    (void)sturdy(g, ENEMY_ARCHER, 400.0f, 300.0f);
    Pen p = {.g = g};
    pen_arc(&p, 400.0f, 300.0f, 100.0f, 0.0f, 0.70f * TWO_PI, 12.0f);
    pen_lift(&p);
    TEST_ASSERT_EQUAL_INT(0, p.seals);
    /* The missing part drawn as a second stroke does not join the first. */
    pen_arc(&p, 400.0f, 300.0f, 100.0f, 0.70f * TWO_PI, 0.30f * TWO_PI, 12.0f);
    pen_lift(&p);
    TEST_ASSERT_EQUAL_INT(0, p.seals);

    pen_arc(&p, 400.0f, 300.0f, 100.0f, 0.0f, 0.92f * TWO_PI, 12.0f);
    TEST_ASSERT_EQUAL_INT(0, p.seals);
    pen_lift(&p);
    TEST_ASSERT_EQUAL_INT(1, p.seals);
    game_destroy(g);
}

static void test_loop_needs_a_wet_start_but_may_run_dry(void)
{
    GameState *g = arena(BRUSH_STYLE_QUILL);
    (void)sturdy(g, ENEMY_ARCHER, 400.0f, 300.0f);
    Pen p = {.g = g};
    g->player.dry = true;
    pen_arc(&p, 400.0f, 300.0f, 80.0f, 0.0f, TWO_PI, 12.0f);
    TEST_ASSERT_EQUAL_INT(0, p.seals);
    pen_lift(&p);

    g->player.dry = false;
    pen_arc(&p, 400.0f, 300.0f, 80.0f, 0.0f, 0.5f * TWO_PI, 12.0f);
    g->player.dry = true;
    pen_arc(&p, 400.0f, 300.0f, 80.0f, 0.5f * TWO_PI, 0.5f * TWO_PI, 12.0f);
    TEST_ASSERT_EQUAL_INT(1, p.seals);
    pen_lift(&p);

    TEST_ASSERT_TRUE(roguelike_grant_upgrade(g, UPG_DRY_MASTERY));
    g->player.dry = true;
    g->enso.cd = 0.0f;
    p.seals = 0;
    pen_arc(&p, 400.0f, 300.0f, 80.0f, 0.0f, TWO_PI, 12.0f);
    TEST_ASSERT_EQUAL_INT(1, p.seals);
    game_destroy(g);
}

static void test_cooldown_blocks_and_forgives_a_near_miss(void)
{
    GameState *g = arena(BRUSH_STYLE_QUILL);
    (void)sturdy(g, ENEMY_ARCHER, 400.0f, 300.0f);
    Pen p = {.g = g};
    g->enso.cd = 2.0f;
    pen_arc(&p, 400.0f, 300.0f, 80.0f, 0.0f, TWO_PI, 12.0f);
    pen_lift(&p);
    TEST_ASSERT_EQUAL_INT(0, p.seals);
    TEST_ASSERT_TRUE(g->enso.cd > 1.0f);

    pen_arc(&p, 400.0f, 300.0f, 80.0f, 0.0f, 0.90f * TWO_PI, 12.0f);
    g->enso.cd = 0.15f;
    pen_lift(&p);
    TEST_ASSERT_EQUAL_INT(1, p.seals);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, ENSO_CD_S + 0.15f - INK_FIXED_DT, g->enso.cd);
    game_destroy(g);
}

static float circle_strength(float r) { return enso_strength(0.5f * TWO_PI * r * r); }

static void test_seal_strength_rewards_tight_and_crowded_loops(void)
{
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 22.0f, enso_damage(circle_strength(90.0f), 1, false));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 33.0f, enso_damage(circle_strength(60.0f), 1, false));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 33.0f, enso_damage(circle_strength(90.0f), 3, false));
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 22.3f, enso_damage(circle_strength(110.0f), 3, false));
    for (int32_t n = 1; n < 7; ++n) {
        TEST_ASSERT_TRUE(enso_damage(0.8f, n + 1, false) > enso_damage(0.8f, n, false));
    }
    /* A lap wide enough to guard the shrine stays weaker even when it catches a whole crowd. */
    TEST_ASSERT_TRUE(enso_damage(circle_strength(200.0f), 7, false) <
                     0.5f * enso_damage(circle_strength(65.0f), 1, false));
    TEST_ASSERT_TRUE(enso_shot_power(circle_strength(200.0f), 7) <
                     0.5f * enso_shot_power(circle_strength(65.0f), 1));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 36.0f, enso_damage(circle_strength(60.0f), 7, true));

    TEST_ASSERT_EQUAL_FLOAT(0.0f, enso_hitstop(2));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.04f, enso_hitstop(3));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.10f, enso_hitstop(12));
}

static void test_captured_shots_fly_back_without_counting_as_just(void)
{
    GameState *g = arena(BRUSH_STYLE_HEAVY);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    const EntityId shot = game_debug_spawn_projectile(g, PROJ_ARROW, sx + 70.0f, sy, -250.0f, 0.0f);
    const EntityId orb =
        game_debug_spawn_projectile(g, PROJ_STORM_ORB, sx, sy - 80.0f, 0.0f, 210.0f);
    const float ink0 = g->player.ink = 60.0f;
    Pen p = {.g = g};
    /* Two lone threats are not enough for a loop around the shrine itself. */
    pen_arc(&p, sx, sy, 110.0f, 0.0f, TWO_PI, 14.0f);
    TEST_ASSERT_EQUAL_INT(0, p.seals);
    TEST_ASSERT_TRUE(g->enso.closable);
    TEST_ASSERT_EQUAL_INT32(0, g->enso.preview_count);
    pen_lift(&p);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, g->enso.cd);

    (void)game_debug_spawn_projectile(g, PROJ_ARROW, sx, sy + 60.0f, 0.0f, -250.0f);
    pen_arc(&p, sx, sy, 110.0f, 0.0f, TWO_PI, 14.0f);
    TEST_ASSERT_EQUAL_INT(1, p.seals);
    TEST_ASSERT_EQUAL_INT32(3, p.captured);
    TEST_ASSERT_EQUAL_INT(3, count_events(g, EV_DEFLECT, EVF_ENSO));
    TEST_ASSERT_EQUAL_INT(0, count_events(g, EV_DEFLECT, EVF_DEFLECT_JUST));
    TEST_ASSERT_TRUE(game_proj(g, shot)->deflected);
    TEST_ASSERT_FALSE(game_proj(g, shot)->just);
    TEST_ASSERT_TRUE(game_velocity(g, shot)->vx > 400.0f);
    TEST_ASSERT_TRUE(game_velocity(g, orb)->vy < -400.0f);
    TEST_ASSERT_TRUE(game_proj(g, orb)->electrified);
    TEST_ASSERT_FLOAT_WITHIN(0.03f, enso_shot_power(circle_strength(110.0f), 3),
                             game_proj(g, shot)->seal_power);
    TEST_ASSERT_EQUAL_INT32(3, g->run.stats.deflects);
    TEST_ASSERT_EQUAL_INT32(0, g->run.stats.just_deflects);
    TEST_ASSERT_EQUAL_FLOAT(ink0, g->player.ink);
    game_destroy(g);
}

static void test_bosses_and_heavies_shrug_off_the_stun(void)
{
    GameState *g = arena(BRUSH_STYLE_HEAVY);
    const EntityId boss = sturdy(g, ENEMY_BOSS_TENGU, 400.0f, 300.0f);
    const EntityId oni = sturdy(g, ENEMY_STONE_ONI, 440.0f, 340.0f);
    Pen p = {.g = g};
    pen_arc(&p, 410.0f, 310.0f, 100.0f, 0.0f, TWO_PI, 14.0f);
    TEST_ASSERT_EQUAL_INT(1, p.seals);
    TEST_ASSERT_EQUAL_INT32(2, p.captured);
    TEST_ASSERT_LESS_THAN_INT32(100000, game_health(g, boss)->hp);
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(100000 - 36, game_health(g, boss)->hp);
    TEST_ASSERT_LESS_THAN_INT32(100000, game_health(g, oni)->hp);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, game_status(g, boss)->stun_t);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, game_status(g, oni)->stun_t);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 14.0f * circle_strength(100.0f), game_boss(g, boss)->stagger);

    game_health_mut(g, boss)->invuln_t = 1.0f;
    g->enso.cd = 0.0f;
    ecs_destroy(&g->ecs, oni);
    ecs_flush_destroy(&g->ecs);
    p = (Pen){.g = g};
    pen_arc(&p, 410.0f, 310.0f, 100.0f, 0.0f, TWO_PI, 14.0f);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, p.seals, "an invulnerable boss must not eat the cooldown");
    game_destroy(g);
}

static void test_each_brush_seals_in_its_own_way(void)
{
    for (int style = 0; style < BRUSH_STYLE_COUNT; ++style) {
        GameState *g = arena((BrushStyleId)style);
        const EntityId a = sturdy(g, ENEMY_UMBRELLA, 370.0f, 300.0f);
        const EntityId b = sturdy(g, ENEMY_UMBRELLA, 430.0f, 300.0f);
        Pen p = {.g = g};
        pen_arc(&p, 400.0f, 300.0f, 80.0f, 0.0f, TWO_PI, 14.0f);
        TEST_ASSERT_EQUAL_INT(1, p.seals);
        float dye[FLUID_MAX_CHANNELS] = {0};
        fluid_sample(&g->fluid, 400.0f, 300.0f, NULL, NULL, dye);
        float ring[FLUID_MAX_CHANNELS] = {0};
        fluid_sample(&g->fluid, 400.0f, 380.0f, NULL, NULL, ring);
        TEST_ASSERT_TRUE_MESSAGE(ring[0] > 0.5f, "the seal must leave visible ink");

        const bool heavy = style == BRUSH_STYLE_HEAVY;
        TEST_ASSERT_EQUAL_INT(heavy, game_velocity(g, a)->vx < -300.0f);
        TEST_ASSERT_EQUAL_INT(heavy, game_velocity(g, b)->vx > 300.0f);
        TEST_ASSERT_EQUAL_INT(heavy, game_status(g, a)->knockback_t > 0.0f);
        TEST_ASSERT_EQUAL_INT(style == BRUSH_STYLE_EMBER, dye[1] > 0.42f);
        TEST_ASSERT_EQUAL_INT(style == BRUSH_STYLE_QUILL ? 2 : 0,
                              count_events(g, EV_STORM_ZAP, 0u));
        TEST_ASSERT_EQUAL_INT(style == BRUSH_STYLE_QUILL, ring[2] > 0.3f);
        game_destroy(g);
    }
}

static void test_kills_inside_the_loop_are_credited_to_it(void)
{
    GameState *g = arena(BRUSH_STYLE_HEAVY);
    (void)game_debug_spawn_enemy(g, ENEMY_ARCHER, 380.0f, 300.0f);
    (void)game_debug_spawn_enemy(g, ENEMY_LANTERN_FIRE, 420.0f, 300.0f);
    Pen p = {.g = g};
    pen_arc(&p, 400.0f, 300.0f, 70.0f, 0.0f, TWO_PI, 14.0f);
    TEST_ASSERT_EQUAL_INT(1, p.seals);
    TEST_ASSERT_EQUAL_INT(2, count_events(g, EV_KILL, EVF_ENSO));
    TEST_ASSERT_EQUAL_INT32(2, g->run.kills);
    game_destroy(g);
}

static void test_shots_turned_inside_the_ring_pay_out_and_hit_harder(void)
{
    static const float k_inside = 100.0f;
    static const float k_outside = 180.0f;
    for (int inside = 0; inside < 2; ++inside) {
        GameState *g = arena(BRUSH_STYLE_HEAVY);
        const float sx = g->shrines[0].x;
        const float sy = g->shrines[0].y;
        const float d = inside ? k_inside : k_outside;
        const EntityId shot = game_debug_spawn_projectile(g, PROJ_ARROW, sx + d, sy, -250.0f, 0.0f);
        g->player.ink = 80.0f;
        g->player.aim_x = 1.0f;
        g->player.aim_y = 0.0f;
        g->run.chain = 2;
        g->run.chain_t = 1.0f;
        const float cost = player_skills_gale_cost(g);
        const BrushInput in = {.pmx = sx, .pmy = sy, .mx = sx, .my = sy, .gale = true};
        g->player.idle_t = 0.0f;
        g->internal.ink_regen_pause_t = 1.0f;
        player_skills_step(g, &in);

        const ProjComp *proj = game_proj(g, shot);
        TEST_ASSERT_TRUE(proj->deflected);
        TEST_ASSERT_EQUAL_INT(inside, proj->just);
        TEST_ASSERT_EQUAL_INT(inside, count_events(g, EV_DEFLECT, EVF_DEFLECT_JUST));
        TEST_ASSERT_EQUAL_INT32(1, g->run.stats.deflects);
        TEST_ASSERT_EQUAL_INT32(inside, g->run.stats.just_deflects);
        TEST_ASSERT_FLOAT_WITHIN(1e-3f, 80.0f - cost + (inside ? JUST_INK_REWARD : 0.0f),
                                 g->player.ink);
        TEST_ASSERT_FLOAT_WITHIN(1e-3f, 1.0f - INK_FIXED_DT + (inside ? JUST_CHAIN_GRACE_S : 0.0f),
                                 g->run.chain_t);
        TEST_ASSERT_EQUAL_INT32(inside ? 40 : 20, projectiles_returned_damage(proj, ENEMY_ARCHER));
        TEST_ASSERT_FLOAT_WITHIN(1.0f, inside ? 648.0f : 480.0f, game_velocity(g, shot)->vx);
        game_destroy(g);
    }
}

static void test_only_the_quill_charges_its_just_shots_with_lightning(void)
{
    for (int style = 0; style < BRUSH_STYLE_COUNT; ++style) {
        for (int inside = 0; inside < 2; ++inside) {
            GameState *g = arena((BrushStyleId)style);
            const float sx = g->shrines[0].x;
            const float sy = g->shrines[0].y;
            const EntityId shot = game_debug_spawn_projectile(
                g, PROJ_ARROW, sx + (inside ? 100.0f : 180.0f), sy, -250.0f, 0.0f);
            g->player.ink = 80.0f;
            g->player.aim_x = 1.0f;
            g->player.aim_y = 0.0f;
            const BrushInput in = {.pmx = sx, .pmy = sy, .mx = sx, .my = sy, .gale = true};
            player_skills_step(g, &in);
            TEST_ASSERT_TRUE(game_proj(g, shot)->deflected);
            TEST_ASSERT_EQUAL_INT(style == (int)BRUSH_STYLE_QUILL && inside,
                                  game_proj(g, shot)->electrified);
            game_destroy(g);
        }
    }
}

static void test_relic_gales_and_leftover_ink_are_never_just(void)
{
    GameState *g = arena(BRUSH_STYLE_HEAVY);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    const EntityId shot = game_debug_spawn_projectile(g, PROJ_ARROW, sx + 90.0f, sy, -250.0f, 0.0f);
    const EntityId foe = game_debug_spawn_enemy(g, ENEMY_UMBRELLA, sx + 100.0f, sy + 10.0f);
    g->player.ink = 50.0f;
    player_skills_cast_free_gale(g, sx, sy, 1.0f, 0.0f);
    TEST_ASSERT_TRUE(game_proj(g, shot)->deflected);
    TEST_ASSERT_FALSE(game_proj(g, shot)->just);
    TEST_ASSERT_TRUE(game_status(g, foe)->knockback_t > 0.0f);
    TEST_ASSERT_EQUAL_INT(0, count_events(g, EV_DEFLECT, EVF_DEFLECT_JUST));
    TEST_ASSERT_EQUAL_INT32(1, g->run.stats.deflects);
    TEST_ASSERT_EQUAL_FLOAT(50.0f, g->player.ink);

    /* An old current without the brush near it turns the shot, but it is not a 見切り. */
    clear_entities(g);
    fluid_reset(&g->fluid);
    g->run.stats.deflects = 0;
    const EntityId late =
        game_debug_spawn_projectile(g, PROJ_ARROW, sx + 125.0f, sy, -250.0f, 0.0f);
    static const float k_ink[FLUID_MAX_CHANNELS] = {0.6f, 0.0f, 0.0f, 0.0f};
    for (int t = 0; t < 40 && g->run.stats.deflects == 0; ++t) {
        fluid_splat(&g->fluid, sx + 95.0f, sy, 6.0f, 0.0f, -30.0f, k_ink);
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_EQUAL_INT32(1, g->run.stats.deflects);
    TEST_ASSERT_EQUAL_INT32(0, g->run.stats.just_deflects);
    (void)late;
    game_destroy(g);
}

static void test_returned_damage_combines_bonuses_and_caps_on_bosses(void)
{
    ProjComp shot = {.kind = PROJ_ARROW, .deflected = true};
    TEST_ASSERT_EQUAL_INT32(20, projectiles_returned_damage(&shot, ENEMY_ARCHER));
    shot.blessed = true;
    TEST_ASSERT_EQUAL_INT32(32, projectiles_returned_damage(&shot, ENEMY_ARCHER));
    TEST_ASSERT_EQUAL_INT32(26, projectiles_returned_damage(&shot, ENEMY_BOSS_NUE));
    shot.just = true;
    TEST_ASSERT_EQUAL_INT32(64, projectiles_returned_damage(&shot, ENEMY_ARCHER));
    TEST_ASSERT_EQUAL_INT32(42, projectiles_returned_damage(&shot, ENEMY_BOSS_NUE));
    TEST_ASSERT_EQUAL_INT32(42, projectiles_returned_damage(&shot, ENEMY_BOSS_RYU_ORB));
    shot.burning = true;
    TEST_ASSERT_EQUAL_INT32(60, projectiles_returned_damage(&shot, ENEMY_BOSS_RYU));
    shot.blessed = false;
    TEST_ASSERT_EQUAL_INT32(80, projectiles_returned_damage(&shot, ENEMY_ARCHER));
    shot.burning = false;
    shot.just = false;
    shot.seal_power = 0.5f;
    TEST_ASSERT_EQUAL_INT32(10, projectiles_returned_damage(&shot, ENEMY_ARCHER));
}

static void test_just_shot_pierces_one_more_target(void)
{
    for (int just = 0; just < 2; ++just) {
        GameState *g = arena(BRUSH_STYLE_HEAVY);
        const EntityId first = sturdy(g, ENEMY_ARCHER, 500.0f, 200.0f);
        const EntityId second = sturdy(g, ENEMY_ARCHER, 600.0f, 200.0f);
        const EntityId shot =
            game_debug_spawn_projectile(g, PROJ_ARROW, 420.0f, 200.0f, 500.0f, 0.0f);
        game_proj_mut(g, shot)->deflected = true;
        game_proj_mut(g, shot)->just = just != 0;
        for (int t = 0; t < 30; ++t) {
            projectiles_step(g);
            ecs_flush_destroy(&g->ecs);
        }
        TEST_ASSERT_EQUAL_INT32(just ? 100000 - 40 : 100000 - 20, game_health(g, first)->hp);
        TEST_ASSERT_EQUAL_INT32(just ? 100000 - 40 : 100000, game_health(g, second)->hp);
        TEST_ASSERT_FALSE(ecs_is_alive(&g->ecs, shot));
        game_destroy(g);
    }
}

static void test_knocking_back_a_light_rusher_in_the_ring_pays_once(void)
{
    GameState *g = arena(BRUSH_STYLE_HEAVY);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    const EntityId foe = sturdy(g, ENEMY_UMBRELLA, sx + 95.0f, sy);
    const EntityId wisp = sturdy(g, ENEMY_HITODAMA, sx - 95.0f, sy);
    g->player.ink = 80.0f;
    int parries = 0;
    /* Several quick strokes up and down through both of them. */
    float y = sy + 70.0f;
    for (int t = 0; t < 60; ++t) {
        const float ny = sy + 70.0f * cosf(0.35f * (float)(t + 1));
        const float x = sx + ((t / 30) % 2 == 0 ? 95.0f : -95.0f);
        game_transform_mut(g, foe)->x = sx + 95.0f;
        game_transform_mut(g, foe)->y = sy;
        /* The strokes may well blow the soul out; that must not pay as a parry either. */
        TransformComp *wisp_tr = game_transform_mut(g, wisp);
        if (wisp_tr != NULL) {
            wisp_tr->x = sx - 95.0f;
            wisp_tr->y = sy;
            TEST_ASSERT_EQUAL_FLOAT(0.0f, game_status(g, wisp)->parry_cd);
        }
        const BrushInput in = {.pmx = x, .pmy = y, .mx = x, .my = ny, .paint = true};
        game_step(g, &in, NULL);
        parries += count_events(g, EV_DEFLECT, EVF_DEFLECT_JUST | EVF_DEFLECT_RUSHER);
        y = ny;
    }
    TEST_ASSERT_EQUAL_INT(1, parries);
    TEST_ASSERT_TRUE(game_status(g, foe)->parry_cd > 0.0f);
    TEST_ASSERT_EQUAL_INT32(0, g->run.stats.deflects);
    game_destroy(g);
}

typedef enum { STROKE_HEAD_ON = 0, STROKE_ACROSS, STROKE_SLANTED } StrokeAngle;

/* One 170 px stroke drawn over an arrow as it passes 90 px from the shrine. */
static bool stroke_turns_arrow(BrushStyleId style, StrokeAngle angle, float speed, bool dry,
                               bool *out_just)
{
    static const float k_angle[3] = {0.0f, -1.5708f, -0.7854f};
    GameState *g = arena(style);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    const EntityId shot =
        game_debug_spawn_projectile(g, PROJ_ARROW, sx + 230.0f, sy, -250.0f, 0.0f);
    const float dx = cosf(k_angle[angle]);
    const float dy = sinf(k_angle[angle]);
    const float len = 170.0f;
    const float t0 = (230.0f - 110.0f) / 250.0f - 0.5f * len / speed;
    bool turned = false;
    for (int t = 0; t < 90 && ecs_is_alive(&g->ecs, shot) && !turned; ++t) {
        const float t1 = (float)t * INK_FIXED_DT;
        const float a = ink_clampf((t1 - INK_FIXED_DT - t0) * speed, 0.0f, len) - 0.5f * len;
        const float b = ink_clampf((t1 - t0) * speed, 0.0f, len) - 0.5f * len;
        const BrushInput in = {.pmx = sx + 90.0f + dx * a,
                               .pmy = sy + dy * a,
                               .mx = sx + 90.0f + dx * b,
                               .my = sy + dy * b,
                               .paint = b > a};
        g->player.ink = dry ? 12.0f : g->player.ink;
        game_step(g, &in, NULL);
        const GameEvent *ev = find_event(g, EV_DEFLECT, 0u);
        if (ev != NULL) {
            turned = true;
            *out_just = (ev->flags & EVF_DEFLECT_JUST) != 0u;
        }
    }
    game_destroy(g);
    return turned;
}

static void test_a_wet_stroke_over_a_shot_turns_it_for_every_brush(void)
{
    for (int style = 0; style < BRUSH_STYLE_COUNT; ++style) {
        for (int angle = STROKE_HEAD_ON; angle <= STROKE_SLANTED; ++angle) {
            char msg[64];
            (void)snprintf(msg, sizeof msg, "style %d angle %d", style, angle);
            bool just = false;
            TEST_ASSERT_TRUE_MESSAGE(
                stroke_turns_arrow((BrushStyleId)style, (StrokeAngle)angle, 800.0f, false, &just),
                msg);
            TEST_ASSERT_TRUE_MESSAGE(just, msg);
        }
        bool just = false;
        TEST_ASSERT_FALSE(
            stroke_turns_arrow((BrushStyleId)style, STROKE_ACROSS, 800.0f, true, &just));
    }
}

static void test_a_stroke_held_through_a_hitstop_has_no_hole(void)
{
    GameState *g = arena(BRUSH_STYLE_HEAVY);
    float x = 300.0f;
    float before = 0.0f;
    for (int t = 0; t < 13; ++t) {
        if (t == 6) {
            g->hitstop_t = 0.095f;
            before = x;
        }
        const BrushInput in = {
            .pmx = x, .pmy = 200.0f, .mx = x + 20.0f, .my = 200.0f, .paint = true};
        game_step(g, &in, NULL);
        x += 20.0f;
    }
    TEST_ASSERT_EQUAL_FLOAT(0.0f, g->hitstop_t);
    float dye[FLUID_MAX_CHANNELS] = {0};
    fluid_sample(&g->fluid, before + 60.0f, 200.0f, NULL, NULL, dye);
    TEST_ASSERT_TRUE(dye[0] > 0.20f);

    /* Lifting the brush during the freeze starts a new stroke instead of bridging to it. */
    fluid_reset(&g->fluid);
    g->hitstop_t = 0.095f;
    for (int t = 0; t < 6; ++t) {
        game_step(g, NULL, NULL);
    }
    const BrushInput hover = {.pmx = 800.0f, .pmy = 500.0f, .mx = 800.0f, .my = 500.0f};
    game_step(g, &hover, NULL);
    const BrushInput fresh = {
        .pmx = 800.0f, .pmy = 500.0f, .mx = 820.0f, .my = 500.0f, .paint = true};
    game_step(g, &fresh, NULL);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 800.0f, g->internal.stroke_x0);
    game_destroy(g);
}

static void test_hints_wait_for_the_moment_they_help(void)
{
    GameState *g = arena(BRUSH_STYLE_HEAVY);
    const uint32_t enso_bit = UINT32_C(1) << (uint32_t)HINT_ENSO;
    const uint32_t just_bit = UINT32_C(1) << (uint32_t)HINT_JUST_DEFLECT;
    (void)sturdy(g, ENEMY_ARCHER, 300.0f, 300.0f);
    (void)sturdy(g, ENEMY_ARCHER, 360.0f, 300.0f);
    const EntityId third = sturdy(g, ENEMY_ARCHER, 800.0f, 300.0f);
    g->run.wave_index = 1;
    hints_check_tick(g);
    TEST_ASSERT_EQUAL_UINT32(0u, g->internal.triggered_hints_mask & enso_bit);
    game_transform_mut(g, third)->x = 330.0f;
    g->run.wave_index = 0;
    hints_check_tick(g);
    TEST_ASSERT_EQUAL_UINT32(0u, g->internal.triggered_hints_mask & enso_bit);
    g->run.wave_index = 1;
    hints_check_tick(g);
    TEST_ASSERT_EQUAL_UINT32(enso_bit, g->internal.triggered_hints_mask & enso_bit);

    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    (void)game_debug_spawn_projectile(g, PROJ_ARROW, sx + 100.0f, sy, -250.0f, 0.0f);
    hints_check_tick(g);
    TEST_ASSERT_EQUAL_UINT32(0u, g->internal.triggered_hints_mask & just_bit);
    g->run.stats.deflects = 4;
    hints_check_tick(g);
    TEST_ASSERT_EQUAL_UINT32(just_bit, g->internal.triggered_hints_mask & just_bit);
    game_destroy(g);
}

static void test_new_state_reaches_the_hash(void)
{
    GameState *g = arena(BRUSH_STYLE_HEAVY);
    const EntityId foe = sturdy(g, ENEMY_ARCHER, 300.0f, 300.0f);
    const EntityId shot = game_debug_spawn_projectile(g, PROJ_ARROW, 500.0f, 200.0f, 250.0f, 0.0f);
    uint64_t prev = game_hash(g);
    float *const fields[] = {
        &game_status_mut(g, foe)->brush_touch_t,
        &game_status_mut(g, foe)->parry_cd,
        &game_proj_mut(g, shot)->brush_touch_t,
        &game_proj_mut(g, shot)->seal_power,
        &g->enso.cd,
    };
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
        *fields[i] += 0.25f;
        const uint64_t next = game_hash(g);
        TEST_ASSERT_TRUE_MESSAGE(next != prev, "field missing from the hash");
        prev = next;
    }
    ++g->internal.brush_tick;
    TEST_ASSERT_TRUE(game_hash(g) != prev);
    game_destroy(g);
}

typedef struct {
    int32_t dealt;
    int32_t seals;
    float ink;
} LoopYield;

/* Fifteen seconds against a fixed crowd: a pack beside the shrine plus arrows from both sides. */
static LoopYield loop_strategy(float cx_off, float r)
{
    GameState *g = arena(BRUSH_STYLE_HEAVY);
    const float sx = g->shrines[0].x;
    const float sy = g->shrines[0].y;
    static const float k_pack[4][2] = {
        {-150.0f, -30.0f}, {-190.0f, 20.0f}, {-140.0f, 40.0f}, {130.0f, 90.0f}};
    EntityId foes[4];
    for (int i = 0; i < 4; ++i) {
        foes[i] = sturdy(g, ENEMY_ARCHER, sx + k_pack[i][0], sy + k_pack[i][1]);
    }
    LoopYield y = {0};
    float a = 0.0f;
    for (int t = 0; t < 900; ++t) {
        g->shrines[0].hp = g->shrines[0].max_hp;
        for (int i = 0; i < 4; ++i) {
            game_transform_mut(g, foes[i])->x = sx + k_pack[i][0];
            game_transform_mut(g, foes[i])->y = sy + k_pack[i][1];
        }
        const float na = a + 15.0f / r;
        /* Unlimited ink for both, so the ring is not held back by its own appetite. */
        g->player.ink = g->player.ink_max;
        const bool draw = g->enso.cd <= 1.0f || cx_off == 0.0f;
        const BrushInput in = {.pmx = sx + cx_off + r * cosf(a),
                               .pmy = sy + r * sinf(a),
                               .mx = sx + cx_off + r * cosf(na),
                               .my = sy + r * sinf(na),
                               .paint = draw};
        const float ink0 = g->player.ink;
        int32_t hp0 = 0;
        for (int i = 0; i < 4; ++i) {
            hp0 += game_health(g, foes[i])->hp;
        }
        const bool frozen = g->hitstop_t > 0.0f;
        game_step(g, &in, NULL);
        a = frozen ? a : na;
        y.ink += fmaxf(0.0f, ink0 - g->player.ink);
        for (int i = 0; i < 4; ++i) {
            hp0 -= game_health(g, foes[i])->hp;
        }
        if (find_event(g, EV_ENSO, 0u) != NULL) {
            ++y.seals;
            y.dealt += hp0;
        }
    }
    game_destroy(g);
    return y;
}

static void test_ringing_the_shrine_loses_to_aimed_loops(void)
{
    const LoopYield aimed = loop_strategy(-160.0f, 65.0f);
    const LoopYield ring = loop_strategy(0.0f, 230.0f);
    char msg[128];
    (void)snprintf(msg, sizeof msg, "aimed %d dmg %d seals %.0f ink, ring %d dmg %d seals %.0f ink",
                   aimed.dealt, aimed.seals, (double)aimed.ink, ring.dealt, ring.seals,
                   (double)ring.ink);
    TEST_ASSERT_GREATER_OR_EQUAL_INT32_MESSAGE(2, ring.seals, msg);
    TEST_ASSERT_GREATER_THAN_INT32_MESSAGE(ring.dealt * 2, aimed.dealt, msg);
    TEST_ASSERT_TRUE_MESSAGE(aimed.ink < ring.ink, msg);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_closed_loop_seals_everything_inside_once);
    RUN_TEST(test_concave_loop_leaves_the_notch_out);
    RUN_TEST(test_empty_loop_is_free_and_keeps_the_path);
    RUN_TEST(test_too_small_loops_and_straight_strokes_do_nothing);
    RUN_TEST(test_wobbly_human_loops_seal);
    RUN_TEST(test_ordinary_deflection_strokes_rarely_seal);
    RUN_TEST(test_preview_matches_what_closing_now_captures);
    RUN_TEST(test_fast_flicks_and_long_tails_still_close);
    RUN_TEST(test_lifting_the_pen_only_closes_a_nearly_finished_loop);
    RUN_TEST(test_loop_needs_a_wet_start_but_may_run_dry);
    RUN_TEST(test_cooldown_blocks_and_forgives_a_near_miss);
    RUN_TEST(test_seal_strength_rewards_tight_and_crowded_loops);
    RUN_TEST(test_captured_shots_fly_back_without_counting_as_just);
    RUN_TEST(test_bosses_and_heavies_shrug_off_the_stun);
    RUN_TEST(test_each_brush_seals_in_its_own_way);
    RUN_TEST(test_kills_inside_the_loop_are_credited_to_it);
    RUN_TEST(test_shots_turned_inside_the_ring_pay_out_and_hit_harder);
    RUN_TEST(test_only_the_quill_charges_its_just_shots_with_lightning);
    RUN_TEST(test_relic_gales_and_leftover_ink_are_never_just);
    RUN_TEST(test_returned_damage_combines_bonuses_and_caps_on_bosses);
    RUN_TEST(test_just_shot_pierces_one_more_target);
    RUN_TEST(test_knocking_back_a_light_rusher_in_the_ring_pays_once);
    RUN_TEST(test_a_wet_stroke_over_a_shot_turns_it_for_every_brush);
    RUN_TEST(test_a_stroke_held_through_a_hitstop_has_no_hole);
    RUN_TEST(test_hints_wait_for_the_moment_they_help);
    RUN_TEST(test_new_state_reaches_the_hash);
    RUN_TEST(test_ringing_the_shrine_loses_to_aimed_loops);
    return UNITY_END();
}
