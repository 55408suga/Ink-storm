#include "core.h"
#include "enemies/boss_break.h"
#include "enemies/enemy_defs.h"
#include "enemies/projectiles.h"
#include "roguelike/waves.h"

#include <math.h>
#include <stddef.h>

/* Every third stop is skipped: the beast lands, turns and dashes again, then tires and stays down
 * longer. boss->combo counts stops, boss->combo_t the delay before the next cloud bolt. */
#define NUE_COMBO_PERIOD 3
#define NUE_TIRED_WINDOW_MUL 1.40f
#define NUE_CLOUD_BOLTS 3
#define NUE_CLOUD_STEP_S 0.28f

static void emit_nue_telegraph_cue(GameState *g, const EnemyComp *en, BossComp *boss,
                                   BossTelegraphCue cue, float x, float y)
{
    if (boss->cue_latch == (int32_t)cue) {
        return;
    }
    boss->cue_latch = (int32_t)cue;
    const bool is_intruder = (en->elite_flags & ENEMY_FLAG_INTRUDER_BOSS) != 0u;
    if (!is_intruder) {
        g->internal.boss_telegraph_cue = cue;
    }
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_TELEGRAPH,
                                 .x = x,
                                 .y = y,
                                 .value = (int32_t)cue,
                                 .flags = is_intruder ? EVF_BOSS_INTRUDER : 0u,
                             });
}

static const GameVec2 k_nue_waypoints[8] = {
    {640.0f, 130.0f}, {1060.0f, 170.0f}, {1080.0f, 360.0f}, {1060.0f, 550.0f},
    {640.0f, 590.0f}, {220.0f, 550.0f},  {200.0f, 360.0f},  {220.0f, 170.0f},
};

static void update_shrine_vector(const TransformComp *tr, BossComp *boss, float sx, float sy)
{
    const float dx = sx - tr->x;
    const float dy = sy - tr->y;
    const float d = hypotf(dx, dy);
    if (d > 1e-6f) {
        boss->gale_dx = dx / d;
        boss->gale_dy = dy / d;
    } else {
        boss->gale_dx = 1.0f;
        boss->gale_dy = 0.0f;
    }
}

static void update_dash_vector(const TransformComp *tr, BossComp *boss, int32_t wp_idx)
{
    const GameVec2 wp = k_nue_waypoints[wp_idx & 7];
    const float dx = wp.x - tr->x;
    const float dy = wp.y - tr->y;
    const float d = hypotf(dx, dy);
    if (d > 1e-6f) {
        boss->gale_dx = dx / d;
        boss->gale_dy = dy / d;
    } else {
        boss->gale_dx = 1.0f;
        boss->gale_dy = 0.0f;
    }
}

void boss_nue_spawn(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    BossComp *boss = game_boss_mut(g, id);
    if (tr == NULL || en == NULL || boss == NULL) {
        return;
    }

    en->ai_state = 0; /* 0 = dash telegraph (0.5s), 1 = stopped (1.5s), 2 = dashing (600px/s) */
    en->phase = 1;    /* First target waypoint */
    en->fire_cd = 0.5f;
    en->windup = 0.0f;

    boss->pattern = 0;
    boss->pattern_timer = 4.0f; /* Pack Call 12s CD (initial grace 4s) */
    boss->phase_idx = 0;
    boss->gale_t = 0.0f;
    boss->part_id = 0;
    boss->parent_id = (EntityId){ECS_INVALID_INDEX, 0};
    boss->telegraph_pattern = 0;
    boss->telegraph = 0.0f;
    boss->stagger = 0.0f;
    boss->stagger_idle_t = 0.0f;
    boss->break_t = 0.0f;
    boss->break_guard_t = 0.0f;
    boss->break_kind = (int32_t)BOSS_BREAK_NONE;
    boss->volley_t = 0.0f;
    boss->volley_pattern = 0;
    boss->window_total = 0.0f;
    boss->window_bonus = 0.0f;
    boss->cue_latch = (int32_t)BOSS_CUE_NONE;
    boss->combo = 0;
    boss->combo_t = 0.0f;
    update_dash_vector(tr, boss, en->phase);

    g->run.boss_id = id;
    g->internal.last_boss_x = tr->x;
    g->internal.last_boss_y = tr->y;
    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;

    static const float k_swirl_dye[FLUID_MAX_CHANNELS] = {0.8f, 0.0f, 0.9f, 0.0f};
    fluid_swirl(&g->fluid, tr->x, tr->y, 16.0f, 52.0f, k_swirl_dye);
}

/* Bolts walk from the beast to the shrine, so the last one is announced by the ones before it.
 * Inking the final mark turns it into a lightning rod. */
