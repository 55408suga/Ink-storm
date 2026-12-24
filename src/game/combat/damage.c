#include "combat/damage.h"

#include "core.h"
#include "enemies/boss_break.h"
#include "enemies/enemy_defs.h"
#include "roguelike/stage_gimmicks.h"
#include "roguelike/upgrades.h"
#include "roguelike/waves.h"

#include <math.h>
#include <stddef.h>

static const float k_two_pi = 6.2831853f;

/* A boss bar resists bursts: `burst` is the share of the bar lost recently. It scales further hits
 * down as it fills and drains with time, so stacked reactions shorten a fight without skipping it.
 */
#define BOSS_BURST_FULL 0.12f
#define BOSS_BURST_DRAIN_S 0.035f
/* Just enough for a full 叩きつけ on the grounded beast, the hardest single hit in the game. */
#define BOSS_BURST_HIT_MAX 0.11f
#define BOSS_BURST_BREAK_MUL 1.6f
#define ORB_BURST_FULL 0.30f
#define ORB_BURST_DRAIN_S 0.12f
#define ORB_BURST_HIT_MAX 0.20f
#define BOSS_BURST_MIN_MUL 0.15f

#define CHAIN_GRACE_KEEP 10
#define CHAIN_GRACE_STEP 0.0125f
#define CHAIN_GRACE_MIN_MUL 0.45f
#define CHAIN_SCORE_FULL 10
#define CHAIN_SCORE_MAX_MUL 20

static void add_score(GameState *g, int64_t delta)
{
    int64_t next = (int64_t)g->run.score + delta;
    if (next < 0) {
        next = 0;
    } else if (next > META_MAX_SCORE) {
        next = META_MAX_SCORE;
    }
    g->run.score = (int32_t)next;
}

float combat_chain_grace(const GameState *g)
{
    const int32_t past = g->run.chain > CHAIN_GRACE_KEEP ? g->run.chain - CHAIN_GRACE_KEEP : 0;
    return game_chain_grace(g) * fmaxf(CHAIN_GRACE_MIN_MUL, 1.0f - CHAIN_GRACE_STEP * (float)past);
}

/* x1 per link up to 10, then half as much per link, x20 at most. */
static int64_t chain_score_mul(int32_t chain)
{
    if (chain <= 1) {
        return 1;
    }
    const int32_t mul =
        chain <= CHAIN_SCORE_FULL ? chain : CHAIN_SCORE_FULL + (chain - CHAIN_SCORE_FULL) / 2;
    return mul < CHAIN_SCORE_MAX_MUL ? mul : CHAIN_SCORE_MAX_MUL;
}

static void normalize_vec2(float vx, float vy, float *ox, float *oy)
{
    const float len = hypotf(vx, vy);
    if (len > 1e-6f) {
        *ox = vx / len;
        *oy = vy / len;
    } else {
        *ox = 0.0f;
        *oy = 0.0f;
    }
}

static void resolve_orb_spawn_pos(const GameState *g, float x, float y, float dst_x, float dst_y,
                                  float *out_x, float *out_y)
{
    const float fallback_x = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float fallback_y = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    if (!isfinite(x) || !isfinite(y) || !isfinite(dst_x) || !isfinite(dst_y)) {
        *out_x = fallback_x;
        *out_y = fallback_y;
        return;
    }
    if (!fluid_is_solid(&g->fluid, x, y)) {
        const FluidRayHit hit = fluid_trace_solid_segment(&g->fluid, x, y, dst_x, dst_y);
        const float px = hit.hit ? hit.hit_x : dst_x;
        const float py = hit.hit ? hit.hit_y : dst_y;
        if (!fluid_is_solid(&g->fluid, px, py)) {
            *out_x = px;
            *out_y = py;
            return;
        }
    } else if (!fluid_is_solid(&g->fluid, dst_x, dst_y)) {
        *out_x = dst_x;
        *out_y = dst_y;
        return;
    }

    const int cx = (int)ink_clampf(x / FLUID_CELL_PX, 1.0f, (float)(FLUID_W - 2));
    const int cy = (int)ink_clampf(y / FLUID_CELL_PX, 1.0f, (float)(FLUID_H - 2));
    bool found = false;
    float best_d2 = 1e30f;
    float best_x = dst_x;
    float best_y = dst_y;
    for (int r = 1; r <= 8 && !found; ++r) {
        for (int dy = -r; dy <= r; ++dy) {
            const int gy = cy + dy;
            if (gy < 1 || gy > FLUID_H - 2) {
                continue;
            }
            for (int dx = -r; dx <= r; ++dx) {
                if (dx != -r && dx != r && dy != -r && dy != r) {
                    continue;
                }
                const int gx = cx + dx;
                if (gx < 1 || gx > FLUID_W - 2) {
                    continue;
                }
                const float px = ((float)gx + 0.5f) * FLUID_CELL_PX;
                const float py = ((float)gy + 0.5f) * FLUID_CELL_PX;
                if (fluid_is_solid(&g->fluid, px, py)) {
                    continue;
                }
                const float ddx = px - dst_x;
                const float ddy = py - dst_y;
                const float d2 = ddx * ddx + ddy * ddy;
                if (!found || d2 < best_d2) {
                    found = true;
                    best_d2 = d2;
                    best_x = px;
                    best_y = py;
                }
            }
        }
    }
    if (found) {
        *out_x = best_x;
        *out_y = best_y;
        return;
    }
    *out_x = fallback_x;
    *out_y = fallback_y;
}

EntityId combat_spawn_orb(GameState *g, float x, float y)
{
    const EntityId invalid = {ECS_INVALID_INDEX, 0};
    if (g == NULL || !isfinite(x) || !isfinite(y)) {
        return invalid;
    }
    const EntityId id = game_spawn_entity(g, COMP_TRANSFORM | COMP_VELOCITY | COMP_INK_ORB);
    if (id.index == ECS_INVALID_INDEX) {
        return invalid;
    }

    const float angle = ink_rng_f01(&g->rng) * k_two_pi;
    const float speed = 35.0f + 60.0f * ink_rng_f01(&g->rng);
    const float cx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float cy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float dst_x = ink_clampf(x + (cx - x) * 0.10f, 95.0f, (float)INK_SCREEN_W - 95.0f);
    const float dst_y = ink_clampf(y + (cy - y) * 0.10f, 95.0f, (float)INK_SCREEN_H - 80.0f);
    float ox = dst_x;
    float oy = dst_y;
    resolve_orb_spawn_pos(g, x, y, dst_x, dst_y, &ox, &oy);

    TransformComp *tr = game_transform_mut(g, id);
    if (tr != NULL) {
        tr->x = ox;
        tr->y = oy;
        tr->radius = 8.0f;
    }
    VelocityComp *vel = game_velocity_mut(g, id);
    if (vel != NULL) {
        vel->vx = cosf(angle) * speed;
        vel->vy = sinf(angle) * speed;
        vel->drag = 0.94f;
        vel->fluid_coupling = 2.5f;
    }
    InkOrbComp *orb = game_orb_mut(g, id);
    if (orb != NULL) {
        orb->value = COMBAT_ORB_INK_VALUE;
        orb->age = 0.0f;
    }
    return id;
}

