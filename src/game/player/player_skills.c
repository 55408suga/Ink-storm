#include "player/player_skills.h"

#include "core.h"
#include "enemies/boss_break.h"
#include "enemies/enemy_defs.h"
#include "enemies/projectiles.h"
#include "player/enso.h"
#include "roguelike/stage_gimmicks.h"
#include "roguelike/upgrades.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

static const float k_surge_cost_mul = 0.72f;
static const float k_gale_base_cost = 16.0f;
static const float k_hitstop_join_px = 280.0f;

static float decayed_timer(float t)
{
    if (t > 0.0f) {
        t -= INK_FIXED_DT;
        if (t <= 1e-4f) {
            t = 0.0f;
        }
    }
    return t;
}

static void decay_timer(float *t) { *t = decayed_timer(*t); }

void player_skills_refill_sandbox_ink(GameState *g)
{
    if (g == NULL || !g->internal.sandbox_infinite_ink) {
        return;
    }
    g->player.ink = g->player.ink_max;
    g->player.dry = false;
}

static void regen_ink_idle(GameState *g)
{
    if (g->internal.sandbox_infinite_ink) {
        g->player.idle_t += INK_FIXED_DT;
        player_skills_refill_sandbox_ink(g);
        return;
    }
    if (g->internal.ink_regen_pause_t > 0.0f) {
        g->player.idle_t = 0.0f;
        return;
    }
    g->player.idle_t += INK_FIXED_DT;
    const float base_rate =
        (g->internal.mods.ink_regen_no_delay || g->player.idle_t > PLAYER_INK_REGEN_DELAY_S)
            ? PLAYER_INK_REGEN_FAST
            : PLAYER_INK_REGEN_SLOW;
    const float rate = base_rate * g->internal.mods.ink_regen_mul;
    g->player.ink = ink_clampf(g->player.ink + rate * INK_FIXED_DT, 0.0f, g->player.ink_max);
    g->player.dry = g->player.ink < 20.0f;
}

static float cyclone_cost_with_mul(const GameState *g, float surge_mul)
{
    if (g == NULL || g->internal.sandbox_infinite_ink) {
        return 0.0f;
    }
    return PLAYER_CYCLONE_BASE_COST * surge_mul;
}

static float gale_cost_with_mul(const GameState *g, float surge_mul)
{
    if (g == NULL || g->internal.sandbox_infinite_ink) {
        return 0.0f;
    }
    return (k_gale_base_cost + g->internal.mods.gale_cost_add) * surge_mul;
}

float player_skills_surge_cost_mul(const GameState *g)
{
    return (g != NULL && g->player.surge_t > 0.0f) ? k_surge_cost_mul : 1.0f;
}

float player_skills_cyclone_cost(const GameState *g)
{
    return cyclone_cost_with_mul(g, player_skills_surge_cost_mul(g));
}

float player_skills_gale_cost(const GameState *g)
{
    return gale_cost_with_mul(g, player_skills_surge_cost_mul(g));
}

float player_skills_next_tick_cyclone_cost(const GameState *g)
{
    const float mul =
        (g != NULL && decayed_timer(g->player.surge_t) > 0.0f) ? k_surge_cost_mul : 1.0f;
    return cyclone_cost_with_mul(g, mul);
}

float player_skills_next_tick_gale_cost(const GameState *g)
{
    const float mul =
        (g != NULL && decayed_timer(g->player.surge_t) > 0.0f) ? k_surge_cost_mul : 1.0f;
    return gale_cost_with_mul(g, mul);
}

static void register_active_cyclone(GameState *g, float x, float y, float sustain_rad,
                                    float duration, float storm_sustain, float spin)
{
    int32_t slot = 0;
    float min_life = g->internal.cyclones[0].life;
    for (int32_t i = 0; i < GAME_MAX_ACTIVE_CYCLONES; ++i) {
        if (!g->internal.cyclones[i].active) {
            slot = i;
            break;
        }
        if (g->internal.cyclones[i].life < min_life) {
            min_life = g->internal.cyclones[i].life;
            slot = i;
        }
    }
    g->internal.cyclones[slot] = (ActiveCyclone){
        .active = true,
        .x = x,
        .y = y,
        .rad_cells = sustain_rad,
        .life = duration,
        .max_life = duration,
        .storm_sustain = storm_sustain,
        .spin = spin,
    };
}

static float mass_gale_multiplier(MassTier tier)
{
    switch (tier) {
    case MASS_LIGHT:
        return 1.0f;
    case MASS_MEDIUM:
        return 0.6f;
    case MASS_HEAVY:
        return 0.50f;
    default:
        return 0.0f;
    }
}