static void call_cloud_bolts(GameState *g, const TransformComp *tr, float sx, float sy)
{
    for (int32_t k = 1; k <= NUE_CLOUD_BOLTS; ++k) {
        const float u = (float)k / (float)NUE_CLOUD_BOLTS;
        const float x = tr->x + (sx - tr->x) * u;
        const float y = tr->y + (sy - tr->y) * u;
        if (!fluid_is_solid(&g->fluid, x, y)) {
            boss_spawn_sky_strike(g, x, y, 0.80f + NUE_CLOUD_STEP_S * (float)k);
        }
    }
}

static void begin_next_dash(GameState *g, const TransformComp *tr, VelocityComp *vel,
                            StatusComp *st, EnemyComp *en, BossComp *boss)
{
    const int32_t jump = 2 + (int32_t)(ink_rng_next(&g->rng) % UINT64_C(3));
    en->phase = ((en->phase & 7) + jump) & 7;
    en->ai_state = 0;
    vel->mass_tier = MASS_BOSS;
    st->knockback_t = 0.0f;
    en->windup = 0.0f;
    en->fire_cd = 0.5f;
    boss->window_total = 0.0f;
    boss->window_bonus = 0.0f;
    boss->telegraph = 0.0f;
    update_dash_vector(tr, boss, en->phase);
}

