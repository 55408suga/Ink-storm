#include "audio.h"

#include "core.h"
#include "event_cues.h"
#include "game.h"
#include "sample_cues.h"
#include "synth_voices.h"

#include <math.h>
#include <string.h>

static uint8_t clamp_vol(uint8_t v) { return v > 100 ? 100 : v; }

static BgmTrack desired_bgm_for_game(const GameState *g)
{
    switch (g->phase) {
    case RUN_PHASE_ACT_TRANSITION:
    case RUN_PHASE_REWARD:
        return BGM_BATTLE;
    case RUN_PHASE_PLAYING:
    case RUN_PHASE_WAVE_AFTERMATH:
        return g->run.wave_index == GAME_BOSS_WAVE_INDEX ? BGM_BOSS : BGM_BATTLE;
    case RUN_PHASE_VICTORY:
        return BGM_VICTORY;
    case RUN_PHASE_SHRINE_BREAK:
    case RUN_PHASE_GAME_OVER:
    default:
        return BGM_NONE;
    }
}

void audio_init(AudioState *audio, uint64_t seed)
{
    if (audio == NULL) {
        return;
    }
    memset(audio, 0, sizeof *audio);
    audio->rng = seed ^ UINT64_C(0x51a79d3319b4c2d1);
    if (audio->rng == 0) {
        audio->rng = 1;
    }
    audio->master_vol = 80;
    audio->bgm_vol = 70;
    audio->se_vol = 85;
    audio->bgm = BGM_NONE;
    audio->active_bgm = BGM_NONE;
    audio->prev_bgm = BGM_NONE;
    audio->xfade_t = 1.0f;
    audio->bgm_prev_start_gain = 0.0f;
    audio->bgm_duck = 1.0f;
    audio->ambience_rng = seed ^ UINT64_C(0x0bd1f675c473a91f);
    audio->take_rng = seed ^ UINT64_C(0x75dd751fdd2031ae);
    audio->cue_rng = seed ^ UINT64_C(0x50d0f2e99ab6c341);
    audio->brush_rng = seed ^ UINT64_C(0x8f1bbcdcca62c1d6);
    audio_brush_init_coeffs(audio);
    audio_brush_reset_dsp(audio);
}

/* Scene changes drop queued combat state and fade (rather than cut) voices still ringing, so a
 * run's last gong or scrape never bleeds into the Lobby or into the next run. */
static void reset_session_audio(AudioState *audio)
{
    audio->state_q_head = 0;
    audio->state_q_count = 0;
    audio->pending_head = 0;
    audio->pending_count = 0;
    audio->next_tick_sample = audio->samples_rendered;
    audio->brush_target = 0.0f;
    audio->brush_active = false;
    audio->brush_speed = 0.0f;
    audio->brush_hold = 0u;
    audio->brush_fast_release = true;
    audio->cues = (AudioCueState){0};
    audio->just_until_sample = 0;
    audio->orb_until_sample = 0;
    audio->thunderburst_next_sample = 0;
    audio->thunderburst_chain_until = 0;
    audio->thunderburst_chain = 0;
    audio->storm_zap_next_sample = 0;
    memset(audio->enemy_launch_next_sample, 0, sizeof audio->enemy_launch_next_sample);
    int32_t last_active = -1;
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        AudioVoice *v = &audio->voices[i];
        if (!v->active) {
            continue;
        }
        if (v->ui) {
            last_active = i;
            continue;
        }
        if (v->age == 0u) {
            v->active = false;
        } else {
            v->releasing = true;
            last_active = i;
        }
    }
    audio->voice_high_water = last_active + 1;
}

void audio_set_volumes(AudioState *audio, uint8_t master, uint8_t bgm, uint8_t se)
{
    if (audio == NULL) {
        return;
    }
    audio->master_vol = clamp_vol(master);
    audio->bgm_vol = clamp_vol(bgm);
    audio->se_vol = clamp_vol(se);
}

void audio_set_lobby_mode(AudioState *audio, bool lobby)
{
    if (audio == NULL) {
        return;
    }
    reset_session_audio(audio);
    audio->lobby_mode = lobby;
    if (lobby) {
        audio->bgm = BGM_LOBBY;
        audio->has_consumed = true;
        audio->brush_target = 0.0f;
        audio->wind_target = 0.14f;
        audio_bgm_apply_track(audio, BGM_LOBBY);
    }
}

void audio_set_external_bgm(AudioState *audio, bool external_active)
{
    if (audio == NULL) {
        return;
    }
    audio->external_bgm = external_active;
}

void audio_set_external_bgm_mask(AudioState *audio, uint32_t track_mask)
{
    if (audio == NULL) {
        return;
    }
    audio->external_bgm_mask = track_mask;
}

void audio_set_realtime_mode(AudioState *audio, bool realtime)
{
    if (audio == NULL) {
        return;
    }
    audio->realtime_mode = realtime;
    audio->last_state_sample = audio->samples_rendered;
}

void audio_set_paused(AudioState *audio, bool paused)
{
    if (audio == NULL) {
        return;
    }
    audio->paused = paused;
    if (!paused) {
        return;
    }
    audio->brush_target = 0.0f;
    audio->brush_active = false;
    audio->brush_hold = 0u;
    /* A resume can land before the stream drains these snapshots; left intact, they would replay
     * the pre-pause stroke and its hold would then keep it alive. */
    for (int32_t i = 0; i < audio->state_q_count; ++i) {
        AudioTickState *st = &audio->state_q[(audio->state_q_head + i) % AUDIO_STATE_QUEUE_CAP];
        st->brush_active = false;
        st->brush_target = 0.0f;
        st->brush_speed = 0.0f;
    }
}

