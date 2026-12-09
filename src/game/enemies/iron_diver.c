#include "combat/damage.h"
#include "core.h"
#include "enemies/enemy_defs.h"

#include <math.h>
#include <stddef.h>

#define IRON_STATE_MARCH 0
#define IRON_STATE_LEAP_WINDUP 1
#define IRON_STATE_DIVE 2
#define IRON_STATE_RECOVER 3

#define IRON_FIRST_LEAP_S 1.8f
#define IRON_LEAP_CD_MIN_S 3.2f
#define IRON_LEAP_CD_SPAN_S 0.9f
#define IRON_LEAP_WINDUP_S 0.75f
#define IRON_DIVE_S 0.42f
#define IRON_DIVE_VISUAL_LIFT_PX 58.0f
#define IRON_RECOVER_S 0.90f
#define IRON_ARMOR_BREAK_S 3.5f

#define IRON_MARCH_SPEED 68.0f
#define IRON_LEAP_MIN_PX 115.0f
#define IRON_LEAP_MAX_PX 470.0f
#define IRON_LEAP_REACH_PX 250.0f
#define IRON_ARMORED_COUPLING 0.12f
#define IRON_BROKEN_COUPLING 2.4f
#define IRON_RIGID_BROKEN_COUPLING 1.6f

#define IRON_TRAP_FIRE_THRESH 0.35f
#define IRON_TRAP_STORM_THRESH 0.30f
#define IRON_TRAP_DMG 35.0f

static void sync_armor_physics(const EnemyComp *en, VelocityComp *vel)
{
    if (en == NULL || vel == NULL) {
        return;
    }
    if (en->absorbed_ink > 0.0f) {
        const bool rigid = (en->elite_flags & ELITE_RIGID) != 0u;
        vel->mass_tier = rigid ? MASS_HEAVY : MASS_MEDIUM;
        vel->fluid_coupling = rigid ? IRON_RIGID_BROKEN_COUPLING : IRON_BROKEN_COUPLING;
    } else {
        vel->mass_tier = MASS_HEAVY;
        vel->fluid_coupling = IRON_ARMORED_COUPLING;
    }
}

static void ground_safely_ex(const GameState *g, TransformComp *tr, float min_shrine_dist)
{
    if (g == NULL || tr == NULL) {
        return;
    }
    const bool has_shrine = min_shrine_dist > 0.0f && g->shrine_count > 0;
    const float sx = has_shrine ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = has_shrine ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    if (has_shrine) {
        const float dx = tr->x - sx;
        const float dy = tr->y - sy;
        const float dist = hypotf(dx, dy);
        if (dist < min_shrine_dist) {
            const float ox = dist > 1e-6f ? (dx / dist) : 1.0f;
            const float oy = dist > 1e-6f ? (dy / dist) : 0.0f;
            tr->x = sx + ox * min_shrine_dist;
            tr->y = sy + oy * min_shrine_dist;
        }
    }
    tr->x = ink_clampf(tr->x, 54.0f, (float)INK_SCREEN_W - 54.0f);
    tr->y = ink_clampf(tr->y, 84.0f, (float)INK_SCREEN_H - 60.0f);
    const bool too_close = has_shrine && hypotf(tr->x - sx, tr->y - sy) < min_shrine_dist - 1e-3f;
    if (!fluid_is_solid(&g->fluid, tr->x, tr->y) && !too_close) {
        return;
    }
    const int cx = (int)ink_clampf(tr->x / FLUID_CELL_PX, 1.0f, (float)(FLUID_W - 2));
    const int cy = (int)ink_clampf(tr->y / FLUID_CELL_PX, 1.0f, (float)(FLUID_H - 2));
    float best_d2 = 1e30f;
    float best_x = tr->x;
    float best_y = tr->y;
    bool found = false;
    for (int r = 1; r <= 12 && !found; ++r) {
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
                if (px < 54.0f || px > (float)INK_SCREEN_W - 54.0f || py < 84.0f ||
                    py > (float)INK_SCREEN_H - 60.0f || fluid_is_solid(&g->fluid, px, py)) {
                    continue;
                }
                if (has_shrine && hypotf(px - sx, py - sy) < min_shrine_dist) {
                    continue;
                }
                const float ddx = px - tr->x;
                const float ddy = py - tr->y;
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
        tr->x = best_x;
        tr->y = best_y;
    }
}

