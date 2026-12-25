#ifndef INK_AUDIO_SYNTH_VOICES_H
#define INK_AUDIO_SYNTH_VOICES_H

#include "audio.h"

#include <stdbool.h>
#include <stdint.h>

extern const float k_yo_scale[8];

void audio_voice_spawn(AudioState *audio, AudioVoiceKind kind, uint64_t start_sample, float freq,
                       float param);
void audio_sample_spawn(AudioState *audio, AudioSampleId clip, uint64_t at, float rate, float gain);
void audio_voice_spawn_scaled(AudioState *audio, AudioVoiceKind kind, uint64_t at, float freq,
                              float param, float gain, bool alert);
void audio_voice_spawn_ui(AudioState *audio, AudioVoiceKind kind, float freq, float param);
/* Starts every queued voice due at or before the current sample. */
void audio_voices_start_due(AudioState *audio);
/* All *_block functions render n samples from audio->samples_rendered on; nz is the tick's shared
 * white noise. Voices and brush add into out, the BGM bed overwrites it. */
void audio_voices_block(AudioState *audio, const float *nz, float *out, int n);
void audio_bgm_block(AudioState *audio, const float *nz, float *out, int n);
/* Samples until the running crossfade ends, 0 when there is none. */
int32_t audio_bgm_fade_samples_left(const AudioState *audio);
void audio_bgm_apply_track(AudioState *audio, BgmTrack next);
void audio_brush_block(AudioState *audio, float *out, int n);
void audio_brush_init_coeffs(AudioState *audio);
void audio_brush_reset_dsp(AudioState *audio);
bool audio_brush_validate_finite(const AudioState *audio);

#endif
