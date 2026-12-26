#include "synth_voices.h"

#include "audio_dsp.h"
#include "core.h"
#include "game_events.h"
#include "game_ids.h"
#include "meta.h"

#include <math.h>
#include <string.h>

_Static_assert(AUDIO_VOICE_SVF_COUNT == 5, "coeff masks assume 5 filter/mode slots");
_Static_assert(AUDIO_ENEMY_LAUNCH_COUNT == PROJ_KIND_COUNT, "enemy launch count mismatch");
_Static_assert(SFX_OFUDA - SFX_ARROW + 1 == AUDIO_ENEMY_LAUNCH_COUNT, "launch clip count mismatch");

static const float k_two_pi = 6.28318530718f;
static const float k_ln_1000 = 6.907755279f;

/* Japanese Yo-scale pentatonic (D4, E4, G4, A4, B4, D5, E5, G5) */
const float k_yo_scale[8] = {293.66f, 329.63f, 392.00f, 440.00f,
                             493.88f, 587.33f, 659.25f, 783.99f};

/* Nearest integer, ties up: floor(ms * 44.1 + 0.5). */
#define MS_TO_SAMPLES(ms) ((uint32_t)((((uint64_t)(ms) * 441u) + 5u) / 10u))

#define THUNDERBURST_RETRIGGER_SAMPLES ((uint64_t)(AUDIO_SAMPLE_RATE * 24 / 100))
#define THUNDERBURST_CHAIN_SAMPLES ((uint64_t)(AUDIO_SAMPLE_RATE * 75 / 100))
#define THUNDERBURST_CHAIN_MAX 4u
#define STORM_ZAP_RETRIGGER_SAMPLES ((uint64_t)(AUDIO_SAMPLE_RATE * 12 / 100))
#define LAUNCH_BUS_CEILING 0.075f

/* Precomputed one-pole coefficients a = 1 - exp(-2 * pi * f / 44100) for auxiliary H(lo, hi, x). */
static const float k_lp1_180 = 0.02531960f;
static const float k_lp1_280 = 0.03910798f;
static const float k_lp1_390 = 0.05405002f;
static const float k_lp1_420 = 0.05808464f;
static const float k_lp1_500 = 0.06875970f;
static const float k_lp1_540 = 0.07405178f;
static const float k_lp1_2350 = 0.28453190f;
static const float k_lp1_2850 = 0.33372727f;
static const float k_lp1_3450 = 0.38831737f;
static const float k_lp1_3920 = 0.42793655f;
static const float k_lp1_4250 = 0.45421076f;
static const float k_lp1_4850 = 0.49892922f;

static const uint64_t k_enemy_launch_gap[AUDIO_ENEMY_LAUNCH_COUNT] = {
    UINT64_C(5292), UINT64_C(6174), UINT64_C(5733), UINT64_C(4631), UINT64_C(5954), UINT64_C(4851),
};

static AudioVoiceKind routing_kind(AudioVoiceKind kind, AudioSampleId clip)
{
    if (kind == AUDIO_VOICE_SAMPLE) {
        if (clip >= SFX_ARROW && clip <= SFX_OFUDA) {
            return (AudioVoiceKind)(AUDIO_VOICE_ENEMY_LAUNCH_ARROW + (clip - SFX_ARROW));
        }
        if (clip == SFX_THUNDER) {
            return AUDIO_VOICE_THUNDERBURST;
        }
        if (clip == SFX_ZAP) {
            return AUDIO_VOICE_STORM_ZAP;
        }
    }
    return kind;
}

static bool is_enemy_launch_kind(AudioVoiceKind kind)
{
    return kind >= AUDIO_VOICE_ENEMY_LAUNCH_ARROW && kind <= AUDIO_VOICE_ENEMY_LAUNCH_OFUDA;
}

static int enemy_launch_index(AudioVoiceKind kind)
{
    return is_enemy_launch_kind(kind) ? (int)(kind - AUDIO_VOICE_ENEMY_LAUNCH_ARROW) : -1;
}

static bool is_valid_voice_kind(AudioVoiceKind kind)
{
    return kind > AUDIO_VOICE_NONE && kind <= AUDIO_VOICE_BOSS_TELEGRAPH;
}

static uint64_t add_sat_u64(uint64_t a, uint64_t b)
{
    return a > UINT64_MAX - b ? UINT64_MAX : a + b;
}

static int voice_tier(AudioVoiceKind kind, AudioSampleId clip, bool alert)
{
    if (alert) {
        return 5;
    }
    switch (kind) {
    case AUDIO_VOICE_SAMPLE:
        if (clip == SFX_WALL_WARN || clip == SFX_FUSE || clip == SFX_MIRROR ||
            (clip >= SFX_FORMATION_ARROWS && clip <= SFX_FORMATION_RING)) {
            return 5;
        }
        return k_audio_clips[clip].tier;
    case AUDIO_VOICE_SHRINE_GONG:
        return 5;
    case AUDIO_VOICE_WAVE_CLEAR:
    case AUDIO_VOICE_ACT_CLEAR:
    case AUDIO_VOICE_WARD_BELL:
    case AUDIO_VOICE_BOSS_TAIKO:
    case AUDIO_VOICE_BOSS_BREAK:
    case AUDIO_VOICE_CATACLYSM:
    case AUDIO_VOICE_GAME_OVER:
        return 3;
    case AUDIO_VOICE_KILL_TAIKO:
    case AUDIO_VOICE_CHAIN_KOTO:
    case AUDIO_VOICE_DEFLECT_BAMBOO:
    case AUDIO_VOICE_IGNITE_FLAME:
    case AUDIO_VOICE_STORM_ZAP:
    case AUDIO_VOICE_THUNDERBURST:
    case AUDIO_VOICE_ORB_DROP:
    case AUDIO_VOICE_SKILL_DENIED:
    case AUDIO_VOICE_WARD_TAP:
    case AUDIO_VOICE_UI_CLICK:
    case AUDIO_VOICE_ENEMY_LAUNCH_ARROW:
    case AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL:
    case AUDIO_VOICE_ENEMY_LAUNCH_STORM_ORB:
    case AUDIO_VOICE_ENEMY_LAUNCH_WIND_SICKLE:
    case AUDIO_VOICE_ENEMY_LAUNCH_BOUNCE_ORB:
    case AUDIO_VOICE_ENEMY_LAUNCH_OFUDA:
        return 1;
    default:
        return 2;
    }
}

static int voice_kind_cap(AudioVoiceKind kind)
{
    switch (kind) {
    case AUDIO_VOICE_SAMPLE:
        return 3;
    case AUDIO_VOICE_KILL_TAIKO:
        return 4;
    case AUDIO_VOICE_ORB_DROP:
    case AUDIO_VOICE_DEFLECT_BAMBOO:
        return 3;
    case AUDIO_VOICE_CHAIN_KOTO:
    case AUDIO_VOICE_IGNITE_FLAME:
    case AUDIO_VOICE_STORM_ZAP:
    case AUDIO_VOICE_THUNDERBURST:
    case AUDIO_VOICE_WARD_TAP:
    case AUDIO_VOICE_UI_CLICK:
        return 2;
    case AUDIO_VOICE_SKILL_DENIED:
    case AUDIO_VOICE_PURIFY:
    case AUDIO_VOICE_ENEMY_LAUNCH_ARROW:
    case AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL:
    case AUDIO_VOICE_ENEMY_LAUNCH_STORM_ORB:
    case AUDIO_VOICE_ENEMY_LAUNCH_WIND_SICKLE:
    case AUDIO_VOICE_ENEMY_LAUNCH_BOUNCE_ORB:
    case AUDIO_VOICE_ENEMY_LAUNCH_OFUDA:
    case AUDIO_VOICE_BOSS_TELEGRAPH:
        return 1;
    default:
        return AUDIO_MAX_VOICES;
    }
}

/* Optional enemy sounds can only recycle other launch families. Actual telegraphs
 * must still have a way in when every launch slot has already been reclaimed. */
static int pick_voice_slot(const AudioState *audio, AudioPendingVoice p)
{
    const AudioVoiceKind kind = p.kind;
    const AudioSampleId clip = p.clip;
    const AudioVoiceKind route = routing_kind(kind, clip);
    if (is_enemy_launch_kind(route)) {
        int free_slot = -1;
        int rel_launch = -1;
        uint64_t rel_seq = UINT64_MAX;
        int other_launch = -1;
        uint64_t other_seq = UINT64_MAX;
        for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
            const AudioVoice *v = &audio->voices[i];
            if (!v->active) {
                if (free_slot < 0) {
                    free_slot = i;
                }
                continue;
            }
            const AudioVoiceKind other = routing_kind(v->kind, v->clip);
            if (other == route && !v->releasing) {
                return -1;
            }
            if (is_enemy_launch_kind(other) && other != route) {
                if (v->releasing) {
                    if (v->birth_seq < rel_seq) {
                        rel_seq = v->birth_seq;
                        rel_launch = i;
                    }
                } else if (v->birth_seq < other_seq) {
                    other_seq = v->birth_seq;
                    other_launch = i;
                }
            }
        }
        if (free_slot >= 0) {
            return free_slot;
        }
        return rel_launch >= 0 ? rel_launch : other_launch;
    }

    if (kind == AUDIO_VOICE_BOSS_TELEGRAPH) {
        int free_slot = -1;
        int rel_launch = -1;
        uint64_t rel_seq = UINT64_MAX;
        int live_launch = -1;
        uint64_t live_seq = UINT64_MAX;
        for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
            const AudioVoice *v = &audio->voices[i];
            if (!v->active) {
                if (free_slot < 0) {
                    free_slot = i;
                }
                continue;
            }
            if (v->kind == AUDIO_VOICE_BOSS_TELEGRAPH && !v->releasing && v->freq == p.freq) {
                return -1;
            }
            if (is_enemy_launch_kind(routing_kind(v->kind, v->clip))) {
                if (v->releasing) {
                    if (v->birth_seq < rel_seq) {
                        rel_seq = v->birth_seq;
                        rel_launch = i;
                    }
                } else if (v->birth_seq < live_seq) {
                    live_seq = v->birth_seq;
                    live_launch = i;
                }
            }
        }
        if (free_slot >= 0) {
            return free_slot;
        }
        if (rel_launch >= 0 || live_launch >= 0 || !p.alert) {
            return rel_launch >= 0 ? rel_launch : live_launch;
        }
    }

    const int tier = voice_tier(kind, clip, p.alert);
    int same = 0;
    int oldest_same = -1;
    int free_slot = -1;
    int victim = -1;
    int victim_tier = 1 << 30;
    bool victim_is_launch = false;
    uint64_t oldest_same_seq = UINT64_MAX;
    uint64_t victim_seq = UINT64_MAX;
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        const AudioVoice *v = &audio->voices[i];
        if (!v->active) {
            if (free_slot < 0) {
                free_slot = i;
            }
            continue;
        }
        if (v->kind == kind && !v->releasing && v->alert == p.alert &&
            kind != AUDIO_VOICE_BOSS_TELEGRAPH && (kind != AUDIO_VOICE_SAMPLE || v->clip == clip)) {
            ++same;
            if (v->birth_seq < oldest_same_seq) {
                oldest_same_seq = v->birth_seq;
                oldest_same = i;
            }
        }
        const int t = v->releasing ? -1 : voice_tier(v->kind, v->clip, v->alert);
        const bool v_launch = is_enemy_launch_kind(routing_kind(v->kind, v->clip));
        const bool better_victim =
            (t < victim_tier) || (t == victim_tier && v_launch && !victim_is_launch) ||
            (t == victim_tier && v_launch == victim_is_launch && v->birth_seq < victim_seq);
        if (better_victim) {
            victim_tier = t;
            victim_is_launch = v_launch;
            victim_seq = v->birth_seq;
            victim = i;
        }
    }
    if (same >= voice_kind_cap(kind) && oldest_same >= 0) {
        return oldest_same;
    }
    if (free_slot >= 0) {
        return free_slot;
    }
    return victim_tier <= tier ? victim : -1;
}

