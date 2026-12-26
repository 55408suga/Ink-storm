#include "audio.h"
#include "core.h"
#include "game.h"
#include "synth_voices.h"
#include "unity.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

void setUp(void) {}

void tearDown(void) {}

static int32_t peak_abs(const int16_t *samples, size_t n)
{
    int32_t peak = 0;
    for (size_t i = 0; i < n; ++i) {
        const int32_t v = samples[i] < 0 ? -(int32_t)samples[i] : (int32_t)samples[i];
        if (v > peak) {
            peak = v;
        }
    }
    return peak;
}

static void test_audio_initial_state(void)
{
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(a);
    audio_init(a, UINT64_C(1));
    TEST_ASSERT_EQUAL_INT(BGM_NONE, audio_bgm_track(a));
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    int16_t samples[256];
    memset(samples, 0x55, sizeof samples);
    audio_render(a, samples, 256);
    for (size_t i = 0; i < 256; ++i) {
        TEST_ASSERT_EQUAL_INT16(0, samples[i]);
    }

    audio_consume_events(a, NULL);
    audio_render(a, samples, 0);
    TEST_ASSERT_TRUE(audio_validate_finite(a));
    free(a);
}

static void test_audio_se_events_audible(void)
{
    static const GameEventType se_events[] = {
        EV_KILL,         EV_DEFLECT,    EV_SLAM,           EV_IGNITE,        EV_STORM_ZAP,
        EV_THUNDERBURST, EV_CATACLYSM,  EV_WIND_TELEGRAPH, EV_CYCLONE,       EV_GALE,
        EV_ORB_PICKUP,   EV_SHRINE_HIT, EV_SURGE_START,    EV_BOSS_ENTER,    EV_BOSS_PHASE,
        EV_WAVE_CLEAR,   EV_ACT_CLEAR,  EV_REWARD_PICK,    EV_REWARD_REROLL, EV_BOSS_PART_BREAK,
        EV_SKILL_DENIED, EV_GAME_OVER,  EV_PURIFY,
    };

    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *buf = calloc(AUDIO_SAMPLE_RATE, sizeof *buf);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(buf);

    for (size_t i = 0; i < sizeof se_events / sizeof se_events[0]; ++i) {
        audio_init(a, UINT64_C(42) + i);
        audio_set_volumes(a, 80, 0, 85);
        g->phase = RUN_PHASE_GAME_OVER;
        g->run.chain = 3;
        g->event_count = 1;
        memset(&g->events[0], 0, sizeof g->events[0]);
        g->events[0].type = se_events[i];

        audio_consume_events(a, g);
        audio_render(a, buf, AUDIO_SAMPLE_RATE);

        const int32_t peak = peak_abs(buf, AUDIO_SAMPLE_RATE);
        TEST_ASSERT_TRUE_MESSAGE(peak >= 1000 && peak <= 32767, "SE peak out of range");
        TEST_ASSERT_TRUE(audio_validate_finite(a));
    }

    free(buf);
    free(a);
    game_destroy(g);
}

static void test_audio_lobby_external_pause_and_stamp(void)
{
    AudioState *a = calloc(1, sizeof *a);
    AudioState *b = calloc(1, sizeof *b);
    int16_t *buf_a = calloc(AUDIO_SAMPLE_RATE, sizeof *buf_a);
    int16_t *buf_b = calloc(AUDIO_SAMPLE_RATE, sizeof *buf_b);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(b);
    TEST_ASSERT_NOT_NULL(buf_a);
    TEST_ASSERT_NOT_NULL(buf_b);

    /* 1. Lobby mode switches to BGM_LOBBY and renders deterministic finite audio */
    audio_init(a, UINT64_C(77));
    audio_init(b, UINT64_C(77));
    audio_set_lobby_mode(a, true);
    audio_set_lobby_mode(b, true);
    TEST_ASSERT_EQUAL_INT(BGM_LOBBY, audio_bgm_track(a));
    audio_render(a, buf_a, AUDIO_SAMPLE_RATE);
    audio_render(b, buf_b, AUDIO_SAMPLE_RATE);
    TEST_ASSERT_TRUE(peak_abs(buf_a, AUDIO_SAMPLE_RATE) >= 200);
    TEST_ASSERT_EQUAL_MEMORY(buf_a, buf_b, AUDIO_SAMPLE_RATE * sizeof buf_a[0]);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    /* 2. External BGM suppresses procedural BGM instruments while SE still plays */
    audio_init(a, UINT64_C(88));
    audio_set_volumes(a, 100, 100, 0);
    audio_set_lobby_mode(a, true);
    a->wind_target = 0.0f;
    audio_set_external_bgm(a, true);
    TEST_ASSERT_EQUAL_INT(BGM_LOBBY, audio_bgm_track(a));
    audio_render(a, buf_a, AUDIO_SAMPLE_RATE / 2);
    TEST_ASSERT_EQUAL_INT32(0, peak_abs(buf_a, AUDIO_SAMPLE_RATE / 2));

    audio_set_volumes(a, 100, 100, 85);
    audio_trigger_ui_stamp(a);
    audio_render(a, buf_a, AUDIO_SAMPLE_RATE / 2);
    TEST_ASSERT_TRUE(peak_abs(buf_a, AUDIO_SAMPLE_RATE / 2) >= 1000);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    /* 3. Pause zeroes brush_target */
    audio_init(a, UINT64_C(99));
    a->brush_target = 0.85f;
    audio_set_paused(a, true);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, a->brush_target);
    TEST_ASSERT_TRUE(a->paused);

    free(buf_b);
    free(buf_a);
    free(b);
    free(a);
}

static void test_audio_heavy_load(void)
{
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);

    audio_init(a, UINT64_C(99));
    g->phase = RUN_PHASE_PLAYING;
    g->run.wave_index = GAME_BOSS_WAVE_INDEX;
    g->run.chain = 5;

    int16_t buf[AUDIO_SAMPLES_PER_TICK];
    for (int tick = 0; tick < 120; ++tick) {
        g->event_count = GAME_MAX_EVENTS;
        for (int i = 0; i < GAME_MAX_EVENTS; ++i) {
            memset(&g->events[i], 0, sizeof g->events[i]);
            g->events[i].type = (GameEventType)(1 + ((tick + i) % (EV_TYPE_COUNT - 1)));
        }
        audio_consume_events(a, g);
        audio_render(a, buf, AUDIO_SAMPLES_PER_TICK);
        for (size_t s = 0; s < AUDIO_SAMPLES_PER_TICK; ++s) {
            TEST_ASSERT_TRUE(buf[s] >= -32767 && buf[s] <= 32767);
        }
        TEST_ASSERT_TRUE(audio_validate_finite(a));
    }

    free(a);
    game_destroy(g);
}

static void test_audio_bgm_tracks(void)
{
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);

    audio_init(a, UINT64_C(7));
    g->event_count = 0;

    typedef struct {
        RunPhase phase;
        int32_t wave;
        BgmTrack expected;
    } BgmCase;

    const BgmCase cases[] = {
        {RUN_PHASE_ACT_TRANSITION, 0, BGM_BATTLE},
        {RUN_PHASE_PLAYING, 0, BGM_BATTLE},
        {RUN_PHASE_WAVE_AFTERMATH, 2, BGM_BATTLE},
        {RUN_PHASE_REWARD, 2, BGM_BATTLE},
        {RUN_PHASE_PLAYING, GAME_BOSS_WAVE_INDEX, BGM_BOSS},
        {RUN_PHASE_WAVE_AFTERMATH, GAME_BOSS_WAVE_INDEX, BGM_BOSS},
        {RUN_PHASE_VICTORY, GAME_BOSS_WAVE_INDEX, BGM_VICTORY},
        {RUN_PHASE_REWARD, GAME_BOSS_WAVE_INDEX, BGM_BATTLE}, /* Endless continuation */
        {RUN_PHASE_ACT_TRANSITION, 0, BGM_BATTLE},
        {RUN_PHASE_SHRINE_BREAK, 1, BGM_NONE},
        {RUN_PHASE_GAME_OVER, 1, BGM_NONE},
    };

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        g->phase = cases[i].phase;
        g->run.wave_index = cases[i].wave;
        if (i == 7) {
            g->run.endless_loop = 1;
        }
        audio_consume_events(a, g);
        TEST_ASSERT_EQUAL_INT(cases[i].expected, audio_bgm_track(a));
    }

    /* Verify rendering across BGM_VICTORY -> BGM_BATTLE endless transition stays finite */
    audio_init(a, UINT64_C(8));
    int16_t buf[AUDIO_SAMPLES_PER_TICK * 4];
    g->phase = RUN_PHASE_VICTORY;
    g->run.endless_loop = 0;
    audio_consume_events(a, g);
    audio_render(a, buf, AUDIO_SAMPLES_PER_TICK);
    TEST_ASSERT_EQUAL_INT(BGM_VICTORY, audio_bgm_track(a));
    TEST_ASSERT_EQUAL_INT(BGM_VICTORY, a->active_bgm);

    g->phase = RUN_PHASE_REWARD;
    g->run.endless_loop = 1;
    audio_consume_events(a, g);
    audio_render(a, buf, AUDIO_SAMPLES_PER_TICK * 4);
    TEST_ASSERT_EQUAL_INT(BGM_BATTLE, audio_bgm_track(a));
    TEST_ASSERT_EQUAL_INT(BGM_BATTLE, a->active_bgm);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    free(a);
    game_destroy(g);
}

static void test_audio_volumes(void)
{
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    AudioState *b = calloc(1, sizeof *b);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(b);

    g->phase = RUN_PHASE_PLAYING;
    g->event_count = 1;
    memset(&g->events[0], 0, sizeof g->events[0]);
    g->events[0].type = EV_KILL;

    int16_t buf_a[AUDIO_SAMPLES_PER_TICK * 4];
    int16_t buf_b[AUDIO_SAMPLES_PER_TICK * 4];

    /* master = 0 -> silence */
    audio_init(a, UINT64_C(11));
    audio_set_volumes(a, 0, 100, 100);
    audio_consume_events(a, g);
    audio_render(a, buf_a, sizeof buf_a / sizeof buf_a[0]);
    TEST_ASSERT_EQUAL_INT32(0, peak_abs(buf_a, sizeof buf_a / sizeof buf_a[0]));

    /* se = 0 with bgm = 0 and SE-only -> silence */
    audio_init(a, UINT64_C(11));
    audio_set_volumes(a, 100, 0, 0);
    audio_consume_events(a, g);
    audio_render(a, buf_a, sizeof buf_a / sizeof buf_a[0]);
    TEST_ASSERT_EQUAL_INT32(0, peak_abs(buf_a, sizeof buf_a / sizeof buf_a[0]));

    /* 200 clamped to 100 */
    audio_init(a, UINT64_C(11));
    audio_init(b, UINT64_C(11));
    audio_set_volumes(a, 200, 200, 200);
    audio_set_volumes(b, 100, 100, 100);
    audio_consume_events(a, g);
    audio_consume_events(b, g);
    audio_render(a, buf_a, sizeof buf_a / sizeof buf_a[0]);
    audio_render(b, buf_b, sizeof buf_b / sizeof buf_b[0]);
    TEST_ASSERT_EQUAL_MEMORY(buf_a, buf_b, sizeof buf_a);

    free(b);
    free(a);
    game_destroy(g);
}

static void setup_tick_event(GameState *g, int tick)
{
    g->phase = RUN_PHASE_PLAYING;
    g->run.wave_index = 0;
    g->run.chain = tick + 1;
    g->event_count = 1;
    memset(&g->events[0], 0, sizeof g->events[0]);
    if (tick == 0) {
        g->events[0].type = EV_CYCLONE;
    } else if (tick == 1) {
        g->events[0].type = EV_KILL;
    } else {
        g->events[0].type = EV_DEFLECT;
    }
}

static void test_audio_determinism(void)
{
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    AudioState *b = calloc(1, sizeof *b);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(b);

    enum { TOTAL = AUDIO_SAMPLES_PER_TICK * 3 };
    int16_t out_a[TOTAL];
    int16_t out_b[TOTAL];

    /* Per-tick consume + render */
    audio_init(a, UINT64_C(12345));
    for (int t = 0; t < 3; ++t) {
        setup_tick_event(g, t);
        audio_consume_events(a, g);
        audio_render(a, out_a + (size_t)t * AUDIO_SAMPLES_PER_TICK, AUDIO_SAMPLES_PER_TICK);
    }

    /* Batched 0, 2, 1 ticks */
    audio_init(b, UINT64_C(12345));
    audio_render(b, out_b, 0);
    setup_tick_event(g, 0);
    audio_consume_events(b, g);
    setup_tick_event(g, 1);
    audio_consume_events(b, g);
    audio_render(b, out_b, AUDIO_SAMPLES_PER_TICK * 2);
    setup_tick_event(g, 2);
    audio_consume_events(b, g);
    audio_render(b, out_b + AUDIO_SAMPLES_PER_TICK * 2, AUDIO_SAMPLES_PER_TICK);

    TEST_ASSERT_EQUAL_MEMORY(out_a, out_b, sizeof out_a);

    free(b);
    free(a);
    game_destroy(g);
}

static void test_audio_ticks_keep_subtick_offsets_after_renderer_runs_ahead(void)
{
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *buf = calloc(AUDIO_SAMPLE_RATE, sizeof *buf);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(buf);
    audio_init(a, UINT64_C(5));
    g->phase = RUN_PHASE_PLAYING;
    g->event_count = 0;

    const size_t ahead = AUDIO_SAMPLES_PER_TICK * 10u + 100u;
    audio_render(a, buf, ahead);
    for (int t = 0; t < 3; ++t) {
        audio_consume_events(a, g);
    }
    TEST_ASSERT_EQUAL_INT32(3, a->state_q_count);
    for (int t = 0; t < 3; ++t) {
        const AudioTickState *st = &a->state_q[(a->state_q_head + t) % AUDIO_STATE_QUEUE_CAP];
        TEST_ASSERT_EQUAL_UINT64(ahead + (uint64_t)t * AUDIO_SAMPLES_PER_TICK, st->at_sample);
    }
    free(buf);
    free(a);
    game_destroy(g);
}

static void test_audio_lobby_entry_drops_stale_combat_state(void)
{
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t buf[AUDIO_SAMPLES_PER_TICK * 4];
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    audio_init(a, UINT64_C(6));

    g->phase = RUN_PHASE_PLAYING;
    g->player.painting = true;
    g->player.stroke_speed = 900.0f;
    g->event_count = 1;
    memset(&g->events[0], 0, sizeof g->events[0]);
    g->events[0].type = EV_SHRINE_HIT;
    for (int t = 0; t < 4; ++t) {
        audio_consume_events(a, g);
    }
    audio_render(a, buf, 10);
    TEST_ASSERT_TRUE(a->state_q_count > 0);

    audio_set_lobby_mode(a, true);
    TEST_ASSERT_EQUAL_INT32(0, a->state_q_count);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, a->brush_target);
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        TEST_ASSERT_TRUE(!a->voices[i].active || a->voices[i].releasing);
    }
    audio_render(a, buf, sizeof buf / sizeof buf[0]);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, a->brush_target);
    TEST_ASSERT_EQUAL_INT(BGM_LOBBY, a->active_bgm);

    g->event_count = 0;
    g->config.brush_style = BRUSH_STYLE_QUILL;
    audio_consume_lobby_events(a, g);
    audio_render(a, buf, AUDIO_SAMPLES_PER_TICK * 2);
    TEST_ASSERT_TRUE(a->lobby_mode);
    TEST_ASSERT_TRUE(a->brush_target > 0.5f);
    TEST_ASSERT_EQUAL_INT32(BRUSH_STYLE_QUILL, a->brush_style);
    TEST_ASSERT_EQUAL_INT(BGM_LOBBY, a->active_bgm);
    free(a);
    game_destroy(g);
}

static void test_audio_spam_never_steals_milestone_voices(void)
{
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(a);
    audio_init(a, UINT64_C(9));
    audio_voice_spawn(a, AUDIO_VOICE_WAVE_CLEAR, 0, 392.0f, 0.0f);
    audio_voice_spawn(a, AUDIO_VOICE_SHRINE_GONG, 0, 152.0f, 0.0f);
    for (int i = 0; i < 60; ++i) {
        audio_voice_spawn(a, AUDIO_VOICE_STORM_ZAP, 0, 1320.0f, 0.0f);
        audio_voice_spawn(a, AUDIO_VOICE_KILL_TAIKO, 0, 135.0f, 0.0f);
        audio_voice_spawn(a, AUDIO_VOICE_CYCLONE_SWIRL, 0, 145.0f, 0.0f);
    }
    int wave_clear = 0;
    int gong = 0;
    int zaps = 0;
    int kills = 0;
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        if (!a->voices[i].active) {
            continue;
        }
        wave_clear += a->voices[i].kind == AUDIO_VOICE_WAVE_CLEAR ? 1 : 0;
        gong += a->voices[i].kind == AUDIO_VOICE_SHRINE_GONG ? 1 : 0;
        zaps += a->voices[i].kind == AUDIO_VOICE_STORM_ZAP ? 1 : 0;
        kills += a->voices[i].kind == AUDIO_VOICE_KILL_TAIKO ? 1 : 0;
    }
    TEST_ASSERT_EQUAL_INT(1, wave_clear);
    TEST_ASSERT_EQUAL_INT(1, gong);
    TEST_ASSERT_TRUE(zaps <= 3);
    TEST_ASSERT_TRUE(kills <= 4);
    free(a);
}

static int count_active_kind(const AudioState *a, AudioVoiceKind kind)
{
    int n = 0;
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        n += a->voices[i].active && a->voices[i].kind == kind ? 1 : 0;
    }
    return n;
}

static const AudioVoice *newest_voice(const AudioState *a)
{
    const AudioVoice *best = NULL;
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        const AudioVoice *v = &a->voices[i];
        if (v->active && (best == NULL || v->birth_seq > best->birth_seq)) {
            best = v;
        }
    }
    return best;
}

static void render_silence(AudioState *a, size_t n)
{
    int16_t buf[1024];
    while (n > 0) {
        const size_t chunk = n < 1024u ? n : 1024u;
        audio_render(a, buf, chunk);
        n -= chunk;
    }
}

/* Spawns one voice now and reports whether a slot was actually taken. */
static bool spawn_now(AudioState *a, AudioVoiceKind kind, float freq)
{
    const uint64_t seq = a->voice_seq;
    audio_voice_spawn(a, kind, a->samples_rendered, freq, 0.0f);
    return a->voice_seq != seq;
}

static void test_audio_thunderburst_retriggers_no_faster_than_024s_and_reactions_cap_at_two(void)
{
    enum { GAP = AUDIO_SAMPLE_RATE * 24 / 100 };
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(a);
    audio_init(a, UINT64_C(31));

    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_THUNDERBURST, 62.0f));
    for (int i = 0; i < 8; ++i) {
        TEST_ASSERT_FALSE(spawn_now(a, AUDIO_VOICE_THUNDERBURST, 62.0f));
    }
    render_silence(a, GAP - 1);
    TEST_ASSERT_FALSE(spawn_now(a, AUDIO_VOICE_THUNDERBURST, 62.0f));
    render_silence(a, 1);
    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_THUNDERBURST, 62.0f));

    for (int i = 0; i < 12; ++i) {
        render_silence(a, GAP);
        TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_THUNDERBURST, 62.0f));
        TEST_ASSERT_TRUE(count_active_kind(a, AUDIO_VOICE_THUNDERBURST) <= 2);
    }
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    /* Clearing the retrigger gaps isolates the per-kind cap. */
    audio_init(a, UINT64_C(31));
    for (int i = 0; i < 5; ++i) {
        a->thunderburst_next_sample = 0;
        a->storm_zap_next_sample = 0;
        TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_THUNDERBURST, 62.0f));
        TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_STORM_ZAP, 1320.0f));
    }
    TEST_ASSERT_EQUAL_INT(2, count_active_kind(a, AUDIO_VOICE_THUNDERBURST));
    TEST_ASSERT_EQUAL_INT(2, count_active_kind(a, AUDIO_VOICE_STORM_ZAP));
    free(a);
}

static void test_audio_thunderburst_chain_softens_then_recovers_after_075s_quiet(void)
{
    enum { GAP = AUDIO_SAMPLE_RATE * 24 / 100, CHAIN = AUDIO_SAMPLE_RATE * 75 / 100 };
    static const float k_chain_gain[] = {1.00f, 0.87f, 0.74f, 0.61f, 0.48f, 0.48f, 0.48f};
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(a);
    audio_init(a, UINT64_C(32));

    for (size_t i = 0; i < sizeof k_chain_gain / sizeof k_chain_gain[0]; ++i) {
        if (i > 0) {
            render_silence(a, GAP);
        }
        TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_THUNDERBURST, 62.0f));
        const AudioVoice *v = newest_voice(a);
        TEST_ASSERT_NOT_NULL(v);
        TEST_ASSERT_EQUAL_INT(AUDIO_VOICE_THUNDERBURST, v->kind);
        TEST_ASSERT_FLOAT_WITHIN(1e-5f, k_chain_gain[i], v->param);
    }

    render_silence(a, CHAIN - 1);
    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_THUNDERBURST, 62.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.48f, newest_voice(a)->param);

    render_silence(a, CHAIN);
    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_THUNDERBURST, 62.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, newest_voice(a)->param);
    free(a);
}

static void test_audio_thunderburst_never_steals_skill_or_milestone_voices(void)
{
    static const AudioVoiceKind k_held[] = {
        AUDIO_VOICE_WAVE_CLEAR,    AUDIO_VOICE_SHRINE_GONG, AUDIO_VOICE_CATACLYSM,
        AUDIO_VOICE_CYCLONE_SWIRL, AUDIO_VOICE_GALE_SLASH,  AUDIO_VOICE_SURGE_KOTO,
    };
    enum { HELD = sizeof k_held / sizeof k_held[0] };
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(a);
    audio_init(a, UINT64_C(33));
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        audio_voice_spawn(a, k_held[i % HELD], 0, 150.0f, 0.0f);
    }
    AudioVoiceKind before[AUDIO_MAX_VOICES];
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        TEST_ASSERT_TRUE(a->voices[i].active);
        before[i] = a->voices[i].kind;
    }

    TEST_ASSERT_FALSE(spawn_now(a, AUDIO_VOICE_THUNDERBURST, 62.0f));
    TEST_ASSERT_EQUAL_UINT64(0, a->thunderburst_next_sample);
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        TEST_ASSERT_TRUE(a->voices[i].active);
        TEST_ASSERT_EQUAL_INT(before[i], a->voices[i].kind);
    }
    free(a);
}

static void test_audio_storm_zap_hops_in_one_tick_share_one_voice_until_012s(void)
{
    enum { GAP = AUDIO_SAMPLE_RATE * 12 / 100, HOPS = 4 };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t buf[AUDIO_SAMPLES_PER_TICK];
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    audio_init(a, UINT64_C(34));

    g->phase = RUN_PHASE_PLAYING;
    g->event_count = HOPS;
    for (int i = 0; i < HOPS; ++i) {
        memset(&g->events[i], 0, sizeof g->events[i]);
        g->events[i].type = EV_STORM_ZAP;
    }
    const uint64_t seq = a->voice_seq;
    audio_consume_events(a, g);
    audio_render(a, buf, AUDIO_SAMPLES_PER_TICK);
    TEST_ASSERT_EQUAL_UINT64(seq + 1u, a->voice_seq);
    TEST_ASSERT_EQUAL_INT(1, count_active_kind(a, AUDIO_VOICE_STORM_ZAP));

    render_silence(a, GAP - AUDIO_SAMPLES_PER_TICK - 1);
    TEST_ASSERT_FALSE(spawn_now(a, AUDIO_VOICE_STORM_ZAP, 1320.0f));
    render_silence(a, 1);
    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_STORM_ZAP, 1320.0f));
    TEST_ASSERT_TRUE(audio_validate_finite(a));
    free(a);
    game_destroy(g);
}

