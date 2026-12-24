#include "motion_lerp.h"

#include <math.h>
#include <stddef.h>

/* Faster than any dash or shot in the game (up to 32 px per tick), so a longer step is a teleport
 * such as a burrowed diver surfacing elsewhere, and sweeping it across the screen would be wrong.
 */
static const float k_teleport_px = 64.0f;

void motion_lerp_reset(MotionLerp *m)
{
    if (m != NULL) {
        m->valid = false;
        m->count = 0;
        m->patch_count = 0;
        m->ryu_slot = -1;
    }
}

void motion_lerp_capture(MotionLerp *m, const GameState *g)
{
    if (m == NULL || g == NULL) {
        return;
    }
    m->valid = true;
    m->tick = g->ticks;
    m->count = g->ecs.high_water;
    for (uint32_t i = 0; i < m->count; ++i) {
        m->alive[i] = g->ecs.alive[i] != 0 && (g->ecs.comp_mask[i] & COMP_TRANSFORM) != 0;
        m->gen[i] = g->ecs.gen[i];
        m->pos[i] = (GameVec2){g->comps.transform[i].x, g->comps.transform[i].y};
    }
}

static bool same_point(GameVec2 a, GameVec2 b) { return a.x == b.x && a.y == b.y; }

static bool can_blend(const MotionLerp *m, const GameState *g, uint32_t i, GameVec2 cur)
{
    if (!m->alive[i] || g->ecs.alive[i] == 0 || m->gen[i] != g->ecs.gen[i] ||
        (g->ecs.comp_mask[i] & COMP_TRANSFORM) == 0 || same_point(m->pos[i], cur)) {
        return false;
    }
    const float dx = cur.x - m->pos[i].x;
    const float dy = cur.y - m->pos[i].y;
    return dx * dx + dy * dy <= k_teleport_px * k_teleport_px;
}

void motion_lerp_apply(MotionLerp *m, GameState *g, float alpha)
{
    if (m == NULL || g == NULL) {
        return;
    }
    m->patch_count = 0;
    m->ryu_slot = -1;
    /* A reset, a new run or a paused game breaks the tick chain; the current state is drawn. */
    if (!m->valid || !(alpha > 0.0f && alpha < 1.0f) || g->ticks != m->tick + 1u) {
        return;
    }
    const uint32_t n = m->count < g->ecs.high_water ? m->count : g->ecs.high_water;
    for (uint32_t i = 0; i < n; ++i) {
        TransformComp *tr = &g->comps.transform[i];
        const GameVec2 cur = {tr->x, tr->y};
        if (!can_blend(m, g, i, cur)) {
            continue;
        }
        const GameVec2 mid = {m->pos[i].x + (cur.x - m->pos[i].x) * alpha,
                              m->pos[i].y + (cur.y - m->pos[i].y) * alpha};
        MotionPatch *p = &m->patch[m->patch_count++];
        *p = (MotionPatch){.index = i, .trail_slot = -1, .pos = cur};
        tr->x = mid.x;
        tr->y = mid.y;

        /* A trail tip left at the tick position would stick out ahead of the drawn head. */
        ProjComp *pr = &g->comps.proj[i];
        if ((g->ecs.comp_mask[i] & COMP_PROJ) != 0 && pr->trail_n > 0 &&
            pr->trail_n <= PROJ_TRAIL_LEN && same_point(pr->trail[pr->trail_n - 1], cur)) {
            p->trail_slot = pr->trail_n - 1;
            pr->trail[p->trail_slot] = mid;
        }
        RyuBodyState *ryu = &g->ryu_body;
        if (ryu->head_id.index == i && ryu->head_id.gen == g->ecs.gen[i] && ryu->trail_count > 0 &&
            ryu->trail_head >= 0 && ryu->trail_head < GAME_RYU_TRAIL_CAP &&
            same_point(ryu->trail[ryu->trail_head], cur)) {
            m->ryu_slot = ryu->trail_head;
            m->ryu_pos = cur;
            ryu->trail[m->ryu_slot] = mid;
        }
    }
}

void motion_lerp_restore(MotionLerp *m, GameState *g)
{
    if (m == NULL || g == NULL) {
        return;
    }
    for (uint32_t k = 0; k < m->patch_count; ++k) {
        const MotionPatch *p = &m->patch[k];
        g->comps.transform[p->index].x = p->pos.x;
        g->comps.transform[p->index].y = p->pos.y;
        if (p->trail_slot >= 0) {
            g->comps.proj[p->index].trail[p->trail_slot] = p->pos;
        }
    }
    if (m->ryu_slot >= 0) {
        g->ryu_body.trail[m->ryu_slot] = m->ryu_pos;
    }
    m->patch_count = 0;
    m->ryu_slot = -1;
}