static void kill_enemy(GameState *g, EntityId victim, uint32_t dmg_flags, float kx, float ky)
{
    const TransformComp *tr = game_transform(g, victim);
    const EnemyComp *en = game_enemy(g, victim);
    if (tr == NULL || en == NULL) {
        return;
    }
    const float vx = tr->x;
    const float vy = tr->y;
    const EnemyDefId def_id = en->def_id;
    const bool is_elite = en->is_elite;
    const uint32_t elite_flags = en->elite_flags;
    const float absorbed_ink = en->absorbed_ink;
    const BossComp *boss_comp = game_boss(g, victim);
    const int32_t part_id = boss_comp != NULL ? boss_comp->part_id : -1;
    const EntityId parent_id =
        boss_comp != NULL ? boss_comp->parent_id : (EntityId){ECS_INVALID_INDEX, 0};
    const EnemyDef *def = enemy_def_get(def_id);
    if (def == NULL) {
        return;
    }
    g->run.stats.kill_mask |= UINT32_C(1) << (unsigned)def_id;
    if ((dmg_flags & DMG_SLAM) != 0u) {
        ++g->run.stats.slam_kills;
    }
    if (def->on_death_fn != NULL) {
        def->on_death_fn(g, victim, dmg_flags, kx, ky);
    }

    ecs_destroy(&g->ecs, victim);

    const bool is_boss = game_is_boss_enemy(def_id);
    const bool is_boss_part = game_is_boss_part(def_id);
    const bool is_intruder = (elite_flags & ENEMY_FLAG_INTRUDER_BOSS) != 0u;
    if (is_boss) {
        ++g->run.stats.bosses_slain;
        if (is_intruder) {
            if (g->internal.intruder_boss_id.index == victim.index &&
                g->internal.intruder_boss_id.gen == victim.gen) {
                g->internal.intruder_boss_id = (EntityId){ECS_INVALID_INDEX, 0};
            }
            game_drop_pending_boss_telegraph_ex(g, true);
            if (def_id == ENEMY_BOSS_TENGU) {
                g->internal.boss_vortex_t = 0.0f;
                stage_gimmicks_clear_tengu_feathers(g);
            }
        } else {
            g->internal.last_boss_x = vx;
            g->internal.last_boss_y = vy;
            g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
            game_drop_pending_boss_telegraph_ex(g, false);
            if (def_id == ENEMY_BOSS_TENGU) {
                g->internal.boss_vortex_t = 0.0f;
                stage_gimmicks_clear_tengu_feathers(g);
            }
        }
        if (def_id == ENEMY_BOSS_RYU) {
            g->internal.ryu_coil_t = 0.0f;
            g->internal.ryu_coil_active = false;
            boss_break_clear_ryu_orb_attacks(g);
            for (int32_t k = 0; k < GAME_RYU_ORB_COUNT; ++k) {
                const EntityId orb = g->ryu_body.orb_ids[k];
                if (orb.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, orb)) {
                    ecs_destroy(&g->ecs, orb);
                }
                g->ryu_body.orb_ids[k] = (EntityId){ECS_INVALID_INDEX, 0};
            }
            g->ryu_body.head_id = (EntityId){ECS_INVALID_INDEX, 0};
            g->ryu_body.active_orb_slot = -1;
        }
    } else if (def_id == ENEMY_BOSS_RYU_ORB) {
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_BOSS_PART_BREAK,
                                     .x = vx,
                                     .y = vy,
                                     .value = part_id,
                                     .flags = dmg_flags,
                                 });
        if (part_id == 0) {
            fluid_add_radial_impulse(&g->fluid, vx, vy, 10.0f, 46.0f);
            stage_gimmicks_ignite_nearest_pillar(g, vx, vy, GIMMICK_ELEM_FIRE);
        } else if (part_id == 1) {
            fluid_add_radial_impulse(&g->fluid, vx, vy, 10.0f, 46.0f);
            stage_gimmicks_ignite_nearest_pillar(g, vx, vy, GIMMICK_ELEM_STORM);
        } else if (part_id == 2) {
            fluid_add_radial_impulse(&g->fluid, vx, vy, 12.0f, 54.0f);
            stage_gimmicks_ignite_nearest_pillar(g, vx, vy, GIMMICK_ELEM_FIRE);
        }
        if (part_id >= 0 && part_id < GAME_RYU_ORB_COUNT) {
            g->ryu_body.orb_broken_mask |= (uint8_t)(1u << (unsigned)part_id);
            g->ryu_body.orb_ids[part_id] = (EntityId){ECS_INVALID_INDEX, 0};
        }
        if ((g->ryu_body.orb_broken_mask & 0x7u) == 0x7u) {
            const EntityId head =
                parent_id.index != ECS_INVALID_INDEX ? parent_id : g->ryu_body.head_id;
            if (head.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, head)) {
                BossComp *pboss = game_boss_mut(g, head);
                HealthComp *php = game_health_mut(g, head);
                EnemyComp *pen = game_enemy_mut(g, head);
                const TransformComp *ptr = game_transform(g, head);
                if (pboss != NULL && pboss->phase_idx == 0) {
                    boss_break_end(g, head, true);
                    boss_break_clear_ryu_orb_attacks(g);
                    pboss->phase_idx = 1;
                    pboss->combo = 0;
                    pboss->volley_t = 0.0f;
                    if (php != NULL) {
                        php->invuln_t = 1.5f;
                    }
                    if (pen != NULL && pen->fire_cd < 0.90f) {
                        pen->fire_cd = 0.90f;
                    }
                    pboss->gale_t = 0.0f;
                    pboss->telegraph = 0.0f;
                    pboss->telegraph_pattern = 0;
                    pboss->pattern = 0;
                    pboss->cue_latch = (int32_t)BOSS_CUE_NONE;
                    g->ryu_body.active_orb_slot = -1;
                    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
                    game_drop_pending_boss_telegraph(g);
                    const float px = ptr != NULL ? ptr->x : vx;
                    const float py = ptr != NULL ? ptr->y : vy;
                    static const float k_ryu_awaken[FLUID_MAX_CHANNELS] = {0.9f, 0.0f, 0.0f, 0.0f};
                    fluid_swirl(&g->fluid, px, py, 16.0f, 50.0f, k_ryu_awaken);
                    (void)game_push_event(g, (GameEvent){
                                                 .type = EV_BOSS_PHASE,
                                                 .x = px,
                                                 .y = py,
                                                 .value = 2,
                                                 .flags = 0,
                                             });
                    if (g->run.wave_index == GAME_BOSS_WAVE_INDEX && enemy_endless_loop_n(g) >= 1) {
                        (void)waves_spawn_intruder_boss(g, true);
                    }
                }
            }
        } else {
            const EntityId head =
                parent_id.index != ECS_INVALID_INDEX ? parent_id : g->ryu_body.head_id;
            if (g->ryu_body.active_orb_slot == part_id) {
                g->ryu_body.active_orb_slot = -1;
                for (int32_t off = 1; off <= GAME_RYU_ORB_COUNT; ++off) {
                    const int32_t slot = ((part_id >= 0 ? part_id : 0) + off) % GAME_RYU_ORB_COUNT;
                    if ((g->ryu_body.orb_broken_mask & (uint8_t)(1u << (unsigned)slot)) == 0u &&
                        ecs_is_alive(&g->ecs, g->ryu_body.orb_ids[slot])) {
                        g->ryu_body.active_orb_slot = slot;
                        BossComp *next_oboss = game_boss_mut(g, g->ryu_body.orb_ids[slot]);
                        if (next_oboss != NULL) {
                            next_oboss->telegraph = 0.0f;
                        }
                        break;
                    }
                }
                /* Ensure the replacement orb always gets its full 0.65s warning (+0.10s lead-in).
                 */
                EnemyComp *head_en =
                    (head.index != ECS_INVALID_INDEX) ? game_enemy_mut(g, head) : NULL;
                if (head_en != NULL && head_en->fire_cd < 0.75f) {
                    head_en->fire_cd = 0.75f;
                }
            }
            /* Breaking a non-final orb flinches Ryu for 1.8s (pausing volleys, no guard). */
            if (head.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, head)) {
                boss_break_start(g, head, BOSS_BREAK_FLINCH, 1.8f, 0);
            }
        }
    }

    if (g->run.chain_t > 0.0f) {
        ++g->run.chain;
    } else {
        g->run.chain = 1;
    }
    g->run.chain_t = combat_chain_grace(g);
    if (g->run.chain > g->run.max_chain) {
        g->run.max_chain = g->run.chain;
    }

    if (g->run.kills < META_MAX_COUNTERS) {
        ++g->run.kills;
    }
    if (is_intruder) {
        if (g->run.wave_index < GAME_BOSS_WAVE_INDEX) {
            g->run.wave_kills += 4;
            if (g->run.bonus_crystals < META_MAX_COUNTERS - 15) {
                g->run.bonus_crystals += 15;
            }
        } else if (g->run.bonus_crystals < META_MAX_COUNTERS - 20) {
            g->run.bonus_crystals += 20;
        }
        const bool was_surging = g->player.surge_t > 0.0f;
        g->player.surge_t = fmaxf(g->player.surge_t, g->internal.mods.surge_duration);
        if (!was_surging) {
            (void)game_push_event(g, (GameEvent){
                                         .type = EV_SURGE_START,
                                         .x = g->player.cursor_x,
                                         .y = g->player.cursor_y,
                                         .value = g->run.chain,
                                         .flags = 0,
                                     });
        }
    } else if (!is_boss && !is_boss_part &&
               (elite_flags & (ENEMY_FLAG_SUMMONED | ENEMY_FLAG_NO_QUOTA)) == 0u &&
               g->run.wave_index < GAME_BOSS_WAVE_INDEX) {
        ++g->run.wave_kills;
    }

    const int64_t mult = chain_score_mul(g->run.chain);
    const int64_t base_score = is_elite ? ((int64_t)def->score * 3) : (int64_t)def->score;
    add_score(g, (int64_t)((double)(base_score * mult) * (double)g->internal.diff.score_mul));

    float ix = 0.0f;
    float iy = 0.0f;
    normalize_vec2(kx, ky, &ix, &iy);
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_KILL,
                                 .x = vx,
                                 .y = vy,
                                 .x2 = ix,
                                 .y2 = iy,
                                 .value = (int32_t)def_id,
                                 .flags = dmg_flags,
                             });

    const RunModifiers *mods = &g->internal.mods;
    if (g->run.chain >= 2) {
        const int32_t capped =
            g->run.chain > COMBAT_CHAIN_INK_CAP ? COMBAT_CHAIN_INK_CAP : g->run.chain;
        g->player.ink = ink_clampf(g->player.ink + COMBAT_CHAIN_INK_PER_STEP * (float)capped, 0.0f,
                                   g->player.ink_max);
        g->player.dry = g->player.ink < 20.0f;
    }
    /* Surge answers a milestone, not every kill, or one long chain would keep it on for good. */
    const int32_t surge_step = mods->surge_min_chain > 0 ? mods->surge_min_chain : 5;
    if (g->run.chain % surge_step == 0) {
        const bool was_surging = g->player.surge_t > 0.0f;
        g->player.surge_t = fmaxf(g->player.surge_t, mods->surge_duration);
        if (!was_surging) {
            (void)game_push_event(g, (GameEvent){
                                         .type = EV_SURGE_START,
                                         .x = g->player.cursor_x,
                                         .y = g->player.cursor_y,
                                         .value = g->run.chain,
                                         .flags = 0,
                                     });
        }
    }
    const int32_t ci = mods->chain_storm_interval > 0 ? mods->chain_storm_interval : 3;
    if (g->run.chain >= ci && (g->run.chain % ci) == 0) {
        const float chain_dye[FLUID_MAX_CHANNELS] = {
            0.55f,
            0.0f,
            1.15f * mods->chain_storm_mul,
            0.0f,
        };
        fluid_splat(&g->fluid, vx, vy, 6.2f, 0.0f, 0.0f, chain_dye);
    }

    const float splat_fx = ink_clampf(kx * 0.06f, -30.0f, 30.0f);
    const float splat_fy = ink_clampf(ky * 0.06f, -30.0f, 30.0f);
    if (def_id == ENEMY_BOSS_RYU_ORB) {
        if (part_id == 0) {
            static const float k_orb_fire[FLUID_MAX_CHANNELS] = {0.45f, 1.45f, 0.0f, 0.0f};
            fluid_splat(&g->fluid, vx, vy, 10.5f, splat_fx, splat_fy, k_orb_fire);
        } else if (part_id == 1) {
            static const float k_orb_storm[FLUID_MAX_CHANNELS] = {0.45f, 0.0f, 1.45f, 0.0f};
            fluid_splat(&g->fluid, vx, vy, 10.5f, splat_fx, splat_fy, k_orb_storm);
        } else {
            static const float k_orb_wind[FLUID_MAX_CHANNELS] = {1.25f, 0.0f, 0.0f, 0.0f};
            fluid_splat(&g->fluid, vx, vy, 10.5f, splat_fx, splat_fy, k_orb_wind);
        }
    } else if (def_id == ENEMY_LANTERN_STORM) {
        static const float k_storm_death[FLUID_MAX_CHANNELS] = {1.05f, 0.0f, 1.35f, 0.0f};
        fluid_splat(&g->fluid, vx, vy, 6.2f, splat_fx, splat_fy, k_storm_death);
    } else if (def_id == ENEMY_INK_LEECH) {
        const float leech_ink = 0.8f + fminf(1.7f, absorbed_ink * 0.6f);
        const float leech_fire = (dmg_flags & DMG_FIRE) != 0u ? 1.35f : 0.0f;
        const float leech_dye[FLUID_MAX_CHANNELS] = {leech_ink, leech_fire, 0.0f, 0.0f};
        fluid_splat(&g->fluid, vx, vy, 8.5f, splat_fx, splat_fy, leech_dye);
    } else {
        const float splash_rad = is_boss ? 11.0f : 6.2f;
        const float fire_splash =
            (def_id == ENEMY_LANTERN_FIRE || is_boss || (dmg_flags & DMG_FIRE) != 0u) ? 1.35f
                                                                                      : 0.35f;
        const float death_dye[FLUID_MAX_CHANNELS] = {1.05f, fire_splash, 0.0f, 0.0f};
        fluid_splat(&g->fluid, vx, vy, splash_rad, splat_fx, splat_fy, death_dye);
    }

    const int32_t base_orbs = is_intruder ? 6 : (is_elite ? 5 : def->orb_count);
    const int32_t orb_count = base_orbs + (is_boss_part ? 0 : mods->bonus_kill_orbs);
    for (int32_t k = 0; k < orb_count; ++k) {
        (void)combat_spawn_orb(g, vx, vy);
    }

    upgrades_fire_on_kill(g, victim, vx, vy, dmg_flags);
}

