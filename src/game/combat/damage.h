#ifndef INK_GAME_DAMAGE_H
#define INK_GAME_DAMAGE_H

#include "game.h"

#include <stdint.h>

#define COMBAT_ORB_INK_VALUE 10
#define COMBAT_CHAIN_INK_PER_STEP 3.0f
#define COMBAT_CHAIN_INK_CAP 3

int32_t combat_apply_damage_f(GameState *g, EntityId target, float base_dmg, uint32_t dmg_flags,
                              float kx, float ky);
int32_t combat_apply_damage(GameState *g, EntityId target, int32_t base_dmg, uint32_t dmg_flags,
                            float kx, float ky);
int32_t combat_apply_damage_no_stagger(GameState *g, EntityId target, int32_t base_dmg,
                                       uint32_t dmg_flags, float kx, float ky);
/* Grace the current chain still gets per kill: game_chain_grace() shortened by its length. */
float combat_chain_grace(const GameState *g);
void combat_damage_shrine(GameState *g, float source_x, float source_y, int32_t dmg);

EntityId combat_spawn_orb(GameState *g, float x, float y);
void combat_physics_and_slams_step(GameState *g);
void combat_orbs_step(GameState *g);
void combat_begin_wave_aftermath(GameState *g);

#endif