static bool voice_rate_limited(const AudioState *audio, AudioVoiceKind kind, uint64_t now)
{
    if (kind == AUDIO_VOICE_THUNDERBURST) {
        return now < audio->thunderburst_next_sample;
    }
    if (kind == AUDIO_VOICE_STORM_ZAP) {
        return now < audio->storm_zap_next_sample;
    }
    const int lidx = enemy_launch_index(kind);
    if (lidx >= 0) {
        return now < audio->enemy_launch_next_sample[lidx];
    }
    return false;
}

static void sanitize_voice_tuning(AudioVoiceKind kind, float freq, float param, float *out_freq,
                                  float *out_param)
{
    float f = 0.0f;
    float p = 0.0f;
    switch (kind) {
    case AUDIO_VOICE_CHAIN_KOTO:
        f = isfinite(freq) ? ink_clampf(freq, 260.0f, 820.0f) : 392.0f;
        break;
    case AUDIO_VOICE_PART_BREAK:
        f = isfinite(freq) ? ink_clampf(freq, 740.0f, 900.0f) : 830.0f;
        break;
    case AUDIO_VOICE_SKILL_DENIED:
        f = isfinite(freq) ? ink_clampf(freq, 380.0f, 570.0f) : 520.0f;
        break;
    case AUDIO_VOICE_UI_CLICK:
        f = isfinite(freq) ? ink_clampf(freq, 540.0f, 970.0f) : 815.0f;
        p = (isfinite(param) && param > 0.5f) ? 1.0f : 0.0f;
        break;
    case AUDIO_VOICE_THUNDERBURST:
        f = 63.0f;
        p = (isfinite(param) && param > 0.0f && param <= 1.0f) ? param : 0.0f;
        break;
    case AUDIO_VOICE_CYCLONE_SWIRL:
    case AUDIO_VOICE_GALE_SLASH:
        f = isfinite(freq) ? ink_clampf(freq, 20.0f, 4000.0f) : 145.0f;
        p = (isfinite(param) && param >= 0.0f && param <= 31.0f) ? floorf(param + 0.5f) : 0.0f;
        break;
    case AUDIO_VOICE_BOSS_BREAK:
        f = 1850.0f;
        p = (isfinite(param) && param > 0.0f && param <= 1.0f) ? param : 1.0f;
        break;
    case AUDIO_VOICE_WARD_TAP:
        f = 900.0f;
        p = (isfinite(param) && param > 0.0f && param <= 1.0f) ? param : 0.3f;
        break;
    case AUDIO_VOICE_DEFLECT_BAMBOO:
    case AUDIO_VOICE_WARD_BELL:
    case AUDIO_VOICE_ORB_DROP:
        /* param is a pitch ratio here; 0 keeps the voice's own tuning. */
        f = (isfinite(freq) && freq > 0.0f) ? ink_clampf(freq, 20.0f, 18000.0f) : 0.0f;
        p = (isfinite(param) && param > 0.0f) ? ink_clampf(param, 0.5f, 4.0f) : 1.0f;
        break;
    case AUDIO_VOICE_BOSS_TELEGRAPH: {
        f = (isfinite(freq) && freq >= 0.5f && freq <= 1.5f) ? 1.0f : 0.0f;
        const float max_cue = (float)((int)BOSS_CUE_COUNT - 1);
        if (isfinite(param) && param >= 1.0f && param <= max_cue) {
            p = floorf(param + 0.5f);
        } else {
            p = (float)BOSS_CUE_TENGU_FIRE;
        }
        break;
    }
    default:
        f = (isfinite(freq) && freq > 0.0f) ? ink_clampf(freq, 20.0f, 18000.0f) : 0.0f;
        break;
    }
    *out_freq = f;
    *out_param = p;
}

static AudioModeCoeffs make_mode_coeffs(float freq_hz, float t60_ms)
{
    const float f = ink_clampf(freq_hz, 20.0f, 18000.0f);
    const float t_ms = ink_clampf(t60_ms, 1.0f, 10000.0f);
    const float r = expf(-k_ln_1000 / (0.001f * t_ms * (float)AUDIO_SAMPLE_RATE));
    const float w = k_two_pi * f / (float)AUDIO_SAMPLE_RATE;
    return (AudioModeCoeffs){.c = r * cosf(w), .s = r * sinf(w)};
}

static void set_svf_slot(AudioVoice *v, int slot, float freq_hz, float q)
{
    const uint8_t bit = (uint8_t)(1u << (unsigned)slot);
    v->coeff[slot].svf = audio_svf_make_coeffs(freq_hz, q);
    v->coeff_live_mask |= bit;
    v->coeff_mode_mask &= (uint8_t)~bit;
}

static void set_mode_slot(AudioVoice *v, int slot, float freq_hz, float t60_ms)
{
    const uint8_t bit = (uint8_t)(1u << (unsigned)slot);
    v->coeff[slot].mode = make_mode_coeffs(freq_hz, t60_ms);
    v->coeff_live_mask |= bit;
    v->coeff_mode_mask |= bit;
}

/* A struck filter whose input has stopped rings down into denormals long before its voice ends. */
static AudioSvfOut step_svf_slot(AudioVoice *v, int slot, float in)
{
    AudioSvf *f = &v->svf[slot];
    const AudioSvfOut out = audio_svf_step_coeffs(f, in, v->coeff[slot].svf);
    if (fabsf(f->ic1eq) + fabsf(f->ic2eq) < 1e-20f) {
        *f = (AudioSvf){0};
    }
    return out;
}

static float step_mode_slot(AudioVoice *v, int slot, float gain, float u)
{
    const AudioModeCoeffs mc = v->coeff[slot].mode;
    const float x = v->svf[slot].ic1eq;
    const float y = v->svf[slot].ic2eq;
    float xn = mc.c * x - mc.s * y + u;
    float yn = mc.s * x + mc.c * y;
    if (fabsf(xn) + fabsf(yn) < 1e-20f) {
        xn = 0.0f;
        yn = 0.0f;
    }
    v->svf[slot].ic1eq = xn;
    v->svf[slot].ic2eq = yn;
    return gain * yn;
}

static float hband_step(AudioVoice *v, float a_lo, float a_hi, float x)
{
    v->lp += a_hi * (x - v->lp);
    v->bp += a_lo * (x - v->bp);
    return v->lp - v->bp;
}

static float win_s(float a, float b, float t) { return audio_smoothstep(a, b, t); }

static float win_w(float a, float b, float c, float d, float t)
{
    return audio_smoothstep(a, b, t) * (1.0f - audio_smoothstep(c, d, t));
}

static float exp_decay(float t, float tau) { return t < 16.0f * tau ? expf(-t / tau) : 0.0f; }

static float ember_excite(float w)
{
    const float a = fabsf(w);
    return a > 0.92f ? w * ((a - 0.92f) / 0.08f) : 0.0f;
}

static float apply_tail_and_retire(AudioVoice *v, uint32_t n, uint32_t dur_samples, float gain,
                                   float sig)
{
    const uint32_t q = dur_samples / 4u;
    const uint32_t l = q < 441u ? (q > 0u ? q : 1u) : 441u;
    const uint32_t last = dur_samples > 0u ? dur_samples - 1u : 0u;
    const float tail = 1.0f - audio_smoothstep((float)(last - l), (float)last, (float)n);
    if (n >= last) {
        v->active = false;
    }
    return sig * gain * tail * v->env;
}

static void init_wood_slots(AudioVoice *v, float f, float r2, float r3, float q1, float q2,
                            float q3)
{
    set_svf_slot(v, 0, f, q1);
    set_svf_slot(v, 1, r2 * f, q2);
    set_svf_slot(v, 2, r3 * f, q3);
}

static float step_wood(AudioVoice *v, uint32_t n, float t, float w)
{
    if (t >= 4.0f) {
        return 0.76f * step_svf_slot(v, 0, 0.0f).bp + 0.37f * step_svf_slot(v, 1, 0.0f).bp +
               0.13f * step_svf_slot(v, 2, 0.0f).bp;
    }
    const float h = hband_step(v, k_lp1_390, k_lp1_4850, w);
    const float j = n == 0u ? 1.0f : 0.0f;
    const float exc = 2.4f * j + 0.58f * win_w(0.0f, 0.25f, 1.4f, 3.6f, t) * h;
    const float modes = 0.76f * step_svf_slot(v, 0, exc).bp + 0.37f * step_svf_slot(v, 1, exc).bp +
                        0.13f * step_svf_slot(v, 2, exc).bp;
    const float contact = 0.34f * win_w(0.0f, 0.20f, 1.4f, 4.0f, t) * h;
    return (modes + contact) * win_s(0.0f, 0.32f, t);
}