static void ground_safely(const GameState *g, TransformComp *tr) { ground_safely_ex(g, tr, 0.0f); }

static void strip_shrine_inward_velocity(const GameState *g, const TransformComp *tr,
                                         VelocityComp *vel)
{
    if (g == NULL || tr == NULL || vel == NULL || g->shrine_count <= 0) {
        return;
    }
    const float dx = g->shrines[0].x - tr->x;
    const float dy = g->shrines[0].y - tr->y;
    const float d = hypotf(dx, dy);
    if (d <= 1e-6f) {
        return;
    }
    const float ux = dx / d;
    const float uy = dy / d;
    const float inward = vel->vx * ux + vel->vy * uy;
    if (inward > 0.0f) {
        vel->vx -= ux * inward;
        vel->vy -= uy * inward;
    }
}

static void pick_landing_spot(const GameState *g, float start_x, float start_y, float sx, float sy,
                              float *out_x, float *out_y)
{
    const float dx = sx - start_x;
    const float dy = sy - start_y;
    const float d = hypotf(dx, dy);
    const float dir_x = d > 1e-6f ? dx / d : 1.0f;
    const float dir_y = d > 1e-6f ? dy / d : 0.0f;
    const float reach = fminf(IRON_LEAP_REACH_PX, fmaxf(0.0f, d - 24.0f));
    const float probe_step = 8.0f;
    const int probe_count = (int)(reach / probe_step);
    for (int i = 0; i <= probe_count; i++) {
        const float step = reach - probe_step * (float)i;
        const float tx = ink_clampf(start_x + dir_x * step, 64.0f, (float)INK_SCREEN_W - 64.0f);
        const float ty = ink_clampf(start_y + dir_y * step, 96.0f, (float)INK_SCREEN_H - 72.0f);
        if (!fluid_is_solid(&g->fluid, tx, ty)) {
            *out_x = tx;
            *out_y = ty;
            return;
        }
    }
    *out_x = start_x;
    *out_y = start_y;
}

static void sample_landing_trap(const GameState *g, float x, float y, float *out_fire,
                                float *out_storm)
{
    static const float k_offs[5][2] = {
        {0.0f, 0.0f}, {16.0f, 0.0f}, {-16.0f, 0.0f}, {0.0f, 16.0f}, {0.0f, -16.0f},
    };
    float max_fire = 0.0f;
    float max_storm = 0.0f;
    for (int i = 0; i < 5; ++i) {
        float dye[FLUID_MAX_CHANNELS] = {0};
        fluid_sample(&g->fluid, x + k_offs[i][0], y + k_offs[i][1], NULL, NULL, dye);
        if (isfinite(dye[1]) && dye[1] > max_fire) {
            max_fire = dye[1];
        }
        if (isfinite(dye[2]) && dye[2] > max_storm) {
            max_storm = dye[2];
        }
    }
    *out_fire = max_fire;
    *out_storm = max_storm;
}

bool iron_diver_is_airborne(const EnemyComp *en)
{
    return en != NULL && en->def_id == ENEMY_IRON_DIVER && en->ai_state == IRON_STATE_DIVE;
}

float iron_diver_visual_lift_px(const EnemyComp *en)
{
    if (!iron_diver_is_airborne(en)) {
        return 0.0f;
    }
    const float dive_u = ink_clampf(1.0f - en->fire_cd / IRON_DIVE_S, 0.0f, 1.0f);
    return sinf(3.14159265f * dive_u) * IRON_DIVE_VISUAL_LIFT_PX;
}

bool iron_diver_is_armor_broken(const EnemyComp *en)
{
    return en != NULL && en->def_id == ENEMY_IRON_DIVER && en->absorbed_ink > 0.0f;
}