static int32_t render_peak(AudioState *a, int16_t *buf, size_t n)
{
    audio_render(a, buf, n);
    return peak_abs(buf, n);
}

static void test_audio_chained_thunderburst_renders_quieter_than_a_fresh_one(void)
{
    enum { GAP = AUDIO_SAMPLE_RATE * 24 / 100, CHAIN_STEPS = 4 };
    AudioState *a = calloc(1, sizeof *a);
    int16_t *buf = calloc(GAP, sizeof *buf);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(buf);
    audio_init(a, UINT64_C(36));
    audio_set_volumes(a, 100, 0, 100);

    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_THUNDERBURST, 62.0f));
    const int32_t fresh_peak = render_peak(a, buf, GAP);
    int32_t chained_peak = 0;
    for (int i = 0; i < CHAIN_STEPS; ++i) {
        TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_THUNDERBURST, 62.0f));
        chained_peak = render_peak(a, buf, GAP);
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.48f, newest_voice(a)->param);
    TEST_ASSERT_TRUE(fresh_peak >= 1000);
    TEST_ASSERT_TRUE_MESSAGE(chained_peak * 4 < fresh_peak * 3,
                             "chained Thunderburst should render audibly quieter");
    free(buf);
    free(a);
}

static void test_audio_batched_storm_zap_flood_still_queues_a_wave_clear(void)
{
    enum { TICKS = 12 };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    audio_init(a, UINT64_C(37));

    g->phase = RUN_PHASE_PLAYING;
    for (int t = 0; t < TICKS; ++t) {
        g->event_count = GAME_MAX_EVENTS;
        for (int i = 0; i < GAME_MAX_EVENTS; ++i) {
            memset(&g->events[i], 0, sizeof g->events[i]);
            g->events[i].type = EV_STORM_ZAP;
        }
        if (t == TICKS - 1) {
            g->events[GAME_MAX_EVENTS - 1].type = EV_WAVE_CLEAR;
        }
        audio_consume_events(a, g);
    }

    bool wave_clear_queued = false;
    for (int32_t i = 0; i < a->pending_count; ++i) {
        const AudioPendingVoice *p = &a->pending[(a->pending_head + i) % AUDIO_PENDING_VOICE_CAP];
        wave_clear_queued = wave_clear_queued || p->kind == AUDIO_VOICE_WAVE_CLEAR;
    }
    TEST_ASSERT_TRUE(wave_clear_queued);
    TEST_ASSERT_TRUE(a->pending_count <= TICKS);

    render_silence(a, (size_t)AUDIO_SAMPLES_PER_TICK * TICKS);
    TEST_ASSERT_EQUAL_INT(1, count_active_kind(a, AUDIO_VOICE_WAVE_CLEAR));
    free(a);
    game_destroy(g);
}

static void setup_reaction_storm_tick(GameState *g, int tick)
{
    g->phase = RUN_PHASE_PLAYING;
    g->run.wave_index = 0;
    g->event_count = 0;
    static const GameEventType seq[] = {EV_THUNDERBURST, EV_STORM_ZAP, EV_STORM_ZAP,
                                        EV_THUNDERBURST, EV_STORM_ZAP};
    const int n = 1 + tick % 5;
    for (int i = 0; i < n; ++i) {
        memset(&g->events[i], 0, sizeof g->events[i]);
        g->events[i].type = seq[(tick + i) % 5];
        g->event_count++;
    }
}

static void test_audio_reaction_limits_match_per_tick_and_batched_and_reset_in_lobby(void)
{
    enum { TICKS = 72, BATCH = 6, TOTAL = AUDIO_SAMPLES_PER_TICK * TICKS };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    AudioState *b = calloc(1, sizeof *b);
    int16_t *out_a = calloc(TOTAL, sizeof *out_a);
    int16_t *out_b = calloc(TOTAL, sizeof *out_b);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(b);
    TEST_ASSERT_NOT_NULL(out_a);
    TEST_ASSERT_NOT_NULL(out_b);

    audio_init(a, UINT64_C(35));
    audio_set_volumes(a, 100, 0, 100);
    for (int t = 0; t < TICKS; ++t) {
        setup_reaction_storm_tick(g, t);
        audio_consume_events(a, g);
        audio_render(a, out_a + (size_t)t * AUDIO_SAMPLES_PER_TICK, AUDIO_SAMPLES_PER_TICK);
    }

    audio_init(b, UINT64_C(35));
    audio_set_volumes(b, 100, 0, 100);
    for (int t = 0; t < TICKS; t += BATCH) {
        for (int k = 0; k < BATCH; ++k) {
            setup_reaction_storm_tick(g, t + k);
            audio_consume_events(b, g);
        }
        audio_render(b, out_b + (size_t)t * AUDIO_SAMPLES_PER_TICK,
                     (size_t)AUDIO_SAMPLES_PER_TICK * BATCH);
    }
    TEST_ASSERT_TRUE(peak_abs(out_a, TOTAL) >= 1000);
    TEST_ASSERT_EQUAL_MEMORY(out_a, out_b, TOTAL * sizeof *out_a);
    TEST_ASSERT_EQUAL_UINT64(a->voice_seq, b->voice_seq);

    (void)spawn_now(b, AUDIO_VOICE_THUNDERBURST, 62.0f);
    (void)spawn_now(b, AUDIO_VOICE_STORM_ZAP, 1320.0f);
    TEST_ASSERT_TRUE(b->thunderburst_next_sample > b->samples_rendered);
    TEST_ASSERT_TRUE(b->storm_zap_next_sample > b->samples_rendered);
    audio_set_lobby_mode(b, true);
    TEST_ASSERT_EQUAL_UINT64(0, b->thunderburst_next_sample);
    TEST_ASSERT_EQUAL_UINT64(0, b->thunderburst_chain_until);
    TEST_ASSERT_EQUAL_UINT64(0, b->storm_zap_next_sample);
    TEST_ASSERT_EQUAL_UINT8(0, b->thunderburst_chain);
    TEST_ASSERT_TRUE(spawn_now(b, AUDIO_VOICE_THUNDERBURST, 62.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, newest_voice(b)->param);
    TEST_ASSERT_TRUE(spawn_now(b, AUDIO_VOICE_STORM_ZAP, 1320.0f));
    TEST_ASSERT_TRUE(audio_validate_finite(b));

    free(out_b);
    free(out_a);
    free(b);
    free(a);
    game_destroy(g);
}

static void render_brush(AudioState *a, int32_t style, bool dry, bool surge, int16_t *buf, size_t n)
{
    audio_init(a, UINT64_C(21));
    audio_set_volumes(a, 100, 0, 100);
    a->brush_target = 0.9f;
    a->brush_env = 0.9f;
    a->brush_style = style;
    a->brush_dry = dry;
    a->brush_surge = surge;
    audio_render(a, buf, n);
}

static void test_audio_brush_scrape_differs_per_brush_and_state(void)
{
    enum { N = AUDIO_SAMPLES_PER_TICK * 6, VARIANTS = 5 };
    AudioState *a = calloc(1, sizeof *a);
    int16_t *bufs = calloc((size_t)N * VARIANTS, sizeof *bufs);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(bufs);
    render_brush(a, BRUSH_STYLE_HEAVY, false, false, bufs, N);
    render_brush(a, BRUSH_STYLE_EMBER, false, false, bufs + N, N);
    render_brush(a, BRUSH_STYLE_QUILL, false, false, bufs + 2 * N, N);
    render_brush(a, BRUSH_STYLE_HEAVY, true, false, bufs + 3 * N, N);
    render_brush(a, BRUSH_STYLE_HEAVY, false, true, bufs + 4 * N, N);
    for (int i = 0; i < VARIANTS; ++i) {
        TEST_ASSERT_TRUE(peak_abs(bufs + i * N, N) > 200);
        for (int j = i + 1; j < VARIANTS; ++j) {
            TEST_ASSERT_TRUE(memcmp(bufs + i * N, bufs + j * N, N * sizeof *bufs) != 0);
        }
    }
    free(bufs);
    free(a);
}

static void test_audio_pause_ducks_procedural_bgm(void)
{
    enum { N = AUDIO_SAMPLE_RATE };
    AudioState *a = calloc(1, sizeof *a);
    int16_t *loud = calloc(N, sizeof *loud);
    int16_t *ducked = calloc(N, sizeof *ducked);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(loud);
    TEST_ASSERT_NOT_NULL(ducked);
    audio_init(a, UINT64_C(31));
    audio_set_volumes(a, 100, 100, 0);
    audio_set_lobby_mode(a, true);
    audio_render(a, loud, N);
    audio_render(a, loud, N);

    audio_init(a, UINT64_C(31));
    audio_set_volumes(a, 100, 100, 0);
    audio_set_lobby_mode(a, true);
    audio_set_paused(a, true);
    audio_render(a, ducked, N);
    audio_render(a, ducked, N);
    TEST_ASSERT_TRUE(peak_abs(ducked, N) * 2 < peak_abs(loud, N));
    TEST_ASSERT_TRUE(peak_abs(ducked, N) > 0);
    free(ducked);
    free(loud);
    free(a);
}

static void test_audio_ui_cues_are_audible(void)
{
    static const AudioUiCue cues[] = {AUDIO_UI_CLICK, AUDIO_UI_BACK, AUDIO_UI_DENY,
                                      AUDIO_UI_PREVIEW};
    AudioState *a = calloc(1, sizeof *a);
    int16_t *buf = calloc(AUDIO_SAMPLE_RATE / 4, sizeof *buf);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(buf);
    for (size_t i = 0; i < sizeof cues / sizeof cues[0]; ++i) {
        audio_init(a, UINT64_C(3));
        audio_set_volumes(a, 100, 0, 100);
        audio_trigger_ui_cue(a, cues[i]);
        audio_render(a, buf, AUDIO_SAMPLE_RATE / 4);
        TEST_ASSERT_TRUE(peak_abs(buf, AUDIO_SAMPLE_RATE / 4) >= 1000);
    }
    free(buf);
    free(a);
}

static void one_event(GameState *g, GameEventType type)
{
    g->phase = RUN_PHASE_PLAYING;
    g->event_count = 1;
    memset(&g->events[0], 0, sizeof g->events[0]);
    g->events[0].type = type;
}

static void test_audio_batched_same_kind_voices_match_per_tick(void)
{
    enum { TOTAL = AUDIO_SAMPLES_PER_TICK * 3 };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    AudioState *b = calloc(1, sizeof *b);
    int16_t *out_a = calloc(TOTAL, sizeof *out_a);
    int16_t *out_b = calloc(TOTAL, sizeof *out_b);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(b);
    TEST_ASSERT_NOT_NULL(out_a);
    TEST_ASSERT_NOT_NULL(out_b);

    audio_init(a, UINT64_C(4));
    for (int t = 0; t < 3; ++t) {
        one_event(g, EV_SKILL_DENIED);
        audio_consume_events(a, g);
        audio_render(a, out_a + (size_t)t * AUDIO_SAMPLES_PER_TICK, AUDIO_SAMPLES_PER_TICK);
    }

    audio_init(b, UINT64_C(4));
    for (int t = 0; t < 3; ++t) {
        one_event(g, EV_SKILL_DENIED);
        audio_consume_events(b, g);
    }
    audio_render(b, out_b, TOTAL);
    TEST_ASSERT_EQUAL_MEMORY(out_a, out_b, TOTAL * sizeof *out_a);

    free(out_b);
    free(out_a);
    free(b);
    free(a);
    game_destroy(g);
}

static void test_audio_scene_change_drops_unplayed_combat_voice_but_keeps_ui(void)
{
    enum { N = AUDIO_SAMPLE_RATE / 4 };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *buf = calloc(N, sizeof *buf);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(buf);

    audio_init(a, UINT64_C(5));
    audio_set_volumes(a, 100, 0, 100);
    one_event(g, EV_SKILL_DENIED);
    audio_consume_events(a, g);
    audio_set_lobby_mode(a, true);
    audio_render(a, buf, N);
    TEST_ASSERT_EQUAL_INT32(0, peak_abs(buf, N));

    audio_init(a, UINT64_C(5));
    audio_set_volumes(a, 100, 0, 100);
    audio_trigger_ui_cue(a, AUDIO_UI_DENY);
    audio_set_lobby_mode(a, true);
    audio_render(a, buf, N);
    TEST_ASSERT_TRUE(peak_abs(buf, N) >= 1000);

    free(buf);
    free(a);
    game_destroy(g);
}

static void render_skill(AudioState *a, GameState *g, GameEventType type, bool dry, float surge,
                         int16_t *buf, size_t n)
{
    audio_init(a, UINT64_C(6));
    audio_set_volumes(a, 100, 0, 100);
    g->player.dry = dry;
    g->player.surge_t = surge;
    one_event(g, type);
    audio_consume_events(a, g);
    audio_render(a, buf, n);
}

static void test_audio_skill_voices_reflect_dry_and_surge(void)
{
    enum { N = AUDIO_SAMPLES_PER_TICK * 8 };
    static const GameEventType k_skills[2] = {EV_CYCLONE, EV_GALE};
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *bufs = calloc((size_t)N * 3, sizeof *bufs);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(bufs);
    for (int k = 0; k < 2; ++k) {
        render_skill(a, g, k_skills[k], false, 0.0f, bufs, N);
        render_skill(a, g, k_skills[k], true, 0.0f, bufs + N, N);
        render_skill(a, g, k_skills[k], false, 2.0f, bufs + 2 * N, N);
        TEST_ASSERT_TRUE(memcmp(bufs, bufs + N, N * sizeof *bufs) != 0);
        TEST_ASSERT_TRUE(memcmp(bufs, bufs + 2 * N, N * sizeof *bufs) != 0);
    }
    free(bufs);
    free(a);
    game_destroy(g);
}

static double rms_of(const int16_t *samples, size_t n)
{
    double sum = 0.0;
    for (size_t i = 0; i < n; ++i) {
        sum += (double)samples[i] * (double)samples[i];
    }
    return n > 0 ? sqrt(sum / (double)n) : 0.0;
}

typedef struct {
    GameState *g;
    AudioState *a;
    int16_t tick[AUDIO_SAMPLES_PER_TICK];
} BrushRig;

static BrushRig *brush_rig_create(void)
{
    BrushRig *rig = calloc(1, sizeof *rig);
    TEST_ASSERT_NOT_NULL(rig);
    rig->g = game_create(NULL);
    rig->a = calloc(1, sizeof *rig->a);
    TEST_ASSERT_NOT_NULL(rig->g);
    TEST_ASSERT_NOT_NULL(rig->a);
    audio_init(rig->a, UINT64_C(11));
    audio_set_volumes(rig->a, 100, 0, 100);
    audio_set_lobby_mode(rig->a, true);
    rig->g->config.brush_style = BRUSH_STYLE_HEAVY;
    rig->g->event_count = 0;
    return rig;
}

static void brush_rig_destroy(BrushRig *rig)
{
    TEST_ASSERT_TRUE(audio_validate_finite(rig->a));
    game_destroy(rig->g);
    free(rig->a);
    free(rig);
}

static void brush_rig_queue(BrushRig *rig, bool painting, float stroke_speed)
{
    rig->g->player.painting = painting;
    rig->g->player.stroke_speed = stroke_speed;
    audio_consume_lobby_events(rig->a, rig->g);
}

static double brush_rig_tick(BrushRig *rig, bool painting, float stroke_speed)
{
    brush_rig_queue(rig, painting, stroke_speed);
    audio_render(rig->a, rig->tick, AUDIO_SAMPLES_PER_TICK);
    return rms_of(rig->tick, AUDIO_SAMPLES_PER_TICK);
}

static double brush_rig_steady_rms(BrushRig *rig, float stroke_speed)
{
    for (int t = 0; t < 12; ++t) {
        (void)brush_rig_tick(rig, true, stroke_speed);
    }
    double steady = 0.0;
    for (int t = 0; t < 6; ++t) {
        steady += brush_rig_tick(rig, true, stroke_speed) / 6.0;
    }
    TEST_ASSERT_TRUE(steady > 200.0);
    return steady;
}

static void test_audio_brush_rides_through_a_still_tick_while_held(void)
{
    BrushRig *rig = brush_rig_create();
    const double steady = brush_rig_steady_rms(rig, 600.0f);

    TEST_ASSERT_TRUE(brush_rig_tick(rig, true, 0.0f) > 0.8 * steady);
    TEST_ASSERT_TRUE(brush_rig_tick(rig, true, 600.0f) > 0.8 * steady);
    brush_rig_destroy(rig);
}

static void test_audio_brush_releases_from_the_first_sample_after_a_lift(void)
{
    BrushRig *rig = brush_rig_create();
    (void)brush_rig_steady_rms(rig, 600.0f);
    const float held_env = rig->a->brush_env;

    brush_rig_queue(rig, false, 0.0f);
    audio_render(rig->a, rig->tick, 1u);
    TEST_ASSERT_TRUE(rig->a->brush_env < held_env);
    audio_render(rig->a, rig->tick, AUDIO_SAMPLES_PER_TICK - 1u);
    TEST_ASSERT_TRUE(rig->a->brush_env < 0.65f * held_env);

    for (int t = 1; t < 6; ++t) {
        (void)brush_rig_tick(rig, false, 0.0f);
    }
    TEST_ASSERT_TRUE(rig->a->brush_env < 0.05f * held_env);

    for (int t = 0; t < 120; ++t) {
        (void)brush_rig_tick(rig, false, 0.0f);
    }
    TEST_ASSERT_EQUAL_INT32(0, peak_abs(rig->tick, AUDIO_SAMPLES_PER_TICK));
    brush_rig_destroy(rig);
}

static void test_audio_fast_stroke_from_silence_reaches_full_level_by_its_second_tick(void)
{
    BrushRig *rig = brush_rig_create();
    for (int t = 0; t < 4; ++t) {
        (void)brush_rig_tick(rig, false, 0.0f);
    }
    TEST_ASSERT_EQUAL_FLOAT(0.0f, rig->a->brush_env);
    (void)brush_rig_tick(rig, true, 900.0f);
    const double second_tick = brush_rig_tick(rig, true, 900.0f);
    const double steady = brush_rig_steady_rms(rig, 900.0f);
    TEST_ASSERT_TRUE(second_tick > 0.9 * steady);
    brush_rig_destroy(rig);
}

static void fill_test_loop(int16_t *pcm, size_t n, uint64_t seed)
{
    uint64_t s = seed;
    float lp = 0.0f;
    for (size_t i = 0; i < n; ++i) {
        s = s * UINT64_C(6364136223846793005) + UINT64_C(1442695040888963407);
        const float white = (float)(s >> 40) * (2.0f / 16777216.0f) - 1.0f;
        lp += 0.2f * (white - lp);
        pcm[i] = (int16_t)lroundf(lp * 9000.0f);
    }
}

typedef struct {
    const int16_t *flow;
    size_t flow_len;
    const int16_t *swish;
    size_t swish_len;
} TestLoops;

static void start_brush_audio(AudioState *a, const TestLoops *loops)
{
    audio_init(a, UINT64_C(21));
    audio_set_volumes(a, 100, 0, 100);
    if (loops != NULL) {
        audio_set_brush_samples(a, loops->flow, loops->flow_len, loops->swish, loops->swish_len);
    }
}

static void paint_held_stroke(AudioState *a, int32_t style, bool dry, bool surge, int16_t *buf,
                              size_t n)
{
    a->brush_target = 1.0f;
    a->brush_env = 1.0f;
    a->brush_active = true;
    a->brush_speed = 0.8f;
    a->brush_style = style;
    a->brush_dry = dry;
    a->brush_surge = surge;
    audio_render(a, buf, n);
}

static void render_brush_with(AudioState *a, const TestLoops *loops, int32_t style, bool dry,
                              bool surge, int16_t *buf, size_t n)
{
    start_brush_audio(a, loops);
    paint_held_stroke(a, style, dry, surge, buf, n);
}

static void test_audio_brush_loops_shape_the_stroke_and_fall_back_cleanly(void)
{
    enum {
        N = AUDIO_SAMPLES_PER_TICK * 6,
        VARIANTS = 5,
        FLOW = AUDIO_SAMPLE_RATE * 3 / 2,
        PAD = AUDIO_SAMPLE_RATE,
        SWISH = AUDIO_SAMPLE_RATE / 3
    };
    AudioState *a = calloc(1, sizeof *a);
    int16_t *flow = calloc(FLOW + PAD, sizeof *flow);
    int16_t *swish = calloc(SWISH, sizeof *swish);
    int16_t *silent = calloc(SWISH, sizeof *silent);
    int16_t *bufs = calloc((size_t)N * VARIANTS, sizeof *bufs);
    int16_t *other = calloc(N, sizeof *other);
    int16_t *procedural = calloc(N, sizeof *procedural);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(flow);
    TEST_ASSERT_NOT_NULL(swish);
    TEST_ASSERT_NOT_NULL(silent);
    TEST_ASSERT_NOT_NULL(bufs);
    TEST_ASSERT_NOT_NULL(other);
    TEST_ASSERT_NOT_NULL(procedural);
    fill_test_loop(flow, FLOW, UINT64_C(0x51));
    fill_test_loop(swish, SWISH, UINT64_C(0x52));
    const TestLoops padded = {flow, FLOW + PAD, swish, SWISH};

    render_brush_with(a, &padded, BRUSH_STYLE_HEAVY, false, false, bufs, N);
    render_brush_with(a, &padded, BRUSH_STYLE_EMBER, false, false, bufs + N, N);
    render_brush_with(a, &padded, BRUSH_STYLE_QUILL, false, false, bufs + 2 * N, N);
    render_brush_with(a, &padded, BRUSH_STYLE_HEAVY, true, false, bufs + 3 * N, N);
    render_brush_with(a, &padded, BRUSH_STYLE_HEAVY, false, true, bufs + 4 * N, N);
    TEST_ASSERT_TRUE(audio_validate_finite(a));
    for (int i = 0; i < VARIANTS; ++i) {
        TEST_ASSERT_TRUE(peak_abs(bufs + i * N, N) > 200);
        for (int j = i + 1; j < VARIANTS; ++j) {
            TEST_ASSERT_TRUE(memcmp(bufs + i * N, bufs + j * N, N * sizeof *bufs) != 0);
        }
    }

    render_brush_with(a, &padded, BRUSH_STYLE_HEAVY, false, false, other, N);
    TEST_ASSERT_EQUAL_MEMORY(bufs, other, N * sizeof *other);
    const TestLoops trimmed = {flow, FLOW, swish, SWISH};
    render_brush_with(a, &trimmed, BRUSH_STYLE_HEAVY, false, false, other, N);
    TEST_ASSERT_EQUAL_MEMORY(bufs, other, N * sizeof *other);

    render_brush_with(a, NULL, BRUSH_STYLE_HEAVY, false, false, procedural, N);
    TEST_ASSERT_TRUE(peak_abs(procedural, N) > 200);
    TEST_ASSERT_TRUE(memcmp(bufs, procedural, N * sizeof *procedural) != 0);
    const TestLoops all_silent = {silent, SWISH, silent, SWISH};
    render_brush_with(a, &all_silent, BRUSH_STYLE_HEAVY, false, false, other, N);
    TEST_ASSERT_EQUAL_MEMORY(procedural, other, N * sizeof *other);
    start_brush_audio(a, &trimmed);
    TEST_ASSERT_NOT_NULL(a->brush_flow_pcm);
    audio_set_brush_samples(a, NULL, 0u, NULL, 0u);
    paint_held_stroke(a, BRUSH_STYLE_HEAVY, false, false, other, N);
    TEST_ASSERT_NULL(a->brush_flow_pcm);
    TEST_ASSERT_NULL(a->brush_swish_pcm);
    TEST_ASSERT_EQUAL_MEMORY(procedural, other, N * sizeof *other);

    free(procedural);
    free(other);
    free(bufs);
    free(silent);
    free(swish);
    free(flow);
    free(a);
}

static void test_audio_skill_voices_blend_attached_loops(void)
{
    enum { N = AUDIO_SAMPLE_RATE, FLOW = AUDIO_SAMPLE_RATE * 3 / 2, SWISH = AUDIO_SAMPLE_RATE / 3 };
    static const GameEventType k_skills[2] = {EV_CYCLONE, EV_GALE};
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *flow = calloc(FLOW, sizeof *flow);
    int16_t *swish = calloc(SWISH, sizeof *swish);
    int16_t *loaded = calloc(N, sizeof *loaded);
    int16_t *procedural = calloc(N, sizeof *procedural);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(flow);
    TEST_ASSERT_NOT_NULL(swish);
    TEST_ASSERT_NOT_NULL(loaded);
    TEST_ASSERT_NOT_NULL(procedural);
    fill_test_loop(flow, FLOW, UINT64_C(0x61));
    fill_test_loop(swish, SWISH, UINT64_C(0x62));
    for (int k = 0; k < 2; ++k) {
        render_skill(a, g, k_skills[k], false, 0.0f, procedural, N);
        audio_init(a, UINT64_C(6));
        audio_set_volumes(a, 100, 0, 100);
        audio_set_brush_samples(a, flow, FLOW, swish, SWISH);
        one_event(g, k_skills[k]);
        audio_consume_events(a, g);
        audio_render(a, loaded, N);
        const int32_t peak = peak_abs(loaded, N);
        TEST_ASSERT_TRUE(peak >= 1000 && peak <= 32767);
        TEST_ASSERT_TRUE(memcmp(loaded, procedural, N * sizeof *loaded) != 0);
        TEST_ASSERT_TRUE(audio_validate_finite(a));
    }
    free(procedural);
    free(loaded);
    free(swish);
    free(flow);
    free(a);
    game_destroy(g);
}

enum { ONSET_WINDOW = AUDIO_SAMPLE_RATE / 200, SWISH_LEAD_IN = AUDIO_SAMPLE_RATE * 45 / 1000 };

static double loudest_window_rms(const int16_t *buf, size_t from, size_t to)
{
    double loudest = 0.0;
    for (size_t at = from; at + ONSET_WINDOW <= to; at += ONSET_WINDOW / 5u) {
        const double r = rms_of(buf + at, ONSET_WINDOW);
        loudest = r > loudest ? r : loudest;
    }
    return loudest;
}

static void render_cast(AudioState *a, GameState *g, const TestLoops *loops, GameEventType type,
                        int32_t style, int16_t *buf, size_t n)
{
    start_brush_audio(a, loops);
    g->config.brush_style = (BrushStyleId)style;
    g->player.dry = false;
    g->player.surge_t = 0.0f;
    one_event(g, type);
    audio_consume_events(a, g);
    audio_render(a, buf, n);
}

static void test_audio_gale_and_cyclone_reach_full_voice_within_20ms_past_a_swish_lead_in(void)
{
    enum {
        N = AUDIO_SAMPLE_RATE / 2,
        EARLY = AUDIO_SAMPLE_RATE / 50,
        PRE_ROLL = AUDIO_SAMPLE_RATE * 3 / 1000,
        FLOW = AUDIO_SAMPLE_RATE * 3 / 2,
        SWISH = AUDIO_SAMPLE_RATE / 3
    };
    static const GameEventType k_skills[2] = {EV_GALE, EV_CYCLONE};
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *flow = calloc(FLOW, sizeof *flow);
    int16_t *swish = calloc(SWISH, sizeof *swish);
    int16_t *buf = calloc(N, sizeof *buf);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(flow);
    TEST_ASSERT_NOT_NULL(swish);
    TEST_ASSERT_NOT_NULL(buf);
    fill_test_loop(flow, FLOW, UINT64_C(0x71));
    fill_test_loop(swish, SWISH, UINT64_C(0x72));
    /* At the plain loop level the swish hides under the pink band, so a late swish would pass. */
    for (size_t i = 0; i < SWISH; ++i) {
        swish[i] = (int16_t)(i < SWISH_LEAD_IN ? swish[i] / 40 : swish[i] * 3);
    }
    const TestLoops loops = {flow, FLOW, swish, SWISH};

    start_brush_audio(a, &loops);
    TEST_ASSERT_NOT_NULL(a->brush_swish_pcm);
    const size_t attack = SWISH_LEAD_IN - (size_t)(a->brush_swish_pcm - swish);
    TEST_ASSERT_TRUE(a->brush_swish_onset + PRE_ROLL >= attack);
    TEST_ASSERT_TRUE(a->brush_swish_onset < attack);
    audio_set_brush_samples(a, NULL, 0u, NULL, 0u);
    TEST_ASSERT_EQUAL_size_t(0u, a->brush_swish_onset);

    for (int k = 0; k < 2; ++k) {
        for (int32_t style = 0; style < BRUSH_STYLE_COUNT; ++style) {
            for (int with_loops = 0; with_loops < 2; ++with_loops) {
                render_cast(a, g, with_loops ? &loops : NULL, k_skills[k], style, buf, N);
                const double early = loudest_window_rms(buf, 0u, EARLY);
                const double loudest = loudest_window_rms(buf, 0u, N);
                TEST_ASSERT_TRUE(loudest > 0.0);
                TEST_ASSERT_TRUE_MESSAGE(early >= 0.9 * loudest, "skill voice slow to speak");
                const int32_t peak = peak_abs(buf, N);
                /* At full 100/100 gain the voice stays clear of hard saturation; at default 80/90
                 * game gain (~0.72x) this leaves ample mixer headroom for external BGM. */
                TEST_ASSERT_TRUE(peak >= 1000 && peak <= 29000);
                TEST_ASSERT_TRUE(audio_validate_finite(a));
            }
        }
    }
    free(buf);
    free(swish);
    free(flow);
    free(a);
    game_destroy(g);
}

static void test_audio_swish_onset_ignores_early_spike_and_late_loud_tail(void)
{
    enum {
        SWISH = AUDIO_SAMPLE_RATE / 3,
        LATE_FROM = AUDIO_SAMPLE_RATE * 220 / 1000,
        PRE_ROLL = AUDIO_SAMPLE_RATE * 3 / 1000,
        MIN_REMAINING = 1024
    };
    AudioState *a = calloc(1, sizeof *a);
    int16_t *swish = calloc(SWISH, sizeof *swish);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(swish);

    /* Case 1: isolated full-scale click inside quiet lead-in must not anchor onset at 0. */
    fill_test_loop(swish, SWISH, UINT64_C(0x91));
    for (size_t i = 0; i < SWISH; ++i) {
        swish[i] = (int16_t)(i < SWISH_LEAD_IN ? swish[i] / 40 : swish[i] * 3);
    }
    swish[10] = INT16_MAX;
    audio_init(a, UINT64_C(1));
    audio_set_brush_samples(a, NULL, 0u, swish, SWISH);
    TEST_ASSERT_NOT_NULL(a->brush_swish_pcm);
    const size_t attack1 = SWISH_LEAD_IN - (size_t)(a->brush_swish_pcm - swish);
    TEST_ASSERT_TRUE(a->brush_swish_onset + PRE_ROLL >= attack1);
    TEST_ASSERT_TRUE(a->brush_swish_onset < attack1);

    /* Case 2: louder late tail must not pull onset past the useful opening body. */
    fill_test_loop(swish, SWISH, UINT64_C(0x92));
    for (size_t i = 0; i < SWISH; ++i) {
        if (i < SWISH_LEAD_IN) {
            swish[i] = (int16_t)(swish[i] / 50);
        } else if (i < LATE_FROM) {
            swish[i] = (int16_t)(swish[i] / 2);
        } else {
            const int32_t boosted = (int32_t)swish[i] * 6;
            swish[i] =
                (int16_t)(boosted > INT16_MAX ? INT16_MAX
                                              : (boosted < -INT16_MAX ? -INT16_MAX : boosted));
        }
    }
    audio_init(a, UINT64_C(2));
    audio_set_brush_samples(a, NULL, 0u, swish, SWISH);
    TEST_ASSERT_NOT_NULL(a->brush_swish_pcm);
    const size_t attack2 = SWISH_LEAD_IN - (size_t)(a->brush_swish_pcm - swish);
    TEST_ASSERT_TRUE(a->brush_swish_onset + PRE_ROLL >= attack2);
    TEST_ASSERT_TRUE(a->brush_swish_onset < attack2 + 128u);
    TEST_ASSERT_TRUE(a->brush_swish_len - a->brush_swish_onset >= (size_t)MIN_REMAINING);

    /* Case 3: isolated full-scale click at index 0 over a quiet (+-256) body. */
    enum { QUIET_N = 4096, QUIET_LEAD = 1500 };
    int16_t *quiet = calloc(QUIET_N, sizeof *quiet);
    TEST_ASSERT_NOT_NULL(quiet);
    quiet[0] = INT16_MAX;
    for (size_t i = QUIET_LEAD; i < QUIET_N; ++i) {
        quiet[i] = (i & 1u) == 0u ? (int16_t)256 : (int16_t)-256;
    }
    audio_init(a, UINT64_C(3));
    audio_set_brush_samples(a, NULL, 0u, quiet, QUIET_N);
    TEST_ASSERT_NOT_NULL(a->brush_swish_pcm);
    TEST_ASSERT_TRUE(a->brush_swish_onset + PRE_ROLL >= (size_t)QUIET_LEAD);
    TEST_ASSERT_TRUE(a->brush_swish_onset < (size_t)QUIET_LEAD);

    free(quiet);
    free(swish);
    free(a);
}

static void test_audio_realtime_mode_caps_queued_lead_at_two_ticks_offline_keeps_full_batch(void)
{
    enum { TICKS = 10, AHEAD = 100 };
    const uint64_t realtime_cap = 2u * (uint64_t)AUDIO_SAMPLES_PER_TICK;
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t buf[AHEAD];
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    for (int realtime = 0; realtime < 2; ++realtime) {
        audio_init(a, UINT64_C(8));
        audio_set_realtime_mode(a, realtime != 0);
        audio_render(a, buf, AHEAD);
        for (int t = 0; t < TICKS; ++t) {
            one_event(g, EV_KILL);
            audio_consume_events(a, g);
        }
        const uint64_t now = a->samples_rendered;
        TEST_ASSERT_EQUAL_INT32(TICKS, a->state_q_count);
        TEST_ASSERT_EQUAL_INT32(TICKS - 1, a->pending_count);
        uint64_t prev_at = 0u;
        for (int t = 0; t < TICKS; ++t) {
            const uint64_t at = a->state_q[(a->state_q_head + t) % AUDIO_STATE_QUEUE_CAP].at_sample;
            if (realtime) {
                TEST_ASSERT_TRUE(at >= now && at <= now + realtime_cap);
                if (t > 0) {
                    TEST_ASSERT_TRUE(at > prev_at);
                }
            } else {
                TEST_ASSERT_EQUAL_UINT64(now + (uint64_t)t * AUDIO_SAMPLES_PER_TICK, at);
            }
            prev_at = at;
        }
        for (int i = 0; i < a->pending_count; ++i) {
            const uint64_t start =
                a->pending[(a->pending_head + i) % AUDIO_PENDING_VOICE_CAP].start_sample;
            const uint64_t tick_at =
                a->state_q[(a->state_q_head + i + 1) % AUDIO_STATE_QUEUE_CAP].at_sample;
            if (realtime) {
                TEST_ASSERT_EQUAL_UINT64(tick_at, start);
            } else {
                TEST_ASSERT_EQUAL_UINT64(now + (uint64_t)(i + 1) * AUDIO_SAMPLES_PER_TICK, start);
            }
        }
        TEST_ASSERT_TRUE(audio_validate_finite(a));
    }
    free(a);
    game_destroy(g);
}

static int active_voices(const AudioState *a, AudioVoiceKind kind)
{
    int n = 0;
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        n += a->voices[i].active && a->voices[i].kind == kind ? 1 : 0;
    }
    return n;
}