static void init_drum_slots(AudioVoice *v, float f, float delta, float t60_ms)
{
    set_mode_slot(v, 0, f * (1.0f + delta), t60_ms);
    set_mode_slot(v, 1, 1.63f * f, 0.55f * t60_ms);
}

static float step_drum(AudioVoice *v, uint32_t n, float t, float w, float f, float delta,
                       float settle_ms, float t60_ms, float skin)
{
    if (n > 0u && (n & 15u) == 0u && t <= settle_ms + 1.0f) {
        const float f_now = f * (1.0f + delta * (1.0f - win_s(0.0f, settle_ms, t)));
        set_mode_slot(v, 0, f_now, t60_ms);
    }
    if (t >= 6.5f) {
        return step_mode_slot(v, 0, 0.82f, 0.0f) + step_mode_slot(v, 1, 0.28f, 0.0f);
    }
    const float h = hband_step(v, k_lp1_280, k_lp1_2850, w);
    const float j = n == 0u ? 1.0f : 0.0f;
    const float fund =
        step_mode_slot(v, 0, 0.82f, j + 0.015f * h * win_w(0.0f, 0.4f, 2.0f, 6.0f, t));
    const float shell =
        step_mode_slot(v, 1, 0.28f, 0.78f * j + 0.012f * h * win_w(0.0f, 0.4f, 1.8f, 4.2f, t));
    const float direct = skin * h * win_w(0.0f, 0.25f, 1.6f, 6.5f, t);
    return (fund + shell + direct) * win_s(0.0f, 0.45f, t);
}

static float step_one_mode_drum(AudioVoice *v, int slot, uint32_t n, float t, float h, float f,
                                float delta, float settle_ms, float t60_ms, float skin)
{
    if (n > 0u && (n & 15u) == 0u && t <= settle_ms + 1.0f) {
        const float f_now = f * (1.0f + delta * (1.0f - win_s(0.0f, settle_ms, t)));
        set_mode_slot(v, slot, f_now, t60_ms);
    }
    if (t >= 6.5f) {
        return step_mode_slot(v, slot, 0.82f, 0.0f);
    }
    const float j = n == 0u ? 1.0f : 0.0f;
    const float fund =
        step_mode_slot(v, slot, 0.82f, j + 0.015f * h * win_w(0.0f, 0.4f, 2.0f, 6.0f, t));
    const float direct = skin * h * win_w(0.0f, 0.25f, 1.6f, 6.5f, t);
    return (fund + direct) * win_s(0.0f, 0.45f, t);
}

typedef struct {
    uint32_t onset_sample;
    float freq_hz;
    float weight;
} StringNote;

static void init_string_modes(AudioVoice *v, float f, float t60_ms)
{
    set_mode_slot(v, 0, f, t60_ms);
    set_mode_slot(v, 1, 2.003f * f, 0.63f * t60_ms);
    set_mode_slot(v, 2, 3.011f * f, 0.40f * t60_ms);
}

static float step_string_phrase(AudioVoice *v, uint32_t n, float h, float t60_ms, float bright,
                                bool has_bridge, const StringNote *notes, int note_count)
{
    int started = (int)v->phase;
    for (int i = started; i < note_count; ++i) {
        if (n < notes[i].onset_sample) {
            break;
        }
        if (n == notes[i].onset_sample) {
            if (!v->releasing) {
                memset(&v->svf[0], 0, 3u * sizeof v->svf[0]);
                init_string_modes(v, notes[i].freq_hz, t60_ms);
                started = i + 1;
                v->phase = (float)started;
            }
            break;
        }
    }

    float sig = 0.0f;
    float bridge_u = 0.0f;
    if (started > 0) {
        const int cur = started - 1;
        const uint32_t ln = n - notes[cur].onset_sample;
        const float lt = 1000.0f * (float)ln / (float)AUDIO_SAMPLE_RATE;
        const float j_loc = ln == 0u ? 1.0f : 0.0f;
        const float u = j_loc + 0.018f * h * win_w(0.0f, 0.25f, 1.3f, 4.2f, lt);
        float str_modes = step_mode_slot(v, 0, 0.70f, u) + step_mode_slot(v, 1, 0.39f * bright, u) +
                          step_mode_slot(v, 2, 0.21f * bright, u);
        if (cur + 1 < note_count) {
            const uint32_t next_on = notes[cur + 1].onset_sample;
            const uint32_t fade_len = MS_TO_SAMPLES(6);
            /* Keep the pre-fade active through scene release (and clamped at 0 past next_on) so
             * canceling the pending onset never snaps str_modes back to 1.0. */
            if (next_on > fade_len && n >= next_on - fade_len) {
                str_modes *=
                    1.0f - audio_smoothstep((float)(next_on - fade_len), (float)next_on, (float)n);
            }
        }
        const float tsume = 0.31f * bright * h * win_w(0.0f, 0.25f, 1.2f, 4.6f, lt);
        sig = (str_modes + tsume) * win_s(0.0f, 0.42f, lt) * notes[cur].weight;
        bridge_u = 0.80f * u * notes[cur].weight;
    }
    if (has_bridge) {
        sig += step_mode_slot(v, 3, 0.18f, bridge_u);
    }
    return sig;
}

static void init_bell_slots(AudioVoice *v, float f, float r2, float r3, float r4, float t1,
                            float t2, float t3, float t4)
{
    set_mode_slot(v, 0, f, t1);
    set_mode_slot(v, 1, r2 * f, t2);
    set_mode_slot(v, 2, r3 * f, t3);
    set_mode_slot(v, 3, r4 * f, t4);
}

static float step_bell_with_h(AudioVoice *v, uint32_t n, float t, float h)
{
    if (t >= 7.0f) {
        return step_mode_slot(v, 0, 0.64f, 0.0f) + step_mode_slot(v, 1, 0.32f, 0.0f) +
               step_mode_slot(v, 2, 0.18f, 0.0f) + step_mode_slot(v, 3, 0.09f, 0.0f);
    }
    const float j = n == 0u ? 1.0f : 0.0f;
    const float u = j + 0.014f * h * win_w(0.0f, 0.3f, 1.6f, 5.0f, t);
    const float modes = step_mode_slot(v, 0, 0.64f, u) + step_mode_slot(v, 1, 0.32f, u) +
                        step_mode_slot(v, 2, 0.18f, u) + step_mode_slot(v, 3, 0.09f, u);
    const float direct = 0.28f * h * win_w(0.0f, 0.3f, 2.0f, 7.0f, t);
    return (modes + direct) * win_s(0.0f, 0.65f, t);
}

static void boss_telegraph_tuning(float param, float *out_f, float *out_bp_w)
{
    const BossTelegraphCue cue = (BossTelegraphCue)(int)lroundf(param);
    float f = 190.0f;
    bool heavy = false;
    switch (cue) {
    case BOSS_CUE_TENGU_VORTEX:
        f = 190.0f;
        heavy = true;
        break;
    case BOSS_CUE_TENGU_FIRE:
    case BOSS_CUE_TENGU_ARROW:
    case BOSS_CUE_TENGU_STORM:
        f = 190.0f;
        break;
    case BOSS_CUE_NUE_CRY:
        f = 159.0f;
        heavy = true;
        break;
    case BOSS_CUE_NUE_DASH:
    case BOSS_CUE_NUE_ORBS:
        f = 159.0f;
        break;
    case BOSS_CUE_RYU_COIL:
        f = 138.0f;
        heavy = true;
        break;
    case BOSS_CUE_RYU_VEIN:
        f = 148.0f;
        heavy = true;
        break;
    case BOSS_CUE_RYU_ORB_FIRE:
    case BOSS_CUE_RYU_ORB_STORM:
    case BOSS_CUE_RYU_ORB_WIND:
    case BOSS_CUE_RYU_BREATH:
        f = 138.0f;
        break;
    default:
        f = 190.0f;
        break;
    }
    if (heavy) {
        f *= 0.91f;
    }
    *out_f = f;
    *out_bp_w = heavy ? (0.34f * 1.25f) : 0.34f;
}