/* Encoded loops can carry digital silence (e.g. padding to a round length); grains or one-shot
 * reads landing there would drop the brush out, so only the audible span is kept. A span too
 * short to hold a grain counts as no loop at all. */
static bool near_silent(int16_t s) { return s >= -16 && s <= 16; }

static size_t first_audible(const int16_t *pcm, size_t len)
{
    for (size_t i = 0u; i < len; ++i) {
        if (!near_silent(pcm[i])) {
            return i;
        }
    }
    return len;
}

static size_t end_of_audible(const int16_t *pcm, size_t len)
{
    for (size_t i = len; i > 0u; --i) {
        if (!near_silent(pcm[i - 1u])) {
            return i;
        }
    }
    return 0u;
}

static void audible_span(const int16_t *pcm, size_t len, const int16_t **out_pcm, size_t *out_len)
{
    enum { MIN_SPAN = 1024 };
    *out_pcm = NULL;
    *out_len = 0u;
    if (pcm == NULL) {
        return;
    }
    const size_t begin = first_audible(pcm, len);
    const size_t end = end_of_audible(pcm, len);
    if (end > begin && end - begin >= (size_t)MIN_SPAN) {
        *out_pcm = pcm + begin;
        *out_len = end - begin;
    }
}

static int32_t abs_sample(int16_t s) { return s < 0 ? -(int32_t)s : (int32_t)s; }

static int64_t subblock_sum(const int16_t *pcm, size_t block_idx, size_t sub_len)
{
    int64_t sum = 0;
    const size_t base = block_idx * sub_len;
    for (size_t i = 0u; i < sub_len; ++i) {
        sum += (int64_t)abs_sample(pcm[base + i]);
    }
    return sum;
}

static int64_t sustained_block_level(const int16_t *pcm, size_t block_idx, size_t sub_len,
                                     size_t run_blocks)
{
    int64_t lo = subblock_sum(pcm, block_idx, sub_len);
    for (size_t k = 1u; k < run_blocks; ++k) {
        const int64_t v = subblock_sum(pcm, block_idx + k, sub_len);
        if (v < lo) {
            lo = v;
        }
    }
    return lo;
}

/* Find the first sustained rise within the clip's opening by taking the minimum energy across four
 * consecutive 16-sample sub-blocks (1.45 ms). An isolated spike of any amplitude hits at most one
 * sub-block so its minimum stays near zero, while a bounded prefix ignores louder late tails. */
static size_t attack_start(const int16_t *pcm, size_t len)
{
    enum {
        SUB = 16,
        RUN = 4,
        WIN = SUB * RUN,
        PRE_ROLL = 132,
        MIN_REMAINING = 1024,
        MAX_PREFIX = AUDIO_SAMPLE_RATE * 150 / 1000
    };
    if (pcm == NULL || len <= (size_t)(MIN_REMAINING + WIN)) {
        return 0u;
    }
    size_t search_end = len - (size_t)MIN_REMAINING;
    if (search_end > len / 2u) {
        search_end = len / 2u;
    }
    if (search_end > (size_t)MAX_PREFIX) {
        search_end = (size_t)MAX_PREFIX;
    }
    const size_t n_blocks = search_end / (size_t)SUB;
    if (n_blocks < (size_t)RUN) {
        return 0u;
    }

    const size_t n_runs = n_blocks - (size_t)RUN + 1u;
    int64_t peak_sus = 0;
    for (size_t b = 0u; b < n_runs; ++b) {
        const int64_t sus = sustained_block_level(pcm, b, (size_t)SUB, (size_t)RUN);
        if (sus > peak_sus) {
            peak_sus = sus;
        }
    }
    if (peak_sus <= 0) {
        return 0u;
    }

    const int64_t threshold = peak_sus / 4;
    for (size_t b = 0u; b < n_runs; ++b) {
        if (sustained_block_level(pcm, b, (size_t)SUB, (size_t)RUN) >= threshold) {
            if (b == 0u) {
                return 0u;
            }
            const size_t cross = (b + (size_t)RUN) * (size_t)SUB;
            return cross > (size_t)PRE_ROLL ? cross - (size_t)PRE_ROLL : 0u;
        }
    }
    return 0u;
}

void audio_set_brush_samples(AudioState *audio, const int16_t *flow_pcm, size_t flow_len,
                             const int16_t *swish_pcm, size_t swish_len)
{
    if (audio == NULL) {
        return;
    }
    audible_span(flow_pcm, flow_len, &audio->brush_flow_pcm, &audio->brush_flow_len);
    audible_span(swish_pcm, swish_len, &audio->brush_swish_pcm, &audio->brush_swish_len);
    audio->brush_swish_onset = attack_start(audio->brush_swish_pcm, audio->brush_swish_len);
    audio_brush_reset_dsp(audio);
}

void audio_trigger_ui_stamp(AudioState *audio)
{
    if (audio == NULL) {
        return;
    }
    if (audio->bank_pcm != NULL) {
        audio_sample_spawn(audio, SFX_STAMP, audio->samples_rendered, 1, 1);
    } else {
        audio_voice_spawn_ui(audio, AUDIO_VOICE_REWARD_PICK, 385.0f, 0.0f);
    }
}