static void test_a_phrase_waiting_to_finish_never_holds_back_the_next_sound(void)
{
    AudioState *a = calloc(1, sizeof *a);
    int16_t *pcm = calloc(4096, sizeof *pcm);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(pcm);
    audio_init(a, UINT64_C(5));
    audio_voice_spawn(a, AUDIO_VOICE_WARD_BELL, 20000u, 1.0f, 1.0f);
    audio_voice_spawn(a, AUDIO_VOICE_DEFLECT_BAMBOO, 1000u, 1.0f, 1.0f);
    audio_render(a, pcm, 1200u);
    TEST_ASSERT_EQUAL_INT(1, active_voices(a, AUDIO_VOICE_DEFLECT_BAMBOO));
    TEST_ASSERT_EQUAL_INT(0, active_voices(a, AUDIO_VOICE_WARD_BELL));
    free(pcm);
    free(a);
}

static void test_a_late_frame_moves_a_phrase_without_squashing_it(void)
{
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    audio_init(a, UINT64_C(5));
    audio_set_realtime_mode(a, true);
    g->event_count = 0;
    audio_consume_events(a, g);
    const uint64_t base = 2u * AUDIO_SAMPLES_PER_TICK;
    audio_voice_spawn(a, AUDIO_VOICE_WARD_BELL, base + 4000u, 1.0f, 1.0f);
    audio_voice_spawn(a, AUDIO_VOICE_WARD_BELL, base + 7000u, 1.0f, 1.0f);
    for (int t = 0; t < 6; ++t) {
        audio_consume_events(a, g);
    }
    TEST_ASSERT_EQUAL_INT32(2, a->pending_count);
    const uint64_t first = a->pending[a->pending_head].start_sample;
    const uint64_t second =
        a->pending[(a->pending_head + 1) % AUDIO_PENDING_VOICE_CAP].start_sample;
    TEST_ASSERT_TRUE(second >= first + 2000u);
    free(a);
    game_destroy(g);
}

static void test_audio_realtime_catchup_preserves_brush_onset_at_unaligned_clock(void)
{
    enum { AHEAD = 100, BURST = 4, TAIL = AUDIO_SAMPLES_PER_TICK * 4 };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *buf = calloc(TAIL, sizeof *buf);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(buf);

    audio_init(a, UINT64_C(9));
    audio_set_volumes(a, 100, 0, 100);
    audio_set_external_bgm(a, true);
    audio_set_realtime_mode(a, true);
    audio_render(a, buf, AHEAD);

    g->phase = RUN_PHASE_PLAYING;
    for (int t = 0; t < BURST; ++t) {
        g->player.painting = (t == 0);
        g->player.stroke_speed = (t == 0) ? 700.0f : 0.0f;
        g->event_count = 0;
        if (t == 0) {
            one_event(g, EV_KILL);
        } else if (t == 1) {
            one_event(g, EV_GALE);
        }
        audio_consume_events(a, g);
    }

    TEST_ASSERT_EQUAL_INT32(BURST, a->state_q_count);
    const uint64_t t0 = a->state_q[a->state_q_head].at_sample;
    const uint64_t t1 = a->state_q[(a->state_q_head + 1) % AUDIO_STATE_QUEUE_CAP].at_sample;
    TEST_ASSERT_EQUAL_UINT64((uint64_t)AHEAD, t0);
    TEST_ASSERT_TRUE(t1 > t0);

    /* Render only up to tick 1: tick 0's brush onset must remain active and build envelope. */
    const size_t first_span = (size_t)(t1 - t0);
    audio_render(a, buf, first_span);
    TEST_ASSERT_TRUE(a->brush_active);
    TEST_ASSERT_TRUE(a->brush_env > 0.05f);

    audio_render(a, buf, TAIL);
    TEST_ASSERT_FALSE(a->brush_active);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    /* Recompression after a partial drain must never postpone an already scheduled cue. */
    audio_init(a, UINT64_C(12));
    audio_set_realtime_mode(a, true);
    audio_render(a, buf, AHEAD);
    for (int t = 0; t < 15; ++t) {
        g->player.painting = false;
        g->event_count = 0;
        if (t == 14) {
            one_event(g, EV_GALE);
        }
        audio_consume_events(a, g);
    }
    TEST_ASSERT_EQUAL_INT32(1, a->pending_count);
    const uint64_t gale_before = a->pending[a->pending_head].start_sample;
    TEST_ASSERT_EQUAL_UINT64((uint64_t)AHEAD + 2u * (uint64_t)AUDIO_SAMPLES_PER_TICK, gale_before);

    audio_render(a, buf, 512u);
    g->event_count = 0;
    audio_consume_events(a, g);
    TEST_ASSERT_EQUAL_INT32(1, a->pending_count);
    TEST_ASSERT_TRUE(a->pending[a->pending_head].start_sample <= gale_before);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    free(buf);
    free(a);
    game_destroy(g);
}

static void test_audio_realtime_stale_brush_releases_when_producer_stalls(void)
{
    enum {
        WARMUP = AUDIO_SAMPLES_PER_TICK * 3,
        STALL = AUDIO_SAMPLE_RATE / 2,
        TAIL_WIN = AUDIO_SAMPLE_RATE / 20
    };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *buf = calloc(STALL, sizeof *buf);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(buf);

    for (int realtime = 0; realtime < 2; ++realtime) {
        audio_init(a, UINT64_C(10));
        audio_set_volumes(a, 100, 0, 100);
        audio_set_external_bgm(a, true);
        audio_set_realtime_mode(a, realtime != 0);
        g->phase = RUN_PHASE_PLAYING;
        g->player.painting = true;
        g->player.stroke_speed = 700.0f;
        g->event_count = 0;
        audio_consume_events(a, g);

        audio_render(a, buf, WARMUP);
        TEST_ASSERT_TRUE(a->brush_active);
        TEST_ASSERT_TRUE(rms_of(buf, WARMUP) > 100.0);

        audio_render(a, buf, STALL);
        const double tail_rms = rms_of(buf + (STALL - TAIL_WIN), TAIL_WIN);
        if (realtime) {
            TEST_ASSERT_FALSE(a->brush_active);
            TEST_ASSERT_EQUAL_FLOAT(0.0f, a->brush_target);
            TEST_ASSERT_TRUE(tail_rms < 25.0);
        } else {
            TEST_ASSERT_TRUE(a->brush_active);
            TEST_ASSERT_TRUE(tail_rms > 100.0);
        }
        TEST_ASSERT_TRUE(audio_validate_finite(a));
    }

    free(buf);
    free(a);
    game_destroy(g);
}

static void test_audio_external_bgm_mask_suppresses_lobby_fallback(void)
{
    AudioState *a = calloc(1, sizeof *a);
    AudioState *ref = calloc(1, sizeof *ref);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(ref);

    /* Per-track mask suppresses procedural lobby BGM even when external_bgm starts false. */
    audio_init(a, UINT64_C(11));
    audio_set_realtime_mode(a, true);
    audio_set_external_bgm(a, false);
    audio_set_external_bgm_mask(a, UINT32_C(1) << (unsigned)BGM_LOBBY);
    audio_set_lobby_mode(a, true);

    audio_init(ref, UINT64_C(11));
    audio_set_realtime_mode(ref, true);
    audio_set_external_bgm(ref, true);
    audio_set_lobby_mode(ref, true);

    int16_t lobby_masked[512];
    int16_t lobby_ext[512];
    audio_render(a, lobby_masked, 512u);
    audio_render(ref, lobby_ext, 512u);
    TEST_ASSERT_EQUAL_MEMORY(lobby_ext, lobby_masked, sizeof lobby_ext);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    free(ref);
    free(a);
}

static void fill_square_pcm(int16_t *pcm, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        pcm[i] = (i / 2u) % 2u == 0u ? INT16_MIN : INT16_MAX;
    }
}

static void test_audio_pcm_read_stays_between_its_central_samples(void)
{
    static const int16_t k_edge[4] = {INT16_MIN, INT16_MAX, INT16_MAX, INT16_MIN};
    TEST_ASSERT_TRUE(fabsf(audio_pcm_read(k_edge, 4u, 1.5f, 0.0f)) <= 1.0f);

    enum { N = 4096 };
    int16_t *pcm = calloc(N, sizeof *pcm);
    TEST_ASSERT_NOT_NULL(pcm);
    fill_test_loop(pcm, N, UINT64_C(0x71));
    for (int i = 1; i < N - 3; ++i) {
        pcm[i] = (int16_t)(i % 7 == 0 ? INT16_MAX : (i % 11 == 0 ? INT16_MIN : pcm[i]));
    }
    for (int k = 0; k < 4 * (N - 4); ++k) {
        const float pos = 1.0f + (float)k * 0.25f + 0.125f;
        const int32_t i = (int32_t)floorf(pos);
        const float lo = fminf((float)pcm[i], (float)pcm[i + 1]) / 32768.0f;
        const float hi = fmaxf((float)pcm[i], (float)pcm[i + 1]) / 32768.0f;
        const float v = audio_pcm_read(pcm, N, pos, 0.0f);
        TEST_ASSERT_TRUE(v >= lo - 1e-6f && v <= hi + 1e-6f);
    }
    free(pcm);
}

static void test_audio_grain_setup_bounds_huge_and_invalid_windows(void)
{
    AudioGrainLoop g;
    audio_grain_setup(&g, (size_t)UINT32_MAX, 0.0f, 1.0f, 1024.0f);
    TEST_ASSERT_EQUAL_UINT32(0u, g.start);
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, g.span);
    TEST_ASSERT_EQUAL_FLOAT(1024.0f, g.grain_len);

    audio_grain_setup(&g, 4096u, 0.25f, 0.75f, 512.0f);
    TEST_ASSERT_EQUAL_UINT32(1024u, g.start);
    TEST_ASSERT_EQUAL_UINT32(2048u, g.span);

    static const float k_bad[] = {NAN, INFINITY, -INFINITY};
    for (size_t b = 0; b < sizeof k_bad / sizeof k_bad[0]; ++b) {
        audio_grain_setup(&g, 4096u, k_bad[b], 0.9f, 512.0f);
        TEST_ASSERT_EQUAL_UINT32(0u, g.span);
        audio_grain_setup(&g, 4096u, 0.1f, k_bad[b], 512.0f);
        TEST_ASSERT_EQUAL_UINT32(0u, g.span);
        audio_grain_setup(&g, 4096u, 0.1f, 0.9f, k_bad[b]);
        TEST_ASSERT_EQUAL_UINT32(0u, g.span);
    }
    audio_grain_setup(&g, 4096u, 0.1f, 0.9f, 4.0f);
    TEST_ASSERT_EQUAL_UINT32(0u, g.span);
}

static void test_audio_grain_step_survives_non_finite_and_out_of_range_state(void)
{
    enum { N = 8192, STEPS = 6000 };
    int16_t *pcm = calloc(N, sizeof *pcm);
    TEST_ASSERT_NOT_NULL(pcm);
    fill_square_pcm(pcm, N);

    typedef struct {
        float rate;
        float ph;
        float base;
        float grain_len;
    } GrainCase;
    static const GrainCase k_cases[] = {
        {NAN, 0.0f, 0.0f, 0.0f}, {INFINITY, 0.0f, 0.0f, 0.0f}, {-3.0f, 0.0f, 0.0f, 0.0f},
        {1.0f, NAN, 0.0f, 0.0f}, {1.0f, -0.4f, 0.0f, 0.0f},    {1.0f, 1e30f, 0.0f, 0.0f},
        {1.0f, 0.0f, NAN, 0.0f}, {1.0f, 0.0f, -500.0f, 0.0f},  {1.0f, 0.0f, 1e30f, 0.0f},
        {1.0f, 0.0f, 0.0f, NAN}, {1.0f, 0.0f, 0.0f, 1e30f},
    };
    for (size_t c = 0; c < sizeof k_cases / sizeof k_cases[0]; ++c) {
        const GrainCase gc = k_cases[c];
        AudioGrainLoop g;
        audio_grain_setup(&g, N, 0.1f, 0.9f, 1024.0f);
        g.ph[0] = gc.ph;
        g.base[1] = gc.base;
        if (gc.grain_len != 0.0f) {
            g.grain_len = gc.grain_len;
        }
        uint64_t rng = UINT64_C(9);
        for (int i = 0; i < STEPS; ++i) {
            const float v = audio_grain_step(&g, pcm, N, gc.rate, &rng);
            /* The two half-offset Hann windows sum to 1 only up to float rounding. */
            TEST_ASSERT_TRUE(isfinite(v) && fabsf(v) <= 1.001f);
        }
        if (gc.grain_len == 0.0f) {
            TEST_ASSERT_TRUE(audio_grain_finite(&g));
            TEST_ASSERT_TRUE(g.ph[0] >= 0.0f && g.ph[0] < 1.0f);
            TEST_ASSERT_TRUE(g.base[1] >= 0.0f && g.base[1] <= (float)g.span);
        }
    }

    AudioGrainLoop past_end;
    audio_grain_setup(&past_end, N, 0.1f, 0.9f, 1024.0f);
    uint64_t rng = UINT64_C(9);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, audio_grain_step(&past_end, pcm, N / 2u, 1.0f, &rng));
    past_end.start = UINT32_MAX - 32u;
    TEST_ASSERT_EQUAL_FLOAT(0.0f, audio_grain_step(&past_end, pcm, N, 1.0f, &rng));
    free(pcm);
}

