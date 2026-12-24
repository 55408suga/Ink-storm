#include "combat/damage.h"
#include "core.h"
#include "enemies/enemy_defs.h"

#include <math.h>
#include <stddef.h>

#define SOUL_SPEED 88.0f
#define SOUL_SPACING_PX 24.0f
#define SOUL_EMERGE_FADE_S 0.30f
#define SOUL_WEAVE_RAD 1.05f
#define SOUL_WEAVE_RATE 1.75f
#define SOUL_WEAVE_FAR_PX 260.0f
#define SOUL_WEAVE_NEAR_PX 90.0f
#define SOUL_TURN_RATE 2.6f
#define SOUL_CRUMB_REACHED_PX 7.0f
#define SOUL_TRAIL_LOST_PX 120.0f
#define SOUL_LINK_BREAK_PX 280.0f

/* Below this a current only carries the soul away; above it an inked gust blows the flame out. The
 * ink condition keeps the shrine's own hit swirl and the mountain wind from scoring free kills. */
#define SOUL_SNUFF_FLOW_PX 230.0f
#define SOUL_SNUFF_INK 0.30f
#define SOUL_SNUFF_KNOCK_PX 230.0f

/* One bite quiets every soul on the field for this long: a whole river pouring in costs two or
 * three HP. Stretching the shrine's own invulnerability instead would shield it from other foes. */
#define SOUL_BITE_REST_S 2.6f

/* shot_count holds the soul ahead: slot index in the low bits, generation above it. */
#define SOUL_LINK_NONE (-1)
#define SOUL_LINK_INDEX_BITS 9
#define SOUL_LINK_GEN_MASK UINT32_C(0x1FFFFF)
_Static_assert(ECS_MAX_ENTITIES <= (1 << SOUL_LINK_INDEX_BITS), "soul link index must fit");

static int32_t soul_link(EntityId id)
{
    return (int32_t)(((id.gen & SOUL_LINK_GEN_MASK) << SOUL_LINK_INDEX_BITS) | id.index);
}

static EntityId soul_ahead(const GameState *g, const EnemyComp *en)
{
    const EntityId none = {ECS_INVALID_INDEX, 0};
    if (en->shot_count < 0) {
        return none;
    }
    const uint32_t link = (uint32_t)en->shot_count;
    const EntityId id =
        ecs_entity_at(&g->ecs, link & ((UINT32_C(1) << SOUL_LINK_INDEX_BITS) - UINT32_C(1)));
    if (id.index == ECS_INVALID_INDEX ||
        (id.gen & SOUL_LINK_GEN_MASK) != (link >> SOUL_LINK_INDEX_BITS)) {
        return none;
    }
    const TransformComp *tr = game_transform(g, id);
    const EnemyComp *ahead = game_enemy(g, id);
    return tr != NULL && !tr->dissolving && ahead != NULL && ahead->def_id == ENEMY_HITODAMA ? id
                                                                                             : none;
}

static float wrap_angle(float a)
{
    static const float k_pi = 3.14159265f;
    static const float k_two_pi = 6.2831853f;
    while (a > k_pi) {
        a -= k_two_pi;
    }
    while (a < -k_pi) {
        a += k_two_pi;
    }
    return a;
}

void hitodama_spawn(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    HealthComp *hp = game_health_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || hp == NULL || en == NULL) {
        return;
    }
    /* Endless HP scaling would otherwise lift a soul above a single burn tick. */
    hp->max_hp = 1;
    hp->hp = 1;
    en->elite_flags |= ENEMY_FLAG_NO_QUOTA;
    en->ai_state = HITODAMA_LEAD;
    en->phase = (int32_t)(ink_rng_f01(&g->rng) * 6283.0f);
    en->shot_count = SOUL_LINK_NONE;
    en->windup = 1.0f;
    en->target_x = tr->x;
    en->target_y = tr->y;
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    tr->facing = atan2f(sy - tr->y, sx - tr->x);
}

