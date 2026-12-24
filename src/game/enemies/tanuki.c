#include "combat/damage.h"
#include "core.h"
#include "enemies/enemy_defs.h"

#include <math.h>
#include <stddef.h>

#define TANUKI_LIFE_TICKS (9 * INK_TICK_HZ)
#define TANUKI_PANIC_TICKS (5 * INK_TICK_HZ / 2)
#define TANUKI_VANISH_TICKS (6 * INK_TICK_HZ / 10)

#define TANUKI_SNIFF_S 0.72f
#define TANUKI_SNIFF_PANIC_S 0.40f
#define TANUKI_READY_S 0.34f
#define TANUKI_DASH_SPEED 390.0f
#define TANUKI_PANIC_SPEED_MUL 1.15f
#define TANUKI_SPEED_CAP 520.0f
#define TANUKI_DIZZY_S 1.5f
#define TANUKI_ARRIVE_S 0.6f

#define TANUKI_DODGE_PX 125.0f
#define TANUKI_DODGE_WARY_PX 95.0f
#define TANUKI_DODGE_CD_S 1.15f
#define TANUKI_DODGE_RUN_PX 230.0f

#define TANUKI_ORB_SCENT_PX 380.0f
#define TANUKI_ORB_GRAB_PX 14.0f
#define TANUKI_FAT_RADIUS_PX 1.5f
#define TANUKI_FAT_MAX_RADIUS_PX 14.0f
#define TANUKI_FAT_SLOW 0.04f
#define TANUKI_FAT_MIN_SPEED 0.68f

/* It digs its heels in. A stroke herds it but never reaches slam speed, so scribbling after it does
 * not pay; a gale does, provided the wall is close behind it. */
#define TANUKI_SLAM_SPEED 215.0f
#define TANUKI_FLOW_SPEED_CAP 190.0f
#define TANUKI_BRACE_RATE 2.6f
#define TANUKI_KNOCK_FLOW_PX 130.0f

#define TANUKI_GUARDED_MUL 0.5f
/* An ember brush keeps whatever it chases burning, so full burn ticks would reward scribbling. */
#define TANUKI_BURN_MUL 0.15f
#define TANUKI_DAZED_MUL 2.0f

#define TANUKI_CRYSTALS 12
#define TANUKI_ORBS_BASE 7
#define TANUKI_ORBS_MAX 28

/* It rests out in the open; only a hurried dodge takes it near a wall. */
#define TANUKI_REST_MARGIN_X 230.0f
#define TANUKI_REST_MARGIN_TOP 240.0f
#define TANUKI_REST_MARGIN_BOTTOM 225.0f
#define TANUKI_FLEE_MARGIN_X 92.0f
#define TANUKI_FLEE_MARGIN_TOP 122.0f
#define TANUKI_FLEE_MARGIN_BOTTOM 98.0f

static void push_treasure(GameState *g, float x, float y, TreasureEvent what)
{
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_TREASURE,
                                 .x = x,
                                 .y = y,
                                 .value = (int32_t)what,
                                 .flags = 0,
                             });
}

bool tanuki_is_panicking(const EnemyComp *en)
{
    return en != NULL && en->def_id == ENEMY_TANUKI && en->phase <= TANUKI_PANIC_TICKS;
}

static bool is_dazed(const EnemyComp *en, const StatusComp *st)
{
    return en->ai_state == TANUKI_DIZZY || st->stun_t > 0.0f;
}

static float point_segment_dist(float px, float py, float ax, float ay, float bx, float by)
{
    const float abx = bx - ax;
    const float aby = by - ay;
    const float len2 = abx * abx + aby * aby;
    const float t =
        len2 > 1e-6f ? ink_clampf(((px - ax) * abx + (py - ay) * aby) / len2, 0.0f, 1.0f) : 0.0f;
    return hypotf(px - (ax + abx * t), py - (ay + aby * t));
}

static bool route_is_open(const GameState *g, float x0, float y0, float x1, float y1)
{
    if (fluid_is_solid(&g->fluid, x1, y1) ||
        fluid_trace_solid_segment(&g->fluid, x0, y0, x1, y1).hit) {
        return false;
    }
    return g->shrine_count <= 0 ||
           point_segment_dist(g->shrines[0].x, g->shrines[0].y, x0, y0, x1, y1) >
               g->shrines[0].hit_radius_contact + 26.0f;
}

