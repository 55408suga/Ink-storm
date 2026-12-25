#include "combat/damage.h"
#include "core.h"
#include "enemies/enemy_defs.h"

#include <math.h>
#include <stddef.h>

#define DARUMA_LAYERS 3
#define DARUMA_POP_CD_S 0.20f
#define DARUMA_DROP_S 0.24f
#define DARUMA_BLOW_MIN_PX 110.0f
#define DARUMA_IMPACT_MIN_PX 200.0f
#define DARUMA_RETREAT_S 1.2f
#define DARUMA_RETREAT_SPEED 55.0f
#define DARUMA_FACE_KNOCK_FLOW_PX 105.0f

#define LAYER_SPEED 560.0f
#define LAYER_LIFE_S 1.15f
#define LAYER_RADIUS 18.0f
#define LAYER_HIT_PX 36.0f
#define LAYER_BOSS_HIT_PX 56.0f
#define LAYER_HITS 2.0f
#define LAYER_DMG 60
#define LAYER_ELEM_DMG 20
#define LAYER_KNOCK 420.0f
#define LAYER_AIM_ASSIST_COS 0.9703f /* cos 14 deg */
#define LAYER_AIM_RANGE_PX 560.0f

/* Indexed by the layers left: the bare face is fast and fragile, a full stack slow and padded. */
static const float k_roll_speed[DARUMA_LAYERS + 1] = {118.0f, 66.0f, 56.0f, 48.0f};
static const float k_hit_mul[DARUMA_LAYERS + 1] = {1.5f, 0.75f, 0.60f, 0.50f};
static const float k_fire_mul[DARUMA_LAYERS + 1] = {1.5f, 0.80f, 0.65f, 0.55f};

int32_t daruma_layers_left(const EnemyComp *en)
{
    if (en == NULL || en->def_id != ENEMY_DARUMA || en->ai_state <= 0) {
        return 0;
    }
    return en->ai_state > DARUMA_LAYERS ? DARUMA_LAYERS : en->ai_state;
}

static void sync_body(const EnemyComp *en, VelocityComp *vel)
{
    if (daruma_layers_left(en) > 0) {
        vel->mass_tier = MASS_HEAVY;
        vel->fluid_coupling = 0.3f;
    } else {
        vel->mass_tier = (en->elite_flags & ELITE_RIGID) != 0u ? MASS_MEDIUM : MASS_LIGHT;
        vel->fluid_coupling = 3.0f;
    }
}

static float decayed(float t)
{
    const float next = t - INK_FIXED_DT;
    return next > 1e-4f ? next : 0.0f;
}

void daruma_spawn(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || en == NULL) {
        return;
    }
    en->phase = (int32_t)(ink_rng_f01(&g->rng) * 6283.0f);
    en->ai_state = DARUMA_LAYERS;
    sync_body(en, vel);

    static const float k_spawn_dye[FLUID_MAX_CHANNELS] = {0.50f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 4.0f, 0.0f, 0.0f, k_spawn_dye);
}

/* The blow decides the direction; within a narrow cone it leans onto the enemy already aimed at,
 * so a well-meant shot is not lost to a few degrees of cursor drift. */
static void assist_aim(const GameState *g, EntityId self, float x, float y, float *dx, float *dy)
{
    float best_cos = LAYER_AIM_ASSIST_COS;
    float best_x = *dx;
    float best_y = *dy;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId other = ecs_entity_at(&g->ecs, i);
        if (other.index == ECS_INVALID_INDEX || other.index == self.index ||
            !game_enemy_is_targetable(g, other)) {
            continue;
        }
        const TransformComp *otr = game_transform(g, other);
        if (otr == NULL) {
            continue;
        }
        const float ex = otr->x - x;
        const float ey = otr->y - y;
        const float d = hypotf(ex, ey);
        if (d < 1e-3f || d > LAYER_AIM_RANGE_PX) {
            continue;
        }
        const float c = (ex * *dx + ey * *dy) / d;
        if (c > best_cos) {
            best_cos = c;
            best_x = ex / d;
            best_y = ey / d;
        }
    }
    *dx = best_x;
    *dy = best_y;
}

