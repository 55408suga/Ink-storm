#include "ecs.h"
#include "enemies/boss_break.h"
#include "render.h"
#include "unity.h"
#include "vfx_rules.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>

void setUp(void) {}

void tearDown(void) {}

static void test_only_milestones_bypass_the_major_effect_budget(void)
{
    for (int t = 0; t < (int)EV_TYPE_COUNT; ++t) {
        const GameEventType type = (GameEventType)t;
        const bool milestone =
            type == EV_WAVE_CLEAR || type == EV_ACT_CLEAR || type == EV_BOSS_ENTER;
        TEST_ASSERT_EQUAL(milestone, vfx_event_bypasses_fx_budget(type));
    }
}

static void test_seal_ranking_prefers_priority_then_newest(void)
{
    const VfxSealRank seals[] = {
        {.active = true, .priority = 1, .age = 0.05f}, {.active = true, .priority = 3, .age = 0.4f},
        {.active = false, .priority = 3, .age = 0.0f}, {.active = true, .priority = 2, .age = 0.3f},
        {.active = true, .priority = 1, .age = 0.01f}, {.active = true, .priority = 3, .age = 0.1f},
    };
    int32_t out[2];
    TEST_ASSERT_EQUAL_INT32(2, vfx_rank_top_two(seals, 6, out));
    TEST_ASSERT_EQUAL_INT32(5, out[0]);
    TEST_ASSERT_EQUAL_INT32(1, out[1]);

    TEST_ASSERT_EQUAL_INT32(2, vfx_rank_top_two(seals, 5, out));
    TEST_ASSERT_EQUAL_INT32(1, out[0]);
    TEST_ASSERT_EQUAL_INT32(3, out[1]);

    TEST_ASSERT_EQUAL_INT32(1, vfx_rank_top_two(seals, 1, out));
    TEST_ASSERT_EQUAL_INT32(0, out[0]);
    TEST_ASSERT_EQUAL_INT32(-1, out[1]);
}

static void test_enemy_intro_only_runs_while_it_can_be_seen(void)
{
    for (int p = RUN_PHASE_PLAYING; p <= RUN_PHASE_GAME_OVER; ++p) {
        TEST_ASSERT_EQUAL(p == RUN_PHASE_PLAYING, vfx_enemy_intro_shown_in((RunPhase)p));
    }
}

static void assert_thunderburst_fx(VfxThunderburstFx fx, bool full, bool callout, float amp,
                                   float dur)
{
    TEST_ASSERT_EQUAL(full, fx.full_burst);
    TEST_ASSERT_EQUAL(callout, fx.show_callout);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, amp, fx.shake_amp);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, dur, fx.shake_dur);
}

static void test_thunderburst_chain_spaces_out_enso_callout_and_softens_shake(void)
{
    VfxThunderburstThrottle st = {0};
    const float tick = 1.0f / 60.0f;

    assert_thunderburst_fx(vfx_thunderburst_throttle_consume(&st), true, true, 4.2f, 0.16f);

    vfx_thunderburst_throttle_update(&st, tick);
    assert_thunderburst_fx(vfx_thunderburst_throttle_consume(&st), false, false, 0.0f, 0.0f);

    vfx_thunderburst_throttle_update(&st, 0.45f - tick);
    assert_thunderburst_fx(vfx_thunderburst_throttle_consume(&st), true, false, 0.0f, 0.0f);

    vfx_thunderburst_throttle_update(&st, 0.25f);
    assert_thunderburst_fx(vfx_thunderburst_throttle_consume(&st), false, false, 2.0f, 0.10f);

    vfx_thunderburst_throttle_update(&st, 1.41f);
    assert_thunderburst_fx(vfx_thunderburst_throttle_consume(&st), true, true, 4.2f, 0.16f);
}

static void test_thunderburst_throttle_tolerates_null_and_non_finite_or_non_positive_dt(void)
{
    assert_thunderburst_fx(vfx_thunderburst_throttle_consume(NULL), true, true, 4.2f, 0.16f);
    vfx_thunderburst_throttle_update(NULL, 0.5f);

    VfxThunderburstThrottle st = {0};
    (void)vfx_thunderburst_throttle_consume(&st);
    const VfxThunderburstThrottle armed = st;
    vfx_thunderburst_throttle_update(&st, 0.0f);
    vfx_thunderburst_throttle_update(&st, -1.0f);
    vfx_thunderburst_throttle_update(&st, NAN);
    vfx_thunderburst_throttle_update(&st, INFINITY);
    vfx_thunderburst_throttle_update(&st, -INFINITY);
    TEST_ASSERT_EQUAL_MEMORY(&armed, &st, sizeof st);
}

static void test_shrine_bar_style_full_damaged_alert_hit_and_reduce_flash(void)
{
    typedef struct {
        int32_t hp;
        int32_t max_hp;
        float hit_t;
        float time_s;
        bool reduce_flash;
        bool visible;
        float alpha;
        float scale;
        bool alert;
    } Case;

    /* At t = 0.25 / 2.2 s, sin(2*pi*2.2*t) == +1.0 -> wave == 1.0. */
    const float peak_t = 0.25f / 2.2f;
    const Case cases[] = {
        {0, 8, 0.0f, 0.0f, false, false, 0.0f, 1.0f, false},
        {5, 0, 0.0f, 0.0f, false, false, 0.0f, 1.0f, false},
        {8, 8, 0.0f, 0.0f, false, true, 0.50f, 1.0f, false},
        {6, 8, 0.0f, 0.0f, false, true, 0.80f, 1.0f, false},
        {3, 8, 0.0f, peak_t, false, true, 1.00f, 1.04f, true},
        {3, 8, 0.0f, peak_t, true, true, 0.88f, 1.00f, true},
        {5, 8, 0.45f, 0.0f, false, true, 0.95f, 1.25f, false},
        {2, 8, 0.45f, 0.0f, true, true, 0.95f, 1.00f, true},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        const VfxShrineBar got = vfx_shrine_bar_style(cases[i].hp, cases[i].max_hp, cases[i].hit_t,
                                                      cases[i].time_s, cases[i].reduce_flash);
        TEST_ASSERT_EQUAL(cases[i].visible, got.visible);
        TEST_ASSERT_EQUAL(cases[i].alert, got.alert);
        TEST_ASSERT_FLOAT_WITHIN(1e-4f, cases[i].alpha, got.alpha);
        TEST_ASSERT_FLOAT_WITHIN(1e-4f, cases[i].scale, got.scale);
    }
}

static void test_boss_cue_covers_every_boss_phase_and_break_and_hides_outside_boss_play(void)
{
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_NONE, vfx_boss_cue(NULL));

    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* Non-boss wave hides the cue. */
    game_debug_start_wave(g, 0);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_NONE, vfx_boss_cue(g));

    /* Act 1 Tengu: P1, P2, Break, and hidden outside RUN_PHASE_PLAYING. */
    game_debug_start_act(g, 0);
    game_debug_start_wave(g, GAME_BOSS_WAVE_INDEX);
    BossComp *tb = game_boss_mut(g, g->run.boss_id);
    TEST_ASSERT_NOT_NULL(tb);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_TENGU_P1, vfx_boss_cue(g));
    tb->phase_idx = 1;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_TENGU_P2, vfx_boss_cue(g));
    tb->break_t = 1.5f;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_BREAK, vfx_boss_cue(g));
    g->phase = RUN_PHASE_REWARD;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_NONE, vfx_boss_cue(g));

    /* Act 2 Nue: moving, grounded, Break. */
    game_debug_start_act(g, 1);
    game_debug_start_wave(g, GAME_BOSS_WAVE_INDEX);
    EnemyComp *nen = game_enemy_mut(g, g->run.boss_id);
    BossComp *nb = game_boss_mut(g, g->run.boss_id);
    TEST_ASSERT_NOT_NULL(nen);
    TEST_ASSERT_NOT_NULL(nb);
    nen->ai_state = 2;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_NUE_MOVING, vfx_boss_cue(g));
    nen->ai_state = 1;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_NUE_GROUNDED, vfx_boss_cue(g));
    nb->break_t = 1.0f;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_BREAK, vfx_boss_cue(g));

    /* Act 3 Ippitsu-Ryu: P1, P1 orb-break flinch, P2, P3, and Stance Break. */
    game_debug_start_act(g, 2);
    game_debug_start_wave(g, GAME_BOSS_WAVE_INDEX);
    BossComp *rb = game_boss_mut(g, g->run.boss_id);
    TEST_ASSERT_NOT_NULL(rb);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_RYU_P1, vfx_boss_cue(g));
    rb->break_t = 1.8f;
    rb->break_kind = (int32_t)BOSS_BREAK_FLINCH;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_RYU_FLINCH, vfx_boss_cue(g));
    rb->break_t = 0.0f;
    rb->break_kind = (int32_t)BOSS_BREAK_NONE;
    rb->phase_idx = 1;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_RYU_P2, vfx_boss_cue(g));
    rb->phase_idx = 2;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_RYU_P3, vfx_boss_cue(g));
    rb->break_t = 1.0f;
    rb->break_kind = (int32_t)BOSS_BREAK_STANCE;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_BREAK, vfx_boss_cue(g));

    game_destroy(g);
}

