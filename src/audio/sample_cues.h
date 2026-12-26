#ifndef INK_SAMPLE_CUES_H
#define INK_SAMPLE_CUES_H

#include "audio.h"
#include "game_events.h"

bool audio_sample_event(AudioState *audio, const GameEvent *ev, const struct GameState *game,
                        uint64_t at);
void audio_cue_snapshot(AudioTickState *st, const struct GameState *game);
void audio_cue_tick(AudioState *audio, const AudioTickState *st);
void audio_cue_beat(AudioState *audio);

#endif
