#include "core.h"
#include "enemies/enemy_defs.h"

#include <math.h>
#include <stddef.h>

#define DASHER_STATE_WEAVE 0
#define DASHER_STATE_WINDUP 1
#define DASHER_STATE_DASH 2

#define DASHER_WEAVE_SPEED 135.0f
#define DASHER_STANDOFF_PX 175.0f
#define DASHER_TRIGGER_PX 380.0f
#define DASHER_TRIGGER_MIN_PX 72.0f
#define DASHER_WINDUP_S 0.45f
#define DASHER_DASH_S 0.50f
#define DASHER_DASH_SPEED 320.0f
#define DASHER_DASH_SPEED_CAP 400.0f
#define DASHER_FLANK_RAD 0.14f
#define DASHER_RECOVER_S 0.9f
#define DASHER_LIGHT_KNOCK_FLOW_PX 105.0f

void shadow_dasher_spawn(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || en == NULL) {
        return;
    }
    en->phase = (int32_t)(ink_rng_f01(&g->rng) * 6283.0f);
    en->ai_state = DASHER_STATE_WEAVE;
    en->fire_cd = 1.2f + 0.8f * ink_rng_f01(&g->rng);
    en->windup = 0.0f;

    static const float k_spawn_dye[FLUID_MAX_CHANNELS] = {0.36f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 3.0f, 0.0f, 0.0f, k_spawn_dye);
}

static float dasher_dash_speed(const GameState *g, float slow)
{
    return fminf(DASHER_DASH_SPEED_CAP, DASHER_DASH_SPEED * slow * enemy_endless_move_speed_mul(g));
}

static void end_dash(GameState *g, EnemyComp *en)
{
    en->ai_state = DASHER_STATE_WEAVE;
    en->windup = 0.0f;
    en->fire_cd =
        fmaxf(0.8f, (1.6f + 0.7f * ink_rng_f01(&g->rng)) * enemy_endless_attack_cd_mul(g));
}

void shadow_dasher_on_solid_hit(GameState *g, EnemyComp *en)
{
    if (g != NULL && en != NULL && en->ai_state == DASHER_STATE_DASH) {
        end_dash(g, en);
    }
}

static void step_weave(const GameState *g, TransformComp *tr, VelocityComp *vel,
                       const StatusComp *st, EnemyComp *en, float slow, float d, float dir_x,
                       float dir_y)
{
    en->phase = (en->phase + 60) % 6283;
    const float ph = (float)en->phase * 0.001f;
    const float radial = ink_clampf((d - DASHER_STANDOFF_PX) * 0.02f, -1.0f, 1.0f);
    const float lateral = 0.85f * sinf(ph * 2.0f);
    float mx = dir_x * radial - dir_y * lateral;
    float my = dir_y * radial + dir_x * lateral;
    const float ml = hypotf(mx, my);
    if (ml > 1e-6f) {
        mx /= ml;
        my /= ml;
    }
    tr->facing = atan2f(dir_y, dir_x);
    if (st->knockback_t <= 0.0f) {
        const float sp = DASHER_WEAVE_SPEED * slow * enemy_endless_move_speed_mul(g);
        vel->vx += (mx * sp - vel->vx) * 5.0f * INK_FIXED_DT;
        vel->vy += (my * sp - vel->vy) * 5.0f * INK_FIXED_DT;
    }

    en->fire_cd = fmaxf(0.0f, en->fire_cd - INK_FIXED_DT * slow);
    if (en->fire_cd <= 0.0f && st->knockback_t <= 0.0f && d <= DASHER_TRIGGER_PX &&
        d >= DASHER_TRIGGER_MIN_PX) {
        const float flank = (en->shot_count & 1) != 0 ? DASHER_FLANK_RAD : -DASHER_FLANK_RAD;
        en->ai_state = DASHER_STATE_WINDUP;
        en->fire_cd = DASHER_WINDUP_S;
        en->windup = 0.0f;
        tr->facing = atan2f(dir_y, dir_x) + flank;
    }
}