static bool nearest_orb(const GameState *g, float x, float y, float *ox, float *oy)
{
    float best_d2 = TANUKI_ORB_SCENT_PX * TANUKI_ORB_SCENT_PX;
    bool found = false;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, id, COMP_INK_ORB)) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        if (tr == NULL) {
            continue;
        }
        const float dx = tr->x - x;
        const float dy = tr->y - y;
        const float d2 = dx * dx + dy * dy;
        if (d2 < best_d2 && route_is_open(g, x, y, tr->x, tr->y)) {
            best_d2 = d2;
            *ox = tr->x;
            *oy = tr->y;
            found = true;
        }
    }
    return found;
}

/* Loose orbs win over safety, which is what makes them usable as bait. */
static void choose_spot(GameState *g, const TransformComp *tr, EnemyComp *en)
{
    float best_x = 0.0f;
    float best_y = 0.0f;
    float best_score = -1.0f;
    for (int i = 0; i < 8; ++i) {
        const float ang = ink_rng_f01(&g->rng) * 6.2831853f;
        const float run = 190.0f + 170.0f * ink_rng_f01(&g->rng);
        const float x = ink_clampf(tr->x + cosf(ang) * run, TANUKI_REST_MARGIN_X,
                                   (float)INK_SCREEN_W - TANUKI_REST_MARGIN_X);
        const float y = ink_clampf(tr->y + sinf(ang) * run, TANUKI_REST_MARGIN_TOP,
                                   (float)INK_SCREEN_H - TANUKI_REST_MARGIN_BOTTOM);
        if (hypotf(x - tr->x, y - tr->y) < 110.0f || !route_is_open(g, tr->x, tr->y, x, y)) {
            continue;
        }
        const float score = fminf(420.0f, hypotf(x - g->player.cursor_x, y - g->player.cursor_y));
        if (score > best_score) {
            best_score = score;
            best_x = x;
            best_y = y;
        }
    }
    float orb_x = 0.0f;
    float orb_y = 0.0f;
    if (nearest_orb(g, tr->x, tr->y, &orb_x, &orb_y)) {
        best_x = orb_x;
        best_y = orb_y;
        best_score = 0.0f;
    }
    if (best_score < 0.0f) {
        best_x = ink_clampf((float)INK_SCREEN_W - tr->x, TANUKI_REST_MARGIN_X,
                            (float)INK_SCREEN_W - TANUKI_REST_MARGIN_X);
        best_y = ink_clampf(tr->y, TANUKI_REST_MARGIN_TOP,
                            (float)INK_SCREEN_H - TANUKI_REST_MARGIN_BOTTOM);
    }
    en->target_x = best_x;
    en->target_y = best_y;
}

static void begin_sniff(GameState *g, const TransformComp *tr, EnemyComp *en)
{
    en->ai_state = TANUKI_SNIFF;
    en->fire_cd = tanuki_is_panicking(en) ? TANUKI_SNIFF_PANIC_S : TANUKI_SNIFF_S;
    en->windup = 0.0f;
    choose_spot(g, tr, en);
}

static float dash_speed(const GameState *g, const EnemyComp *en, float slow)
{
    const float fat = fmaxf(TANUKI_FAT_MIN_SPEED, 1.0f - TANUKI_FAT_SLOW * (float)en->shot_count);
    const float panic = tanuki_is_panicking(en) ? TANUKI_PANIC_SPEED_MUL : 1.0f;
    return fminf(TANUKI_SPEED_CAP,
                 TANUKI_DASH_SPEED * fat * panic * enemy_endless_move_speed_mul(g)) *
           slow;
}

static void begin_dash(const GameState *g, TransformComp *tr, EnemyComp *en, float slow)
{
    const float dx = en->target_x - tr->x;
    const float dy = en->target_y - tr->y;
    en->ai_state = TANUKI_DASH;
    en->windup = 0.0f;
    en->fire_cd = hypotf(dx, dy) / dash_speed(g, en, slow) + 0.25f;
    tr->facing = atan2f(dy, dx);
}