static EntityId find_alive_boss_of_def(const GameState *g, EnemyDefId def_id)
{
    if (g->run.boss_id.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, g->run.boss_id)) {
        const EnemyComp *en = game_enemy(g, g->run.boss_id);
        if (en != NULL && en->def_id == def_id) {
            return g->run.boss_id;
        }
    }
    if (g->internal.intruder_boss_id.index != ECS_INVALID_INDEX &&
        ecs_is_alive(&g->ecs, g->internal.intruder_boss_id)) {
        const EnemyComp *en = game_enemy(g, g->internal.intruder_boss_id);
        if (en != NULL && en->def_id == def_id) {
            return g->internal.intruder_boss_id;
        }
    }
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, id, COMP_ENEMY)) {
            continue;
        }
        const EnemyComp *en = game_enemy(g, id);
        if (en != NULL && en->def_id == def_id) {
            return id;
        }
    }
    return (EntityId){ECS_INVALID_INDEX, 0};
}

static void trigger_vortex_clash(GameState *g, float vx, float vy, EnemyDefId boss_def)
{
    const EntityId boss_id = find_alive_boss_of_def(g, boss_def);
    const EnemyComp *ben = (boss_id.index != ECS_INVALID_INDEX) ? game_enemy(g, boss_id) : NULL;
    const uint32_t ev_flags = (ben != NULL && (ben->elite_flags & ENEMY_FLAG_INTRUDER_BOSS) != 0u)
                                  ? EVF_BOSS_INTRUDER
                                  : 0u;
    fluid_add_radial_impulse(&g->fluid, vx, vy, 15.0f, 62.0f);
    g->internal.ink_regen_pause_t = 0.0f;
    g->player.ink = ink_clampf(g->player.ink + PLAYER_VORTEX_CLASH_REFUND, 0.0f, g->player.ink_max);
    g->player.dry = g->player.ink < 20.0f;
    /* Reward skilled boss Vortex Clash with a steep cooldown refund so the ultimate is back in
     * time for the next reverse-vortex cycle. */
    if (g->player.cyclone_cd > PLAYER_VORTEX_CLASH_CD_CAP_S) {
        g->player.cyclone_cd = PLAYER_VORTEX_CLASH_CD_CAP_S;
    }
    if (g->player.cyclone_ccw_cd > PLAYER_VORTEX_CLASH_CD_CAP_S) {
        g->player.cyclone_ccw_cd = PLAYER_VORTEX_CLASH_CD_CAP_S;
    }
    if (g->hitstop_t < 0.045f) {
        g->hitstop_t = 0.045f;
    }
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_BREAK,
                                 .x = vx,
                                 .y = vy,
                                 .value = (int32_t)BOSS_BREAK_EV_COUNTER,
                                 .flags = ev_flags,
                             });
    if (boss_id.index != ECS_INVALID_INDEX) {
        boss_break_add_stagger(g, boss_id, 45.0f);
    }
}

