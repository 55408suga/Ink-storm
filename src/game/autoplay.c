#include "game.h"

#include "core.h"
#include "enemies/enemy_defs.h"
#include "player/player_skills.h"
#include "roguelike/rewards.h"

#include <math.h>
#include <stddef.h>

BrushInput game_autoplay_input(const GameState *g)
{
    BrushInput in = {0};
    if (g == NULL) {
        return in;
    }
    const float cx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float cy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float bx = g->player.cursor_x;
    const float by = g->player.cursor_y;

    in.pmx = bx;
    in.pmy = by;
    in.mx = bx;
    in.my = by;

    if (g->phase != RUN_PHASE_PLAYING) {
        return in;
    }

    const float t = (float)g->ticks * INK_FIXED_DT;
    const bool resting = g->player.idle_t > 0.01f || g->internal.ink_regen_pause_t > 0.0f;
    const bool ink_dip = (g->player.ink < 14.0f) || (resting && g->player.ink < 46.0f);

    const float orbit_a = t * 2.8f;
    const float orbit_r = 130.0f + 65.0f * sinf(orbit_a * 0.6f);
    float tx = cx + cosf(orbit_a) * orbit_r * 1.38f;
    float ty = cy + sinf(orbit_a * 1.18f) * orbit_r * 0.90f;
    bool want_paint = !ink_dip;

    /* Scan active entities once for orbs, projectiles, slam targets, lightning strikes, and boss.
     */
    const uint32_t hw = g->ecs.high_water;
    float best_orb_d2 = (ink_dip || g->player.ink < 0.55f * g->player.ink_max) ? (620.0f * 620.0f)
                                                                               : (250.0f * 250.0f);
    bool has_orb = false;
    float orb_x = cx;
    float orb_y = cy;

    float best_p_score = 1e12f;
    bool has_proj = false;
    float proj_x = cx;
    float proj_y = cy;
    float proj_vx = 0.0f;
    float proj_vy = 0.0f;
    int32_t close_proj_n = 0;
    float urgent_d2 = 1e12f;
    float clx = cx;
    float cly = cy;
    float cl_vx = 0.0f;
    float cl_vy = 0.0f;
    bool fireball_near_ink = false;
    float fb_x = cx;
    float fb_y = cy;
    float fb_vx = 0.0f;
    float fb_vy = 0.0f;

    float best_slam_d2 = 520.0f * 520.0f;
    bool has_slam_target = false;
    float slam_x = cx;
    float slam_y = cy;

    bool has_strike = false;
    float strike_x = cx;
    float strike_y = cy;

    bool has_boss = false;
    bool boss_in_break = false;
    bool save_for_vortex_clash = false;
    float best_boss_d2 = 1e18f;
    float boss_x = cx;
    float boss_y = 140.0f;

    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        if (tr == NULL || tr->dissolving) {
            continue;
        }
        if (ecs_has_mask(&g->ecs, id, COMP_INK_ORB)) {
            const float dx = tr->x - bx;
            const float dy = tr->y - by;
            const float d2 = dx * dx + dy * dy;
            if (d2 < best_orb_d2) {
                best_orb_d2 = d2;
                has_orb = true;
                orb_x = tr->x;
                orb_y = tr->y;
            }
        } else if (ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
            const ProjComp *p = game_proj(g, id);
            const VelocityComp *vel = game_velocity(g, id);
            if (p == NULL || vel == NULL || p->deflected) {
                continue;
            }
            const float dx = tr->x - cx;
            const float dy = tr->y - cy;
            const float d2 = dx * dx + dy * dy;
            if (d2 < 280.0f * 280.0f) {
                ++close_proj_n;
                if (d2 < urgent_d2) {
                    urgent_d2 = d2;
                    clx = tr->x;
                    cly = tr->y;
                    cl_vx = vel->vx;
                    cl_vy = vel->vy;
                }
            }
            if (p->kind == PROJ_FIREBALL && !fireball_near_ink) {
                float dye[FLUID_MAX_CHANNELS] = {0};
                fluid_sample(&g->fluid, tr->x, tr->y, NULL, NULL, dye);
                if (dye[0] > 0.14f) {
                    fireball_near_ink = true;
                    fb_x = tr->x;
                    fb_y = tr->y;
                    fb_vx = vel->vx;
                    fb_vy = vel->vy;
                }
            }
            const float prio = (p->kind == PROJ_FIREBALL || p->kind == PROJ_BOUNCE_ORB ||
                                p->kind == PROJ_HOMING_OFUDA)
                                   ? 0.65f
                                   : 1.0f;
            const float score = d2 * prio;
            if (d2 > 34.0f * 34.0f && d2 < 460.0f * 460.0f && score < best_p_score) {
                best_p_score = score;
                has_proj = true;
                proj_x = tr->x;
                proj_y = tr->y;
                proj_vx = vel->vx;
                proj_vy = vel->vy;
            }
        } else if (ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            const GimmickComp *gim = game_gimmick(g, id);
            if (gim != NULL && gim->kind == (int32_t)GIMMICK_LIGHTNING_STRIKE) {
                const float dx = tr->x - cx;
                const float dy = tr->y - cy;
                if (dx * dx + dy * dy <= 56.0f * 56.0f) {
                    has_strike = true;
                    strike_x = tr->x;
                    strike_y = tr->y;
                }
            }
        } else if (ecs_has_mask(&g->ecs, id, COMP_ENEMY)) {
            if (!game_enemy_is_targetable(g, id)) {
                continue;
            }
            const EnemyComp *en = game_enemy(g, id);
            if (en == NULL) {
                continue;
            }
            const bool is_grounded_nue =
                (en->def_id == ENEMY_BOSS_NUE && en->ai_state == 1 && en->fire_cd >= 0.6f);
            const bool is_dasher = en->def_id == ENEMY_SHADOW_DASHER;
            const bool is_iron_counter =
                en->def_id == ENEMY_IRON_DIVER &&
                (iron_diver_can_gale_parry(en) || iron_diver_is_armor_broken(en));
            const bool is_slam_cand = en->def_id == ENEMY_UMBRELLA ||
                                      en->def_id == ENEMY_STONE_ONI || en->def_id == ENEMY_DARUMA ||
                                      en->def_id == ENEMY_HOROKU || en->def_id == ENEMY_MIRROR ||
                                      en->def_id == ENEMY_TANUKI || is_dasher || is_iron_counter ||
                                      is_grounded_nue;
            if (is_slam_cand) {
                const float dx = tr->x - cx;
                const float dy = tr->y - cy;
                const float d2 = dx * dx + dy * dy;
                const float limit_r =
                    is_grounded_nue ? 520.0f : ((is_dasher || is_iron_counter) ? 340.0f : 260.0f);
                const float limit_d2 = limit_r * limit_r;
                if (d2 < limit_d2 && d2 < best_slam_d2) {
                    best_slam_d2 = d2;
                    has_slam_target = true;
                    slam_x = tr->x;
                    slam_y = tr->y;
                }
            }
            if (game_is_boss_enemy(en->def_id) || game_is_boss_part(en->def_id)) {
                const BossComp *bc = game_boss(g, id);
                if (bc != NULL && bc->phase_idx >= 1 &&
                    (en->def_id == ENEMY_BOSS_TENGU || en->def_id == ENEMY_BOSS_RYU)) {
                    save_for_vortex_clash = true;
                }
                const bool on_screen = tr->x >= 60.0f && tr->x <= (float)INK_SCREEN_W - 60.0f &&
                                       tr->y >= 60.0f && tr->y <= (float)INK_SCREEN_H - 60.0f;
                const float dx = tr->x - cx;
                const float dy = tr->y - cy;
                const float d2 = (dx * dx + dy * dy) * (on_screen ? 1.0f : 16.0f);
                if (d2 < best_boss_d2) {
                    best_boss_d2 = d2;
                    has_boss = true;
                    boss_in_break = (bc != NULL && bc->break_t > 0.0f);
                    boss_x = tr->x;
                    boss_y = tr->y;
                }
            }
        }
    }

    const float cyc_cost = player_skills_next_tick_cyclone_cost(g);
    const float gale_cost = player_skills_next_tick_gale_cost(g);
    float ink_avail = g->player.ink;
    bool want_slam_gale = false;

    if (ink_dip) {
        want_paint = false;
        if (has_orb) {
            tx = orb_x;
            ty = orb_y;
        } else if (has_proj) {
            tx = proj_x;
            ty = proj_y;
        }
    } else if (has_strike) {
        /* Paint an ink lightning rod over incoming shrine lightning strikes. */
        tx = strike_x + cosf(t * 14.0f) * 16.0f;
        ty = strike_y + sinf(t * 14.0f) * 16.0f;
        want_paint = true;
    } else if (has_slam_target) {
        const float dx = slam_x - cx;
        const float dy = slam_y - cy;
        const float d = hypotf(dx, dy);
        if (d > 1e-6f) {
            tx = slam_x - (dx / d) * 32.0f;
            ty = slam_y - (dy / d) * 32.0f;
        } else {
            tx = slam_x;
            ty = slam_y;
        }
        want_paint = true;
        if (hypotf(slam_x - bx, slam_y - by) < 165.0f && g->player.gale_charges > 0) {
            want_slam_gale = true;
        }
    } else if (has_proj) {
        const float psp = hypotf(proj_vx, proj_vy);
        if (psp > 1e-6f) {
            const float nx = -proj_vy / psp;
            const float ny = proj_vx / psp;
            const float slash = sinf(t * 10.5f) * 62.0f;
            tx = proj_x + nx * slash;
            ty = proj_y + ny * slash;
        } else {
            tx = proj_x;
            ty = proj_y;
        }
        want_paint = true;
    } else if (has_boss && boss_in_break) {
        tx = boss_x + cosf(t * 5.0f) * 48.0f;
        ty = boss_y + sinf(t * 5.0f) * 40.0f;
        want_paint = true;
    } else if (has_orb && g->player.ink < 0.82f * g->player.ink_max) {
        tx = orb_x;
        ty = orb_y;
        want_paint = false;
    } else if (has_boss) {
        tx = boss_x + cosf(t * 4.5f) * 85.0f;
        ty = boss_y + sinf(t * 4.5f) * 60.0f + 45.0f;
        want_paint = true;
    }

    const bool cw_ready = g->player.cyclone_cd <= 0.0f;
    const bool ccw_ready = g->player.cyclone_ccw_cd <= 0.0f;
    const bool boss_counter_cw = g->internal.boss_vortex_t > 0.0f || g->internal.ryu_coil_t > 0.0f;
    const bool other_cyc_cooling =
        (g->player.cyclone_cd > 0.0f) || (g->player.cyclone_ccw_cd > 0.0f);
    /* During an active boss reverse-vortex, spend down to exact cast cost (0 reserve) and stop
     * painting to recover ink if currently below cast cost so Gale Counter is not starved. */
    const float cyc_reserve = boss_counter_cw ? 0.0f : (other_cyc_cooling ? 24.0f : 4.0f);
    if (boss_counter_cw && cw_ready && ink_avail < cyc_cost) {
        want_paint = false;
        if (has_orb) {
            tx = orb_x;
            ty = orb_y;
        } else {
            tx = g->internal.boss_vortex_t > 0.0f ? g->internal.boss_vortex_x : cx;
            ty = g->internal.boss_vortex_t > 0.0f ? g->internal.boss_vortex_y : cy;
        }
    }
    bool want_cyclone = false;
    float cyc_tx = tx;
    float cyc_ty = ty;
    float cyc_vx = 0.0f;
    float cyc_vy = 0.0f;
    if ((cw_ready || (ccw_ready && !boss_counter_cw)) && ink_avail >= cyc_cost + cyc_reserve) {
        if (boss_counter_cw && cw_ready) {
            const float vx = g->internal.boss_vortex_t > 0.0f ? g->internal.boss_vortex_x : cx;
            const float vy = g->internal.boss_vortex_t > 0.0f ? g->internal.boss_vortex_y : cy;
            tx = vx;
            ty = vy;
            if (hypotf(bx - vx, by - vy) <= PLAYER_VORTEX_CLASH_RADIUS_PX - 10.0f) {
                want_cyclone = true;
                cyc_tx = vx;
                cyc_ty = vy;
            }
        } else if (!save_for_vortex_clash && fireball_near_ink) {
            want_cyclone = true;
            cyc_tx = fb_x;
            cyc_ty = fb_y;
            cyc_vx = fb_vx;
            cyc_vy = fb_vy;
            tx = fb_x;
            ty = fb_y;
        } else if (!save_for_vortex_clash &&
                   ((has_boss ? (close_proj_n >= 4 || urgent_d2 < 105.0f * 105.0f)
                              : (close_proj_n >= 2 || urgent_d2 < 145.0f * 145.0f)) ||
                    (has_boss && has_proj && (g->ticks % UINT64_C(95) == 0)))) {
            want_cyclone = true;
            const float target_x = close_proj_n > 0 ? clx : proj_x;
            const float target_y = close_proj_n > 0 ? cly : proj_y;
            cyc_tx = target_x;
            cyc_ty = target_y;
            cyc_vx = close_proj_n > 0 ? cl_vx : proj_vx;
            cyc_vy = close_proj_n > 0 ? cl_vy : proj_vy;
            tx = target_x;
            ty = target_y;
        }
    }

    float next_mx =
        ink_clampf(bx + ink_clampf(tx - bx, -34.0f, 34.0f), 90.0f, (float)INK_SCREEN_W - 90.0f);
    float next_my =
        ink_clampf(by + ink_clampf(ty - by, -34.0f, 34.0f), 88.0f, (float)INK_SCREEN_H - 82.0f);
    if (fluid_is_solid(&g->fluid, next_mx, next_my)) {
        float snx = 0.0f;
        float sny = 0.0f;
        if (fluid_solid_normal(&g->fluid, next_mx, next_my, &snx, &sny)) {
            next_mx = ink_clampf(next_mx + snx * 28.0f, 90.0f, (float)INK_SCREEN_W - 90.0f);
            next_my = ink_clampf(next_my + sny * 28.0f, 88.0f, (float)INK_SCREEN_H - 82.0f);
        }
    }

    if (want_cyclone) {
        const float cyc_rad_px =
            PLAYER_CYCLONE_BASE_RAD_CELLS * g->internal.mods.cyclone_radius_mul * FLUID_CELL_PX;
        bool overlap_active = false;
        if (other_cyc_cooling && !boss_counter_cw) {
            for (int32_t i = 0; i < GAME_MAX_ACTIVE_CYCLONES; ++i) {
                const ActiveCyclone *ac = &g->internal.cyclones[i];
                if (!ac->active) {
                    continue;
                }
                const float r_px = ac->rad_cells * FLUID_CELL_PX;
                if (hypotf(ac->x - next_mx, ac->y - next_my) < r_px * 1.25f) {
                    overlap_active = true;
                    break;
                }
            }
        }
        if (!overlap_active && hypotf(next_mx - cyc_tx, next_my - cyc_ty) <= cyc_rad_px) {
            bool use_ccw = false;
            if (!boss_counter_cw) {
                const float sx = cx - cyc_tx;
                const float sy = cy - cyc_ty;
                const float cross = cyc_vx * sy - cyc_vy * sx;
                const bool want_ccw = cross < 0.0f;
                use_ccw = want_ccw ? ccw_ready : !cw_ready;
            }
            in.cyclone = true;
            in.cyclone_ccw = use_ccw;
            ink_avail -= cyc_cost;
        }
    }

    if (want_slam_gale && ink_avail >= gale_cost + 2.0f) {
        in.gale = true;
    } else if (!in.cyclone && g->player.gale_charges > 0 && ink_avail >= gale_cost + 12.0f &&
               ((g->internal.blazing_active || has_boss) && (g->ticks % UINT64_C(130) == 35))) {
        in.gale = true;
    }

    in.mx = next_mx;
    in.my = next_my;
    in.paint = want_paint && !in.cyclone && !in.gale;
    return in;
}

