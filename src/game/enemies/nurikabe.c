#include "core.h"
#include "enemies/enemy_defs.h"

#include <math.h>
#include <stddef.h>

void nurikabe_spawn(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || en == NULL) {
        return;
    }
    en->phase = (int32_t)(ink_rng_f01(&g->rng) * 6283.0f);
}

void nurikabe_step(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    const StatusComp *st = game_status(g, id);
    if (tr == NULL || vel == NULL || st == NULL || st->stun_t > 0.0f) {
        return;
    }
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    tr->facing = atan2f(sy - tr->y, sx - tr->x);
    vel->vx += (cosf(tr->facing) * 60.0f - vel->vx) * 2.0f * INK_FIXED_DT;
    vel->vy += (sinf(tr->facing) * 60.0f - vel->vy) * 2.0f * INK_FIXED_DT;
}
