#include "roguelike/stage_gimmicks.h"

#include "combat/damage.h"
#include "core.h"
#include "enemies/boss_break.h"
#include "enemies/projectiles.h"

#include <math.h>
#include <stddef.h>

static void spawn_spirit_pillar(GameState *g, float x, float y)
{
    fluid_set_solid_circle(&g->fluid, x, y, 16.0f, true);
    const EntityId id = game_spawn_entity(g, COMP_TRANSFORM | COMP_GIMMICK);
    if (id.index == ECS_INVALID_INDEX) {
        return;
    }
    TransformComp *tr = game_transform_mut(g, id);
    if (tr != NULL) {
        tr->x = x;
        tr->y = y;
        tr->radius = 16.0f;
    }
    GimmickComp *gim = game_gimmick_mut(g, id);
    if (gim != NULL) {
        gim->kind = (int32_t)GIMMICK_SPIRIT_PILLAR;
        gim->elem_kind = (int32_t)GIMMICK_ELEM_NONE;
        gim->timer = 0.0f;
        gim->param_a = 0.0f;
        gim->param_b = 0.0f;
    }
}

void stage_gimmicks_setup_act(GameState *g, int32_t act_index)
{
    if (g == NULL) {
        return;
    }

    fluid_clear_solids(&g->fluid);
    g->internal.wind_timer = 0.0f;
    g->internal.wind_telegraph_t = 0.0f;
    g->internal.wind_active_t = 0.0f;
    g->internal.wind_dir = 0;

    /* Clear any leftover spirit pillar entities if setup is called directly. */
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            continue;
        }
        const GimmickComp *gim = game_gimmick(g, id);
        if (gim != NULL && gim->kind == (int32_t)GIMMICK_SPIRIT_PILLAR) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);

    const int32_t stage_act = act_index < 0 ? 0 : (act_index % GAME_MAIN_ACT_COUNT);
    if (stage_act == 1) {
        /* Act 2 (and endless cycle 1): Two Torii gates + four rock pillars. */
        fluid_set_solid_rect(&g->fluid, 376.0f, 320.0f, 16.0f, 16.0f, true);
        fluid_set_solid_rect(&g->fluid, 376.0f, 384.0f, 16.0f, 16.0f, true);
        fluid_set_solid_rect(&g->fluid, 888.0f, 320.0f, 16.0f, 16.0f, true);
        fluid_set_solid_rect(&g->fluid, 888.0f, 384.0f, 16.0f, 16.0f, true);

        fluid_set_solid_circle(&g->fluid, 340.0f, 190.0f, 24.0f, true);
        fluid_set_solid_circle(&g->fluid, 940.0f, 190.0f, 24.0f, true);
        fluid_set_solid_circle(&g->fluid, 340.0f, 530.0f, 24.0f, true);
        fluid_set_solid_circle(&g->fluid, 940.0f, 530.0f, 24.0f, true);
    } else if (stage_act == 2) {
        /* Act 3 (and endless cycle 2): Two upper rock pillars + three Spirit Pillars. */
        fluid_set_solid_circle(&g->fluid, 340.0f, 190.0f, 24.0f, true);
        fluid_set_solid_circle(&g->fluid, 940.0f, 190.0f, 24.0f, true);

        spawn_spirit_pillar(g, 640.0f, 130.0f);
        spawn_spirit_pillar(g, 441.0f, 475.0f);
        spawn_spirit_pillar(g, 839.0f, 475.0f);

        /* Mountain wind starts with period=12.0s; first telegraph at 10.5s. */
        g->internal.wind_timer = 12.0f - 1.5f;
        g->internal.wind_telegraph_t = 0.0f;
        g->internal.wind_active_t = 0.0f;
        g->internal.wind_dir = 0;
    }
}

static void inject_pillar_pulse(GameState *g, float x, float y, GimmickElemKind elem)
{
    float dye[FLUID_MAX_CHANNELS] = {0};
    if (elem == GIMMICK_ELEM_FIRE) {
        dye[1] = 0.50f;
    } else if (elem == GIMMICK_ELEM_STORM) {
        dye[2] = 0.50f;
    } else {
        return;
    }
    fluid_splat(&g->fluid, x, y, GAME_PX_TO_CELLS(32.0f), 0.0f, 0.0f, dye);
}