static void queue_one_stroke_and_one_voice(AudioState *a, GameState *g)
{
    audio_init(a, UINT64_C(5));
    g->phase = RUN_PHASE_PLAYING;
    g->player.painting = true;
    g->player.stroke_speed = 600.0f;
    g->event_count = 0;
    audio_consume_events(a, g);
    one_event(g, EV_CYCLONE);
    audio_consume_events(a, g);
    TEST_ASSERT_TRUE(a->state_q_count > 0);
    TEST_ASSERT_TRUE(a->pending_count > 0);
    TEST_ASSERT_TRUE(audio_validate_finite(a));
}

static void test_audio_validator_rejects_non_finite_queued_ticks_and_voices(void)
{
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    for (int field = 0; field < 5; ++field) {
        queue_one_stroke_and_one_voice(a, g);
        AudioTickState *tick = &a->state_q[a->state_q_head];
        AudioPendingVoice *voice = &a->pending[a->pending_head];
        float *const fields[5] = {&tick->brush_target, &tick->brush_speed, &tick->wind_target,
                                  &voice->freq, &voice->param};
        *fields[field] = NAN;
        TEST_ASSERT_FALSE(audio_validate_finite(a));
    }

    queue_one_stroke_and_one_voice(a, g);
    const int32_t free_tick = (a->state_q_head + a->state_q_count) % AUDIO_STATE_QUEUE_CAP;
    const int32_t free_voice = (a->pending_head + a->pending_count) % AUDIO_PENDING_VOICE_CAP;
    a->state_q[free_tick].brush_speed = NAN;
    a->pending[free_voice].freq = NAN;
    TEST_ASSERT_TRUE(audio_validate_finite(a));
    free(a);
    game_destroy(g);
}

static void render_after_quick_pause(AudioState *a, GameState *g, bool painted, bool pause,
                                     int16_t *buf, size_t n)
{
    enum { QUEUED_TICKS = 4 };
    audio_init(a, UINT64_C(31));
    audio_set_volumes(a, 100, 0, 100);
    audio_set_lobby_mode(a, true);
    g->config.brush_style = BRUSH_STYLE_HEAVY;
    g->event_count = 0;
    g->player.painting = painted;
    g->player.stroke_speed = painted ? 600.0f : 0.0f;
    for (int t = 0; t < QUEUED_TICKS; ++t) {
        audio_consume_lobby_events(a, g);
    }
    if (pause) {
        audio_set_paused(a, true);
        audio_set_paused(a, false);
    }
    g->player.painting = false;
    g->player.stroke_speed = 0.0f;
    audio_consume_lobby_events(a, g);
    audio_render(a, buf, n);
}

static void test_audio_quick_pause_and_resume_never_replays_a_queued_stroke(void)
{
    enum { N = AUDIO_SAMPLES_PER_TICK * 12 };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *buf = calloc(N, sizeof *buf);
    int16_t *idle = calloc(N, sizeof *idle);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(buf);
    TEST_ASSERT_NOT_NULL(idle);

    render_after_quick_pause(a, g, true, false, buf, N);
    TEST_ASSERT_TRUE(peak_abs(buf, N) > 200);

    render_after_quick_pause(a, g, false, true, idle, N);
    render_after_quick_pause(a, g, true, true, buf, N);
    TEST_ASSERT_FALSE(a->brush_active);
    TEST_ASSERT_EQUAL_MEMORY(idle, buf, N * sizeof *buf);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    free(idle);
    free(buf);
    free(a);
    game_destroy(g);
}

static void test_audio_procedural_bgm_crossfade_preserves_outgoing_melody(void)
{
    enum { WARMUP = AUDIO_SAMPLE_RATE * 2 + 256, WIN = 256, FADE_TAIL = AUDIO_SAMPLE_RATE * 3 / 5 };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    AudioState *ref = calloc(1, sizeof *ref);
    int16_t *warm = calloc(WARMUP, sizeof *warm);
    int16_t *xfade = calloc(WIN, sizeof *xfade);
    int16_t *cont = calloc(WIN, sizeof *cont);
    int16_t *tail = calloc(FADE_TAIL, sizeof *tail);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(ref);
    TEST_ASSERT_NOT_NULL(warm);
    TEST_ASSERT_NOT_NULL(xfade);
    TEST_ASSERT_NOT_NULL(cont);
    TEST_ASSERT_NOT_NULL(tail);

    audio_init(a, UINT64_C(41));
    audio_set_volumes(a, 100, 100, 0);
    audio_set_lobby_mode(a, true);
    audio_render(a, warm, WARMUP);
    TEST_ASSERT_TRUE(a->bgm_cur.koto_env > 0.10f);

    /* Clone right before starting a run so `ref` continues the lobby melody uninterrupted. */
    *ref = *a;

    game_debug_start_wave(g, 0);
    g->event_count = 0;
    audio_consume_events(a, g);
    audio_render(a, xfade, WIN);
    audio_render(ref, cont, WIN);

    /* Sample 0 of the crossfade (xfade_t == 0) must match the uninterrupted lobby melody. */
    TEST_ASSERT_INT32_WITHIN(2, (int32_t)cont[0], (int32_t)xfade[0]);
    TEST_ASSERT_TRUE(rms_of(cont, WIN) > 400.0);
    TEST_ASSERT_TRUE(rms_of(xfade, WIN) > rms_of(cont, WIN) * 0.85);

    audio_render(a, tail, FADE_TAIL);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, a->xfade_t);
    TEST_ASSERT_EQUAL_INT(BGM_BATTLE, a->active_bgm);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    free(tail);
    free(cont);
    free(xfade);
    free(warm);
    free(ref);
    free(a);
    game_destroy(g);
}

static void test_audio_external_bgm_headroom_prevents_live_clipping(void)
{
    enum { N = AUDIO_SAMPLE_RATE / 4 };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *buf = calloc(N, sizeof *buf);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(buf);

    audio_init(a, UINT64_C(42));
    audio_set_volumes(a, 100, 100, 100);
    audio_set_external_bgm(a, true);

    game_debug_start_wave(g, 0);
    g->run.chain = 5;
    g->event_count = 0;
    for (int k = 0; k < 4; ++k) {
        game_push_event(g, (GameEvent){.type = EV_KILL});
    }
    game_push_event(g, (GameEvent){.type = EV_SLAM});
    audio_consume_events(a, g);
    audio_render(a, buf, N);

    const float se_peak_norm = (float)peak_abs(buf, N) / 32767.0f;
    TEST_ASSERT_TRUE(se_peak_norm > 0.20f);
    TEST_ASSERT_TRUE(se_peak_norm <= AUDIO_EXTERNAL_SE_CEILING + 1e-4f);
    TEST_ASSERT_TRUE(se_peak_norm + AUDIO_EXTERNAL_BGM_GAIN <= 0.98f);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    free(buf);
    free(a);
    game_destroy(g);
}

static void test_audio_mixed_procedural_to_external_crossfade_fades_out_smoothly(void)
{
    enum {
        WARMUP = AUDIO_SAMPLE_RATE * 2 + 256,
        WIN = 256,
        MID_SKIP = AUDIO_SAMPLE_RATE / 4 - WIN,
        FADE_TAIL = AUDIO_SAMPLE_RATE * 3 / 5
    };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    AudioState *ref = calloc(1, sizeof *ref);
    int16_t *warm = calloc(WARMUP, sizeof *warm);
    int16_t *xfade = calloc(WIN, sizeof *xfade);
    int16_t *cont = calloc(WIN, sizeof *cont);
    int16_t *mid_skip = calloc(MID_SKIP, sizeof *mid_skip);
    int16_t *mid = calloc(WIN, sizeof *mid);
    int16_t *tail = calloc(FADE_TAIL, sizeof *tail);
    int16_t *after = calloc(WIN, sizeof *after);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(ref);
    TEST_ASSERT_NOT_NULL(warm);
    TEST_ASSERT_NOT_NULL(xfade);
    TEST_ASSERT_NOT_NULL(cont);
    TEST_ASSERT_NOT_NULL(mid_skip);
    TEST_ASSERT_NOT_NULL(mid);
    TEST_ASSERT_NOT_NULL(tail);
    TEST_ASSERT_NOT_NULL(after);

    /* Battle OGG is loaded externally, while Lobby OGG is missing (procedural fallback). */
    const uint32_t mask = UINT32_C(1) << (unsigned)BGM_BATTLE;
    audio_init(a, UINT64_C(43));
    audio_set_volumes(a, 100, 100, 0);
    audio_set_external_bgm_mask(a, mask);
    audio_set_lobby_mode(a, true);
    a->wind_target = 0.0f;
    audio_render(a, warm, WARMUP);
    TEST_ASSERT_TRUE(a->bgm_cur.koto_env > 0.10f);

    /* Clone right before transition with matching external-headroom ceiling for sample-0 check. */
    *ref = *a;
    audio_set_external_bgm(ref, true);

    game_debug_start_wave(g, 0);
    g->event_count = 0;
    audio_consume_events(a, g);
    a->state_q[a->state_q_head].wind_target = 0.0f;
    audio_set_external_bgm(a, true);

    audio_render(a, xfade, WIN);
    audio_render(ref, cont, WIN);

    /* Outgoing procedural lobby melody must stay continuous on sample 0 instead of dropping to 0.
     */
    TEST_ASSERT_INT32_WITHIN(2, (int32_t)cont[0], (int32_t)xfade[0]);
    TEST_ASSERT_TRUE(peak_abs(xfade, 64u) > 200);
    const double start_rms = rms_of(xfade, WIN);
    TEST_ASSERT_TRUE(start_rms > rms_of(cont, WIN) * 0.85);

    /* Mid-crossfade (~0.25s) must fade smoothly downward while still audible. */
    audio_render(a, mid_skip, MID_SKIP);
    audio_render(a, mid, WIN);
    const double mid_rms = rms_of(mid, WIN);
    TEST_ASSERT_TRUE(mid_rms > 100.0);
    TEST_ASSERT_TRUE(mid_rms < start_rms * 0.75);

    /* Once faded in, external Battle track remains silenced in procedural synth (sample == 0). */
    audio_render(a, tail, FADE_TAIL);
    audio_render(a, after, WIN);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, a->xfade_t);
    TEST_ASSERT_EQUAL_INT(BGM_BATTLE, a->active_bgm);
    TEST_ASSERT_EQUAL_UINT64(0u, a->bgm_cur.sample);
    TEST_ASSERT_EQUAL_INT32(0, peak_abs(after, WIN));

    /* Reverse transition: returning to procedural Lobby while external Battle still fades out
     * (external_bgm == true) still synthesizes and fades in the incoming procedural Lobby. */
    audio_set_lobby_mode(a, true);
    a->wind_target = 0.0f;
    audio_render(a, tail, AUDIO_SAMPLE_RATE / 2);
    TEST_ASSERT_TRUE(a->bgm_cur.sample > 0u);
    TEST_ASSERT_TRUE(peak_abs(tail, AUDIO_SAMPLE_RATE / 2) > 200);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    free(after);
    free(tail);
    free(mid);
    free(mid_skip);
    free(cont);
    free(xfade);
    free(warm);
    free(ref);
    free(a);
    game_destroy(g);
}

static void test_audio_procedural_bgm_rapid_mid_fade_switch_preserves_outgoing_gain(void)
{
    enum {
        WARMUP = AUDIO_SAMPLE_RATE * 2 + 256,
        EARLY_STEP = AUDIO_SAMPLE_RATE / 10,
        LATE_STEP = AUDIO_SAMPLE_RATE / 3 + 256,
        WIN = 256,
        FADE_TAIL = AUDIO_SAMPLE_RATE * 3 / 5
    };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    AudioState *ref = calloc(1, sizeof *ref);
    AudioState *ref_full = calloc(1, sizeof *ref_full);
    int16_t *warm = calloc(WARMUP, sizeof *warm);
    int16_t *step_buf = calloc(LATE_STEP, sizeof *step_buf);
    int16_t *xfade = calloc(WIN, sizeof *xfade);
    int16_t *cont = calloc(WIN, sizeof *cont);
    int16_t *full_b = calloc(WIN, sizeof *full_b);
    int16_t *tail = calloc(FADE_TAIL, sizeof *tail);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(ref);
    TEST_ASSERT_NOT_NULL(ref_full);
    TEST_ASSERT_NOT_NULL(warm);
    TEST_ASSERT_NOT_NULL(step_buf);
    TEST_ASSERT_NOT_NULL(xfade);
    TEST_ASSERT_NOT_NULL(cont);
    TEST_ASSERT_NOT_NULL(full_b);
    TEST_ASSERT_NOT_NULL(tail);

    /* Case 1: Early mid-fade A (Lobby) -> B (Battle) -> C (Boss) while A (~0.8) is still louder
     * than B (~0.2). A must keep fading monotonically from ~0.8 instead of cutting off or jumping
     * B to 1.0. */
    audio_init(a, UINT64_C(44));
    audio_set_volumes(a, 100, 100, 0);
    audio_set_lobby_mode(a, true);
    a->wind_target = 0.0f;
    audio_render(a, warm, WARMUP);
    TEST_ASSERT_TRUE(a->bgm_cur.koto_env > 0.10f);

    game_debug_start_wave(g, 0);
    g->event_count = 0;
    audio_consume_events(a, g);
    a->state_q[a->state_q_head].wind_target = 0.0f;
    audio_render(a, step_buf, EARLY_STEP);

    const float prev_gain_early = a->bgm_prev_start_gain * (1.0f - a->xfade_t);
    const uint64_t lobby_sample_before = a->bgm_prev.sample;
    TEST_ASSERT_TRUE(prev_gain_early > 0.70f && prev_gain_early < 0.85f);

    /* Reference renders outgoing Lobby deck A alone at prev_gain_early. */
    *ref = *a;
    ref->active_bgm = BGM_NONE;
    ref->xfade_t = 0.0f;
    ref->bgm_prev_start_gain = prev_gain_early;

    g->run.wave_index = GAME_BOSS_WAVE_INDEX;
    audio_consume_events(a, g);
    a->state_q[a->state_q_head].wind_target = 0.0f;
    a->state_q[a->state_q_head].at_sample = a->samples_rendered;
    audio_render(a, xfade, WIN);
    audio_render(ref, cont, WIN);

    TEST_ASSERT_EQUAL_INT(BGM_BOSS, a->active_bgm);
    TEST_ASSERT_EQUAL_INT(BGM_LOBBY, a->prev_bgm);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, prev_gain_early, a->bgm_prev_start_gain);
    TEST_ASSERT_EQUAL_UINT64(lobby_sample_before + WIN, a->bgm_prev.sample);
    TEST_ASSERT_INT32_WITHIN(2, (int32_t)cont[0], (int32_t)xfade[0]);
    TEST_ASSERT_TRUE(rms_of(cont, WIN) > 300.0);
    TEST_ASSERT_TRUE(rms_of(xfade, WIN) > rms_of(cont, WIN) * 0.85);

    /* Outgoing gain decreases monotonically across the remainder of the fade. */
    float last_out_gain = a->bgm_prev_start_gain * (1.0f - a->xfade_t);
    for (int step = 0; step < 12; ++step) {
        audio_render(a, tail, AUDIO_SAMPLES_PER_TICK);
        const float out_gain = a->bgm_prev_start_gain * (1.0f - a->xfade_t);
        TEST_ASSERT_TRUE(out_gain <= last_out_gain + 1e-6f);
        last_out_gain = out_gain;
    }

    /* Mid-fade return C -> A preserves both decks' instantaneous gains cleanly. */
    const float cur_before_ret = a->xfade_t;
    const float prev_before_ret = a->bgm_prev_start_gain * (1.0f - a->xfade_t);
    TEST_ASSERT_TRUE(cur_before_ret > 0.10f && cur_before_ret < 0.90f);
    TEST_ASSERT_TRUE(prev_before_ret > 0.05f && prev_before_ret < 0.80f);
    audio_set_lobby_mode(a, true);
    TEST_ASSERT_EQUAL_INT(BGM_LOBBY, a->active_bgm);
    TEST_ASSERT_EQUAL_INT(BGM_BOSS, a->prev_bgm);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, prev_before_ret, a->xfade_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, cur_before_ret, a->bgm_prev_start_gain * (1.0f - a->xfade_t));
    audio_render(a, tail, FADE_TAIL);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, a->xfade_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, a->bgm_prev_start_gain);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    /* Case 2: Late mid-fade A (Lobby) -> B (Boss) -> C (Battle) when B (~0.68) is louder than A
     * (~0.32). B is promoted to outgoing at ~0.68 rather than jumping to 1.0. */
    audio_init(a, UINT64_C(45));
    audio_set_volumes(a, 100, 100, 0);
    audio_set_lobby_mode(a, true);
    a->wind_target = 0.0f;
    audio_render(a, warm, WARMUP);

    g->run.wave_index = GAME_BOSS_WAVE_INDEX;
    g->event_count = 0;
    audio_consume_events(a, g);
    a->state_q[a->state_q_head].wind_target = 0.0f;
    audio_render(a, step_buf, LATE_STEP);

    const float cur_gain_late = a->xfade_t;
    TEST_ASSERT_TRUE(cur_gain_late > 0.62f && cur_gain_late < 0.74f);

    *ref = *a;
    ref->prev_bgm = BGM_BOSS;
    ref->bgm_prev = ref->bgm_cur;
    ref->active_bgm = BGM_NONE;
    ref->xfade_t = 0.0f;
    ref->bgm_prev_start_gain = cur_gain_late;

    *ref_full = *ref;
    ref_full->bgm_prev_start_gain = 1.0f;

    g->run.wave_index = 0;
    audio_consume_events(a, g);
    a->state_q[a->state_q_head].wind_target = 0.0f;
    a->state_q[a->state_q_head].at_sample = a->samples_rendered;
    audio_render(a, xfade, WIN);
    audio_render(ref, cont, WIN);
    audio_render(ref_full, full_b, WIN);

    TEST_ASSERT_EQUAL_INT(BGM_BATTLE, a->active_bgm);
    TEST_ASSERT_EQUAL_INT(BGM_BOSS, a->prev_bgm);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, cur_gain_late, a->bgm_prev_start_gain);
    TEST_ASSERT_INT32_WITHIN(2, (int32_t)cont[0], (int32_t)xfade[0]);
    const double full_rms = rms_of(full_b, WIN);
    TEST_ASSERT_TRUE(full_rms > 1000.0);
    TEST_ASSERT_TRUE(rms_of(xfade, WIN) < full_rms * 0.80);

    audio_render(a, tail, FADE_TAIL);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, a->xfade_t);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, a->bgm_prev_start_gain);
    TEST_ASSERT_EQUAL_INT(BGM_BATTLE, a->active_bgm);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    free(tail);
    free(full_b);
    free(cont);
    free(xfade);
    free(step_buf);
    free(warm);
    free(ref_full);
    free(ref);
    free(a);
    game_destroy(g);
}

static void test_audio_precomputed_brush_hp_coeffs_match_direct_svf(void)
{
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(a);
    audio_init(a, UINT64_C(77));

    static const float k_cutoffs[4] = {220.0f, 290.0f, 340.0f, 460.0f};
    uint64_t rng = UINT64_C(77);
    for (int idx = 0; idx < 4; ++idx) {
        AudioSvf svf_direct = {0};
        AudioSvf svf_cached = {0};
        for (int n = 0; n < 256; ++n) {
            const float x = ink_rng_f01(&rng) * 2.0f - 1.0f;
            const AudioSvfOut ref =
                audio_svf_step_coeffs(&svf_direct, x, audio_svf_make_coeffs(k_cutoffs[idx], 0.71f));
            const AudioSvfOut got = audio_svf_step_coeffs(&svf_cached, x, a->brush_hp_coeffs[idx]);
            TEST_ASSERT_EQUAL_FLOAT(ref.hp, got.hp);
            TEST_ASSERT_EQUAL_FLOAT(ref.bp, got.bp);
            TEST_ASSERT_EQUAL_FLOAT(ref.lp, got.lp);
        }
    }
    free(a);
}

