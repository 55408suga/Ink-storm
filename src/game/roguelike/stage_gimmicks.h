#ifndef INK_GAME_STAGE_GIMMICKS_H
#define INK_GAME_STAGE_GIMMICKS_H

#include "game.h"

#include <stdint.h>

void stage_gimmicks_setup_act(GameState *g, int32_t act_index);
void stage_gimmicks_step(GameState *g);
void stage_gimmicks_spawn_tengu_feather(GameState *g, EntityId owner_id, float x, float y);
void stage_gimmicks_clear_tengu_feathers(GameState *g);
bool stage_gimmicks_activate_tengu_feather(GameState *g, EntityId id);
/* 神域加護: call once a returned shot has moved and before it may hit, so a foe standing right
 * behind the gate still meets the blessed shot. */
void stage_gimmicks_bless_crossing(GameState *g, EntityId shot, GameVec2 from);
void stage_gimmicks_ignite_nearest_pillar(GameState *g, float x, float y, GimmickElemKind elem);

#endif