static void test_bottom_dock_lifts_cleanly_above_brush_badge_relics_and_showcase_badge(void)
{
    const float h_intro = 62.0f;
    const float h_hint = 46.0f;
    const float base_bottom = 702.0f;
    const float lifted_bottom = 664.0f;

    /* Standard centered strip with no relics sits at the normal bottom dock baseline. */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, base_bottom - h_intro,
                             vfx_bottom_dock_y(500.0f, h_intro, 0, false));

    /* Two relics leave right clearance up to 1016px (600px strip ends at 940px -> no lift). */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, base_bottom - h_intro,
                             vfx_bottom_dock_y(600.0f, h_intro, 2, false));

    /* Three relics shrink right clearance to 896px (600px strip ends at 940px -> lifts). */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, lifted_bottom - h_intro,
                             vfx_bottom_dock_y(600.0f, h_intro, 3, false));

    /* Six+ relics clamp at 6 tiles and still lift a narrow 380px hint strip above relics. */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, lifted_bottom - h_hint,
                             vfx_bottom_dock_y(380.0f, h_hint, 9, false));

    /* Wide strip crossing the left Brush Badge margin (strip_left = 210 < 214) lifts. */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, lifted_bottom - h_hint,
                             vfx_bottom_dock_y(860.0f, h_hint, 0, false));

    /* Strip with strip_left = 216 clears Brush Badge (214) but lifts for showcase badge (218). */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, base_bottom - h_hint,
                             vfx_bottom_dock_y(848.0f, h_hint, 0, false));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, lifted_bottom - h_hint,
                             vfx_bottom_dock_y(848.0f, h_hint, 0, true));

    /* Negative relic count is treated safely as zero relics. */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, base_bottom - h_hint,
                             vfx_bottom_dock_y(420.0f, h_hint, -3, false));
}

static void test_explanation_banner_durations_and_fade_curves(void)
{
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 3.5f, VFX_ENEMY_INTRO_SECONDS);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 2.2f, VFX_BOSS_BANNER_SECONDS);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 4.0f, VFX_HINT_SHOW_SECONDS);

    /* Hint strip: counts down from 4.0s (0.25s fade-in, 3.35s solid, 0.40s fade-out). */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, vfx_hint_strip_alpha(4.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, vfx_hint_strip_alpha(3.875f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, vfx_hint_strip_alpha(3.75f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, vfx_hint_strip_alpha(2.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, vfx_hint_strip_alpha(0.40f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, vfx_hint_strip_alpha(0.20f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, vfx_hint_strip_alpha(0.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, vfx_hint_strip_alpha(NAN));

    /* Enemy intro: counts up from 0.0s to 3.5s (0.25s fade-in, 2.85s solid, 0.40s fade-out). */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, vfx_enemy_intro_alpha(0.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, vfx_enemy_intro_alpha(0.125f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, vfx_enemy_intro_alpha(0.25f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, vfx_enemy_intro_alpha(2.50f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, vfx_enemy_intro_alpha(3.10f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, vfx_enemy_intro_alpha(3.30f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, vfx_enemy_intro_alpha(3.50f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, vfx_enemy_intro_alpha(NAN));

    /* Boss entrance banner: counts down from 2.2s (0.20s fade-in, 1.60s solid, 0.40s fade-out). */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, vfx_boss_banner_alpha(2.2f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, vfx_boss_banner_alpha(2.1f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, vfx_boss_banner_alpha(2.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, vfx_boss_banner_alpha(0.40f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, vfx_boss_banner_alpha(0.20f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, vfx_boss_banner_alpha(0.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, vfx_boss_banner_alpha(NAN));
}

static void test_render_reset_vfx_clears_all_skill_deny_timers(void)
{
    RenderState *r = calloc(1, sizeof *r);
    TEST_ASSERT_NOT_NULL(r);
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    for (int s = 0; s < SKILL_COUNT; ++s) {
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_SKILL_DENIED,
                                     .value = s,
                                 });
    }
    render_consume_events(r, g);
    for (int s = 0; s < SKILL_COUNT; ++s) {
        TEST_ASSERT_TRUE(r->skill_deny_t[s] > 0.0f);
    }
    TEST_ASSERT_TRUE(r->skill_deny_t[SKILL_CYCLONE_CCW] > 0.0f);

    render_reset_vfx(r, UINT64_C(42));
    for (int s = 0; s < SKILL_COUNT; ++s) {
        TEST_ASSERT_EQUAL_FLOAT(0.0f, r->skill_deny_t[s]);
    }
    TEST_ASSERT_EQUAL_FLOAT(0.0f, r->skill_deny_t[SKILL_CYCLONE_CCW]);

    game_destroy(g);
    free(r);
}

static void test_shake_pool_prevents_amplitude_leak_and_evicts_lowest_magnitude(void)
{
    VfxShakePool pool;
    vfx_shake_reset(&pool);

    /* Ignore non-finite / non-positive shakes. */
    vfx_shake_add(&pool, 0.0f, 0.2f);
    vfx_shake_add(&pool, -4.0f, 0.2f);
    vfx_shake_add(&pool, 5.0f, 0.0f);
    vfx_shake_add(&pool, NAN, 0.2f);
    vfx_shake_add(&pool, 5.0f, INFINITY);
    float amp = -1.0f;
    float t = -1.0f;
    float mag = -1.0f;
    vfx_shake_step(&pool, 0.0f, &amp, &t, &mag);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, amp);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, t);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, mag);

    /* Cataclysm (9.0, 0.34) followed at t=0.30s by trailing Thunderburst (2.0, 0.10):
     * effective magnitude must never spike upward and 9.0 must never resurrect past 0.34s. */
    vfx_shake_add(&pool, 9.0f, 0.34f);
    vfx_shake_step(&pool, 0.30f, &amp, &t, &mag);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 9.0f, amp);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.04f, t);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 9.0f * (0.04f * 5.0f), mag);
    const float mag_before_tb = mag;

    vfx_shake_add(&pool, 2.0f, 0.10f);
    float prev_mag = mag_before_tb;
    const float dt = 1.0f / 60.0f;
    float elapsed = 0.30f;
    for (int step = 0; step < 12; ++step) {
        vfx_shake_step(&pool, dt, &amp, &t, &mag);
        elapsed += dt;
        TEST_ASSERT_TRUE(mag <= prev_mag + 1e-4f);
        prev_mag = mag;
        if (elapsed > 0.345f && t > 0.0f) {
            TEST_ASSERT_FLOAT_WITHIN(1e-4f, 2.0f, amp);
            TEST_ASSERT_TRUE(mag <= 1.0f + 1e-4f);
        }
    }
    TEST_ASSERT_EQUAL_FLOAT(0.0f, amp);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, t);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, mag);

    /* Full-pool eviction replaces the lowest effective magnitude slot. */
    vfx_shake_reset(&pool);
    vfx_shake_add(&pool, 3.0f, 0.05f); /* eff = 3.0 * 0.25 = 0.75 (lowest) */
    for (int i = 1; i < VFX_MAX_SHAKES; ++i) {
        vfx_shake_add(&pool, 4.0f, 0.30f); /* eff = 4.0 */
    }
    vfx_shake_add(&pool, 8.0f, 0.25f);
    vfx_shake_step(&pool, 0.0f, &amp, &t, &mag);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 8.0f, amp);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 8.0f, mag);
    /* Verify the lowest slot (index 0) was overwritten. */
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 8.0f, pool.slots[0].amp);

    vfx_shake_reset(&pool);
    vfx_shake_step(&pool, 0.0f, &amp, &t, &mag);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, amp);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, t);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, mag);
}

static void test_break_callout_expires_early_on_break_end_and_boss_phase(void)
{
    RenderState *r = calloc(1, sizeof *r);
    TEST_ASSERT_NOT_NULL(r);
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    render_reset_vfx(r, UINT64_C(7));
    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_BREAK,
                                 .x = 640.0f,
                                 .y = 200.0f,
                                 .value = (int32_t)BOSS_BREAK_EV_START,
                             });
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_CATACLYSM,
                                 .x = 400.0f,
                                 .y = 300.0f,
                                 .x2 = 96.0f,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_TRUE(r->callouts[0].active);
    TEST_ASSERT_TRUE(r->callouts[0].is_break_callout);
    TEST_ASSERT_TRUE(r->callouts[1].active);
    TEST_ASSERT_FALSE(r->callouts[1].is_break_callout);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 300.0f - 64.0f, r->callouts[1].y);

    /* Early BOSS_BREAK_EV_END clamps only the break callout so it fades out within 0.12s. */
    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_BREAK,
                                 .x = 640.0f,
                                 .y = 200.0f,
                                 .value = (int32_t)BOSS_BREAK_EV_END,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, r->callouts[0].life - 0.12f, r->callouts[0].age);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, r->callouts[1].age);
    render_update_vfx(r, g, 0.14f);
    TEST_ASSERT_FALSE(r->callouts[0].active);
    TEST_ASSERT_TRUE(r->callouts[1].active);

    /* EV_BOSS_PHASE also expires an active break callout promptly. */
    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_BREAK,
                                 .x = 640.0f,
                                 .y = 200.0f,
                                 .value = (int32_t)BOSS_BREAK_EV_START,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_TRUE(r->callouts[2].active);
    TEST_ASSERT_TRUE(r->callouts[2].is_break_callout);
    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_PHASE,
                                 .x = 640.0f,
                                 .y = 200.0f,
                                 .value = 2,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, r->callouts[2].life - 0.12f, r->callouts[2].age);
    render_update_vfx(r, g, 0.14f);
    TEST_ASSERT_FALSE(r->callouts[2].active);

    game_destroy(g);
    free(r);
}