static bool cast_cyclone(GameState *g, float cx, float cy, float spin)
{
    const RunModifiers *mods = &g->internal.mods;
    const bool is_ccw = spin < 0.0f;
    const float dir = is_ccw ? -1.0f : 1.0f;
    float *cd = is_ccw ? &g->player.cyclone_ccw_cd : &g->player.cyclone_cd;
    float *other_cd = is_ccw ? &g->player.cyclone_cd : &g->player.cyclone_ccw_cd;
    const int32_t spin_sign = is_ccw ? -1 : 1;
    const float cost = player_skills_cyclone_cost(g);
    if (*cd > 0.0f || g->player.ink < cost) {
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_SKILL_DENIED,
                                     .x = cx,
                                     .y = cy,
                                     .value = (int32_t)(is_ccw ? SKILL_CYCLONE_CCW : SKILL_CYCLONE),
                                     .flags = 0,
                                 });
        return false;
    }

    g->player.ink -= cost;
    g->player.dry = g->player.ink < 20.0f;
    if (g->internal.sandbox_infinite_ink) {
        player_skills_refill_sandbox_ink(g);
    } else {
        g->internal.ink_regen_pause_t = PLAYER_CYCLONE_REGEN_PAUSE_S;
        g->player.idle_t = 0.0f;
    }
    /* Shared ultimate cooldown with a brief opposite-spin Dipole-Jet pairing window:
     * - Fresh cast starts the full CD on this spin and leaves the opposite spin open for 1.5s.
     * - Completing a pair syncs both spins to the first spin's remaining CD so they recover
     *   together without staggered alternating spam.
     * - If the pair window expires unused, player_skills_step locks the unused spin onto the
     *   remaining CD. */
    if (g->internal.cyclone_pair_t > 0.0f && g->internal.cyclone_pair_spin == -spin_sign) {
        *cd = *other_cd > 0.0f ? *other_cd : mods->cyclone_cd;
        g->internal.cyclone_pair_t = 0.0f;
        g->internal.cyclone_pair_spin = 0;
    } else if (*other_cd <= 0.0f) {
        *cd = mods->cyclone_cd;
        g->internal.cyclone_pair_t = PLAYER_CYCLONE_PAIR_WINDOW_S;
        g->internal.cyclone_pair_spin = spin_sign;
    } else {
        *cd = mods->cyclone_cd;
        if (*other_cd < *cd) {
            *other_cd = *cd;
        }
        g->internal.cyclone_pair_t = 0.0f;
        g->internal.cyclone_pair_spin = 0;
    }

    const float rad_cells = PLAYER_CYCLONE_BASE_RAD_CELLS * mods->cyclone_radius_mul;
    const float duration = PLAYER_CYCLONE_BASE_DURATION_S + mods->cyclone_duration_add;
    float storm_add = mods->cyclone_storm_add;
    float storm_sustain = mods->cyclone_storm_sustain;
    upgrades_fire_on_cyclone(g, cx, cy, &storm_add, &storm_sustain);

    const float dye[FLUID_MAX_CHANNELS] = {0.92f, 0.0f, storm_add, 0.0f};
    fluid_swirl(&g->fluid, cx, cy, rad_cells, 54.0f * dir, dye);
    register_active_cyclone(g, cx, cy, PLAYER_CYCLONE_SUSTAIN_RAD_CELLS * mods->cyclone_radius_mul,
                            duration, storm_sustain, dir);

    /* Pull nearby (or all, with Ink Magnet Lv3) Ink Orbs into the vortex center. */
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        VelocityComp *vel = game_velocity_mut(g, id);
        const InkOrbComp *orb = game_orb(g, id);
        if (tr == NULL || vel == NULL || orb == NULL) {
            continue;
        }
        const double dx = (double)cx - (double)tr->x;
        const double dy = (double)cy - (double)tr->y;
        const double d = hypot(dx, dy);
        if (mods->cyclone_pulls_all_orbs) {
            if (d > 1e-6) {
                vel->vx += (float)(dx / d) * 360.0f;
                vel->vy += (float)(dy / d) * 360.0f;
            }
        } else if (d < (double)PLAYER_CYCLONE_ORB_PULL_PX && d > 1e-6) {
            vel->vx += (float)(dx / d) * 320.0f;
            vel->vy += (float)(dy / d) * 320.0f;
        }
    }

    const float px_rad = ink_clampf(rad_cells * FLUID_CELL_PX, 1.0f, 100000.0f);

    /* Vortex Clash ("Gale Counter") runs before Feather-Core activation so a CW Cyclone that
     * overlaps both an enemy reverse vortex and a feather core never loses its counter refund,
     * radial burst, and BOSS_BREAK_EV_COUNTER cue to an earlier feather-triggered stance break. */
    if (!is_ccw) {
        if (g->internal.boss_vortex_t > 0.0f) {
            const float vx = g->internal.boss_vortex_x;
            const float vy = g->internal.boss_vortex_y;
            if (hypotf(cx - vx, cy - vy) <= PLAYER_VORTEX_CLASH_RADIUS_PX) {
                g->internal.boss_vortex_t = 0.0f;
                trigger_vortex_clash(g, vx, vy, ENEMY_BOSS_TENGU);
            }
        }
        if (g->internal.ryu_coil_t > 0.0f) {
            const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
            const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
            if (hypotf(cx - sx, cy - sy) <= PLAYER_VORTEX_CLASH_RADIUS_PX) {
                g->internal.ryu_coil_t = 0.0f;
                g->internal.ryu_coil_active = false;
                trigger_vortex_clash(g, sx, sy, ENEMY_BOSS_RYU);
            }
        }
    }

    /* Activate any surviving Tengu Feather-Cores caught inside the cyclone radius. */
    const uint32_t feather_hw = g->ecs.high_water;
    for (uint32_t i = 0; i < feather_hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        const GimmickComp *gim = game_gimmick(g, id);
        if (tr == NULL || gim == NULL || gim->kind != (int32_t)GIMMICK_TENGU_FEATHER) {
            continue;
        }
        const float r_hit = px_rad + tr->radius;
        const float dx = tr->x - cx;
        const float dy = tr->y - cy;
        if (dx * dx + dy * dy <= r_hit * r_hit) {
            (void)stage_gimmicks_activate_tengu_feather(g, id);
        }
    }

    (void)game_push_event(g, (GameEvent){
                                 .type = EV_CYCLONE,
                                 .x = cx,
                                 .y = cy,
                                 .value = (int32_t)floorf(px_rad + 0.5f),
                                 .flags = is_ccw ? EVF_CYCLONE_CCW : 0u,
                             });
    return true;
}

