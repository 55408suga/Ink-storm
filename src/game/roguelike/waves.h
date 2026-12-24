#ifndef INK_GAME_WAVES_H
#define INK_GAME_WAVES_H

#include "game.h"

#include <stdint.h>

typedef struct {
    EnemyDefId def_id;
    float x, y;
} FormationSlot;

void waves_prepare_act(GameState *g);
void waves_start_wave(GameState *g, int32_t wave_index);
void waves_step_spawns(GameState *g);
/* A normal wave was cleared: a shrine at half health or less recovers 1. */
void waves_on_clear(GameState *g);

/* Where member `idx` of the announced or running formation lands; false past its last member or
 * while no formation is up. Known from EV_FORMATION on, 0.9 s before the first member. */
bool waves_formation_slot(const GameState *g, int32_t idx, FormationSlot *out);

int32_t waves_count_alive_escorts(const GameState *g);
EntityId waves_spawn_summoned_escort(GameState *g, EnemyDefId def_id, float x, float y);
EntityId waves_spawn_intruder_boss(GameState *g, bool is_boss_wave);

#endif