static void fling_layer(GameState *g, EntityId owner, int32_t slot, float x, float y, float dx,
                        float dy)
{
    const EntityId id = game_spawn_entity(g, COMP_TRANSFORM | COMP_VELOCITY | COMP_GIMMICK);
    if (id.index == ECS_INVALID_INDEX) {
        return;
    }
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    GimmickComp *gim = game_gimmick_mut(g, id);
    if (tr == NULL || vel == NULL || gim == NULL) {
        return;
    }
    tr->x = x;
    tr->y = y;
    tr->radius = LAYER_RADIUS;
    tr->facing = atan2f(dy, dx);
    vel->vx = dx * LAYER_SPEED;
    vel->vy = dy * LAYER_SPEED;
    gim->kind = (int32_t)GIMMICK_DARUMA_LAYER;
    gim->elem_kind = (int32_t)GIMMICK_ELEM_NONE;
    gim->timer = LAYER_LIFE_S;
    gim->param_a = (float)slot;
    gim->param_b = LAYER_HITS;
    gim->owner_id = owner;
}

static void pop_layer(GameState *g, EntityId id, float dx, float dy)
{
    const TransformComp *tr = game_transform(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || en == NULL || daruma_layers_left(en) <= 0) {
        return;
    }
    const float x = tr->x;
    const float y = tr->y;
    const float blow_x = dx;
    const float blow_y = dy;
    assist_aim(g, id, x, y, &dx, &dy);
    en->ai_state = daruma_layers_left(en) - 1;
    en->fire_cd = DARUMA_POP_CD_S;
    en->windup = 1.0f;
    en->shot_count = (en->shot_count + 1) % 60;
    sync_body(en, vel);
    const int32_t left = en->ai_state;

    static const float k_pop_dye[FLUID_MAX_CHANNELS] = {0.45f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, x, y, 4.2f, blow_x * 26.0f, blow_y * 26.0f, k_pop_dye);
    if (g->hitstop_t < 0.03f) {
        g->hitstop_t = 0.03f;
    }
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_LAYER_POP,
                                 .x = x,
                                 .y = y,
                                 .x2 = dx,
                                 .y2 = dy,
                                 .value = left,
                                 .flags = 0,
                             });
    fling_layer(g, id, left, x, y, dx, dy);
}

/* Any knockback source counts as a blow. The velocity remembered from the last step isolates the
 * push itself, so the layer leaves along the player's aim and not along the roll. */
static void absorb_blow(GameState *g, EntityId id, VelocityComp *vel, StatusComp *st,
                        const EnemyComp *en)
{
    const float bx = vel->vx - en->target_x;
    const float by = vel->vy - en->target_y;
    const float blow = hypotf(bx, by);
    st->knockback_t = 0.0f;
    vel->vx = en->target_x * 0.4f;
    vel->vy = en->target_y * 0.4f;
    if (blow >= DARUMA_BLOW_MIN_PX && en->fire_cd <= 0.0f) {
        pop_layer(g, id, bx / blow, by / blow);
    }
}

static void step_roll(GameState *g, TransformComp *tr, VelocityComp *vel, StatusComp *st,
                      EnemyComp *en)
{
    const int32_t layers = daruma_layers_left(en);
    const float slow = st->ink_mark_t > 0.0f ? 0.66f : 1.0f;
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float dx = sx - tr->x;
    const float dy = sy - tr->y;
    const float d = hypotf(dx, dy);
    const float dir_x = d > 1e-6f ? dx / d : 1.0f;
    const float dir_y = d > 1e-6f ? dy / d : 0.0f;
    const float speed_mul = slow * enemy_endless_move_speed_mul(g);

    if (st->knockback_t <= 0.0f) {
        tr->facing = atan2f(dir_y, dir_x);
        const bool retreating = en->absorbed_ink > 0.0f;
        const float sp = (retreating ? -DARUMA_RETREAT_SPEED : k_roll_speed[layers]) * speed_mul;
        const float grip = (layers > 0 ? 4.0f : 3.0f) * INK_FIXED_DT;
        vel->vx += (dir_x * sp - vel->vx) * grip;
        vel->vy += (dir_y * sp - vel->vy) * grip;
        en->phase = (en->phase + (int32_t)(hypotf(vel->vx, vel->vy) * 0.7f)) % 6283;
    }

    float fu = 0.0f;
    float fv = 0.0f;
    fluid_sample(&g->fluid, tr->x, tr->y, &fu, &fv, NULL);
    const float fu_px = fu * FLUID_CELL_PX;
    const float fv_px = fv * FLUID_CELL_PX;
    vel->vx += fu_px * vel->fluid_coupling * INK_FIXED_DT;
    vel->vy += fv_px * vel->fluid_coupling * INK_FIXED_DT;
    if (vel->mass_tier == MASS_LIGHT && hypotf(fu_px, fv_px) > DARUMA_FACE_KNOCK_FLOW_PX &&
        st->knockback_t < 0.90f) {
        st->knockback_t = 0.90f;
    }
}