static void execute_gale(GameState *g, float origin_x, float origin_y, float base_gx, float base_gy,
                         bool aimed)
{
    const RunModifiers *mods = &g->internal.mods;
    const int32_t dir_count = mods->tengu_fan ? 3 : 1;
    /* The fan splits fluid force three ways but keeps enough shove for Medium wall slams. */
    const float scale = mods->tengu_fan ? 0.6f : 1.0f;
    const float knock_scale = mods->tengu_fan ? 0.78f : 1.0f;
    static const float k_angles[3] = {0.0f, -0.4363323f, 0.4363323f};

    uint8_t hit_enemy[ECS_MAX_ENTITIES] = {0};
    uint8_t hit_proj[ECS_MAX_ENTITIES] = {0};

    for (int32_t dir_i = 0; dir_i < dir_count; ++dir_i) {
        float gx = base_gx;
        float gy = base_gy;
        if (dir_i > 0) {
            const float ca = cosf(k_angles[dir_i]);
            const float sa = sinf(k_angles[dir_i]);
            gx = base_gx * ca - base_gy * sa;
            gy = base_gx * sa + base_gy * ca;
        }

        const float gale_dye[FLUID_MAX_CHANNELS] = {
            0.28f * scale,
            mods->gale_fire_add * scale,
            0.0f,
            0.0f,
        };
        const float vel_mag = 52.0f * scale;
        for (int k = 0; k < 12; ++k) {
            const float dist = (float)k * 20.0f;
            fluid_splat(&g->fluid, origin_x + gx * dist, origin_y + gy * dist, 4.6f, gx * vel_mag,
                        gy * vel_mag, gale_dye);
        }

        const uint32_t hw = g->ecs.high_water;
        for (uint32_t i = 0; i < hw; ++i) {
            const EntityId id = ecs_entity_at(&g->ecs, i);
            if (id.index == ECS_INVALID_INDEX) {
                continue;
            }
            const TransformComp *tr = game_transform(g, id);
            if (tr == NULL || tr->dissolving) {
                continue;
            }

            const double ex = (double)tr->x - (double)origin_x;
            const double ey = (double)tr->y - (double)origin_y;
            const double d = hypot(ex, ey);
            const bool ground_in_range = d > 1e-6 && d < 245.0;
            const float ground_dot =
                ground_in_range ? (float)((ex * (double)gx + ey * (double)gy) / d) : -1.0f;

            bool body_in_cone = false;
            if (ecs_has_mask(&g->ecs, id, COMP_ENEMY)) {
                const float lift = iron_diver_visual_lift_px(game_enemy(g, id));
                if (lift > 0.0f) {
                    const double by = (double)(tr->y - lift) - (double)origin_y;
                    const double bd = hypot(ex, by);
                    if (bd > 1e-6 && bd < 245.0) {
                        const float bdot = (float)((ex * (double)gx + by * (double)gy) / bd);
                        body_in_cone = bdot > 0.35f;
                    }
                }
            }
            if (!ground_in_range && !body_in_cone) {
                continue;
            }
            const float dot = ground_dot;

            if (ecs_has_mask(&g->ecs, id, COMP_GIMMICK) && ground_in_range && dot > 0.25f) {
                const GimmickComp *gim = game_gimmick(g, id);
                if (gim != NULL && gim->kind == (int32_t)GIMMICK_TENGU_FEATHER) {
                    (void)stage_gimmicks_activate_tengu_feather(g, id);
                }
                continue;
            }

            VelocityComp *vel = game_velocity_mut(g, id);
            if (vel == NULL) {
                continue;
            }

            if (ecs_has_mask(&g->ecs, id, COMP_ENEMY)) {
                if (hit_enemy[id.index] != 0) {
                    continue;
                }
                const bool enemy_in_cone = (ground_in_range && dot > 0.35f) || body_in_cone;
                const EnemyComp *en = game_enemy(g, id);
                if (en != NULL && en->def_id == ENEMY_IRON_DIVER && iron_diver_can_gale_parry(en) &&
                    enemy_in_cone) {
                    (void)iron_diver_shatter_armor(g, id, 1.1f);
                }
                const bool is_stopped_nue =
                    en != NULL && en->def_id == ENEMY_BOSS_NUE && en->ai_state == 1;
                const float mass_mul =
                    is_stopped_nue
                        ? 0.55f
                        : mass_gale_multiplier(game_effective_mass_tier(g, vel->mass_tier));
                const float kb_t = is_stopped_nue ? 0.90f : 1.15f;
                StatusComp *st = game_status_mut(g, id);
                if (mass_mul > 0.0f && st != NULL && enemy_in_cone) {
                    const float imp = 560.0f * knock_scale * mass_mul * mods->gale_impulse_mul;
                    vel->vx += gx * imp;
                    vel->vy += gy * imp;
                    if (st->knockback_t < kb_t) {
                        st->knockback_t = kb_t;
                    }
                    hit_enemy[id.index] = 1u;
                    if (aimed) {
                        projectiles_try_rusher_parry(g, id);
                    }
                } else if (en != NULL && en->def_id == ENEMY_BOSS_TENGU && enemy_in_cone) {
                    boss_break_add_stagger(g, id, 8.0f);
                    hit_enemy[id.index] = 1u;
                }
            } else if (ecs_has_mask(&g->ecs, id, COMP_PROJ) && ground_in_range && d < 230.0 &&
                       dot > 0.25f) {
                if (hit_proj[id.index] != 0) {
                    continue;
                }
                vel->vx = gx * 480.0f;
                vel->vy = gy * 480.0f;
                hit_proj[id.index] = 1u;
                projectiles_mark_deflected(g, id, aimed ? DEFLECT_BY_PLAYER : DEFLECT_BY_FIELD);
            }
        }

        upgrades_fire_on_gale(g, origin_x, origin_y, gx, gy);

        (void)game_push_event(g, (GameEvent){
                                     .type = EV_GALE,
                                     .x = origin_x,
                                     .y = origin_y,
                                     .x2 = gx,
                                     .y2 = gy,
                                     .value = 0,
                                     .flags = 0,
                                 });
    }
}