GameCommand game_autoplay_command(const GameState *g)
{
    if (g == NULL || g->phase != RUN_PHASE_REWARD) {
        return (GameCommand){.type = CMD_NONE, .arg = 0};
    }
    if (g->run.reward.kind == REWARD_KIND_FALLBACK) {
        if (g->shrine_count > 0 && g->shrines[0].hp < g->shrines[0].max_hp &&
            g->run.reward.repair_available) {
            return (GameCommand){.type = CMD_REPAIR_SHRINE, .arg = 0};
        }
        if (g->run.reward.crystal_reward > 0) {
            return (GameCommand){.type = CMD_PICK_ENDLESS_CRYSTAL, .arg = 0};
        }
        if (g->run.reward.repair_available) {
            return (GameCommand){.type = CMD_REPAIR_SHRINE, .arg = 0};
        }
        return (GameCommand){.type = CMD_NONE, .arg = 0};
    }
    if (g->shrine_count > 0 && g->shrines[0].hp <= 4 && g->run.reward.repair_available) {
        return (GameCommand){.type = CMD_REPAIR_SHRINE, .arg = 0};
    }
    const uint8_t max_rlv = meta_upgrade_max_level(META_UPG_REROLLS);
    const uint8_t rlv = g->config.meta_upgrade_lv[META_UPG_REROLLS] > max_rlv
                            ? max_rlv
                            : g->config.meta_upgrade_lv[META_UPG_REROLLS];
    const int32_t act_rerolls = 1 + (int32_t)rlv;
    if (g->run.reward.kind == REWARD_KIND_OMEN && g->run.reward.choice_count > 0) {
        /* A wounded shrine takes the first choice, 凪 whenever it is offered. */
        const bool wounded = g->shrine_count > 0 && g->shrines[0].hp * 2 <= g->shrines[0].max_hp;
        return (GameCommand){
            .type = CMD_PICK_REWARD,
            .arg = wounded ? 0 : (int32_t)(g->ticks % (uint64_t)g->run.reward.choice_count),
        };
    }
    const bool pickable_offer =
        g->run.reward.kind == REWARD_KIND_UPGRADE || g->run.reward.kind == REWARD_KIND_RELIC;
    if (pickable_offer && g->run.rerolls_left == act_rerolls && rewards_can_reroll(g)) {
        return (GameCommand){.type = CMD_REROLL_REWARD, .arg = 0};
    }
    if (pickable_offer && g->run.reward.choice_count > 0) {
        return (GameCommand){
            .type = CMD_PICK_REWARD,
            .arg = (int32_t)(g->ticks % (uint64_t)g->run.reward.choice_count),
        };
    }
    if (g->run.reward.repair_available) {
        return (GameCommand){.type = CMD_REPAIR_SHRINE, .arg = 0};
    }
    return (GameCommand){.type = CMD_NONE, .arg = 0};
}