void tanuki_spawn(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    HealthComp *hp = game_health_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || hp == NULL || en == NULL) {
        return;
    }
    en->elite_flags |= ENEMY_FLAG_NO_QUOTA;
    en->phase = TANUKI_LIFE_TICKS;
    en->absorbed_ink = 0.0f;
    /* Waves drop it right beside a wall; without this the first shove would already be a slam. */
    hp->invuln_t = TANUKI_ARRIVE_S;
    choose_spot(g, tr, en);
    begin_dash(g, tr, en, 1.0f);

    static const float k_spawn_dye[FLUID_MAX_CHANNELS] = {0.24f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 4.4f, 0.0f, 0.0f, k_spawn_dye);
    push_treasure(g, tr->x, tr->y, TREASURE_EV_APPEAR);
}

static void steal_orbs(GameState *g, TransformComp *tr, EnemyComp *en)
{
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, id, COMP_INK_ORB)) {
            continue;
        }
        const TransformComp *otr = game_transform(g, id);
        if (otr == NULL ||
            hypotf(otr->x - tr->x, otr->y - tr->y) > tr->radius + TANUKI_ORB_GRAB_PX) {
            continue;
        }
        ecs_destroy(&g->ecs, id);
        ++en->shot_count;
    }
    const EnemyDef *def = enemy_def_get(ENEMY_TANUKI);
    tr->radius =
        def->radius + fminf(TANUKI_FAT_MAX_RADIUS_PX, TANUKI_FAT_RADIUS_PX * (float)en->shot_count);
}

static const ActiveCyclone *cyclone_around(const GameState *g, float x, float y)
{
    for (int32_t i = 0; i < GAME_MAX_ACTIVE_CYCLONES; ++i) {
        const ActiveCyclone *ac = &g->internal.cyclones[i];
        if (ac->active && hypotf(x - ac->x, y - ac->y) <= ac->rad_cells * FLUID_CELL_PX) {
            return ac;
        }
    }
    return NULL;
}

/* Jumps away from a brush that comes too close, then needs a moment before it can do so again: the
 * first stroke is a feint, the second one lands. */
static bool try_dodge(GameState *g, TransformComp *tr, EnemyComp *en, float slow)
{
    if (en->absorbed_ink > 0.0f) {
        return false;
    }
    const float dx = tr->x - g->player.cursor_x;
    const float dy = tr->y - g->player.cursor_y;
    const float d = hypotf(dx, dy);
    if (d > (g->internal.stroke_active ? TANUKI_DODGE_PX : TANUKI_DODGE_WARY_PX)) {
        return false;
    }
    const float away = d > 1e-4f ? atan2f(dy, dx) : tr->facing;
    const float side = ink_rng_f01(&g->rng) < 0.5f ? -1.0f : 1.0f;
    const float jitter = 0.35f + 0.55f * ink_rng_f01(&g->rng);
    for (int k = 0; k < 2; ++k) {
        const float ang = away + (k == 0 ? side : -side) * jitter;
        en->target_x = ink_clampf(tr->x + cosf(ang) * TANUKI_DODGE_RUN_PX, TANUKI_FLEE_MARGIN_X,
                                  (float)INK_SCREEN_W - TANUKI_FLEE_MARGIN_X);
        en->target_y = ink_clampf(tr->y + sinf(ang) * TANUKI_DODGE_RUN_PX, TANUKI_FLEE_MARGIN_TOP,
                                  (float)INK_SCREEN_H - TANUKI_FLEE_MARGIN_BOTTOM);
        if (route_is_open(g, tr->x, tr->y, en->target_x, en->target_y)) {
            break;
        }
    }
    en->absorbed_ink = TANUKI_DODGE_CD_S;
    begin_dash(g, tr, en, slow);
    return true;
}

/* The timer waits while it is dazed or flying at slam speed, so it never vanishes out of the
 * player's hands. Strokes stay below that speed and cannot hold it forever. */
static bool step_life(GameState *g, EntityId id, const TransformComp *tr, EnemyComp *en, bool held)
{
    if (!held || en->phase > TANUKI_VANISH_TICKS) {
        --en->phase;
    }
    if (en->phase > 0) {
        if (!held && en->phase <= TANUKI_VANISH_TICKS && en->ai_state != TANUKI_VANISH) {
            en->ai_state = TANUKI_VANISH;
            en->fire_cd = 0.0f;
        }
        return false;
    }
    if (g->run.stats.treasure_escaped < META_MAX_COUNTERS) {
        ++g->run.stats.treasure_escaped;
    }
    push_treasure(g, tr->x, tr->y, TREASURE_EV_ESCAPED);
    static const float k_smoke_dye[FLUID_MAX_CHANNELS] = {0.70f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 5.0f, 0.0f, 0.0f, k_smoke_dye);
    ecs_destroy(&g->ecs, id);
    return true;
}

