#include "core.h"
#include "enemies/boss_break.h"
#include "enemies/enemy_defs.h"
#include "enemies/projectiles.h"
#include "roguelike/waves.h"

#include <float.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

static void emit_ryu_telegraph_cue(GameState *g, const EnemyComp *en, BossComp *boss,
                                   BossTelegraphCue cue, float x, float y)
{
    if (boss->cue_latch == (int32_t)cue) {
        return;
    }
    boss->cue_latch = (int32_t)cue;
    const bool is_intruder = (en != NULL && (en->elite_flags & ENEMY_FLAG_INTRUDER_BOSS) != 0u);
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

/* boss->combo counts volleys since the phase began; boss->volley_t / volley_pattern hold the second
 * half of an attack that comes in two beats. */
#define RYU_BREATH_REST_S 1.3f
#define RYU_ECHO_S 0.60f
#define RYU_SPLIT_BREATH_S 0.55f
#define RYU_VOLLEY_SPLIT_BREATH 8
#define RYU_VEIN_STEP_S 0.22f

static const float k_orb_arc_dist[GAME_RYU_ORB_COUNT] = {0.0f, 450.0f, 900.0f};

static int32_t ryu_popcount3(uint8_t mask)
{
    return (int32_t)((mask & 1u) + ((mask >> 1) & 1u) + ((mask >> 2) & 1u));
}

static bool ryu_orb_on_screen(const GameState *g, EntityId oid)
{
    const TransformComp *tr = game_transform(g, oid);
    return tr != NULL && tr->x >= 0.0f && tr->x <= (float)INK_SCREEN_W && tr->y >= 0.0f &&
           tr->y <= (float)INK_SCREEN_H;
}

static int32_t ryu_next_alive_orb(const GameState *g, int32_t start_slot)
{
    const int32_t base = (start_slot >= 0 && start_slot < GAME_RYU_ORB_COUNT) ? start_slot : 0;
    for (int32_t off = 0; off < GAME_RYU_ORB_COUNT; ++off) {
        const int32_t slot = (base + off) % GAME_RYU_ORB_COUNT;
        if ((g->ryu_body.orb_broken_mask & (uint8_t)(1u << (unsigned)slot)) != 0u) {
            continue;
        }
        const EntityId oid = g->ryu_body.orb_ids[slot];
        if (oid.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, oid)) {
            return slot;
        }
    }
    return -1;
}

static void ryu_sample_arc_pos(const RyuBodyState *body, float head_x, float head_y,
                               float head_facing, float target_dist_px, float *ox, float *oy,
                               float *ofacing)
{
    if (target_dist_px <= 0.0f || body->trail_count <= 0) {
        *ox = head_x;
        *oy = head_y;
        *ofacing = head_facing;
        return;
    }

    float acc = 0.0f;
    GameVec2 prev = {head_x, head_y};
    float dir_x = cosf(head_facing);
    float dir_y = sinf(head_facing);

    const int32_t count =
        body->trail_count > GAME_RYU_TRAIL_CAP ? GAME_RYU_TRAIL_CAP : body->trail_count;
    for (int32_t k = 0; k < count; ++k) {
        const int32_t idx = (body->trail_head - k + GAME_RYU_TRAIL_CAP) % GAME_RYU_TRAIL_CAP;
        const GameVec2 cur = body->trail[idx];
        const float dx = cur.x - prev.x;
        const float dy = cur.y - prev.y;
        const float seg = hypotf(dx, dy);
        if (seg > 1e-6f) {
            dir_x = -dx / seg;
            dir_y = -dy / seg;
            if (acc + seg >= target_dist_px) {
                const float t = (target_dist_px - acc) / seg;
                *ox = prev.x + dx * t;
                *oy = prev.y + dy * t;
                *ofacing = atan2f(dir_y, dir_x);
                return;
            }
            acc += seg;
        }
        prev = cur;
    }

    *ox = prev.x;
    *oy = prev.y;
    *ofacing = atan2f(dir_y, dir_x);
}

static void enter_awakening_phase(GameState *g, const TransformComp *tr, HealthComp *hp,
                                  EnemyComp *en, BossComp *boss)
{
    boss_break_clear_ryu_orb_attacks(g);
    boss->phase_idx = 1;
    boss->combo = 0;
    boss->volley_t = 0.0f;
    hp->invuln_t = 1.5f;
    if (en->fire_cd < 0.90f) {
        en->fire_cd = 0.90f;
    }
    boss->gale_t = 0.0f;
    boss->telegraph = 0.0f;
    boss->telegraph_pattern = 0;
    boss->pattern = 0;
    boss->cue_latch = (int32_t)BOSS_CUE_NONE;
    g->ryu_body.active_orb_slot = -1;
    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
    game_drop_pending_boss_telegraph(g);
    static const float k_phase_dye[FLUID_MAX_CHANNELS] = {0.9f, 0.0f, 0.0f, 0.0f};
    fluid_swirl(&g->fluid, tr->x, tr->y, 16.0f, 50.0f, k_phase_dye);
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_PHASE,
                                 .x = tr->x,
                                 .y = tr->y,
                                 .value = 2,
                                 .flags = 0,
                             });
    if (g->run.wave_index == GAME_BOSS_WAVE_INDEX && enemy_endless_loop_n(g) >= 1) {
        (void)waves_spawn_intruder_boss(g, true);
    }
}

