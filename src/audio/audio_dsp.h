#ifndef INK_AUDIO_DSP_H
#define INK_AUDIO_DSP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Trapezoidal (TPT) state-variable filter; cutoff and Q are clamped so per-sample modulation
 * stays stable at any setting. */
typedef struct {
    float ic1eq;
    float ic2eq;
} AudioSvf;

typedef struct {
    float lp;
    float bp;
    float hp;
} AudioSvfOut;

/* Paul Kellet's refined pink-noise filter (-3 dB/oct). */
typedef struct {
    float b[7];
} AudioPink;

/* Two-pole smoothed noise: a slow random drift with roughly unit spread. */
typedef struct {
    float y1;
    float y2;
} AudioWalk;

/* Two Hann-windowed read heads half a grain apart over a window of a borrowed PCM loop. Each head
 * jumps to a fresh random offset only while its window is at zero, so the loop never clicks. */
typedef struct {
    uint32_t start;
    uint32_t span;
    float grain_len;
    float ph[2];
    float base[2];
} AudioGrainLoop;

typedef struct {
    float k;
    float a1;
    float a2;
    float a3;
} AudioSvfCoeffs;

/* The rate and noise-gain correction a walk needs at one speed; worked out at control rate. */
typedef struct {
    float a;
    float norm;
} AudioWalkCoeffs;

AudioSvfCoeffs audio_svf_make_coeffs(float cutoff_hz, float q);
AudioWalkCoeffs audio_walk_make_coeffs(float hz);
void audio_grain_setup(AudioGrainLoop *g, size_t pcm_len, float start_frac, float end_frac,
                       float grain_samples);
float audio_grain_step(AudioGrainLoop *g, const int16_t *pcm, size_t pcm_len, float rate,
                       uint64_t *rng);
/* One-shot read in [-1, 1]: silent outside the buffer, faded over its last `fade` samples so a
 * read that runs off the end never clicks. */
float audio_pcm_read(const int16_t *pcm, size_t pcm_len, float pos, float fade);

static inline float audio_clamp(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float audio_smoothstep(float edge0, float edge1, float x)
{
    if (x <= edge0) {
        return 0.0f;
    }
    if (x >= edge1) {
        return 1.0f;
    }
    const float t = (x - edge0) / (edge1 - edge0);
    return t * t * (3.0f - 2.0f * t);
}

static inline AudioSvfOut audio_svf_step_coeffs(AudioSvf *f, float in, AudioSvfCoeffs c)
{
    const float v3 = in - f->ic2eq;
    const float v1 = c.a1 * f->ic1eq + c.a2 * v3;
    const float v2 = f->ic2eq + c.a2 * f->ic1eq + c.a3 * v3;
    f->ic1eq = 2.0f * v1 - f->ic1eq;
    f->ic2eq = 2.0f * v2 - f->ic2eq;
    return (AudioSvfOut){.lp = v2, .bp = v1, .hp = in - c.k * v1 - v2};
}

static inline float audio_pink_step(AudioPink *p, float white)
{
    p->b[0] = 0.99886f * p->b[0] + white * 0.0555179f;
    p->b[1] = 0.99332f * p->b[1] + white * 0.0750759f;
    p->b[2] = 0.96900f * p->b[2] + white * 0.1538520f;
    p->b[3] = 0.86650f * p->b[3] + white * 0.3104856f;
    p->b[4] = 0.55000f * p->b[4] + white * 0.5329522f;
    p->b[5] = -0.7616f * p->b[5] - white * 0.0168980f;
    const float out =
        (p->b[0] + p->b[1] + p->b[2] + p->b[3] + p->b[4] + p->b[5] + p->b[6] + white * 0.5362f) *
        0.11f;
    p->b[6] = white * 0.115926f;
    return out;
}

static inline float audio_walk_step(AudioWalk *w, float white, AudioWalkCoeffs k)
{
    w->y1 += k.a * (white - w->y1);
    w->y2 += k.a * (w->y1 - w->y2);
    return audio_clamp(w->y2 * k.norm, -1.5f, 1.5f);
}

/* 7/6 Pade form: within 4e-6 of tanhf below 3 and flat at 1 past 4.97, for one division. */
static inline float audio_tanh(float x)
{
    const float c = audio_clamp(x, -4.97f, 4.97f);
    const float x2 = c * c;
    const float num = c * (135135.0f + x2 * (17325.0f + x2 * (378.0f + x2)));
    const float den = 135135.0f + x2 * (62370.0f + x2 * (3150.0f + x2 * 28.0f));
    return audio_clamp(num / den, -1.0f, 1.0f);
}

bool audio_svf_finite(const AudioSvf *f);
bool audio_pink_finite(const AudioPink *p);
bool audio_walk_finite(const AudioWalk *w);
bool audio_grain_finite(const AudioGrainLoop *g);

#endif