static void test_audio_voice_high_water_tracks_lifetime(void)
{
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(a);
    audio_init(a, UINT64_C(88));
    TEST_ASSERT_EQUAL_INT32(0, a->voice_high_water);

    audio_voice_spawn(a, AUDIO_VOICE_KILL_TAIKO, 0, 140.0f, 0.0f);
    audio_voice_spawn(a, AUDIO_VOICE_DEFLECT_BAMBOO, 0, 520.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(2, a->voice_high_water);

    /* Render long enough for both short SE voices to finish and shrink high_water back to 0. */
    render_silence(a, AUDIO_SAMPLE_RATE * 2u);
    TEST_ASSERT_EQUAL_INT32(0, a->voice_high_water);

    audio_voice_spawn(a, AUDIO_VOICE_WAVE_CLEAR, 0, 392.0f, 0.0f);
    TEST_ASSERT_TRUE(a->voice_high_water >= 1);
    audio_set_lobby_mode(a, true);
    render_silence(a, AUDIO_SAMPLE_RATE / 4u);
    TEST_ASSERT_EQUAL_INT32(0, a->voice_high_water);
    free(a);
}

static float spectral_centroid_hz(const int16_t *pcm, size_t n)
{
    /* Coarse DFT across 64..8000 Hz in 64 Hz bins to verify acoustic (non-shrill) timbre. */
    double num = 0.0;
    double den = 0.0;
    const double sr = (double)AUDIO_SAMPLE_RATE;
    const double two_pi = 6.283185307179586;
    for (double f = 64.0; f <= 8000.0; f += 64.0) {
        double re = 0.0;
        double im = 0.0;
        const double w = two_pi * f / sr;
        for (size_t i = 0; i < n; ++i) {
            const double s = (double)pcm[i] / 32768.0;
            const double ang = w * (double)i;
            re += s * cos(ang);
            im -= s * sin(ang);
        }
        const double mag = sqrt(re * re + im * im);
        num += f * mag;
        den += mag;
    }
    return den > 1e-9 ? (float)(num / den) : 0.0f;
}

static void test_audio_boss_break_and_ward_voices(void)
{
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);

    /* 1. Boss Break START: finite, audible, peak <= 16384 (-6 dBFS), spectral centroid < 3 kHz. */
    audio_init(a, UINT64_C(451));
    audio_set_volumes(a, 100, 0, 100);
    g->phase = RUN_PHASE_PLAYING;
    g->run.wave_index = GAME_BOSS_WAVE_INDEX;
    g->event_count = 1;
    g->events[0] = (GameEvent){
        .type = EV_BOSS_BREAK,
        .x = 640.0f,
        .y = 200.0f,
        .value = (int32_t)BOSS_BREAK_EV_START,
    };
    audio_consume_events(a, g);

    int16_t pcm[AUDIO_SAMPLES_PER_TICK * 20];
    audio_render(a, pcm, sizeof pcm / sizeof pcm[0]);
    TEST_ASSERT_TRUE(audio_validate_finite(a));
    const int32_t pk = peak_abs(pcm, sizeof pcm / sizeof pcm[0]);
    TEST_ASSERT_GREATER_THAN_INT32(400, pk);
    TEST_ASSERT_LESS_OR_EQUAL_INT32(16384, pk);
    const float centroid = spectral_centroid_hz(pcm, 4096u);
    TEST_ASSERT_TRUE(centroid > 100.0f && centroid < 3000.0f);

    /* 2. Boss Break EXTEND and Ryu Ward Tap: finite, audible, peak <= 16384. */
    audio_init(a, UINT64_C(452));
    audio_set_volumes(a, 100, 0, 100);
    g->event_count = 1;
    g->events[0] = (GameEvent){.type = EV_BOSS_BREAK, .value = (int32_t)BOSS_BREAK_EV_EXTEND};
    audio_consume_events(a, g);
    audio_render(a, pcm, AUDIO_SAMPLES_PER_TICK * 6u);
    TEST_ASSERT_TRUE(audio_validate_finite(a));
    const int32_t ext_pk = peak_abs(pcm, AUDIO_SAMPLES_PER_TICK * 6u);
    TEST_ASSERT_GREATER_THAN_INT32(100, ext_pk);
    TEST_ASSERT_LESS_OR_EQUAL_INT32(16384, ext_pk);

    audio_init(a, UINT64_C(453));
    audio_set_volumes(a, 100, 0, 100);
    g->event_count = 1;
    g->events[0] = (GameEvent){.type = EV_BOSS_WARD, .value = 2};
    audio_consume_events(a, g);
    audio_render(a, pcm, AUDIO_SAMPLES_PER_TICK * 6u);
    TEST_ASSERT_TRUE(audio_validate_finite(a));
    const int32_t ward_pk = peak_abs(pcm, AUDIO_SAMPLES_PER_TICK * 6u);
    TEST_ASSERT_GREATER_THAN_INT32(60, ward_pk);
    TEST_ASSERT_LESS_OR_EQUAL_INT32(16384, ward_pk);

    /* 3. Milestone priority: EV_BOSS_BREAK survives a 128-event combat flood. */
    audio_init(a, UINT64_C(454));
    audio_set_volumes(a, 100, 0, 100);
    g->event_count = GAME_MAX_EVENTS;
    g->events[0] = (GameEvent){.type = EV_BOSS_BREAK, .value = (int32_t)BOSS_BREAK_EV_START};
    for (int i = 1; i < GAME_MAX_EVENTS; ++i) {
        g->events[i] = (GameEvent){
            .type = (i % 3 == 0) ? EV_KILL : ((i % 3 == 1) ? EV_DEFLECT : EV_ORB_PICKUP),
        };
    }
    audio_consume_events(a, g);
    audio_render(a, pcm, AUDIO_SAMPLES_PER_TICK);
    bool break_active = false;
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        if (a->voices[i].active && a->voices[i].kind == AUDIO_VOICE_BOSS_BREAK) {
            break_active = true;
            break;
        }
    }
    TEST_ASSERT_TRUE(break_active);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    free(a);
    game_destroy(g);
}

static void render_cyclone_event(AudioState *a, GameState *g, uint32_t flags, int16_t *buf,
                                 size_t n)
{
    audio_init(a, UINT64_C(333));
    audio_set_volumes(a, 100, 0, 100);
    g->phase = RUN_PHASE_PLAYING;
    g->config.brush_style = BRUSH_STYLE_HEAVY;
    g->player.dry = false;
    g->player.surge_t = 0.0f;
    g->event_count = 1;
    memset(&g->events[0], 0, sizeof g->events[0]);
    g->events[0].type = EV_CYCLONE;
    g->events[0].flags = flags;
    audio_consume_events(a, g);
    audio_render(a, buf, n);
}

static void test_audio_ccw_cyclone_differs_cleanly_while_cw_stays_bit_identical(void)
{
    enum { N = AUDIO_SAMPLES_PER_TICK * 24 };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *cw_ref = calloc(N, sizeof *cw_ref);
    int16_t *cw_chk = calloc(N, sizeof *cw_chk);
    int16_t *ccw_pcm = calloc(N, sizeof *ccw_pcm);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(cw_ref);
    TEST_ASSERT_NOT_NULL(cw_chk);
    TEST_ASSERT_NOT_NULL(ccw_pcm);

    /* CW via EV_CYCLONE(flags=0) is bit-identical to an explicit spawn without bit 16. */
    render_cyclone_event(a, g, 0u, cw_chk, N);
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    audio_init(a, UINT64_C(333));
    audio_set_volumes(a, 100, 0, 100);
    g->phase = RUN_PHASE_PLAYING;
    g->config.brush_style = BRUSH_STYLE_HEAVY;
    g->player.dry = false;
    g->player.surge_t = 0.0f;
    g->event_count = 0;
    audio_consume_events(a, g);
    a->pending[0] = (AudioPendingVoice){
        .kind = AUDIO_VOICE_CYCLONE_SWIRL,
        .start_sample = 0,
        .freq = 145.0f,
        .param = (float)BRUSH_STYLE_HEAVY,
    };
    a->pending_head = 0;
    a->pending_count = 1;
    audio_render(a, cw_ref, N);
    TEST_ASSERT_EQUAL_MEMORY(cw_ref, cw_chk, N * sizeof *cw_ref);

    /* CCW via EVF_CYCLONE_CCW differs in waveform, keeps similar RMS (+/-15%), and never clips. */
    render_cyclone_event(a, g, EVF_CYCLONE_CCW, ccw_pcm, N);
    TEST_ASSERT_TRUE(audio_validate_finite(a));
    TEST_ASSERT_TRUE(peak_abs(ccw_pcm, N) > 500);
    TEST_ASSERT_TRUE(peak_abs(ccw_pcm, N) < 32767);

    double diff_sq = 0.0;
    for (size_t i = 0; i < N; ++i) {
        const double d = (double)cw_chk[i] - (double)ccw_pcm[i];
        diff_sq += d * d;
    }
    const double l2_rms = sqrt(diff_sq / (double)N);
    const double cw_rms = rms_of(cw_chk, N);
    const double ccw_rms = rms_of(ccw_pcm, N);
    TEST_ASSERT_TRUE(cw_rms > 100.0);
    TEST_ASSERT_TRUE(l2_rms > 50.0);
    TEST_ASSERT_TRUE(ccw_rms >= cw_rms * 0.85 && ccw_rms <= cw_rms * 1.15);

    free(ccw_pcm);
    free(cw_chk);
    free(cw_ref);
    free(a);
    game_destroy(g);
}

static bool voice_kind_active(const AudioState *a, AudioVoiceKind kind)
{
    return count_active_kind(a, kind) > 0;
}

static void isolate_voice_kind(AudioState *a, AudioVoiceKind expected_kind)
{
    int32_t last_active = -1;
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        if (!a->voices[i].active) {
            continue;
        }
        if (a->voices[i].kind != expected_kind) {
            memset(&a->voices[i], 0, sizeof a->voices[i]);
        } else {
            last_active = i;
        }
    }
    a->voice_high_water = last_active + 1;

    int32_t kept = 0;
    for (int32_t i = 0; i < a->pending_count; ++i) {
        const AudioPendingVoice p = a->pending[(a->pending_head + i) % AUDIO_PENDING_VOICE_CAP];
        if (p.kind == expected_kind) {
            a->pending[(a->pending_head + kept) % AUDIO_PENDING_VOICE_CAP] = p;
            kept++;
        }
    }
    a->pending_count = kept;
    if (kept == 0) {
        a->pending_head = 0;
    }
}

static void assert_render_active_and_silent_after_3010ms(AudioState *a, int16_t *buf,
                                                         size_t onset_samples, int32_t min_peak,
                                                         int16_t *capture, size_t capture_len)
{
    const size_t samples_3010ms = (size_t)((301 * AUDIO_SAMPLE_RATE) / 100);
    int32_t peak = 0;
    int32_t onset_peak = 0;
    size_t rendered = 0;
    while (rendered < samples_3010ms) {
        const size_t remain = samples_3010ms - rendered;
        const size_t chunk =
            remain < (size_t)AUDIO_SAMPLES_PER_TICK ? remain : (size_t)AUDIO_SAMPLES_PER_TICK;
        audio_render(a, buf, chunk);
        TEST_ASSERT_TRUE(audio_validate_finite(a));
        for (size_t i = 0; i < chunk; ++i) {
            const size_t idx = rendered + i;
            if (capture != NULL && idx < capture_len) {
                capture[idx] = buf[i];
            }
            const int32_t v = buf[i] < 0 ? -(int32_t)buf[i] : (int32_t)buf[i];
            if (v > peak) {
                peak = v;
            }
            if (idx < onset_samples && v > onset_peak) {
                onset_peak = v;
            }
        }
        rendered += chunk;
    }
    TEST_ASSERT_EQUAL_UINT64((uint64_t)samples_3010ms, a->samples_rendered);
    TEST_ASSERT_EQUAL_INT32(0, a->voice_high_water);
    TEST_ASSERT_EQUAL_INT32(0, a->pending_count);
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        TEST_ASSERT_FALSE(a->voices[i].active);
    }
    TEST_ASSERT_GREATER_THAN_INT32(32, onset_peak);
    TEST_ASSERT_TRUE(peak >= min_peak && peak <= 32767);

    audio_render(a, buf, AUDIO_SAMPLES_PER_TICK);
    TEST_ASSERT_EQUAL_INT32(0, peak_abs(buf, AUDIO_SAMPLES_PER_TICK));
    TEST_ASSERT_EQUAL_INT32(0, a->voice_high_water);
    TEST_ASSERT_TRUE(audio_validate_finite(a));
}

static void assert_event_prompt_and_finite_tail(GameState *g, AudioState *a, int16_t *buf,
                                                GameEvent ev, int32_t chain,
                                                AudioVoiceKind expected_kind, size_t onset_samples,
                                                int32_t min_peak)
{
    audio_init(a, UINT64_C(42));
    audio_set_volumes(a, 80, 0, 85);
    g->phase = RUN_PHASE_PLAYING;
    g->run.wave_index = 0;
    g->run.chain = chain;
    g->player.painting = false;
    g->player.stroke_speed = 0.0f;
    g->event_count = 1;
    g->events[0] = ev;

    audio_consume_events(a, g);
    TEST_ASSERT_TRUE(voice_kind_active(a, expected_kind));
    isolate_voice_kind(a, expected_kind);
    TEST_ASSERT_TRUE(voice_kind_active(a, expected_kind));

    assert_render_active_and_silent_after_3010ms(a, buf, onset_samples, min_peak, NULL, 0u);
}

static void test_audio_acoustic_events_and_ui_variants_have_prompt_finite_tails(void)
{
    enum {
        ONSET_20MS = AUDIO_SAMPLE_RATE * 20 / 1000,
        ONSET_46MS = AUDIO_SAMPLE_RATE * 46 / 1000,
    };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *blk = calloc(AUDIO_SAMPLES_PER_TICK, sizeof *blk);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(blk);

    typedef struct {
        GameEvent ev;
        int32_t chain;
        AudioVoiceKind kind;
        size_t onset;
        int32_t min_peak;
    } EventCase;
    static const EventCase k_cases[] = {
        {{.type = EV_KILL}, 1, AUDIO_VOICE_KILL_TAIKO, ONSET_20MS, 1000},
        {{.type = EV_KILL}, 3, AUDIO_VOICE_CHAIN_KOTO, ONSET_20MS, 1000},
        {{.type = EV_DEFLECT}, 1, AUDIO_VOICE_DEFLECT_BAMBOO, ONSET_20MS, 1000},
        {{.type = EV_SLAM}, 1, AUDIO_VOICE_SLAM_TAIKO, ONSET_20MS, 1000},
        {{.type = EV_IGNITE}, 1, AUDIO_VOICE_IGNITE_FLAME, ONSET_20MS, 1000},
        {{.type = EV_STORM_ZAP}, 1, AUDIO_VOICE_STORM_ZAP, ONSET_20MS, 1000},
        {{.type = EV_THUNDERBURST}, 1, AUDIO_VOICE_THUNDERBURST, ONSET_20MS, 1000},
        {{.type = EV_CATACLYSM}, 1, AUDIO_VOICE_CATACLYSM, ONSET_20MS, 1000},
        {{.type = EV_WIND_TELEGRAPH}, 1, AUDIO_VOICE_WIND_HOWL, ONSET_20MS, 1000},
        {{.type = EV_CYCLONE}, 1, AUDIO_VOICE_CYCLONE_SWIRL, ONSET_20MS, 1000},
        {{.type = EV_GALE}, 1, AUDIO_VOICE_GALE_SLASH, ONSET_20MS, 1000},
        {{.type = EV_ORB_PICKUP}, 1, AUDIO_VOICE_ORB_DROP, ONSET_20MS, 1000},
        {{.type = EV_SHRINE_HIT}, 1, AUDIO_VOICE_SHRINE_GONG, ONSET_20MS, 1000},
        {{.type = EV_SHRINE_HIT, .flags = EVF_SHRINE_BLOCKED},
         1,
         AUDIO_VOICE_WARD_BELL,
         ONSET_20MS,
         1000},
        {{.type = EV_SURGE_START}, 1, AUDIO_VOICE_SURGE_KOTO, ONSET_20MS, 1000},
        {{.type = EV_BOSS_ENTER}, 1, AUDIO_VOICE_BOSS_TAIKO, ONSET_20MS, 1000},
        {{.type = EV_BOSS_PHASE}, 1, AUDIO_VOICE_SHRINE_GONG, ONSET_20MS, 1000},
        {{.type = EV_BOSS_PART_BREAK, .value = 0}, 1, AUDIO_VOICE_PART_BREAK, ONSET_20MS, 1000},
        {{.type = EV_BOSS_PART_BREAK, .value = 1}, 1, AUDIO_VOICE_PART_BREAK, ONSET_20MS, 1000},
        {{.type = EV_BOSS_PART_BREAK, .value = 2}, 1, AUDIO_VOICE_PART_BREAK, ONSET_20MS, 1000},
        {{.type = EV_BOSS_BREAK, .value = BOSS_BREAK_EV_START},
         1,
         AUDIO_VOICE_BOSS_BREAK,
         ONSET_20MS,
         400},
        {{.type = EV_BOSS_BREAK, .value = BOSS_BREAK_EV_EXTEND},
         1,
         AUDIO_VOICE_BOSS_BREAK,
         ONSET_20MS,
         100},
        {{.type = EV_BOSS_WARD, .value = 2}, 1, AUDIO_VOICE_WARD_TAP, ONSET_20MS, 60},
        {{.type = EV_WAVE_CLEAR}, 1, AUDIO_VOICE_WAVE_CLEAR, ONSET_20MS, 1000},
        {{.type = EV_ACT_CLEAR}, 1, AUDIO_VOICE_ACT_CLEAR, ONSET_20MS, 1000},
        {{.type = EV_REWARD_PICK}, 1, AUDIO_VOICE_REWARD_PICK, ONSET_20MS, 1000},
        {{.type = EV_REWARD_REROLL}, 1, AUDIO_VOICE_REWARD_REROLL, ONSET_20MS, 1000},
        {{.type = EV_SKILL_DENIED}, 1, AUDIO_VOICE_SKILL_DENIED, ONSET_20MS, 1000},
        {{.type = EV_GAME_OVER}, 1, AUDIO_VOICE_GAME_OVER, ONSET_20MS, 1000},
        {{.type = EV_PURIFY}, 1, AUDIO_VOICE_PURIFY, ONSET_20MS, 1000},
        {{.type = EV_ENEMY_FIRE, .value = PROJ_ARROW},
         1,
         AUDIO_VOICE_ENEMY_LAUNCH_ARROW,
         ONSET_20MS,
         500},
        {{.type = EV_ENEMY_FIRE, .value = PROJ_FIREBALL},
         1,
         AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL,
         ONSET_20MS,
         500},
        {{.type = EV_ENEMY_FIRE, .value = PROJ_STORM_ORB},
         1,
         AUDIO_VOICE_ENEMY_LAUNCH_STORM_ORB,
         ONSET_20MS,
         500},
        {{.type = EV_ENEMY_FIRE, .value = PROJ_WIND_SICKLE},
         1,
         AUDIO_VOICE_ENEMY_LAUNCH_WIND_SICKLE,
         ONSET_20MS,
         500},
        {{.type = EV_ENEMY_FIRE, .value = PROJ_BOUNCE_ORB},
         1,
         AUDIO_VOICE_ENEMY_LAUNCH_BOUNCE_ORB,
         ONSET_20MS,
         500},
        {{.type = EV_ENEMY_FIRE, .value = PROJ_HOMING_OFUDA},
         1,
         AUDIO_VOICE_ENEMY_LAUNCH_OFUDA,
         ONSET_20MS,
         500},
    };
    for (size_t i = 0; i < sizeof k_cases / sizeof k_cases[0]; ++i) {
        assert_event_prompt_and_finite_tail(g, a, blk, k_cases[i].ev, k_cases[i].chain,
                                            k_cases[i].kind, k_cases[i].onset, k_cases[i].min_peak);
    }
    /* Chain 1 spawns only taiko (no koto), chain 3 spawns both taiko and koto. */
    audio_init(a, UINT64_C(42));
    g->run.chain = 1;
    g->event_count = 1;
    g->events[0] = (GameEvent){.type = EV_KILL};
    audio_consume_events(a, g);
    TEST_ASSERT_EQUAL_INT(1, count_active_kind(a, AUDIO_VOICE_KILL_TAIKO));
    TEST_ASSERT_EQUAL_INT(0, count_active_kind(a, AUDIO_VOICE_CHAIN_KOTO));

    /* All boss telegraph warning families. */
    for (int cue = (int)BOSS_CUE_TENGU_FIRE; cue < (int)BOSS_CUE_COUNT; ++cue) {
        assert_event_prompt_and_finite_tail(g, a, blk,
                                            (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = cue}, 1,
                                            AUDIO_VOICE_BOSS_TELEGRAPH, ONSET_46MS, 1000);
    }

    /* Aborted game-over remains silent; auto-orb dedups to one voice per tick. */
    audio_init(a, UINT64_C(43));
    audio_set_volumes(a, 100, 0, 100);
    g->event_count = 1;
    g->events[0] = (GameEvent){.type = EV_GAME_OVER, .flags = EVF_RUN_ABORTED};
    audio_consume_events(a, g);
    TEST_ASSERT_EQUAL_INT(0, count_active_kind(a, AUDIO_VOICE_GAME_OVER));
    audio_render(a, blk, AUDIO_SAMPLES_PER_TICK);
    TEST_ASSERT_EQUAL_INT32(0, peak_abs(blk, AUDIO_SAMPLES_PER_TICK));

    audio_init(a, UINT64_C(44));
    g->event_count = 4;
    for (int i = 0; i < 4; ++i) {
        g->events[i] = (GameEvent){.type = EV_ORB_PICKUP, .flags = EVF_ORB_AUTO};
    }
    audio_consume_events(a, g);
    TEST_ASSERT_EQUAL_INT(1, count_active_kind(a, AUDIO_VOICE_ORB_DROP));

    /* UI variants: click/back/preview/deny + stamp are prompt, finite, silent by 3.01 s, and
     * click/back/preview produce distinct waveforms at a shared seed. */
    enum { UI_WIN = AUDIO_SAMPLE_RATE / 10 };
    int16_t *ui_bufs = calloc((size_t)UI_WIN * 3u, sizeof *ui_bufs);
    TEST_ASSERT_NOT_NULL(ui_bufs);
    static const AudioUiCue k_ui_cues[4] = {AUDIO_UI_CLICK, AUDIO_UI_BACK, AUDIO_UI_PREVIEW,
                                            AUDIO_UI_DENY};
    for (int i = 0; i < 5; ++i) {
        audio_init(a, UINT64_C(50));
        audio_set_volumes(a, 80, 0, 85);
        if (i < 4) {
            audio_trigger_ui_cue(a, k_ui_cues[i]);
        } else {
            audio_trigger_ui_stamp(a);
        }
        TEST_ASSERT_TRUE(a->voice_high_water > 0);
        assert_render_active_and_silent_after_3010ms(
            a, blk, (size_t)ONSET_20MS, 1000, i < 3 ? ui_bufs + (size_t)i * (size_t)UI_WIN : NULL,
            i < 3 ? (size_t)UI_WIN : 0u);
    }
    TEST_ASSERT_TRUE(memcmp(ui_bufs, ui_bufs + UI_WIN, (size_t)UI_WIN * sizeof *ui_bufs) != 0);
    TEST_ASSERT_TRUE(memcmp(ui_bufs, ui_bufs + 2 * UI_WIN, (size_t)UI_WIN * sizeof *ui_bufs) != 0);
    TEST_ASSERT_TRUE(
        memcmp(ui_bufs + UI_WIN, ui_bufs + 2 * UI_WIN, (size_t)UI_WIN * sizeof *ui_bufs) != 0);

    free(ui_bufs);
    free(blk);
    free(a);
    game_destroy(g);
}

static double hann_dft_peak_hz(const int16_t *pcm, size_t start, size_t end, double lo_hz,
                               double hi_hz)
{
    const size_t len = end - start;
    const double sr = (double)AUDIO_SAMPLE_RATE;
    const double two_pi = 6.283185307179586;
    double best_f = lo_hz;
    double best_mag = -1.0;
    for (double f = lo_hz; f <= hi_hz + 0.01; f += 10.0) {
        double re = 0.0;
        double im = 0.0;
        const double w = two_pi * f / sr;
        for (size_t k = 0; k < len; ++k) {
            const double win =
                len > 1u ? (0.5 - 0.5 * cos(two_pi * (double)k / (double)(len - 1u))) : 1.0;
            const double x = ((double)pcm[start + k] / 32767.0) * win;
            const double ang = w * (double)k;
            re += x * cos(ang);
            im -= x * sin(ang);
        }
        const double mag = hypot(re, im);
        if (mag > best_mag) {
            best_mag = mag;
            best_f = f;
        }
    }
    return best_f;
}

static void test_audio_bamboo_and_pickup_ring_at_fixed_acoustic_modes(void)
{
    enum { N = AUDIO_SAMPLE_RATE / 4 };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *buf = calloc(N, sizeof *buf);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(buf);

    /* Isolated EV_DEFLECT at seed 42: bamboo rings near 735 Hz across both early windows. */
    audio_init(a, UINT64_C(42));
    audio_set_volumes(a, 100, 0, 100);
    g->phase = RUN_PHASE_PLAYING;
    g->player.painting = false;
    g->event_count = 1;
    g->events[0] = (GameEvent){.type = EV_DEFLECT};
    audio_consume_events(a, g);
    audio_render(a, buf, N);

    const size_t d1_s = (size_t)(AUDIO_SAMPLE_RATE * 3 / 1000);
    const size_t d1_e = (size_t)(AUDIO_SAMPLE_RATE * 13 / 1000);
    const size_t d2_s = (size_t)(AUDIO_SAMPLE_RATE * 9 / 1000);
    const size_t d2_e = (size_t)(AUDIO_SAMPLE_RATE * 19 / 1000);
    TEST_ASSERT_TRUE(rms_of(buf + d1_s, d1_e - d1_s) > 300.0);
    TEST_ASSERT_TRUE(rms_of(buf + d2_s, d2_e - d2_s) > 150.0);
    const double f_d1 = hann_dft_peak_hz(buf, d1_s, d1_e, 500.0, 1220.0);
    const double f_d2 = hann_dft_peak_hz(buf, d2_s, d2_e, 500.0, 1220.0);
    TEST_ASSERT_TRUE(fabs(f_d1 - 735.0) <= 110.0);
    TEST_ASSERT_TRUE(fabs(f_d2 - 735.0) <= 110.0);
    TEST_ASSERT_TRUE(fabs(f_d1 - f_d2) <= 90.0);

    /* Isolated EV_ORB_PICKUP at seed 42: sumi droplet rings near 490 Hz without upward chirp. */
    audio_init(a, UINT64_C(42));
    audio_set_volumes(a, 100, 0, 100);
    g->event_count = 1;
    g->events[0] = (GameEvent){.type = EV_ORB_PICKUP};
    audio_consume_events(a, g);
    audio_render(a, buf, N);

    const size_t o_s = (size_t)(AUDIO_SAMPLE_RATE * 12 / 1000);
    const size_t o_e = (size_t)(AUDIO_SAMPLE_RATE * 33 / 1000);
    TEST_ASSERT_TRUE(rms_of(buf + o_s, o_e - o_s) > 150.0);
    const double f_orb = hann_dft_peak_hz(buf, o_s, o_e, 365.0, 1150.0);
    TEST_ASSERT_TRUE(fabs(f_orb - 490.0) <= 70.0);

    free(buf);
    free(a);
    game_destroy(g);
}