void audio_trigger_ui_cue(AudioState *audio, AudioUiCue cue)
{
    if (audio == NULL) {
        return;
    }
    if (audio->bank_pcm != NULL) {
        const AudioSampleId clip = cue == AUDIO_UI_GOAL     ? SFX_GOAL
                                   : cue == AUDIO_UI_SCROLL ? SFX_SCROLL
                                   : cue == AUDIO_UI_DENY   ? SFX_DENIED
                                                            : SFX_CLICK;
        const float rate = cue == AUDIO_UI_BACK ? .8f : cue == AUDIO_UI_PREVIEW ? 1.21f : 1;
        audio_sample_spawn(audio, clip, audio->samples_rendered, rate, 1);
        return;
    }
    switch (cue) {
    case AUDIO_UI_GOAL:
    case AUDIO_UI_SCROLL:
        if (cue == AUDIO_UI_GOAL) {
            audio_trigger_ui_stamp(audio);
        } else {
            audio_voice_spawn_ui(audio, AUDIO_VOICE_REWARD_REROLL, 0, 0);
        }
        break;
    case AUDIO_UI_DENY:
        audio_voice_spawn_ui(audio, AUDIO_VOICE_SKILL_DENIED, 430.0f, 0.0f);
        break;
    case AUDIO_UI_BACK:
        audio_voice_spawn_ui(audio, AUDIO_VOICE_UI_CLICK, 605.0f, 0.0f);
        break;
    case AUDIO_UI_PREVIEW:
        audio_voice_spawn_ui(audio, AUDIO_VOICE_UI_CLICK, 930.0f, 1.0f);
        break;
    case AUDIO_UI_CLICK:
    default:
        audio_voice_spawn_ui(audio, AUDIO_VOICE_UI_CLICK, 815.0f, 0.0f);
        break;
    }
}

static void enqueue_tick_state(AudioState *audio, AudioTickState st)
{
    if (audio->state_q_count >= AUDIO_STATE_QUEUE_CAP) {
        audio->state_q_head = (audio->state_q_head + 1) % AUDIO_STATE_QUEUE_CAP;
        audio->state_q_count--;
    }
    const int tail = (audio->state_q_head + audio->state_q_count) % AUDIO_STATE_QUEUE_CAP;
    audio->state_q[tail] = st;
    audio->state_q_count++;
}

/* Redistribute queued realtime ticks evenly across [samples_rendered, limit) so a multi-tick
 * catch-up frame stays within the live lead budget without collapsing earlier brush snapshots or
 * stacking pending voices onto the same sample. */
static void compress_realtime_queue(AudioState *audio, uint64_t limit)
{
    const uint64_t now = audio->samples_rendered;
    const uint64_t span = limit > now ? limit - now : 0u;
    const int32_t m = audio->state_q_count;
    if (m <= 0) {
        return;
    }

    uint64_t old_t[AUDIO_STATE_QUEUE_CAP];
    uint64_t new_t[AUDIO_STATE_QUEUE_CAP];
    for (int32_t i = 0; i < m; ++i) {
        const int32_t idx = (audio->state_q_head + i) % AUDIO_STATE_QUEUE_CAP;
        old_t[i] = audio->state_q[idx].at_sample;
        uint64_t target = now + ((uint64_t)i * span) / (uint64_t)m;
        if (target > old_t[i]) {
            target = old_t[i];
        }
        new_t[i] = target;
        audio->state_q[idx].at_sample = new_t[i];
    }
    for (int32_t i = 0; i < audio->pending_count; ++i) {
        AudioPendingVoice *p = &audio->pending[(audio->pending_head + i) % AUDIO_PENDING_VOICE_CAP];
        if (p->start_sample <= old_t[0]) {
            p->start_sample = new_t[0];
        } else if (p->start_sample >= old_t[m - 1]) {
            /* The later notes of a phrase move with their tick: pulled onto it, the phrase would
             * sound as one chord. */
            p->start_sample -= old_t[m - 1] - new_t[m - 1];
        } else {
            int32_t slot = m - 1;
            for (int32_t k = 0; k < m; ++k) {
                if (old_t[k] >= p->start_sample) {
                    slot = k;
                    break;
                }
            }
            p->start_sample = new_t[slot];
        }
    }
}

/* Ticks are placed on a running cursor rather than consumed_ticks * 735: once the renderer has
 * run ahead (pause, scene change, slow frame) the fixed grid would pin every later tick to
 * samples_rendered and collapse multi-tick frames onto one sample. */
