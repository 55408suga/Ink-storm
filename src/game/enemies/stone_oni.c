#include "core.h"
#include "enemies/enemy_defs.h"

#include <math.h>
#include <stddef.h>

#define ONI_STATE_WALK 0
#define ONI_STATE_RETREAT 1
#define ONI_STATE_QUAKE_WINDUP 2
#define ONI_STATE_CHARGE 3

#define ONI_FIRST_QUAKE_S 3.2f
#define ONI_QUAKE_CD_S 5.2f
#define ONI_QUAKE_RECOVER_S 2.0f
#define ONI_QUAKE_WINDUP_S 0.85f
#define ONI_QUAKE_MIN_PX 110.0f
#define ONI_QUAKE_MAX_PX 430.0f
#define ONI_CHARGE_S 0.75f
#define ONI_CHARGE_SPEED 235.0f
#define ONI_CHARGE_SPEED_CAP 330.0f

void stone_oni_spawn(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || en == NULL) {
        return;
    }
    en->ai_state = ONI_STATE_WALK;
    en->fire_cd = 0.0f;
    en->windup = 0.0f;
    /* absorbed_ink tracks the quake-charge cooldown for Stone Oni. */
    en->absorbed_ink = ONI_FIRST_QUAKE_S;

    static const float k_spawn_dye[FLUID_MAX_CHANNELS] = {0.55f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 4.2f, 0.0f, 0.0f, k_spawn_dye);
}

static void cancel_quake(EnemyComp *en)
{
    en->ai_state = ONI_STATE_WALK;
    en->fire_cd = 0.0f;
    en->windup = 0.0f;
    en->absorbed_ink = fmaxf(en->absorbed_ink, ONI_QUAKE_RECOVER_S);
}

void stone_oni_on_solid_hit(EnemyComp *en)
{
    if (en != NULL && en->ai_state == ONI_STATE_CHARGE) {
        en->ai_state = ONI_STATE_WALK;
        en->fire_cd = 0.0f;
    }
}

static void quake_stomp(GameState *g, float x, float y)
{
    static const float k_crater_dye[FLUID_MAX_CHANNELS] = {0.60f, 0.0f, 0.0f, 0.0f};
    fluid_add_radial_impulse(&g->fluid, x, y, 8.0f, 30.0f);
    fluid_splat(&g->fluid, x, y, 5.5f, 0.0f, 0.0f, k_crater_dye);
}

static void step_quake_windup(GameState *g, TransformComp *tr, VelocityComp *vel, EnemyComp *en,
                              float slow, float dir_x, float dir_y)
{
    vel->vx += (0.0f - vel->vx) * 8.0f * INK_FIXED_DT;
    vel->vy += (0.0f - vel->vy) * 8.0f * INK_FIXED_DT;
    en->fire_cd -= INK_FIXED_DT * slow;
    en->windup = ink_clampf(1.0f - en->fire_cd / ONI_QUAKE_WINDUP_S, 0.0f, 1.0f);
    if (en->fire_cd > 0.0f) {
        return;
    }
    quake_stomp(g, tr->x, tr->y);
    const float charge_sp =
        fminf(ONI_CHARGE_SPEED_CAP, ONI_CHARGE_SPEED * slow * enemy_endless_move_speed_mul(g));
    en->ai_state = ONI_STATE_CHARGE;
    en->fire_cd = ONI_CHARGE_S;
    en->windup = 0.0f;
    en->absorbed_ink = fmaxf(2.4f, ONI_QUAKE_CD_S * enemy_endless_attack_cd_mul(g));
    tr->facing = atan2f(dir_y, dir_x);
    vel->vx = dir_x * charge_sp;
    vel->vy = dir_y * charge_sp;
    enemy_finish_attack(en);
}

static void step_charge(GameState *g, const TransformComp *tr, VelocityComp *vel, EnemyComp *en,
                        float slow)
{
    const float cx = cosf(tr->facing);
    const float cy = sinf(tr->facing);
    en->fire_cd -= INK_FIXED_DT;
    /* A rebound off the shrine or a wall reverses the velocity; keep that instead of re-aiming. */
    if (en->fire_cd <= 0.0f || vel->vx * cx + vel->vy * cy < 0.0f) {
        en->ai_state = ONI_STATE_WALK;
        en->fire_cd = 0.0f;
        return;
    }
    const float charge_sp =
        fminf(ONI_CHARGE_SPEED_CAP, ONI_CHARGE_SPEED * slow * enemy_endless_move_speed_mul(g));
    vel->vx += (cx * charge_sp - vel->vx) * 12.0f * INK_FIXED_DT;
    vel->vy += (cy * charge_sp - vel->vy) * 12.0f * INK_FIXED_DT;
    if ((g->ticks & UINT64_C(1)) == 0u) {
        static const float k_wake_dye[FLUID_MAX_CHANNELS] = {0.16f, 0.0f, 0.0f, 0.0f};
        fluid_splat(&g->fluid, tr->x - cx * tr->radius, tr->y - cy * tr->radius, 2.6f, 0.0f, 0.0f,
                    k_wake_dye);
    }
}

void stone_oni_step(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    const StatusComp *st = game_status(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || st == NULL || en == NULL) {
        return;
    }
    const bool attacking =
        en->ai_state == ONI_STATE_QUAKE_WINDUP || en->ai_state == ONI_STATE_CHARGE;
    if (attacking && (st->stun_t > 0.0f || st->knockback_t > 0.0f)) {
        cancel_quake(en);
    }
    if (st->stun_t > 0.0f) {
        if (st->knockback_t <= 0.0f) {
            vel->vx *= 0.85f;
            vel->vy *= 0.85f;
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
    if (en->ai_state != ONI_STATE_CHARGE) {
        tr->facing = atan2f(dir_y, dir_x);
    }

    if (st->knockback_t <= 0.0f) {
        const float sp_mul = enemy_endless_move_speed_mul(g);
        switch (en->ai_state) {
        case ONI_STATE_RETREAT: {
            en->windup = 0.0f;
            en->fire_cd -= INK_FIXED_DT;
            const float retreat_sp = 55.0f * slow * sp_mul;
            vel->vx += (-dir_x * retreat_sp - vel->vx) * 5.0f * INK_FIXED_DT;
            vel->vy += (-dir_y * retreat_sp - vel->vy) * 5.0f * INK_FIXED_DT;
            if (en->fire_cd <= 1e-4f) {
                en->ai_state = ONI_STATE_WALK;
                en->fire_cd = 0.0f;
            }
            break;
        }
        case ONI_STATE_QUAKE_WINDUP:
            step_quake_windup(g, tr, vel, en, slow, dir_x, dir_y);
            break;
        case ONI_STATE_CHARGE:
            step_charge(g, tr, vel, en, slow);
            break;
        default: {
            const float walk_sp = 40.0f * slow * sp_mul;
            vel->vx += (dir_x * walk_sp - vel->vx) * 4.0f * INK_FIXED_DT;
            vel->vy += (dir_y * walk_sp - vel->vy) * 4.0f * INK_FIXED_DT;
            en->absorbed_ink = fmaxf(0.0f, en->absorbed_ink - INK_FIXED_DT * slow);
            if (en->absorbed_ink <= 0.0f && d >= ONI_QUAKE_MIN_PX && d <= ONI_QUAKE_MAX_PX) {
                en->ai_state = ONI_STATE_QUAKE_WINDUP;
                en->fire_cd = ONI_QUAKE_WINDUP_S;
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