bool iron_diver_can_gale_parry(const EnemyComp *en)
{
    return en != NULL && en->def_id == ENEMY_IRON_DIVER &&
           (en->ai_state == IRON_STATE_LEAP_WINDUP || en->ai_state == IRON_STATE_DIVE ||
            en->ai_state == IRON_STATE_RECOVER);
}

void iron_diver_on_shrine_hit(EnemyComp *en)
{
    if (en == NULL || en->def_id != ENEMY_IRON_DIVER) {
        return;
    }
    en->ai_state = IRON_STATE_RECOVER;
    en->fire_cd = IRON_RECOVER_S;
    en->windup = 0.0f;
}

bool iron_diver_shatter_armor(GameState *g, EntityId id, float stun_s)
{
    if (g == NULL || !ecs_is_alive(&g->ecs, id)) {
        return false;
    }
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    StatusComp *st = game_status_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || st == NULL || en == NULL || en->def_id != ENEMY_IRON_DIVER) {
        return false;
    }
    /* Armor Break transitions intact -> broken once per armor cycle; follow-up hits use the x1.4
     * vulnerability window without re-splatting dye or refreshing stun endlessly. */
    if (en->absorbed_ink > 0.0f) {
        return false;
    }
    const bool was_airborne = en->ai_state == IRON_STATE_DIVE;
    const float contact_r = g->shrine_count > 0 ? g->shrines[0].hit_radius_contact : 42.0f;
    en->absorbed_ink = IRON_ARMOR_BREAK_S;
    en->ai_state = IRON_STATE_MARCH;
    en->windup = 0.0f;
    en->fire_cd = fmaxf(en->fire_cd, 2.0f);
    if (was_airborne) {
        /* Place interrupted airborne divers safely outside shrine contact and remove inward dive
         * velocity so a late Gale parry or mid-air shatter never costs shrine HP on touchdown. */
        ground_safely_ex(g, tr, contact_r + 16.0f);
        vel->vx *= 0.25f;
        vel->vy *= 0.25f;
        strip_shrine_inward_velocity(g, tr, vel);
    }
    if (stun_s > 0.0f && st->stun_t < stun_s) {
        st->stun_t = stun_s;
    }
    sync_armor_physics(en, vel);

    static const float k_shatter_dye[FLUID_MAX_CHANNELS] = {0.55f, 0.20f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 4.5f, 0.0f, 0.0f, k_shatter_dye);
    return true;
}

void iron_diver_spawn(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || en == NULL) {
        return;
    }
    en->ai_state = IRON_STATE_MARCH;
    en->fire_cd = IRON_FIRST_LEAP_S + 0.6f * ink_rng_f01(&g->rng);
    en->windup = 0.0f;
    /* absorbed_ink tracks remaining Armor Break duration (0 = iron armor intact). */
    en->absorbed_ink = 0.0f;
    en->target_x = tr->x;
    en->target_y = tr->y;
    sync_armor_physics(en, vel);

    static const float k_spawn_dye[FLUID_MAX_CHANNELS] = {0.55f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 4.2f, 0.0f, 0.0f, k_spawn_dye);
}

static void step_leap_windup(GameState *g, const TransformComp *tr, VelocityComp *vel,
                             EnemyComp *en, float slow)
{
    vel->vx *= 0.80f;
    vel->vy *= 0.80f;
    en->fire_cd -= INK_FIXED_DT * slow;
    en->windup = ink_clampf(1.0f - en->fire_cd / IRON_LEAP_WINDUP_S, 0.0f, 1.0f);
    if (en->fire_cd > 0.0f) {
        return;
    }
    en->ai_state = IRON_STATE_DIVE;
    en->fire_cd = IRON_DIVE_S;
    vel->vx = (en->target_x - tr->x) / IRON_DIVE_S;
    vel->vy = (en->target_y - tr->y) / IRON_DIVE_S;
    enemy_finish_attack(en);

    static const float k_takeoff_dye[FLUID_MAX_CHANNELS] = {0.38f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 3.8f, 0.0f, 0.0f, k_takeoff_dye);
}

