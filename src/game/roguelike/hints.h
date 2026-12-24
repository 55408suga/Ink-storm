#ifndef INK_GAME_HINTS_H
#define INK_GAME_HINTS_H

#include "game.h"

void hints_check_tick(GameState *g);
/* For hints about the reward screen itself, where hints_check_tick does not run. */
void hints_check_offer(GameState *g);

#endif