static void enter_ascension_phase(GameState *g, const TransformComp *tr, HealthComp *hp,
                                  EnemyComp *en, BossComp *boss)
{
    boss_break_clear_ryu_orb_attacks(g);
    boss->phase_idx = 2;
    boss->combo = 0;
    boss->volley_t = 0.0f;
    hp->invuln_t = 1.5f;
    if (en->fire_cd < 0.90f) {
        en->fire_cd = 0.90f;
    }
    boss->gale_t = 0.0f;
    boss->telegraph = 0.0f;
    boss->telegraph_pattern = 0;
    boss->cue_latch = (int32_t)BOSS_CUE_NONE;
    g->internal.ryu_coil_t = 0.0f;
    g->internal.ryu_coil_active = false;
    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
    game_drop_pending_boss_telegraph(g);
    static const float k_phase_dye[FLUID_MAX_CHANNELS] = {0.9f, 0.0f, 0.0f, 0.0f};
    fluid_swirl(&g->fluid, tr->x, tr->y, 16.0f, 50.0f, k_phase_dye);
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_PHASE,
                                 .x = tr->x,
                                 .y = tr->y,
                                 .value = 3,
                                 .flags = 0,
                             });
}

static void step_orb_breaths(GameState *g)
{
    for (int32_t s = 0; s < GAME_RYU_ORB_COUNT; ++s) {
        const EntityId oid = g->ryu_body.orb_ids[s];
        if (oid.index == ECS_INVALID_INDEX || !ecs_is_alive(&g->ecs, oid)) {
            continue;
        }
        const TransformComp *otr = game_transform(g, oid);
        BossComp *oboss = game_boss_mut(g, oid);
        if (otr == NULL || oboss == NULL || oboss->gale_t <= 0.0f) {
            continue;
        }
        oboss->gale_t -= INK_FIXED_DT;
        if (oboss->gale_t <= 1e-4f) {
            oboss->gale_t = 0.0f;
        }
        if (oboss->part_id == 0) {
            static const float k_fire_breath[FLUID_MAX_CHANNELS] = {0.0f, 0.45f, 0.0f, 0.0f};
            for (int k = 1; k <= 8; ++k) {
                const float dist = (float)k * 36.0f;
                fluid_splat(&g->fluid, otr->x + oboss->gale_dx * dist,
                            otr->y + oboss->gale_dy * dist, 4.5f, oboss->gale_dx * 38.0f,
                            oboss->gale_dy * 38.0f, k_fire_breath);
            }
        } else if (oboss->part_id == 2) {
            static const float k_wind_gust[FLUID_MAX_CHANNELS] = {0.08f, 0.0f, 0.0f, 0.0f};
            for (int k = 1; k <= 9; ++k) {
                const float dist = (float)k * 38.0f;
                fluid_splat(&g->fluid, otr->x + oboss->gale_dx * dist,
                            otr->y + oboss->gale_dy * dist, 5.2f, oboss->gale_dx * 46.0f,
                            oboss->gale_dy * 46.0f, k_wind_gust);
            }
        }
    }
}

void boss_ryu_spawn(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    BossComp *boss = game_boss_mut(g, id);
    if (tr == NULL || en == NULL || boss == NULL) {
        return;
    }

    en->phase = 0;
    en->fire_cd = 1.4f;
    en->absorbed_ink = 6.0f; /* Summon cooldown (10s after awakening) */
    en->windup = 0.0f;

    boss->pattern = 0;
    boss->pattern_timer = 0.0f; /* Dragon Coil 15s cooldown */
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
    boss->combo = 0;
    boss->combo_t = 0.0f;
    g->internal.ryu_ward_ping_cd = 0.0f;

    /* The spawn body used to trail off-screen to the left; it now runs rightward along the upper
     * arena so all three Dragon Orbs (up to 900px of arc behind the head) start on screen. */
    memset(&g->ryu_body, 0, sizeof g->ryu_body);
    g->ryu_body.head_id = id;
    g->ryu_body.orb_broken_mask = 0u;
    g->ryu_body.active_orb_slot = 0;
    const int32_t init_pts = 80;
    const float span_x = ink_clampf(1170.0f - tr->x, 0.0f, 1060.0f);
    const float step_x = fminf(12.0f, span_x / (float)(init_pts - 1));
    const float body_y = ink_clampf(tr->y, 96.0f, 220.0f);
    for (int32_t i = 0; i < init_pts; ++i) {
        const float back = (float)(init_pts - 1 - i);
        g->ryu_body.trail[i] = (GameVec2){tr->x + back * step_x, body_y};
    }
    g->ryu_body.trail[init_pts - 1] = (GameVec2){tr->x, tr->y};
    g->ryu_body.trail_head = init_pts - 1;
    g->ryu_body.trail_count = init_pts;

    /* Spawn 3 Dragon Orb child entities (0=Fire 0px, 1=Storm 450px, 2=Wind 900px). */
    for (int32_t s = 0; s < GAME_RYU_ORB_COUNT; ++s) {
        float ox = tr->x;
        float oy = tr->y;
        float ofacing = 0.0f;
        ryu_sample_arc_pos(&g->ryu_body, tr->x, tr->y, 0.0f, k_orb_arc_dist[s], &ox, &oy, &ofacing);
        const EntityId orb_id = enemy_spawn(g, ENEMY_BOSS_RYU_ORB, ox, oy);
        g->ryu_body.orb_ids[s] = orb_id;
        if (orb_id.index == ECS_INVALID_INDEX) {
            g->ryu_body.orb_broken_mask |= (uint8_t)(1u << (unsigned)s);
            continue;
        }
        TransformComp *otr = game_transform_mut(g, orb_id);
        if (otr != NULL) {
            otr->facing = ofacing;
        }
        BossComp *oboss = game_boss_mut(g, orb_id);
        if (oboss != NULL) {
            oboss->parent_id = id;
            oboss->part_id = s;
            oboss->phase_idx = 0;
            oboss->telegraph = 0.0f;
            oboss->telegraph_pattern = s;
        }
    }

    g->run.boss_id = id;
    g->internal.last_boss_x = tr->x;
    g->internal.last_boss_y = tr->y;
    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;

    static const float k_swirl_dye[FLUID_MAX_CHANNELS] = {0.9f, 0.35f, 0.0f, 0.0f};
    fluid_swirl(&g->fluid, tr->x, tr->y, 16.0f, 52.0f, k_swirl_dye);
}

