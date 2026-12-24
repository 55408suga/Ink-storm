#include "core.h"
#include "enemies/enemy_defs.h"

#include <math.h>
#include <stddef.h>

#define MIRROR_PI 3.14159265f

#define MIRROR_ORBIT_SPEED 74.0f
#define MIRROR_ORBIT_START_PX 290.0f
#define MIRROR_ORBIT_MIN_PX 200.0f
#define MIRROR_ORBIT_SHRINK_PX_S 6.0f
#define MIRROR_WARD_PERIOD 20
#define MIRROR_WARD_SLACK_RAD 0.10f
#define MIRROR_BLOW_SPEED_CAP 190.0f
#define MIRROR_TURN_RAD_S 1.5f
#define MIRROR_FRONT_COS 0.5f /* 120 degree front */

#define MIRROR_FOG_INK 0.45f
#define MIRROR_FOG_S 4.0f
#define MIRROR_SPIN_S 0.70f
#define MIRROR_SPIN_TURNS_RAD (3.0f * MIRROR_PI)

#define MIRROR_REFLECT_SPEED 230.0f
#define MIRROR_REFLECT_SPEED_STEP 45.0f
#define MIRROR_REFLECT_SPEED_CAP 330.0f
#define MIRROR_REFLECT_GRACE_S 0.30f
#define MIRROR_REFLECT_OUT_PX 38.0f
#define MIRROR_RALLY_BREAK 2
#define MIRROR_CRACK_STUN_S 1.0f
#define MIRROR_FLASH_S 0.35f

#define MIRROR_EXPOSED_MUL 2.0f
/* Fogged or turned away, it draws returned shots so the opening pays off without fine aim. */
#define MIRROR_EXPOSED_HOMING 0.35f

static float wrap_angle(float a)
{
    while (a > MIRROR_PI) {
        a -= 2.0f * MIRROR_PI;
    }
    while (a < -MIRROR_PI) {
        a += 2.0f * MIRROR_PI;
    }
    return a;
}

static float decayed(float t)
{
    const float next = t - INK_FIXED_DT;
    return next > 1e-4f ? next : 0.0f;
}

bool mirror_is_clear(const EnemyComp *en)
{
    return en != NULL && en->def_id == ENEMY_MIRROR && en->absorbed_ink <= 0.0f &&
           en->fire_cd <= 0.0f;
}

static bool on_glass_side(const TransformComp *tr, float x, float y)
{
    const float ex = x - tr->x;
    const float ey = y - tr->y;
    const float d = hypotf(ex, ey);
    return d > 1e-3f && (ex * cosf(tr->facing) + ey * sinf(tr->facing)) / d > MIRROR_FRONT_COS;
}

/* Shots other than bouncing orbs never use bounces_left, so its negative side counts how often a
 * mirror already threw this one back without adding a field every projectile would carry. */
static int32_t rally_count(const ProjComp *proj)
{
    return proj->bounces_left < 0 ? -proj->bounces_left : 0;
}

static bool glass_returns(const GameState *g, EntityId id, EntityId proj_id)
{
    const TransformComp *tr = game_transform(g, id);
    const EnemyComp *en = game_enemy(g, id);
    const TransformComp *ptr = game_transform(g, proj_id);
    const ProjComp *proj = game_proj(g, proj_id);
    return tr != NULL && ptr != NULL && proj != NULL && mirror_is_clear(en) &&
           rally_count(proj) < MIRROR_RALLY_BREAK && on_glass_side(tr, ptr->x, ptr->y);
}

void mirror_spawn(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || en == NULL) {
        return;
    }
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    en->phase = (int32_t)(ink_rng_f01(&g->rng) * 6283.0f);
    en->ai_state = (ink_rng_next(&g->rng) & UINT64_C(1)) != 0u ? 1 : -1;
    en->target_x = MIRROR_ORBIT_START_PX;
    tr->facing = atan2f(sy - tr->y, sx - tr->x);

    static const float k_spawn_dye[FLUID_MAX_CHANNELS] = {0.30f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 3.4f, 0.0f, 0.0f, k_spawn_dye);
}

static void update_fog(const GameState *g, const TransformComp *tr, EnemyComp *en)
{
    float at_glass[FLUID_MAX_CHANNELS] = {0};
    float at_body[FLUID_MAX_CHANNELS] = {0};
    fluid_sample(&g->fluid, tr->x + cosf(tr->facing) * tr->radius,
                 tr->y + sinf(tr->facing) * tr->radius, NULL, NULL, at_glass);
    fluid_sample(&g->fluid, tr->x, tr->y, NULL, NULL, at_body);
    const float ink =
        fmaxf(isfinite(at_glass[0]) ? at_glass[0] : 0.0f, isfinite(at_body[0]) ? at_body[0] : 0.0f);
    en->absorbed_ink = ink > MIRROR_FOG_INK ? MIRROR_FOG_S : decayed(en->absorbed_ink);
}