static uint64_t schedule_tick(AudioState *audio)
{
    audio->consumed_ticks++;
    uint64_t at_sample = audio->next_tick_sample >= audio->samples_rendered
                             ? audio->next_tick_sample
                             : audio->samples_rendered;
    if (audio->realtime_mode) {
        /* A live device clock drifts against the 60 Hz loop, and a 15-tick lead lets that drift
         * settle into a lasting quarter-second lag; cap lead relative to samples_rendered (not a
         * global grid) and compress overdue bursts cleanly into [samples_rendered, limit]. */
        const uint64_t max_lead = (uint64_t)AUDIO_SAMPLES_PER_TICK * 2u;
        const uint64_t limit = audio->samples_rendered + max_lead;
        if (at_sample > limit) {
            compress_realtime_queue(audio, limit);
            at_sample = limit;
        }
        audio->next_tick_sample = at_sample + (uint64_t)AUDIO_SAMPLES_PER_TICK;
        return at_sample;
    }

    const uint64_t max_lead = (uint64_t)AUDIO_SAMPLES_PER_TICK * 15u;
    const uint64_t limit =
        ((audio->samples_rendered + max_lead) / (uint64_t)AUDIO_SAMPLES_PER_TICK) *
        (uint64_t)AUDIO_SAMPLES_PER_TICK;
    if (at_sample > limit && limit >= audio->samples_rendered) {
        const uint64_t excess = at_sample - limit;
        for (int32_t i = 0; i < audio->state_q_count; ++i) {
            const int32_t idx = (audio->state_q_head + i) % AUDIO_STATE_QUEUE_CAP;
            if (audio->state_q[idx].at_sample > audio->samples_rendered) {
                const uint64_t delta = audio->state_q[idx].at_sample - audio->samples_rendered;
                audio->state_q[idx].at_sample -= delta > excess ? excess : delta;
            }
        }
        for (int32_t i = 0; i < audio->pending_count; ++i) {
            AudioPendingVoice *p =
                &audio->pending[(audio->pending_head + i) % AUDIO_PENDING_VOICE_CAP];
            if (p->start_sample > audio->samples_rendered) {
                const uint64_t delta = p->start_sample - audio->samples_rendered;
                p->start_sample -= delta > excess ? excess : delta;
            }
        }
        at_sample = limit;
    }
    audio->next_tick_sample = at_sample + (uint64_t)AUDIO_SAMPLES_PER_TICK;
    return at_sample;
}

static AudioTickState brush_tick_state(const AudioState *audio, const GameState *game, bool lobby)
{
    const bool playable = lobby || game->phase == RUN_PHASE_PLAYING;
    const bool active = !audio->paused && playable && game->player.painting;
    return (AudioTickState){
        .brush_target = active ? 1.0f : 0.0f,
        .brush_active = active,
        .brush_speed = active ? ink_clampf(game->player.stroke_speed / 900.0f, 0.0f, 1.0f) : 0.0f,
        .brush_style = (int32_t)game->config.brush_style,
        .brush_dry = game->player.dry,
        .brush_surge = game->player.surge_t > 0.0f,
    };
}

