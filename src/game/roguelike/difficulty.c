#include "roguelike/difficulty.h"

#include <stddef.h>

DifficultyMods difficulty_neutral(void)
{
    return (DifficultyMods){
        .proj_speed_mul = 1.0f,
        .attack_cd_mul = 1.0f,
        .enemy_hp_mul = 1.0f,
        .boss_hp_mul = 1.0f,
        .boss_cd_mul = 1.0f,
        .spawn_interval_mul = 1.0f,
        .quota_mul = 1.0f,
        .ink_regen_mul = 1.0f,
        .score_mul = 1.0f,
        .crystal_mul = 1.0f,
        .min_elite_act = 1,
    };
}

void difficulty_recompute(GameState *g)
{
    if (g != NULL) {
        g->internal.diff = difficulty_neutral();
    }
}