static float spirit_pillar_pulse_interval(const GameState *g)
{
    if (g != NULL && g->run.boss_id.index != ECS_INVALID_INDEX &&
        ecs_is_alive(&g->ecs, g->run.boss_id)) {
        const EnemyComp *ben = game_enemy(g, g->run.boss_id);
        const BossComp *bb = game_boss(g, g->run.boss_id);
        if (ben != NULL && ben->def_id == ENEMY_BOSS_RYU && bb != NULL) {
            if (bb->phase_idx >= 2) {
                return 0.30f;
            }
            if (bb->phase_idx >= 1) {
                return 0.36f;
            }
        }
    }
    return 0.50f;
}

static void step_spirit_pillar(GameState *g, const TransformComp *tr, GimmickComp *gim)
{
    const float *fire_ch = fluid_channel_const(&g->fluid, 1);
    const float *storm_ch = fluid_channel_const(&g->fluid, 2);
    if (fire_ch == NULL || storm_ch == NULL) {
        return;
    }

    const float pulse_dt = spirit_pillar_pulse_interval(g);
    const float max_r = 28.0f;
    const int reach = fluid_cell_reach(max_r);
    const int cx = (int)(tr->x / FLUID_CELL_PX);
    const int cy = (int)(tr->y / FLUID_CELL_PX);
    const int x0 = cx - reach < 1 ? 1 : cx - reach;
    const int x1 = cx + reach > FLUID_W - 2 ? FLUID_W - 2 : cx + reach;
    const int y0 = cy - reach < 1 ? 1 : cy - reach;
    const int y1 = cy + reach > FLUID_H - 2 ? FLUID_H - 2 : cy + reach;

    float max_fire = 0.0f;
    float max_storm = 0.0f;
    const float min_r2 = 16.0f * 16.0f;
    const float max_r2 = max_r * max_r;

    for (int gy = y0; gy <= y1; ++gy) {
        const float cell_y = ((float)gy + 0.5f) * FLUID_CELL_PX;
        const float dy = cell_y - tr->y;
        const int row = gy * FLUID_W;
        for (int gx = x0; gx <= x1; ++gx) {
            const int idx = row + gx;
            if (g->fluid.solid[idx] != 0) {
                continue;
            }
            const float cell_x = ((float)gx + 0.5f) * FLUID_CELL_PX;
            const float dx = cell_x - tr->x;
            const float d2 = dx * dx + dy * dy;
            if (d2 <= min_r2 || d2 > max_r2) {
                continue;
            }
            const float fv = fire_ch[idx];
            const float sv = storm_ch[idx];
            if (isfinite(fv) && fv > max_fire) {
                max_fire = fv;
            }
            if (isfinite(sv) && sv > max_storm) {
                max_storm = sv;
            }
        }
    }

    if (max_fire > 0.40f || max_storm > 0.40f) {
        const GimmickElemKind incoming =
            (max_fire >= max_storm && max_fire > 0.40f) ? GIMMICK_ELEM_FIRE : GIMMICK_ELEM_STORM;
        const bool switching = (gim->timer <= 0.0f || gim->elem_kind != (int32_t)incoming);
        gim->elem_kind = (int32_t)incoming;
        gim->timer = 6.0f;
        if (switching) {
            gim->param_a = pulse_dt;
            inject_pillar_pulse(g, tr->x, tr->y, incoming);
        } else {
            gim->param_a -= INK_FIXED_DT;
            if (gim->param_a <= 1e-4f) {
                gim->param_a += pulse_dt;
                inject_pillar_pulse(g, tr->x, tr->y, incoming);
            }
        }
    } else if (gim->timer > 0.0f) {
        gim->timer -= INK_FIXED_DT;
        gim->param_a -= INK_FIXED_DT;
        if (gim->param_a <= 1e-4f) {
            gim->param_a += pulse_dt;
            inject_pillar_pulse(g, tr->x, tr->y, (GimmickElemKind)gim->elem_kind);
        }
        if (gim->timer <= 1e-4f) {
            gim->timer = 0.0f;
            gim->elem_kind = (int32_t)GIMMICK_ELEM_NONE;
            gim->param_a = 0.0f;
        }
    }
}

