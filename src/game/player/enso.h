#ifndef INK_GAME_ENSO_H
#define INK_GAME_ENSO_H

#include "game.h"

#define ENSO_SPACING_PX 18.0f
#define ENSO_CLOSE_PX 26.0f
/* Lifting the brush with a gap this small closes the loop with a straight line. */
#define ENSO_LIFT_PX 72.0f
/* The guide shows while the gap is below this share of the drawn arc (or ENSO_GUIDE_MIN_PX). */
#define ENSO_GUIDE_ARC_SHARE 0.35f
#define ENSO_GUIDE_MIN_PX 96.0f
#define ENSO_MIN_ARC_PX 220.0f
#define ENSO_MIN_AREA_PX2 5000.0f
#define ENSO_MAX_AREA_PX2 260000.0f
/* 4*pi*area / perimeter^2: 1 for a circle, 0.60 for an equilateral triangle, 0.45 for a 5:1 oval.
 * Back-and-forth deflection strokes stay below 0.50, wobbly loops above it. */
#define ENSO_MIN_ROUNDNESS 0.50f
#define ENSO_CD_S 2.5f
/* A loop that also takes in the shrine seals only when it catches at least this many. */
#define ENSO_SHRINE_MIN_CATCH 3
/* A loop closed this early still seals; the early part is added to the next cooldown. */
#define ENSO_CD_BUFFER_S 0.20f
#define ENSO_SHOWCASE_COUNT 3

/* 円相: closing a loop with one brush stroke seals everything inside it. Call once per tick after
 * the stroke was applied; `painting` is false on ticks without a wet stroke. */
void enso_step(GameState *g, float px, float py, float x, float y, bool painting);
void enso_reset(GameState *g);

/* (90 / equivalent radius)^1.5 from 0.15 to 1.5. It scales damage, stun, mark time, knockback and
 * the crowd bonus alike. */
float enso_strength(float area_px2);
float enso_damage(float strength, int32_t captured, bool boss_like);
float enso_shot_power(float strength, int32_t captured);
float enso_hitstop(int32_t captured);

#endif