static void init_voice_coeffs(AudioVoice *v)
{
    switch (v->kind) {
    case AUDIO_VOICE_KILL_TAIKO:
        init_drum_slots(v, 136.0f, 0.15f, 155.0f);
        break;
    case AUDIO_VOICE_CHAIN_KOTO:
        init_string_modes(v, v->freq, 178.0f);
        set_mode_slot(v, 3, 346.0f, 115.0f);
        break;
    case AUDIO_VOICE_DEFLECT_BAMBOO:
        init_wood_slots(v, 735.0f * v->param, 1.93f, 3.34f, 12.0f, 9.0f, 6.0f);
        break;
    case AUDIO_VOICE_SLAM_TAIKO:
        init_drum_slots(v, 79.0f, 0.19f, 245.0f);
        break;
    case AUDIO_VOICE_IGNITE_FLAME:
        set_svf_slot(v, 0, 285.0f, 0.85f);
        set_svf_slot(v, 1, 815.0f, 1.08f);
        set_svf_slot(v, 2, 1990.0f, 1.05f);
        break;
    case AUDIO_VOICE_THUNDERBURST:
        init_drum_slots(v, 63.0f, 0.18f, 310.0f);
        set_svf_slot(v, 2, 240.0f, 0.76f);
        set_svf_slot(v, 3, 965.0f, 1.12f);
        break;
    case AUDIO_VOICE_CATACLYSM:
        set_mode_slot(v, 3, 187.0f, 610.0f);
        set_mode_slot(v, 4, 60.0f * 1.15f, 370.0f);
        break;
    case AUDIO_VOICE_WIND_HOWL:
        set_svf_slot(v, 0, 260.0f, 1.0f);
        set_svf_slot(v, 1, 760.0f, 0.82f);
        set_svf_slot(v, 2, 218.0f, 5.4f);
        break;
    case AUDIO_VOICE_ORB_DROP:
        set_mode_slot(v, 0, 490.0f * v->param, 104.0f);
        set_mode_slot(v, 1, 825.0f * v->param, 57.0f);
        set_mode_slot(v, 2, 1335.0f * v->param, 39.0f);
        break;
    case AUDIO_VOICE_SHRINE_GONG:
        init_bell_slots(v, 153.0f, 2.13f, 2.77f, 4.09f, 870.0f, 490.0f, 285.0f, 152.0f);
        break;
    case AUDIO_VOICE_SURGE_KOTO:
        init_string_modes(v, k_yo_scale[2], 229.0f);
        set_mode_slot(v, 3, 346.0f, 115.0f);
        break;
    case AUDIO_VOICE_BOSS_TAIKO:
        init_drum_slots(v, 67.0f, 0.16f, 530.0f);
        break;
    case AUDIO_VOICE_WAVE_CLEAR:
        set_mode_slot(v, 0, 392.0f, 490.0f);
        set_mode_slot(v, 1, 1081.0f, 140.0f);
        set_mode_slot(v, 2, 587.33f, 415.0f);
        set_mode_slot(v, 3, 1517.0f, 107.0f);
        break;
    case AUDIO_VOICE_ACT_CLEAR:
        set_mode_slot(v, 3, 346.0f, 115.0f);
        set_mode_slot(v, 4, 92.0f * 1.12f, 264.0f);
        break;
    case AUDIO_VOICE_REWARD_PICK:
        init_wood_slots(v, 385.0f, 2.18f, 3.79f, 7.0f, 5.0f, 5.0f);
        set_mode_slot(v, 3, 495.0f, 91.0f);
        break;
    case AUDIO_VOICE_REWARD_REROLL:
        set_svf_slot(v, 0, 1270.0f, 0.88f);
        set_svf_slot(v, 1, 2360.0f, 1.0f);
        break;
    case AUDIO_VOICE_PART_BREAK:
        init_bell_slots(v, v->freq, 1.62f, 2.37f, 3.19f, 165.0f, 101.0f, 67.0f, 43.0f);
        set_mode_slot(v, 4, 144.0f, 135.0f);
        break;
    case AUDIO_VOICE_SKILL_DENIED:
        init_wood_slots(v, v->freq, 2.07f, 3.05f, 8.0f, 5.0f, 4.0f);
        break;
    case AUDIO_VOICE_GAME_OVER:
        init_string_modes(v, 220.0f, 260.0f);
        set_mode_slot(v, 3, 346.0f, 115.0f);
        set_mode_slot(v, 4, 62.0f * 1.10f, 350.0f);
        break;
    case AUDIO_VOICE_UI_CLICK: {
        const bool preview = v->param > 0.5f;
        init_wood_slots(v, v->freq, preview ? 1.97f : 1.83f, preview ? 3.19f : 3.11f, 7.0f, 5.0f,
                        4.0f);
        break;
    }
    case AUDIO_VOICE_WARD_BELL:
        init_bell_slots(v, 660.0f * v->param, 1.63f, 2.38f, 3.07f, 330.0f, 186.0f, 104.0f, 64.0f);
        break;
    case AUDIO_VOICE_PURIFY:
        set_svf_slot(v, 0, 720.0f, 0.87f);
        set_svf_slot(v, 1, 1750.0f, 1.0f);
        set_mode_slot(v, 2, 662.0f, 228.0f);
        set_mode_slot(v, 3, 1095.0f, 106.0f);
        break;
    case AUDIO_VOICE_BOSS_BREAK:
        set_svf_slot(v, 0, 1750.0f, 4.8f);
        set_svf_slot(v, 1, 2120.0f, 5.2f);
        set_svf_slot(v, 2, 680.0f, 2.2f);
        set_svf_slot(v, 3, 70.0f, 7.5f);
        set_svf_slot(v, 4, 220.0f, 0.75f);
        break;
    case AUDIO_VOICE_WARD_TAP:
        set_svf_slot(v, 0, 900.0f, 4.2f);
        set_svf_slot(v, 1, 1600.0f, 0.71f);
        break;
    case AUDIO_VOICE_ENEMY_LAUNCH_ARROW:
        set_mode_slot(v, 0, 225.0f, 70.0f);
        set_mode_slot(v, 1, 453.0f, 49.0f);
        set_mode_slot(v, 2, 709.0f, 31.0f);
        set_svf_slot(v, 3, 244.0f, 0.79f);
        set_svf_slot(v, 4, 1140.0f, 0.87f);
        break;
    case AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL:
        set_svf_slot(v, 0, 275.0f, 0.83f);
        set_svf_slot(v, 1, 590.0f, 0.82f);
        set_svf_slot(v, 2, 1470.0f, 1.05f);
        break;
    case AUDIO_VOICE_ENEMY_LAUNCH_STORM_ORB:
        set_svf_slot(v, 0, 580.0f, 0.83f);
        set_svf_slot(v, 1, 1360.0f, 1.0f);
        set_svf_slot(v, 2, 1990.0f, 0.91f);
        break;
    case AUDIO_VOICE_ENEMY_LAUNCH_WIND_SICKLE:
        set_svf_slot(v, 0, 950.0f, 0.92f);
        set_svf_slot(v, 1, 2290.0f, 1.04f);
        break;
    case AUDIO_VOICE_ENEMY_LAUNCH_BOUNCE_ORB:
        set_svf_slot(v, 0, 480.0f, 0.75f);
        set_svf_slot(v, 1, 1320.0f, 0.91f);
        set_mode_slot(v, 2, 286.0f, 88.0f);
        break;
    case AUDIO_VOICE_ENEMY_LAUNCH_OFUDA:
        set_svf_slot(v, 0, 1710.0f, 0.90f);
        set_svf_slot(v, 1, 820.0f, 0.81f);
        break;
    case AUDIO_VOICE_BOSS_TELEGRAPH: {
        float bf = 190.0f;
        float bw = 0.34f;
        boss_telegraph_tuning(v->param, &bf, &bw);
        (void)bw;
        set_svf_slot(v, 0, 270.0f, 0.81f);
        set_svf_slot(v, 1, 640.0f, 1.07f);
        set_svf_slot(v, 2, bf, 6.4f);
        set_mode_slot(v, 3, 1.42f * bf, 120.0f);
        break;
    }
    case AUDIO_VOICE_STORM_ZAP:
        set_svf_slot(v, 1, 1900.0f, 1.7f);
        break;
    case AUDIO_VOICE_CYCLONE_SWIRL:
    case AUDIO_VOICE_GALE_SLASH:
    case AUDIO_VOICE_NONE:
    default:
        break;
    }
}

/* A sweep that keeps bursting rolls on as quieter repeats instead of re-firing one full-level
 * crack; the gain rides in param so the voice never needs to see the shared chain counter. */
static void start_thunderburst_chain(AudioState *audio, AudioVoice *v, uint64_t now)
{
    if (now < audio->thunderburst_chain_until) {
        if (audio->thunderburst_chain < THUNDERBURST_CHAIN_MAX) {
            audio->thunderburst_chain++;
        }
    } else {
        audio->thunderburst_chain = 0;
    }
    audio->thunderburst_next_sample = add_sat_u64(now, THUNDERBURST_RETRIGGER_SAMPLES);
    audio->thunderburst_chain_until = add_sat_u64(now, THUNDERBURST_CHAIN_SAMPLES);
    if (v->param <= 0.0f) {
        v->param = 1.0f - 0.13f * (float)audio->thunderburst_chain;
    }
}

/* The limits use the render clock rather than the requested start: a voice for a later tick only
 * reaches here when the renderer gets to it, so per-tick and batched rendering check it at the
 * same sample, and a caller passing a stale start cannot slip past the gap. */
static AudioVoice *allocate_voice(AudioState *audio, AudioPendingVoice p)
{
    const AudioVoiceKind kind = p.kind;
    const uint64_t now = audio->samples_rendered;
    const AudioVoiceKind route = routing_kind(kind, p.clip);
    if (voice_rate_limited(audio, route, now) ||
        (kind == AUDIO_VOICE_SAMPLE && audio->bank_pcm == NULL)) {
        return NULL;
    }
    const int slot = pick_voice_slot(audio, p);
    if (slot < 0) {
        return NULL;
    }

    AudioVoice *v = &audio->voices[slot];
    memset(v, 0, sizeof *v);
    v->kind = kind;
    v->alert = p.alert;
    v->active = true;
    if (slot + 1 > audio->voice_high_water) {
        audio->voice_high_water = slot + 1;
    }
    v->start_sample = now;
    v->birth_seq = ++audio->voice_seq;
    v->env = 1.0f;
    v->freq = p.freq;
    v->param = p.param;
    /* Zero-initialized pending synth notes predate per-note gain. */
    v->gain = p.gain == 0 && kind != AUDIO_VOICE_SAMPLE ? 1.0f : p.gain;
    if (route == AUDIO_VOICE_THUNDERBURST) {
        start_thunderburst_chain(audio, v, now);
        if (kind == AUDIO_VOICE_SAMPLE) {
            v->gain *= v->param;
        }
    } else if (route == AUDIO_VOICE_STORM_ZAP) {
        audio->storm_zap_next_sample = add_sat_u64(now, STORM_ZAP_RETRIGGER_SAMPLES);
    } else {
        const int lidx = enemy_launch_index(route);
        if (lidx >= 0) {
            audio->enemy_launch_next_sample[lidx] = add_sat_u64(now, k_enemy_launch_gap[lidx]);
        }
    }
    if (kind == AUDIO_VOICE_SAMPLE) {
        v->clip = p.clip;
        v->ui = p.clip == SFX_GOAL || p.clip == SFX_SCROLL || p.clip == SFX_CLICK ||
                p.clip == SFX_STAMP || p.clip == SFX_DENIED;
        const AudioClip *clip = &k_audio_clips[p.clip];
        if (clip->tier == 6) {
            audio->cues.focus_until = now + MS_TO_SAMPLES(145);
        }
        /* Choosing at enqueue time could repeat the last audible take after a dropped voice. */
        if (clip->takes > 1) {
            const unsigned last = audio->last_take[p.clip];
            unsigned take = ink_rng_next(&audio->take_rng) % (clip->takes - (last != 0));
            if (last != 0 && take >= last - 1) {
                ++take;
            }
            audio->last_take[p.clip] = (uint8_t)(take + 1);
            v->take = (uint8_t)take;
        }
        return v;
    }
    init_voice_coeffs(v);
    return v;
}