void stage_gimmicks_ignite_nearest_pillar(GameState *g, float x, float y, GimmickElemKind elem)
{
    if (g == NULL || (elem != GIMMICK_ELEM_FIRE && elem != GIMMICK_ELEM_STORM)) {
        return;
    }
    EntityId best = {ECS_INVALID_INDEX, 0};
    float best_d2 = 1e18f;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        const GimmickComp *gim = game_gimmick(g, id);
        if (tr == NULL || gim == NULL || gim->kind != (int32_t)GIMMICK_SPIRIT_PILLAR) {
            continue;
        }
        if (gim->timer > 0.0f) {
            continue;
        }
        const float dx = tr->x - x;
        const float dy = tr->y - y;
        const float d2 = dx * dx + dy * dy;
        if (d2 < best_d2) {
            best_d2 = d2;
            best = id;
        }
    }
    if (best.index != ECS_INVALID_INDEX) {
        const TransformComp *tr = game_transform(g, best);
        GimmickComp *gim = game_gimmick_mut(g, best);
        if (tr != NULL && gim != NULL) {
            gim->elem_kind = (int32_t)elem;
            gim->timer = 6.0f;
            gim->param_a = spirit_pillar_pulse_interval(g);
            inject_pillar_pulse(g, tr->x, tr->y, elem);
        }
    }
}

static bool feather_pos_is_clear(const GameState *g, float x, float y, float sx, float sy)
{
    if (x < 120.0f || x > (float)INK_SCREEN_W - 120.0f || y < 110.0f ||
        y > (float)INK_SCREEN_H - 160.0f) {
        return false;
    }
    const float dx = x - sx;
    const float dy = y - sy;
    if (dx * dx + dy * dy < 155.0f * 155.0f) {
        return false;
    }
    if (fluid_is_solid(&g->fluid, x, y)) {
        return false;
    }
    static const float k_clear_off[8][2] = {
        {12.0f, 0.0f}, {-12.0f, 0.0f}, {0.0f, 12.0f}, {0.0f, -12.0f},
        {8.5f, 8.5f},  {-8.5f, 8.5f},  {8.5f, -8.5f}, {-8.5f, -8.5f},
    };
    for (int k = 0; k < 8; ++k) {
        if (fluid_is_solid(&g->fluid, x + k_clear_off[k][0], y + k_clear_off[k][1])) {
            return false;
        }
    }
    return true;
}

void stage_gimmicks_spawn_tengu_feather(GameState *g, EntityId owner_id, float x, float y)
{
    if (g == NULL || !isfinite(x) || !isfinite(y)) {
        return;
    }
    int32_t active_feathers = 0;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            continue;
        }
        const GimmickComp *gim = game_gimmick(g, id);
        if (gim != NULL && gim->kind == (int32_t)GIMMICK_TENGU_FEATHER) {
            ++active_feathers;
        }
    }
    if (active_feathers >= 2) {
        return;
    }

    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    float fx = ink_clampf(x, 120.0f, (float)INK_SCREEN_W - 120.0f);
    float fy = ink_clampf(y, 110.0f, (float)INK_SCREEN_H - 160.0f);
    const float dx = fx - sx;
    const float dy = fy - sy;
    const float dist = hypotf(dx, dy);
    if (dist < 155.0f) {
        const float ux = dist > 1e-4f ? dx / dist : 0.0f;
        const float uy = dist > 1e-4f ? dy / dist : -1.0f;
        fx = ink_clampf(sx + ux * 160.0f, 120.0f, (float)INK_SCREEN_W - 120.0f);
        fy = ink_clampf(sy + uy * 160.0f, 110.0f, (float)INK_SCREEN_H - 160.0f);
    }
    if (!feather_pos_is_clear(g, fx, fy, sx, sy)) {
        bool found = false;
        static const float k_rings[4] = {24.0f, 48.0f, 72.0f, 96.0f};
        for (int r = 0; r < 4 && !found; ++r) {
            for (int a = 0; a < 12; ++a) {
                const float ang = ((float)a * 6.2831853f) / 12.0f;
                const float cx = fx + cosf(ang) * k_rings[r];
                const float cy = fy + sinf(ang) * k_rings[r];
                if (feather_pos_is_clear(g, cx, cy, sx, sy)) {
                    fx = cx;
                    fy = cy;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            return;
        }
    }

    const EntityId id = game_spawn_entity(g, COMP_TRANSFORM | COMP_GIMMICK);
    if (id.index == ECS_INVALID_INDEX) {
        return;
    }
    TransformComp *tr = game_transform_mut(g, id);
    if (tr != NULL) {
        tr->x = fx;
        tr->y = fy;
        tr->radius = 22.0f;
    }
    GimmickComp *gim = game_gimmick_mut(g, id);
    if (gim != NULL) {
        gim->kind = (int32_t)GIMMICK_TENGU_FEATHER;
        gim->elem_kind = (int32_t)GIMMICK_ELEM_FIRE;
        gim->timer = 4.2f;
        gim->param_a = 4.2f;
        gim->param_b = 0.0f;
        gim->owner_id = owner_id;
    }
}

void stage_gimmicks_clear_tengu_feathers(GameState *g)
{
    if (g == NULL) {
        return;
    }
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            continue;
        }
        const GimmickComp *gim = game_gimmick(g, id);
        if (gim != NULL && gim->kind == (int32_t)GIMMICK_TENGU_FEATHER) {
            ecs_destroy(&g->ecs, id);
        }
    }
}