void player_skills_cast_free_gale(GameState *g, float origin_x, float origin_y, float dir_x,
                                  float dir_y)
{
    if (g == NULL) {
        return;
    }
    float gx = 1.0f;
    float gy = 0.0f;
    const float len = hypotf(dir_x, dir_y);
    if (len > 1e-6f) {
        gx = dir_x / len;
        gy = dir_y / len;
    }
    execute_gale(g, origin_x, origin_y, gx, gy, false);
}

static void cast_gale(GameState *g)
{
    const RunModifiers *mods = &g->internal.mods;
    const float cost = player_skills_gale_cost(g);
    if (g->player.gale_charges <= 0 || g->player.ink < cost) {
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_SKILL_DENIED,
                                     .x = g->player.cursor_x,
                                     .y = g->player.cursor_y,
                                     .value = (int32_t)SKILL_GALE,
                                     .flags = 0,
                                 });
        return;
    }

    g->player.ink -= cost;
    g->player.dry = g->player.ink < 20.0f;
    player_skills_refill_sandbox_ink(g);
    --g->player.gale_charges;
    if (g->player.gale_cd <= 0.0f) {
        g->player.gale_cd = mods->gale_cd;
    }

    float gx = g->player.aim_x;
    float gy = g->player.aim_y;
    const float aim_len = hypotf(gx, gy);
    if (aim_len >= 0.5f) {
        gx /= aim_len;
        gy /= aim_len;
    } else {
        const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
        const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
        const double dx = (double)g->player.cursor_x - (double)sx;
        const double dy = (double)g->player.cursor_y - (double)sy;
        const double d = hypot(dx, dy);
        if (d > 1e-6) {
            gx = (float)(dx / d);
            gy = (float)(dy / d);
        } else {
            gx = 1.0f;
            gy = 0.0f;
        }
    }

    execute_gale(g, g->player.cursor_x, g->player.cursor_y, gx, gy, true);
}

/* A per-axis clamp bent diagonal strokes toward 45 degrees and flattened every force bonus, so
 * the stroke vector is capped by magnitude and the cap grows with the brush force multiplier. */
GameVec2 player_skills_stroke_force(double mdx, double mdy, float force_scale, float max_vel)
{
    double fx = mdx * 0.58 * (double)force_scale;
    double fy = mdy * 0.58 * (double)force_scale;
    const double cap = fmin(46.0 * fmax(1.0, (double)force_scale), (double)max_vel * 0.72);
    const double len = hypot(fx, fy);
    if (!isfinite(len)) {
        return (GameVec2){0.0f, 0.0f};
    }
    if (len > cap && len > 1e-6) {
        fx *= cap / len;
        fy *= cap / len;
    }
    return (GameVec2){(float)fx, (float)fy};
}