static void step_windup(const GameState *g, const TransformComp *tr, VelocityComp *vel,
                        EnemyComp *en, float slow)
{
    vel->vx *= 0.80f;
    vel->vy *= 0.80f;
    en->fire_cd -= INK_FIXED_DT * slow;
    en->windup = ink_clampf(1.0f - en->fire_cd / DASHER_WINDUP_S, 0.0f, 1.0f);
    if (en->fire_cd > 0.0f) {
        return;
    }
    const float sp = dasher_dash_speed(g, slow);
    en->ai_state = DASHER_STATE_DASH;
    en->fire_cd = DASHER_DASH_S;
    vel->vx = cosf(tr->facing) * sp;
    vel->vy = sinf(tr->facing) * sp;
    enemy_finish_attack(en);
}

static void step_dash(GameState *g, const TransformComp *tr, VelocityComp *vel, EnemyComp *en,
                      float slow)
{
    const float cx = cosf(tr->facing);
    const float cy = sinf(tr->facing);
    en->fire_cd -= INK_FIXED_DT;
    /* A shrine hit or wall bounce reverses the velocity; keep that rebound instead of re-aiming. */
    if (en->fire_cd <= 0.0f || vel->vx * cx + vel->vy * cy < 0.0f) {
        end_dash(g, en);
        return;
    }
    const float sp = dasher_dash_speed(g, slow);
    vel->vx = cx * sp;
    vel->vy = cy * sp;
    /* Zero-force wake so the dasher never knocks itself back through its own flow sample. */
    if ((g->ticks & UINT64_C(1)) == 0u) {
        static const float k_wake_dye[FLUID_MAX_CHANNELS] = {0.10f, 0.0f, 0.0f, 0.0f};
        fluid_splat(&g->fluid, tr->x - cx * tr->radius, tr->y - cy * tr->radius, 1.8f, 0.0f, 0.0f,
                    k_wake_dye);
    }
}

void shadow_dasher_step(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    StatusComp *st = game_status_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || st == NULL || en == NULL) {
        return;
    }
    if (en->ai_state != DASHER_STATE_WEAVE && (st->stun_t > 0.0f || st->knockback_t > 0.0f)) {
        if (en->ai_state == DASHER_STATE_DASH && st->stun_t > 0.0f && st->knockback_t <= 0.0f) {
            vel->vx *= 0.25f;
            vel->vy *= 0.25f;
        }
        en->ai_state = DASHER_STATE_WEAVE;
        en->windup = 0.0f;
        en->fire_cd = fmaxf(en->fire_cd, DASHER_RECOVER_S);
    }
    if (st->stun_t > 0.0f) {
        if (st->knockback_t <= 0.0f) {
            vel->vx *= 0.78f;
            vel->vy *= 0.78f;
        }
        return;
    }

    const float slow = st->ink_mark_t > 0.0f ? 0.66f : 1.0f;
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float dx = sx - tr->x;
    const float dy = sy - tr->y;
    const float d = hypotf(dx, dy);
    const float dir_x = d > 1e-6f ? dx / d : 1.0f;
    const float dir_y = d > 1e-6f ? dy / d : 0.0f;

    switch (en->ai_state) {
    case DASHER_STATE_WINDUP:
        step_windup(g, tr, vel, en, slow);
        break;
    case DASHER_STATE_DASH:
        step_dash(g, tr, vel, en, slow);
        break;
    default:
        step_weave(g, tr, vel, st, en, slow, d, dir_x, dir_y);
        break;
    }

    float fu = 0.0f;
    float fv = 0.0f;
    fluid_sample(&g->fluid, tr->x, tr->y, &fu, &fv, NULL);
    const float fu_px = fu * FLUID_CELL_PX;
    const float fv_px = fv * FLUID_CELL_PX;
    vel->vx += fu_px * vel->fluid_coupling * INK_FIXED_DT;
    vel->vy += fv_px * vel->fluid_coupling * INK_FIXED_DT;

    if (vel->mass_tier == MASS_LIGHT && hypotf(fu_px, fv_px) > DASHER_LIGHT_KNOCK_FLOW_PX &&
        st->knockback_t < 0.90f) {
        st->knockback_t = 0.90f;
    }
}