int32_t hitodama_spawn_river(GameState *g, float x, float y, float dir_x, float dir_y,
                             int32_t count)
{
    if (g == NULL || count <= 0 || !isfinite(x) || !isfinite(y) || !isfinite(dir_x) ||
        !isfinite(dir_y)) {
        return 0;
    }
    const float ox = ink_clampf(x, 54.0f, (float)INK_SCREEN_W - 54.0f);
    const float oy = ink_clampf(y, 84.0f, (float)INK_SCREEN_H - 60.0f);
    if (fluid_is_solid(&g->fluid, ox, oy)) {
        return 0;
    }
    const int32_t total = count > HITODAMA_RIVER_MAX ? HITODAMA_RIVER_MAX : count;
    const bool has_dir = hypotf(dir_x, dir_y) > 1e-6f;

    EntityId ahead = {ECS_INVALID_INDEX, 0};
    int32_t shared_phase = 0;
    int32_t spawned = 0;
    for (int32_t i = 0; i < total; ++i) {
        const EntityId id = enemy_spawn(g, ENEMY_HITODAMA, ox, oy);
        TransformComp *tr = game_transform_mut(g, id);
        EnemyComp *en = game_enemy_mut(g, id);
        if (tr == NULL || en == NULL) {
            break;
        }
        if (has_dir) {
            tr->facing = atan2f(dir_y, dir_x);
        }
        if (i == 0) {
            shared_phase = en->phase;
        } else {
            /* Every soul weaves with the leader's phase from the moment it emerges, so a follower
             * that is promoted later continues the same curve instead of snapping to a new one. */
            en->phase = shared_phase;
            en->shot_count = soul_link(ahead);
            en->ai_state = HITODAMA_EMERGE;
            en->windup = 0.0f;
            en->fire_cd =
                (float)i * SOUL_SPACING_PX / (SOUL_SPEED * enemy_endless_move_speed_mul(g));
        }
        ahead = id;
        ++spawned;
    }
    if (spawned > 0) {
        static const float k_source_dye[FLUID_MAX_CHANNELS] = {0.40f, 0.0f, 0.0f, 0.0f};
        fluid_splat(&g->fluid, ox, oy, 4.0f, 0.0f, 0.0f, k_source_dye);
    }
    return spawned;
}

/* Souls still queued at the source cannot be hit, or one stroke there would erase the river. */
static bool step_emerge(const GameState *g, TransformComp *tr, VelocityComp *vel, HealthComp *hp,
                        EnemyComp *en)
{
    tr->x = en->target_x;
    tr->y = en->target_y;
    vel->vx = 0.0f;
    vel->vy = 0.0f;
    en->fire_cd -= INK_FIXED_DT;
    en->windup = ink_clampf(1.0f - en->fire_cd / SOUL_EMERGE_FADE_S, 0.0f, 1.0f);
    if (en->fire_cd > 1e-4f) {
        hp->invuln_t = 2.0f * INK_FIXED_DT;
        return false;
    }
    en->fire_cd = 0.0f;
    en->windup = 1.0f;
    hp->invuln_t = 0.0f;
    const EntityId ahead = soul_ahead(g, en);
    const TransformComp *atr = game_transform(g, ahead);
    en->ai_state = atr != NULL ? HITODAMA_FOLLOW : HITODAMA_LEAD;
    if (atr != NULL) {
        en->target_x = atr->x;
        en->target_y = atr->y;
    }
    return true;
}

static void steer(VelocityComp *vel, float dir_x, float dir_y, float speed)
{
    vel->vx += (dir_x * speed - vel->vx) * 6.0f * INK_FIXED_DT;
    vel->vy += (dir_y * speed - vel->vy) * 6.0f * INK_FIXED_DT;
}

static void step_lead(const GameState *g, TransformComp *tr, VelocityComp *vel, const EnemyComp *en,
                      float speed, float slow)
{
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float dx = sx - tr->x;
    const float dy = sy - tr->y;
    const float weave =
        ink_clampf((hypotf(dx, dy) - SOUL_WEAVE_NEAR_PX) / (SOUL_WEAVE_FAR_PX - SOUL_WEAVE_NEAR_PX),
                   0.0f, 1.0f);
    const float want = atan2f(dy, dx) + SOUL_WEAVE_RAD * weave * sinf((float)en->phase * 0.001f);
    const float max_turn = SOUL_TURN_RATE * slow * INK_FIXED_DT;
    tr->facing =
        wrap_angle(tr->facing + ink_clampf(wrap_angle(want - tr->facing), -max_turn, max_turn));
    steer(vel, cosf(tr->facing), sinf(tr->facing), speed);
}

/* The breadcrumb is where the soul ahead stood when the last one was reached, so the line traces
 * the leader's curve instead of cutting its corners. */