/* A blow whirls the mirror and leaves its back to the shrine; the slow turn rate afterwards is the
 * opening the player earned. */
static void step_facing(TransformComp *tr, VelocityComp *vel, const StatusComp *st, EnemyComp *en,
                        float to_shrine)
{
    if (st->knockback_t > 0.0f) {
        /* Below slam speed: the wind turns the flat disc instead of hurling it at a wall. */
        const float sp = hypotf(vel->vx, vel->vy);
        if (sp > MIRROR_BLOW_SPEED_CAP) {
            vel->vx *= MIRROR_BLOW_SPEED_CAP / sp;
            vel->vy *= MIRROR_BLOW_SPEED_CAP / sp;
        }
    }
    if (en->fire_cd <= 0.0f && st->knockback_t > 0.5f) {
        en->fire_cd = MIRROR_SPIN_S;
        en->target_y = wrap_angle(to_shrine + MIRROR_PI);
    }
    if (en->fire_cd > 0.0f) {
        en->fire_cd = decayed(en->fire_cd);
        const float u = en->fire_cd / MIRROR_SPIN_S;
        const float dir = en->ai_state >= 0 ? 1.0f : -1.0f;
        tr->facing = wrap_angle(en->target_y + dir * MIRROR_SPIN_TURNS_RAD * u * u);
        return;
    }
    if (st->stun_t > 0.0f) {
        return;
    }
    const float slow = st->ink_mark_t > 0.0f ? 0.66f : 1.0f;
    const float max_turn = MIRROR_TURN_RAD_S * slow * INK_FIXED_DT;
    const float diff = wrap_angle(to_shrine - tr->facing);
    tr->facing = wrap_angle(tr->facing + ink_clampf(diff, -max_turn, max_turn));
}

/* Patrols across the line between the shrine and a comrade further out, so returned shots have to
 * get past the glass instead of meeting it by chance. */
static void pick_patrol_side(const GameState *g, const TransformComp *tr, EnemyComp *en, float sx,
                             float sy, float r)
{
    const float own = atan2f(tr->y - sy, tr->x - sx);
    float best = 2.0f * MIRROR_PI;
    float best_diff = 0.0f;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId other = ecs_entity_at(&g->ecs, i);
        if (other.index == ECS_INVALID_INDEX || !game_enemy_is_targetable(g, other)) {
            continue;
        }
        const TransformComp *otr = game_transform(g, other);
        const EnemyComp *oen = game_enemy(g, other);
        if (otr == NULL || oen == NULL || oen->def_id == ENEMY_MIRROR ||
            hypotf(otr->x - sx, otr->y - sy) < r + 40.0f) {
            continue;
        }
        const float diff = wrap_angle(atan2f(otr->y - sy, otr->x - sx) - own);
        if (fabsf(diff) < best) {
            best = fabsf(diff);
            best_diff = diff;
        }
    }
    if (best <= MIRROR_PI && best > MIRROR_WARD_SLACK_RAD) {
        en->ai_state = best_diff >= 0.0f ? 1 : -1;
    }
}

void mirror_step(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    const StatusComp *st = game_status(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || st == NULL || en == NULL) {
        return;
    }
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float rx = tr->x - sx;
    const float ry = tr->y - sy;
    const float r = hypotf(rx, ry);
    const float out_x = r > 1e-6f ? rx / r : 1.0f;
    const float out_y = r > 1e-6f ? ry / r : 0.0f;

    update_fog(g, tr, en);
    en->windup = fmaxf(0.0f, en->windup - INK_FIXED_DT / MIRROR_FLASH_S);
    step_facing(tr, vel, st, en, atan2f(-out_y, -out_x));

    if (st->stun_t > 0.0f) {
        if (st->knockback_t <= 0.0f) {
            vel->vx *= 0.82f;
            vel->vy *= 0.82f;
        }
        return;
    }

    const float slow = st->ink_mark_t > 0.0f ? 0.66f : 1.0f;
    if (st->knockback_t <= 0.0f) {
        en->phase = (en->phase + 20) % 6283;
        if ((g->ticks + id.index) % MIRROR_WARD_PERIOD == 0u) {
            pick_patrol_side(g, tr, en, sx, sy, r);
        }
        en->target_x =
            fmaxf(MIRROR_ORBIT_MIN_PX, en->target_x - MIRROR_ORBIT_SHRINK_PX_S * INK_FIXED_DT);
        const float want_r = en->target_x + 14.0f * sinf((float)en->phase * 0.001f);
        const float pull = ink_clampf((want_r - r) * 0.02f, -1.6f, 1.6f);
        const float orbit = en->ai_state >= 0 ? 1.0f : -1.0f;
        const float dx = -out_y * orbit + out_x * pull;
        const float dy = out_x * orbit + out_y * pull;
        const float sp = MIRROR_ORBIT_SPEED * slow * enemy_endless_move_speed_mul(g);
        vel->vx += (dx * sp - vel->vx) * 4.0f * INK_FIXED_DT;
        vel->vy += (dy * sp - vel->vy) * 4.0f * INK_FIXED_DT;
    }

    float fu = 0.0f;
    float fv = 0.0f;
    fluid_sample(&g->fluid, tr->x, tr->y, &fu, &fv, NULL);
    vel->vx += fu * FLUID_CELL_PX * vel->fluid_coupling * INK_FIXED_DT;
    vel->vy += fv * FLUID_CELL_PX * vel->fluid_coupling * INK_FIXED_DT;
}

