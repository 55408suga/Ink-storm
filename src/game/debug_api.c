#include "game.h"

#include "combat/damage.h"
#include "enemies/enemy_defs.h"
#include "enemies/projectiles.h"
#include "roguelike/waves.h"

#include <stddef.h>

EntityId game_debug_spawn_enemy(GameState *g, EnemyDefId def, float x, float y)
{
    return enemy_spawn(g, def, x, y);
}

EntityId game_debug_spawn_projectile(GameState *g, ProjKind kind, float x, float y, float vx,
                                     float vy)
{
    return projectiles_spawn(g, kind, x, y, vx, vy);
}

EntityId game_debug_spawn_orb(GameState *g, float x, float y) { return combat_spawn_orb(g, x, y); }

void game_debug_start_act(GameState *g, int32_t act_index)
{
    if (g == NULL || act_index < 0 || act_index >= META_MAX_BEST_ACT) {
        return;
    }
    g->run.act_index = act_index;
    g->run.endless_loop = act_index / GAME_MAIN_ACT_COUNT;
    g->run.wave_index = 0;
    g->internal.act_prepared = false;
    waves_prepare_act(g);
    g->phase = RUN_PHASE_ACT_TRANSITION;
    g->phase_t = 0.0f;
}

void game_debug_start_wave(GameState *g, int32_t wave_index) { waves_start_wave(g, wave_index); }

void game_debug_force_wave_clear(GameState *g)
{
    if (g == NULL || g->phase != RUN_PHASE_PLAYING) {
        return;
    }
    if (g->run.wave_index == GAME_BOSS_WAVE_INDEX) {
        if (g->run.boss_id.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, g->run.boss_id)) {
            if (g->ryu_body.head_id.index == g->run.boss_id.index &&
                g->ryu_body.head_id.gen == g->run.boss_id.gen) {
                for (int32_t k = 0; k < GAME_RYU_ORB_COUNT; ++k) {
                    const EntityId orb = g->ryu_body.orb_ids[k];
                    if (orb.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, orb)) {
                        ecs_destroy(&g->ecs, orb);
                    }
                }
                g->ryu_body.orb_broken_mask = 0x7u;
            }
            BossComp *boss = game_boss_mut(g, g->run.boss_id);
            HealthComp *hp = game_health_mut(g, g->run.boss_id);
            const EnemyComp *en = game_enemy(g, g->run.boss_id);
            if (boss != NULL && hp != NULL && en != NULL) {
                /* Phases cannot be skipped by damage, so start from the last one. */
                boss->phase_idx = en->def_id == ENEMY_BOSS_RYU ? 2 : 1;
                boss->burst = 0.0f;
                hp->invuln_t = 0.0f;
                hp->hp = 1;
                (void)combat_apply_damage(g, g->run.boss_id, 1, DMG_PHYSICAL, 0.0f, 0.0f);
            }
        }
    } else {
        g->run.wave_kills = g->run.wave_quota;
    }
}