static bool spawn_event_voices(AudioState *audio, const GameState *game, uint64_t at_sample)
{
    const int32_t count = game->event_count > GAME_MAX_EVENTS ? GAME_MAX_EVENTS : game->event_count;
    const int skill_bits = ((int)game->config.brush_style & 3) |
                           (game->player.dry ? AUDIO_SKILL_PARAM_DRY : 0) |
                           (game->player.surge_t > 0.0f ? AUDIO_SKILL_PARAM_SURGE : 0);
    const float brush_param = (float)skill_bits;
    bool auto_orb_played = false;
    bool purify_played = false;
    /* Same-tick reaction repeats are dropped here rather than left to the retrigger gap: in a
     * batched frame they would otherwise fill the pending queue ahead of later milestone cues. */
    bool thunderburst_played = false;
    bool storm_zap_played = false;
    bool enemy_launch_played[AUDIO_ENEMY_LAUNCH_COUNT] = {false};
    bool boss_telegraph_played[2] = {false, false};
    AudioCueTick cue_tick = {false};
    bool warning = false;

    for (int32_t i = 0; i < count; ++i) {
        const GameEvent *ev = &game->events[i];
        audio->events_consumed++;
        if (ev->type == EV_WIND_TELEGRAPH || ev->type == EV_FORMATION ||
            (ev->type == EV_BOSS_TELEGRAPH && ev->value > BOSS_CUE_NONE &&
             ev->value < BOSS_CUE_COUNT) ||
            (ev->type == EV_WALL && ev->value == WALL_EV_TELEGRAPH)) {
            warning = true;
        }
        if (audio->bank_pcm != NULL && audio_sample_event(audio, ev, game, at_sample)) {
            continue;
        }
        if (audio_cue_event(audio, game, i, at_sample, &cue_tick)) {
            continue;
        }

        switch (ev->type) {
        case EV_KILL: {
            audio_voice_spawn(audio, AUDIO_VOICE_KILL_TAIKO, at_sample, 136.0f, 0.0f);
            if (game->run.chain >= 2) {
                audio_voice_spawn(audio, AUDIO_VOICE_CHAIN_KOTO, at_sample,
                                  audio_chain_note(game->run.chain), 0.0f);
            }
            break;
        }
        case EV_SLAM:
            audio_voice_spawn(audio, AUDIO_VOICE_SLAM_TAIKO, at_sample, 79.0f, 0.0f);
            break;
        case EV_IGNITE:
            audio_voice_spawn(audio, AUDIO_VOICE_IGNITE_FLAME, at_sample, 285.0f, 0.0f);
            break;
        case EV_STORM_ZAP:
            if (!storm_zap_played) {
                storm_zap_played = true;
                if (audio->bank_pcm != NULL) {
                    audio_sample_spawn(audio, SFX_ZAP, at_sample, 1, 1);
                } else {
                    audio_voice_spawn(audio, AUDIO_VOICE_STORM_ZAP, at_sample, 1320.0f, 0.0f);
                }
            }
            break;
        case EV_THUNDERBURST:
            if (!thunderburst_played) {
                thunderburst_played = true;
                if (audio->bank_pcm != NULL) {
                    audio_sample_spawn(audio, SFX_THUNDER, at_sample, 1, 1);
                } else {
                    audio_voice_spawn(audio, AUDIO_VOICE_THUNDERBURST, at_sample, 63.0f, 0.0f);
                }
            }
            break;
        case EV_CATACLYSM:
            audio_voice_spawn(audio, AUDIO_VOICE_CATACLYSM, at_sample, 60.0f, 0.0f);
            break;
        case EV_WIND_TELEGRAPH:
            audio_voice_spawn_scaled(audio, AUDIO_VOICE_WIND_HOWL, at_sample, 218.0f, 0.0f, 1,
                                     true);
            break;
        case EV_CYCLONE: {
            const float cyc_param =
                brush_param +
                ((ev->flags & EVF_CYCLONE_CCW) != 0 ? (float)AUDIO_SKILL_PARAM_CCW : 0.0f);
            audio_voice_spawn(audio, AUDIO_VOICE_CYCLONE_SWIRL, at_sample, 145.0f, cyc_param);
            break;
        }
        case EV_GALE:
            audio_voice_spawn(audio, AUDIO_VOICE_GALE_SLASH, at_sample, 175.0f, brush_param);
            break;
        case EV_ORB_PICKUP:
            if ((ev->flags & EVF_ORB_AUTO) != 0) {
                if (auto_orb_played) {
                    break;
                }
                auto_orb_played = true;
            }
            audio_voice_spawn(audio, AUDIO_VOICE_ORB_DROP, at_sample, 490.0f,
                              audio_next_orb_pitch(audio, at_sample));
            break;
        case EV_SHRINE_HIT:
            if ((ev->flags & EVF_SHRINE_BLOCKED) != 0) {
                audio_voice_spawn(audio, AUDIO_VOICE_WARD_BELL, at_sample, 660.0f, 0.0f);
            } else {
                audio_voice_spawn(audio, AUDIO_VOICE_SHRINE_GONG, at_sample, 153.0f, 0.0f);
            }
            break;
        case EV_SURGE_START:
            audio_voice_spawn(audio, AUDIO_VOICE_SURGE_KOTO, at_sample, k_yo_scale[2], 0.0f);
            break;
        case EV_BOSS_ENTER:
            audio_voice_spawn(audio, AUDIO_VOICE_BOSS_TAIKO, at_sample, 67.0f, 0.0f);
            if ((ev->flags & EVF_BOSS_INTRUDER) != 0u) {
                audio_voice_spawn(audio, AUDIO_VOICE_WARD_BELL, at_sample, 580.0f, 0.0f);
            }
            break;
        case EV_BOSS_PHASE:
            audio_voice_spawn(audio, AUDIO_VOICE_BOSS_TAIKO, at_sample, 67.0f, 0.0f);
            audio_voice_spawn(audio, AUDIO_VOICE_SHRINE_GONG, at_sample, 153.0f, 0.0f);
            break;
        case EV_BOSS_PART_BREAK: {
            static const float k_part_hz[3] = {875.0f, 830.0f, 780.0f};
            const float f = (ev->value >= 0 && ev->value < 3) ? k_part_hz[ev->value] : 830.0f;
            audio_voice_spawn(audio, AUDIO_VOICE_PART_BREAK, at_sample, f, 0.0f);
            break;
        }
        case EV_BOSS_BREAK:
            if (ev->value == (int32_t)BOSS_BREAK_EV_START) {
                audio_voice_spawn(audio, AUDIO_VOICE_BOSS_BREAK, at_sample, 1850.0f, 1.0f);
            } else if (ev->value == (int32_t)BOSS_BREAK_EV_EXTEND) {
                audio_voice_spawn(audio, AUDIO_VOICE_BOSS_BREAK, at_sample, 1950.0f, 0.5f);
            } else if (ev->value == (int32_t)BOSS_BREAK_EV_COUNTER) {
                audio_voice_spawn(audio, AUDIO_VOICE_BOSS_BREAK, at_sample, 1850.0f, 1.0f);
                audio_voice_spawn(audio, AUDIO_VOICE_WARD_BELL, at_sample, 740.0f, 0.0f);
                audio_voice_spawn(audio, AUDIO_VOICE_SLAM_TAIKO, at_sample, 92.0f, 0.0f);
            }
            break;
        case EV_BOSS_WARD:
            audio_voice_spawn(audio, AUDIO_VOICE_WARD_TAP, at_sample, 900.0f, 0.3f);
            break;
        case EV_ENEMY_FIRE: {
            static const AudioVoiceKind k_launch_kinds[AUDIO_ENEMY_LAUNCH_COUNT] = {
                AUDIO_VOICE_ENEMY_LAUNCH_ARROW,      AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL,
                AUDIO_VOICE_ENEMY_LAUNCH_STORM_ORB,  AUDIO_VOICE_ENEMY_LAUNCH_WIND_SICKLE,
                AUDIO_VOICE_ENEMY_LAUNCH_BOUNCE_ORB, AUDIO_VOICE_ENEMY_LAUNCH_OFUDA,
            };
            if (ev->value >= 0 && ev->value < AUDIO_ENEMY_LAUNCH_COUNT &&
                !enemy_launch_played[ev->value]) {
                enemy_launch_played[ev->value] = true;
                if (audio->bank_pcm != NULL) {
                    audio_sample_spawn(audio, (AudioSampleId)(SFX_ARROW + ev->value), at_sample, 1,
                                       1);
                } else {
                    audio_voice_spawn(audio, k_launch_kinds[ev->value], at_sample, 0.0f, 0.0f);
                }
            }
            break;
        }
        case EV_BOSS_TELEGRAPH: {
            const int slot = (ev->flags & EVF_BOSS_INTRUDER) != 0u ? 1 : 0;
            if (ev->value > (int32_t)BOSS_CUE_NONE && ev->value < (int32_t)BOSS_CUE_COUNT &&
                !boss_telegraph_played[slot]) {
                boss_telegraph_played[slot] = true;
                if (audio->bank_pcm != NULL) {
                    _Static_assert(SFX_RYU_VEIN - SFX_TENGU_FIRE + 2 == BOSS_CUE_COUNT,
                                   "boss cues");
                    const AudioSampleId clip = (AudioSampleId)(SFX_TENGU_FIRE + ev->value - 1);
                    audio_sample_spawn(audio, clip, at_sample, slot ? 1.16f : 1, 1);
                } else {
                    audio_voice_spawn_scaled(audio, AUDIO_VOICE_BOSS_TELEGRAPH, at_sample,
                                             (float)slot, (float)ev->value, 1, true);
                }
            }
            break;
        }
        case EV_WAVE_CLEAR:
            audio_voice_spawn(audio, AUDIO_VOICE_WAVE_CLEAR, at_sample, k_yo_scale[2], 0.0f);
            break;
        case EV_ACT_CLEAR:
            audio_voice_spawn(audio, AUDIO_VOICE_ACT_CLEAR, at_sample, 92.0f, 0.0f);
            break;
        case EV_REWARD_PICK:
            audio_voice_spawn(audio, AUDIO_VOICE_REWARD_PICK, at_sample, 385.0f, 0.0f);
            break;
        case EV_REWARD_REROLL:
            audio_voice_spawn(audio, AUDIO_VOICE_REWARD_REROLL, at_sample, 0.0f, 0.0f);
            break;
        case EV_SKILL_DENIED:
            audio_voice_spawn(audio, AUDIO_VOICE_SKILL_DENIED, at_sample, 520.0f, 0.0f);
            break;
        case EV_GAME_OVER:
            if ((ev->flags & EVF_RUN_ABORTED) == 0) {
                audio_voice_spawn(audio, AUDIO_VOICE_GAME_OVER, at_sample, 62.0f, 0.0f);
            }
            break;
        case EV_PURIFY:
            if (!purify_played) {
                purify_played = true;
                audio_voice_spawn(audio, AUDIO_VOICE_PURIFY, at_sample, 662.0f, 0.0f);
            }
            break;
        default:
            break;
        }
    }
    return warning;
}