static void resolve_breath_muzzle(const GameState *g, float ox, float oy, float dx, float dy,
                                  float *out_x, float *out_y)
{
    *out_x = ox;
    *out_y = oy;
    if (!isfinite(ox) || !isfinite(oy) || !isfinite(dx) || !isfinite(dy) ||
        !fluid_is_solid(&g->fluid, ox, oy)) {
        return;
    }

    const double len = hypot((double)dx, (double)dy);
    if (len <= 1e-6) {
        return;
    }
    const double ux = (double)dx / len;
    const double uy = (double)dy / len;
    const double cell_px = (double)FLUID_CELL_PX;
    const double max_dist = 64.0;
    if ((double)ox < -max_dist || (double)ox >= (double)FLUID_W * cell_px + max_dist ||
        (double)oy < -max_dist || (double)oy >= (double)FLUID_H * cell_px + max_dist) {
        return;
    }

    const uint8_t *solid = fluid_solid_const(&g->fluid);
    if (solid == NULL) {
        return;
    }

    const double sx = (double)ox / cell_px;
    const double sy = (double)oy / cell_px;
    int cx = (int)floor(sx);
    int cy = (int)floor(sy);

    const int step_x = ux > 1e-9 ? 1 : (ux < -1e-9 ? -1 : 0);
    const int step_y = uy > 1e-9 ? 1 : (uy < -1e-9 ? -1 : 0);

    double t_delta_x = DBL_MAX;
    double t_max_x = DBL_MAX;
    if (step_x > 0) {
        t_delta_x = cell_px / ux;
        t_max_x = ((double)(cx + 1) - sx) * t_delta_x;
    } else if (step_x < 0) {
        t_delta_x = -cell_px / ux;
        t_max_x = (sx - (double)cx) * t_delta_x;
    }

    double t_delta_y = DBL_MAX;
    double t_max_y = DBL_MAX;
    if (step_y > 0) {
        t_delta_y = cell_px / uy;
        t_max_y = ((double)(cy + 1) - sy) * t_delta_y;
    } else if (step_y < 0) {
        t_delta_y = -cell_px / uy;
        t_max_y = (sy - (double)cy) * t_delta_y;
    }

    const int max_steps = (int)ceil(max_dist / cell_px) * 2 + 4;
    for (int iter = 0; iter < max_steps; ++iter) {
        const double t_enter = t_max_x < t_max_y ? t_max_x : t_max_y;
        if (t_enter >= max_dist) {
            return;
        }

        if (fabs(t_max_x - t_max_y) <= 1e-9) {
            cx += step_x;
            cy += step_y;
            t_max_x += t_delta_x;
            t_max_y += t_delta_y;
        } else if (t_max_x < t_max_y) {
            cx += step_x;
            t_max_x += t_delta_x;
        } else {
            cy += step_y;
            t_max_y += t_delta_y;
        }

        if (cx < 0 || cx >= FLUID_W || cy < 0 || cy >= FLUID_H || solid[cy * FLUID_W + cx] != 0u) {
            continue;
        }

        const double next_t = t_max_x < t_max_y ? t_max_x : t_max_y;
        const double t_exit = next_t < max_dist ? next_t : max_dist;
        const double span = t_exit - t_enter;
        if (span <= 0.0) {
            continue;
        }

        const double t_near = t_enter + (0.05 < span * 0.5 ? 0.05 : span * 0.5);
        float cand_x = (float)((double)ox + ux * t_near);
        float cand_y = (float)((double)oy + uy * t_near);
        if (!fluid_is_solid(&g->fluid, cand_x, cand_y)) {
            *out_x = cand_x;
            *out_y = cand_y;
            return;
        }

        const double t_mid = t_enter + span * 0.5;
        cand_x = (float)((double)ox + ux * t_mid);
        cand_y = (float)((double)oy + uy * t_mid);
        if (!fluid_is_solid(&g->fluid, cand_x, cand_y)) {
            *out_x = cand_x;
            *out_y = cand_y;
            return;
        }

        const float min_x = (float)cx * FLUID_CELL_PX + 1e-3f;
        const float max_x = (float)(cx + 1) * FLUID_CELL_PX - 1e-3f;
        const float min_y = (float)cy * FLUID_CELL_PX + 1e-3f;
        const float max_y = (float)(cy + 1) * FLUID_CELL_PX - 1e-3f;
        *out_x = ink_clampf(cand_x, min_x, max_x);
        *out_y = ink_clampf(cand_y, min_y, max_y);
        return;
    }
}