static void step_dive(GameState *g, EntityId id, TransformComp *tr, VelocityComp *vel,
                      EnemyComp *en, float sx, float sy)
{
    en->fire_cd -= INK_FIXED_DT;
    if (en->fire_cd > 0.0f) {
        tr->x = ink_clampf(tr->x + vel->vx * INK_FIXED_DT, 46.0f, (float)INK_SCREEN_W - 46.0f);
        tr->y = ink_clampf(tr->y + vel->vy * INK_FIXED_DT, 76.0f, (float)INK_SCREEN_H - 52.0f);
        return;
    }

    /* Touchdown at the telegraphed landing ring. */
    tr->x = en->target_x;
    tr->y = en->target_y;
    ground_safely(g, tr);
    vel->vx = 0.0f;
    vel->vy = 0.0f;

    const float contact_r = g->shrine_count > 0 ? g->shrines[0].hit_radius_contact : 42.0f;
    const float dx = sx - tr->x;
    const float dy = sy - tr->y;
    const float dist = hypotf(dx, dy);

    float trap_fire = 0.0f;
    float trap_storm = 0.0f;
    sample_landing_trap(g, tr->x, tr->y, &trap_fire, &trap_storm);
    const bool fire_hit = trap_fire > IRON_TRAP_FIRE_THRESH;
    const bool storm_hit = trap_storm > IRON_TRAP_STORM_THRESH;
    if (fire_hit || storm_hit) {
        /* Blast the trapped diver outside shrine contact range before applying trap damage and
         * Armor Break so the trap protects the shrine on the same tick's physics pass and deals its
         * baseline 35 damage before the x1.4 Armor Break vulnerability window opens. */
        if (dist < contact_r + 18.0f) {
            const float out_x = dist > 1e-6f ? (-dx / dist) : 1.0f;
            const float out_y = dist > 1e-6f ? (-dy / dist) : 0.0f;
            tr->x = sx + out_x * (contact_r + 18.0f);
            tr->y = sy + out_y * (contact_r + 18.0f);
            ground_safely_ex(g, tr, contact_r + 18.0f);
            vel->vx = out_x * 95.0f;
            vel->vy = out_y * 95.0f;
        }
        en->ai_state = IRON_STATE_MARCH;
        en->windup = 0.0f;
        const uint32_t elem_flag = (fire_hit ? DMG_FIRE : 0u) | (storm_hit ? DMG_STORM : 0u);
        fluid_add_radial_impulse(&g->fluid, tr->x, tr->y, 6.5f, 26.0f);
        (void)combat_apply_damage_f(g, id, IRON_TRAP_DMG, elem_flag | DMG_REACTION, 0.0f, 0.0f);
        if (ecs_is_alive(&g->ecs, id)) {
            (void)iron_diver_shatter_armor(g, id, 1.4f);
            StatusComp *st_mut = game_status_mut(g, id);
            if (st_mut != NULL && st_mut->stun_t < 1.4f) {
                st_mut->stun_t = 1.4f;
            }
        }
        return;
    }

    static const float k_impact_dye[FLUID_MAX_CHANNELS] = {0.62f, 0.0f, 0.0f, 0.0f};
    fluid_add_radial_impulse(&g->fluid, tr->x, tr->y, 9.0f, 38.0f);
    fluid_splat(&g->fluid, tr->x, tr->y, 5.5f, 0.0f, 0.0f, k_impact_dye);

    if (dist <= contact_r + 18.0f) {
        combat_damage_shrine(g, tr->x, tr->y, 2);
        const float out_x = dist > 1e-6f ? (-dx / dist) : 1.0f;
        const float out_y = dist > 1e-6f ? (-dy / dist) : 0.0f;
        tr->x = sx + out_x * (contact_r + 12.0f);
        tr->y = sy + out_y * (contact_r + 12.0f);
        ground_safely_ex(g, tr, contact_r + 12.0f);
    }

    en->ai_state = IRON_STATE_RECOVER;
    en->fire_cd = IRON_RECOVER_S;
    en->windup = 0.0f;
}