static bool enemy_is_vulnerable_target(const GameState *g, EntityId eid)
{
    if (eid.index == ECS_INVALID_INDEX || !game_enemy_is_targetable(g, eid)) {
        return false;
    }
    const HealthComp *ehp = game_health(g, eid);
    return ehp != NULL && ehp->hp > 0 && ehp->invuln_t <= 0.0f;
}

bool stage_gimmicks_activate_tengu_feather(GameState *g, EntityId id)
{
    if (g == NULL || id.index == ECS_INVALID_INDEX || !ecs_is_alive(&g->ecs, id) ||
        !ecs_has_mask(&g->ecs, id, COMP_TRANSFORM | COMP_GIMMICK)) {
        return false;
    }
    const TransformComp *tr = game_transform(g, id);
    const GimmickComp *gim = game_gimmick(g, id);
    if (tr == NULL || gim == NULL || gim->kind != (int32_t)GIMMICK_TENGU_FEATHER) {
        return false;
    }

    const float fx = tr->x;
    const float fy = tr->y;

    /* Strictly prioritize the owner O-Tengu regardless of escort proximity, then any other
     * vulnerable O-Tengu, and only fall back to the nearest enemy if no O-Tengu is targetable. */
    EntityId target = {ECS_INVALID_INDEX, 0};
    if (enemy_is_vulnerable_target(g, gim->owner_id)) {
        target = gim->owner_id;
    } else {
        EntityId best_tengu = {ECS_INVALID_INDEX, 0};
        float best_tengu_d2 = 1e18f;
        EntityId best_other = {ECS_INVALID_INDEX, 0};
        float best_other_d2 = 1e18f;
        const uint32_t hw = g->ecs.high_water;
        for (uint32_t i = 0; i < hw; ++i) {
            const EntityId eid = ecs_entity_at(&g->ecs, i);
            if (!enemy_is_vulnerable_target(g, eid)) {
                continue;
            }
            const EnemyComp *en = game_enemy(g, eid);
            const TransformComp *etr = game_transform(g, eid);
            if (en == NULL || etr == NULL) {
                continue;
            }
            const float dx = etr->x - fx;
            const float dy = etr->y - fy;
            const float d2 = dx * dx + dy * dy;
            if (en->def_id == ENEMY_BOSS_TENGU) {
                if (d2 < best_tengu_d2) {
                    best_tengu_d2 = d2;
                    best_tengu = eid;
                }
            } else if (d2 < best_other_d2) {
                best_other_d2 = d2;
                best_other = eid;
            }
        }
        target = (best_tengu.index != ECS_INVALID_INDEX) ? best_tengu : best_other;
    }

    float dir_x = 0.0f;
    float dir_y = -1.0f;
    if (target.index != ECS_INVALID_INDEX) {
        const TransformComp *ttr = game_transform(g, target);
        if (ttr != NULL) {
            const float dx = ttr->x - fx;
            const float dy = ttr->y - fy;
            const float d = hypotf(dx, dy);
            if (d > 1e-4f) {
                dir_x = dx / d;
                dir_y = dy / d;
            }
        }
    }

    /* Nudge launch point laterally if an adjacent Act 2/3 pillar corner blocks the first 24px. */
    float launch_x = fx;
    float launch_y = fy;
    if (fluid_trace_solid_segment(&g->fluid, launch_x, launch_y, launch_x + dir_x * 24.0f,
                                  launch_y + dir_y * 24.0f)
            .hit) {
        const float px = -dir_y;
        const float py = dir_x;
        static const float k_nudge[4] = {16.0f, -16.0f, 28.0f, -28.0f};
        for (int k = 0; k < 4; ++k) {
            const float cx = ink_clampf(fx + px * k_nudge[k], FLUID_CELL_PX + 2.0f,
                                        (float)INK_SCREEN_W - FLUID_CELL_PX - 2.0f);
            const float cy = ink_clampf(fy + py * k_nudge[k], FLUID_CELL_PX + 2.0f,
                                        (float)INK_SCREEN_H - FLUID_CELL_PX - 2.0f);
            if (!fluid_is_solid(&g->fluid, cx, cy) &&
                !fluid_trace_solid_segment(&g->fluid, cx, cy, cx + dir_x * 24.0f,
                                           cy + dir_y * 24.0f)
                     .hit) {
                launch_x = cx;
                launch_y = cy;
                break;
            }
        }
    }

    const EntityId pid =
        projectiles_spawn(g, PROJ_FIREBALL, launch_x, launch_y, dir_x * 420.0f, dir_y * 420.0f);
    if (pid.index == ECS_INVALID_INDEX) {
        return false;
    }
    ProjComp *proj = game_proj_mut(g, pid);
    if (proj != NULL) {
        proj->deflected = true;
        proj->burning = true;
        proj->pierce =
            g->internal.mods.burning_proj_pierce > 0 ? g->internal.mods.burning_proj_pierce : 2;
        if (target.index != ECS_INVALID_INDEX) {
            const EnemyComp *ten = game_enemy(g, target);
            if (ten != NULL && ten->def_id == ENEMY_BOSS_TENGU) {
                proj->preferred_target = target;
            }
        }
    }
    if (target.index != ECS_INVALID_INDEX) {
        const EnemyComp *ten = game_enemy(g, target);
        if (ten != NULL && ten->def_id == ENEMY_BOSS_TENGU) {
            boss_break_add_stagger(g, target, 20.0f);
        }
    }

    static const float k_feather_burst[FLUID_MAX_CHANNELS] = {0.35f, 0.75f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, fx, fy, 4.0f, dir_x * 24.0f, dir_y * 24.0f, k_feather_burst);
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_DEFLECT,
                                 .x = fx,
                                 .y = fy,
                                 .x2 = dir_x,
                                 .y2 = dir_y,
                                 .value = (int32_t)PROJ_FIREBALL,
                                 .flags = EVF_DEFLECT_FEATHER,
                             });
    ecs_destroy(&g->ecs, id);
    return true;
}