void daruma_step(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    StatusComp *st = game_status_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || st == NULL || en == NULL) {
        return;
    }
    en->fire_cd = decayed(en->fire_cd);
    en->absorbed_ink = decayed(en->absorbed_ink);
    en->windup = fmaxf(0.0f, en->windup - INK_FIXED_DT / DARUMA_DROP_S);
    sync_body(en, vel);

    if (daruma_layers_left(en) > 0 && st->knockback_t > 0.0f) {
        absorb_blow(g, id, vel, st, en);
    }
    if (st->stun_t > 0.0f) {
        if (st->knockback_t <= 0.0f) {
            vel->vx *= 0.85f;
            vel->vy *= 0.85f;
        }
    } else {
        step_roll(g, tr, vel, st, en);
    }
    en->target_x = vel->vx;
    en->target_y = vel->vy;
}

float daruma_damage_mul(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky)
{
    (void)kx;
    (void)ky;
    const int32_t layers = daruma_layers_left(game_enemy_mut(g, id));
    return (dmg_flags & DMG_FIRE) != 0u ? k_fire_mul[layers] : k_hit_mul[layers];
}

void daruma_on_damaged(GameState *g, EntityId id, int32_t dealt, uint32_t dmg_flags, float kx,
                       float ky)
{
    (void)dealt;
    const TransformComp *tr = game_transform(g, id);
    const EnemyComp *en = game_enemy(g, id);
    if (tr == NULL || daruma_layers_left(en) <= 0) {
        return;
    }
    const float k = hypotf(kx, ky);
    /* A body thrown into the daruma arrives as plain physical damage carrying its flight speed. */
    const bool hard_blow = k > 1e-3f && ((dmg_flags & DMG_SLAM) != 0u ||
                                         (dmg_flags == DMG_PHYSICAL && k >= DARUMA_IMPACT_MIN_PX));
    if (hard_blow) {
        if (en->fire_cd <= 0.0f) {
            pop_layer(g, id, kx / k, ky / k);
        }
    } else if (k > 1e-3f && (dmg_flags & DMG_DEFLECTED) != 0u && (dmg_flags & DMG_FIRE) == 0u) {
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_ENEMY_GUARD,
                                     .x = tr->x - kx / k * tr->radius,
                                     .y = tr->y - ky / k * tr->radius,
                                     .x2 = -kx / k,
                                     .y2 = -ky / k,
                                     .value = (int32_t)ENEMY_DARUMA,
                                     .flags = 0,
                                 });
    }
}

bool daruma_on_shrine_contact(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || en == NULL || g->shrine_count <= 0) {
        return false;
    }
    combat_damage_shrine(g, tr->x, tr->y, daruma_layers_left(en) > 0 ? 2 : 1);
    const float dx = tr->x - g->shrines[0].x;
    const float dy = tr->y - g->shrines[0].y;
    const float d = hypotf(dx, dy);
    const float out_x = d > 1e-6f ? dx / d : 1.0f;
    const float out_y = d > 1e-6f ? dy / d : 0.0f;
    const float edge = g->shrines[0].hit_radius_contact + 4.0f;
    const float rebound = daruma_layers_left(en) > 0 ? 70.0f : 240.0f;
    tr->x = g->shrines[0].x + out_x * edge;
    tr->y = g->shrines[0].y + out_y * edge;
    vel->vx = out_x * rebound;
    vel->vy = out_y * rebound;
    en->absorbed_ink = daruma_layers_left(en) > 0 ? DARUMA_RETREAT_S : 0.0f;
    en->target_x = vel->vx;
    en->target_y = vel->vy;
    return true;
}