static bool evict_optional_pending(AudioState *audio, AudioPendingVoice incoming)
{
    int32_t victim_launch = -1;
    int32_t victim_warn = -1;
    int32_t lower = -1;
    int lowest = voice_tier(incoming.kind, incoming.clip, incoming.alert);
    for (int32_t off = audio->pending_count - 1; off >= 0; --off) {
        const AudioPendingVoice q =
            audio->pending[(audio->pending_head + off) % AUDIO_PENDING_VOICE_CAP];
        const AudioVoiceKind k = q.kind;
        const int tier = voice_tier(k, q.clip, q.alert);
        if (tier < lowest) {
            lowest = tier;
            lower = off;
        }
        if (victim_launch < 0 && is_enemy_launch_kind(routing_kind(k, q.clip))) {
            victim_launch = off;
            break;
        }
        if (!q.alert && victim_warn < 0 && k == AUDIO_VOICE_BOSS_TELEGRAPH) {
            victim_warn = off;
        }
    }
    const int32_t victim = victim_launch >= 0 ? victim_launch
                           : victim_warn >= 0 ? victim_warn
                                              : lower;
    if (victim < 0) {
        return false;
    }
    for (int32_t off = victim; off + 1 < audio->pending_count; ++off) {
        const int32_t dst = (audio->pending_head + off) % AUDIO_PENDING_VOICE_CAP;
        const int32_t src = (audio->pending_head + off + 1) % AUDIO_PENDING_VOICE_CAP;
        audio->pending[dst] = audio->pending[src];
    }
    audio->pending_count--;
    return true;
}

/* Voices for later ticks wait here and take a slot only when their start sample is reached, so
 * per-kind caps and stealing see the same bank whether ticks are rendered one by one or in a
 * batch. */
static void schedule_voice(AudioState *audio, AudioPendingVoice p)
{
    if (p.start_sample <= audio->samples_rendered) {
        (void)allocate_voice(audio, p);
        return;
    }
    const AudioVoiceKind kind = p.kind;
    if (is_enemy_launch_kind(routing_kind(kind, p.clip))) {
        if (audio->pending_count >= AUDIO_PENDING_VOICE_CAP - 16) {
            return;
        }
    } else if (kind == AUDIO_VOICE_BOSS_TELEGRAPH && !p.alert) {
        if (audio->pending_count >= AUDIO_PENDING_VOICE_CAP - 8) {
            return;
        }
    } else if (audio->pending_count >= AUDIO_PENDING_VOICE_CAP) {
        if (!evict_optional_pending(audio, p)) {
            return;
        }
    }
    /* Kept in start order, because only the head is checked when voices come due: a phrase queues
     * notes ahead of time, and they must not hold back what the next tick plays. */
    int32_t at = audio->pending_count;
    while (at > 0) {
        const int32_t before = (audio->pending_head + at - 1) % AUDIO_PENDING_VOICE_CAP;
        if (audio->pending[before].start_sample <= p.start_sample) {
            break;
        }
        audio->pending[(before + 1) % AUDIO_PENDING_VOICE_CAP] = audio->pending[before];
        --at;
    }
    audio->pending[(audio->pending_head + at) % AUDIO_PENDING_VOICE_CAP] = p;
    audio->pending_count++;
}

void audio_sample_spawn(AudioState *audio, AudioSampleId clip, uint64_t at, float rate, float gain)
{
    if ((unsigned)clip >= SFX_COUNT || audio->bank_pcm == NULL || !isfinite(rate) ||
        !isfinite(gain)) {
        return;
    }
    const float spread =
        clip == SFX_FUSE || clip == SFX_DEFLECT || clip == SFX_IGNITE ? .065f : .004f;
    /* State-driven sounds start on the render clock, which can lag the event producer. */
    uint64_t *rng = clip == SFX_BRUSH || clip == SFX_FUSE || clip == SFX_SPIRITS ||
                            clip == SFX_HEARTBEAT || clip == SFX_OFFBEAT || clip == SFX_PULSE_KANE
                        ? &audio->ambience_rng
                        : &audio->cue_rng;
    rate += spread * (2 * ink_rng_f01(rng) - 1);
    gain *= .96f + .08f * ink_rng_f01(rng);
    schedule_voice(audio, (AudioPendingVoice){.kind = AUDIO_VOICE_SAMPLE,
                                              .clip = clip,
                                              .start_sample = at,
                                              .freq = ink_clampf(rate, .749154f, 1.33484f),
                                              .gain = gain * k_audio_clips[clip].gain});
}

void audio_voice_spawn_scaled(AudioState *audio, AudioVoiceKind kind, uint64_t at, float freq,
                              float param, float gain, bool alert)
{
    if (!is_valid_voice_kind(kind) || !isfinite(gain)) {
        return;
    }
    AudioPendingVoice p = {.kind = kind, .start_sample = at, .gain = gain, .alert = alert};
    sanitize_voice_tuning(kind, freq, param, &p.freq, &p.param);
    schedule_voice(audio, p);
}

void audio_voice_spawn(AudioState *audio, AudioVoiceKind kind, uint64_t start_sample, float freq,
                       float param)
{
    audio_voice_spawn_scaled(audio, kind, start_sample, freq, param, 1.0f, false);
}

void audio_voice_spawn_ui(AudioState *audio, AudioVoiceKind kind, float freq, float param)
{
    if (!is_valid_voice_kind(kind)) {
        return;
    }
    AudioPendingVoice p = {.kind = kind, .start_sample = audio->samples_rendered, .gain = 1.0f};
    sanitize_voice_tuning(kind, freq, param, &p.freq, &p.param);
    AudioVoice *v = allocate_voice(audio, p);
    if (v != NULL) {
        v->ui = true;
    }
}

void audio_voices_start_due(AudioState *audio)
{
    const uint64_t sample_idx = audio->samples_rendered;
    while (audio->pending_count > 0 &&
           audio->pending[audio->pending_head].start_sample <= sample_idx) {
        const AudioPendingVoice p = audio->pending[audio->pending_head];
        audio->pending_head = (audio->pending_head + 1) % AUDIO_PENDING_VOICE_CAP;
        audio->pending_count--;
        (void)allocate_voice(audio, p);
    }
}

typedef struct {
    int style;
    bool dry;
    bool surge;
    bool ccw;
} SkillFlavor;

/* param carries the caster's BrushStyleId plus AUDIO_SKILL_PARAM_* flags. */
static SkillFlavor skill_flavor(const AudioVoice *v)
{
    const int bits = (int)(ink_clampf(v->param, 0.0f, 31.0f) + 0.5f);
    return (SkillFlavor){
        .style = bits & 3,
        .dry = (bits & AUDIO_SKILL_PARAM_DRY) != 0,
        .surge = (bits & AUDIO_SKILL_PARAM_SURGE) != 0,
        .ccw = (bits & AUDIO_SKILL_PARAM_CCW) != 0,
    };
}

/* Past the 15-45 ms onset the skill filters drift slowly, so retuning every 16 samples stays far
 * below an audible step; the onset sweep itself needs the finer grid. */
static bool skill_control_tick(const AudioVoice *v)
{
    enum { ONSET = AUDIO_SAMPLE_RATE * 25 / 1000 };
    const uint32_t n = v->age - 1u;
    return (n & (n < (uint32_t)ONSET ? 1u : 15u)) == 0u;
}

/* Breath through two narrow resonators on the D Yo scale: a halo that rides the airflow. */
static float skill_surge_halo(AudioVoice *v, float pink)
{
    return step_svf_slot(v, 2, pink).bp * 0.10f + step_svf_slot(v, 3, pink).bp * 0.08f;
}

/* Two airflow bands spin around a rising-then-settling centre. Pink noise (and, when the
 * recorded loop is attached, a slowed read of it) excites them, so the vortex has body without
 * any audible oscillator. */
static float cyclone_swirl_sample(const AudioState *audio, AudioVoice *v, float nz)
{
    static const float k_lo[3] = {220.0f, 300.0f, 400.0f};
    static const float k_hi[3] = {640.0f, 820.0f, 1080.0f};
    static const float k_flow_rate[3] = {0.70f, 0.82f, 0.94f};
    const SkillFlavor fl = skill_flavor(v);
    const int style = fl.style < 3 ? fl.style : BRUSH_STYLE_EMBER;
    const float t = (float)v->age / (float)AUDIO_SAMPLE_RATE;

    const float onset = audio_smoothstep(0.0f, 0.003f, t);
    /* The vortex appears on the cast frame; a bloom that swells over ~90 ms reads as lag. */
    const float catch_in = 1.0f + 0.65f * (1.0f - audio_smoothstep(0.0f, 0.050f, t));
    if (t > 0.18f) {
        v->env *= 0.99984f;
    }
    const float sweep =
        audio_smoothstep(0.0f, 0.045f, t) * (1.0f - 0.45f * audio_smoothstep(0.06f, 0.95f, t));
    const float spin_step = fl.ccw ? ((2.4f + 2.2f * sweep) * 0.85f) : (2.4f + 2.2f * sweep);
    v->phase += spin_step / (float)AUDIO_SAMPLE_RATE;
    if (skill_control_tick(v)) {
        const float lift = 0.40f + 0.60f * sweep;
        const float spin = sinf(v->phase * k_two_pi);
        const float spin2 = sinf(v->phase * k_two_pi + 1.7f);
        const float thin = fl.dry ? 1.35f : 1.0f;
        const float base_lo = fl.ccw ? (k_lo[style] * 0.92f) : k_lo[style];
        const float base_hi = fl.ccw ? (k_hi[style] * 0.92f) : k_hi[style];
        const float lo = base_lo * thin * (1.0f + 0.85f * lift) * (1.0f + 0.16f * spin);
        const float hi = base_hi * thin * (1.0f + 0.30f * lift) * (1.0f - 0.14f * spin2);
        const float q = fl.dry ? 1.5f : 0.9f;
        set_svf_slot(v, 0, ink_clampf(lo, 220.0f, 1400.0f), q);
        set_svf_slot(v, 1, ink_clampf(hi, 220.0f, 1400.0f), q);
        if (v->age == 1u) {
            set_svf_slot(v, 2, 587.33f, 13.0f);
            set_svf_slot(v, 3, 880.00f, 14.0f);
            set_svf_slot(v, 4, fl.dry ? 2000.0f : 2600.0f, 0.71f);
        }
    }

    const float pink = audio_pink_step(&v->pink, nz);
    const bool has_flow = audio->brush_flow_pcm != NULL;
    float src = pink * (has_flow ? 1.0f : 1.6f);
    if (has_flow) {
        if (v->age == 1u) {
            v->sample_pos = (float)(audio->brush_flow_len / 6u);
        }
        src +=
            audio_pcm_read(audio->brush_flow_pcm, audio->brush_flow_len, v->sample_pos, 2048.0f) *
            1.1f;
        v->sample_pos += k_flow_rate[style] * (fl.dry ? 1.15f : 1.0f);
    }

    float body = step_svf_slot(v, 0, src).bp * 0.95f + step_svf_slot(v, 1, src).bp * 0.70f;
    if (fl.surge && !fl.dry) {
        body += skill_surge_halo(v, pink);
    }
    body = step_svf_slot(v, 4, body).lp;
    return body * onset * catch_in * v->env * (fl.dry ? 0.60f : 1.0f) * 0.85f;
}

