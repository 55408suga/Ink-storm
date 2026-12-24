#ifndef INK_GAME_ENSO_H
#define INK_GAME_ENSO_H

#include "game.h"

/* 円相: closing a loop with one brush stroke seals everything inside it. Call once per tick after
 * the stroke was applied; `painting` is false on ticks without a wet stroke. */
void enso_step(GameState *g, float px, float py, float x, float y, bool painting);
void enso_reset(GameState *g);

#endif