bool game_lightning_strike_is_primed(const GameState *g, float lx, float ly)
{
    if (g == NULL || !isfinite(lx) || !isfinite(ly)) {
        return false;
    }
    const float rod_r = 40.0f;
    if (lx < -rod_r || lx > (float)INK_SCREEN_W + rod_r || ly < -rod_r ||
        ly > (float)INK_SCREEN_H + rod_r) {
        return false;
    }
    const float *ink_ch = fluid_channel_const(&g->fluid, 0);
    if (ink_ch == NULL) {
        return false;
    }
    const int reach = fluid_cell_reach(rod_r);
    const int cx = (int)(lx / FLUID_CELL_PX);
    const int cy = (int)(ly / FLUID_CELL_PX);
    const int x0 = cx - reach < 1 ? 1 : cx - reach;
    const int x1 = cx + reach > FLUID_W - 2 ? FLUID_W - 2 : cx + reach;
    const int y0 = cy - reach < 1 ? 1 : cy - reach;
    const int y1 = cy + reach > FLUID_H - 2 ? FLUID_H - 2 : cy + reach;
    for (int gy = y0; gy <= y1; ++gy) {
        const float cell_y = ((float)gy + 0.5f) * FLUID_CELL_PX;
        const float dy = cell_y - ly;
        const int row = gy * FLUID_W;
        for (int gx = x0; gx <= x1; ++gx) {
            const int idx = row + gx;
            if (g->fluid.solid[idx] != 0) {
                continue;
            }
            const float cell_x = ((float)gx + 0.5f) * FLUID_CELL_PX;
            const float dx = cell_x - lx;
            if (dx * dx + dy * dy <= rod_r * rod_r) {
                const float iv = ink_ch[idx];
                if (isfinite(iv) && iv > 0.30f) {
                    return true;
                }
            }
        }
    }
    return false;
}

