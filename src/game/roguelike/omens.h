#ifndef INK_GAME_OMENS_H
#define INK_GAME_OMENS_H

#include "game.h"

/* 凶兆 choice, shown inside RUN_PHASE_REWARD as REWARD_KIND_OMEN after the upgrade pick. */
bool omens_offer_due(const GameState *g, int32_t next_wave_index);
void omens_generate_offer(GameState *g);
bool omens_pick(GameState *g, int32_t choice_index);
/* Grants the active omen's boon and returns the run to OMEN_CALM. */
void omens_on_wave_clear(GameState *g);

#endif