static void test_intruder_boss_phase_and_break_do_not_clobber_main_ryu_vfx(void)
{
    RenderState *r = calloc(1, sizeof *r);
    TEST_ASSERT_NOT_NULL(r);
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    game_debug_start_act(g, 2);
    game_debug_start_wave(g, GAME_BOSS_WAVE_INDEX);
    TEST_ASSERT_TRUE(g->run.boss_id.index != ECS_INVALID_INDEX);
    TEST_ASSERT_EQUAL_INT((int)ENEMY_BOSS_RYU, (int)game_enemy(g, g->run.boss_id)->def_id);

    render_reset_vfx(r, UINT64_C(9));
    r->ryu_awaken_t = 0.0f;

    /* Main boss break callout stays active when an intruder boss enters phase 2 or ends break. */
    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_BREAK,
                                 .x = 640.0f,
                                 .y = 200.0f,
                                 .value = (int32_t)BOSS_BREAK_EV_START,
                                 .flags = 0u,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_TRUE(r->callouts[0].active);
    TEST_ASSERT_TRUE(r->callouts[0].is_break_callout);
    TEST_ASSERT_FALSE(r->callouts[0].break_is_intruder);

    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_PHASE,
                                 .x = 300.0f,
                                 .y = 220.0f,
                                 .value = 2,
                                 .flags = EVF_BOSS_INTRUDER,
                             });
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_BREAK,
                                 .x = 300.0f,
                                 .y = 220.0f,
                                 .value = (int32_t)BOSS_BREAK_EV_END,
                                 .flags = EVF_BOSS_INTRUDER,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, r->ryu_awaken_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, r->callouts[0].age);

    /* Main Ryu's own EV_BOSS_PHASE (flags == 0) triggers ryu_awaken_t and expires main break. */
    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_PHASE,
                                 .x = 640.0f,
                                 .y = 200.0f,
                                 .value = 2,
                                 .flags = 0u,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.5f, r->ryu_awaken_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, r->callouts[0].life - 0.12f, r->callouts[0].age);

    game_destroy(g);
    free(r);
}

static EntityId spawn_test_gimmick(GameState *g, GimmickKind kind, float x, float y)
{
    const EntityId id = game_spawn_entity(g, COMP_TRANSFORM | COMP_GIMMICK);
    TEST_ASSERT_NOT_EQUAL(ECS_INVALID_INDEX, id.index);
    TransformComp *tr = game_transform_mut(g, id);
    GimmickComp *gim = game_gimmick_mut(g, id);
    TEST_ASSERT_NOT_NULL(tr);
    TEST_ASSERT_NOT_NULL(gim);
    tr->x = x;
    tr->y = y;
    tr->radius = 32.0f;
    gim->kind = (int32_t)kind;
    gim->timer = 0.8f;
    return id;
}

static void test_boss_cue_active_counters_and_break_priority(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* Act 1 Tengu: Feather cue -> Vortex Clash overrides Feather -> Break overrides both. */
    game_debug_start_act(g, 0);
    game_debug_start_wave(g, GAME_BOSS_WAVE_INDEX);
    BossComp *tb = game_boss_mut(g, g->run.boss_id);
    TEST_ASSERT_NOT_NULL(tb);

    const EntityId feather = spawn_test_gimmick(g, GIMMICK_TENGU_FEATHER, 400.0f, 220.0f);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_TENGU_FEATHER, vfx_boss_cue(g));
    tb->phase_idx = 1;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_TENGU_FEATHER, vfx_boss_cue(g));

    g->internal.boss_vortex_t = 1.0f;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_VORTEX_CLASH, vfx_boss_cue(g));

    tb->break_t = 1.5f;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_BREAK, vfx_boss_cue(g));

    tb->break_t = 0.0f;
    g->internal.boss_vortex_t = 0.0f;
    ecs_destroy(&g->ecs, feather);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_TENGU_P2, vfx_boss_cue(g));

    /* Act 3 Ippitsu-Ryu: Phase 1/2/3 all show Lightning Rod on active strike; Coil overrides Rod;
     * Flinch and Break override Coil and Lightning Rod. */
    game_debug_start_act(g, 2);
    game_debug_start_wave(g, GAME_BOSS_WAVE_INDEX);
    BossComp *rb = game_boss_mut(g, g->run.boss_id);
    TEST_ASSERT_NOT_NULL(rb);

    const EntityId strike = spawn_test_gimmick(g, GIMMICK_LIGHTNING_STRIKE, 640.0f, 360.0f);
    TEST_ASSERT_EQUAL_INT(0, rb->phase_idx);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_RYU_LIGHTNING_ROD, vfx_boss_cue(g));

    rb->break_t = 1.2f;
    rb->break_kind = (int32_t)BOSS_BREAK_FLINCH;
    g->internal.ryu_coil_t = 1.5f;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_RYU_FLINCH, vfx_boss_cue(g));

    rb->break_t = 0.0f;
    rb->break_kind = (int32_t)BOSS_BREAK_NONE;
    g->internal.ryu_coil_t = 0.0f;
    rb->phase_idx = 1;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_RYU_LIGHTNING_ROD, vfx_boss_cue(g));
    rb->phase_idx = 2;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_RYU_LIGHTNING_ROD, vfx_boss_cue(g));

    g->internal.ryu_coil_t = 1.5f;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_VORTEX_CLASH, vfx_boss_cue(g));

    rb->break_t = 1.0f;
    rb->break_kind = (int32_t)BOSS_BREAK_STANCE;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_BREAK, vfx_boss_cue(g));

    rb->break_t = 0.0f;
    g->internal.ryu_coil_t = 0.0f;
    ecs_destroy(&g->ecs, strike);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_RYU_P3, vfx_boss_cue(g));

    game_destroy(g);
}

static void test_ryu_phase1_real_storm_orb_strike_triggers_lightning_rod_cue(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    game_debug_start_act(g, 2);
    for (int t = 0; t < 180 && g->phase == RUN_PHASE_ACT_TRANSITION; ++t) {
        game_step(g, NULL, NULL);
    }
    game_debug_start_wave(g, GAME_BOSS_WAVE_INDEX);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_PLAYING, g->phase);

    EnemyComp *ren = game_enemy_mut(g, g->run.boss_id);
    const BossComp *rb = game_boss(g, g->run.boss_id);
    TEST_ASSERT_NOT_NULL(ren);
    TEST_ASSERT_NOT_NULL(rb);
    TEST_ASSERT_EQUAL_INT32(0, rb->phase_idx);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_RYU_P1, vfx_boss_cue(g));

    /* Advance Fire Orb (slot 0) so active_orb_slot rotates to Storm Orb (slot 1). */
    ren->fire_cd = 0.01f;
    game_step(g, NULL, NULL);
    TEST_ASSERT_EQUAL_INT32(1, g->ryu_body.active_orb_slot);

    /* Trigger Storm Orb attack and step until boss_ryu spawns a real GIMMICK_LIGHTNING_STRIKE. */
    ren->fire_cd = 0.01f;
    bool saw_strike_cue = false;
    for (int t = 0; t < 12; ++t) {
        game_step(g, NULL, NULL);
        if (vfx_boss_cue(g) == VFX_BOSS_CUE_RYU_LIGHTNING_ROD) {
            saw_strike_cue = true;
            break;
        }
    }
    TEST_ASSERT_EQUAL_INT32(0, rb->phase_idx);
    TEST_ASSERT_TRUE(saw_strike_cue);

    game_destroy(g);
}

static void test_boss_cue_dual_boss_and_normal_wave_intruder_cues(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    /* Dual-Boss (Main Nue + Intruder Tengu feather): feather cue fires, main Break still wins. */
    game_debug_start_act(g, 1);
    game_debug_start_wave(g, GAME_BOSS_WAVE_INDEX);
    EnemyComp *nen = game_enemy_mut(g, g->run.boss_id);
    BossComp *nb = game_boss_mut(g, g->run.boss_id);
    TEST_ASSERT_NOT_NULL(nen);
    TEST_ASSERT_NOT_NULL(nb);
    nen->ai_state = 2;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_NUE_MOVING, vfx_boss_cue(g));

    const EntityId dual_feather = spawn_test_gimmick(g, GIMMICK_TENGU_FEATHER, 420.0f, 220.0f);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_TENGU_FEATHER, vfx_boss_cue(g));
    nen->ai_state = 1;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_TENGU_FEATHER, vfx_boss_cue(g));
    nb->break_t = 1.2f;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_BREAK, vfx_boss_cue(g));
    nb->break_t = 0.0f;
    ecs_destroy(&g->ecs, dual_feather);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_NUE_GROUNDED, vfx_boss_cue(g));

    /* Dual-Boss (Main Ryu + Intruder Tengu feather): feather cue fires, Break/Flinch still win. */
    game_debug_start_act(g, 2);
    game_debug_start_wave(g, GAME_BOSS_WAVE_INDEX);
    BossComp *rb = game_boss_mut(g, g->run.boss_id);
    TEST_ASSERT_NOT_NULL(rb);
    const EntityId ryu_feather = spawn_test_gimmick(g, GIMMICK_TENGU_FEATHER, 380.0f, 240.0f);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_TENGU_FEATHER, vfx_boss_cue(g));
    rb->break_t = 1.0f;
    rb->break_kind = (int32_t)BOSS_BREAK_FLINCH;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_RYU_FLINCH, vfx_boss_cue(g));
    rb->break_t = 0.0f;
    ecs_destroy(&g->ecs, ryu_feather);
    ecs_flush_destroy(&g->ecs);

    /* Normal-wave Intruder Tengu: neutral -> NONE, feather -> FEATHER, vortex -> VORTEX, break ->
     * BREAK. */
    game_debug_start_act(g, 3);
    game_debug_start_wave(g, 1);
    const EntityId itengu = game_debug_spawn_enemy(g, ENEMY_BOSS_TENGU, 420.0f, 180.0f);
    TEST_ASSERT_NOT_EQUAL(ECS_INVALID_INDEX, itengu.index);
    g->internal.intruder_boss_id = itengu;
    BossComp *itb = game_boss_mut(g, itengu);
    TEST_ASSERT_NOT_NULL(itb);

    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_NONE, vfx_boss_cue(g));
    const EntityId nfeather = spawn_test_gimmick(g, GIMMICK_TENGU_FEATHER, 460.0f, 240.0f);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_TENGU_FEATHER, vfx_boss_cue(g));
    g->internal.boss_vortex_t = 1.0f;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_VORTEX_CLASH, vfx_boss_cue(g));
    itb->break_t = 1.2f;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_BREAK, vfx_boss_cue(g));
    itb->break_t = 0.0f;
    g->internal.boss_vortex_t = 0.0f;
    ecs_destroy(&g->ecs, nfeather);
    ecs_flush_destroy(&g->ecs);
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_NONE, vfx_boss_cue(g));

    /* Normal-wave Intruder Nue: moving -> NONE, grounded -> NUE_GROUNDED, break -> BREAK. */
    game_debug_start_wave(g, 1);
    const EntityId inue = game_debug_spawn_enemy(g, ENEMY_BOSS_NUE, 820.0f, 220.0f);
    TEST_ASSERT_NOT_EQUAL(ECS_INVALID_INDEX, inue.index);
    g->internal.intruder_boss_id = inue;
    EnemyComp *inen = game_enemy_mut(g, inue);
    BossComp *inb = game_boss_mut(g, inue);
    TEST_ASSERT_NOT_NULL(inen);
    TEST_ASSERT_NOT_NULL(inb);

    inen->ai_state = 2;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_NONE, vfx_boss_cue(g));
    inen->ai_state = 1;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_NUE_GROUNDED, vfx_boss_cue(g));
    inb->break_t = 1.0f;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_BREAK, vfx_boss_cue(g));
    g->phase = RUN_PHASE_REWARD;
    TEST_ASSERT_EQUAL_INT(VFX_BOSS_CUE_NONE, vfx_boss_cue(g));

    game_destroy(g);
}