static void test_audio_enemy_launch_gap_cap_and_invalid_event_values(void)
{
    static const uint64_t k_gaps[AUDIO_ENEMY_LAUNCH_COUNT] = {
        UINT64_C(5292), UINT64_C(6174), UINT64_C(5733),
        UINT64_C(4631), UINT64_C(5954), UINT64_C(4851),
    };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);

    for (int k = 0; k < AUDIO_ENEMY_LAUNCH_COUNT; ++k) {
        const AudioVoiceKind vk = (AudioVoiceKind)((int)AUDIO_VOICE_ENEMY_LAUNCH_ARROW + k);
        audio_init(a, UINT64_C(61) + (uint64_t)k);
        g->phase = RUN_PHASE_PLAYING;
        g->event_count = 8;
        for (int i = 0; i < 8; ++i) {
            g->events[i] = (GameEvent){.type = EV_ENEMY_FIRE, .value = k};
        }
        audio_consume_events(a, g);
        TEST_ASSERT_EQUAL_INT(1, count_active_kind(a, vk));
        TEST_ASSERT_EQUAL_UINT64(k_gaps[k], a->enemy_launch_next_sample[k]);

        render_silence(a, (size_t)(k_gaps[k] - 1u));
        TEST_ASSERT_FALSE(spawn_now(a, vk, 0.0f));
        TEST_ASSERT_EQUAL_UINT64(k_gaps[k], a->enemy_launch_next_sample[k]);

        render_silence(a, 1u);
        TEST_ASSERT_TRUE(spawn_now(a, vk, 0.0f));
        TEST_ASSERT_EQUAL_UINT64(k_gaps[k] * 2u, a->enemy_launch_next_sample[k]);
    }

    /* Valid 6 projectiles plus invalid launch and warning IDs -> exactly 6 accepted. */
    audio_init(a, UINT64_C(68));
    g->phase = RUN_PHASE_PLAYING;
    g->event_count = 0;
    for (int k = 0; k < PROJ_KIND_COUNT; ++k) {
        g->events[g->event_count++] = (GameEvent){.type = EV_ENEMY_FIRE, .value = k};
    }
    g->events[g->event_count++] = (GameEvent){.type = EV_ENEMY_FIRE, .value = -1};
    g->events[g->event_count++] = (GameEvent){.type = EV_ENEMY_FIRE, .value = PROJ_KIND_COUNT};
    g->events[g->event_count++] = (GameEvent){.type = EV_ENEMY_FIRE, .value = INT32_MAX};
    g->events[g->event_count++] = (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = -1};
    g->events[g->event_count++] = (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = 0};
    g->events[g->event_count++] = (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_COUNT};
    audio_consume_events(a, g);
    TEST_ASSERT_EQUAL_UINT64(6u, a->voice_seq);
    TEST_ASSERT_EQUAL_INT(0, count_active_kind(a, AUDIO_VOICE_BOSS_TELEGRAPH));

    /* Cap 1 independently of cooldown: original birth_seq survives while live. */
    audio_init(a, UINT64_C(69));
    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_ENEMY_LAUNCH_ARROW, 0.0f));
    const AudioVoice *orig = newest_voice(a);
    TEST_ASSERT_NOT_NULL(orig);
    const uint64_t orig_seq = orig->birth_seq;
    a->enemy_launch_next_sample[PROJ_ARROW] = a->samples_rendered;
    TEST_ASSERT_FALSE(spawn_now(a, AUDIO_VOICE_ENEMY_LAUNCH_ARROW, 0.0f));
    TEST_ASSERT_EQUAL_INT(1, count_active_kind(a, AUDIO_VOICE_ENEMY_LAUNCH_ARROW));
    TEST_ASSERT_EQUAL_UINT64(orig_seq, newest_voice(a)->birth_seq);

    /* Two different valid warnings on the same tick -> only the first is admitted. */
    audio_init(a, UINT64_C(70));
    g->event_count = 2;
    g->events[0] = (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_TENGU_FIRE};
    g->events[1] = (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_NUE_CRY};
    audio_consume_events(a, g);
    TEST_ASSERT_EQUAL_INT(1, count_active_kind(a, AUDIO_VOICE_BOSS_TELEGRAPH));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, (float)BOSS_CUE_TENGU_FIRE, newest_voice(a)->param);

    /* Main boss + intruder boss warnings allocate independent active voices simultaneously, both on
     * immediate ticks and when pending ticks become due, while same-slot duplicates stay capped. */
    audio_init(a, UINT64_C(71));
    g->event_count = 2;
    g->events[0] = (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_RYU_VEIN, .flags = 0u};
    g->events[1] = (GameEvent){
        .type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_TENGU_FIRE, .flags = EVF_BOSS_INTRUDER};
    audio_consume_events(a, g);
    TEST_ASSERT_EQUAL_INT(2, count_active_kind(a, AUDIO_VOICE_BOSS_TELEGRAPH));

    render_silence(a, AUDIO_SAMPLES_PER_TICK * 3u);
    TEST_ASSERT_EQUAL_INT(2, count_active_kind(a, AUDIO_VOICE_BOSS_TELEGRAPH));
    g->event_count = 1;
    g->events[0] = (GameEvent){
        .type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_NUE_CRY, .flags = EVF_BOSS_INTRUDER};
    audio_consume_events(a, g);
    render_silence(a, AUDIO_SAMPLES_PER_TICK + 1u);
    TEST_ASSERT_EQUAL_INT(2, count_active_kind(a, AUDIO_VOICE_BOSS_TELEGRAPH));

    audio_init(a, UINT64_C(72));
    g->event_count = 0;
    audio_consume_events(a, g); /* tick 0 at sample 0; next tick schedules in pending */
    g->event_count = 2;
    g->events[0] = (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_RYU_VEIN, .flags = 0u};
    g->events[1] = (GameEvent){
        .type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_TENGU_FIRE, .flags = EVF_BOSS_INTRUDER};
    audio_consume_events(a, g);
    TEST_ASSERT_EQUAL_INT32(2, a->pending_count);
    render_silence(a, AUDIO_SAMPLES_PER_TICK + 1u);
    TEST_ASSERT_EQUAL_INT32(0, a->pending_count);
    TEST_ASSERT_EQUAL_INT(2, count_active_kind(a, AUDIO_VOICE_BOSS_TELEGRAPH));

    free(a);
    game_destroy(g);
}

static void test_audio_enemy_cues_protect_active_and_pending_milestones(void)
{
    static const AudioVoiceKind k_legacy[8] = {
        AUDIO_VOICE_DEFLECT_BAMBOO, AUDIO_VOICE_KILL_TAIKO, AUDIO_VOICE_CYCLONE_SWIRL,
        AUDIO_VOICE_GALE_SLASH,     AUDIO_VOICE_SLAM_TAIKO, AUDIO_VOICE_WAVE_CLEAR,
        AUDIO_VOICE_SHRINE_GONG,    AUDIO_VOICE_BOSS_TAIKO,
    };
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(a);

    /* 1. Full bank of 24 legacy voices: launches and warnings never displace any legacy voice. */
    audio_init(a, UINT64_C(71));
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        const AudioVoiceKind vk =
            i < 3 ? AUDIO_VOICE_DEFLECT_BAMBOO
                  : (i < 7 ? AUDIO_VOICE_KILL_TAIKO : k_legacy[2 + ((i - 7) % 6)]);
        TEST_ASSERT_TRUE(spawn_now(a, vk, 400.0f));
    }
    uint64_t seqs[AUDIO_MAX_VOICES];
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        TEST_ASSERT_TRUE(a->voices[i].active);
        seqs[i] = a->voices[i].birth_seq;
    }
    for (int k = 0; k < AUDIO_ENEMY_LAUNCH_COUNT; ++k) {
        TEST_ASSERT_FALSE(
            spawn_now(a, (AudioVoiceKind)((int)AUDIO_VOICE_ENEMY_LAUNCH_ARROW + k), 0.0f));
        TEST_ASSERT_EQUAL_UINT64(0u, a->enemy_launch_next_sample[k]);
    }
    audio_voice_spawn(a, AUDIO_VOICE_BOSS_TELEGRAPH, a->samples_rendered, 0.0f,
                      (float)BOSS_CUE_TENGU_FIRE);
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        TEST_ASSERT_EQUAL_UINT64(seqs[i], a->voices[i].birth_seq);
    }

    /* 2. Full bank with 23 legacy + 1 launch: only that launch slot is recyclable. */
    audio_init(a, UINT64_C(72));
    for (int i = 0; i < AUDIO_MAX_VOICES - 1; ++i) {
        const AudioVoiceKind vk =
            i < 3 ? AUDIO_VOICE_DEFLECT_BAMBOO
                  : (i < 7 ? AUDIO_VOICE_KILL_TAIKO : k_legacy[2 + ((i - 7) % 6)]);
        TEST_ASSERT_TRUE(spawn_now(a, vk, 400.0f));
        seqs[i] = a->voices[i].birth_seq;
    }
    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_ENEMY_LAUNCH_ARROW, 0.0f));
    TEST_ASSERT_EQUAL_INT(AUDIO_VOICE_ENEMY_LAUNCH_ARROW, a->voices[AUDIO_MAX_VOICES - 1].kind);

    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL, 0.0f));
    TEST_ASSERT_EQUAL_INT(AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL, a->voices[AUDIO_MAX_VOICES - 1].kind);
    for (int i = 0; i < AUDIO_MAX_VOICES - 1; ++i) {
        TEST_ASSERT_EQUAL_UINT64(seqs[i], a->voices[i].birth_seq);
    }

    const uint64_t seq_before_warn = a->voice_seq;
    audio_voice_spawn(a, AUDIO_VOICE_BOSS_TELEGRAPH, a->samples_rendered, 0.0f,
                      (float)BOSS_CUE_RYU_COIL);
    TEST_ASSERT_EQUAL_UINT64(seq_before_warn + 1u, a->voice_seq);
    TEST_ASSERT_EQUAL_INT(AUDIO_VOICE_BOSS_TELEGRAPH, a->voices[AUDIO_MAX_VOICES - 1].kind);
    for (int i = 0; i < AUDIO_MAX_VOICES - 1; ++i) {
        TEST_ASSERT_EQUAL_UINT64(seqs[i], a->voices[i].birth_seq);
    }

    /* 3. Pending FIFO wrap + admission thresholds + eviction of latest launch then warning. */
    for (int mode = 0; mode < 2; ++mode) {
        audio_init(a, UINT64_C(73) + (uint64_t)mode);
        for (int i = 0; i < 13; ++i) {
            audio_voice_spawn(a, AUDIO_VOICE_KILL_TAIKO, 1u, 136.0f, 0.0f);
        }
        render_silence(a, 2u);
        TEST_ASSERT_EQUAL_INT32(13, a->pending_head);
        TEST_ASSERT_EQUAL_INT32(0, a->pending_count);

        const uint64_t base_t = 5000u;
        if (mode == 0) {
            /* Launches up to CAP - 16, then reject; warnings up to CAP - 8, then reject. */
            for (int i = 0; i < AUDIO_PENDING_VOICE_CAP - 16; ++i) {
                audio_voice_spawn(a, AUDIO_VOICE_ENEMY_LAUNCH_ARROW, base_t + (uint64_t)i, 0.0f,
                                  0.0f);
            }
            TEST_ASSERT_EQUAL_INT32(AUDIO_PENDING_VOICE_CAP - 16, a->pending_count);
            audio_voice_spawn(a, AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL, base_t + 999u, 0.0f, 0.0f);
            TEST_ASSERT_EQUAL_INT32(AUDIO_PENDING_VOICE_CAP - 16, a->pending_count);
            TEST_ASSERT_EQUAL_UINT64(0u, a->enemy_launch_next_sample[PROJ_FIREBALL]);

            for (int i = 0; i < 8; ++i) {
                audio_voice_spawn(a, AUDIO_VOICE_BOSS_TELEGRAPH, base_t + 1000u + (uint64_t)i, 0.0f,
                                  (float)BOSS_CUE_TENGU_FIRE);
            }
            TEST_ASSERT_EQUAL_INT32(AUDIO_PENDING_VOICE_CAP - 8, a->pending_count);
            audio_voice_spawn(a, AUDIO_VOICE_BOSS_TELEGRAPH, base_t + 1999u, 0.0f,
                              (float)BOSS_CUE_NUE_CRY);
            TEST_ASSERT_EQUAL_INT32(AUDIO_PENDING_VOICE_CAP - 8, a->pending_count);
        } else {
            /* Warnings as the only optional victims. */
            for (int i = 0; i < AUDIO_PENDING_VOICE_CAP - 8; ++i) {
                audio_voice_spawn(a, AUDIO_VOICE_BOSS_TELEGRAPH, base_t + (uint64_t)i, 0.0f,
                                  (float)BOSS_CUE_NUE_DASH);
            }
            TEST_ASSERT_EQUAL_INT32(AUDIO_PENDING_VOICE_CAP - 8, a->pending_count);
        }

        for (int i = 0; i < 8; ++i) {
            audio_voice_spawn(a, AUDIO_VOICE_DEFLECT_BAMBOO, base_t + 2000u + (uint64_t)i, 735.0f,
                              0.0f);
        }
        TEST_ASSERT_EQUAL_INT32(AUDIO_PENDING_VOICE_CAP, a->pending_count);

        const int32_t expected_victim =
            mode == 0 ? (AUDIO_PENDING_VOICE_CAP - 17) : (AUDIO_PENDING_VOICE_CAP - 9);
        AudioPendingVoice expected[AUDIO_PENDING_VOICE_CAP];
        int32_t out_n = 0;
        for (int32_t off = 0; off < AUDIO_PENDING_VOICE_CAP; ++off) {
            if (off == expected_victim) {
                continue;
            }
            expected[out_n++] = a->pending[(a->pending_head + off) % AUDIO_PENDING_VOICE_CAP];
        }
        const uint64_t clear_t = base_t + 3000u;
        audio_voice_spawn(a, AUDIO_VOICE_WAVE_CLEAR, clear_t, 392.0f, 0.0f);
        expected[out_n++] = (AudioPendingVoice){
            .kind = AUDIO_VOICE_WAVE_CLEAR, .start_sample = clear_t, .freq = 392.0f, .param = 0.0f};
        TEST_ASSERT_EQUAL_INT32(AUDIO_PENDING_VOICE_CAP, a->pending_count);
        for (int32_t off = 0; off < AUDIO_PENDING_VOICE_CAP; ++off) {
            const AudioPendingVoice got =
                a->pending[(a->pending_head + off) % AUDIO_PENDING_VOICE_CAP];
            TEST_ASSERT_EQUAL_INT(expected[off].kind, got.kind);
            TEST_ASSERT_EQUAL_UINT64(expected[off].start_sample, got.start_sample);
        }

        render_silence(a, (size_t)(clear_t - a->samples_rendered + 1u));
        TEST_ASSERT_EQUAL_INT(1, count_active_kind(a, AUDIO_VOICE_WAVE_CLEAR));
        TEST_ASSERT_TRUE(audio_validate_finite(a));
    }

    free(a);
}

static void setup_enemy_scripted_tick(GameState *g, int tick)
{
    g->phase = RUN_PHASE_PLAYING;
    g->run.wave_index = 0;
    g->event_count = 0;
    for (int rep = 0; rep < 2; ++rep) {
        for (int k = 0; k < PROJ_KIND_COUNT; ++k) {
            g->events[g->event_count++] = (GameEvent){.type = EV_ENEMY_FIRE, .value = k};
        }
    }
    if (tick == 0) {
        g->events[g->event_count++] =
            (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_TENGU_FIRE};
    } else if (tick == 42) {
        g->events[g->event_count++] =
            (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_RYU_COIL};
    }
    if (tick == 5) {
        g->events[g->event_count++] = (GameEvent){.type = EV_DEFLECT};
    } else if (tick == 24) {
        g->events[g->event_count++] = (GameEvent){.type = EV_WAVE_CLEAR};
    }
}

static void test_audio_enemy_limits_are_sample_clocked_and_reset_with_scene(void)
{
    enum { TICKS = 72, BATCH = 6, TOTAL = AUDIO_SAMPLES_PER_TICK * TICKS };
    static const uint64_t k_gaps[AUDIO_ENEMY_LAUNCH_COUNT] = {
        UINT64_C(5292), UINT64_C(6174), UINT64_C(5733),
        UINT64_C(4631), UINT64_C(5954), UINT64_C(4851),
    };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    AudioState *b = calloc(1, sizeof *b);
    int16_t *out_a = calloc(TOTAL, sizeof *out_a);
    int16_t *out_b = calloc(TOTAL, sizeof *out_b);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(b);
    TEST_ASSERT_NOT_NULL(out_a);
    TEST_ASSERT_NOT_NULL(out_b);

    audio_init(a, UINT64_C(81));
    audio_set_volumes(a, 100, 0, 100);
    for (int t = 0; t < TICKS; ++t) {
        setup_enemy_scripted_tick(g, t);
        audio_consume_events(a, g);
        audio_render(a, out_a + (size_t)t * AUDIO_SAMPLES_PER_TICK, AUDIO_SAMPLES_PER_TICK);
    }

    audio_init(b, UINT64_C(81));
    audio_set_volumes(b, 100, 0, 100);
    for (int t = 0; t < TICKS; t += BATCH) {
        for (int k = 0; k < BATCH; ++k) {
            setup_enemy_scripted_tick(g, t + k);
            audio_consume_events(b, g);
        }
        const size_t base = (size_t)t * AUDIO_SAMPLES_PER_TICK;
        const size_t span = (size_t)BATCH * AUDIO_SAMPLES_PER_TICK;
        audio_render(b, out_b + base, 257u);
        audio_render(b, out_b + base + 257u, span - 257u);
    }
    TEST_ASSERT_EQUAL_MEMORY(out_a, out_b, (size_t)TOTAL * sizeof *out_a);
    TEST_ASSERT_EQUAL_UINT64(a->voice_seq, b->voice_seq);
    TEST_ASSERT_EQUAL_MEMORY(a->enemy_launch_next_sample, b->enemy_launch_next_sample,
                             sizeof a->enemy_launch_next_sample);

    /* Realtime queue compression at an unaligned render clock preserves launch gaps and lead. */
    audio_init(a, UINT64_C(82));
    audio_set_volumes(a, 100, 0, 100);
    audio_set_realtime_mode(a, true);
    render_silence(a, 137u);
    const uint64_t rt_base = a->samples_rendered;
    const uint64_t rt_limit = rt_base + 2u * (uint64_t)AUDIO_SAMPLES_PER_TICK;
    for (int t = 0; t < 10; ++t) {
        setup_enemy_scripted_tick(g, t);
        audio_consume_events(a, g);
    }
    for (int32_t i = 0; i < a->pending_count; ++i) {
        const AudioPendingVoice p = a->pending[(a->pending_head + i) % AUDIO_PENDING_VOICE_CAP];
        TEST_ASSERT_TRUE(p.start_sample >= rt_base && p.start_sample <= rt_limit);
    }
    uint64_t last_start[AUDIO_ENEMY_LAUNCH_COUNT] = {0};
    bool has_start[AUDIO_ENEMY_LAUNCH_COUNT] = {false};
    for (int k = 0; k < AUDIO_ENEMY_LAUNCH_COUNT; ++k) {
        if (a->enemy_launch_next_sample[k] > 0u) {
            has_start[k] = true;
            last_start[k] = a->enemy_launch_next_sample[k] - k_gaps[k];
            TEST_ASSERT_TRUE(last_start[k] <= rt_limit);
        }
    }
    for (int step = 0; step < 30; ++step) {
        const uint64_t prev_next[AUDIO_ENEMY_LAUNCH_COUNT] = {
            a->enemy_launch_next_sample[0], a->enemy_launch_next_sample[1],
            a->enemy_launch_next_sample[2], a->enemy_launch_next_sample[3],
            a->enemy_launch_next_sample[4], a->enemy_launch_next_sample[5],
        };
        if (step > 0) {
            setup_enemy_scripted_tick(g, step);
            audio_consume_events(a, g);
        }
        render_silence(a, AUDIO_SAMPLES_PER_TICK);
        for (int k = 0; k < AUDIO_ENEMY_LAUNCH_COUNT; ++k) {
            if (a->enemy_launch_next_sample[k] != prev_next[k]) {
                const uint64_t started_at = a->enemy_launch_next_sample[k] - k_gaps[k];
                if (has_start[k]) {
                    TEST_ASSERT_TRUE(started_at >= last_start[k] + k_gaps[k]);
                }
                has_start[k] = true;
                last_start[k] = started_at;
            }
        }
    }

    /* Scene change mid-tail resets clocks, drops pending launches, fades combat, keeps UI stamp. */
    audio_init(a, UINT64_C(83));
    audio_set_volumes(a, 100, 0, 100);
    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_SHRINE_GONG, 153.0f));
    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_ENEMY_LAUNCH_ARROW, 0.0f));
    TEST_ASSERT_TRUE(a->enemy_launch_next_sample[PROJ_ARROW] > 0u);
    render_silence(a, 200u);
    audio_voice_spawn(a, AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL, a->samples_rendered + 735u, 0.0f, 0.0f);
    TEST_ASSERT_EQUAL_INT32(1, a->pending_count);
    audio_trigger_ui_stamp(a);

    audio_set_lobby_mode(a, true);
    TEST_ASSERT_EQUAL_INT32(0, a->pending_count);
    for (int k = 0; k < AUDIO_ENEMY_LAUNCH_COUNT; ++k) {
        TEST_ASSERT_EQUAL_UINT64(0u, a->enemy_launch_next_sample[k]);
    }
    bool saw_releasing_combat = false;
    bool saw_live_stamp = false;
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        const AudioVoice *v = &a->voices[i];
        if (!v->active) {
            continue;
        }
        if (v->ui && v->kind == AUDIO_VOICE_REWARD_PICK) {
            TEST_ASSERT_FALSE(v->releasing);
            saw_live_stamp = true;
        } else {
            TEST_ASSERT_TRUE(v->releasing);
            saw_releasing_combat = true;
        }
    }
    TEST_ASSERT_TRUE(saw_releasing_combat);
    TEST_ASSERT_TRUE(saw_live_stamp);

    int16_t fade_buf[AUDIO_SAMPLE_RATE / 5];
    audio_render(a, fade_buf, sizeof fade_buf / sizeof fade_buf[0]);
    TEST_ASSERT_GREATER_OR_EQUAL_INT32(1000,
                                       peak_abs(fade_buf, sizeof fade_buf / sizeof fade_buf[0]));
    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_ENEMY_LAUNCH_ARROW, 0.0f));
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    free(out_b);
    free(out_a);
    free(b);
    free(a);
    game_destroy(g);
}