static void resolve_lightning_strike(GameState *g, float lx, float ly)
{
    if (game_lightning_strike_is_primed(g, lx, ly)) {
        /* Ink lightning rod: shrine unharmed, inject storm and zap awakened Ryu or nearest enemy.
         */
        static const float k_rod_dye[FLUID_MAX_CHANNELS] = {0.0f, 0.0f, 1.1f, 0.0f};
        fluid_splat(&g->fluid, lx, ly, GAME_PX_TO_CELLS(32.0f), 0.0f, 0.0f, k_rod_dye);

        EntityId best = {ECS_INVALID_INDEX, 0};
        bool best_is_awakened_ryu = false;
        float best_d2 = 1e18f;
        float bx = lx;
        float by = ly;
        const uint32_t hw = g->ecs.high_water;
        for (uint32_t j = 0; j < hw; ++j) {
            const EntityId eid = ecs_entity_at(&g->ecs, j);
            if (!enemy_is_vulnerable_target(g, eid)) {
                continue;
            }
            const TransformComp *etr = game_transform(g, eid);
            const EnemyComp *een = game_enemy(g, eid);
            if (etr == NULL || een == NULL) {
                continue;
            }
            const BossComp *eboss = game_boss(g, eid);
            const bool is_awakened_ryu =
                (een->def_id == ENEMY_BOSS_RYU && eboss != NULL && eboss->phase_idx >= 1);
            const float dx = etr->x - lx;
            const float dy = etr->y - ly;
            const float d2 = dx * dx + dy * dy;
            if ((is_awakened_ryu && !best_is_awakened_ryu) ||
                (is_awakened_ryu == best_is_awakened_ryu && d2 < best_d2)) {
                best_d2 = d2;
                best = eid;
                best_is_awakened_ryu = is_awakened_ryu;
                bx = etr->x;
                by = etr->y;
            }
        }
        if (best.index != ECS_INVALID_INDEX) {
            if (g->run.storm_zaps < META_MAX_COUNTERS) {
                ++g->run.storm_zaps;
            }
            (void)game_push_event(g, (GameEvent){
                                         .type = EV_STORM_ZAP,
                                         .x = lx,
                                         .y = ly,
                                         .x2 = bx,
                                         .y2 = by,
                                         .value = 0,
                                         .flags = EVF_STORM_LIGHTNING_ROD,
                                     });
            if (best_is_awakened_ryu) {
                (void)combat_apply_damage_no_stagger(g, best, 30, DMG_STORM | DMG_REACTION, 0.0f,
                                                     0.0f);
                if (ecs_is_alive(&g->ecs, best)) {
                    boss_break_add_stagger(g, best, 20.0f);
                }
            } else {
                (void)combat_apply_damage(g, best, 30, DMG_STORM | DMG_REACTION, 0.0f, 0.0f);
            }
        }
    } else if (g->shrine_count > 0) {
        const float sx = g->shrines[0].x;
        const float sy = g->shrines[0].y;
        const float hit_r = g->shrines[0].hit_radius_proj;
        if (hypotf(lx - sx, ly - sy) <= hit_r) {
            combat_damage_shrine(g, lx, ly, 1);
        }
    }
}