static int count_active_callouts(const RenderState *r, TextId text_id)
{
    int n = 0;
    for (int i = 0; i < RENDER_MAX_CALLOUTS; ++i) {
        if (r->callouts[i].active && r->callouts[i].text_id == text_id) {
            ++n;
        }
    }
    return n;
}

static void test_counter_callouts_spawn_and_deduplicate_for_feather_and_lightning_rod(void)
{
    RenderState *r = calloc(1, sizeof *r);
    TEST_ASSERT_NOT_NULL(r);
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);

    render_reset_vfx(r, UINT64_C(13));

    /* Plain EV_DEFLECT and EV_STORM_ZAP without counter flags spawn no counter callout. */
    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_DEFLECT,
                                 .x = 300.0f,
                                 .y = 240.0f,
                                 .x2 = 1.0f,
                                 .y2 = 0.0f,
                                 .flags = 0u,
                             });
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_STORM_ZAP,
                                 .x = 500.0f,
                                 .y = 320.0f,
                                 .x2 = 640.0f,
                                 .y2 = 200.0f,
                                 .flags = 0u,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_EQUAL_INT(0, count_active_callouts(r, TEXT_CALLOUT_FEATHER_COUNTER));
    TEST_ASSERT_EQUAL_INT(0, count_active_callouts(r, TEXT_CALLOUT_LIGHTNING_ROD));

    /* Two simultaneous EVF_DEFLECT_FEATHER events deduplicate to a single callout. */
    g->event_count = 0;
    for (int i = 0; i < 2; ++i) {
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_DEFLECT,
                                     .x = 320.0f + (float)i * 40.0f,
                                     .y = 220.0f,
                                     .x2 = 0.0f,
                                     .y2 = -1.0f,
                                     .flags = EVF_DEFLECT_FEATHER,
                                 });
    }
    render_consume_events(r, g);
    TEST_ASSERT_EQUAL_INT(1, count_active_callouts(r, TEXT_CALLOUT_FEATHER_COUNTER));

    /* Two simultaneous EVF_STORM_LIGHTNING_ROD events deduplicate to a single callout. */
    g->event_count = 0;
    for (int i = 0; i < 2; ++i) {
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_STORM_ZAP,
                                     .x = 600.0f + (float)i * 30.0f,
                                     .y = 360.0f,
                                     .x2 = 640.0f,
                                     .y2 = 180.0f,
                                     .flags = EVF_STORM_LIGHTNING_ROD,
                                 });
    }
    render_consume_events(r, g);
    TEST_ASSERT_EQUAL_INT(1, count_active_callouts(r, TEXT_CALLOUT_LIGHTNING_ROD));

    /* Past each dedup window (0.20s / 0.25s), subsequent counter events emit fresh callouts. */
    render_update_vfx(r, g, 0.30f);
    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_DEFLECT,
                                 .x = 360.0f,
                                 .y = 210.0f,
                                 .x2 = 0.0f,
                                 .y2 = -1.0f,
                                 .flags = EVF_DEFLECT_FEATHER,
                             });
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_STORM_ZAP,
                                 .x = 640.0f,
                                 .y = 360.0f,
                                 .x2 = 640.0f,
                                 .y2 = 180.0f,
                                 .flags = EVF_STORM_LIGHTNING_ROD,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_EQUAL_INT(2, count_active_callouts(r, TEXT_CALLOUT_FEATHER_COUNTER));
    TEST_ASSERT_EQUAL_INT(2, count_active_callouts(r, TEXT_CALLOUT_LIGHTNING_ROD));

    /* Pool eviction regression: flooding 24+ other callouts must NOT end the 0.20s / 0.25s
     * deduplication cooldowns early. */
    render_reset_vfx(r, UINT64_C(17));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, r->feather_callout_cd);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, r->lightning_rod_callout_cd);

    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_DEFLECT,
                                 .x = 300.0f,
                                 .y = 200.0f,
                                 .x2 = 0.0f,
                                 .y2 = -1.0f,
                                 .flags = EVF_DEFLECT_FEATHER,
                             });
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_STORM_ZAP,
                                 .x = 640.0f,
                                 .y = 360.0f,
                                 .x2 = 640.0f,
                                 .y2 = 180.0f,
                                 .flags = EVF_STORM_LIGHTNING_ROD,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_EQUAL_INT(1, count_active_callouts(r, TEXT_CALLOUT_FEATHER_COUNTER));
    TEST_ASSERT_EQUAL_INT(1, count_active_callouts(r, TEXT_CALLOUT_LIGHTNING_ROD));

    /* Evict every slot in the 24-entry callout ring buffer with unrelated EV_SURGE_START callouts.
     */
    g->event_count = 0;
    for (int i = 0; i < RENDER_MAX_CALLOUTS + 4; ++i) {
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_SURGE_START,
                                     .x = 200.0f + (float)i * 4.0f,
                                     .y = 300.0f,
                                 });
    }
    render_consume_events(r, g);
    TEST_ASSERT_EQUAL_INT(0, count_active_callouts(r, TEXT_CALLOUT_FEATHER_COUNTER));
    TEST_ASSERT_EQUAL_INT(0, count_active_callouts(r, TEXT_CALLOUT_LIGHTNING_ROD));

    /* Still within both cooldowns (0.10s < 0.20s / 0.25s): duplicates remain suppressed. */
    render_update_vfx(r, g, 0.10f);
    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_DEFLECT,
                                 .x = 320.0f,
                                 .y = 200.0f,
                                 .flags = EVF_DEFLECT_FEATHER,
                             });
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_STORM_ZAP,
                                 .x = 640.0f,
                                 .y = 360.0f,
                                 .x2 = 640.0f,
                                 .y2 = 180.0f,
                                 .flags = EVF_STORM_LIGHTNING_ROD,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_EQUAL_INT(0, count_active_callouts(r, TEXT_CALLOUT_FEATHER_COUNTER));
    TEST_ASSERT_EQUAL_INT(0, count_active_callouts(r, TEXT_CALLOUT_LIGHTNING_ROD));

    /* At 0.22s total: feather CD (0.20s) has expired, lightning rod CD (0.25s) has not. */
    render_update_vfx(r, g, 0.12f);
    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_DEFLECT,
                                 .x = 340.0f,
                                 .y = 200.0f,
                                 .flags = EVF_DEFLECT_FEATHER,
                             });
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_STORM_ZAP,
                                 .x = 640.0f,
                                 .y = 360.0f,
                                 .x2 = 640.0f,
                                 .y2 = 180.0f,
                                 .flags = EVF_STORM_LIGHTNING_ROD,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_EQUAL_INT(1, count_active_callouts(r, TEXT_CALLOUT_FEATHER_COUNTER));
    TEST_ASSERT_EQUAL_INT(0, count_active_callouts(r, TEXT_CALLOUT_LIGHTNING_ROD));

    /* At 0.27s total: lightning rod CD (0.25s) has expired as well. */
    render_update_vfx(r, g, 0.05f);
    g->event_count = 0;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_STORM_ZAP,
                                 .x = 640.0f,
                                 .y = 360.0f,
                                 .x2 = 640.0f,
                                 .y2 = 180.0f,
                                 .flags = EVF_STORM_LIGHTNING_ROD,
                             });
    render_consume_events(r, g);
    TEST_ASSERT_EQUAL_INT(1, count_active_callouts(r, TEXT_CALLOUT_LIGHTNING_ROD));

    game_destroy(g);
    free(r);
}