void audio_consume_events(AudioState *audio, const struct GameState *game)
{
    if (audio == NULL || game == NULL) {
        return;
    }
    const uint64_t at_sample = schedule_tick(audio);

    audio->lobby_mode = false;
    const BgmTrack next_bgm = desired_bgm_for_game(game);
    audio->bgm = next_bgm;

    float wind_target = 0.0f;
    if (game->phase == RUN_PHASE_GAME_OVER || game->phase == RUN_PHASE_SHRINE_BREAK) {
        wind_target = 0.35f;
    } else if (game->phase == RUN_PHASE_PLAYING || game->phase == RUN_PHASE_WAVE_AFTERMATH) {
        wind_target =
            ink_clampf(game->fluid.stats.max_vort * 0.035f + (next_bgm == BGM_BOSS ? 0.16f : 0.05f),
                       0.0f, 1.0f);
    } else if (game->phase == RUN_PHASE_VICTORY) {
        wind_target = 0.12f;
    }

    AudioTickState st = brush_tick_state(audio, game, false);
    st.at_sample = at_sample;
    st.bgm = next_bgm;
    st.wind_target = wind_target;
    st.lobby = false;
    audio_cue_snapshot(&st, game);
    st.warning = spawn_event_voices(audio, game, at_sample);
    enqueue_tick_state(audio, st);
}

void audio_consume_lobby_events(AudioState *audio, const struct GameState *game)
{
    if (audio == NULL || game == NULL) {
        return;
    }
    const uint64_t at_sample = schedule_tick(audio);
    AudioTickState st = brush_tick_state(audio, game, true);
    st.at_sample = at_sample;
    st.bgm = BGM_LOBBY;
    st.wind_target = 0.14f;
    st.lobby = true;
    enqueue_tick_state(audio, st);
    (void)spawn_event_voices(audio, game, at_sample);
}

static void drain_state_queue(AudioState *audio, uint64_t sample_idx)
{
    while (audio->state_q_count > 0 &&
           audio->state_q[audio->state_q_head].at_sample <= sample_idx) {
        const AudioTickState st = audio->state_q[audio->state_q_head];
        audio->state_q_head = (audio->state_q_head + 1) % AUDIO_STATE_QUEUE_CAP;
        audio->state_q_count--;

        if (audio->lobby_mode && !st.lobby) {
            continue;
        }
        audio->has_consumed = true;
        audio->last_state_sample = sample_idx;
        audio->brush_target = audio->paused ? 0.0f : st.brush_target;
        if (!audio->brush_active && !audio->paused && st.brush_active && st.brush_speed > 0 &&
            audio->bank_pcm != NULL && sample_idx >= audio->cues.next[SFX_BRUSH]) {
            audio_sample_spawn(audio, SFX_BRUSH, sample_idx, st.brush_dry ? 1.2f : 1,
                               .56f + .44f * st.brush_speed);
            audio->cues.next[SFX_BRUSH] = sample_idx + AUDIO_SAMPLE_RATE / 10;
        }
        audio->brush_active = !audio->paused && st.brush_active;
        audio->brush_speed = audio->brush_active ? st.brush_speed : 0.0f;
        audio->wind_target = st.wind_target;
        audio->brush_style = st.brush_style;
        audio->brush_dry = st.brush_dry;
        audio->brush_surge = st.brush_surge;
        if (!audio->lobby_mode) {
            audio_bgm_apply_track(audio, st.bgm);
            audio_cue_tick(audio, &st);
        }
    }
}