void boss_nue_step(GameState *g, EntityId id)
{
    boss_break_step(g, id);

    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    const HealthComp *hp = game_health(g, id);
    StatusComp *st = game_status_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    BossComp *boss = game_boss_mut(g, id);
    if (tr == NULL || vel == NULL || hp == NULL || st == NULL || en == NULL || boss == NULL) {
        return;
    }

    if (boss->pattern_timer > 0.0f) {
        boss->pattern_timer -= INK_FIXED_DT;
        if (boss->pattern_timer <= 1e-4f) {
            boss->pattern_timer = 0.0f;
        }
    }

    if (st->stun_t > 0.0f) {
        vel->mass_tier = (en->ai_state == 1) ? MASS_MEDIUM : MASS_BOSS;
        if (st->knockback_t <= 0.0f) {
            vel->vx *= 0.85f;
            vel->vy *= 0.85f;
        }
        boss->telegraph = 0.0f;
        return;
    }

    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float slow = st->ink_mark_t > 0.0f ? 0.66f : 1.0f;
    const int32_t wp_idx = en->phase & 7;
    const GameVec2 wp = k_nue_waypoints[wp_idx];

    const float trail_life = boss->phase_idx >= 1 ? 3.5f : 2.0f;

    if (boss->break_t > 0.0f) {
        /* Keep Nue grounded and slam-able across all AI states while freezing dash, windup, and
         * cooldown progression until the break ends. */
        if (en->ai_state != 1) {
            en->ai_state = 1;
            en->windup = 0.0f;
            en->fire_cd = fmaxf(en->fire_cd, 0.75f);
            boss->window_total = fmaxf(boss->window_total, en->fire_cd);
        }
        vel->mass_tier = MASS_MEDIUM;
        if (st->knockback_t <= 0.0f) {
            vel->vx *= 0.8f;
            vel->vy *= 0.8f;
        }
        tr->facing = atan2f(sy - tr->y, sx - tr->x);
        boss->telegraph = 0.0f;
        return;
    }

    if (en->ai_state == 0) {
        /* Dash telegraph (0.5s). Hold telegraph during phase-change invulnerability. */
        vel->mass_tier = MASS_BOSS;
        st->knockback_t = 0.0f;
        vel->vx = 0.0f;
        vel->vy = 0.0f;
        update_dash_vector(tr, boss, wp_idx);
        tr->facing = atan2f(boss->gale_dy, boss->gale_dx);
        boss->telegraph_pattern = 0;

        if (hp->invuln_t > 0.0f) {
            boss->telegraph = 0.0f;
            return;
        }

        en->fire_cd -= INK_FIXED_DT * slow;
        boss->telegraph = ink_clampf((0.5f - en->fire_cd) / 0.5f, 0.0f, 1.0f);
        if (en->fire_cd <= 0.0f) {
            /* Register lightning trail along the dash path (2 simultaneous in Phase 2). */
            if (boss->phase_idx >= 1) {
                g->internal.nue_trail_x[1][0] = g->internal.nue_trail_x[0][0];
                g->internal.nue_trail_x[1][1] = g->internal.nue_trail_x[0][1];
                g->internal.nue_trail_y[1][0] = g->internal.nue_trail_y[0][0];
                g->internal.nue_trail_y[1][1] = g->internal.nue_trail_y[0][1];
                g->internal.nue_trail_t[1] = g->internal.nue_trail_t[0];
            } else {
                g->internal.nue_trail_t[1] = 0.0f;
            }
            g->internal.nue_trail_x[0][0] = tr->x;
            g->internal.nue_trail_y[0][0] = tr->y;
            g->internal.nue_trail_x[0][1] = tr->x;
            g->internal.nue_trail_y[0][1] = tr->y;
            g->internal.nue_trail_t[0] = trail_life;

            en->ai_state = 2;
            en->fire_cd = 1.5f;
            boss->telegraph = 0.0f;
            boss->cue_latch = (int32_t)BOSS_CUE_NONE;
            if ((en->elite_flags & ENEMY_FLAG_INTRUDER_BOSS) == 0u) {
                g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
            }
        } else if (boss->telegraph > 0.0f) {
            emit_nue_telegraph_cue(g, en, boss, BOSS_CUE_NUE_DASH, tr->x, tr->y);
        }
    } else if (en->ai_state == 2) {
        /* Dashing at 600px/s along lightning path (immune to knockback/slam). */
        vel->mass_tier = MASS_BOSS;
        st->knockback_t = 0.0f;
        const float dx = wp.x - tr->x;
        const float dy = wp.y - tr->y;
        const float dist = hypotf(dx, dy);
        const float step_dist = 600.0f * slow * INK_FIXED_DT;

        if (dist > 1e-6f) {
            boss->gale_dx = dx / dist;
            boss->gale_dy = dy / dist;
            tr->facing = atan2f(boss->gale_dy, boss->gale_dx);
        }

        static const float k_dash_dye[FLUID_MAX_CHANNELS] = {0.0f, 0.0f, 0.6f, 0.0f};
        fluid_splat(&g->fluid, tr->x, tr->y, 2.8f, 0.0f, 0.0f, k_dash_dye);

        en->fire_cd -= INK_FIXED_DT;
        const bool reaching_wp = (dist <= step_dist + 8.0f);
        const float target_x = reaching_wp ? wp.x
                                           : ink_clampf(tr->x + boss->gale_dx * step_dist, 72.0f,
                                                        (float)INK_SCREEN_W - 72.0f);
        const float target_y = reaching_wp ? wp.y
                                           : ink_clampf(tr->y + boss->gale_dy * step_dist, 84.0f,
                                                        (float)INK_SCREEN_H - 72.0f);
        const FluidRayHit hit =
            fluid_trace_solid_segment(&g->fluid, tr->x, tr->y, target_x, target_y);
        const bool hit_solid = hit.hit;
        tr->x = hit.hit ? hit.hit_x : target_x;
        tr->y = hit.hit ? hit.hit_y : target_y;
        /* Keep the active trail alive while Nue is drawing it; count its lifetime post-dash. */
        g->internal.nue_trail_x[0][1] = tr->x;
        g->internal.nue_trail_y[0][1] = tr->y;
        g->internal.nue_trail_t[0] = trail_life;

        if (hit_solid || reaching_wp || en->fire_cd <= 0.0f) {
            ++boss->combo;
            if (boss->combo % NUE_COMBO_PERIOD == NUE_COMBO_PERIOD - 1) {
                vel->vx = 0.0f;
                vel->vy = 0.0f;
                begin_next_dash(g, tr, vel, st, en, boss);
                return;
            }
            const bool tired = boss->combo % NUE_COMBO_PERIOD == 0;
            en->ai_state = 1;
            vel->mass_tier = MASS_MEDIUM;
            vel->vx = 0.0f;
            vel->vy = 0.0f;
            en->windup = 0.65f;
            en->fire_cd =
                fmaxf(fmaxf(1.6f, 2.2f * enemy_endless_boss_cd_mul(g)), en->windup + 0.10f) *
                (tired ? NUE_TIRED_WINDOW_MUL : 1.0f);
            boss->window_total = en->fire_cd;
            boss->window_bonus = 0.0f;
            boss->telegraph = 0.0f;
            boss->telegraph_pattern = (boss->phase_idx >= 1 && (boss->pattern & 1) == 1) ? 3 : 1;
            if (boss->telegraph_pattern == 1) {
                update_shrine_vector(tr, boss, sx, sy);
            }
        }
    } else {
        /* Stopped & attacking (2.2s base; vulnerable to gale knockback and slam). */
        vel->mass_tier = MASS_MEDIUM;
        if (st->knockback_t <= 0.0f) {
            vel->vx *= 0.8f;
            vel->vy *= 0.8f;
        }
        tr->facing = atan2f(sy - tr->y, sx - tr->x);

        if (hp->invuln_t > 0.0f) {
            /* Freeze both windup and stop-exit timers during phase invulnerability so Nue never
             * abandons a warned shot or starts dashing while invulnerable. */
            boss->telegraph = 0.0f;
            return;
        }
        if (en->windup > 0.0f) {
            boss->telegraph_pattern = (boss->phase_idx >= 1 && (boss->pattern & 1) == 1) ? 3 : 1;
            if (boss->telegraph_pattern == 1) {
                update_shrine_vector(tr, boss, sx, sy);
            }
            en->windup -= INK_FIXED_DT * slow;
            boss->telegraph = ink_clampf((0.65f - en->windup) / 0.65f, 0.0f, 1.0f);
            if (en->windup <= 0.0f) {
                en->windup = 0.0f;
                boss->telegraph = 0.0f;
                boss->cue_latch = (int32_t)BOSS_CUE_NONE;
                if ((en->elite_flags & ENEMY_FLAG_INTRUDER_BOSS) == 0u) {
                    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
                }
                if (!boss_has_room_to_fire(g, tr)) {
                    /* Thrown next to the shrine: the volley is lost rather than unanswerable. */
                } else if (boss->phase_idx >= 1 && (boss->pattern & 1) == 1) {
                    /* Pattern D (Phase 2): Night Cry radial shockwave (radius 200px = 25 cells)
                     * plus 4 diagonal X-pattern Bounce Storm Orbs for deflect counterplay. */
                    fluid_add_radial_impulse(&g->fluid, tr->x, tr->y, 25.0f, 58.0f);
                    static const float k_diag_ang[4] = {0.7853982f, 2.3561945f, -2.3561945f,
                                                        -0.7853982f};
                    for (int k = 0; k < 4; ++k) {
                        const EntityId pid =
                            projectiles_spawn_dir(g, PROJ_BOUNCE_ORB, tr->x, tr->y,
                                                  cosf(k_diag_ang[k]), sinf(k_diag_ang[k]), 220.0f);
                        ProjComp *p =
                            (pid.index != ECS_INVALID_INDEX) ? game_proj_mut(g, pid) : NULL;
                        if (p != NULL) {
                            p->auto_deflect_grace_t = 0.32f;
                        }
                    }
                    if (boss->pattern % 4 == 3) {
                        call_cloud_bolts(g, tr, sx, sy);
                    }
                } else {
                    /* Pattern B: 3-way Bounce Storm Orbs toward the shrine. */
                    const float base_ang = atan2f(sy - tr->y, sx - tr->x);
                    for (int k = -1; k <= 1; ++k) {
                        const float ang = base_ang + (float)k * 0.28f;
                        (void)projectiles_spawn_dir(g, PROJ_BOUNCE_ORB, tr->x, tr->y, cosf(ang),
                                                    sinf(ang), 230.0f);
                    }
                }

                /* Pattern C: Pack Call (up to 2 Kamaitachi, 12s CD scaled, shared escort cap). */
                const int32_t max_escorts = 4 + g->internal.mods.max_alive_add;
                if (boss->pattern_timer <= 0.0f && waves_count_alive_escorts(g) < max_escorts) {
                    boss->pattern_timer = 12.0f * enemy_endless_boss_cd_mul(g);
                    for (int s = 0; s < 2 && waves_count_alive_escorts(g) < max_escorts; ++s) {
                        const float off_x = s == 0 ? -56.0f : 56.0f;
                        const float sx_p =
                            ink_clampf(tr->x + off_x, 84.0f, (float)INK_SCREEN_W - 84.0f);
                        const float sy_p = ink_clampf(tr->y, 96.0f, (float)INK_SCREEN_H - 84.0f);
                        const float spawn_x = fluid_is_solid(&g->fluid, sx_p, sy_p) ? tr->x : sx_p;
                        const float spawn_y = fluid_is_solid(&g->fluid, sx_p, sy_p) ? tr->y : sy_p;
                        (void)waves_spawn_summoned_escort(g, ENEMY_KAMAITACHI, spawn_x, spawn_y);
                    }
                }
                ++boss->pattern;
            } else if (boss->telegraph > 0.0f) {
                const BossTelegraphCue cue =
                    boss->telegraph_pattern == 3 ? BOSS_CUE_NUE_CRY : BOSS_CUE_NUE_ORBS;
                emit_nue_telegraph_cue(g, en, boss, cue, tr->x, tr->y);
            }
        }

        /* Re-arming the dash mid-knockback would zero the gale velocity before the wall slam. */
        if (st->knockback_t <= 0.0f) {
            en->fire_cd -= INK_FIXED_DT * slow;
        }
        if (en->fire_cd <= 0.0f) {
            begin_next_dash(g, tr, vel, st, en, boss);
        }
    }
}
