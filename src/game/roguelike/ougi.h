#ifndef INK_GAME_OUGI_H
#define INK_GAME_OUGI_H

#include "roguelike/upgrades.h"

/* 奥義 effects. upgrades.c forwards every hook here after the owned upgrades and relics ran. */
bool roguelike_grant_ougi(GameState *g, OugiId id);
void ougi_apply_modifiers(const GameState *g, RunModifiers *mods);
void ougi_on_cyclone(GameState *g, float x, float y);
void ougi_on_kill(GameState *g, EntityId victim, float x, float y, uint32_t dmg_flags);
void ougi_on_reaction(GameState *g, ReactionKind kind, float x, float y, float intensity);
/* Runs after the combat systems, so g->events still holds this tick's slams, zaps and pickups. */
void ougi_on_tick(GameState *g, float dt);

#endif