static bool track_in_external_mask(const AudioState *audio, BgmTrack track)
{
    const int t = (int)track;
    return t > 0 && t < 32 && (audio->external_bgm_mask & (UINT32_C(1) << (unsigned)t)) != 0u;
}

/* In live callback mode, silence a held brush if the game loop stalls without publishing ticks
 * (~200 ms grace absorbs ordinary frame jitter without cutting off normal strokes). */
enum { AUDIO_BRUSH_STALE_SAMPLES = AUDIO_SAMPLES_PER_TICK * 12 };

static bool brush_can_go_stale(const AudioState *audio)
{
    return audio->realtime_mode && audio->brush_active && audio->state_q_count == 0 &&
           audio->samples_rendered >= audio->last_state_sample;
}

static void release_stale_brush(AudioState *audio)
{
    if (brush_can_go_stale(audio) &&
        audio->samples_rendered - audio->last_state_sample >= (uint64_t)AUDIO_BRUSH_STALE_SAMPLES) {
        audio->brush_active = false;
        audio->brush_target = 0.0f;
        audio->brush_speed = 0.0f;
    }
}

/* Everything that changes the bank happens between blocks, so a block ends at the next queued
 * tick or voice; that keeps starts sample-accurate whatever size the caller renders in. */
static int block_length(const AudioState *audio, size_t remaining)
{
    const uint64_t now = audio->samples_rendered;
    uint64_t n = remaining < (size_t)AUDIO_BLOCK_SAMPLES ? (uint64_t)remaining
                                                         : (uint64_t)AUDIO_BLOCK_SAMPLES;
    if (audio->state_q_count > 0) {
        const uint64_t at = audio->state_q[audio->state_q_head].at_sample;
        n = at - now < n ? at - now : n;
    }
    if (audio->pending_count > 0) {
        const uint64_t at = audio->pending[audio->pending_head].start_sample;
        n = at - now < n ? at - now : n;
    }
    if (audio->cues.beat_track != BGM_NONE && audio->cues.beat_at > now &&
        audio->cues.beat_at - now < n) {
        n = audio->cues.beat_at - now;
    }
    if (audio->cues.warning_until > now && audio->cues.warning_until - now < n) {
        n = audio->cues.warning_until - now;
    }
    if (brush_can_go_stale(audio)) {
        const uint64_t at = audio->last_state_sample + (uint64_t)AUDIO_BRUSH_STALE_SAMPLES;
        n = at > now && at - now < n ? at - now : n;
    }
    /* The ceiling belongs to whichever track is heard, so no block may span the end of a fade. */
    const uint64_t fade_left = (uint64_t)audio_bgm_fade_samples_left(audio);
    return (int)(fade_left > 0u && fade_left < n ? fade_left : n);
}

static bool external_bgm_heard(const AudioState *audio)
{
    return audio->external_bgm || track_in_external_mask(audio, audio->active_bgm) ||
           (audio->xfade_t < 1.0f && track_in_external_mask(audio, audio->prev_bgm));
}

static int16_t to_pcm(float mix, float ceiling)
{
    if (!isfinite(mix)) {
        return 0;
    }
    const float v = ceiling * audio_tanh((mix * 1.15f) / ceiling) * 32767.0f;
    return (int16_t)(v >= 0.0f ? (int32_t)(v + 0.5f) : (int32_t)(v - 0.5f));
}

void audio_render(AudioState *audio, int16_t *samples, size_t sample_count)
{
    if (samples == NULL || sample_count == 0) {
        return;
    }
    if (audio == NULL) {
        memset(samples, 0, sample_count * sizeof samples[0]);
        return;
    }

    const float master_gain = (float)audio->master_vol * 0.01f;
    const float bgm_gain = (float)audio->bgm_vol * 0.01f;
    const float se_gain = (float)audio->se_vol * 0.01f;

    size_t done = 0u;
    while (done < sample_count) {
        drain_state_queue(audio, audio->samples_rendered);
        release_stale_brush(audio);
        audio_voices_start_due(audio);
        audio_cue_beat(audio);
        const float duck_target = (audio->paused ? .35f : 1) * audio_music_gain(audio);
        const int n = block_length(audio, sample_count - done);

        float nz[AUDIO_BLOCK_SAMPLES] = {0.0f};
        float se[AUDIO_BLOCK_SAMPLES] = {0.0f};
        float bgm[AUDIO_BLOCK_SAMPLES];
        for (int i = 0; i < n; ++i) {
            nz[i] = ink_rng_f01(&audio->rng) * 2.0f - 1.0f;
        }
        audio_voices_block(audio, nz, se, n);
        audio_brush_block(audio, se, n);
        const float ceiling =
            external_bgm_heard(audio) ? AUDIO_EXTERNAL_SE_CEILING : AUDIO_INTERNAL_SE_CEILING;
        audio_bgm_block(audio, nz, bgm, n);

        for (int i = 0; i < n; ++i) {
            audio->bgm_duck += (duck_target - audio->bgm_duck) * 0.0008f;
            const float mix = (se[i] * se_gain + bgm[i] * bgm_gain * audio->bgm_duck) * master_gain;
            samples[done + (size_t)i] = to_pcm(mix, ceiling);
        }
        audio->samples_rendered += (uint64_t)n;
        done += (size_t)n;
    }
}