/* A silk-fan stroke: the recorded swish, pitched per brush, over a velvet band of pink noise that
 * sweeps up and back down; low Q keeps the sweep from turning into a whistle. */
static float gale_slash_sample(const AudioState *audio, AudioVoice *v, float nz)
{
    static const float k_from[3] = {380.0f, 480.0f, 620.0f};
    static const float k_peak[3] = {1500.0f, 1900.0f, 2600.0f};
    static const float k_decay[3] = {0.99975f, 0.99970f, 0.99962f};
    static const float k_swish_rate[3] = {0.78f, 0.92f, 1.12f};
    const SkillFlavor fl = skill_flavor(v);
    const int style = fl.style < 3 ? fl.style : BRUSH_STYLE_EMBER;
    const float t = (float)v->age / (float)AUDIO_SAMPLE_RATE;

    const float onset = audio_smoothstep(0.0f, 0.003f, t);
    v->env *= k_decay[style];
    const bool has_swish = audio->brush_swish_pcm != NULL;
    if (skill_control_tick(v)) {
        const float rise = audio_smoothstep(0.0f, 0.015f, t);
        const float fall = audio_smoothstep(0.04f, 0.34f, t);
        const float centre =
            k_from[style] + (k_peak[style] - k_from[style]) * rise * (1.0f - 0.65f * fall);
        set_svf_slot(v, 0, centre * (fl.dry ? 1.25f : 1.0f), fl.dry ? 1.6f : 1.1f);
        set_svf_slot(v, 1, 1800.0f + 1400.0f * rise * (1.0f - fall), 0.71f);
        if (v->age == 1u) {
            set_svf_slot(v, 2, 440.00f, 13.0f);
            set_svf_slot(v, 3, 659.25f, 14.0f);
            set_svf_slot(v, 4, 520.0f, 0.71f);
        }
    }
    /* An air flick on the band, not a louder recording, so the procedural fallback is as prompt. */
    const float flick = 1.0f - audio_smoothstep(0.0f, 0.022f, t);

    const float pink = audio_pink_step(&v->pink, nz);
    float body = step_svf_slot(v, 0, pink).bp * (has_swish ? 1.5f : 2.6f) * (1.0f + 0.55f * flick);
    if (has_swish) {
        if (v->age == 1u) {
            v->sample_pos = (float)audio->brush_swish_onset;
        }
        const float sw =
            audio_pcm_read(audio->brush_swish_pcm, audio->brush_swish_len, v->sample_pos, 512.0f);
        v->sample_pos += k_swish_rate[style] * (fl.dry ? 1.12f : 1.0f);
        body += step_svf_slot(v, 1, sw).lp * 1.15f;
    }
    if (fl.surge && !fl.dry) {
        body += skill_surge_halo(v, pink);
    }
    if (fl.dry) {
        body = step_svf_slot(v, 4, body).hp;
    }
    return body * onset * v->env * (fl.dry ? 0.62f : 1.0f) * 0.95f;
}