void player_skills_emit_ember_trail(GameState *g, float *dist_acc, float interval,
                                    EmberTrailSegment seg)
{
    if (g == NULL || dist_acc == NULL || interval <= 0.0f) {
        return;
    }
    const double dx = (double)seg.x - (double)seg.px;
    const double dy = (double)seg.y - (double)seg.py;
    const double len = hypot(dx, dy);
    if (!isfinite(len) || !isfinite(*dist_acc)) {
        *dist_acc = 0.0f;
        return;
    }
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float edye[FLUID_MAX_CHANNELS] = {0.0f, seg.fire_amt, 0.0f, 0.0f};

    /* Enough bursts for a full-screen diagonal at the shortest Ember Tip interval. */
    const int32_t max_bursts = 64;
    double next = (double)interval - (double)*dist_acc;
    double last = -(double)*dist_acc;
    int32_t bursts = 0;
    while (next <= len && bursts < max_bursts) {
        const double t = len > 1e-6 ? fmin(fmax(next / len, 0.0), 1.0) : 1.0;
        const float bx = (float)((double)seg.px + dx * t);
        const float by = (float)((double)seg.py + dy * t);
        fluid_splat(&g->fluid, bx, by, seg.rad, seg.vx, seg.vy, edye);
        if (g->internal.mods.twin_brush) {
            fluid_splat(&g->fluid, 2.0f * sx - bx, 2.0f * sy - by, seg.rad, -seg.vx, -seg.vy, edye);
        }
        last = next;
        next += interval;
        ++bursts;
    }
    *dist_acc = (float)fmod(len - last, (double)interval);
}

typedef struct {
    float x0, y0;
    float ticks; /* how many ticks of hand motion the segment spans */
} StrokeStart;

/* Ticks frozen by a hitstop never reach the brush. A stroke held through one resumes where its ink
 * stopped; starting at the pointer instead left a hole in the stroke at every heavy hit. */
static StrokeStart stroke_start(const GameState *g, const BrushInput *in, bool was_painting)
{
    const uint64_t span = g->ticks > g->internal.brush_tick ? g->ticks - g->internal.brush_tick : 1;
    const float gap = hypotf(in->pmx - g->player.cursor_x, in->pmy - g->player.cursor_y);
    if (!was_painting || span < 2 || span > 12 || gap > k_hitstop_join_px) {
        return (StrokeStart){in->pmx, in->pmy, 1.0f};
    }
    return (StrokeStart){g->player.cursor_x, g->player.cursor_y, (float)span};
}