static void step_mountain_wind(GameState *g)
{
    const int32_t stage_act = g->run.act_index < 0 ? 0 : (g->run.act_index % GAME_MAIN_ACT_COUNT);
    if (stage_act != 2) {
        return;
    }
    float period = 12.0f;
    if (g->run.boss_id.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, g->run.boss_id)) {
        const EnemyComp *ben = game_enemy(g, g->run.boss_id);
        const BossComp *bb = game_boss(g, g->run.boss_id);
        if (ben != NULL && ben->def_id == ENEMY_BOSS_RYU && bb != NULL && bb->phase_idx >= 1) {
            period = 6.0f;
        }
    }

    if (g->internal.wind_telegraph_t <= 0.0f && g->internal.wind_active_t <= 0.0f) {
        if (period < 12.0f && g->internal.wind_timer > period - 4.5f) {
            g->internal.wind_timer = period - 4.5f;
        }
        g->internal.wind_timer -= INK_FIXED_DT;
        if (g->internal.wind_timer <= 1e-4f) {
            const int32_t dir = (int32_t)(ink_rng_next(&g->rng) % UINT64_C(4));
            g->internal.wind_dir = dir;
            g->internal.wind_timer = 0.0f;
            g->internal.wind_telegraph_t = 1.5f;

            float ex = 0.0f;
            float ey = (float)INK_SCREEN_H * 0.5f;
            float dx = 1.0f;
            float dy = 0.0f;
            if (dir == 1) {
                ex = (float)INK_SCREEN_W;
                ey = (float)INK_SCREEN_H * 0.5f;
                dx = -1.0f;
                dy = 0.0f;
            } else if (dir == 2) {
                ex = (float)INK_SCREEN_W * 0.5f;
                ey = 0.0f;
                dx = 0.0f;
                dy = 1.0f;
            } else if (dir == 3) {
                ex = (float)INK_SCREEN_W * 0.5f;
                ey = (float)INK_SCREEN_H;
                dx = 0.0f;
                dy = -1.0f;
            }
            (void)game_push_event(g, (GameEvent){
                                         .type = EV_WIND_TELEGRAPH,
                                         .x = ex,
                                         .y = ey,
                                         .x2 = dx,
                                         .y2 = dy,
                                         .value = dir,
                                         .flags = 0,
                                     });
        }
    } else if (g->internal.wind_telegraph_t > 0.0f) {
        g->internal.wind_telegraph_t -= INK_FIXED_DT;
        if (g->internal.wind_telegraph_t <= 1e-4f) {
            g->internal.wind_telegraph_t = 0.0f;
            g->internal.wind_active_t = 3.0f;
        }
    } else if (g->internal.wind_active_t > 0.0f) {
        g->internal.wind_active_t -= INK_FIXED_DT;
        const int32_t dir = g->internal.wind_dir;
        const float max_vel = g->fluid.cfg.max_vel;
        const int band = fluid_cell_reach(160.0f);
        const float wind = GAME_PX_TO_CELLS(96.0f);
        float target_u = 0.0f;
        float target_v = 0.0f;
        int x0 = 1;
        int x1 = FLUID_W - 2;
        int y0 = 1;
        int y1 = FLUID_H - 2;

        if (dir == 0) {
            target_u = wind;
            x0 = 1;
            x1 = band;
        } else if (dir == 1) {
            target_u = -wind;
            x0 = FLUID_W - 1 - band;
            x1 = FLUID_W - 2;
        } else if (dir == 2) {
            target_v = wind;
            y0 = 1;
            y1 = band;
        } else {
            target_v = -wind;
            y0 = FLUID_H - 1 - band;
            y1 = FLUID_H - 2;
        }

        for (int gy = y0; gy <= y1; ++gy) {
            const int row = gy * FLUID_W;
            for (int gx = x0; gx <= x1; ++gx) {
                const int idx = row + gx;
                if (g->fluid.solid[idx] != 0) {
                    continue;
                }
                g->fluid.u[idx] = ink_clampf(g->fluid.u[idx] + (target_u - g->fluid.u[idx]) * 0.22f,
                                             -max_vel, max_vel);
                g->fluid.v[idx] = ink_clampf(g->fluid.v[idx] + (target_v - g->fluid.v[idx]) * 0.22f,
                                             -max_vel, max_vel);
            }
        }

        if (g->internal.wind_active_t <= 1e-4f) {
            g->internal.wind_active_t = 0.0f;
            g->internal.wind_timer = period - 4.5f;
        }
    }
}

