#ifndef INK_GAME_DIFFICULTY_H
#define INK_GAME_DIFFICULTY_H

#include "game.h"

DifficultyMods difficulty_neutral(void);
/* Folds config.rank and run.omen into internal.diff; call after either changes. */
void difficulty_recompute(GameState *g);

#endif