static float layer_knock_mul(const GameState *g, const VelocityComp *vel, const EnemyComp *en)
{
    /* A stacked daruma answers the hit by losing a layer of its own, never by being carried. */
    if (vel == NULL || daruma_layers_left(en) > 0) {
        return 0.0f;
    }
    switch (game_effective_mass_tier(g, vel->mass_tier)) {
    case MASS_LIGHT:
        return 1.0f;
    case MASS_MEDIUM:
        return 0.75f;
    case MASS_HEAVY:
        return 0.55f;
    default:
        return 0.0f;
    }
}

static bool layer_touches(const GameState *g, EntityId other, float x, float y)
{
    const TransformComp *otr = game_transform(g, other);
    const EnemyComp *oen = game_enemy(g, other);
    if (otr == NULL || oen == NULL) {
        return false;
    }
    if (oen->def_id == ENEMY_NURIKABE) {
        return nurikabe_shot_touches(g, other, x, y);
    }
    const float r = game_is_boss_enemy(oen->def_id) ? LAYER_BOSS_HIT_PX : LAYER_HIT_PX;
    const float ex = otr->x - x;
    const float ey = (otr->y - iron_diver_visual_lift_px(oen)) - y;
    return ex * ex + ey * ey < r * r;
}

static void layer_strike(GameState *g, EntityId other, GimmickElemKind elem, float vx, float vy)
{
    const TransformComp *otr = game_transform(g, other);
    const EnemyComp *oen = game_enemy(g, other);
    VelocityComp *ovel = game_velocity_mut(g, other);
    StatusComp *ost = game_status_mut(g, other);
    const float sp = hypotf(vx, vy);
    if (otr == NULL || oen == NULL || sp < 1e-3f) {
        return;
    }
    const float ux = vx / sp;
    const float uy = vy / sp;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_SLAM,
                                 .x = otr->x - ux * 16.0f,
                                 .y = otr->y - uy * 16.0f,
                                 .x2 = ux,
                                 .y2 = uy,
                                 .value = (int32_t)ENEMY_DARUMA,
                                 .flags = EVF_SLAM_ENEMY,
                             });
    if (g->hitstop_t < 0.04f) {
        g->hitstop_t = 0.04f;
    }
    const float knock = layer_knock_mul(g, ovel, oen);
    if (knock > 0.0f && ovel != NULL && ost != NULL) {
        ovel->vx += ux * LAYER_KNOCK * knock;
        ovel->vy += uy * LAYER_KNOCK * knock;
        if (ost->knockback_t < 0.90f) {
            ost->knockback_t = 0.90f;
        }
    }
    (void)combat_apply_damage(g, other, LAYER_DMG, DMG_PHYSICAL | DMG_SLAM, vx, vy);
    if (elem != GIMMICK_ELEM_NONE && ecs_is_alive(&g->ecs, other)) {
        (void)combat_apply_damage(
            g, other, LAYER_ELEM_DMG,
            (elem == GIMMICK_ELEM_FIRE ? DMG_FIRE : DMG_STORM) | DMG_SECONDARY, 0.0f, 0.0f);
    }
}

static void layer_shatter(GameState *g, EntityId id, float x, float y)
{
    static const float k_splinter_dye[FLUID_MAX_CHANNELS] = {0.40f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, x, y, 3.4f, 0.0f, 0.0f, k_splinter_dye);
    ecs_destroy(&g->ecs, id);
}

/* The layer reaches wider than a gate post is thick, so touching alone would strike foes through
 * it. The nurikabe is itself the wall. */
static bool wall_shields(const GameState *g, EntityId other, const TransformComp *from)
{
    const EnemyComp *en = game_enemy(g, other);
    const TransformComp *to = game_transform(g, other);
    return en != NULL && to != NULL && en->def_id != ENEMY_NURIKABE &&
           fluid_trace_solid_segment(&g->fluid, from->x, from->y, to->x, to->y).hit;
}