void iron_diver_step(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    const StatusComp *st = game_status(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || st == NULL || en == NULL) {
        return;
    }

    if (en->absorbed_ink > 0.0f) {
        en->absorbed_ink -= INK_FIXED_DT;
        if (en->absorbed_ink <= 1e-4f) {
            en->absorbed_ink = 0.0f;
        }
    }
    sync_armor_physics(en, vel);

    if (en->ai_state != IRON_STATE_MARCH &&
        (st->stun_t > 0.0f || st->knockback_t > 0.0f || en->absorbed_ink > 0.0f)) {
        if (en->ai_state == IRON_STATE_DIVE) {
            const float contact_r = g->shrine_count > 0 ? g->shrines[0].hit_radius_contact : 42.0f;
            ground_safely_ex(g, tr, contact_r + 16.0f);
            if (st->knockback_t <= 0.0f) {
                vel->vx *= 0.25f;
                vel->vy *= 0.25f;
                strip_shrine_inward_velocity(g, tr, vel);
            }
        }
        en->ai_state = IRON_STATE_MARCH;
        en->windup = 0.0f;
        en->fire_cd = fmaxf(en->fire_cd, 1.8f);
    }

    if (st->stun_t > 0.0f) {
        if (st->knockback_t <= 0.0f) {
            vel->vx *= 0.82f;
            vel->vy *= 0.82f;
        }
        return;
    }

    const float slow = st->ink_mark_t > 0.0f ? 0.66f : 1.0f;
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;

    if (en->ai_state == IRON_STATE_DIVE) {
        /* Airborne dive ignores ground fluid currents until touchdown. */
        step_dive(g, id, tr, vel, en, sx, sy);
        return;
    }

    const float dx = sx - tr->x;
    const float dy = sy - tr->y;
    const float d = hypotf(dx, dy);
    const float dir_x = d > 1e-6f ? dx / d : 1.0f;
    const float dir_y = d > 1e-6f ? dy / d : 0.0f;

    if (st->knockback_t <= 0.0f) {
        switch (en->ai_state) {
        case IRON_STATE_LEAP_WINDUP:
            step_leap_windup(g, tr, vel, en, slow);
            break;
        case IRON_STATE_RECOVER:
            tr->facing = atan2f(dir_y, dir_x);
            vel->vx *= 0.80f;
            vel->vy *= 0.80f;
            en->fire_cd -= INK_FIXED_DT;
            if (en->fire_cd <= 0.0f) {
                en->ai_state = IRON_STATE_MARCH;
                en->fire_cd =
                    fmaxf(1.8f, (IRON_LEAP_CD_MIN_S + IRON_LEAP_CD_SPAN_S * ink_rng_f01(&g->rng)) *
                                    enemy_endless_attack_cd_mul(g));
            }
            break;
        default: {
            tr->facing = atan2f(dir_y, dir_x);
            const float march_sp = IRON_MARCH_SPEED * slow * enemy_endless_move_speed_mul(g);
            vel->vx += (dir_x * march_sp - vel->vx) * 4.5f * INK_FIXED_DT;
            vel->vy += (dir_y * march_sp - vel->vy) * 4.5f * INK_FIXED_DT;
            en->fire_cd = fmaxf(0.0f, en->fire_cd - INK_FIXED_DT * slow);
            if (en->absorbed_ink <= 0.0f && en->fire_cd <= 0.0f && d >= IRON_LEAP_MIN_PX &&
                d <= IRON_LEAP_MAX_PX) {
                pick_landing_spot(g, tr->x, tr->y, sx, sy, &en->target_x, &en->target_y);
                tr->facing = atan2f(en->target_y - tr->y, en->target_x - tr->x);
                en->ai_state = IRON_STATE_LEAP_WINDUP;
                en->fire_cd = IRON_LEAP_WINDUP_S;
                en->windup = 0.0f;
            }
            break;
        }
        }
    }

    float fu = 0.0f;
    float fv = 0.0f;
    fluid_sample(&g->fluid, tr->x, tr->y, &fu, &fv, NULL);
    vel->vx += fu * FLUID_CELL_PX * vel->fluid_coupling * INK_FIXED_DT;
    vel->vy += fv * FLUID_CELL_PX * vel->fluid_coupling * INK_FIXED_DT;
}