static void test_guide_layout_places_every_dot_apart_and_inside_the_panel(void)
{
    GuideLayout layout;
    render_guide_layout(&layout);

    TEST_ASSERT_TRUE(layout.dots[0].x > layout.prev_rect.x + layout.prev_rect.width);
    TEST_ASSERT_TRUE(layout.dots[GUIDE_SLIDE_COUNT - 1].x +
                         layout.dots[GUIDE_SLIDE_COUNT - 1].width <
                     layout.next_rect.x);
    for (int i = 0; i < GUIDE_SLIDE_COUNT; ++i) {
        TEST_ASSERT_TRUE(layout.dots[i].width > 0.0f);
        TEST_ASSERT_TRUE(layout.dots[i].height > 0.0f);
        TEST_ASSERT_TRUE(layout.dots[i].x >= layout.panel_rect.x);
        TEST_ASSERT_TRUE(layout.dots[i].x + layout.dots[i].width <=
                         layout.panel_rect.x + layout.panel_rect.width);
        if (i > 0) {
            TEST_ASSERT_TRUE(layout.dots[i].x > layout.dots[i - 1].x + layout.dots[i - 1].width);
        }
    }
}

static void test_camera_push_is_capped_continuous_and_obeys_the_comfort_settings(void)
{
    VfxPunch p = {0};
    TEST_ASSERT_EQUAL_FLOAT(1.0f, vfx_punch_zoom(&p, 1.0f, false));
    vfx_punch_add(&p, 100.0f, 200.0f, 0.5f, 0.40f);
    float peak = 1.0f;
    for (int i = 0; i < 30; ++i) {
        const float z = vfx_punch_zoom(&p, 1.0f, false);
        TEST_ASSERT_TRUE(z >= 1.0f && z <= 1.0f + VFX_MAX_PUNCH_ZOOM + 1e-5f);
        TEST_ASSERT_EQUAL_FLOAT(1.0f, vfx_punch_zoom(&p, 0.0f, false));
        TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f + (z - 1.0f) * 0.5f, vfx_punch_zoom(&p, 0.5f, false));
        TEST_ASSERT_TRUE(vfx_punch_zoom(&p, 1.0f, true) <= 1.0f + (z - 1.0f) * 0.41f);
        peak = fmaxf(peak, z);
        vfx_punch_step(&p, 1.0f / 60.0f);
    }
    TEST_ASSERT_TRUE(peak > 1.0f + VFX_MAX_PUNCH_ZOOM * 0.8f);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, vfx_punch_zoom(&p, 1.0f, false));

    /* A weaker push is ignored; a stronger one mid-flight neither jumps nor changes focus. */
    vfx_punch_add(&p, 100.0f, 200.0f, 0.020f, 0.40f);
    vfx_punch_step(&p, 0.12f);
    const float before = vfx_punch_zoom(&p, 1.0f, false);
    vfx_punch_add(&p, 900.0f, 600.0f, 0.010f, 0.40f);
    TEST_ASSERT_EQUAL_FLOAT(before, vfx_punch_zoom(&p, 1.0f, false));
    vfx_punch_add(&p, 900.0f, 600.0f, 0.035f, 0.40f);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, before, vfx_punch_zoom(&p, 1.0f, false));
    TEST_ASSERT_EQUAL_FLOAT(100.0f, p.x);
    TEST_ASSERT_EQUAL_FLOAT(200.0f, p.y);
    vfx_punch_step(&p, 1.0f / 60.0f);
    TEST_ASSERT_TRUE(vfx_punch_zoom(&p, 1.0f, false) >= before);
}

static void test_seal_grows_with_every_tier_and_only_the_grand_one_flashes(void)
{
    static const int32_t k_captured[] = {1, 2, 3, 6};
    VfxEnsoStyle prev = vfx_enso_style(0);
    TEST_ASSERT_EQUAL_INT32(0, prev.tier);
    for (size_t i = 0; i < sizeof k_captured / sizeof k_captured[0]; ++i) {
        const VfxEnsoStyle st = vfx_enso_style(k_captured[i]);
        TEST_ASSERT_EQUAL_INT32((int32_t)i, st.tier);
        TEST_ASSERT_TRUE(i == 0 || (st.stroke_w > prev.stroke_w && st.life > prev.life &&
                                    st.punch > prev.punch && st.shake > prev.shake &&
                                    st.callout_size > prev.callout_size));
        TEST_ASSERT_EQUAL(st.tier == 3, st.flash);
        prev = st;
    }
    TEST_ASSERT_EQUAL_INT32(2, vfx_enso_style(5).tier);
    TEST_ASSERT_EQUAL_INT32(3, vfx_enso_style(40).tier);
}

static void test_kill_answer_escalates_with_the_chain_then_saturates(void)
{
    const VfxKillStyle first = vfx_kill_style(1, 1);
    const VfxKillStyle mid = vfx_kill_style(6, 1);
    const VfxKillStyle cap = vfx_kill_style(VFX_CHAIN_CAP, 1);
    const VfxKillStyle beyond = vfx_kill_style(500, 1);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, first.energy);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, first.punch);
    TEST_ASSERT_FALSE(first.gold);
    TEST_ASSERT_TRUE(mid.reach > first.reach && cap.reach > mid.reach);
    TEST_ASSERT_TRUE(mid.drops > first.drops && cap.drops > mid.drops);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, cap.energy);
    TEST_ASSERT_EQUAL_MEMORY(&cap, &beyond, sizeof cap);
    TEST_ASSERT_TRUE(vfx_kill_style(1, 3).punch > vfx_kill_style(1, 2).punch);
    TEST_ASSERT_EQUAL_FLOAT(vfx_kill_style(1, 5).punch, vfx_kill_style(1, 60).punch);

    int shown = 0;
    for (int32_t chain = 0; chain <= 40; ++chain) {
        shown += vfx_chain_callout_at(chain) ? 1 : 0;
    }
    TEST_ASSERT_EQUAL_INT(6, shown);
}

static void test_boss_death_blooms_holds_still_and_then_bursts(void)
{
    const VfxBossDeathPose start = vfx_boss_death_pose(0.0f);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, start.bloom);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, start.figure_a);
    float prev = 0.0f;
    for (float t = 0.0f; t < VFX_BOSS_DEATH_BURST_SECONDS; t += 1.0f / 60.0f) {
        const VfxBossDeathPose p = vfx_boss_death_pose(t);
        TEST_ASSERT_TRUE(p.bloom >= prev);
        TEST_ASSERT_EQUAL_FLOAT(0.0f, p.burst);
        TEST_ASSERT_EQUAL_FLOAT(1.0f, p.figure_a);
        prev = p.bloom;
    }
    const VfxBossDeathPose held = vfx_boss_death_pose(VFX_BOSS_DEATH_BURST_SECONDS - 0.10f);
    const VfxBossDeathPose still = vfx_boss_death_pose(VFX_BOSS_DEATH_BURST_SECONDS - 0.01f);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, held.bloom);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, held.tremble);
    TEST_ASSERT_EQUAL_MEMORY(&held, &still, sizeof held);
    TEST_ASSERT_TRUE(vfx_boss_death_pose(VFX_BOSS_DEATH_BURST_SECONDS + 0.05f).burst > 0.0f);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, vfx_boss_death_pose(VFX_BOSS_DEATH_SECONDS).figure_a);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, vfx_boss_death_pose(NAN).figure_a);
}

static int heartbeats_in(float seconds, int32_t hp)
{
    int beats = 0;
    bool high = false;
    for (float t = 0.0f; t < seconds; t += 1.0f / 240.0f) {
        const bool now = vfx_heartbeat(t, hp, 8, false) > 0.9f;
        beats += (now && !high) ? 1 : 0;
        high = now;
    }
    return beats;
}

static void test_shrine_heart_only_beats_in_danger_and_races_near_the_end(void)
{
    for (float t = 0.0f; t < 2.0f; t += 0.05f) {
        TEST_ASSERT_EQUAL_FLOAT(0.0f, vfx_heartbeat(t, 8, 8, false));
        TEST_ASSERT_EQUAL_FLOAT(0.0f, vfx_heartbeat(t, 4, 8, false));
        TEST_ASSERT_EQUAL_FLOAT(0.0f, vfx_heartbeat(t, 0, 8, false));
        TEST_ASSERT_TRUE(vfx_heartbeat(t, 1, 8, true) <= 0.45f);
    }
    TEST_ASSERT_TRUE(heartbeats_in(10.0f, 2) > heartbeats_in(10.0f, 3));
    TEST_ASSERT_TRUE(heartbeats_in(10.0f, 1) > heartbeats_in(10.0f, 2));
}

static void test_decoration_fades_as_the_field_fills_but_never_vanishes(void)
{
    TEST_ASSERT_EQUAL_FLOAT(1.0f, vfx_crowd_dim(0));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, vfx_crowd_dim(10));
    TEST_ASSERT_TRUE(vfx_crowd_dim(20) < vfx_crowd_dim(14));
    TEST_ASSERT_EQUAL_FLOAT(vfx_crowd_dim(60), vfx_crowd_dim(600));
    TEST_ASSERT_TRUE(vfx_crowd_dim(600) >= 0.5f);
}

