#include "core.h"
#include "ink_prims.h"
#include "render_internal.h"

#include <stddef.h>

bool render_draw_yokai(RenderState *r, const GameState *g, EntityId id, uint32_t seed,
                       int act_index, float alpha)
{
    (void)act_index;
    const TransformComp *tr = game_transform(g, id);
    const EnemyComp *en = game_enemy(g, id);
    if (r == NULL || tr == NULL || en == NULL || en->def_id < ENEMY_HITODAMA ||
        en->def_id > ENEMY_NURIKABE) {
        return false;
    }
    ink_wash(r, (Vector2){tr->x, tr->y}, tr->radius, tr->radius, 0.2f,
             (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.85f * alpha}, 2, seed);
    return true;
}