static float boss_burst_limited(const GameState *g, BossComp *boss, const HealthComp *hp,
                                bool is_part, float dmg)
{
    const float bar = (float)(hp->max_hp > 0 ? hp->max_hp : 1);
    const float open = boss->break_t > 0.0f ? BOSS_BURST_BREAK_MUL : 1.0f;
    const float full = (is_part ? ORB_BURST_FULL : BOSS_BURST_FULL) * open;
    const float drain = (is_part ? ORB_BURST_DRAIN_S : BOSS_BURST_DRAIN_S) * open;
    const float hit_max = (is_part ? ORB_BURST_HIT_MAX : BOSS_BURST_HIT_MAX) * open;
    const uint32_t now = (uint32_t)g->ticks;
    boss->burst =
        fmaxf(0.0f, boss->burst - drain * INK_FIXED_DT * (float)(uint32_t)(now - boss->burst_tick));
    boss->burst_tick = now;
    const float limited =
        fminf(dmg, hit_max * bar) * fmaxf(BOSS_BURST_MIN_MUL, 1.0f - boss->burst / full);
    boss->burst = fminf(full, boss->burst + limited / bar);
    return limited;
}

/* Lowest HP the current phase can be brought to; the phase change happens exactly there. */
static int32_t boss_phase_floor_hp(EnemyDefId def_id, const BossComp *boss, int32_t max_hp)
{
    if ((def_id == ENEMY_BOSS_TENGU || def_id == ENEMY_BOSS_NUE) && boss->phase_idx == 0) {
        return max_hp / 2;
    }
    if (def_id == ENEMY_BOSS_RYU && boss->phase_idx <= 1) {
        return max_hp * 2 / 5;
    }
    return 0;
}

