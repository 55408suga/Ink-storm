#ifndef INK_GAME_OMENS_H
#define INK_GAME_OMENS_H

#include "game.h"

#define OMEN_WIND_SEGMENT_S 8.0f
#define OMEN_WIND_WARN_S 1.5f

/* 凶兆 choice, shown inside RUN_PHASE_REWARD as REWARD_KIND_OMEN after the upgrade pick. */
bool omens_offer_due(const GameState *g, int32_t next_wave_index);
void omens_generate_offer(GameState *g);
bool omens_pick(GameState *g, int32_t choice_index);
/* Grants the active omen's boon and returns the run to OMEN_CALM. */
void omens_on_wave_clear(GameState *g);
/* Per-tick part of an active omen (荒風). */
void omens_step(GameState *g);
/* Announces a turn of the wild wind; the only part of the omen that runs during hitstop. */
void omens_watch_wind(GameState *g);
/* Unit direction the 荒風 blows in `phase_t` seconds into the current wave. */
GameVec2 omens_wind_dir(const GameState *g, float phase_t);

#endif
