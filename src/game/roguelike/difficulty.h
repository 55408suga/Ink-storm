#ifndef INK_GAME_DIFFICULTY_H
#define INK_GAME_DIFFICULTY_H

#include "game.h"

DifficultyMods difficulty_neutral(void);
/* Cumulative hardships of 位階 0..META_MAX_RANK, one per step (TEXT_RANK_*). */
DifficultyMods difficulty_for_rank(int32_t rank);
/* Pressure ramp of the main campaign; endless acts stay untouched. */
void difficulty_apply_stage(DifficultyMods *d, int32_t act_index, int32_t wave_index);
void difficulty_apply_omen(DifficultyMods *d, OmenId omen);
/* Folds config.rank, the wave's place in the run and run.omen into internal.diff; call after any
 * of them changes. */
void difficulty_recompute(GameState *g);

#endif