/* Six shots in one fan; `beat` picks both kinds at once (-1), the fire half (0) or the storm half
 * (1). */
static void breathe_thunder_fire(GameState *g, float x, float y, float base_ang, int32_t beat)
{
    for (int k = 0; k < 6; ++k) {
        if (beat >= 0 && k % 2 != beat) {
            continue;
        }
        const float ang = base_ang + ((float)k - 2.5f) * 0.17f;
        const ProjKind pk = (k % 2 == 0) ? PROJ_FIREBALL : PROJ_STORM_ORB;
        const float sp = (pk == PROJ_FIREBALL) ? 205.0f : 215.0f;
        const float vx_dir = cosf(ang);
        const float vy_dir = sinf(ang);
        float muzzle_x = x;
        float muzzle_y = y;
        resolve_breath_muzzle(g, x, y, vx_dir, vy_dir, &muzzle_x, &muzzle_y);
        (void)projectiles_spawn_dir(g, pk, muzzle_x, muzzle_y, vx_dir, vy_dir, sp);
    }
}

static void fire_second_beat(GameState *g, const TransformComp *tr, BossComp *boss, float sx,
                             float sy)
{
    if (boss->volley_t <= 0.0f) {
        return;
    }
    boss->volley_t -= INK_FIXED_DT;
    if (boss->volley_t > 1e-4f) {
        return;
    }
    boss->volley_t = 0.0f;
    if (boss->volley_pattern == RYU_VOLLEY_SPLIT_BREATH) {
        breathe_thunder_fire(g, tr->x, tr->y, atan2f(sy - tr->y, sx - tr->x), 1);
        return;
    }
    if (boss->volley_pattern < 0 || boss->volley_pattern >= GAME_RYU_ORB_COUNT) {
        return;
    }
    static const ProjKind k_echo_kind[GAME_RYU_ORB_COUNT] = {PROJ_FIREBALL, PROJ_STORM_ORB,
                                                             PROJ_WIND_SICKLE};
    static const float k_echo_speed[GAME_RYU_ORB_COUNT] = {205.0f, 215.0f, 300.0f};
    const int32_t slot = boss->volley_pattern;
    const TransformComp *otr = game_transform(g, g->ryu_body.orb_ids[slot]);
    if (otr != NULL && ryu_orb_on_screen(g, g->ryu_body.orb_ids[slot])) {
        (void)projectiles_spawn_dir(g, k_echo_kind[slot], otr->x, otr->y, sx - otr->x, sy - otr->y,
                                    k_echo_speed[slot]);
    }
}