static void test_audio_acoustic_state_and_bad_tuning_are_finite(void)
{
    static const AudioVoiceKind k_repr[] = {
        AUDIO_VOICE_DEFLECT_BAMBOO,     AUDIO_VOICE_SHRINE_GONG,
        AUDIO_VOICE_KILL_TAIKO,         AUDIO_VOICE_CHAIN_KOTO,
        AUDIO_VOICE_WIND_HOWL,          AUDIO_VOICE_IGNITE_FLAME,
        AUDIO_VOICE_THUNDERBURST,       AUDIO_VOICE_CATACLYSM,
        AUDIO_VOICE_ENEMY_LAUNCH_ARROW, AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL,
        AUDIO_VOICE_BOSS_TELEGRAPH,     AUDIO_VOICE_BOSS_BREAK,
    };
    static const float k_bad[2] = {NAN, INFINITY};
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(a);

    /* Validate every live SVF/mode coeff member, mask invariant, and reused DSP state field. */
    for (size_t r = 0; r < sizeof k_repr / sizeof k_repr[0]; ++r) {
        audio_init(a, UINT64_C(91) + r);
        audio_voice_spawn(a, k_repr[r], 0u, 440.0f,
                          k_repr[r] == AUDIO_VOICE_BOSS_TELEGRAPH ? (float)BOSS_CUE_NUE_CRY : 0.0f);
        render_silence(a, 500u);
        TEST_ASSERT_TRUE(audio_validate_finite(a));
        AudioVoice *v = &a->voices[0];
        TEST_ASSERT_TRUE(v->active);
        TEST_ASSERT_TRUE(v->coeff_live_mask != 0u);

        for (int s = 0; s < AUDIO_VOICE_SVF_COUNT; ++s) {
            const uint8_t bit = (uint8_t)(1u << (unsigned)s);
            if ((v->coeff_live_mask & bit) == 0u) {
                continue;
            }
            for (int b = 0; b < 2; ++b) {
                if ((v->coeff_mode_mask & bit) != 0u) {
                    const float saved_c = v->coeff[s].mode.c;
                    const float saved_s = v->coeff[s].mode.s;
                    v->coeff[s].mode.c = k_bad[b];
                    TEST_ASSERT_FALSE(audio_validate_finite(a));
                    v->coeff[s].mode.c = saved_c;
                    v->coeff[s].mode.s = k_bad[b];
                    TEST_ASSERT_FALSE(audio_validate_finite(a));
                    v->coeff[s].mode.s = saved_s;
                } else {
                    const AudioSvfCoeffs saved = v->coeff[s].svf;
                    float *const members[4] = {&v->coeff[s].svf.k, &v->coeff[s].svf.a1,
                                               &v->coeff[s].svf.a2, &v->coeff[s].svf.a3};
                    for (int m = 0; m < 4; ++m) {
                        *members[m] = k_bad[b];
                        TEST_ASSERT_FALSE(audio_validate_finite(a));
                        v->coeff[s].svf = saved;
                    }
                }
            }
            TEST_ASSERT_TRUE(audio_validate_finite(a));
        }

        const uint8_t saved_live = v->coeff_live_mask;
        const uint8_t saved_mode = v->coeff_mode_mask;
        v->coeff_live_mask = 0u;
        v->coeff_mode_mask = 1u;
        TEST_ASSERT_FALSE(audio_validate_finite(a));
        v->coeff_live_mask = (uint8_t)(saved_live | 0x20u);
        v->coeff_mode_mask = saved_mode;
        TEST_ASSERT_FALSE(audio_validate_finite(a));
        v->coeff_live_mask = saved_live;
        v->coeff_mode_mask = (uint8_t)(saved_mode | 0x40u);
        TEST_ASSERT_FALSE(audio_validate_finite(a));
        v->coeff_mode_mask = saved_mode;
        TEST_ASSERT_TRUE(audio_validate_finite(a));

        /* Check reused svf pair, lp, bp, and pink state validation. */
        for (int s = 0; s < AUDIO_VOICE_SVF_COUNT; ++s) {
            const float ic1 = v->svf[s].ic1eq;
            const float ic2 = v->svf[s].ic2eq;
            v->svf[s].ic1eq = NAN;
            TEST_ASSERT_FALSE(audio_validate_finite(a));
            v->svf[s].ic1eq = ic1;
            v->svf[s].ic2eq = INFINITY;
            TEST_ASSERT_FALSE(audio_validate_finite(a));
            v->svf[s].ic2eq = ic2;
        }
        const float lp = v->lp;
        const float bp = v->bp;
        const float pk = v->pink.b[3];
        v->lp = NAN;
        TEST_ASSERT_FALSE(audio_validate_finite(a));
        v->lp = lp;
        v->bp = -INFINITY;
        TEST_ASSERT_FALSE(audio_validate_finite(a));
        v->bp = bp;
        v->pink.b[3] = NAN;
        TEST_ASSERT_FALSE(audio_validate_finite(a));
        v->pink.b[3] = pk;
        TEST_ASSERT_TRUE(audio_validate_finite(a));
    }

    /* Direct spawns with NAN, infinities, and huge finite inputs (immediate and queued). */
    static const AudioVoiceKind k_tuned[] = {
        AUDIO_VOICE_CHAIN_KOTO,     AUDIO_VOICE_PART_BREAK,   AUDIO_VOICE_SKILL_DENIED,
        AUDIO_VOICE_UI_CLICK,       AUDIO_VOICE_THUNDERBURST, AUDIO_VOICE_CYCLONE_SWIRL,
        AUDIO_VOICE_GALE_SLASH,     AUDIO_VOICE_BOSS_BREAK,   AUDIO_VOICE_WARD_TAP,
        AUDIO_VOICE_BOSS_TELEGRAPH,
    };
    static const float k_inputs[] = {NAN, INFINITY, -INFINITY, 1e30f, -1e30f};
    int16_t pcm[2000];
    for (size_t k = 0; k < sizeof k_tuned / sizeof k_tuned[0]; ++k) {
        for (size_t v_i = 0; v_i < sizeof k_inputs / sizeof k_inputs[0]; ++v_i) {
            for (int queued = 0; queued < 2; ++queued) {
                audio_init(a, UINT64_C(110) + k);
                audio_set_volumes(a, 100, 0, 100);
                audio_voice_spawn(a, k_tuned[k], queued ? 735u : 0u, k_inputs[v_i], k_inputs[v_i]);
                TEST_ASSERT_TRUE(audio_validate_finite(a));
                audio_render(a, pcm, sizeof pcm / sizeof pcm[0]);
                TEST_ASSERT_TRUE(audio_validate_finite(a));
                TEST_ASSERT_TRUE(peak_abs(pcm, sizeof pcm / sizeof pcm[0]) <= 32767);
            }
        }
    }

    free(a);
}

static void render_isolated_external(AudioState *a, GameState *g, GameEvent ev, int16_t *buf,
                                     size_t n)
{
    audio_init(a, UINT64_C(42));
    audio_set_volumes(a, 100, 0, 100);
    audio_set_external_bgm(a, true);
    g->phase = RUN_PHASE_PLAYING;
    g->run.chain = 1;
    g->player.painting = false;
    g->event_count = 1;
    g->events[0] = ev;
    audio_consume_events(a, g);
    audio_render(a, buf, n);
}

static void test_audio_enemy_mix_stays_below_feedback_and_external_headroom(void)
{
    enum {
        WIN_20MS = AUDIO_SAMPLE_RATE * 20 / 1000,
        WIN_80MS = AUDIO_SAMPLE_RATE * 80 / 1000,
        WIN_240MS = AUDIO_SAMPLE_RATE * 240 / 1000,
        STRESS_N = AUDIO_SAMPLE_RATE / 4
    };
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t *buf = calloc(STRESS_N, sizeof *buf);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(buf);

    /* Measure player feedback references under external ceiling. */
    render_isolated_external(a, g, (GameEvent){.type = EV_KILL}, buf, WIN_80MS);
    const double kill_rms80 = rms_of(buf, WIN_80MS) / 32767.0;
    render_isolated_external(a, g, (GameEvent){.type = EV_SHRINE_HIT}, buf, WIN_80MS);
    const double shrine_rms80 = rms_of(buf, WIN_80MS) / 32767.0;
    render_isolated_external(a, g, (GameEvent){.type = EV_DEFLECT}, buf, WIN_20MS);
    const double deflect_rms20 = rms_of(buf, WIN_20MS) / 32767.0;
    const double fb_min80 = kill_rms80 < shrine_rms80 ? kill_rms80 : shrine_rms80;

    /* Each enemy launch stays in range and <= half primary feedback RMS. */
    for (int k = 0; k < PROJ_KIND_COUNT; ++k) {
        render_isolated_external(a, g, (GameEvent){.type = EV_ENEMY_FIRE, .value = k}, buf,
                                 WIN_80MS);
        const double l_rms80 = rms_of(buf, WIN_80MS) / 32767.0;
        const double l_rms20 = rms_of(buf, WIN_20MS) / 32767.0;
        const double l_peak80 = (double)peak_abs(buf, WIN_80MS) / 32767.0;
        TEST_ASSERT_TRUE(l_rms80 >= 0.004 && l_rms80 <= 0.034);
        TEST_ASSERT_TRUE(l_peak80 <= 0.088);
        TEST_ASSERT_TRUE(l_rms80 <= 0.5 * fb_min80);
        TEST_ASSERT_TRUE(l_rms20 <= 0.5 * deflect_rms20);
    }

    /* Representative boss warnings stay within 240 ms target window. */
    static const BossTelegraphCue k_warns[4] = {BOSS_CUE_TENGU_FIRE, BOSS_CUE_NUE_DASH,
                                                BOSS_CUE_NUE_CRY, BOSS_CUE_RYU_COIL};
    for (size_t i = 0; i < sizeof k_warns / sizeof k_warns[0]; ++i) {
        render_isolated_external(a, g, (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = k_warns[i]},
                                 buf, WIN_240MS);
        const double w_rms240 = rms_of(buf, WIN_240MS) / 32767.0;
        TEST_ASSERT_TRUE(w_rms240 >= 0.016 && w_rms240 <= 0.070);
    }

    /* Full-bank stress fixture: external ceiling + 0.45 signed BGM stays < 0.971; internal ceiling
     * stays <= AUDIO_INTERNAL_SE_CEILING (+0.5 LSB rounding tolerance). */
    for (int ext = 0; ext < 2; ++ext) {
        audio_init(a, UINT64_C(42));
        audio_set_volumes(a, 100, 0, 100);
        audio_set_external_bgm(a, ext != 0);
        g->phase = RUN_PHASE_PLAYING;
        g->run.chain = 5;
        g->player.painting = true;
        g->player.stroke_speed = 700.0f;
        g->event_count = 0;
        for (int k = 0; k < 4; ++k) {
            game_push_event(g, (GameEvent){.type = EV_KILL});
        }
        game_push_event(g, (GameEvent){.type = EV_SLAM});
        for (int k = 0; k < PROJ_KIND_COUNT; ++k) {
            game_push_event(g, (GameEvent){.type = EV_ENEMY_FIRE, .value = k});
        }
        game_push_event(g, (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_RYU_COIL});
        game_push_event(g, (GameEvent){.type = EV_BOSS_PHASE});
        game_push_event(g, (GameEvent){.type = EV_WAVE_CLEAR});
        game_push_event(g, (GameEvent){.type = EV_CATACLYSM});
        audio_consume_events(a, g);
        audio_render(a, buf, STRESS_N);
        TEST_ASSERT_TRUE(audio_validate_finite(a));

        const int32_t pk = peak_abs(buf, STRESS_N);
        const double pk_norm = (double)pk / 32767.0;
        if (ext) {
            TEST_ASSERT_TRUE(pk_norm > 0.20);
            TEST_ASSERT_TRUE(pk_norm <= (double)AUDIO_EXTERNAL_SE_CEILING + 0.5 / 32767.0);
            for (size_t i = 0; i < STRESS_N; ++i) {
                const double s = (double)buf[i] / 32767.0;
                TEST_ASSERT_TRUE(fabs(s + (double)AUDIO_EXTERNAL_BGM_GAIN) < 0.971);
                TEST_ASSERT_TRUE(fabs(s - (double)AUDIO_EXTERNAL_BGM_GAIN) < 0.971);
            }
        } else {
            TEST_ASSERT_TRUE(pk_norm > 0.20);
            TEST_ASSERT_TRUE(pk_norm <= (double)AUDIO_INTERNAL_SE_CEILING + 0.5 / 32767.0);
        }
    }

    free(buf);
    free(a);
    game_destroy(g);
}

static void test_audio_string_phrase_scene_release_during_prefade_is_smooth(void)
{
    /* Surge Koto note 1 onset is at 76 ms (3352 samples) with a 6 ms (265-sample) pre-fade window
     * [3087, 3352). Starting scene release inside the pre-fade or right at the canceled onset must
     * stay smooth without snapping str_modes back to 1.0. */
    static const size_t k_cuts[3] = {3220u, 3345u, 3352u};
    enum { POST_N = 600, MAX_TOTAL = 4096 };
    AudioState *a = calloc(1, sizeof *a);
    int16_t *buf = calloc(MAX_TOTAL, sizeof *buf);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(buf);

    for (size_t c = 0; c < sizeof k_cuts / sizeof k_cuts[0]; ++c) {
        const size_t cut = k_cuts[c];
        audio_init(a, UINT64_C(121) + c);
        audio_set_volumes(a, 100, 0, 100);
        TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_SURGE_KOTO, k_yo_scale[2]));
        audio_render(a, buf, cut);
        TEST_ASSERT_TRUE(a->voices[0].active);
        TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, a->voices[0].phase);

        audio_set_lobby_mode(a, true);
        TEST_ASSERT_TRUE(a->voices[0].active);
        TEST_ASSERT_TRUE(a->voices[0].releasing);

        audio_render(a, buf + cut, POST_N);
        TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, a->voices[0].phase);
        TEST_ASSERT_TRUE(audio_validate_finite(a));

        int32_t max_delta = 0;
        for (size_t i = cut; i < cut + POST_N; ++i) {
            const int32_t d = abs((int32_t)buf[i] - (int32_t)buf[i - 1u]);
            if (d > max_delta) {
                max_delta = d;
            }
        }
        const int32_t boundary_delta = abs((int32_t)buf[cut] - (int32_t)buf[cut - 1u]);
        TEST_ASSERT_LESS_THAN_INT32(160, boundary_delta);
        TEST_ASSERT_LESS_THAN_INT32(160, max_delta);
    }

    free(buf);
    free(a);
}

static void test_audio_launch_eviction_requires_other_launch_family(void)
{
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(a);

    /* Full bank: 23 legacy voices + 1 releasing Arrow launch. */
    audio_init(a, UINT64_C(131));
    uint64_t legacy_seqs[AUDIO_MAX_VOICES - 1];
    for (int i = 0; i < AUDIO_MAX_VOICES - 1; ++i) {
        TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_SHRINE_GONG, 153.0f));
        legacy_seqs[i] = a->voices[i].birth_seq;
    }
    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_ENEMY_LAUNCH_ARROW, 0.0f));
    const int launch_slot = AUDIO_MAX_VOICES - 1;
    TEST_ASSERT_EQUAL_INT(AUDIO_VOICE_ENEMY_LAUNCH_ARROW, a->voices[launch_slot].kind);
    const uint64_t arrow_seq = a->voices[launch_slot].birth_seq;

    render_silence(a, 1u);
    audio_set_lobby_mode(a, true);
    TEST_ASSERT_TRUE(a->voices[launch_slot].active);
    TEST_ASSERT_TRUE(a->voices[launch_slot].releasing);
    TEST_ASSERT_EQUAL_UINT64(0u, a->enemy_launch_next_sample[PROJ_ARROW]);

    /* Same launch family cannot evict its own releasing tail or advance its cooldown. */
    const uint64_t seq_before_same = a->voice_seq;
    TEST_ASSERT_FALSE(spawn_now(a, AUDIO_VOICE_ENEMY_LAUNCH_ARROW, 0.0f));
    TEST_ASSERT_EQUAL_UINT64(seq_before_same, a->voice_seq);
    TEST_ASSERT_EQUAL_INT(AUDIO_VOICE_ENEMY_LAUNCH_ARROW, a->voices[launch_slot].kind);
    TEST_ASSERT_TRUE(a->voices[launch_slot].releasing);
    TEST_ASSERT_EQUAL_UINT64(arrow_seq, a->voices[launch_slot].birth_seq);
    TEST_ASSERT_EQUAL_UINT64(0u, a->enemy_launch_next_sample[PROJ_ARROW]);

    /* A different launch family can evict the releasing Arrow tail while legacy voices stay safe.
     */
    TEST_ASSERT_TRUE(spawn_now(a, AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL, 0.0f));
    TEST_ASSERT_EQUAL_UINT64(seq_before_same + 1u, a->voice_seq);
    TEST_ASSERT_EQUAL_INT(AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL, a->voices[launch_slot].kind);
    TEST_ASSERT_FALSE(a->voices[launch_slot].releasing);
    TEST_ASSERT_TRUE(a->enemy_launch_next_sample[PROJ_FIREBALL] > a->samples_rendered);
    TEST_ASSERT_EQUAL_UINT64(0u, a->enemy_launch_next_sample[PROJ_ARROW]);
    for (int i = 0; i < AUDIO_MAX_VOICES - 1; ++i) {
        TEST_ASSERT_EQUAL_UINT64(legacy_seqs[i], a->voices[i].birth_seq);
    }
    TEST_ASSERT_TRUE(audio_validate_finite(a));

    free(a);
}

static void test_audio_brush_silences_cleanly_on_shrine_break_and_game_over(void)
{
    GameState *g = game_create(NULL);
    AudioState *a = calloc(1, sizeof *a);
    int16_t tick_pcm[AUDIO_SAMPLES_PER_TICK];
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_NOT_NULL(a);

    game_debug_start_wave(g, 0);
    g->internal.spawn_cd = 999.0f;
    g->shrines[0].hp = 1;
    g->shrines[0].invuln_t = 0.0f;

    audio_init(a, UINT64_C(141));
    audio_set_volumes(a, 100, 0, 100);
    audio_set_external_bgm(a, true);

    /* Paint steadily during RUN_PHASE_PLAYING so brush loop builds full energy. */
    double active_rms = 0.0;
    for (int t = 0; t < 16; ++t) {
        const float px = 220.0f + (float)t * 14.0f;
        const BrushInput in = {
            .mx = px + 14.0f, .my = 220.0f, .pmx = px, .pmy = 220.0f, .paint = true};
        game_step(g, &in, NULL);
        audio_consume_events(a, g);
        audio_render(a, tick_pcm, AUDIO_SAMPLES_PER_TICK);
        if (t >= 10) {
            active_rms += rms_of(tick_pcm, AUDIO_SAMPLES_PER_TICK) / 6.0;
        }
    }
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_PLAYING, g->phase);
    TEST_ASSERT_TRUE(a->brush_active);
    TEST_ASSERT_TRUE(active_rms > 80.0);

    /* Spawn an incoming projectile right on the shrine so it lands a fatal hit while the player is
     * actively painting across the transition into RUN_PHASE_SHRINE_BREAK -> RUN_PHASE_GAME_OVER.
     */
    (void)game_debug_spawn_projectile(g, PROJ_ARROW, g->shrines[0].x, g->shrines[0].y, 0.0f, 0.0f);
    const BrushInput held = {
        .mx = 500.0f, .my = 220.0f, .pmx = 486.0f, .pmy = 220.0f, .paint = true};
    game_step(g, &held, NULL);
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_SHRINE_BREAK, g->phase);
    TEST_ASSERT_FALSE(g->player.painting);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, g->player.stroke_speed);
    audio_consume_events(a, g);
    audio_render(a, tick_pcm, AUDIO_SAMPLES_PER_TICK);
    TEST_ASSERT_FALSE(a->brush_active);

    /* Keep holding paint through Shrine Break into Game Over and verify brush stays silent while
     * the game-over voice decays completely to silence. */
    for (int t = 0; t < 180; ++t) {
        game_step(g, &held, NULL);
        TEST_ASSERT_FALSE(g->player.painting);
        TEST_ASSERT_EQUAL_FLOAT(0.0f, g->player.stroke_speed);
        audio_consume_events(a, g);
        audio_render(a, tick_pcm, AUDIO_SAMPLES_PER_TICK);
        TEST_ASSERT_FALSE(a->brush_active);
    }
    TEST_ASSERT_EQUAL_INT(RUN_PHASE_GAME_OVER, g->phase);
    const double tail_rms = rms_of(tick_pcm, AUDIO_SAMPLES_PER_TICK);
    TEST_ASSERT_TRUE(tail_rms < 12.0);

    /* Defense-in-depth: even if player.painting is manually forced true outside RUN_PHASE_PLAYING,
     * audio_consume_events treats non-playing phases (Game Over & Victory) as brush-inactive. */
    const RunPhase end_phases[2] = {RUN_PHASE_GAME_OVER, RUN_PHASE_VICTORY};
    for (int p = 0; p < 2; ++p) {
        g->phase = end_phases[p];
        g->event_count = 0;
        g->player.painting = true;
        g->player.stroke_speed = 900.0f;
        for (int t = 0; t < 12; ++t) {
            audio_consume_events(a, g);
            audio_render(a, tick_pcm, AUDIO_SAMPLES_PER_TICK);
            TEST_ASSERT_FALSE(a->brush_active);
            TEST_ASSERT_EQUAL_FLOAT(0.0f, a->brush_target);
            TEST_ASSERT_EQUAL_FLOAT(0.0f, a->brush_speed);
        }
        TEST_ASSERT_TRUE(rms_of(tick_pcm, AUDIO_SAMPLES_PER_TICK) < 12.0);
    }

    TEST_ASSERT_TRUE(audio_validate_finite(a));
    free(a);
    game_destroy(g);
}

/* Renders 1.5 s after the given events, one event per tick, and returns the peak. */
static int32_t peak_after_events(const GameEvent *evs, int32_t n, AudioState *a)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    g->phase = RUN_PHASE_PLAYING;
    audio_init(a, UINT64_C(7));
    audio_set_external_bgm_mask(a, 0x1eu);
    audio_set_external_bgm(a, true);
    int32_t peak = 0;
    for (int32_t t = 0; t < 90; ++t) {
        g->event_count = 0;
        if (t < n) {
            g->events[0] = evs[t];
            g->event_count = 1;
        }
        int16_t pcm[AUDIO_SAMPLES_PER_TICK];
        audio_consume_events(a, g);
        audio_render(a, pcm, AUDIO_SAMPLES_PER_TICK);
        for (int32_t k = 0; k < AUDIO_SAMPLES_PER_TICK; ++k) {
            peak = abs(pcm[k]) > peak ? abs(pcm[k]) : peak;
        }
    }
    game_destroy(g);
    return peak;
}

static void test_every_overhaul_event_is_audible(void)
{
    static const struct {
        GameEventType type;
        int32_t first, last;
    } k_cases[] = {
        {EV_ENSO, 1, 8},
        {EV_BLAST, 110, 110},
        {EV_ENEMY_GUARD, ENEMY_DARUMA, ENEMY_NURIKABE},
        {EV_LAYER_POP, 0, 2},
        {EV_TREASURE, TREASURE_EV_APPEAR, TREASURE_EV_ESCAPED},
        {EV_TORII_BLESS, 0, 0},
        {EV_SHISHIODOSHI, 0, 0},
        {EV_PILLAR_TRINITY, GIMMICK_ELEM_FIRE, GIMMICK_ELEM_STORM},
        {EV_FORMATION, FORMATION_NONE + 1, FORMATION_COUNT - 1},
        {EV_OMEN_PICK, 0, OMEN_COUNT - 1},
        {EV_OUGI, 0, OUGI_COUNT - 1},
        {EV_WALL, WALL_EV_TELEGRAPH, WALL_EV_RISE},
        {EV_WALL, WALL_EV_CRUMBLE, WALL_EV_CRUMBLE},
    };
    AudioState *a = calloc(1, sizeof *a);
    TEST_ASSERT_NOT_NULL(a);
    for (size_t c = 0; c < sizeof k_cases / sizeof k_cases[0]; ++c) {
        for (int32_t v = k_cases[c].first; v <= k_cases[c].last; ++v) {
            const GameEvent ev = {.type = k_cases[c].type, .value = v};
            TEST_ASSERT_GREATER_THAN_INT32(1500, peak_after_events(&ev, 1, a));
        }
    }
    free(a);
}