static void test_seal_reuses_the_drawn_loop_and_drops_the_lead_in(void)
{
    GameVec2 path[GAME_ENSO_PATH_CAP];
    int32_t n = 0;
    for (int i = 0; i < 20; ++i) {
        path[n++] = (GameVec2){200.0f + 10.0f * (float)i, 300.0f};
    }
    const float cx = 400.0f;
    const float cy = 390.0f;
    for (int i = 0; i <= 60; ++i) {
        const float a = -1.5708f + 6.2831853f * (float)i / 60.0f;
        path[n++] = (GameVec2){cx + cosf(a) * 90.0f, cy + sinf(a) * 90.0f};
    }
    GameVec2 loop[VFX_ENSO_LOOP_PTS];
    TEST_ASSERT_TRUE(vfx_enso_loop(path, n, cx, cy, 90.0f, 5u, loop));
    for (int i = 0; i < VFX_ENSO_LOOP_PTS; ++i) {
        TEST_ASSERT_FLOAT_WITHIN(12.0f, 90.0f, hypotf(loop[i].x - cx, loop[i].y - cy));
    }
    TEST_ASSERT_TRUE(vfx_point_in_loop(loop, VFX_ENSO_LOOP_PTS, cx, cy));
    TEST_ASSERT_FALSE(vfx_point_in_loop(loop, VFX_ENSO_LOOP_PTS, 220.0f, 300.0f));

    /* An open stroke, a loop somewhere else, or nothing at all: a hand-drawn circle instead. */
    TEST_ASSERT_FALSE(vfx_enso_loop(path, 20, cx, cy, 90.0f, 5u, loop));
    TEST_ASSERT_TRUE(vfx_point_in_loop(loop, VFX_ENSO_LOOP_PTS, cx, cy));
    TEST_ASSERT_FALSE(vfx_enso_loop(path, n, 1000.0f, 600.0f, 90.0f, 5u, loop));
    TEST_ASSERT_TRUE(vfx_point_in_loop(loop, VFX_ENSO_LOOP_PTS, 1000.0f, 600.0f));
    TEST_ASSERT_FALSE(vfx_enso_loop(NULL, 0, cx, cy, NAN, 5u, loop));
    TEST_ASSERT_TRUE(vfx_point_in_loop(loop, VFX_ENSO_LOOP_PTS, cx, cy));
}

static void test_urgent_cue_names_the_three_shots_that_land_first(void)
{
    const float sx = 640.0f;
    const float sy = 360.0f;
    const VfxThreat threats[] = {
        {.x = 440.0f, .y = 360.0f, .vx = 240.0f, .radius = 7.0f},  /* lands in about 0.67 s */
        {.x = 640.0f, .y = 260.0f, .vy = 240.0f, .radius = 7.0f},  /* first */
        {.x = 540.0f, .y = 360.0f, .vx = -240.0f, .radius = 7.0f}, /* leaving */
        {.x = 560.0f, .y = 120.0f, .vx = 240.0f, .radius = 7.0f},  /* passes wide */
        {.x = 800.0f, .y = 360.0f, .vx = -240.0f, .radius = 7.0f}, /* second */
        {.x = 640.0f, .y = 580.0f, .vy = -240.0f, .radius = 7.0f}, /* fourth: not shown */
        {.x = 40.0f, .y = 360.0f, .vx = 240.0f, .radius = 7.0f},   /* still far away */
        {.x = 600.0f, .y = 360.0f, .vx = NAN, .radius = 7.0f},
    };
    VfxUrgent out[VFX_MAX_URGENT];
    const int32_t n =
        vfx_rank_urgent(threats, (int32_t)(sizeof threats / sizeof threats[0]), sx, sy, 32.0f, out);
    TEST_ASSERT_EQUAL_INT32(3, n);
    TEST_ASSERT_EQUAL_INT32(1, out[0].index);
    TEST_ASSERT_EQUAL_INT32(4, out[1].index);
    TEST_ASSERT_EQUAL_INT32(0, out[2].index);
    TEST_ASSERT_TRUE(out[0].urgent > out[1].urgent && out[1].urgent > out[2].urgent);
    TEST_ASSERT_TRUE(out[2].urgent > 0.0f && out[0].urgent <= 1.0f);
    TEST_ASSERT_EQUAL_INT32(0, vfx_rank_urgent(NULL, 0, sx, sy, 32.0f, out));
}

static bool boxes_touch(VfxBox a, VfxBox b)
{
    return fabsf(a.x - b.x) * 2.0f < a.w + b.w && fabsf(a.y - b.y) * 2.0f < a.h + b.h;
}

static void test_callouts_settle_clear_of_the_shrine_the_brush_and_each_other(void)
{
    const VfxBox taken[] = {
        {640.0f, 360.0f, 150.0f, 150.0f},
        {700.0f, 262.0f, 84.0f, 96.0f},
        {640.0f, 210.0f, 200.0f, 50.0f},
    };
    VfxBox box = {640.0f, 350.0f, 220.0f, 48.0f};
    vfx_place_callout(&box, taken, 3);
    for (int i = 0; i < 3; ++i) {
        TEST_ASSERT_FALSE(boxes_touch(box, taken[i]));
    }
    TEST_ASSERT_EQUAL_FLOAT(640.0f, box.x);

    VfxBox free_spot = {200.0f, 500.0f, 160.0f, 40.0f};
    vfx_place_callout(&free_spot, taken, 3);
    TEST_ASSERT_EQUAL_FLOAT(200.0f, free_spot.x);
    TEST_ASSERT_EQUAL_FLOAT(500.0f, free_spot.y);

    VfxBox corner = {-50.0f, 0.0f, 160.0f, 40.0f};
    vfx_place_callout(&corner, NULL, 0);
    TEST_ASSERT_TRUE(corner.x - corner.w * 0.5f >= 0.0f);
    TEST_ASSERT_TRUE(corner.y - corner.h * 0.5f >= 60.0f);
}

static void test_side_banner_writes_its_glyphs_in_order_and_leaves_in_time(void)
{
    TEST_ASSERT_EQUAL_FLOAT(0.0f, vfx_tall_banner_alpha(0.0f));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, vfx_tall_banner_alpha(1.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, vfx_tall_banner_alpha(VFX_TALL_BANNER_SECONDS));
    TEST_ASSERT_TRUE(vfx_tall_banner_glyph(0.20f, 0, 4) > vfx_tall_banner_glyph(0.20f, 1, 4));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, vfx_tall_banner_glyph(0.20f, 3, 4));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, vfx_tall_banner_glyph(0.60f, 3, 4));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, vfx_tall_banner_glyph(1.0f, 4, 4));
}

typedef struct {
    RenderState *r;
    GameState *g;
} VfxRig;

static VfxRig rig_open(void)
{
    VfxRig rig = {.r = calloc(1, sizeof *rig.r), .g = game_create(NULL)};
    TEST_ASSERT_NOT_NULL(rig.r);
    TEST_ASSERT_NOT_NULL(rig.g);
    render_reset_vfx(rig.r, UINT64_C(21));
    rig.g->event_count = 0;
    rig.g->phase = RUN_PHASE_PLAYING;
    return rig;
}

static void rig_close(VfxRig rig)
{
    game_destroy(rig.g);
    free(rig.r);
}

static void rig_send(VfxRig rig, GameEvent ev)
{
    rig.g->event_count = 0;
    TEST_ASSERT_TRUE(game_push_event(rig.g, ev));
    render_consume_events(rig.r, rig.g);
}

static int count_scenes(const RenderState *r, VfxSceneKind kind)
{
    int n = 0;
    for (int i = 0; i < RENDER_MAX_SCENES; ++i) {
        n += (r->scenes[i].active && r->scenes[i].kind == (int32_t)kind) ? 1 : 0;
    }
    return n;
}

static void test_a_seal_answers_once_for_everything_it_caught(void)
{
    const VfxRig rig = rig_open();
    rig.g->event_count = 0;
    (void)game_push_event(
        rig.g, (GameEvent){.type = EV_ENSO, .x = 400.0f, .y = 300.0f, .x2 = 120.0f, .value = 7});
    for (int i = 0; i < 6; ++i) {
        (void)game_push_event(rig.g, (GameEvent){.type = EV_KILL,
                                                 .x = 360.0f + 12.0f * (float)i,
                                                 .y = 300.0f,
                                                 .x2 = 1.0f,
                                                 .value = (int32_t)ENEMY_ARCHER,
                                                 .flags = EVF_ENSO | DMG_PHYSICAL});
        (void)game_push_event(rig.g, (GameEvent){.type = EV_DEFLECT,
                                                 .x = 360.0f + 12.0f * (float)i,
                                                 .y = 330.0f,
                                                 .x2 = 1.0f,
                                                 .flags = EVF_ENSO});
    }
    rig.g->run.chain = 10;
    render_consume_events(rig.r, rig.g);
    TEST_ASSERT_EQUAL_INT(1, count_scenes(rig.r, VFX_SCENE_ENSO));
    TEST_ASSERT_EQUAL_INT(1, count_active_callouts(rig.r, TEXT_CALLOUT_ENSO));
    TEST_ASSERT_EQUAL_INT(0, count_active_callouts(rig.r, TEXT_CALLOUT_CHAIN));
    TEST_ASSERT_EQUAL_INT32(1, rig.r->flash_count);
    TEST_ASSERT_EQUAL_INT32(0, rig.r->recent_kills);
    rig_close(rig);
}