static int32_t apply_damage_impl(GameState *g, EntityId target, float base_dmg, uint32_t dmg_flags,
                                 float kx, float ky, bool allow_stagger)
{
    if (!game_enemy_is_targetable(g, target)) {
        return 0;
    }
    const TransformComp *tr = game_transform(g, target);
    HealthComp *hp = game_health_mut(g, target);
    const StatusComp *st = game_status(g, target);
    const EnemyComp *en = game_enemy(g, target);
    if (tr == NULL || hp == NULL || st == NULL || en == NULL || hp->invuln_t > 0.0f) {
        return 0;
    }

    const RunModifiers *mods = &g->internal.mods;
    const bool is_boss = game_is_boss_enemy(en->def_id);
    const bool is_boss_like = is_boss || game_is_boss_part(en->def_id);
    float dmg = base_dmg;
    upgrades_fire_on_hit(g, target, &dmg, dmg_flags);
    if ((dmg_flags & DMG_FIRE) != 0u) {
        dmg *= mods->fire_dmg_mul;
        if (en->def_id == ENEMY_INK_LEECH) {
            dmg *= 1.0f + fminf(1.0f, en->absorbed_ink * 0.25f);
        }
    }
    if (g->player.dry && (dmg_flags & DMG_DEFLECTED) != 0u) {
        dmg *= mods->dry_deflect_dmg_mul;
    }
    if (g->player.surge_t > 0.0f && (dmg_flags & DMG_REACTION) != 0u) {
        dmg *= mods->surge_reaction_dmg_mul;
    }

    if (st->ink_mark_t > 0.0f) {
        dmg *= is_boss_like ? (1.5f * (mods->ink_mark_mul * 0.5f)) : mods->ink_mark_mul;
    }

    /* Elite, Boss & Barrier resistances; dual-element (FIRE | STORM) uses the lower resistance. */
    if ((en->elite_flags & ELITE_RIGID) != 0u && (dmg_flags & DMG_SLAM) != 0u) {
        dmg *= 0.5f;
    }
    const bool has_fire = (dmg_flags & DMG_FIRE) != 0u;
    const bool has_storm = (dmg_flags & DMG_STORM) != 0u;
    const float m_fire = (en->elite_flags & ELITE_FIREPROOF) != 0u ? 0.3f : 1.0f;
    const float m_storm =
        (en->elite_flags & ELITE_STORMPROOF) != 0u ? 0.3f : (is_boss_like ? 0.5f : 1.0f);
    if (has_fire && has_storm) {
        dmg *= fmaxf(m_fire, m_storm);
    } else if (has_fire) {
        dmg *= m_fire;
    } else if (has_storm) {
        dmg *= m_storm;
    }
    if (st->barrier_t > 0.0f) {
        dmg *= 0.5f;
    }

    if (en->def_id == ENEMY_BOSS_RYU && (dmg_flags & DMG_CATACLYSM) != 0u) {
        const BossComp *boss_c = game_boss(g, target);
        if (boss_c != NULL && boss_c->phase_idx >= 2) {
            dmg *= 2.0f;
        }
    }

    if (en->def_id == ENEMY_IRON_DIVER) {
        if (iron_diver_is_armor_broken(en)) {
            dmg *= 1.4f;
        } else if ((dmg_flags & (DMG_FIRE | DMG_STORM | DMG_REACTION | DMG_CATACLYSM)) == 0u) {
            dmg *= 0.55f;
        }
    }

    const EnemyDef *def = enemy_def_get(en->def_id);
    if (def != NULL && def->damage_mul_fn != NULL) {
        const float hook_mul = def->damage_mul_fn(g, target, dmg_flags, kx, ky);
        if (!(hook_mul > 0.0f)) {
            return 0;
        }
        dmg *= hook_mul;
    }

    dmg *= boss_break_damage_mul(g, target, dmg_flags);

    BossComp *limited_boss = is_boss_like ? game_boss_mut(g, target) : NULL;
    if (limited_boss != NULL) {
        dmg = boss_burst_limited(g, limited_boss, hp, !is_boss, dmg);
    }
    const float clamped = ink_clampf(dmg, 1.0f, 1000000.0f);
    int32_t final_dmg = (int32_t)floorf(clamped + 0.5f);
    if (limited_boss != NULL) {
        const int32_t left = hp->hp - boss_phase_floor_hp(en->def_id, limited_boss, hp->max_hp);
        final_dmg = left > 0 && final_dmg > left ? left : final_dmg;
    }
    hp->hp -= final_dmg;
    hp->flash_t = 1.0f;

    bool phase_changed = false;
    const bool is_intruder_boss = (en->elite_flags & ENEMY_FLAG_INTRUDER_BOSS) != 0u;
    if (hp->hp > 0 && is_boss) {
        BossComp *boss = game_boss_mut(g, target);
        if (boss != NULL) {
            if (en->def_id == ENEMY_BOSS_TENGU && boss->phase_idx == 0 &&
                hp->hp * 2 <= hp->max_hp) {
                boss_break_end(g, target, true);
                phase_changed = true;
                boss->phase_idx = 1;
                hp->invuln_t = 1.5f;
                EnemyComp *en_mut = game_enemy_mut(g, target);
                if (en_mut != NULL && en_mut->fire_cd < 0.75f) {
                    en_mut->fire_cd = 0.75f;
                }
                boss->gale_t = 0.0f;
                boss->volley_t = 0.0f;
                boss->telegraph = 0.0f;
                boss->telegraph_pattern = 0;
                boss->cue_latch = (int32_t)BOSS_CUE_NONE;
                stage_gimmicks_clear_tengu_feathers(g);
                if (!is_intruder_boss) {
                    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
                }
                game_drop_pending_boss_telegraph_ex(g, is_intruder_boss);
                static const float k_phase_dye[FLUID_MAX_CHANNELS] = {0.8f, 0.4f, 0.0f, 0.0f};
                fluid_swirl(&g->fluid, tr->x, tr->y, 14.0f, 45.0f, k_phase_dye);
                (void)game_push_event(g, (GameEvent){
                                             .type = EV_BOSS_PHASE,
                                             .x = tr->x,
                                             .y = tr->y,
                                             .value = 2,
                                             .flags = is_intruder_boss ? EVF_BOSS_INTRUDER : 0u,
                                         });
                if (!is_intruder_boss && g->run.wave_index == GAME_BOSS_WAVE_INDEX &&
                    enemy_endless_loop_n(g) >= 1) {
                    (void)waves_spawn_intruder_boss(g, true);
                }
            } else if (en->def_id == ENEMY_BOSS_NUE && boss->phase_idx == 0 &&
                       hp->hp * 2 <= hp->max_hp) {
                boss_break_end(g, target, true);
                phase_changed = true;
                boss->phase_idx = 1;
                hp->invuln_t = 1.5f;
                EnemyComp *en_mut = game_enemy_mut(g, target);
                if (en_mut != NULL && en_mut->ai_state == 1 && en_mut->windup > 0.0f) {
                    en_mut->windup = 0.65f;
                    const float win_cd = fmaxf(fmaxf(1.6f, 2.2f * enemy_endless_boss_cd_mul(g)),
                                               en_mut->windup + 0.10f);
                    if (en_mut->fire_cd < en_mut->windup + 0.10f) {
                        en_mut->fire_cd = en_mut->windup + 0.10f;
                    }
                    boss->window_total = fmaxf(win_cd, en_mut->fire_cd);
                    boss->telegraph_pattern = (boss->pattern & 1) == 1 ? 3 : 1;
                    if (boss->telegraph_pattern == 1) {
                        const float sx =
                            g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
                        const float sy =
                            g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
                        normalize_vec2(sx - tr->x, sy - tr->y, &boss->gale_dx, &boss->gale_dy);
                        if (boss->gale_dx == 0.0f && boss->gale_dy == 0.0f) {
                            boss->gale_dx = 1.0f;
                        }
                    }
                } else {
                    boss->telegraph_pattern = 0;
                }
                boss->telegraph = 0.0f;
                static const float k_nue_dye[FLUID_MAX_CHANNELS] = {0.8f, 0.0f, 0.8f, 0.0f};
                fluid_swirl(&g->fluid, tr->x, tr->y, 14.0f, 45.0f, k_nue_dye);
                (void)game_push_event(g, (GameEvent){
                                             .type = EV_BOSS_PHASE,
                                             .x = tr->x,
                                             .y = tr->y,
                                             .value = 2,
                                             .flags = is_intruder_boss ? EVF_BOSS_INTRUDER : 0u,
                                         });
                if (!is_intruder_boss && g->run.wave_index == GAME_BOSS_WAVE_INDEX &&
                    enemy_endless_loop_n(g) >= 1) {
                    (void)waves_spawn_intruder_boss(g, true);
                }
            } else if (en->def_id == ENEMY_BOSS_RYU && boss->phase_idx == 1 &&
                       hp->hp * 5 <= hp->max_hp * 2) {
                boss_break_end(g, target, true);
                boss_break_clear_ryu_orb_attacks(g);
                phase_changed = true;
                boss->phase_idx = 2;
                boss->combo = 0;
                boss->volley_t = 0.0f;
                hp->invuln_t = 1.5f;
                EnemyComp *en_mut = game_enemy_mut(g, target);
                if (en_mut != NULL && en_mut->fire_cd < 0.90f) {
                    en_mut->fire_cd = 0.90f;
                }
                boss->gale_t = 0.0f;
                boss->telegraph = 0.0f;
                boss->telegraph_pattern = 0;
                boss->cue_latch = (int32_t)BOSS_CUE_NONE;
                g->internal.ryu_coil_t = 0.0f;
                g->internal.ryu_coil_active = false;
                g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
                game_drop_pending_boss_telegraph(g);
                static const float k_ryu_dye[FLUID_MAX_CHANNELS] = {0.9f, 0.0f, 0.0f, 0.0f};
                fluid_swirl(&g->fluid, tr->x, tr->y, 16.0f, 50.0f, k_ryu_dye);
                (void)game_push_event(g, (GameEvent){
                                             .type = EV_BOSS_PHASE,
                                             .x = tr->x,
                                             .y = tr->y,
                                             .value = 3,
                                             .flags = 0,
                                         });
            }
        }
    }

    if (hp->hp > 0 && en->def_id == ENEMY_IRON_DIVER && !iron_diver_is_armor_broken(en)) {
        const bool thunderburst_hit =
            (dmg_flags & (DMG_FIRE | DMG_STORM)) == (DMG_FIRE | DMG_STORM);
        const bool cataclysm_hit = (dmg_flags & DMG_CATACLYSM) != 0u;
        const bool elem_deflect = (dmg_flags & DMG_DEFLECTED) != 0u && (has_fire || has_storm);
        const bool marked_elem =
            st->ink_mark_t > 0.0f && (has_fire || has_storm) && final_dmg >= 18;
        if (cataclysm_hit || thunderburst_hit || elem_deflect || marked_elem) {
            (void)iron_diver_shatter_armor(g, target, 0.95f);
        }
    }

    if (hp->hp > 0 && is_boss && !phase_changed) {
        if (allow_stagger && en->def_id == ENEMY_BOSS_TENGU) {
            if ((dmg_flags & DMG_DEFLECTED) != 0u) {
                const float stg =
                    (has_fire && has_storm) ? 34.0f : ((has_fire || has_storm) ? 26.0f : 20.0f);
                boss_break_add_stagger(g, target, stg);
            }
        } else if (allow_stagger && en->def_id == ENEMY_BOSS_RYU) {
            if ((dmg_flags & DMG_CATACLYSM) != 0u) {
                boss_break_add_stagger(g, target, 45.0f);
            } else if ((dmg_flags & DMG_DEFLECTED) != 0u) {
                boss_break_add_stagger(g, target, (has_fire || has_storm) ? 22.0f : 14.0f);
            } else if ((dmg_flags & DMG_REACTION) != 0u) {
                boss_break_add_stagger(g, target, 5.0f);
            }
        } else if (en->def_id == ENEMY_BOSS_NUE) {
            if (allow_stagger) {
                if ((dmg_flags & DMG_CATACLYSM) != 0u) {
                    boss_break_add_stagger(g, target, 45.0f);
                } else if ((dmg_flags & DMG_DEFLECTED) != 0u) {
                    boss_break_add_stagger(g, target, (has_fire || has_storm) ? 28.0f : 20.0f);
                }
            }
            if (en->ai_state == 1 &&
                (dmg_flags & (DMG_STORM | DMG_REACTION)) == (DMG_STORM | DMG_REACTION) &&
                st->ink_mark_t > 0.0f) {
                BossComp *boss = game_boss_mut(g, target);
                EnemyComp *en_mut = game_enemy_mut(g, target);
                if (boss != NULL && en_mut != NULL) {
                    const float add = fminf(0.4f, 0.8f - boss->window_bonus);
                    if (add > 1e-4f) {
                        en_mut->fire_cd += add;
                        boss->window_total = fmaxf(boss->window_total + add, en_mut->fire_cd);
                        boss->window_bonus += add;
                        (void)game_push_event(
                            g, (GameEvent){
                                   .type = EV_BOSS_BREAK,
                                   .x = tr->x,
                                   .y = tr->y,
                                   .value = (int32_t)BOSS_BREAK_EV_EXTEND,
                                   .flags = is_intruder_boss ? EVF_BOSS_INTRUDER : 0u,
                               });
                        if (allow_stagger) {
                            boss_break_add_stagger(g, target, 18.0f);
                        }
                    }
                }
            }
        }
    }

    if (hp->hp <= 0) {
        hp->hp = 0;
        kill_enemy(g, target, dmg_flags, kx, ky);
    } else if (def != NULL && def->on_damaged_fn != NULL) {
        def->on_damaged_fn(g, target, final_dmg, dmg_flags, kx, ky);
    }
    return final_dmg;
}