static EntityId find_layer_hit(const GameState *g, EntityId skip, const TransformComp *from,
                               float x, float y)
{
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId other = ecs_entity_at(&g->ecs, i);
        if (other.index == ECS_INVALID_INDEX ||
            (other.index == skip.index && other.gen == skip.gen) ||
            !game_enemy_is_targetable(g, other)) {
            continue;
        }
        const HealthComp *ohp = game_health(g, other);
        if (ohp != NULL && ohp->invuln_t <= 0.0f && layer_touches(g, other, x, y) &&
            !wall_shields(g, other, from)) {
            return other;
        }
    }
    return (EntityId){ECS_INVALID_INDEX, 0};
}

static void layer_wake(GameState *g, const TransformComp *tr, const VelocityComp *vel,
                       GimmickComp *gim)
{
    float dye[FLUID_MAX_CHANNELS] = {0};
    float fu = 0.0f;
    float fv = 0.0f;
    fluid_sample(&g->fluid, tr->x, tr->y, &fu, &fv, dye);
    if (gim->elem_kind == (int32_t)GIMMICK_ELEM_NONE) {
        if (isfinite(dye[1]) && dye[1] > 0.36f) {
            gim->elem_kind = (int32_t)GIMMICK_ELEM_FIRE;
        } else if (isfinite(dye[2]) && dye[2] > 0.25f) {
            gim->elem_kind = (int32_t)GIMMICK_ELEM_STORM;
        }
    }
    const float wake[FLUID_MAX_CHANNELS] = {
        0.20f,
        gim->elem_kind == (int32_t)GIMMICK_ELEM_FIRE ? 0.45f : 0.0f,
        gim->elem_kind == (int32_t)GIMMICK_ELEM_STORM ? 0.45f : 0.0f,
        0.0f,
    };
    fluid_splat(&g->fluid, tr->x, tr->y, 2.8f, vel->vx * 0.02f, vel->vy * 0.02f, wake);
}

static void step_flung_layer(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    GimmickComp *gim = game_gimmick_mut(g, id);
    if (tr == NULL || vel == NULL || gim == NULL) {
        return;
    }
    gim->timer -= INK_FIXED_DT;
    if (gim->timer <= 1e-4f) {
        layer_shatter(g, id, tr->x, tr->y);
        return;
    }
    const float end_x = tr->x + vel->vx * INK_FIXED_DT;
    const float end_y = tr->y + vel->vy * INK_FIXED_DT;
    const EntityId hit = find_layer_hit(g, gim->owner_id, tr, end_x, end_y);
    if (hit.index != ECS_INVALID_INDEX) {
        const EnemyComp *hen = game_enemy(g, hit);
        const bool stops = hen != NULL && hen->def_id == ENEMY_NURIKABE;
        layer_strike(g, hit, (GimmickElemKind)gim->elem_kind, vel->vx, vel->vy);
        gim->param_b -= 1.0f;
        gim->owner_id = hit;
        if (stops || gim->param_b < 0.5f) {
            layer_shatter(g, id, end_x, end_y);
            return;
        }
        vel->vx *= 0.85f;
        vel->vy *= 0.85f;
    }
    const FluidRayHit ray = fluid_trace_solid_segment(&g->fluid, tr->x, tr->y, end_x, end_y);
    if (ray.hit || end_x < 24.0f || end_x > (float)INK_SCREEN_W - 24.0f || end_y < 24.0f ||
        end_y > (float)INK_SCREEN_H - 24.0f) {
        layer_shatter(g, id, tr->x, tr->y);
        return;
    }
    tr->x = end_x;
    tr->y = end_y;
    tr->facing = atan2f(vel->vy, vel->vx);
    layer_wake(g, tr, vel, gim);
}

void daruma_step_flung_layers(GameState *g)
{
    if (g == NULL) {
        return;
    }
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            continue;
        }
        const GimmickComp *gim = game_gimmick(g, id);
        if (gim != NULL && gim->kind == (int32_t)GIMMICK_DARUMA_LAYER) {
            step_flung_layer(g, id);
        }
    }
}