static bool flies_into_back(const TransformComp *tr, float vx, float vy)
{
    return tr != NULL && vx * cosf(tr->facing) + vy * sinf(tr->facing) > 0.0f;
}

float mirror_damage_mul(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky)
{
    const EnemyComp *en = game_enemy_mut(g, id);
    const bool shot = (dmg_flags & DMG_DEFLECTED) != 0u;
    const bool fogged = en != NULL && en->absorbed_ink > 0.0f;
    return shot && (fogged || flies_into_back(game_transform(g, id), kx, ky)) ? MIRROR_EXPOSED_MUL
                                                                              : 1.0f;
}

float mirror_homing_weight(const GameState *g, EntityId id, EntityId proj_id)
{
    if (glass_returns(g, id, proj_id)) {
        return 0.0f;
    }
    return MIRROR_EXPOSED_HOMING;
}

static void push_guard_event(GameState *g, float x, float y, float ox, float oy)
{
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_ENEMY_GUARD,
                                 .x = x,
                                 .y = y,
                                 .x2 = ox,
                                 .y2 = oy,
                                 .value = (int32_t)ENEMY_MIRROR,
                                 .flags = 0,
                             });
}

bool mirror_guard_proj(GameState *g, EntityId id, EntityId proj_id)
{
    const TransformComp *tr = game_transform(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    StatusComp *st = game_status_mut(g, id);
    TransformComp *ptr = game_transform_mut(g, proj_id);
    VelocityComp *pvel = game_velocity_mut(g, proj_id);
    ProjComp *proj = game_proj_mut(g, proj_id);
    if (tr == NULL || en == NULL || st == NULL || ptr == NULL || pvel == NULL || proj == NULL) {
        return false;
    }
    if (!glass_returns(g, id, proj_id)) {
        if (rally_count(proj) >= MIRROR_RALLY_BREAK && mirror_is_clear(en) &&
            on_glass_side(tr, ptr->x, ptr->y)) {
            en->absorbed_ink = MIRROR_FOG_S;
            st->stun_t = fmaxf(st->stun_t, MIRROR_CRACK_STUN_S);
        }
        return false;
    }

    const float ex = ptr->x - tr->x;
    const float ey = ptr->y - tr->y;
    const float ed = hypotf(ex, ey);
    const float ox = ex / ed;
    const float oy = ey / ed;
    float px = tr->x + ox * MIRROR_REFLECT_OUT_PX;
    float py = tr->y + oy * MIRROR_REFLECT_OUT_PX;
    if (fluid_is_solid(&g->fluid, px, py)) {
        px = ptr->x;
        py = ptr->y;
    }
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float hx = sx - px;
    const float hy = sy - py;
    const float hd = hypotf(hx, hy);
    const int32_t rally = rally_count(proj) + 1;
    const float speed =
        fminf(MIRROR_REFLECT_SPEED_CAP,
              (MIRROR_REFLECT_SPEED + MIRROR_REFLECT_SPEED_STEP * (float)(rally - 1)) *
                  g->internal.diff.proj_speed_mul);
    const float ux = hd > 1e-3f ? hx / hd : ox;
    const float uy = hd > 1e-3f ? hy / hd : oy;

    ptr->x = px;
    ptr->y = py;
    ptr->facing = atan2f(uy, ux);
    pvel->vx = ux * speed;
    pvel->vy = uy * speed;
    proj->deflected = false;
    proj->burning = false;
    proj->electrified = false;
    proj->accelerated = false;
    proj->just = false;
    proj->blessed = false;
    proj->fluid_pushed = false;
    proj->fluid_turn_rad = 0.0f;
    proj->pierce = 0;
    proj->bounces_left = -rally;
    proj->age = 0.0f;
    proj->auto_deflect_grace_t = MIRROR_REFLECT_GRACE_S;
    proj->preferred_target = (EntityId){ECS_INVALID_INDEX, 0};
    proj->hit_n = 0;
    proj->trail_n = 1;
    proj->trail[0] = (GameVec2){px, py};

    en->windup = 1.0f;
    en->shot_count = (en->shot_count + 1) % 60;
    push_guard_event(g, px, py, ox, oy);
    return true;
}