BgmTrack audio_bgm_track(const AudioState *audio) { return audio != NULL ? audio->bgm : BGM_NONE; }

static bool queued_ticks_finite(const AudioState *audio)
{
    if (audio->state_q_count < 0 || audio->state_q_count > AUDIO_STATE_QUEUE_CAP ||
        audio->state_q_head < 0 || audio->state_q_head >= AUDIO_STATE_QUEUE_CAP) {
        return false;
    }
    for (int32_t i = 0; i < audio->state_q_count; ++i) {
        const AudioTickState *st =
            &audio->state_q[(audio->state_q_head + i) % AUDIO_STATE_QUEUE_CAP];
        if (!isfinite(st->brush_target) || !isfinite(st->brush_speed) ||
            !isfinite(st->wind_target) || !isfinite(st->fuse)) {
            return false;
        }
    }
    return true;
}

static bool pending_voices_finite(const AudioState *audio)
{
    if (audio->pending_count < 0 || audio->pending_count > AUDIO_PENDING_VOICE_CAP ||
        audio->pending_head < 0 || audio->pending_head >= AUDIO_PENDING_VOICE_CAP) {
        return false;
    }
    for (int32_t i = 0; i < audio->pending_count; ++i) {
        const AudioPendingVoice *pv =
            &audio->pending[(audio->pending_head + i) % AUDIO_PENDING_VOICE_CAP];
        if (!isfinite(pv->freq) || !isfinite(pv->param) || !isfinite(pv->gain) ||
            (pv->kind == AUDIO_VOICE_SAMPLE && (unsigned)pv->clip >= SFX_COUNT)) {
            return false;
        }
    }
    return true;
}

static bool bgm_synth_finite(const AudioBgmSynth *s)
{
    return isfinite(s->drum_env) && isfinite(s->drum_ph) && isfinite(s->koto_env) &&
           isfinite(s->koto_ph) && isfinite(s->koto_freq) && isfinite(s->drone_ph) &&
           isfinite(s->victory_t);
}

bool audio_validate_finite(const AudioState *audio)
{
    if (audio == NULL) {
        return false;
    }
    if (!isfinite(audio->cues.attenuation) || !isfinite(audio->cues.drum) ||
        !isfinite(audio->cues.kane) || !isfinite(audio->xfade_t) ||
        !isfinite(audio->bgm_prev_start_gain) || !isfinite(audio->wind_target) ||
        !isfinite(audio->wind_env) || !isfinite(audio->wind_lp) || !isfinite(audio->wind_bp) ||
        !isfinite(audio->bgm_duck) || !bgm_synth_finite(&audio->bgm_cur) ||
        !bgm_synth_finite(&audio->bgm_prev)) {
        return false;
    }
    if (!audio_brush_validate_finite(audio) || !queued_ticks_finite(audio) ||
        !pending_voices_finite(audio)) {
        return false;
    }
    const uint8_t valid_coeff_mask = (uint8_t)((1u << AUDIO_VOICE_SVF_COUNT) - 1u);
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        const AudioVoice *v = &audio->voices[i];
        if (!isfinite(v->env) || !isfinite(v->phase) || !isfinite(v->phase2) ||
            !isfinite(v->freq) || !isfinite(v->param) || !isfinite(v->lp) || !isfinite(v->bp) ||
            !isfinite(v->sample_pos) || !isfinite(v->gain) ||
            (v->kind == AUDIO_VOICE_SAMPLE &&
             ((unsigned)v->clip >= SFX_COUNT || v->take >= k_audio_clips[v->clip].takes)) ||
            !audio_pink_finite(&v->pink)) {
            return false;
        }
        if ((v->coeff_live_mask & (uint8_t)~valid_coeff_mask) != 0u ||
            (v->coeff_mode_mask & (uint8_t)~valid_coeff_mask) != 0u ||
            (v->coeff_mode_mask & (uint8_t)~v->coeff_live_mask) != 0u) {
            return false;
        }
        for (int k = 0; k < AUDIO_VOICE_SVF_COUNT; ++k) {
            if (!audio_svf_finite(&v->svf[k])) {
                return false;
            }
            const uint8_t bit = (uint8_t)(1u << (unsigned)k);
            if ((v->coeff_live_mask & bit) != 0u) {
                if ((v->coeff_mode_mask & bit) != 0u) {
                    const AudioModeCoeffs *mc = &v->coeff[k].mode;
                    if (!isfinite(mc->c) || !isfinite(mc->s)) {
                        return false;
                    }
                } else {
                    const AudioSvfCoeffs *sc = &v->coeff[k].svf;
                    if (!isfinite(sc->k) || !isfinite(sc->a1) || !isfinite(sc->a2) ||
                        !isfinite(sc->a3)) {
                        return false;
                    }
                }
            }
        }
    }
    return true;
}
