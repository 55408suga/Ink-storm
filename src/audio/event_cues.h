#ifndef INK_AUDIO_EVENT_CUES_H
#define INK_AUDIO_EVENT_CUES_H

#include "audio.h"

#include <stdbool.h>
#include <stdint.h>

struct GameState;

/* Per-tick limits: one tick can carry dozens of deflects from a single 円相. */
typedef struct {
    bool deflect_played;
    bool just_played;
    bool blast_played;
    bool guard_played;
} AudioCueTick;

/* Phrases for the events that have no voice of their own, built from existing instruments with
 * fixed delays. Returns false for events the caller still has to handle. */
bool audio_cue_event(AudioState *audio, const struct GameState *game, int32_t event_index,
                     uint64_t at_sample, AudioCueTick *tick);
/* Koto pitch for the chain: climbs the scale, then circles through a phrase that lands on D and A
 * every five kills instead of repeating the top note. */
float audio_chain_note(int32_t chain);
/* Pitch ratio for the next ink orb; quick pickups step up, a pause starts over. */
float audio_next_orb_pitch(AudioState *audio, uint64_t at_sample);

#endif