static void step_boss_field_effects(GameState *g)
{
    /* Nue persistent lightning trails (up to 2 in Phase 2). */
    static const float k_trail_dye[FLUID_MAX_CHANNELS] = {0.0f, 0.0f, 0.6f, 0.0f};
    for (int t = 0; t < 2; ++t) {
        if (g->internal.nue_trail_t[t] <= 0.0f) {
            continue;
        }
        g->internal.nue_trail_t[t] -= INK_FIXED_DT;
        const float x0 = g->internal.nue_trail_x[t][0];
        const float y0 = g->internal.nue_trail_y[t][0];
        const float x1 = g->internal.nue_trail_x[t][1];
        const float y1 = g->internal.nue_trail_y[t][1];
        const float dist = hypotf(x1 - x0, y1 - y0);
        const int steps = (int)ink_clampf(ceilf(dist / 16.0f), 1.0f, 64.0f);
        for (int s = 0; s <= steps; ++s) {
            const float u = (float)s / (float)steps;
            fluid_splat(&g->fluid, x0 + (x1 - x0) * u, y0 + (y1 - y0) * u, GAME_PX_TO_CELLS(22.4f),
                        0.0f, 0.0f, k_trail_dye);
        }
        if (g->internal.nue_trail_t[t] <= 1e-4f) {
            g->internal.nue_trail_t[t] = 0.0f;
        }
    }

    /* Ippitsu-Ryu Dragon Coil reverse swirl around the shrine. */
    if (g->internal.ryu_coil_t > 0.0f) {
        g->internal.ryu_coil_t -= INK_FIXED_DT;
        const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
        const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
        fluid_swirl(&g->fluid, sx, sy, GAME_PX_TO_CELLS(240.0f), GAME_PX_TO_CELLS(-352.0f), NULL);
        if (g->internal.ryu_coil_t <= 1e-4f) {
            g->internal.ryu_coil_t = 0.0f;
        }
    }
}

void stage_gimmicks_step(GameState *g)
{
    if (g == NULL) {
        return;
    }

    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        GimmickComp *gim = game_gimmick_mut(g, id);
        if (tr == NULL || gim == NULL) {
            continue;
        }
        if (gim->kind == (int32_t)GIMMICK_SPIRIT_PILLAR) {
            step_spirit_pillar(g, tr, gim);
        } else if (gim->kind == (int32_t)GIMMICK_KAMAITACHI_VORTEX) {
            const float dir = gimmick_kamaitachi_spin_dir(gim);
            fluid_swirl(&g->fluid, tr->x, tr->y, GAME_PX_TO_CELLS(80.0f),
                        GAME_PX_TO_CELLS(336.0f) * dir, NULL);
            gim->timer -= INK_FIXED_DT;
            if (gim->timer <= 1e-4f) {
                ecs_destroy(&g->ecs, id);
            }
        } else if (gim->kind == (int32_t)GIMMICK_LIGHTNING_STRIKE) {
            gim->timer -= INK_FIXED_DT;
            if (gim->timer <= 1e-4f) {
                resolve_lightning_strike(g, tr->x, tr->y);
                ecs_destroy(&g->ecs, id);
            }
        } else if (gim->kind == (int32_t)GIMMICK_TENGU_FEATHER) {
            float fu = 0.0f;
            float fv = 0.0f;
            float fdye[FLUID_MAX_CHANNELS] = {0};
            fluid_sample(&g->fluid, tr->x, tr->y, &fu, &fv, fdye);
            const float speed_px = hypotf(fu, fv) * FLUID_CELL_PX;
            const float ink_here = isfinite(fdye[0]) ? fdye[0] : 0.0f;
            if (speed_px > 52.0f && ink_here > 0.08f) {
                (void)stage_gimmicks_activate_tengu_feather(g, id);
                continue;
            }
            gim->timer -= INK_FIXED_DT;
            if (gim->timer <= 1e-4f) {
                const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
                const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
                const float dx = sx - tr->x;
                const float dy = sy - tr->y;
                const float d = hypotf(dx, dy);
                const float dir_x = d > 1e-4f ? dx / d : 0.0f;
                const float dir_y = d > 1e-4f ? dy / d : 1.0f;
                (void)projectiles_spawn_dir(g, PROJ_FIREBALL, tr->x, tr->y, dir_x, dir_y, 190.0f);
                ecs_destroy(&g->ecs, id);
            }
        }
    }

    step_mountain_wind(g);
    step_boss_field_effects(g);
}