int32_t combat_apply_damage_f(GameState *g, EntityId target, float base_dmg, uint32_t dmg_flags,
                              float kx, float ky)
{
    return apply_damage_impl(g, target, base_dmg, dmg_flags, kx, ky, true);
}

int32_t combat_apply_damage(GameState *g, EntityId target, int32_t base_dmg, uint32_t dmg_flags,
                            float kx, float ky)
{
    return apply_damage_impl(g, target, (float)base_dmg, dmg_flags, kx, ky, true);
}

int32_t combat_apply_damage_no_stagger(GameState *g, EntityId target, int32_t base_dmg,
                                       uint32_t dmg_flags, float kx, float ky)
{
    return apply_damage_impl(g, target, (float)base_dmg, dmg_flags, kx, ky, false);
}

void combat_damage_shrine(GameState *g, float source_x, float source_y, int32_t dmg)
{
    if (dmg <= 0 || !game_shrine_can_be_hit(g)) {
        return;
    }
    ShrineState *sh = &g->shrines[0];
    sh->hp -= dmg;
    g->run.stats.shrine_damage_total += dmg;
    g->run.stats.shrine_damage_wave += dmg;
    if (sh->hp < 0) {
        sh->hp = 0;
    }
    sh->invuln_t = 0.95f + g->internal.mods.shrine_invuln_add;
    g->run.chain = 0;
    g->run.chain_t = 0.0f;

    static const float k_shrine_dye[FLUID_MAX_CHANNELS] = {0.2f, 0.0f, 0.0f, 0.0f};
    fluid_swirl(&g->fluid, sh->x, sh->y, 11.0f, 34.0f, k_shrine_dye);

    float dx = 0.0f;
    float dy = 0.0f;
    normalize_vec2(source_x - sh->x, source_y - sh->y, &dx, &dy);
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_SHRINE_HIT,
                                 .x = sh->x,
                                 .y = sh->y,
                                 .x2 = dx,
                                 .y2 = dy,
                                 .value = sh->hp,
                                 .flags = 0,
                             });
}