void player_skills_step(GameState *g, const BrushInput *valid_in)
{
    if (g == NULL) {
        return;
    }
    const RunModifiers *mods = &g->internal.mods;
    const bool was_painting = g->player.painting;

    decay_timer(&g->player.cyclone_cd);
    decay_timer(&g->player.cyclone_ccw_cd);
    if (g->internal.cyclone_pair_t > 0.0f) {
        decay_timer(&g->internal.cyclone_pair_t);
        if (g->internal.cyclone_pair_t <= 0.0f) {
            if (g->internal.cyclone_pair_spin > 0 &&
                g->player.cyclone_ccw_cd < g->player.cyclone_cd) {
                g->player.cyclone_ccw_cd = g->player.cyclone_cd;
            } else if (g->internal.cyclone_pair_spin < 0 &&
                       g->player.cyclone_cd < g->player.cyclone_ccw_cd) {
                g->player.cyclone_cd = g->player.cyclone_ccw_cd;
            }
            g->internal.cyclone_pair_spin = 0;
        }
    }
    decay_timer(&g->internal.ink_regen_pause_t);
    decay_timer(&g->internal.boss_deflect_hitstop_cd);
    if (g->player.gale_max_charges <= 0) {
        g->player.gale_max_charges = mods->gale_max_charges > 0 ? mods->gale_max_charges : 1;
    }
    if (g->player.gale_charges < g->player.gale_max_charges) {
        if (g->player.gale_cd > 0.0f) {
            g->player.gale_cd -= INK_FIXED_DT;
        }
        if (g->player.gale_cd <= 1e-4f) {
            ++g->player.gale_charges;
            if (g->player.gale_charges < g->player.gale_max_charges) {
                g->player.gale_cd = mods->gale_cd;
            } else {
                g->player.gale_cd = 0.0f;
            }
        }
    } else if (g->player.gale_cd > 0.0f) {
        decay_timer(&g->player.gale_cd);
    }
    decay_timer(&g->player.surge_t);
    if (g->run.chain_t > 0.0f) {
        g->run.chain_t -= INK_FIXED_DT;
        if (g->run.chain_t <= 1e-4f) {
            g->run.chain_t = 0.0f;
            g->run.chain = 0;
        }
    }
    for (int32_t i = 0; i < g->shrine_count && i < GAME_MAX_SHRINES; ++i) {
        decay_timer(&g->shrines[i].invuln_t);
    }

    g->player.cyclone_cd_total = mods->cyclone_cd;
    g->player.gale_cd_total = mods->gale_cd;
    g->player.painting = false;
    g->player.stroke_speed = 0.0f;
    g->internal.stroke_active = false;
    g->internal.stroke_x0 = 0.0f;
    g->internal.stroke_y0 = 0.0f;
    g->internal.stroke_x1 = 0.0f;
    g->internal.stroke_y1 = 0.0f;
    g->internal.stroke_rad_px = 0.0f;

    if (valid_in != NULL) {
        const StrokeStart start = stroke_start(g, valid_in, was_painting && valid_in->paint);
        g->player.cursor_x = valid_in->mx;
        g->player.cursor_y = valid_in->my;

        const double aim_dx = (double)valid_in->mx - (double)valid_in->pmx;
        const double aim_dy = (double)valid_in->my - (double)valid_in->pmy;
        const double aim_dist = hypot(aim_dx, aim_dy);
        const double mdx = (double)valid_in->mx - (double)start.x0;
        const double mdy = (double)valid_in->my - (double)start.y0;
        const double mdist_d = hypot(mdx, mdy);
        const float mdist = mdist_d > 1e6 ? 1e6f : (float)mdist_d;
        g->player.stroke_speed = mdist / start.ticks * (float)INK_TICK_HZ;

        if (aim_dist > 2.0) {
            const float nx = (float)(aim_dx / aim_dist);
            const float ny = (float)(aim_dy / aim_dist);
            if (g->player.aim_x == 0.0f && g->player.aim_y == 0.0f) {
                g->player.aim_x = nx;
                g->player.aim_y = ny;
            } else {
                const float dot = g->player.aim_x * nx + g->player.aim_y * ny;
                if (dot < -0.5f) {
                    /* Sharp reversal (> 120 deg): snap immediately so a 180 deg turn never
                     * renormalizes back to the old aim direction. */
                    g->player.aim_x = nx;
                    g->player.aim_y = ny;
                } else {
                    const float ax = g->player.aim_x * 0.65f + nx * 0.35f;
                    const float ay = g->player.aim_y * 0.65f + ny * 0.35f;
                    const float al = hypotf(ax, ay);
                    if (al > 1e-6f) {
                        g->player.aim_x = ax / al;
                        g->player.aim_y = ay / al;
                    } else {
                        g->player.aim_x = nx;
                        g->player.aim_y = ny;
                    }
                }
            }
        }

        if (valid_in->paint) {
            g->player.idle_t = 0.0f;
            const float raw_cost = (PLAYER_STROKE_BASE_COST + mdist * PLAYER_STROKE_DIST_COST) *
                                   player_skills_surge_cost_mul(g) * mods->stroke_cost_mul;
            const bool free_ink = g->internal.sandbox_infinite_ink;
            const bool free_dry = mods->dry_zero_cost && g->player.ink < 20.0f;
            if (free_ink || g->player.ink > 0.5f || free_dry) {
                if (free_ink) {
                    player_skills_refill_sandbox_ink(g);
                } else if (!free_dry) {
                    const float spent = fminf(g->player.ink, raw_cost);
                    g->player.ink -= spent;
                    if (g->player.ink < 0.0f) {
                        g->player.ink = 0.0f;
                    }
                }
                const bool dry = g->player.ink < 20.0f;
                g->player.dry = dry;

                const float dry_force =
                    mods->dry_force_override > 0.0f ? mods->dry_force_override : 0.46f;
                const float state_force =
                    dry ? dry_force : (g->player.surge_t > 0.0f ? 1.18f : 1.0f);
                const float force_scale = state_force * mods->brush_force_mul;
                const float ink_scale = dry ? 0.34f : 1.0f;
                const float base_rad = dry ? 2.8f : (g->player.surge_t > 0.0f ? 4.2f : 3.7f);
                const float rad = base_rad * mods->brush_radius_mul;

                const int steps = (int)ink_clampf(mdist / 5.0f, 1.0f, 18.0f);
                const GameVec2 force =
                    player_skills_stroke_force(mdx / (double)start.ticks, mdy / (double)start.ticks,
                                               force_scale, g->fluid.cfg.max_vel);
                const float fx = force.x;
                const float fy = force.y;
                const float ink_amt = ink_clampf(0.26f + mdist * 0.011f, 0.26f, 0.65f) /
                                      (float)steps * 2.35f * ink_scale;
                const float storm_amt =
                    (mods->surge_stroke_storm && g->player.surge_t > 0.0f && !dry)
                        ? (ink_clampf(0.18f + mdist * 0.008f, 0.18f, 0.45f) / (float)steps * 2.1f)
                        : 0.0f;
                const float dye[FLUID_MAX_CHANNELS] = {ink_amt, 0.0f, storm_amt, 0.0f};
                const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
                const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;

                for (int k = 1; k <= steps; ++k) {
                    if (dry && (((int)(g->ticks & 1u) + k) % 2 == 0)) {
                        continue;
                    }
                    const double t = (double)k / (double)steps;
                    const float px = (float)((double)start.x0 + mdx * t);
                    const float py = (float)((double)start.y0 + mdy * t);
                    fluid_splat(&g->fluid, px, py, rad, fx, fy, dye);
                    if (mods->twin_brush) {
                        fluid_splat(&g->fluid, 2.0f * sx - px, 2.0f * sy - py, rad, -fx, -fy, dye);
                    }
                }
                g->player.painting = true;
                g->internal.stroke_active = true;
                g->internal.stroke_x0 = start.x0;
                g->internal.stroke_y0 = start.y0;
                g->internal.stroke_x1 = valid_in->mx;
                g->internal.stroke_y1 = valid_in->my;
                g->internal.stroke_rad_px = rad * FLUID_CELL_PX + 24.0f;

                if (!dry && mods->stroke_ember_interval > 0.0f) {
                    player_skills_emit_ember_trail(
                        g, &g->internal.ember_tip_dist, mods->stroke_ember_interval,
                        (EmberTrailSegment){
                            .px = start.x0,
                            .py = start.y0,
                            .x = valid_in->mx,
                            .y = valid_in->my,
                            .vx = fx * 0.35f,
                            .vy = fy * 0.35f,
                            .rad = mods->stroke_ember_rad,
                            .fire_amt = mods->stroke_ember_amt * mods->stroke_ember_mul,
                        });
                }

                upgrades_fire_on_stroke(g, start.x0, start.y0, valid_in->mx, valid_in->my, fx, fy,
                                        mdist);
            } else {
                g->player.dry = true;
            }
        }
        enso_step(g, start.x0, start.y0, valid_in->mx, valid_in->my, g->player.painting);

        bool cyclone_cast = false;
        if (valid_in->cyclone) {
            const bool use_saved = valid_in->has_cyclone_pos && isfinite(valid_in->cyclone_x) &&
                                   isfinite(valid_in->cyclone_y);
            const float cx = use_saved ? ink_clampf(valid_in->cyclone_x, -(float)INK_SCREEN_W,
                                                    2.0f * (float)INK_SCREEN_W)
                                       : valid_in->mx;
            const float cy = use_saved ? ink_clampf(valid_in->cyclone_y, -(float)INK_SCREEN_H,
                                                    2.0f * (float)INK_SCREEN_H)
                                       : valid_in->my;
            cyclone_cast = cast_cyclone(g, cx, cy, valid_in->cyclone_ccw ? -1.0f : 1.0f);
        }
        /* Regen runs after the Cyclone so a successful cast never refunds part of its own cost
         * on the same tick, but before Gale so Gale keeps its existing ink check. */
        if (!valid_in->paint && !cyclone_cast) {
            regen_ink_idle(g);
        }
        if (valid_in->gale) {
            cast_gale(g);
        }
    } else {
        enso_step(g, g->player.cursor_x, g->player.cursor_y, g->player.cursor_x, g->player.cursor_y,
                  false);
        regen_ink_idle(g);
    }
    g->internal.brush_tick = g->ticks;

    for (int32_t i = 0; i < GAME_MAX_ACTIVE_CYCLONES; ++i) {
        ActiveCyclone *ac = &g->internal.cyclones[i];
        if (!ac->active) {
            continue;
        }
        ac->life -= INK_FIXED_DT;
        if (ac->life > ac->max_life * 0.45f) {
            const float sdye[FLUID_MAX_CHANNELS] = {0.14f, 0.0f, ac->storm_sustain, 0.0f};
            const float spin = ac->spin < 0.0f ? -1.0f : 1.0f;
            fluid_swirl(&g->fluid, ac->x, ac->y, ac->rad_cells, 18.0f * spin, sdye);
        }
        if (ac->life <= 1e-4f) {
            ac->active = false;
        }
    }

    if (g->internal.boss_vortex_t > 0.0f) {
        g->internal.boss_vortex_t -= INK_FIXED_DT;
        fluid_swirl(&g->fluid, g->internal.boss_vortex_x, g->internal.boss_vortex_y, 14.0f, -36.0f,
                    NULL);
        if (g->internal.boss_vortex_t <= 1e-4f) {
            g->internal.boss_vortex_t = 0.0f;
        }
    }
}