static void step_follow(TransformComp *tr, VelocityComp *vel, EnemyComp *en,
                        const TransformComp *ahead, float speed)
{
    const float gap = hypotf(ahead->x - tr->x, ahead->y - tr->y);
    if (gap > SOUL_TRAIL_LOST_PX ||
        hypotf(en->target_x - tr->x, en->target_y - tr->y) < SOUL_CRUMB_REACHED_PX) {
        en->target_x = ahead->x;
        en->target_y = ahead->y;
    }
    const float dx = en->target_x - tr->x;
    const float dy = en->target_y - tr->y;
    const float d = hypotf(dx, dy);
    if (d > 1e-4f) {
        tr->facing = atan2f(dy, dx);
    }
    steer(vel, cosf(tr->facing), sinf(tr->facing),
          speed * ink_clampf(gap / SOUL_SPACING_PX, 0.25f, 1.9f));
}

void hitodama_step(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    HealthComp *hp = game_health_mut(g, id);
    const StatusComp *st = game_status(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || hp == NULL || st == NULL || en == NULL) {
        return;
    }
    if (en->ai_state == HITODAMA_EMERGE && !step_emerge(g, tr, vel, hp, en)) {
        return;
    }
    en->fire_cd = fmaxf(0.0f, en->fire_cd - INK_FIXED_DT);

    float fu = 0.0f;
    float fv = 0.0f;
    float dye[FLUID_MAX_CHANNELS] = {0};
    fluid_sample(&g->fluid, tr->x, tr->y, &fu, &fv, dye);
    const float fu_px = isfinite(fu) ? fu * FLUID_CELL_PX : 0.0f;
    const float fv_px = isfinite(fv) ? fv * FLUID_CELL_PX : 0.0f;
    const bool gusted = hypotf(fu_px, fv_px) > SOUL_SNUFF_FLOW_PX && dye[0] > SOUL_SNUFF_INK;
    const bool flung = st->knockback_t > 0.0f && hypotf(vel->vx, vel->vy) > SOUL_SNUFF_KNOCK_PX;
    if (gusted || flung) {
        const float kx = flung ? vel->vx : fu_px;
        const float ky = flung ? vel->vy : fv_px;
        (void)combat_apply_damage(g, id, hp->max_hp * 4, DMG_PHYSICAL, kx, ky);
        return;
    }

    const float slow = st->ink_mark_t > 0.0f ? 0.66f : 1.0f;
    if (st->stun_t > 0.0f) {
        vel->vx *= 0.80f;
        vel->vy *= 0.80f;
    } else if (st->knockback_t <= 0.0f) {
        const float speed = SOUL_SPEED * slow * enemy_endless_move_speed_mul(g);
        en->phase =
            (en->phase + (int32_t)(1000.0f * SOUL_WEAVE_RATE * INK_FIXED_DT * slow + 0.5f)) % 6283;
        const TransformComp *ahead =
            en->ai_state == HITODAMA_FOLLOW ? game_transform(g, soul_ahead(g, en)) : NULL;
        if (ahead != NULL && hypotf(ahead->x - tr->x, ahead->y - tr->y) <= SOUL_LINK_BREAK_PX) {
            step_follow(tr, vel, en, ahead, speed);
        } else {
            en->ai_state = HITODAMA_LEAD;
            en->shot_count = SOUL_LINK_NONE;
            step_lead(g, tr, vel, en, speed, slow);
        }
    }
    vel->vx += fu_px * vel->fluid_coupling * INK_FIXED_DT;
    vel->vy += fv_px * vel->fluid_coupling * INK_FIXED_DT;
}

static void quiet_all_souls(GameState *g)
{
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        EnemyComp *en = game_enemy_mut(g, ecs_entity_at(&g->ecs, i));
        if (en != NULL && en->def_id == ENEMY_HITODAMA && en->ai_state != HITODAMA_EMERGE) {
            en->fire_cd = SOUL_BITE_REST_S;
        }
    }
}

bool hitodama_on_shrine_contact(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    const EnemyComp *en = game_enemy(g, id);
    if (tr == NULL || en == NULL || g->shrine_count <= 0) {
        return false;
    }
    if (en->fire_cd <= 0.0f && game_shrine_can_be_hit(g)) {
        combat_damage_shrine(g, tr->x, tr->y, 1);
        quiet_all_souls(g);
    } else {
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_PURIFY,
                                     .x = tr->x,
                                     .y = tr->y,
                                     .x2 = g->shrines[0].x,
                                     .y2 = g->shrines[0].y,
                                     .value = (int32_t)ENEMY_HITODAMA,
                                     .flags = 0,
                                 });
    }
    ecs_destroy(&g->ecs, id);
    return true;
}

void hitodama_on_solid(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    const VelocityComp *vel = game_velocity(g, id);
    if (tr != NULL && vel != NULL && hypotf(vel->vx, vel->vy) > 1.0f) {
        tr->facing = atan2f(vel->vy, vel->vx);
    }
}