/* Oni Tile lightens Heavy foes to Medium for knockback only; the one-shot rule keys off the raw
 * tier so a Heavy foe is never promoted all the way to a guaranteed kill. */
static float slam_damage_for_enemy(const GameState *g, EnemyDefId def_id, MassTier raw_tier,
                                   int32_t max_hp)
{
    if (def_id == ENEMY_BOSS_NUE) {
        return 110.0f;
    }
    if (def_id == ENEMY_IRON_DIVER) {
        return 80.0f;
    }
    if (raw_tier == MASS_LIGHT || (g->internal.mods.oni_tile && raw_tier == MASS_MEDIUM)) {
        return (float)(max_hp > 0 ? max_hp * 4 : 1000);
    }
    switch (raw_tier) {
    case MASS_MEDIUM:
        return 60.0f;
    case MASS_HEAVY:
        return 80.0f;
    default:
        return 0.0f;
    }
}

void combat_physics_and_slams_step(GameState *g)
{
    if (g == NULL) {
        return;
    }
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float contact_r = g->shrine_count > 0 ? g->shrines[0].hit_radius_contact : 42.0f;

    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        TransformComp *tr = game_transform_mut(g, id);
        VelocityComp *vel = game_velocity_mut(g, id);
        const HealthComp *hp = game_health(g, id);
        StatusComp *st = game_status_mut(g, id);
        EnemyComp *en = game_enemy_mut(g, id);
        if (tr == NULL || vel == NULL || hp == NULL || st == NULL || en == NULL || tr->dissolving) {
            continue;
        }
        const bool is_nue = (en->def_id == ENEMY_BOSS_NUE);
        const bool nue_slam_active = (is_nue && en->ai_state == 1 && st->knockback_t > 0.0f);
        const bool nue_bouncing = (is_nue && en->ai_state == 1 && st->stun_t > 0.0f);
        const bool nue_moving = nue_slam_active || nue_bouncing;
        if (vel->mass_tier == MASS_TURRET ||
            ((vel->mass_tier == MASS_BOSS || is_nue) && !nue_moving) ||
            iron_diver_is_airborne(en)) {
            continue;
        }
        const MassTier raw_tier = vel->mass_tier;

        const float prev_x = tr->x;
        const float prev_y = tr->y;
        const float step_dx = vel->vx * INK_FIXED_DT;
        const float step_dy = vel->vy * INK_FIXED_DT;
        const float end_x = prev_x + step_dx;
        const float end_y = prev_y + step_dy;

        const FluidRayHit ray = fluid_trace_solid_segment(&g->fluid, prev_x, prev_y, end_x, end_y);
        const bool hit_solid = ray.hit;
        const float safe_x = hit_solid ? ray.hit_x : prev_x;
        const float safe_y = hit_solid ? ray.hit_y : prev_y;
        tr->x = hit_solid ? ray.hit_x : end_x;
        tr->y = hit_solid ? ray.hit_y : end_y;

        const float esp = hypotf(vel->vx, vel->vy);
        const bool hit_border = tr->x < 46.0f || tr->x > (float)INK_SCREEN_W - 46.0f ||
                                tr->y < 76.0f || tr->y > (float)INK_SCREEN_H - 52.0f;

        if (hit_border || hit_solid) {
            float nx = 0.0f;
            float ny = 0.0f;
            if (hit_border) {
                if (tr->x < 46.0f) {
                    nx += 1.0f;
                } else if (tr->x > (float)INK_SCREEN_W - 46.0f) {
                    nx -= 1.0f;
                }
                if (tr->y < 76.0f) {
                    ny += 1.0f;
                } else if (tr->y > (float)INK_SCREEN_H - 52.0f) {
                    ny -= 1.0f;
                }
                normalize_vec2(nx, ny, &nx, &ny);
                tr->x = ink_clampf(tr->x, 46.0f, (float)INK_SCREEN_W - 46.0f);
                tr->y = ink_clampf(tr->y, 76.0f, (float)INK_SCREEN_H - 52.0f);
            } else {
                nx = ray.nx;
                ny = ray.ny;
                if (nx == 0.0f && ny == 0.0f) {
                    (void)fluid_solid_normal(&g->fluid, tr->x, tr->y, &nx, &ny);
                }
                tr->x = safe_x;
                tr->y = safe_y;
            }

            if (st->knockback_t > 0.0f && esp > 215.0f) {
                const float slam_dmg = slam_damage_for_enemy(g, en->def_id, raw_tier, hp->max_hp);
                const EnemyDefId slam_def = en->def_id;
                const float slam_x = tr->x;
                const float slam_y = tr->y;
                st->knockback_t = 0.0f;
                if (hit_solid && !hit_border) {
                    (void)nurikabe_strike_cell(g, ray.cell_x, ray.cell_y, 40.0f, vel->vx, vel->vy);
                }
                const int32_t dealt = combat_apply_damage_f(
                    g, id, slam_dmg, DMG_PHYSICAL | DMG_SLAM, vel->vx, vel->vy);
                if (dealt > 0) {
                    (void)game_push_event(g, (GameEvent){
                                                 .type = EV_SLAM,
                                                 .x = slam_x,
                                                 .y = slam_y,
                                                 .x2 = nx,
                                                 .y2 = ny,
                                                 .value = (int32_t)slam_def,
                                                 .flags = EVF_SLAM_WALL,
                                             });
                    if (g->hitstop_t < 0.05f) {
                        g->hitstop_t = 0.05f;
                    }
                    if (!ecs_is_alive(&g->ecs, id)) {
                        continue;
                    }
                    if (raw_tier == MASS_HEAVY && hp->invuln_t <= 0.0f && st->stun_t < 1.0f) {
                        st->stun_t = 1.0f;
                    }
                    if (nue_slam_active && hp->hp > 0 && hp->invuln_t <= 0.0f) {
                        if (st->stun_t < 1.6f) {
                            st->stun_t = 1.6f;
                        }
                        const BossComp *nboss = game_boss(g, id);
                        if (nboss != NULL && nboss->break_t <= 0.0f &&
                            nboss->break_guard_t <= 0.0f) {
                            boss_break_start(g, id, BOSS_BREAK_SLAM, 2.5f, 2);
                        }
                    }
                }
                vel->vx *= -0.4f;
                vel->vy *= -0.4f;
            } else if (hit_solid && !hit_border) {
                /* Smooth tangent slide around solid pillars with deterministic tie-breaking. */
                const float vn = vel->vx * nx + vel->vy * ny;
                float tvx = vel->vx;
                float tvy = vel->vy;
                if (vn < 0.0f) {
                    tvx -= vn * nx;
                    tvy -= vn * ny;
                }
                if (hypotf(tvx, tvy) < 15.0f && (nx != 0.0f || ny != 0.0f)) {
                    const float sign = (id.index & 1u) != 0u ? 1.0f : -1.0f;
                    const float sp = fmaxf(esp, 40.0f);
                    tvx = -ny * sign * sp;
                    tvy = nx * sign * sp;
                }
                const float slide_x =
                    ink_clampf(safe_x + tvx * INK_FIXED_DT, 46.0f, (float)INK_SCREEN_W - 46.0f);
                const float slide_y =
                    ink_clampf(safe_y + tvy * INK_FIXED_DT, 76.0f, (float)INK_SCREEN_H - 52.0f);
                if (!fluid_is_solid(&g->fluid, slide_x, slide_y)) {
                    tr->x = slide_x;
                    tr->y = slide_y;
                }
                vel->vx = tvx;
                vel->vy = tvy;
            } else {
                vel->vx *= -0.4f;
                vel->vy *= -0.4f;
            }
            if (!tr->dissolving) {
                enemy_on_solid_collision(g, id);
            }
        }

        if (nue_moving) {
            continue;
        }

        if (st->knockback_t > 0.0f && esp > 205.0f) {
            for (uint32_t j = 0; j < hw; ++j) {
                if (j == i) {
                    continue;
                }
                const EntityId other = ecs_entity_at(&g->ecs, j);
                if (other.index == ECS_INVALID_INDEX || !game_enemy_is_targetable(g, other)) {
                    continue;
                }
                const TransformComp *otr = game_transform(g, other);
                const EnemyComp *oen = game_enemy(g, other);
                if (otr == NULL || oen == NULL) {
                    continue;
                }
                const float hit_rad = game_is_boss_enemy(oen->def_id) ? 54.0f : 34.0f;
                const float dx = otr->x - tr->x;
                const float dy = otr->y - tr->y;
                /* Walkers held up by a raised wall already stand inside its radius, so blowing them
                 * away from it must not count as a slam into it. */
                if (oen->def_id == ENEMY_NURIKABE && dx * vel->vx + dy * vel->vy <= 0.0f) {
                    continue;
                }
                if (dx * dx + dy * dy < hit_rad * hit_rad) {
                    float dir_x = 0.0f;
                    float dir_y = 0.0f;
                    normalize_vec2(dx, dy, &dir_x, &dir_y);
                    const float slam_dmg =
                        slam_damage_for_enemy(g, en->def_id, raw_tier, hp->max_hp);
                    const float svx = vel->vx;
                    const float svy = vel->vy;
                    if (raw_tier == MASS_HEAVY && st->stun_t < 1.0f) {
                        st->stun_t = 1.0f;
                    }
                    st->knockback_t = 0.0f;
                    (void)game_push_event(g, (GameEvent){
                                                 .type = EV_SLAM,
                                                 .x = 0.5f * (tr->x + otr->x),
                                                 .y = 0.5f * (tr->y + otr->y),
                                                 .x2 = dir_x,
                                                 .y2 = dir_y,
                                                 .value = (int32_t)en->def_id,
                                                 .flags = EVF_SLAM_ENEMY,
                                             });
                    if (g->hitstop_t < 0.05f) {
                        g->hitstop_t = 0.05f;
                    }
                    (void)combat_apply_damage(g, other, 40, DMG_PHYSICAL, svx, svy);
                    (void)combat_apply_damage_f(g, id, slam_dmg, DMG_PHYSICAL | DMG_SLAM, svx, svy);
                    break;
                }
            }
            if (!ecs_is_alive(&g->ecs, id)) {
                continue;
            }
        }

        const float dx = sx - tr->x;
        const float dy = sy - tr->y;
        const float dist = hypotf(dx, dy);
        if (dist < contact_r) {
            const EnemyDef *cdef = enemy_def_get(en->def_id);
            if (cdef != NULL && cdef->on_shrine_contact_fn != NULL &&
                cdef->on_shrine_contact_fn(g, id)) {
                continue;
            }
            if (en->def_id == ENEMY_STONE_ONI) {
                combat_damage_shrine(g, tr->x, tr->y, 2);
                const float out_x = dist > 1e-6f ? (-dx / dist) : 1.0f;
                const float out_y = dist > 1e-6f ? (-dy / dist) : 0.0f;
                tr->x = sx + out_x * (contact_r + 4.0f);
                tr->y = sy + out_y * (contact_r + 4.0f);
                en->ai_state = 1;
                en->fire_cd = 1.2f;
                vel->vx = out_x * 55.0f;
                vel->vy = out_y * 55.0f;
            } else if (en->def_id == ENEMY_IRON_DIVER) {
                combat_damage_shrine(g, tr->x, tr->y, 2);
                const float out_x = dist > 1e-6f ? (-dx / dist) : 1.0f;
                const float out_y = dist > 1e-6f ? (-dy / dist) : 0.0f;
                tr->x = sx + out_x * (contact_r + 8.0f);
                tr->y = sy + out_y * (contact_r + 8.0f);
                iron_diver_on_shrine_hit(en);
                vel->vx = out_x * 70.0f;
                vel->vy = out_y * 70.0f;
            } else {
                combat_damage_shrine(g, tr->x, tr->y, 1);
                if (dist > 1e-6f) {
                    vel->vx = -(dx / dist) * 260.0f;
                    vel->vy = -(dy / dist) * 260.0f;
                } else {
                    vel->vx = 260.0f;
                    vel->vy = 0.0f;
                }
            }
        }
    }
}