static void step_free(GameState *g, TransformComp *tr, VelocityComp *vel, EnemyComp *en, float slow)
{
    const float dx = en->target_x - tr->x;
    const float dy = en->target_y - tr->y;
    const float d = hypotf(dx, dy);
    switch (en->ai_state) {
    case TANUKI_DASH: {
        en->fire_cd -= INK_FIXED_DT;
        if (d < 20.0f || en->fire_cd <= 0.0f) {
            begin_sniff(g, tr, en);
            break;
        }
        const float sp = dash_speed(g, en, slow);
        tr->facing = atan2f(dy, dx);
        vel->vx += (dx / d * sp - vel->vx) * 11.0f * INK_FIXED_DT;
        vel->vy += (dy / d * sp - vel->vy) * 11.0f * INK_FIXED_DT;
        break;
    }
    case TANUKI_VANISH:
        en->windup = ink_clampf(1.0f - (float)en->phase / (float)TANUKI_VANISH_TICKS, 0.0f, 1.0f);
        vel->vx *= 0.80f;
        vel->vy *= 0.80f;
        break;
    default:
        vel->vx *= 0.82f;
        vel->vy *= 0.82f;
        if (d > 1e-4f) {
            tr->facing = atan2f(dy, dx);
        }
        if (try_dodge(g, tr, en, slow)) {
            break;
        }
        en->fire_cd -= INK_FIXED_DT * slow;
        en->windup = ink_clampf(1.0f - en->fire_cd / TANUKI_READY_S, 0.0f, 1.0f);
        if (en->fire_cd <= 0.0f) {
            begin_dash(g, tr, en, slow);
        }
        break;
    }
}

void tanuki_step(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    StatusComp *st = game_status_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || st == NULL || en == NULL) {
        return;
    }

    const ActiveCyclone *vortex = cyclone_around(g, tr->x, tr->y);
    if (vortex != NULL) {
        en->ai_state = TANUKI_DIZZY;
        en->fire_cd = TANUKI_DIZZY_S;
        en->windup = 0.0f;
    }
    const bool flung = st->knockback_t > 0.0f && hypotf(vel->vx, vel->vy) > TANUKI_SLAM_SPEED;
    if (step_life(g, id, tr, en, is_dazed(en, st) || flung)) {
        return;
    }
    en->absorbed_ink = fmaxf(0.0f, en->absorbed_ink - INK_FIXED_DT);

    const float slow = st->ink_mark_t > 0.0f ? 0.66f : 1.0f;
    if (en->ai_state == TANUKI_DIZZY) {
        en->fire_cd -= INK_FIXED_DT;
        if (en->fire_cd <= 0.0f) {
            begin_sniff(g, tr, en);
        }
    }
    if (is_dazed(en, st)) {
        if (vortex != NULL && st->knockback_t <= 0.0f) {
            vel->vx += ((vortex->x - tr->x) * 4.0f - vel->vx) * 5.0f * INK_FIXED_DT;
            vel->vy += ((vortex->y - tr->y) * 4.0f - vel->vy) * 5.0f * INK_FIXED_DT;
        } else if (st->knockback_t <= 0.0f) {
            vel->vx *= 0.85f;
            vel->vy *= 0.85f;
        }
    } else {
        steal_orbs(g, tr, en);
        if (st->knockback_t > 0.0f) {
            const float keep = 1.0f - TANUKI_BRACE_RATE * INK_FIXED_DT;
            vel->vx *= keep;
            vel->vy *= keep;
        } else {
            step_free(g, tr, vel, en, slow);
        }
    }

    float fu = 0.0f;
    float fv = 0.0f;
    fluid_sample(&g->fluid, tr->x, tr->y, &fu, &fv, NULL);
    const float fu_px = isfinite(fu) ? fu * FLUID_CELL_PX : 0.0f;
    const float fv_px = isfinite(fv) ? fv * FLUID_CELL_PX : 0.0f;
    const float before = hypotf(vel->vx, vel->vy);
    vel->vx += fu_px * vel->fluid_coupling * INK_FIXED_DT;
    vel->vy += fv_px * vel->fluid_coupling * INK_FIXED_DT;
    const float after = hypotf(vel->vx, vel->vy);
    const float cap = fmaxf(before, TANUKI_FLOW_SPEED_CAP);
    if (!is_dazed(en, st) && after > cap) {
        vel->vx *= cap / after;
        vel->vy *= cap / after;
    }
    if (vortex == NULL && hypotf(fu_px, fv_px) > TANUKI_KNOCK_FLOW_PX && st->knockback_t < 0.60f) {
        st->knockback_t = 0.60f;
    }
}

