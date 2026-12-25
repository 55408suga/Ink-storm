#ifndef INK_GAME_OUGI_H
#define INK_GAME_OUGI_H

#include "roguelike/upgrades.h"

/* 奥義 effects. upgrades.c forwards every hook here after the owned upgrades and relics ran. */
bool roguelike_grant_ougi(GameState *g, OugiId id);
void ougi_apply_modifiers(const GameState *g, RunModifiers *mods);
void ougi_on_cyclone(GameState *g, float x, float y);
void ougi_on_kill(GameState *g, EntityId victim, float x, float y, uint32_t dmg_flags);
/* Runs after the combat systems, so g->events still holds this tick's slams, zaps and pickups. */
void ougi_on_tick(GameState *g, float dt);

/* 無我の境: foe AI (and with it every attack and boss timer) sits out the held ticks, and the pace
 * window around the movement systems shortens what foes and hostile shots travelled in between.
 * Fluid, player, knocked-back foes and returned shots keep full speed. */
typedef struct {
    bool active;
    uint32_t count;
    EntityId ids[ECS_MAX_ENTITIES];
    GameVec2 from[ECS_MAX_ENTITIES];
} OugiPace;

bool ougi_foes_held(const GameState *g);
void ougi_pace_begin(const GameState *g, OugiPace *pace);
void ougi_pace_end(GameState *g, const OugiPace *pace);

#endif