void combat_orbs_step(GameState *g)
{
    if (g == NULL) {
        return;
    }
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const uint32_t hw = g->ecs.high_water;

    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        TransformComp *tr = game_transform_mut(g, id);
        VelocityComp *vel = game_velocity_mut(g, id);
        InkOrbComp *orb = game_orb_mut(g, id);
        if (tr == NULL || vel == NULL || orb == NULL) {
            continue;
        }
        orb->age += INK_FIXED_DT;

        float fu = 0.0f;
        float fv = 0.0f;
        fluid_sample(&g->fluid, tr->x, tr->y, &fu, &fv, NULL);
        vel->vx = vel->vx * 0.94f + fu * FLUID_CELL_PX * 2.5f * INK_FIXED_DT;
        vel->vy = vel->vy * 0.94f + fv * FLUID_CELL_PX * 2.5f * INK_FIXED_DT;

        const double bdx = (double)g->player.cursor_x - (double)tr->x;
        const double bdy = (double)g->player.cursor_y - (double)tr->y;
        const double bd = hypot(bdx, bdy);
        const double pull_r = (double)g->internal.mods.orb_pull_radius;
        if (bd < pull_r && bd > 1e-6) {
            const float pull = (float)((pull_r - bd) * 5.2);
            vel->vx += (float)(bdx / bd) * pull * INK_FIXED_DT;
            vel->vy += (float)(bdy / bd) * pull * INK_FIXED_DT;
        }

        const float nx =
            ink_clampf(tr->x + vel->vx * INK_FIXED_DT, 40.0f, (float)INK_SCREEN_W - 40.0f);
        const float ny =
            ink_clampf(tr->y + vel->vy * INK_FIXED_DT, 78.0f, (float)INK_SCREEN_H - 52.0f);
        if (!fluid_is_solid(&g->fluid, nx, ny)) {
            tr->x = nx;
            tr->y = ny;
        } else {
            float snx = 0.0f;
            float sny = 0.0f;
            if (fluid_solid_normal(&g->fluid, nx, ny, &snx, &sny)) {
                const float vn = vel->vx * snx + vel->vy * sny;
                if (vn < 0.0f) {
                    vel->vx -= vn * snx;
                    vel->vy -= vn * sny;
                }
            }
        }

        const float sd = hypotf(sx - tr->x, sy - tr->y);
        if (bd < 46.0 || sd < 44.0f) {
            g->player.ink = ink_clampf(g->player.ink + (float)orb->value, 0.0f, g->player.ink_max);
            g->player.dry = g->player.ink < 20.0f;
            add_score(g, 25);
            if (g->internal.mods.rosary_swirl) {
                static const float k_rosary_dye[FLUID_MAX_CHANNELS] = {0.25f, 0.0f, 0.0f, 0.0f};
                fluid_swirl(&g->fluid, tr->x, tr->y, 6.0f, 36.0f, k_rosary_dye);
            }
            (void)game_push_event(g, (GameEvent){
                                         .type = EV_ORB_PICKUP,
                                         .x = tr->x,
                                         .y = tr->y,
                                         .value = orb->value,
                                         .flags = 0,
                                     });
            ecs_destroy(&g->ecs, id);
        } else if (orb->age > 11.5f) {
            ecs_destroy(&g->ecs, id);
        }
    }
}