static float step_single_voice(const AudioState *audio, AudioVoice *v, float nz)
{
    const float sr = (float)AUDIO_SAMPLE_RATE;
    float out = 0.0f;
    v->age++;
    const uint32_t n = v->age - 1u;
    const float t_ms = 1000.0f * (float)n / sr;

    switch (v->kind) {
    case AUDIO_VOICE_KILL_TAIKO: {
        const float sig = step_drum(v, n, t_ms, nz, 136.0f, 0.15f, 12.0f, 155.0f, 0.39f);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(170), 0.43f, sig);
        break;
    }
    case AUDIO_VOICE_CHAIN_KOTO: {
        const float h = hband_step(v, k_lp1_540, k_lp1_3450, nz);
        const StringNote note = {.onset_sample = 0u, .freq_hz = v->freq, .weight = 1.0f};
        const float sig = step_string_phrase(v, n, h, 178.0f, 0.82f, true, &note, 1);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(200), 0.23f, sig);
        break;
    }
    case AUDIO_VOICE_DEFLECT_BAMBOO: {
        const float sig = step_wood(v, n, t_ms, nz);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(70), 0.78f, sig);
        break;
    }
    case AUDIO_VOICE_SLAM_TAIKO: {
        const float sig = step_drum(v, n, t_ms, nz, 79.0f, 0.19f, 16.0f, 245.0f, 0.47f);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(260), 0.57f, sig);
        break;
    }
    case AUDIO_VOICE_IGNITE_FLAME: {
        const float p = audio_pink_step(&v->pink, nz);
        const float e = ember_excite(nz);
        const float sig =
            1.05f * step_svf_slot(v, 0, p).bp * win_w(0.0f, 8.0f, 22.0f, 225.0f, t_ms) +
            0.56f * step_svf_slot(v, 1, p).bp * win_w(0.0f, 5.0f, 28.0f, 185.0f, t_ms) +
            0.65f * step_svf_slot(v, 2, e).bp * win_w(0.0f, 2.0f, 30.0f, 142.0f, t_ms);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(235), 0.76f, sig);
        break;
    }
    case AUDIO_VOICE_STORM_ZAP: {
        /* Pink static through two band-passes and no oscillator: raw white noise and 2-3.5 kHz
         * sines whine once zaps overlap, and even a low decaying sine ping reads as a toy blip. */
        const float t_sec = (float)v->age / sr;
        const float onset = audio_smoothstep(0.0f, 0.002f, t_sec);
        const float pink = audio_pink_step(&v->pink, nz);
        if (skill_control_tick(v)) {
            set_svf_slot(v, 0, 950.0f + 450.0f * v->env, 1.35f);
        }
        const float body = step_svf_slot(v, 0, pink).bp;
        const float sizzle = step_svf_slot(v, 1, pink).bp * (v->env * v->env);
        out = (body + sizzle) * onset * v->env * 0.78f;
        v->env *= 0.99905f;
        break;
    }
    case AUDIO_VOICE_THUNDERBURST: {
        const float k = (v->param > 0.0f && v->param <= 1.0f) ? v->param : 1.0f;
        const float p = audio_pink_step(&v->pink, nz);
        const float drum = step_drum(v, n, t_ms, nz, 63.0f, 0.18f, 17.0f, 310.0f, 0.22f);
        const float rumble =
            0.80f * step_svf_slot(v, 2, p).bp * win_w(0.0f, 8.0f, 45.0f, 290.0f, t_ms);
        const float snap =
            0.66f * k * step_svf_slot(v, 3, p).bp * win_w(0.0f, 1.2f, 7.0f, 49.0f, t_ms);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(330), 0.62f * k, drum + rumble + snap);
        break;
    }
    case AUDIO_VOICE_CATACLYSM: {
        static const StringNote k_notes[3] = {
            {.onset_sample = MS_TO_SAMPLES(92), .freq_hz = 392.00f, .weight = 0.34f},
            {.onset_sample = MS_TO_SAMPLES(180), .freq_hz = 440.00f, .weight = 0.34f},
            {.onset_sample = MS_TO_SAMPLES(270), .freq_hz = 587.33f, .weight = 0.34f},
        };
        const float h = hband_step(v, k_lp1_540, k_lp1_3450, nz);
        const float drum =
            0.73f * step_one_mode_drum(v, 4, n, t_ms, h, 60.0f, 0.15f, 16.0f, 370.0f, 0.30f);
        const float j = n == 0u ? 1.0f : 0.0f;
        const float gong =
            step_mode_slot(v, 3, 0.34f, j + 0.014f * h * win_w(0.0f, 0.3f, 1.6f, 5.0f, t_ms)) *
            win_s(0.0f, 0.65f, t_ms);
        const float koto = step_string_phrase(v, n, h, 225.0f, 0.71f, false, k_notes, 3);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(690), 0.83f, drum + gong + koto);
        break;
    }
    case AUDIO_VOICE_WIND_HOWL: {
        const float p = audio_pink_step(&v->pink, nz);
        if (n > 0u && (n & 15u) == 0u) {
            const float hc = 140.0f * win_w(0.0f, 180.0f, 320.0f, 680.0f, t_ms);
            set_svf_slot(v, 0, 260.0f + 0.95f * hc, 1.0f);
            set_svf_slot(v, 1, 760.0f + 2.2f * hc, 0.82f);
        }
        const float env_w = win_w(0.0f, 75.0f, 180.0f, 700.0f, t_ms);
        const float sig =
            env_w * (1.03f * step_svf_slot(v, 0, p).bp + 0.80f * step_svf_slot(v, 1, p).bp +
                     0.19f * step_svf_slot(v, 2, p).bp * win_s(24.0f, 120.0f, t_ms));
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(715), 0.90f, sig);
        break;
    }
    case AUDIO_VOICE_CYCLONE_SWIRL:
        out = cyclone_swirl_sample(audio, v, nz);
        break;
    case AUDIO_VOICE_GALE_SLASH:
        out = gale_slash_sample(audio, v, nz);
        break;
    case AUDIO_VOICE_ORB_DROP: {
        const float h = hband_step(v, k_lp1_500, k_lp1_4250, nz);
        const float j0 = n == 0u ? 1.0f : 0.0f;
        const float j11 = (n == MS_TO_SAMPLES(11) && !v->releasing) ? 1.0f : 0.0f;
        const float splash = 0.44f * h * win_w(0.0f, 0.25f, 1.3f, 5.4f, t_ms);
        const float m0 = step_mode_slot(
            v, 0, 0.57f, j0 + 0.022f * h * win_w(0.0f, 0.3f, 2.0f, 6.0f, t_ms) + 0.14f * j11);
        const float m1 = step_mode_slot(v, 1, 0.24f, 0.70f * j0);
        const float m2 = step_mode_slot(v, 2, 0.16f, 0.43f * j0);
        const float sig = (splash + m0 + m1 + m2) * win_s(0.0f, 0.50f, t_ms);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(118), 0.205f, sig);
        break;
    }
    case AUDIO_VOICE_SHRINE_GONG: {
        const float h = hband_step(v, k_lp1_420, k_lp1_3920, nz);
        const float sig = step_bell_with_h(v, n, t_ms, h);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(950), 0.61f, sig);
        break;
    }
    case AUDIO_VOICE_SURGE_KOTO: {
        static const StringNote k_notes[4] = {
            {.onset_sample = 0u, .freq_hz = 392.00f, .weight = 1.00f},
            {.onset_sample = MS_TO_SAMPLES(76), .freq_hz = 440.00f, .weight = 0.85f},
            {.onset_sample = MS_TO_SAMPLES(155), .freq_hz = 493.88f, .weight = 0.74f},
            {.onset_sample = MS_TO_SAMPLES(230), .freq_hz = 587.33f, .weight = 0.87f},
        };
        const float h = hband_step(v, k_lp1_540, k_lp1_3450, nz);
        const float sig = step_string_phrase(v, n, h, 229.0f, 1.0f, true, k_notes, 4);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(490), 0.33f, sig);
        break;
    }
    case AUDIO_VOICE_BOSS_TAIKO: {
        const float sig = step_drum(v, n, t_ms, nz, 67.0f, 0.16f, 19.0f, 530.0f, 0.39f);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(560), 0.68f, sig);
        break;
    }
    case AUDIO_VOICE_WAVE_CLEAR: {
        const uint32_t hit2_n = MS_TO_SAMPLES(33);
        const float h = hband_step(v, k_lp1_420, k_lp1_3920, nz);
        const float j1 = n == 0u ? 1.0f : 0.0f;
        const float u1 = j1 + 0.014f * h * win_w(0.0f, 0.3f, 1.6f, 5.0f, t_ms);
        const float b1 = (step_mode_slot(v, 0, 0.55f, u1) + step_mode_slot(v, 1, 0.20f, u1) +
                          0.60f * 0.28f * h * win_w(0.0f, 0.3f, 2.0f, 7.0f, t_ms)) *
                         win_s(0.0f, 0.65f, t_ms);
        if (n == hit2_n && !v->releasing) {
            v->phase = 1.0f;
        }
        float b2 = 0.0f;
        if (v->phase > 0.5f && n >= hit2_n) {
            const uint32_t ln2 = n - hit2_n;
            const float lt2 = 1000.0f * (float)ln2 / sr;
            const float j2 = ln2 == 0u ? 1.0f : 0.0f;
            const float u2 = j2 + 0.014f * h * win_w(0.0f, 0.3f, 1.6f, 5.0f, lt2);
            b2 = (step_mode_slot(v, 2, 0.52f, u2) + step_mode_slot(v, 3, 0.19f, u2) +
                  0.60f * 0.28f * h * win_w(0.0f, 0.3f, 2.0f, 7.0f, lt2)) *
                 win_s(0.0f, 0.65f, lt2);
        }
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(535), 0.46f, b1 + b2);
        break;
    }
    case AUDIO_VOICE_ACT_CLEAR: {
        static const StringNote k_notes[5] = {
            {.onset_sample = MS_TO_SAMPLES(36), .freq_hz = 392.00f, .weight = 0.75f},
            {.onset_sample = MS_TO_SAMPLES(134), .freq_hz = 440.00f, .weight = 0.74f},
            {.onset_sample = MS_TO_SAMPLES(228), .freq_hz = 493.88f, .weight = 0.69f},
            {.onset_sample = MS_TO_SAMPLES(326), .freq_hz = 587.33f, .weight = 0.73f},
            {.onset_sample = MS_TO_SAMPLES(434), .freq_hz = 783.99f, .weight = 0.84f},
        };
        const float h = hband_step(v, k_lp1_540, k_lp1_3450, nz);
        const float drum =
            0.65f * step_one_mode_drum(v, 4, n, t_ms, h, 92.0f, 0.12f, 13.0f, 264.0f, 0.33f);
        const float koto = step_string_phrase(v, n, h, 266.0f, 0.90f, true, k_notes, 5);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(735), 0.53f, drum + koto);
        break;
    }
    case AUDIO_VOICE_REWARD_PICK: {
        const float wood = step_wood(v, n, t_ms, nz);
        const float j14 = (n == MS_TO_SAMPLES(14) && !v->releasing) ? 1.0f : 0.0f;
        const float seal = step_mode_slot(v, 3, 0.34f, 0.77f * j14);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(137), 0.51f, wood + seal);
        break;
    }
    case AUDIO_VOICE_REWARD_REROLL: {
        const float p = audio_pink_step(&v->pink, nz);
        if (n == MS_TO_SAMPLES(22) && !v->releasing) {
            v->phase = 1.0f;
        }
        const float flick2 =
            v->phase > 0.5f ? (0.63f * win_w(22.0f, 24.0f, 28.0f, 46.0f, t_ms)) : 0.0f;
        const float sig =
            1.18f * step_svf_slot(v, 0, p).bp * win_w(0.0f, 3.0f, 10.0f, 74.0f, t_ms) +
            0.80f * step_svf_slot(v, 1, nz).bp * (win_w(0.0f, 0.8f, 3.0f, 12.0f, t_ms) + flick2);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(85), 0.66f, sig);
        break;
    }
    case AUDIO_VOICE_PART_BREAK: {
        const float h = hband_step(v, k_lp1_420, k_lp1_3920, nz);
        const float bell = step_bell_with_h(v, n, t_ms, h);
        const float j = n == 0u ? 1.0f : 0.0f;
        const float low = step_mode_slot(v, 4, 0.36f, j);
        const float crack = 0.33f * h * win_w(2.0f, 3.0f, 8.0f, 20.0f, t_ms);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(192), 0.58f, bell + low + crack);
        break;
    }
    case AUDIO_VOICE_SKILL_DENIED: {
        const float sig = step_wood(v, n, t_ms, nz);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(54), 0.63f, sig);
        break;
    }
    case AUDIO_VOICE_GAME_OVER: {
        static const StringNote k_notes[3] = {
            {.onset_sample = 0u, .freq_hz = 220.00f, .weight = 0.78f},
            {.onset_sample = MS_TO_SAMPLES(207), .freq_hz = 164.81f, .weight = 0.68f},
            {.onset_sample = MS_TO_SAMPLES(431), .freq_hz = 146.83f, .weight = 0.60f},
        };
        const float h = hband_step(v, k_lp1_540, k_lp1_3450, nz);
        const float drum =
            0.57f * step_one_mode_drum(v, 4, n, t_ms, h, 62.0f, 0.10f, 17.0f, 350.0f, 0.19f);
        const float koto = step_string_phrase(v, n, h, 260.0f, 0.63f, true, k_notes, 3);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(775), 0.54f, drum + koto);
        break;
    }
    case AUDIO_VOICE_UI_CLICK: {
        const float sig = step_wood(v, n, t_ms, nz);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(47), 0.47f, sig);
        break;
    }
    case AUDIO_VOICE_WARD_BELL: {
        const float h = hband_step(v, k_lp1_420, k_lp1_3920, nz);
        const float sig = step_bell_with_h(v, n, t_ms, h);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(380), 0.42f, sig);
        break;
    }
    case AUDIO_VOICE_PURIFY: {
        const float p = audio_pink_step(&v->pink, nz);
        if (n > 0u && (n & 15u) == 0u && t_ms <= 66.0f) {
            set_svf_slot(v, 0, 720.0f + 620.0f * win_s(0.0f, 64.0f, t_ms), 0.87f);
        }
        const float air =
            1.11f * step_svf_slot(v, 0, p).bp * win_w(0.0f, 17.0f, 89.0f, 255.0f, t_ms) +
            0.55f * step_svf_slot(v, 1, p).bp * win_w(0.0f, 19.0f, 69.0f, 186.0f, t_ms);
        const uint32_t bell_n = MS_TO_SAMPLES(44);
        if (n == bell_n && !v->releasing) {
            v->phase = 1.0f;
        }
        float bell = 0.0f;
        if (v->phase > 0.5f && n >= bell_n) {
            const uint32_t lb = n - bell_n;
            const float lt_b = 1000.0f * (float)lb / sr;
            const float jb = lb == 0u ? 1.0f : 0.0f;
            bell = (step_mode_slot(v, 2, 0.17f, 0.81f * jb) +
                    step_mode_slot(v, 3, 0.086f, 0.80f * jb)) *
                   win_s(0.0f, 0.65f, lt_b);
        }
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(310), 0.66f, air + bell);
        break;
    }
    case AUDIO_VOICE_BOSS_BREAK: {
        /* Acoustic hyoshigi wood clacks + soft 70 Hz taiko resonator (no pure-sine oscillator).
         * param >= 0.75: full Break (double clack 90 ms apart + taiko thump).
         * param < 0.75: light extend clack (single strike at scaled gain). */
        const float t_sec = (float)n / sr;
        const bool full_break = v->param >= 0.75f;
        const float gain = (v->param > 0.0f && v->param <= 1.0f) ? v->param : 1.0f;
        const float pink = audio_pink_step(&v->pink, nz);

        const uint32_t clack2_n = MS_TO_SAMPLES(90);
        if (full_break && n == clack2_n && !v->releasing) {
            v->phase = 1.0f;
        }
        const float c1 = audio_smoothstep(0.0f, 0.0012f, t_sec) * exp_decay(t_sec, 0.010f);
        float c2 = 0.0f;
        if (full_break && v->phase > 0.5f && n >= clack2_n) {
            const float t2 = (float)(n - clack2_n) / sr;
            c2 = audio_smoothstep(0.0f, 0.0012f, t2) * exp_decay(t2, 0.011f) * 0.92f;
        }
        const float clack_exc = pink * (c1 + c2);
        const float hi_wood =
            step_svf_slot(v, 0, clack_exc).bp * 0.58f + step_svf_slot(v, 1, clack_exc).bp * 0.36f;
        const float lo_wood = step_svf_slot(v, 2, clack_exc).bp * 0.42f;
        const float clack = hi_wood + lo_wood;

        float thump = 0.0f;
        if (full_break) {
            const float mallet =
                audio_smoothstep(0.0f, 0.0015f, t_sec) * exp_decay(t_sec, 0.010f) * pink * 1.8f;
            const float body = step_svf_slot(v, 3, mallet).bp;
            const float warm = step_svf_slot(v, 4, body).lp;
            thump = warm * exp_decay(t_sec, 0.180f) * 1.15f;
        }
        const uint32_t dur = full_break ? MS_TO_SAMPLES(550) : MS_TO_SAMPLES(140);
        out = apply_tail_and_retire(v, n, dur, gain, clack * 0.34f + thump * 0.36f);
        break;
    }
    case AUDIO_VOICE_WARD_TAP: {
        /* Muted wooden ward tap (900 Hz band-pass noise resonator, no pure sine). */
        const float t_sec = (float)n / sr;
        const float gain = (v->param > 0.0f && v->param <= 1.0f) ? v->param : 0.3f;
        const float pink = audio_pink_step(&v->pink, nz);
        const float tap_env = audio_smoothstep(0.0f, 0.0012f, t_sec) * exp_decay(t_sec, 0.013f);
        const float wood = step_svf_slot(v, 0, pink * tap_env).bp;
        const float damp = step_svf_slot(v, 1, wood).lp;
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(120), gain * 0.85f, damp);
        break;
    }
    case AUDIO_VOICE_ENEMY_LAUNCH_ARROW: {
        const float h = hband_step(v, k_lp1_180, k_lp1_2350, nz);
        const float p = audio_pink_step(&v->pink, nz);
        if (n > 0u && (n & 15u) == 0u) {
            const float air_f = 1140.0f + 1020.0f * win_w(0.0f, 17.0f, 22.0f, 70.0f, t_ms);
            set_svf_slot(v, 4, air_f, 0.87f);
        }
        const float j = n == 0u ? 1.0f : 0.0f;
        const float u = j + 0.018f * h * win_w(0.0f, 0.25f, 1.5f, 3.8f, t_ms);
        const float str = step_mode_slot(v, 0, 0.50f, u) + step_mode_slot(v, 1, 0.26f, u) +
                          step_mode_slot(v, 2, 0.14f, u);
        const float bow = 0.92f * step_svf_slot(v, 3, p).bp * win_w(0.0f, 0.9f, 3.0f, 21.0f, t_ms);
        const float air =
            1.05f * step_svf_slot(v, 4, p).bp * win_w(2.0f, 12.0f, 28.0f, 82.0f, t_ms);
        const float sig = (str + bow + air) * win_s(0.0f, 0.36f, t_ms);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(94), 0.155f, sig);
        break;
    }
    case AUDIO_VOICE_ENEMY_LAUNCH_FIREBALL: {
        const float p = audio_pink_step(&v->pink, nz);
        const float e = ember_excite(nz);
        const float sig =
            1.72f * step_svf_slot(v, 0, p).bp * win_w(0.0f, 8.0f, 18.0f, 99.0f, t_ms) +
            0.62f * step_svf_slot(v, 1, p).bp * win_w(0.0f, 9.0f, 17.0f, 72.0f, t_ms) +
            0.58f * step_svf_slot(v, 2, e).bp * win_w(2.0f, 6.0f, 21.0f, 74.0f, t_ms);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(110), 0.27f, sig);
        break;
    }
    case AUDIO_VOICE_ENEMY_LAUNCH_STORM_ORB: {
        const float p = audio_pink_step(&v->pink, nz);
        const float e = ember_excite(nz);
        const float sig =
            1.13f * step_svf_slot(v, 0, p).bp * win_w(0.0f, 4.0f, 19.0f, 80.0f, t_ms) +
            1.22f * step_svf_slot(v, 1, e).bp * win_w(0.0f, 1.5f, 14.0f, 50.0f, t_ms) +
            0.65f * step_svf_slot(v, 2, nz).bp * win_w(0.0f, 1.1f, 4.0f, 13.0f, t_ms);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(90), 0.27f, sig);
        break;
    }
    case AUDIO_VOICE_ENEMY_LAUNCH_WIND_SICKLE: {
        const float p = audio_pink_step(&v->pink, nz);
        if (n > 0u && (n & 15u) == 0u) {
            const float wf = 950.0f + 970.0f * win_w(0.0f, 12.0f, 20.0f, 66.0f, t_ms);
            set_svf_slot(v, 0, wf, 0.92f);
        }
        const float sig =
            1.53f * step_svf_slot(v, 0, p).bp * win_w(0.0f, 6.0f, 20.0f, 82.0f, t_ms) +
            0.61f * step_svf_slot(v, 1, nz).bp * win_w(0.0f, 1.2f, 5.0f, 19.0f, t_ms);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(94), 0.29f, sig);
        break;
    }
    case AUDIO_VOICE_ENEMY_LAUNCH_BOUNCE_ORB: {
        const float p = audio_pink_step(&v->pink, nz);
        const float e = ember_excite(nz);
        const float j = n == 0u ? 1.0f : 0.0f;
        const float sig =
            0.91f * step_svf_slot(v, 0, p).bp * win_w(0.0f, 5.0f, 20.0f, 84.0f, t_ms) +
            0.94f * step_svf_slot(v, 1, e).bp * win_w(0.0f, 3.0f, 22.0f, 66.0f, t_ms) +
            step_mode_slot(v, 2, 0.31f, j);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(97), 0.225f, sig);
        break;
    }
    case AUDIO_VOICE_ENEMY_LAUNCH_OFUDA: {
        const float p = audio_pink_step(&v->pink, nz);
        if (n == MS_TO_SAMPLES(17) && !v->releasing) {
            v->phase = 1.0f;
        }
        const float flutter =
            v->phase > 0.5f ? (0.57f * win_w(17.0f, 19.0f, 22.0f, 33.0f, t_ms)) : 0.0f;
        const float sig =
            1.24f * step_svf_slot(v, 0, nz).bp * (win_w(0.0f, 0.7f, 2.9f, 12.0f, t_ms) + flutter) +
            0.90f * step_svf_slot(v, 1, p).bp * win_w(0.0f, 5.0f, 20.0f, 77.0f, t_ms);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(87), 0.26f, sig);
        break;
    }
    case AUDIO_VOICE_BOSS_TELEGRAPH: {
        const float p = audio_pink_step(&v->pink, nz);
        float bf = 190.0f;
        float bw = 0.34f;
        boss_telegraph_tuning(v->param, &bf, &bw);
        (void)bf;
        const float breath = win_w(0.0f, 46.0f, 105.0f, 290.0f, t_ms) *
                             (1.20f * step_svf_slot(v, 0, p).bp +
                              0.62f * step_svf_slot(v, 1, p).bp + bw * step_svf_slot(v, 2, p).bp);
        const uint32_t knock_n = MS_TO_SAMPLES(27);
        const float j27 = (n == knock_n && !v->releasing) ? 1.0f : 0.0f;
        const float wood = 0.23f * step_mode_slot(v, 3, 1.0f, j27) * win_s(27.0f, 28.0f, t_ms);
        out = apply_tail_and_retire(v, n, MS_TO_SAMPLES(305), 0.24f, breath + wood);
        break;
    }
    default:
        v->active = false;
        return 0.0f;
    }

    if (v->releasing) {
        v->env *= 0.9985f;
    }
    if (v->phase > 1000.0f) {
        v->phase -= 1000.0f;
    }
    if (v->phase2 > 1000.0f) {
        v->phase2 -= 1000.0f;
    }
    if (v->env < 0.0008f || v->age > (uint32_t)(AUDIO_SAMPLE_RATE * 3)) {
        v->active = false;
    }
    return out;
}

