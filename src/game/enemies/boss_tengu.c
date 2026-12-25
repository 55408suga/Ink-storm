#include "core.h"
#include "enemies/boss_break.h"
#include "enemies/enemy_defs.h"
#include "enemies/projectiles.h"
#include "roguelike/stage_gimmicks.h"

#include <math.h>
#include <stddef.h>

/* A round is the pattern list played once. The boss then catches its breath, sinking low enough to
 * be reached: the pause is the player's turn to refill, or to finish the stagger. */
#define TENGU_BREATH_S 1.7f
#define TENGU_BREATH_DROP_PX 70.0f
#define TENGU_CROSSING_CLIMB_PX 95.0f
#define TENGU_SECOND_FAN_S 0.60f
#define TENGU_VOLLEY_SECOND_FAN 4

static void emit_tengu_telegraph_cue(GameState *g, const EnemyComp *en, BossComp *boss, int32_t pat,
                                     float x, float y)
{
    static const BossTelegraphCue k_cues[4] = {
        BOSS_CUE_TENGU_FIRE,
        BOSS_CUE_TENGU_ARROW,
        BOSS_CUE_TENGU_STORM,
        BOSS_CUE_TENGU_VORTEX,
    };
    const BossTelegraphCue cue = (pat >= 0 && pat < 4) ? k_cues[pat] : BOSS_CUE_TENGU_FIRE;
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

static void tengu_fire_volley(GameState *g, EntityId id, int32_t pat)
{
    const TransformComp *tr = game_transform(g, id);
    if (tr == NULL) {
        return;
    }
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float base_ang = atan2f(sy - tr->y, sx - tr->x);

    if (pat == 0) {
        /* Pattern A: Twin Fireballs. */
        (void)projectiles_spawn_dir(g, PROJ_FIREBALL, tr->x, tr->y, cosf(base_ang - 0.22f),
                                    sinf(base_ang - 0.22f), 205.0f);
        (void)projectiles_spawn_dir(g, PROJ_FIREBALL, tr->x, tr->y, cosf(base_ang + 0.22f),
                                    sinf(base_ang + 0.22f), 205.0f);
    } else if (pat == 1) {
        /* Pattern B: Fan Arrow Volley (4 arrows). */
        for (int k = -1; k <= 2; ++k) {
            const float ang = base_ang + ((float)k - 0.5f) * 0.22f;
            (void)projectiles_spawn_dir(g, PROJ_ARROW, tr->x, tr->y, cosf(ang), sinf(ang), 235.0f);
        }
    } else if (pat == TENGU_VOLLEY_SECOND_FAN) {
        /* The second fan aims through the gaps the first one left open. */
        for (int k = -1; k <= 1; ++k) {
            const float ang = base_ang + (float)k * 0.22f;
            (void)projectiles_spawn_dir(g, PROJ_ARROW, tr->x, tr->y, cosf(ang), sinf(ang), 235.0f);
        }
    } else if (pat == 2) {
        /* Pattern C: Storm Orb + Twin Arrows (arrows launch from wing offsets outside the storm
         * orb's initial dye radius so they don't self-accelerate on spawn). */
        const float px = -sinf(base_ang) * 28.0f;
        const float py = cosf(base_ang) * 28.0f;
        (void)projectiles_spawn_dir(g, PROJ_STORM_ORB, tr->x, tr->y, cosf(base_ang), sinf(base_ang),
                                    215.0f);
        (void)projectiles_spawn_dir(g, PROJ_ARROW, tr->x - px, tr->y - py, cosf(base_ang - 0.30f),
                                    sinf(base_ang - 0.30f), 245.0f);
        (void)projectiles_spawn_dir(g, PROJ_ARROW, tr->x + px, tr->y + py, cosf(base_ang + 0.30f),
                                    sinf(base_ang + 0.30f), 245.0f);
    }
}

void boss_tengu_spawn(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    BossComp *boss = game_boss_mut(g, id);
    if (tr == NULL || en == NULL || boss == NULL) {
        return;
    }
    en->phase = (int32_t)(ink_rng_f01(&g->rng) * 6283.0f);
    en->fire_cd = 1.1f;
    en->windup = 0.0f;

    boss->pattern = 0;
    boss->pattern_timer = 0.0f;
    boss->phase_idx = 0;
    boss->gale_dx = 0.0f;
    boss->gale_dy = 1.0f;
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
    boss->combo = 0;      /* rounds completed */
    boss->combo_t = 0.0f; /* breath left between two rounds */

    g->run.boss_id = id;
    g->internal.last_boss_x = tr->x;
    g->internal.last_boss_y = tr->y;
    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;

    static const float k_swirl_dye[FLUID_MAX_CHANNELS] = {0.9f, 0.0f, 0.0f, 0.0f};
    static const float k_splat_dye[FLUID_MAX_CHANNELS] = {0.7f, 0.85f, 0.0f, 0.0f};
    fluid_swirl(&g->fluid, tr->x, tr->y, 16.0f, 52.0f, k_swirl_dye);
    fluid_splat(&g->fluid, tr->x, tr->y, 7.5f, 0.0f, 18.0f, k_splat_dye);
}

void boss_tengu_step(GameState *g, EntityId id)
{
    boss_break_step(g, id);

    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    const HealthComp *hp = game_health(g, id);
    const StatusComp *st = game_status(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    BossComp *boss = game_boss_mut(g, id);
    if (tr == NULL || vel == NULL || hp == NULL || st == NULL || en == NULL || boss == NULL) {
        return;
    }

    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    static const float k_two_pi = 6.2831853f;
    const float ph = (float)en->phase * (k_two_pi / 6283.0f);

    if (boss->break_t > 0.0f) {
        const float drop_y = ink_clampf(225.0f + sinf(2.0f * ph) * 90.0f + 60.0f, 96.0f,
                                        (float)INK_SCREEN_H - 210.0f);
        vel->vx *= 0.85f;
        vel->vy = (vel->vy + (drop_y - tr->y) * 2.4f * INK_FIXED_DT) * 0.85f;
        tr->x = ink_clampf(tr->x + vel->vx * INK_FIXED_DT, 130.0f, (float)INK_SCREEN_W - 130.0f);
        tr->y = ink_clampf(tr->y + vel->vy * INK_FIXED_DT, 96.0f, (float)INK_SCREEN_H - 210.0f);
        tr->facing = atan2f(sy - tr->y, sx - tr->x);
        boss->telegraph = 0.0f;
        boss->gale_t = 0.0f;
        boss->volley_t = 0.0f;
        g->internal.boss_vortex_t = 0.0f;
        en->fire_cd = fmaxf(en->fire_cd, 1.0f);
        return;
    }

    const float slow = st->ink_mark_t > 0.0f ? 0.66f : 1.0f;
    /* Dynamic glide modulation: accelerate slightly through gust sweeps, tense during telegraph. */
    int32_t phase_step = boss->phase_idx >= 1 ? 17 : 15;
    if (boss->gale_t > 0.0f) {
        phase_step += 4;
    } else if (boss->telegraph > 0.35f) {
        phase_step -= 4;
    }
    en->phase = (en->phase + phase_step) % 6283;

    const float tx = sx + sinf(ph) * 390.0f;
    const bool breathing = boss->combo_t > 0.0f && boss->combo_t <= TENGU_BREATH_S;
    /* It climbs to cross above the shrine, which keeps every volley far enough away to be answered,
     * and only sinks for breath out on its wings. */
    const float wing = fabsf(sinf(ph));
    const float breath_drop = breathing ? TENGU_BREATH_DROP_PX * wing : 0.0f;
    const float climb = TENGU_CROSSING_CLIMB_PX * (1.0f - wing);
    const float ty = 225.0f + sinf(2.0f * ph) * 90.0f + breath_drop - climb;
    boss->combo_t = fmaxf(0.0f, boss->combo_t - INK_FIXED_DT);
    vel->vx = (vel->vx + (tx - tr->x) * 2.4f * INK_FIXED_DT * slow) * 0.90f;
    vel->vy = (vel->vy + (ty - tr->y) * 2.4f * INK_FIXED_DT * slow) * 0.90f;
    tr->x = ink_clampf(tr->x + vel->vx * INK_FIXED_DT, 130.0f, (float)INK_SCREEN_W - 130.0f);
    tr->y = ink_clampf(tr->y + vel->vy * INK_FIXED_DT, 96.0f, (float)INK_SCREEN_H - 210.0f);
    tr->facing = atan2f(sy - tr->y, sx - tr->x);

    if (boss->gale_t > 0.0f) {
        boss->gale_t -= INK_FIXED_DT;
        if (boss->gale_t <= 1e-4f) {
            boss->gale_t = 0.0f;
        }
        /* Parting twin wing-gusts sweep crimson wind laterally across the upper-mid arena while
         * leaving a calm sanctuary (>= 120px) around the shrine and a neutral center volley lane.
         */
        static const float k_gale_dye[FLUID_MAX_CHANNELS] = {0.0f, 0.14f, 0.0f, 0.0f};
        const float k_gale_splat_cells = 3.6f;
        const float k_gale_clear_px = 120.0f + k_gale_splat_cells * FLUID_CELL_PX;
        const float perp_x = -boss->gale_dy;
        const float perp_y = boss->gale_dx;
        for (int side = -1; side <= 1; side += 2) {
            const float s = (float)side;
            const float wx = boss->gale_dx * 0.10f + perp_x * (0.995f * s);
            const float wy = boss->gale_dy * 0.10f + perp_y * (0.995f * s);
            for (int k = 1; k <= 4; ++k) {
                const float dist = (float)k * 38.0f;
                const float px = tr->x + wx * dist;
                const float py = tr->y + wy * dist;
                const float sdx = px - sx;
                const float sdy = py - sy;
                if (sdx * sdx + sdy * sdy < k_gale_clear_px * k_gale_clear_px) {
                    continue;
                }
                float fu = 0.0f;
                float fv = 0.0f;
                fluid_sample(&g->fluid, px, py, &fu, &fv, NULL);
                const float along = fu * wx + fv * wy;
                const float add = fmaxf(0.0f, 18.0f - along) * 0.14f;
                fluid_splat(&g->fluid, px, py, k_gale_splat_cells, wx * add, wy * add, k_gale_dye);
            }
        }
    }

    if (hp->invuln_t > 0.0f) {
        const float min_cd = (boss->pattern == 3 ? 0.8f : 0.6f) + 0.15f;
        if (en->fire_cd < min_cd) {
            en->fire_cd = min_cd;
        }
        boss->telegraph = 0.0f;
        boss->volley_t = 0.0f;
        return;
    }

    if (boss->volley_t > 0.0f) {
        boss->volley_t -= INK_FIXED_DT;
        if (boss->volley_t <= 1e-4f && !boss_has_room_to_fire(g, tr)) {
            boss->volley_t = INK_FIXED_DT;
            en->fire_cd = fmaxf(en->fire_cd, INK_FIXED_DT * 2.0f + 0.6f);
        } else if (boss->volley_t <= 1e-4f) {
            boss->volley_t = 0.0f;
            const int32_t fired = boss->volley_pattern;
            tengu_fire_volley(g, id, fired);
            /* Phase 2 answers every arrow fan with a second one. */
            if (fired == 1 && boss->phase_idx >= 1) {
                boss->volley_t = TENGU_SECOND_FAN_S;
                boss->volley_pattern = TENGU_VOLLEY_SECOND_FAN;
                /* A held first fan starts the second one late; the next warning waits for it. */
                const float next_tele = boss->pattern == 3 ? 0.8f : 0.6f;
                en->fire_cd = fmaxf(en->fire_cd, TENGU_SECOND_FAN_S + next_tele + 0.10f);
            }
        }
    }

    const int32_t next_pat = boss->pattern;
    const float tele_dur = next_pat == 3 ? 0.8f : 0.6f;

    en->fire_cd -= INK_FIXED_DT * slow;
    if (en->fire_cd <= 0.0f) {
        boss->telegraph = 0.0f;
        boss->cue_latch = (int32_t)BOSS_CUE_NONE;
        if ((en->elite_flags & ENEMY_FLAG_INTRUDER_BOSS) == 0u) {
            g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
        }
        const float dx = sx - tr->x;
        const float dy = sy - tr->y;
        const float d = hypotf(dx, dy);
        const float dir_x = d > 1e-6f ? dx / d : 0.0f;
        const float dir_y = d > 1e-6f ? dy / d : 1.0f;
        boss->gale_dx = dir_x;
        boss->gale_dy = dir_y;

        const float cd_mul = (boss->phase_idx >= 1 ? 0.8f : 1.0f) * enemy_endless_boss_cd_mul(g);
        if (next_pat == 0) {
            /* Pattern A: Crimson Gale Sweep (0.55s) -> calm (0.25s) -> Twin Fireballs. */
            boss->gale_t = 0.55f;
            boss->volley_t = 0.80f;
            boss->volley_pattern = 0;
            en->fire_cd = 2.25f * cd_mul;
            if (boss->phase_idx >= 1) {
                const float fx =
                    ink_clampf(tr->x + (tr->x < sx ? 140.0f : -140.0f), 170.0f, 1110.0f);
                const float fy = ink_clampf(tr->y + 85.0f, 140.0f, 340.0f);
                stage_gimmicks_spawn_tengu_feather(g, id, fx, fy);
            }
        } else if (next_pat == 1) {
            /* Pattern B: Brief gust (0.25s) -> calm (0.25s) -> 4-Arrow Fan Volley. */
            boss->gale_t = 0.25f;
            boss->volley_t = 0.50f;
            boss->volley_pattern = 1;
            en->fire_cd = 1.95f * cd_mul;
        } else if (next_pat == 2) {
            /* Pattern C: Full Crimson Gale (0.80s) -> calm (0.25s) -> Storm Orb + Twin Arrows,
             * plus a Crimson Feather-Core left hovering for brush counterplay. */
            boss->gale_t = 0.80f;
            boss->volley_t = 1.05f;
            boss->volley_pattern = 2;
            en->fire_cd = 2.35f * cd_mul;
            const float fx = ink_clampf(tr->x + (tr->x < sx ? 150.0f : -150.0f), 170.0f, 1110.0f);
            const float fy = ink_clampf(tr->y + 90.0f, 140.0f, 340.0f);
            stage_gimmicks_spawn_tengu_feather(g, id, fx, fy);
            if (boss->phase_idx >= 1) {
                /* Phase 2 brackets the shrine with a second core: two cuts, or two fireballs. */
                stage_gimmicks_spawn_tengu_feather(g, id, 2.0f * sx - fx, fy);
            }
        } else {
            /* Pattern D (Phase 2): Tengu Fan Reverse Vortex around the shrine. */
            g->internal.boss_vortex_t = 1.2f;
            g->internal.boss_vortex_x = sx;
            g->internal.boss_vortex_y = sy;
            fluid_swirl(&g->fluid, sx, sy, 14.0f, -48.0f, NULL);
            en->fire_cd = 2.0f * cd_mul;
        }

        const int32_t pat_count = boss->phase_idx >= 1 ? 4 : 3;
        boss->pattern = (boss->pattern + 1) % pat_count;
        const float next_tele = boss->pattern == 3 ? 0.8f : 0.6f;
        const bool second_fan = next_pat == 1 && boss->phase_idx >= 1;
        const float busy = boss->volley_t + (second_fan ? TENGU_SECOND_FAN_S : 0.0f);
        en->fire_cd = fmaxf(en->fire_cd, busy + next_tele + 0.10f);
        if (boss->pattern == 0) {
            ++boss->combo;
            boss->combo_t = busy + TENGU_BREATH_S;
            en->fire_cd = fmaxf(en->fire_cd, boss->combo_t + next_tele);
        }
        boss->telegraph_pattern = boss->pattern;
    } else if (en->fire_cd <= tele_dur) {
        if (boss->gale_t <= 0.0f) {
            const float dx = sx - tr->x;
            const float dy = sy - tr->y;
            const float d = hypotf(dx, dy);
            boss->gale_dx = d > 1e-6f ? dx / d : 0.0f;
            boss->gale_dy = d > 1e-6f ? dy / d : 1.0f;
        }
        boss->telegraph_pattern = next_pat;
        boss->telegraph = ink_clampf((tele_dur - en->fire_cd) / tele_dur, 0.0f, 1.0f);
        if (boss->telegraph > 0.0f) {
            emit_tengu_telegraph_cue(g, en, boss, next_pat, tr->x, tr->y);
        }
    } else {
        boss->telegraph = 0.0f;
    }
}