static void test_just_deflect_holds_effects_and_spaces_out_its_callout(void)
{
    const VfxRig rig = rig_open();
    const GameEvent just = {.type = EV_DEFLECT,
                            .x = 600.0f,
                            .y = 290.0f,
                            .x2 = -0.5f,
                            .y2 = -0.86f,
                            .flags = EVF_DEFLECT_JUST};
    rig_send(rig, just);
    TEST_ASSERT_EQUAL_INT(1, count_scenes(rig.r, VFX_SCENE_JUST));
    TEST_ASSERT_EQUAL_INT(1, count_active_callouts(rig.r, TEXT_CALLOUT_JUST));
    TEST_ASSERT_TRUE(rig.r->fx_hold_t > 0.0f);

    /* The cut stands almost still during the hold, then runs at full speed. */
    rig.g->event_count = 0;
    render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
    const float held = rig.r->scenes[0].age;
    render_update_vfx(rig.r, rig.g, 0.10f);
    render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
    TEST_ASSERT_TRUE(held < 0.004f);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, rig.r->fx_hold_t);

    rig_send(rig, just);
    TEST_ASSERT_EQUAL_INT(2, count_scenes(rig.r, VFX_SCENE_JUST));
    TEST_ASSERT_EQUAL_INT(1, count_active_callouts(rig.r, TEXT_CALLOUT_JUST));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, rig.r->fx_hold_t);

    /* The blade lies along the ring, clear of the shrine, however close the shot was. */
    const ShrineState *sh = &rig.g->shrines[0];
    for (int i = 0; i < 2; ++i) {
        const VfxScene *s = &rig.r->scenes[i];
        TEST_ASSERT_TRUE(hypotf(s->x - sh->x, s->y - sh->y) >= 100.0f);
    }
    rig_close(rig);
}

static void test_a_slain_foe_leaves_a_ghost_moving_with_the_blow(void)
{
    const VfxRig rig = rig_open();
    const EntityId id = game_debug_spawn_enemy(rig.g, ENEMY_ARCHER, 300.0f, 200.0f);
    rig.g->event_count = 0;
    render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
    TEST_ASSERT_TRUE(rig.r->anim[id.index].live);

    ecs_destroy(&rig.g->ecs, id);
    ecs_flush_destroy(&rig.g->ecs);
    rig_send(rig, (GameEvent){.type = EV_KILL,
                              .x = 304.0f,
                              .y = 201.0f,
                              .x2 = 0.0f,
                              .y2 = 1.0f,
                              .value = (int32_t)ENEMY_ARCHER,
                              .flags = DMG_PHYSICAL});
    TEST_ASSERT_TRUE(rig.r->ghosts[0].active);
    TEST_ASSERT_FALSE(rig.r->ghosts[0].painted);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, rig.r->ghosts[0].dx);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, rig.r->ghosts[0].dy);
    TEST_ASSERT_EQUAL_FLOAT(304.0f, rig.r->ghosts[0].tr.x);

    /* A second report of the same kill finds nobody, and the ghost runs out on its own. */
    rig_send(rig, (GameEvent){.type = EV_KILL,
                              .x = 304.0f,
                              .y = 201.0f,
                              .value = (int32_t)ENEMY_ARCHER,
                              .flags = DMG_PHYSICAL});
    TEST_ASSERT_FALSE(rig.r->ghosts[1].active);
    rig.g->event_count = 0;
    for (int i = 0; i < 60; ++i) {
        render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
    }
    TEST_ASSERT_FALSE(rig.r->ghosts[0].active);
    rig_close(rig);
}

static void test_entrances_play_for_newcomers_but_not_for_a_field_already_in_place(void)
{
    const VfxRig rig = rig_open();
    const EntityId old = game_debug_spawn_enemy(rig.g, ENEMY_ARCHER, 300.0f, 200.0f);
    rig.g->event_count = 0;
    render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
    const EntityId young = game_debug_spawn_enemy(rig.g, ENEMY_ARCHER, 900.0f, 200.0f);
    render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
    TEST_ASSERT_TRUE(rig.r->anim[old.index].age > 10.0f);
    TEST_ASSERT_TRUE(rig.r->anim[young.index].age < 0.1f);

    /* A blow restarts the reaction; the slow burn after it does not. */
    HealthComp *hp = game_health_mut(rig.g, old);
    hp->hp -= hp->max_hp / 3;
    render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, rig.r->anim[old.index].hit_t);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, rig.r->anim[old.index].hit_amp);
    hp->hp -= 1;
    render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
    TEST_ASSERT_TRUE(rig.r->anim[old.index].hit_t > 0.0f);
    rig_close(rig);
}

static void test_act_clear_waits_for_the_boss_to_burst(void)
{
    const VfxRig rig = rig_open();
    rig.g->event_count = 0;
    (void)game_push_event(rig.g, (GameEvent){.type = EV_KILL,
                                             .x = 640.0f,
                                             .y = 200.0f,
                                             .x2 = 1.0f,
                                             .value = (int32_t)ENEMY_BOSS_TENGU});
    (void)game_push_event(rig.g, (GameEvent){.type = EV_ACT_CLEAR, .x = 640.0f, .y = 200.0f});
    render_consume_events(rig.r, rig.g);
    TEST_ASSERT_EQUAL_INT(1, count_scenes(rig.r, VFX_SCENE_BOSS_DEATH));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, rig.r->clear_banner_t);
    rig.g->event_count = 0;
    float waited = 0.0f;
    while (rig.r->clear_banner_t <= 0.0f && waited < 2.0f) {
        render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
        waited += 1.0f / 60.0f;
    }
    TEST_ASSERT_FLOAT_WITHIN(0.05f, VFX_BOSS_DEATH_BURST_SECONDS, waited);

    /* Without a boss on its way out the banner opens at once. */
    render_reset_vfx(rig.r, UINT64_C(3));
    rig_send(rig, (GameEvent){.type = EV_ACT_CLEAR, .x = 640.0f, .y = 200.0f});
    TEST_ASSERT_TRUE(rig.r->clear_banner_t > 0.0f);
    rig_close(rig);
}

static void test_act_clear_waits_for_the_last_boss_to_burst(void)
{
    const VfxRig rig = rig_open();
    const GameEvent slain = {
        .type = EV_KILL, .x = 640.0f, .y = 200.0f, .x2 = 1.0f, .value = (int32_t)ENEMY_BOSS_TENGU};
    rig_send(rig, slain);
    rig.g->event_count = 0;
    for (int i = 0; i < 24; ++i) {
        render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
    }
    (void)game_push_event(rig.g, slain);
    (void)game_push_event(rig.g, (GameEvent){.type = EV_ACT_CLEAR, .x = 640.0f, .y = 200.0f});
    render_consume_events(rig.r, rig.g);
    TEST_ASSERT_EQUAL_FLOAT(VFX_BOSS_DEATH_BURST_SECONDS, rig.r->act_clear_wait_t);
    rig_close(rig);
}

static int count_major_scenes(const RenderState *r)
{
    int n = 0;
    for (int i = 0; i < RENDER_MAX_SCENES; ++i) {
        const VfxScene *s = &r->scenes[i];
        n += s->active &&
                     (s->kind == (int32_t)VFX_SCENE_TRINITY ||
                      s->kind == (int32_t)VFX_SCENE_BOSS_PHASE ||
                      s->kind == (int32_t)VFX_SCENE_OUGI ||
                      (s->kind == (int32_t)VFX_SCENE_ENSO && vfx_enso_style(s->value).tier >= 3))
                 ? 1
                 : 0;
    }
    return n;
}

static void test_set_pieces_landing_together_never_exceed_the_limit(void)
{
    const VfxRig rig = rig_open();
    static const GameEvent k_set[] = {
        {.type = EV_OUGI, .x = 640.0f, .y = 300.0f, .value = (int32_t)OUGI_INK_DRAGON},
        {.type = EV_OUGI, .x = 640.0f, .y = 300.0f, .value = (int32_t)OUGI_RAIJIN_CALL},
        {.type = EV_OUGI, .x = 640.0f, .y = 300.0f, .value = (int32_t)OUGI_SELFLESS_STATE},
        {.type = EV_PILLAR_TRINITY, .x = 640.0f, .y = 360.0f},
        {.type = EV_ENSO, .x = 400.0f, .y = 300.0f, .x2 = 120.0f, .value = 7},
    };
    for (size_t i = 0; i < sizeof k_set / sizeof k_set[0]; ++i) {
        (void)game_push_event(rig.g, k_set[i]);
    }
    render_consume_events(rig.r, rig.g);
    TEST_ASSERT_EQUAL_INT(VFX_MAX_MAJOR, count_major_scenes(rig.r));
    /* The player's own ring is still drawn, only smaller. */
    TEST_ASSERT_EQUAL_INT(1, count_scenes(rig.r, VFX_SCENE_ENSO));
    rig_close(rig);
}

static void test_a_set_piece_takes_the_place_of_a_fading_reaction(void)
{
    const VfxRig rig = rig_open();
    (void)game_push_event(rig.g, (GameEvent){.type = EV_CATACLYSM, .x = 200.0f, .y = 300.0f});
    (void)game_push_event(rig.g, (GameEvent){.type = EV_CATACLYSM, .x = 900.0f, .y = 300.0f});
    (void)game_push_event(
        rig.g, (GameEvent){.type = EV_ENSO, .x = 400.0f, .y = 300.0f, .x2 = 120.0f, .value = 7});
    render_consume_events(rig.r, rig.g);
    TEST_ASSERT_EQUAL_INT(1, count_major_scenes(rig.r));
    TEST_ASSERT_EQUAL_INT(VFX_MAX_MAJOR, rig.r->major_fx_active);
    rig_close(rig);
}