void boss_ryu_step(GameState *g, EntityId id)
{
    boss_break_step(g, id);

    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    HealthComp *hp = game_health_mut(g, id);
    const StatusComp *st = game_status(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    BossComp *boss = game_boss_mut(g, id);
    if (tr == NULL || vel == NULL || hp == NULL || st == NULL || en == NULL || boss == NULL) {
        return;
    }

    if (g->internal.ryu_ward_ping_cd > 0.0f) {
        g->internal.ryu_ward_ping_cd -= INK_FIXED_DT;
        if (g->internal.ryu_ward_ping_cd <= 1e-4f) {
            g->internal.ryu_ward_ping_cd = 0.0f;
        }
    }

    /* Safety phase sync in case orbs were cleared or HP was adjusted externally. */
    if (boss->phase_idx == 0 && (g->ryu_body.orb_broken_mask & 0x7u) == 0x7u) {
        boss_break_end(g, id, true);
        enter_awakening_phase(g, tr, hp, en, boss);
    } else if (boss->phase_idx == 1 && hp->hp > 0 && hp->hp * 5 <= hp->max_hp * 2) {
        boss_break_end(g, id, true);
        enter_ascension_phase(g, tr, hp, en, boss);
    }

    if (boss->pattern_timer > 0.0f) {
        boss->pattern_timer -= INK_FIXED_DT;
        if (boss->pattern_timer <= 1e-4f) {
            boss->pattern_timer = 0.0f;
        }
    }
    if (boss->break_t <= 0.0f && en->absorbed_ink > 0.0f) {
        en->absorbed_ink -= INK_FIXED_DT;
        if (en->absorbed_ink <= 1e-4f) {
            en->absorbed_ink = 0.0f;
        }
    }

    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float slow = st->ink_mark_t > 0.0f ? 0.66f : 1.0f;
    float speed_mul = boss->phase_idx >= 2 ? 1.45f : (boss->phase_idx >= 1 ? 1.3f : 1.0f);
    if (boss->break_t > 0.0f) {
        if (boss->phase_idx == 0 && boss->break_kind == (int32_t)BOSS_BREAK_FLINCH) {
            speed_mul *= 0.5f;
        } else if (boss->phase_idx >= 1) {
            speed_mul = 0.3f;
        }
    }

    const float ph = (float)en->phase * 0.001f;
    const int32_t ph_step = (int32_t)floorf(22.0f * speed_mul * slow + 0.5f);
    en->phase = (en->phase + (ph_step > 0 ? ph_step : 1)) % 6283;

    const float prev_x = tr->x;
    const float prev_y = tr->y;
    if (g->internal.ryu_coil_t > 0.0f) {
        static const float k_pi = 3.14159265f;
        static const float k_two_pi = 6.2831853f;
        const float cur_dx = tr->x - sx;
        const float cur_dy = tr->y - sy;
        const float cur_r = hypotf(cur_dx, cur_dy);
        if (!g->internal.ryu_coil_active) {
            g->internal.ryu_coil_angle = cur_r > 1e-4f ? atan2f(cur_dy, cur_dx) : -1.5707963f;
            g->internal.ryu_coil_active = true;
        }
        g->internal.ryu_coil_angle -= 3.6f * slow * INK_FIXED_DT;
        if (g->internal.ryu_coil_angle < -k_pi) {
            g->internal.ryu_coil_angle += k_two_pi;
        } else if (g->internal.ryu_coil_angle > k_pi) {
            g->internal.ryu_coil_angle -= k_two_pi;
        }
        const float next_r = cur_r + (240.0f - cur_r) * 0.22f;
        const float next_x = ink_clampf(sx + cosf(g->internal.ryu_coil_angle) * next_r, 110.0f,
                                        (float)INK_SCREEN_W - 110.0f);
        const float next_y = ink_clampf(sy + sinf(g->internal.ryu_coil_angle) * next_r, 96.0f,
                                        (float)INK_SCREEN_H - 96.0f);
        vel->vx = (next_x - tr->x) / INK_FIXED_DT;
        vel->vy = (next_y - tr->y) / INK_FIXED_DT;
        tr->x = next_x;
        tr->y = next_y;
    } else {
        g->internal.ryu_coil_active = false;
        float tx = sx + sinf(ph * 0.70f) * 430.0f;
        float ty = 210.0f + sinf(ph * 1.40f) * 110.0f;
        const float rdx = tx - sx;
        const float rdy = ty - sy;
        const float rd = hypotf(rdx, rdy);
        if (rd < 215.0f) {
            if (rd > 1e-6f) {
                tx = sx + (rdx / rd) * 215.0f;
                ty = sy + (rdy / rd) * 215.0f;
            } else {
                ty = sy - 215.0f;
            }
        }
        tx = ink_clampf(tx, 110.0f, (float)INK_SCREEN_W - 110.0f);
        ty = ink_clampf(ty, 96.0f, 510.0f);

        vel->vx = (vel->vx + (tx - tr->x) * 2.8f * speed_mul * INK_FIXED_DT * slow) * 0.90f;
        vel->vy = (vel->vy + (ty - tr->y) * 2.8f * speed_mul * INK_FIXED_DT * slow) * 0.90f;
        tr->x = ink_clampf(tr->x + vel->vx * INK_FIXED_DT, 110.0f, (float)INK_SCREEN_W - 110.0f);
        tr->y = ink_clampf(tr->y + vel->vy * INK_FIXED_DT, 96.0f, (float)INK_SCREEN_H - 96.0f);
        const float sdx = tr->x - sx;
        const float sdy = tr->y - sy;
        const float sd = hypotf(sdx, sdy);
        if (sd < 200.0f && sd > 1e-6f) {
            tr->x = sx + (sdx / sd) * 200.0f;
            tr->y = sy + (sdy / sd) * 200.0f;
        }
    }

    const float mvx = tr->x - prev_x;
    const float mvy = tr->y - prev_y;
    const float mlen = hypotf(mvx, mvy);
    const float mdir_x = mlen > 1e-6f ? mvx / mlen : 1.0f;
    const float mdir_y = mlen > 1e-6f ? mvy / mlen : 0.0f;
    tr->facing = atan2f(mdir_y, mdir_x);

    /* Push head position into the 128-point trail ring buffer whenever it moves >= 8px. */
    if (g->ryu_body.trail_count <= 0) {
        g->ryu_body.trail_head = 0;
        g->ryu_body.trail[0] = (GameVec2){tr->x, tr->y};
        g->ryu_body.trail_count = 1;
    } else {
        const GameVec2 last = g->ryu_body.trail[g->ryu_body.trail_head];
        if (hypotf(tr->x - last.x, tr->y - last.y) >= 8.0f) {
            g->ryu_body.trail_head = (g->ryu_body.trail_head + 1) % GAME_RYU_TRAIL_CAP;
            g->ryu_body.trail[g->ryu_body.trail_head] = (GameVec2){tr->x, tr->y};
            if (g->ryu_body.trail_count < GAME_RYU_TRAIL_CAP) {
                ++g->ryu_body.trail_count;
            }
        }
    }

    /* Position living Dragon Orbs at 0/450/900px arc lengths and inject body breeze along body. */
    static const float k_breeze_dye[FLUID_MAX_CHANNELS] = {0.06f, 0.0f, 0.0f, 0.0f};
    for (int32_t s = 0; s < GAME_RYU_ORB_COUNT; ++s) {
        float px = tr->x;
        float py = tr->y;
        float pf = tr->facing;
        ryu_sample_arc_pos(&g->ryu_body, tr->x, tr->y, tr->facing, k_orb_arc_dist[s], &px, &py,
                           &pf);
        if (g->internal.ryu_coil_t <= 0.0f) {
            const float bdx = px - sx;
            const float bdy = py - sy;
            const float bd = hypotf(bdx, bdy);
            if (bd < 200.0f && bd > 1e-6f) {
                px = sx + (bdx / bd) * 200.0f;
                py = sy + (bdy / bd) * 200.0f;
            }
        }
        const EntityId oid = g->ryu_body.orb_ids[s];
        if (oid.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, oid)) {
            TransformComp *otr = game_transform_mut(g, oid);
            if (otr != NULL) {
                otr->x = px;
                otr->y = py;
                otr->facing = pf;
            }
        }
        if (px >= 0.0f && px < (float)INK_SCREEN_W && py >= 0.0f && py < (float)INK_SCREEN_H) {
            fluid_splat(&g->fluid, px, py, 4.2f, cosf(pf) * 16.0f, sinf(pf) * 16.0f, k_breeze_dye);
        }
    }

    /* Step active Fire Orb breath / Wind Orb headwind from their respective orb positions. */
    if (hp->invuln_t <= 0.0f && !(boss->phase_idx == 0 && boss->break_t > 0.0f)) {
        step_orb_breaths(g);
    }

    if (hp->invuln_t > 0.0f) {
        boss->telegraph = 0.0f;
        for (int32_t s = 0; s < GAME_RYU_ORB_COUNT; ++s) {
            const EntityId oid = g->ryu_body.orb_ids[s];
            BossComp *oboss = (oid.index != ECS_INVALID_INDEX) ? game_boss_mut(g, oid) : NULL;
            if (oboss != NULL) {
                oboss->telegraph = 0.0f;
                oboss->gale_t = 0.0f;
            }
        }
        return;
    }

    const float endless_cd_mul = enemy_endless_boss_cd_mul(g);
    if (boss->break_t > 0.0f) {
        boss->volley_t = 0.0f;
    }
    fire_second_beat(g, tr, boss, sx, sy);

    if (boss->phase_idx == 0) {
        /* Phase 1: Three Dragon Orbs take turns attacking from their own coordinates. */
        boss->telegraph = 0.0f;
        if (boss->break_t > 0.0f) {
            for (int32_t s = 0; s < GAME_RYU_ORB_COUNT; ++s) {
                const EntityId oid = g->ryu_body.orb_ids[s];
                BossComp *oboss = (oid.index != ECS_INVALID_INDEX) ? game_boss_mut(g, oid) : NULL;
                if (oboss != NULL) {
                    oboss->telegraph = 0.0f;
                    oboss->gale_t = 0.0f;
                }
            }
            if (en->fire_cd < 0.75f) {
                en->fire_cd = 0.75f;
            }
            return;
        }
        int32_t slot = g->ryu_body.active_orb_slot;
        if (slot < 0 || slot >= GAME_RYU_ORB_COUNT ||
            (g->ryu_body.orb_broken_mask & (uint8_t)(1u << (unsigned)slot)) != 0u ||
            !ecs_is_alive(&g->ecs, g->ryu_body.orb_ids[slot])) {
            slot = ryu_next_alive_orb(g, slot >= 0 ? slot : 0);
            g->ryu_body.active_orb_slot = slot;
        }
        if (slot < 0) {
            return;
        }
        if (!ryu_orb_on_screen(g, g->ryu_body.orb_ids[slot])) {
            /* Hold the volley until the orb is visible; an off-screen attacker is unanswerable. */
            const EntityId held = g->ryu_body.orb_ids[slot];
            BossComp *held_boss = game_boss_mut(g, held);
            if (held_boss != NULL) {
                held_boss->telegraph = 0.0f;
            }
            if (en->fire_cd < 0.75f) {
                en->fire_cd = 0.75f;
            }
            return;
        }

        for (int32_t s = 0; s < GAME_RYU_ORB_COUNT; ++s) {
            if (s == slot) {
                continue;
            }
            const EntityId oid = g->ryu_body.orb_ids[s];
            BossComp *oboss = (oid.index != ECS_INVALID_INDEX) ? game_boss_mut(g, oid) : NULL;
            if (oboss != NULL) {
                oboss->telegraph = 0.0f;
            }
        }

        const EntityId active_orb = g->ryu_body.orb_ids[slot];
        const TransformComp *otr = game_transform(g, active_orb);
        BossComp *oboss = game_boss_mut(g, active_orb);
        if (otr == NULL || oboss == NULL) {
            return;
        }

        const float tele_dur = 0.65f;
        en->fire_cd -= INK_FIXED_DT * slow;
        if (en->fire_cd <= 0.0f) {
            oboss->telegraph = 0.0f;
            boss->cue_latch = (int32_t)BOSS_CUE_NONE;
            g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
            const float dx = sx - otr->x;
            const float dy = sy - otr->y;
            const float d = hypotf(dx, dy);
            const float dir_x = d > 1e-6f ? dx / d : 0.0f;
            const float dir_y = d > 1e-6f ? dy / d : 1.0f;
            const float base_ang = atan2f(dir_y, dir_x);
            oboss->gale_dx = dir_x;
            oboss->gale_dy = dir_y;

            if (slot == 0) {
                /* Fire Orb: 5-way Fireball fan + 0.7s Fire Breath. */
                for (int k = -2; k <= 2; ++k) {
                    const float ang = base_ang + (float)k * 0.18f;
                    (void)projectiles_spawn_dir(g, PROJ_FIREBALL, otr->x, otr->y, cosf(ang),
                                                sinf(ang), 205.0f);
                }
                oboss->gale_t = 0.7f;
            } else if (slot == 1) {
                /* Storm Orb: 3-way Storm Orbs + 3 Lightning Strike telegraphs (1 inside shrine). */
                for (int k = -1; k <= 1; ++k) {
                    const float ang = base_ang + (float)k * 0.22f;
                    (void)projectiles_spawn_dir(g, PROJ_STORM_ORB, otr->x, otr->y, cosf(ang),
                                                sinf(ang), 215.0f);
                }
                const float a0 = ink_rng_f01(&g->rng) * 6.2831853f;
                const float r0 = 8.0f + 16.0f * ink_rng_f01(&g->rng);
                boss_spawn_sky_strike(g, sx + cosf(a0) * r0, sy + sinf(a0) * r0, 0.80f);
                for (int k = 1; k <= 2; ++k) {
                    const float sa = a0 + (float)k * 2.0943951f;
                    const float sr = 72.0f + 56.0f * ink_rng_f01(&g->rng);
                    const float lx = sx + cosf(sa) * sr;
                    const float ly = sy + sinf(sa) * sr;
                    if (!fluid_is_solid(&g->fluid, lx, ly)) {
                        boss_spawn_sky_strike(g, lx, ly, 0.80f);
                    }
                }
            } else {
                /* Wind Orb: 1.5s headwind from tail + 3 Wind Sickles. */
                oboss->gale_t = 1.5f;
                for (int k = -1; k <= 1; ++k) {
                    const float ang = base_ang + (float)k * 0.22f;
                    (void)projectiles_spawn_dir(g, PROJ_WIND_SICKLE, otr->x, otr->y, cosf(ang),
                                                sinf(ang), 300.0f);
                }
            }

            g->ryu_body.active_orb_slot = ryu_next_alive_orb(g, (slot + 1) % GAME_RYU_ORB_COUNT);
            const int32_t broken = ryu_popcount3(g->ryu_body.orb_broken_mask);
            const float raw_cd = 2.2f * powf(0.85f, (float)broken) * endless_cd_mul;
            en->fire_cd = fmaxf(raw_cd, tele_dur + 0.10f);
            ++boss->combo;
            if (boss->combo > GAME_RYU_ORB_COUNT) {
                /* Once every jewel has introduced itself, each volley is echoed by one more shot.
                 */
                boss->volley_t = RYU_ECHO_S;
                boss->volley_pattern = slot;
            }
            if (boss->combo % GAME_RYU_ORB_COUNT == 0) {
                en->fire_cd += RYU_BREATH_REST_S;
            }
        } else if (en->fire_cd <= tele_dur) {
            oboss->telegraph_pattern = slot;
            oboss->telegraph = ink_clampf((tele_dur - en->fire_cd) / tele_dur, 0.0f, 1.0f);
            if (oboss->telegraph > 0.0f) {
                static const BossTelegraphCue k_orb_cues[GAME_RYU_ORB_COUNT] = {
                    BOSS_CUE_RYU_ORB_FIRE,
                    BOSS_CUE_RYU_ORB_STORM,
                    BOSS_CUE_RYU_ORB_WIND,
                };
                emit_ryu_telegraph_cue(g, en, boss, k_orb_cues[slot], otr->x, otr->y);
            }
        } else {
            oboss->telegraph = 0.0f;
        }
        return;
    }

    /* Phase 2 (Awakening) & Phase 3 (Ascension): Summons every 10s, Thunder-Fire Breath & Coil. */
    if (boss->break_t > 0.0f) {
        g->internal.ryu_coil_t = 0.0f;
        g->internal.ryu_coil_active = false;
        boss->telegraph = 0.0f;
        if (en->fire_cd < 0.90f) {
            en->fire_cd = 0.90f;
        }
        return;
    }

    if (en->absorbed_ink <= 0.0f) {
        en->absorbed_ink = 10.0f;
        const int32_t max_escorts = 4 + g->internal.mods.max_alive_add;
        if (waves_count_alive_escorts(g) < max_escorts) {
            const bool spawn_oni = (ink_rng_next(&g->rng) & UINT64_C(1)) == 0u;
            if (spawn_oni) {
                const float ox = ink_clampf(tr->x, 120.0f, (float)INK_SCREEN_W - 120.0f);
                const float oy = 110.0f;
                (void)waves_spawn_summoned_escort(
                    g, ENEMY_STONE_ONI, fluid_is_solid(&g->fluid, ox, oy) ? 200.0f : ox, oy);
            } else {
                for (int s = 0; s < 2 && waves_count_alive_escorts(g) < max_escorts; ++s) {
                    const float lx = s == 0 ? 180.0f : (float)INK_SCREEN_W - 180.0f;
                    const float ly = 140.0f;
                    (void)waves_spawn_summoned_escort(g, ENEMY_INK_LEECH, lx, ly);
                }
            }
        }
    }

    const bool do_coil = (boss->pattern == 1 && boss->pattern_timer <= 0.0f);
    const bool do_vein = (!do_coil && boss->pattern == 2);
    const int32_t next_tele_pat = do_coil ? 3 : (do_vein ? 2 : 1);
    const float tele_dur = do_coil ? 0.80f : 0.65f;

    en->fire_cd -= INK_FIXED_DT * slow;
    if (en->fire_cd <= 0.0f) {
        boss->telegraph = 0.0f;
        boss->cue_latch = (int32_t)BOSS_CUE_NONE;
        g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
        const float dx = sx - tr->x;
        const float dy = sy - tr->y;
        const float d = hypotf(dx, dy);
        const float dir_x = d > 1e-6f ? dx / d : 0.0f;
        const float dir_y = d > 1e-6f ? dy / d : 1.0f;
        const float base_ang = atan2f(dir_y, dir_x);
        boss->gale_dx = dir_x;
        boss->gale_dy = dir_y;

        if (do_coil) {
            /* Dragon Coil: 2.0s reverse vortex around the shrine, 15s cooldown. */
            g->internal.ryu_coil_t = 2.0f;
            boss->pattern_timer = 15.0f;
            boss->pattern = 0;
        } else if (do_vein) {
            /* Dragon-Vein Sky-Strikes ("龍脈天雷・尾薙ぎ"): sweeping tail wind from the tail arc
             * position toward the shrine + sky lightning telegraphs around shrine (ink lightning
             * rod counterable) + 2 flank Storm Orbs. */
            float tail_x = tr->x;
            float tail_y = tr->y;
            float tail_facing = tr->facing;
            ryu_sample_arc_pos(&g->ryu_body, tr->x, tr->y, tr->facing, k_orb_arc_dist[2], &tail_x,
                               &tail_y, &tail_facing);
            tail_x = ink_clampf(tail_x, 48.0f, (float)INK_SCREEN_W - 48.0f);
            tail_y = ink_clampf(tail_y, 48.0f, (float)INK_SCREEN_H - 48.0f);
            const float tdx = sx - tail_x;
            const float tdy = sy - tail_y;
            const float td = hypotf(tdx, tdy);
            const float tdir_x = td > 1e-6f ? tdx / td : dir_x;
            const float tdir_y = td > 1e-6f ? tdy / td : dir_y;
            static const float k_tail_dye[FLUID_MAX_CHANNELS] = {0.12f, 0.18f, 0.35f, 0.0f};
            for (int k = 1; k <= 6; ++k) {
                const float dist = (float)k * 42.0f;
                fluid_splat(&g->fluid, tail_x + tdir_x * dist, tail_y + tdir_y * dist, 4.4f,
                            tdir_x * 36.0f, tdir_y * 36.0f, k_tail_dye);
            }
            const int32_t strike_count = boss->phase_idx >= 2 ? 4 : 3;
            const float a0 = ink_rng_f01(&g->rng) * 6.2831853f;
            const float r0 = 10.0f + 14.0f * ink_rng_f01(&g->rng);
            /* In the last phase the bolts walk around the shrine before the one that counts. */
            const float step_s = boss->phase_idx >= 2 ? RYU_VEIN_STEP_S : 0.0f;
            boss_spawn_sky_strike(g, sx + cosf(a0) * r0, sy + sinf(a0) * r0,
                                  0.80f + step_s * (float)strike_count);
            for (int32_t k = 1; k < strike_count; ++k) {
                const float sa = a0 + ((float)k * 6.2831853f) / (float)strike_count;
                const float sr = 76.0f + 56.0f * ink_rng_f01(&g->rng);
                const float lx = sx + cosf(sa) * sr;
                const float ly = sy + sinf(sa) * sr;
                if (!fluid_is_solid(&g->fluid, lx, ly)) {
                    boss_spawn_sky_strike(g, lx, ly, 0.80f + step_s * (float)k);
                }
            }
            for (int side = -1; side <= 1; side += 2) {
                const float ang = base_ang + (float)side * 0.34f;
                const float vx_dir = cosf(ang);
                const float vy_dir = sinf(ang);
                float muzzle_x = tr->x;
                float muzzle_y = tr->y;
                resolve_breath_muzzle(g, tr->x, tr->y, vx_dir, vy_dir, &muzzle_x, &muzzle_y);
                (void)projectiles_spawn_dir(g, PROJ_STORM_ORB, muzzle_x, muzzle_y, vx_dir, vy_dir,
                                            220.0f);
            }
            boss->pattern = (boss->pattern_timer <= 0.0f) ? 1 : 0;
        } else {
            /* Thunder-Fire Breath: 3 Fireballs + 3 Storm Orbs interleaved in one fan; every other
             * time the storm half follows the fire half. */
            const bool split = boss->combo % 2 == 1;
            breathe_thunder_fire(g, tr->x, tr->y, base_ang, split ? 0 : -1);
            if (split) {
                boss->volley_t = RYU_SPLIT_BREATH_S;
                boss->volley_pattern = RYU_VOLLEY_SPLIT_BREATH;
            }
            ++boss->combo;
            boss->pattern = (boss->pattern_timer <= 0.0f) ? 1 : 2;
        }

        const float next_tele = (boss->pattern == 1 && boss->pattern_timer <= 0.0f) ? 0.80f : 0.65f;
        const float phase_mul = boss->phase_idx >= 2 ? 0.8f : 1.0f;
        en->fire_cd = fmaxf(2.2f * phase_mul * endless_cd_mul, boss->volley_t + next_tele + 0.10f);
        if (do_vein || do_coil) {
            en->fire_cd += RYU_BREATH_REST_S * phase_mul;
        }
    } else if (en->fire_cd <= tele_dur) {
        boss->telegraph_pattern = next_tele_pat;
        boss->telegraph = ink_clampf((tele_dur - en->fire_cd) / tele_dur, 0.0f, 1.0f);
        if (boss->telegraph > 0.0f) {
            const BossTelegraphCue cue =
                do_coil ? BOSS_CUE_RYU_COIL : (do_vein ? BOSS_CUE_RYU_VEIN : BOSS_CUE_RYU_BREATH);
            emit_ryu_telegraph_cue(g, en, boss, cue, tr->x, tr->y);
        }
    } else {
        boss->telegraph = 0.0f;
    }
}