void combat_begin_wave_aftermath(GameState *g)
{
    if (g == NULL) {
        return;
    }
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const bool boss_clear = g->internal.wave_clear_is_boss;
    const float ox = boss_clear ? g->internal.last_boss_x : sx;
    const float oy = boss_clear ? g->internal.last_boss_y : sy;
    nurikabe_lower_all_walls(g);
    fluid_add_radial_impulse(&g->fluid, ox, oy, 30.0f, 42.0f);

    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        TransformComp *tr = game_transform_mut(g, id);
        if (tr == NULL) {
            continue;
        }
        if (ecs_has_mask(&g->ecs, id, COMP_ENEMY) || ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
            const EnemyComp *en = game_enemy(g, id);
            if (en != NULL && !tr->dissolving) {
                (void)game_push_event(g, (GameEvent){
                                             .type = EV_PURIFY,
                                             .x = tr->x,
                                             .y = tr->y,
                                             .x2 = ox,
                                             .y2 = oy,
                                             .value = (int32_t)en->def_id,
                                             .flags = 0,
                                         });
                const EnemyDef *def = enemy_def_get(en->def_id);
                if (def != NULL && def->on_purify_fn != NULL) {
                    def->on_purify_fn(g, id);
                }
            }
            tr->dissolving = true;
            tr->dissolve_t = 0.0f;
        } else if (ecs_has_mask(&g->ecs, id, COMP_INK_ORB)) {
            const InkOrbComp *orb = game_orb(g, id);
            if (orb != NULL) {
                g->player.ink =
                    ink_clampf(g->player.ink + (float)orb->value, 0.0f, g->player.ink_max);
                g->player.dry = g->player.ink < 20.0f;
                add_score(g, 25);
                (void)game_push_event(g, (GameEvent){
                                             .type = EV_ORB_PICKUP,
                                             .x = tr->x,
                                             .y = tr->y,
                                             .value = orb->value,
                                             .flags = EVF_ORB_AUTO,
                                         });
            }
            ecs_destroy(&g->ecs, id);
        } else if (ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            const GimmickComp *gim = game_gimmick(g, id);
            if (gim != NULL && !gimmick_persists_across_waves(gim)) {
                ecs_destroy(&g->ecs, id);
            }
        }
    }
    ecs_flush_destroy(&g->ecs);
    g->phase = RUN_PHASE_WAVE_AFTERMATH;
    g->phase_t = 0.0f;
}