static float loudest_bell_ratio(const AudioState *a)
{
    float ratio = 0.0f;
    for (int32_t i = 0; i < AUDIO_MAX_VOICES; ++i) {
        const AudioVoice *v = &a->voices[i];
        if (v->active && v->kind == AUDIO_VOICE_WARD_BELL && v->param > ratio) {
            ratio = v->param;
        }
    }
    return ratio;
}

static void test_back_to_back_just_deflects_climb_and_a_crowded_tick_plays_once(void)
{
    AudioState *a = calloc(1, sizeof *a);
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(g);
    g->phase = RUN_PHASE_PLAYING;
    audio_init(a, UINT64_C(7));
    int16_t pcm[AUDIO_SAMPLES_PER_TICK];
    float prev = 0.0f;
    for (int32_t shot = 0; shot < 4; ++shot) {
        for (int32_t t = 0; t < 30; ++t) {
            g->event_count = 0;
            for (int32_t k = 0; t == 0 && k < 12; ++k) {
                g->events[g->event_count++] =
                    (GameEvent){.type = EV_DEFLECT, .flags = EVF_DEFLECT_JUST};
            }
            audio_consume_events(a, g);
            audio_render(a, pcm, AUDIO_SAMPLES_PER_TICK);
            if (t == 1) {
                int32_t clappers = 0;
                for (int32_t i = 0; i < AUDIO_MAX_VOICES; ++i) {
                    clappers +=
                        a->voices[i].active && a->voices[i].kind == AUDIO_VOICE_DEFLECT_BAMBOO ? 1
                                                                                               : 0;
                }
                TEST_ASSERT_EQUAL_INT32(1, clappers);
                TEST_ASSERT_TRUE(loudest_bell_ratio(a) > prev);
                prev = loudest_bell_ratio(a);
            }
        }
    }
    game_destroy(g);
    free(a);
}

static const AudioVoice *find_clip(const AudioState *a, AudioSampleId clip)
{
    for (int i = 0; i < a->voice_high_water; ++i) {
        const AudioVoice *v = &a->voices[i];
        if (v->active && v->kind == AUDIO_VOICE_SAMPLE && v->clip == clip) {
            return v;
        }
    }
    return NULL;
}

static int16_t *test_bank(AudioState *a)
{
    int16_t *pcm = calloc(AUDIO_BANK_FRAMES, sizeof *pcm);
    TEST_ASSERT_NOT_NULL(pcm);
    for (int i = 0; i < SFX_COUNT; ++i) {
        const AudioClip c = k_audio_clips[i];
        TEST_ASSERT_TRUE(c.offset < AUDIO_BANK_FRAMES && c.frames > 256u &&
                         c.frames <= AUDIO_BANK_FRAMES - c.offset);
        TEST_ASSERT_TRUE(c.takes > 0 && c.frames >= 1024);
        for (unsigned t = 0; t < c.takes; ++t) {
            const size_t start = c.offset + t * (c.frames + AUDIO_BANK_GAP);
            TEST_ASSERT_TRUE(start + c.frames <= AUDIO_BANK_FRAMES);
            TEST_ASSERT_TRUE(i + 1 == SFX_COUNT || start + c.frames <= k_audio_clips[i + 1].offset);
            for (unsigned j = 0; j < 256u; ++j) {
                pcm[start + j] = j < 128u ? 22000 : -22000;
            }
        }
    }
    audio_init(a, 42);
    audio_set_external_bgm(a, true);
    audio_set_external_bgm_mask(a, 0x1eu);
    TEST_ASSERT_TRUE(audio_set_sample_bank(a, pcm, AUDIO_BANK_FRAMES));
    return pcm;
}

static void test_bank_takes_change_only_when_admitted(void)
{
    AudioState a;
    int16_t *pcm = test_bank(&a);
    const AudioSampleId frequent[] = {
        SFX_BRUSH,  SFX_DEFLECT, SFX_JUST_D,  SFX_KILL,   SFX_ORB_LOW, SFX_ORB_HIGH, SFX_SLAM,
        SFX_GALE,   SFX_CYCLONE, SFX_REVERSE, SFX_SHRINE, SFX_ARROW,   SFX_FIREBALL, SFX_STORM_ORB,
        SFX_SICKLE, SFX_BOUNCE,  SFX_OFUDA,   SFX_ZAP,    SFX_THUNDER, SFX_CLICK,
    };
    for (size_t i = 0; i < sizeof frequent / sizeof frequent[0]; ++i) {
        const AudioSampleId id = frequent[i];
        const AudioClip clip = k_audio_clips[id];
        TEST_ASSERT_TRUE(clip.takes >= 3);
        int last = -1;
        for (int j = 0; j < 8; ++j) {
            audio_sample_spawn(&a, id, a.samples_rendered + 8, 1, 1);
            TEST_ASSERT_EQUAL_INT(last + 1, a.last_take[id]);
            render_silence(&a, 9);
            const AudioVoice *v = find_clip(&a, id);
            TEST_ASSERT_NOT_NULL(v);
            TEST_ASSERT_TRUE(v->take < clip.takes && v->take != last);
            last = v->take;
            if (id == SFX_ARROW) {
                const uint64_t rng = a.take_rng;
                audio_sample_spawn(&a, id, a.samples_rendered, 1, 1);
                TEST_ASSERT_EQUAL_UINT64(rng, a.take_rng);
                TEST_ASSERT_EQUAL_INT(1, count_active_kind(&a, AUDIO_VOICE_SAMPLE));
            }
            render_silence(&a, AUDIO_SAMPLE_RATE + clip.frames);
        }
    }
    audio_set_sample_bank(&a, NULL, 0);
    free(pcm);
}

static void test_bank_rejects_a_silent_take_and_falls_back(void)
{
    AudioState a;
    int16_t *pcm = test_bank(&a);
    const AudioClip clip = k_audio_clips[SFX_SHRINE];
    memset(pcm + clip.offset + clip.frames + AUDIO_BANK_GAP, 0, clip.frames * sizeof *pcm);
    TEST_ASSERT_FALSE(audio_set_sample_bank(&a, pcm, AUDIO_BANK_FRAMES));
    free(pcm);
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    g->phase = RUN_PHASE_PLAYING;
    g->event_count = 1;
    g->events[0] = (GameEvent){.type = EV_SHRINE_HIT};
    audio_consume_events(&a, g);
    TEST_ASSERT_EQUAL_INT(1, count_active_kind(&a, AUDIO_VOICE_SHRINE_GONG));
    TEST_ASSERT_EQUAL_INT(0, count_active_kind(&a, AUDIO_VOICE_SAMPLE));
    game_destroy(g);
}

static void test_bank_routes_projectiles_telegraphs_and_brush(void)
{
    AudioState a;
    int16_t *pcm = test_bank(&a);
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    g->phase = RUN_PHASE_PLAYING;
    g->player.painting = true;
    g->player.stroke_speed = 900;
    g->event_count = AUDIO_ENEMY_LAUNCH_COUNT * 2;
    for (int i = 0; i < g->event_count; ++i) {
        g->events[i] = (GameEvent){.type = EV_ENEMY_FIRE, .value = i / 2};
    }
    audio_consume_events(&a, g);
    for (int i = 0; i < AUDIO_ENEMY_LAUNCH_COUNT; ++i) {
        TEST_ASSERT_NOT_NULL(find_clip(&a, (AudioSampleId)(SFX_ARROW + i)));
        TEST_ASSERT_TRUE(a.enemy_launch_next_sample[i] > 0);
    }
    TEST_ASSERT_EQUAL_INT(AUDIO_ENEMY_LAUNCH_COUNT, count_active_kind(&a, AUDIO_VOICE_SAMPLE));
    render_silence(&a, AUDIO_SAMPLES_PER_TICK);
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_BRUSH));
    const unsigned take = a.last_take[SFX_BRUSH];
    g->event_count = 2;
    for (int i = 1; i < BOSS_CUE_COUNT; ++i) {
        g->events[0] = (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = i};
        g->events[1] = g->events[0];
        const uint64_t seq = a.voice_seq;
        audio_consume_events(&a, g);
        TEST_ASSERT_EQUAL_UINT64(seq + 1, a.voice_seq);
        TEST_ASSERT_NOT_NULL(find_clip(&a, (AudioSampleId)(SFX_TENGU_FIRE + i - 1)));
        render_silence(&a, AUDIO_SAMPLES_PER_TICK);
        TEST_ASSERT_TRUE(a.cues.attenuation > .5f);
    }
    TEST_ASSERT_EQUAL_UINT(take, a.last_take[SFX_BRUSH]);
    TEST_ASSERT_NULL(find_clip(&a, SFX_BRUSH));
    render_silence(&a, AUDIO_SAMPLE_RATE);
    TEST_ASSERT_EQUAL_FLOAT(0, a.cues.attenuation);
    TEST_ASSERT_TRUE(audio_validate_finite(&a));
    game_destroy(g);
    audio_set_sample_bank(&a, NULL, 0);
    free(pcm);
}

static void test_bank_plays_distinct_contacts_and_detaches_pending_audio(void)
{
    AudioState a;
    int16_t *pcm = test_bank(&a);
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    g->phase = RUN_PHASE_PLAYING;
    g->event_count = 4;
    g->events[0] = (GameEvent){.type = EV_DEFLECT};
    g->events[1] = (GameEvent){.type = EV_DEFLECT, .flags = EVF_DEFLECT_JUST};
    g->events[2] = g->events[1];
    g->events[3] = (GameEvent){.type = EV_ENEMY_GUARD, .value = ENEMY_MIRROR};
    audio_consume_events(&a, g);
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_DEFLECT));
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_JUST_D));
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_MIRROR));
    TEST_ASSERT_EQUAL_INT(3, count_active_kind(&a, AUDIO_VOICE_SAMPLE));
    TEST_ASSERT_EQUAL_INT(0, count_active_kind(&a, AUDIO_VOICE_DEFLECT_BAMBOO));
    int16_t out[AUDIO_SAMPLES_PER_TICK];
    audio_render(&a, out, AUDIO_SAMPLES_PER_TICK);
    TEST_ASSERT_GREATER_THAN(1000, peak_abs(out, 220));
    TEST_ASSERT_LESS_OR_EQUAL(17040, peak_abs(out, AUDIO_SAMPLES_PER_TICK));
    g->event_count = 1;
    g->events[0] = g->events[1];
    audio_consume_events(&a, g);
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_JUST_G));
    g->events[0] = (GameEvent){.type = EV_ENSO, .value = 6};
    audio_consume_events(&a, g);
    TEST_ASSERT_EQUAL_INT(1, a.pending_count);
    TEST_ASSERT_FALSE(audio_set_sample_bank(&a, pcm, AUDIO_BANK_FRAMES - 1u));
    free(pcm);
    render_silence(&a, 3u * AUDIO_SAMPLES_PER_TICK);
    TEST_ASSERT_EQUAL_INT(0, count_active_kind(&a, AUDIO_VOICE_SAMPLE));
    audio_consume_events(&a, g);
    TEST_ASSERT_GREATER_THAN(0, count_active_kind(&a, AUDIO_VOICE_KILL_TAIKO));
    TEST_ASSERT_TRUE(audio_validate_finite(&a));
    game_destroy(g);
}

static void test_bank_alerts_survive_a_full_mix_and_duck_for_300ms(void)
{
    AudioState a;
    int16_t *pcm = test_bank(&a);
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    g->phase = RUN_PHASE_PLAYING;
    for (int i = 0; i < AUDIO_MAX_VOICES; i++) {
        audio_voice_spawn(&a, AUDIO_VOICE_CYCLONE_SWIRL, 0, 145, 0);
    }
    g->event_count = 4;
    g->events[3] = (GameEvent){.type = EV_DEFLECT, .flags = EVF_DEFLECT_JUST};
    g->events[0] = (GameEvent){.type = EV_SHRINE_HIT};
    g->events[1] = (GameEvent){.type = EV_BOSS_TELEGRAPH, .value = BOSS_CUE_RYU_COIL};
    g->events[2] = (GameEvent){.type = EV_FORMATION, .value = FORMATION_ARROW_WALL};
    audio_consume_events(&a, g);
    const uint64_t last_event = a.voice_seq;
    for (int i = 0; i < 80; i++) {
        audio_sample_spawn(&a, (AudioSampleId)(i % SFX_COUNT), 0, 1, 1);
    }
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_JUST_D));
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_SHRINE));
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_RYU_COIL));
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_FORMATION_ARROWS));
    TEST_ASSERT_TRUE(find_clip(&a, SFX_SHRINE)->birth_seq <= last_event);
    TEST_ASSERT_TRUE(find_clip(&a, SFX_JUST_D)->birth_seq <= last_event);
    TEST_ASSERT_TRUE(find_clip(&a, SFX_FORMATION_ARROWS)->birth_seq <= last_event);
    render_silence(&a, 13229);
    TEST_ASSERT_FLOAT_WITHIN(.0001f, .7079458f, audio_music_gain(&a));
    render_silence(&a, 1);
    TEST_ASSERT_EQUAL_FLOAT(1, audio_music_gain(&a));
    audio_trigger_ui_cue(&a, AUDIO_UI_GOAL);
    audio_set_lobby_mode(&a, true);
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_GOAL));
    audio_trigger_ui_cue(&a, AUDIO_UI_SCROLL);
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_SCROLL));
    audio_set_sample_bank(&a, NULL, 0);
    free(pcm);
    game_destroy(g);
}

static void test_bank_pulse_follows_both_music_cursors_and_fades(void)
{
    AudioState a;
    int16_t *pcm = test_bank(&a);
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    g->phase = RUN_PHASE_PLAYING;
    for (int boss = 0; boss < 2; ++boss) {
        const BgmTrack track = boss ? BGM_BOSS : BGM_BATTLE;
        const int half = boss ? 9800 : 11025;
        audio_set_lobby_mode(&a, false);
        g->run.wave_index = boss ? GAME_BOSS_WAVE_INDEX : 0;
        g->run.chain = 16;
        audio_consume_events(&a, g);
        audio_set_bgm_position(&a, track, NAN);
        render_silence(&a, AUDIO_SAMPLE_RATE);
        TEST_ASSERT_NULL(find_clip(&a, SFX_OFFBEAT));
        audio_set_bgm_position(&a, track, (float)(half - 400) / AUDIO_SAMPLE_RATE);
        render_silence(&a, 400);
        TEST_ASSERT_NULL(find_clip(&a, SFX_OFFBEAT));
        render_silence(&a, 1);
        TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_OFFBEAT));
        TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_PULSE_KANE));
        g->run.chain = 0;
        for (int t = 0; t < 120; t++) {
            audio_consume_events(&a, g);
            render_silence(&a, AUDIO_SAMPLES_PER_TICK);
            if (t == 59) {
                TEST_ASSERT_FLOAT_WITHIN(.001f, .5f, a.cues.drum);
            }
        }
        audio_set_bgm_position(&a, track, (float)half / AUDIO_SAMPLE_RATE);
        render_silence(&a, 1);
        TEST_ASSERT_NULL(find_clip(&a, SFX_OFFBEAT));
    }
    audio_set_sample_bank(&a, NULL, 0);
    free(pcm);
    game_destroy(g);
}

static void test_bank_fuse_stops_when_extinguished_and_heartbeat_tracks_live_shrine(void)
{
    AudioState a;
    int16_t *pcm = test_bank(&a);
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    g->phase = RUN_PHASE_PLAYING;
    g->shrines[0].hp = 2;
    const EntityId id = game_debug_spawn_enemy(g, ENEMY_HOROKU, 300, 250);
    EnemyComp *bomb = game_enemy_mut(g, id);
    TEST_ASSERT_NOT_NULL(bomb);
    bomb->windup = .05f;
    audio_consume_events(&a, g);
    render_silence(&a, 735);
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_FUSE));
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_HEARTBEAT));
    const float slow = find_clip(&a, SFX_FUSE)->freq;
    const uint64_t first = a.cues.next_fuse;
    TEST_ASSERT_EQUAL_UINT64(52920, a.cues.next_heartbeat);
    bomb->windup = 1;
    render_silence(&a, first - 735);
    audio_consume_events(&a, g);
    render_silence(&a, 1);
    TEST_ASSERT_NOT_NULL(find_clip(&a, SFX_FUSE));
    TEST_ASSERT_TRUE(find_clip(&a, SFX_FUSE)->freq > slow);
    TEST_ASSERT_TRUE(a.cues.next_fuse - first < first);
    bomb->windup = 0;
    for (int t = 0; t < 22; t++) {
        audio_consume_events(&a, g);
        render_silence(&a, AUDIO_SAMPLES_PER_TICK);
    }
    TEST_ASSERT_NULL(find_clip(&a, SFX_FUSE));
    TEST_ASSERT_FLOAT_WITHIN(.0001f, .7943282f, audio_music_gain(&a));
    g->shrines[0].hp = 3;
    audio_consume_events(&a, g);
    render_silence(&a, AUDIO_SAMPLES_PER_TICK);
    TEST_ASSERT_EQUAL_FLOAT(1, audio_music_gain(&a));
    TEST_ASSERT_EQUAL_UINT64(0, a.cues.next_heartbeat);
    audio_set_sample_bank(&a, NULL, 0);
    free(pcm);
    game_destroy(g);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_audio_initial_state);
    RUN_TEST(test_bank_takes_change_only_when_admitted);
    RUN_TEST(test_bank_rejects_a_silent_take_and_falls_back);
    RUN_TEST(test_bank_routes_projectiles_telegraphs_and_brush);
    RUN_TEST(test_bank_plays_distinct_contacts_and_detaches_pending_audio);
    RUN_TEST(test_bank_alerts_survive_a_full_mix_and_duck_for_300ms);
    RUN_TEST(test_bank_pulse_follows_both_music_cursors_and_fades);
    RUN_TEST(test_bank_fuse_stops_when_extinguished_and_heartbeat_tracks_live_shrine);
    RUN_TEST(test_audio_se_events_audible);
    RUN_TEST(test_audio_lobby_external_pause_and_stamp);
    RUN_TEST(test_audio_heavy_load);
    RUN_TEST(test_audio_bgm_tracks);
    RUN_TEST(test_audio_volumes);
    RUN_TEST(test_audio_determinism);
    RUN_TEST(test_audio_ticks_keep_subtick_offsets_after_renderer_runs_ahead);
    RUN_TEST(test_audio_lobby_entry_drops_stale_combat_state);
    RUN_TEST(test_audio_spam_never_steals_milestone_voices);
    RUN_TEST(test_audio_thunderburst_retriggers_no_faster_than_024s_and_reactions_cap_at_two);
    RUN_TEST(test_audio_thunderburst_chain_softens_then_recovers_after_075s_quiet);
    RUN_TEST(test_audio_thunderburst_never_steals_skill_or_milestone_voices);
    RUN_TEST(test_audio_storm_zap_hops_in_one_tick_share_one_voice_until_012s);
    RUN_TEST(test_audio_reaction_limits_match_per_tick_and_batched_and_reset_in_lobby);
    RUN_TEST(test_audio_chained_thunderburst_renders_quieter_than_a_fresh_one);
    RUN_TEST(test_audio_batched_storm_zap_flood_still_queues_a_wave_clear);
    RUN_TEST(test_audio_brush_scrape_differs_per_brush_and_state);
    RUN_TEST(test_audio_pause_ducks_procedural_bgm);
    RUN_TEST(test_audio_ui_cues_are_audible);
    RUN_TEST(test_audio_batched_same_kind_voices_match_per_tick);
    RUN_TEST(test_audio_scene_change_drops_unplayed_combat_voice_but_keeps_ui);
    RUN_TEST(test_audio_skill_voices_reflect_dry_and_surge);
    RUN_TEST(test_audio_brush_rides_through_a_still_tick_while_held);
    RUN_TEST(test_audio_brush_releases_from_the_first_sample_after_a_lift);
    RUN_TEST(test_audio_fast_stroke_from_silence_reaches_full_level_by_its_second_tick);
    RUN_TEST(test_audio_brush_loops_shape_the_stroke_and_fall_back_cleanly);
    RUN_TEST(test_audio_skill_voices_blend_attached_loops);
    RUN_TEST(test_audio_gale_and_cyclone_reach_full_voice_within_20ms_past_a_swish_lead_in);
    RUN_TEST(test_audio_swish_onset_ignores_early_spike_and_late_loud_tail);
    RUN_TEST(test_audio_realtime_mode_caps_queued_lead_at_two_ticks_offline_keeps_full_batch);
    RUN_TEST(test_a_phrase_waiting_to_finish_never_holds_back_the_next_sound);
    RUN_TEST(test_a_late_frame_moves_a_phrase_without_squashing_it);
    RUN_TEST(test_audio_realtime_catchup_preserves_brush_onset_at_unaligned_clock);
    RUN_TEST(test_audio_realtime_stale_brush_releases_when_producer_stalls);
    RUN_TEST(test_audio_external_bgm_mask_suppresses_lobby_fallback);
    RUN_TEST(test_audio_pcm_read_stays_between_its_central_samples);
    RUN_TEST(test_audio_grain_setup_bounds_huge_and_invalid_windows);
    RUN_TEST(test_audio_grain_step_survives_non_finite_and_out_of_range_state);
    RUN_TEST(test_audio_validator_rejects_non_finite_queued_ticks_and_voices);
    RUN_TEST(test_audio_quick_pause_and_resume_never_replays_a_queued_stroke);
    RUN_TEST(test_audio_procedural_bgm_crossfade_preserves_outgoing_melody);
    RUN_TEST(test_audio_external_bgm_headroom_prevents_live_clipping);
    RUN_TEST(test_audio_mixed_procedural_to_external_crossfade_fades_out_smoothly);
    RUN_TEST(test_audio_procedural_bgm_rapid_mid_fade_switch_preserves_outgoing_gain);
    RUN_TEST(test_audio_precomputed_brush_hp_coeffs_match_direct_svf);
    RUN_TEST(test_audio_voice_high_water_tracks_lifetime);
    RUN_TEST(test_audio_boss_break_and_ward_voices);
    RUN_TEST(test_audio_ccw_cyclone_differs_cleanly_while_cw_stays_bit_identical);
    RUN_TEST(test_audio_acoustic_events_and_ui_variants_have_prompt_finite_tails);
    RUN_TEST(test_audio_bamboo_and_pickup_ring_at_fixed_acoustic_modes);
    RUN_TEST(test_audio_enemy_launch_gap_cap_and_invalid_event_values);
    RUN_TEST(test_audio_enemy_cues_protect_active_and_pending_milestones);
    RUN_TEST(test_audio_enemy_limits_are_sample_clocked_and_reset_with_scene);
    RUN_TEST(test_audio_acoustic_state_and_bad_tuning_are_finite);
    RUN_TEST(test_audio_enemy_mix_stays_below_feedback_and_external_headroom);
    RUN_TEST(test_audio_string_phrase_scene_release_during_prefade_is_smooth);
    RUN_TEST(test_audio_launch_eviction_requires_other_launch_family);
    RUN_TEST(test_audio_brush_silences_cleanly_on_shrine_break_and_game_over);
    RUN_TEST(test_every_overhaul_event_is_audible);
    RUN_TEST(test_back_to_back_just_deflects_climb_and_a_crowded_tick_plays_once);
    return UNITY_END();
}