float tanuki_damage_mul(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky)
{
    (void)kx;
    (void)ky;
    const EnemyComp *en = game_enemy_mut(g, id);
    const StatusComp *st = game_status(g, id);
    if (en != NULL && st != NULL && is_dazed(en, st)) {
        return TANUKI_DAZED_MUL;
    }
    if (dmg_flags == (DMG_FIRE | DMG_REACTION)) {
        return TANUKI_BURN_MUL;
    }
    return (dmg_flags & DMG_SLAM) != 0u ? 1.0f : TANUKI_GUARDED_MUL;
}

void tanuki_on_death(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky)
{
    (void)dmg_flags;
    (void)kx;
    (void)ky;
    const TransformComp *tr = game_transform(g, id);
    const EnemyComp *en = game_enemy(g, id);
    if (tr == NULL || en == NULL) {
        return;
    }
    g->run.bonus_crystals = g->run.bonus_crystals <= META_MAX_COUNTERS - TANUKI_CRYSTALS
                                ? g->run.bonus_crystals + TANUKI_CRYSTALS
                                : META_MAX_COUNTERS;
    if (g->run.stats.treasure_caught < META_MAX_COUNTERS) {
        ++g->run.stats.treasure_caught;
    }
    push_treasure(g, tr->x, tr->y, TREASURE_EV_CAUGHT);

    const int32_t repaid = en->shot_count + (en->shot_count + 1) / 2;
    const int32_t orbs =
        repaid + TANUKI_ORBS_BASE > TANUKI_ORBS_MAX ? TANUKI_ORBS_MAX : repaid + TANUKI_ORBS_BASE;
    for (int32_t k = 0; k < orbs; ++k) {
        VelocityComp *ovel = game_velocity_mut(g, combat_spawn_orb(g, tr->x, tr->y));
        if (ovel != NULL) {
            const float ang = 6.2831853f * (float)k / (float)orbs;
            const float sp = 170.0f + 260.0f * ink_rng_f01(&g->rng);
            ovel->vx = cosf(ang) * sp;
            ovel->vy = sinf(ang) * sp;
        }
    }
    if (g->hitstop_t < 0.08f) {
        g->hitstop_t = 0.08f;
    }
}

bool tanuki_on_shrine_contact(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    if (tr == NULL || vel == NULL || g->shrine_count <= 0) {
        return false;
    }
    const float dx = tr->x - g->shrines[0].x;
    const float dy = tr->y - g->shrines[0].y;
    const float d = hypotf(dx, dy);
    const float ox = d > 1e-6f ? dx / d : 1.0f;
    const float oy = d > 1e-6f ? dy / d : 0.0f;
    const float rest_r = g->shrines[0].hit_radius_contact + 4.0f;
    tr->x = g->shrines[0].x + ox * rest_r;
    tr->y = g->shrines[0].y + oy * rest_r;
    vel->vx = ox * 220.0f;
    vel->vy = oy * 220.0f;
    return true;
}

void tanuki_on_solid(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    const StatusComp *st = game_status(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr != NULL && st != NULL && en != NULL && en->ai_state == TANUKI_DASH &&
        st->knockback_t <= 0.0f) {
        begin_sniff(g, tr, en);
    }
}

void tanuki_on_purify(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    if (tr == NULL) {
        return;
    }
    if (g->run.stats.treasure_escaped < META_MAX_COUNTERS) {
        ++g->run.stats.treasure_escaped;
    }
    push_treasure(g, tr->x, tr->y, TREASURE_EV_ESCAPED);
}