static void render_voice(const AudioState *audio, AudioVoice *v, const float *nz, float *out, int n)
{
    if (v->kind == AUDIO_VOICE_SAMPLE) {
        const AudioClip *clip = &k_audio_clips[v->clip];
        const int16_t *pcm =
            audio->bank_pcm + clip->offset + v->take * (clip->frames + AUDIO_BANK_GAP);
        const float duck = clip->tier <= 4 ? 1 - audio->cues.attenuation : 1;
        const float gain =
            v->gain * duck * (clip->tier == 0 ? audio_music_gain(audio) : 1.0f) / 32768.0f;
        for (int i = 0; i < n; ++i) {
            const uint32_t j = (uint32_t)v->sample_pos;
            if (j >= clip->frames - 1u || v->env < 0.0008f) {
                v->active = false;
                break;
            }
            const float x =
                (float)pcm[j] + (v->sample_pos - (float)j) * (float)(pcm[j + 1] - pcm[j]);
            out[i] += x * gain * v->env;
            v->sample_pos += v->freq;
            ++v->age;
            if (v->releasing) {
                v->env *= .994f;
            }
        }
        return;
    }
    for (int i = 0; i < n && v->active; ++i) {
        out[i] += step_single_voice(audio, v, nz[i]) * v->gain;
    }
}

void audio_voices_block(AudioState *audio, const float *nz, float *out, int n)
{
    const bool focus = audio->samples_rendered < audio->cues.focus_until;
    const float target = focus ? .62f : 0;
    audio->cues.attenuation += (target - audio->cues.attenuation) * n * (focus ? .004f : .00045f);
    if (!focus && audio->cues.attenuation < .0001f) {
        audio->cues.attenuation = 0;
    }
    float launch[AUDIO_BLOCK_SAMPLES] = {0.0f};
    bool any_launch = false;
    int32_t hw = audio->voice_high_water;
    if (hw > AUDIO_MAX_VOICES) {
        hw = AUDIO_MAX_VOICES;
    }
    int32_t last_active = -1;
    for (int i = 0; i < hw; ++i) {
        AudioVoice *v = &audio->voices[i];
        if (!v->active) {
            continue;
        }
        if (is_enemy_launch_kind(routing_kind(v->kind, v->clip))) {
            any_launch = true;
            render_voice(audio, v, nz, launch, n);
        } else {
            render_voice(audio, v, nz, out, n);
        }
        if (v->active) {
            last_active = i;
        }
    }
    audio->voice_high_water = last_active + 1;
    if (any_launch) {
        for (int i = 0; i < n; ++i) {
            out[i] += LAUNCH_BUS_CEILING * audio_tanh(launch[i] / LAUNCH_BUS_CEILING);
        }
    }
}