static void test_two_bosses_changing_phase_keep_their_own_display(void)
{
    const VfxRig rig = rig_open();
    rig_send(rig, (GameEvent){.type = EV_BOSS_PHASE, .x = 300.0f, .y = 200.0f});
    rig.g->event_count = 0;
    render_update_vfx(rig.r, rig.g, 0.5f);
    const float act_boss_left = rig.r->boss_phase_t[0];
    rig_send(rig, (GameEvent){
                      .type = EV_BOSS_PHASE, .x = 900.0f, .y = 200.0f, .flags = EVF_BOSS_INTRUDER});
    TEST_ASSERT_EQUAL_FLOAT(act_boss_left, rig.r->boss_phase_t[0]);
    TEST_ASSERT_TRUE(rig.r->boss_phase_t[1] > act_boss_left);
    rig_close(rig);
}

static void test_chained_bombs_push_the_camera_once(void)
{
    const VfxRig rig = rig_open();
    const GameEvent blast = {.type = EV_BLAST, .x = 300.0f, .y = 300.0f, .value = 90};
    rig_send(rig, blast);
    const float dur = rig.r->punch.dur;
    TEST_ASSERT_TRUE(dur > 0.0f);
    for (int k = 0; k < 3; ++k) {
        rig.g->event_count = 0;
        for (int i = 0; i < 9; ++i) {
            render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
        }
        const float t = rig.r->punch.t;
        rig_send(rig, blast);
        TEST_ASSERT_EQUAL_FLOAT(t, rig.r->punch.t);
    }
    TEST_ASSERT_EQUAL_INT(1, count_active_callouts(rig.r, TEXT_CALLOUT_BLAST));
    TEST_ASSERT_TRUE(count_scenes(rig.r, VFX_SCENE_BLAST) >= 3);
    rig_close(rig);
}

static void test_a_reaction_firing_constantly_names_itself_only_now_and_then(void)
{
    static const struct {
        GameEventType type;
        TextId text;
    } k_cases[] = {{EV_IGNITE, TEXT_CALLOUT_BLAZING}, {EV_CATACLYSM, TEXT_CALLOUT_CATACLYSM}};
    for (size_t c = 0; c < sizeof k_cases / sizeof k_cases[0]; ++c) {
        const VfxRig rig = rig_open();
        const GameEvent ev = {.type = k_cases[c].type, .x = 400.0f, .y = 300.0f};
        for (int i = 0; i < 4; ++i) {
            rig.g->event_count = 0;
            rig_send(rig, ev);
            TEST_ASSERT_EQUAL_INT(1, count_active_callouts(rig.r, k_cases[c].text));
            render_update_vfx(rig.r, rig.g, 0.2f);
        }
        rig.g->event_count = 0;
        for (int i = 0; i < 60; ++i) {
            render_update_vfx(rig.r, rig.g, 0.1f);
        }
        TEST_ASSERT_EQUAL_INT(0, count_active_callouts(rig.r, k_cases[c].text));
        rig_send(rig, ev);
        TEST_ASSERT_EQUAL_INT(1, count_active_callouts(rig.r, k_cases[c].text));
        rig_close(rig);
    }
}

static void test_every_overhaul_event_is_answered_and_expires(void)
{
    const VfxRig rig = rig_open();
    static const GameEventType k_types[] = {EV_ENSO,         EV_BLAST,          EV_ENEMY_GUARD,
                                            EV_LAYER_POP,    EV_TREASURE,       EV_TORII_BLESS,
                                            EV_SHISHIODOSHI, EV_PILLAR_TRINITY, EV_WALL};
    for (size_t i = 0; i < sizeof k_types / sizeof k_types[0]; ++i) {
        render_reset_vfx(rig.r, UINT64_C(5));
        rig_send(rig,
                 (GameEvent){.type = k_types[i], .x = 400.0f, .y = 300.0f, .x2 = 1.0f, .value = 1});
        TEST_ASSERT_TRUE(rig.r->scenes[0].active);
        rig.g->event_count = 0;
        for (int t = 0; t < 180; ++t) {
            render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
        }
        TEST_ASSERT_FALSE(rig.r->scenes[0].active);
    }
    for (int32_t id = 0; id < OUGI_COUNT; ++id) {
        render_reset_vfx(rig.r, UINT64_C(5));
        rig_send(rig, (GameEvent){.type = EV_OUGI, .x = 400.0f, .y = 300.0f, .value = id});
        TEST_ASSERT_TRUE(rig.r->scenes[0].active);
        TEST_ASSERT_EQUAL_INT(1, count_active_callouts(rig.r, text_ougi_name((OugiId)id)));
        /* Arts that fire many times a wave do not repeat their name. */
        rig_send(rig, (GameEvent){.type = EV_OUGI, .x = 420.0f, .y = 300.0f, .value = id});
        TEST_ASSERT_EQUAL_INT(1, count_active_callouts(rig.r, text_ougi_name((OugiId)id)));
        rig.g->event_count = 0;
        for (int t = 0; t < 180; ++t) {
            render_update_vfx(rig.r, rig.g, 1.0f / 60.0f);
        }
        TEST_ASSERT_FALSE(rig.r->scenes[0].active);
    }
    rig_send(rig, (GameEvent){.type = EV_OUGI, .value = OUGI_COUNT});
    TEST_ASSERT_FALSE(rig.r->scenes[2].active);

    rig_send(rig,
             (GameEvent){.type = EV_FORMATION, .x = 1200.0f, .value = (int32_t)FORMATION_PINCER});
    TEST_ASSERT_EQUAL_INT((int)TEXT_FORMATION_PINCER, (int)rig.r->tall_banner_text);
    TEST_ASSERT_TRUE(rig.r->tall_banner_left);
    rig_send(rig, (GameEvent){.type = EV_OMEN_PICK, .value = (int32_t)OMEN_DARKNESS});
    TEST_ASSERT_EQUAL_INT((int)TEXT_OMEN_DARKNESS_NAME, (int)rig.r->tall_banner_text);
    rig_close(rig);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_only_milestones_bypass_the_major_effect_budget);
    RUN_TEST(test_seal_ranking_prefers_priority_then_newest);
    RUN_TEST(test_enemy_intro_only_runs_while_it_can_be_seen);
    RUN_TEST(test_thunderburst_chain_spaces_out_enso_callout_and_softens_shake);
    RUN_TEST(test_thunderburst_throttle_tolerates_null_and_non_finite_or_non_positive_dt);
    RUN_TEST(test_shrine_bar_style_full_damaged_alert_hit_and_reduce_flash);
    RUN_TEST(test_boss_cue_covers_every_boss_phase_and_break_and_hides_outside_boss_play);
    RUN_TEST(test_bottom_dock_lifts_cleanly_above_brush_badge_relics_and_showcase_badge);
    RUN_TEST(test_explanation_banner_durations_and_fade_curves);
    RUN_TEST(test_render_reset_vfx_clears_all_skill_deny_timers);
    RUN_TEST(test_shake_pool_prevents_amplitude_leak_and_evicts_lowest_magnitude);
    RUN_TEST(test_break_callout_expires_early_on_break_end_and_boss_phase);
    RUN_TEST(test_intruder_boss_phase_and_break_do_not_clobber_main_ryu_vfx);
    RUN_TEST(test_boss_cue_active_counters_and_break_priority);
    RUN_TEST(test_ryu_phase1_real_storm_orb_strike_triggers_lightning_rod_cue);
    RUN_TEST(test_boss_cue_dual_boss_and_normal_wave_intruder_cues);
    RUN_TEST(test_counter_callouts_spawn_and_deduplicate_for_feather_and_lightning_rod);
    RUN_TEST(test_guide_layout_places_every_dot_apart_and_inside_the_panel);
    RUN_TEST(test_camera_push_is_capped_continuous_and_obeys_the_comfort_settings);
    RUN_TEST(test_seal_grows_with_every_tier_and_only_the_grand_one_flashes);
    RUN_TEST(test_kill_answer_escalates_with_the_chain_then_saturates);
    RUN_TEST(test_boss_death_blooms_holds_still_and_then_bursts);
    RUN_TEST(test_shrine_heart_only_beats_in_danger_and_races_near_the_end);
    RUN_TEST(test_decoration_fades_as_the_field_fills_but_never_vanishes);
    RUN_TEST(test_seal_reuses_the_drawn_loop_and_drops_the_lead_in);
    RUN_TEST(test_urgent_cue_names_the_three_shots_that_land_first);
    RUN_TEST(test_callouts_settle_clear_of_the_shrine_the_brush_and_each_other);
    RUN_TEST(test_side_banner_writes_its_glyphs_in_order_and_leaves_in_time);
    RUN_TEST(test_a_seal_answers_once_for_everything_it_caught);
    RUN_TEST(test_just_deflect_holds_effects_and_spaces_out_its_callout);
    RUN_TEST(test_a_slain_foe_leaves_a_ghost_moving_with_the_blow);
    RUN_TEST(test_entrances_play_for_newcomers_but_not_for_a_field_already_in_place);
    RUN_TEST(test_act_clear_waits_for_the_boss_to_burst);
    RUN_TEST(test_act_clear_waits_for_the_last_boss_to_burst);
    RUN_TEST(test_set_pieces_landing_together_never_exceed_the_limit);
    RUN_TEST(test_a_set_piece_takes_the_place_of_a_fading_reaction);
    RUN_TEST(test_two_bosses_changing_phase_keep_their_own_display);
    RUN_TEST(test_chained_bombs_push_the_camera_once);
    RUN_TEST(test_a_reaction_firing_constantly_names_itself_only_now_and_then);
    RUN_TEST(test_every_overhaul_event_is_answered_and_expires);
    return UNITY_END();
}
