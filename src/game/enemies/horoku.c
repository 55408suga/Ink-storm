#include "combat/damage.h"
#include "core.h"
#include "enemies/enemy_defs.h"

#include <math.h>
#include <stddef.h>

#define HOROKU_FUSE_S 3.0f
#define HOROKU_RELIGHT_MIN_S 1.2f
#define HOROKU_LIGHT_DIST_PX 330.0f
#define HOROKU_LIGHT_DIST_MAX_PX 460.0f
#define HOROKU_MARCH_SPEED 90.0f
#define HOROKU_RUSH_SPEED 128.0f
#define HOROKU_KNOCK_FLOW_PX 115.0f

#define HOROKU_HEAT_FIRE 0.20f
#define HOROKU_HEAT_FULL_FIRE 0.55f
#define HOROKU_HEAT_BURN_ADD 2.0f

/* Only a pool it walks through puts the fuse out. The ink carried along by the stroke that flings
 * it does not count, or every bomb thrown into a crowd would arrive as a dud. */
#define HOROKU_SOAK_INK 0.45f
#define HOROKU_SOAK_S 0.25f
#define HOROKU_SOAK_FADE_S 0.60f
#define HOROKU_DRY_S 1.10f
#define HOROKU_DRY_HEAT_MUL 3.0f

#define HOROKU_BLAST_RADIUS_PX 110.0f
#define HOROKU_BLAST_ELITE_RADIUS_PX 140.0f
#define HOROKU_BLAST_DMG 60.0f
#define HOROKU_BLAST_ELITE_DMG 90.0f
#define HOROKU_BLAST_BOSS_MUL 0.5f
#define HOROKU_BLAST_KNOCK_PX 480.0f
#define HOROKU_BLAST_FLOW_PX 560.0f
#define HOROKU_BLAST_SHRINE_DMG 2

#define HOROKU_CHAIN_DELAY_S 0.10f
#define HOROKU_CHAIN_SPREAD_S 0.09f
#define HOROKU_CHAIN_STEP_S 0.05f
/* Full force would slam one bomb into the next and set both off on the same tick. */
#define HOROKU_CHAIN_KNOCK_MUL 0.3f

static void track_fuse(EnemyComp *en)
{
    en->windup = en->ai_state == HOROKU_CHAINED
                     ? 1.0f
                     : ink_clampf(1.0f - en->fire_cd / HOROKU_FUSE_S, 0.0f, 1.0f);
}

static void light_fuse(EnemyComp *en)
{
    if (en->ai_state == HOROKU_FRESH) {
        en->ai_state = HOROKU_LIT;
        en->fire_cd = HOROKU_FUSE_S;
    } else if (en->ai_state == HOROKU_WET) {
        /* The burnt length of rope stays burnt, but a relit bomb always warns before it goes. */
        en->ai_state = en->fire_cd < HOROKU_FUSE_S ? HOROKU_LIT : HOROKU_FRESH;
        en->fire_cd = fmaxf(en->fire_cd, HOROKU_RELIGHT_MIN_S);
        en->absorbed_ink = 0.0f;
    }
    track_fuse(en);
}

/* A nearby blast never sets this one off in place: the delay keeps a chain readable as a sequence
 * and breaks the blast -> death -> blast recursion. */
static void chain_fuse(EnemyComp *en, float delay_s)
{
    if (en->ai_state == HOROKU_CHAINED) {
        return;
    }
    en->ai_state = HOROKU_CHAINED;
    en->absorbed_ink = 0.0f;
    en->fire_cd = delay_s;
    track_fuse(en);
}

static float blast_mass_mul(const GameState *g, MassTier tier)
{
    switch (game_effective_mass_tier(g, tier)) {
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

static float blast_radius(bool elite)
{
    return elite ? HOROKU_BLAST_ELITE_RADIUS_PX : HOROKU_BLAST_RADIUS_PX;
}

float horoku_blast_radius_px(const EnemyComp *en)
{
    return en != NULL && en->def_id == ENEMY_HOROKU ? blast_radius(en->is_elite) : 0.0f;
}

static void blast(GameState *g, EntityId source, float x, float y, bool elite)
{
    const float radius = blast_radius(elite);
    const float dmg = elite ? HOROKU_BLAST_ELITE_DMG : HOROKU_BLAST_DMG;
    const PendingImpulse wave = {
        .x = x,
        .y = y,
        .rad_cells = GAME_PX_TO_CELLS(radius),
        .peak_speed = GAME_PX_TO_CELLS(HOROKU_BLAST_FLOW_PX),
    };
    if (g->pending_impulse_count < GAME_MAX_PENDING_IMPULSE) {
        g->pending_impulses[g->pending_impulse_count++] = wave;
    } else {
        fluid_add_radial_impulse(&g->fluid, wave.x, wave.y, wave.rad_cells, wave.peak_speed);
    }
    static const float k_blast_dye[FLUID_MAX_CHANNELS] = {0.30f, 0.95f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, x, y, 6.5f, 0.0f, 0.0f, k_blast_dye);
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BLAST,
                                 .x = x,
                                 .y = y,
                                 .value = (int32_t)radius,
                                 .flags = 0,
                             });

    int32_t chained = 0;
    int32_t struck = 0;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || id.index == source.index ||
            !game_enemy_is_targetable(g, id)) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        EnemyComp *en = game_enemy_mut(g, id);
        if (tr == NULL || en == NULL) {
            continue;
        }
        const float dx = tr->x - x;
        const float dy = tr->y - y;
        const float d = hypotf(dx, dy);
        if (d > radius) {
            continue;
        }
        const float nx = d > 1e-4f ? dx / d : 1.0f;
        const float ny = d > 1e-4f ? dy / d : 0.0f;
        VelocityComp *vel = game_velocity_mut(g, id);
        StatusComp *st = game_status_mut(g, id);
        const bool is_bomb = en->def_id == ENEMY_HOROKU;
        const float push = vel != NULL ? HOROKU_BLAST_KNOCK_PX * blast_mass_mul(g, vel->mass_tier) *
                                             (is_bomb ? HOROKU_CHAIN_KNOCK_MUL : 1.0f)
                                       : 0.0f;
        if (vel != NULL && st != NULL && push > 0.0f) {
            vel->vx += nx * push;
            vel->vy += ny * push;
            st->knockback_t = fmaxf(st->knockback_t, 1.0f);
        }
        if (is_bomb) {
            chain_fuse(en, HOROKU_CHAIN_DELAY_S + HOROKU_CHAIN_SPREAD_S * d / radius +
                               HOROKU_CHAIN_STEP_S * (float)chained);
            ++chained;
            continue;
        }
        const bool boss_like = game_is_boss_enemy(en->def_id) || game_is_boss_part(en->def_id);
        if (combat_apply_damage_f(g, id, boss_like ? dmg * HOROKU_BLAST_BOSS_MUL : dmg,
                                  DMG_FIRE | DMG_REACTION | DMG_SECONDARY,
                                  nx * HOROKU_BLAST_KNOCK_PX, ny * HOROKU_BLAST_KNOCK_PX) > 0) {
            ++struck;
        }
    }
    /* Shares the Thunderburst window: a freeze per link would stutter a whole chain. */
    if (struck > 0 && g->internal.thunderburst_hitstop_cd <= 0.0f) {
        g->hitstop_t = fmaxf(g->hitstop_t, 0.045f);
        g->internal.thunderburst_hitstop_cd = 0.55f;
    }
}

void horoku_spawn(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || en == NULL) {
        return;
    }
    en->phase = (int32_t)(ink_rng_f01(&g->rng) * 6283.0f);
    en->ai_state = HOROKU_FRESH;
    en->fire_cd = HOROKU_FUSE_S;
    en->absorbed_ink = 0.0f;
    en->windup = 0.0f;

    static const float k_spawn_dye[FLUID_MAX_CHANNELS] = {0.24f, 0.0f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 3.4f, 0.0f, 0.0f, k_spawn_dye);
}

static void step_soak(EnemyComp *en, float ink, float fire, bool airborne)
{
    if (en->ai_state == HOROKU_CHAINED || airborne) {
        return;
    }
    const bool heated = fire > HOROKU_HEAT_FIRE;
    if (ink > HOROKU_SOAK_INK && !heated) {
        en->absorbed_ink = fminf(1.0f, en->absorbed_ink + INK_FIXED_DT / HOROKU_SOAK_S);
        if (en->absorbed_ink >= 1.0f) {
            en->ai_state = HOROKU_WET;
        }
        return;
    }
    const float fade_s = en->ai_state == HOROKU_WET ? HOROKU_DRY_S : HOROKU_SOAK_FADE_S;
    en->absorbed_ink -= INK_FIXED_DT * (heated ? HOROKU_DRY_HEAT_MUL : 1.0f) / fade_s;
    if (en->absorbed_ink <= 1e-4f) {
        en->absorbed_ink = 0.0f;
        if (en->ai_state == HOROKU_WET) {
            light_fuse(en);
        }
    }
}

/* Returns true once the fuse has run out. The rope keeps burning through stun and knockback, so
 * pinning a lit bomb inside a crowd is a valid plan. */
static bool step_fuse(EnemyComp *en, float fire, float slow)
{
    if (en->ai_state == HOROKU_LIT) {
        const float heat = ink_clampf(
            (fire - HOROKU_HEAT_FIRE) / (HOROKU_HEAT_FULL_FIRE - HOROKU_HEAT_FIRE), 0.0f, 1.0f);
        en->fire_cd -= INK_FIXED_DT * slow * (1.0f + HOROKU_HEAT_BURN_ADD * heat);
    } else if (en->ai_state == HOROKU_CHAINED) {
        en->fire_cd -= INK_FIXED_DT;
    } else {
        return false;
    }
    track_fuse(en);
    return en->fire_cd <= 1e-4f;
}

void horoku_step(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    StatusComp *st = game_status_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || st == NULL || en == NULL) {
        return;
    }

    float fu = 0.0f;
    float fv = 0.0f;
    float dye[FLUID_MAX_CHANNELS] = {0};
    fluid_sample(&g->fluid, tr->x, tr->y, &fu, &fv, dye);
    const float fu_px = isfinite(fu) ? fu * FLUID_CELL_PX : 0.0f;
    const float fv_px = isfinite(fv) ? fv * FLUID_CELL_PX : 0.0f;
    const float ink = isfinite(dye[0]) ? dye[0] : 0.0f;
    const float fire =
        isfinite(dye[1]) && (en->elite_flags & ELITE_FIREPROOF) == 0u ? dye[1] : 0.0f;

    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float dx = sx - tr->x;
    const float dy = sy - tr->y;
    const float d = hypotf(dx, dy);
    const float dir_x = d > 1e-6f ? dx / d : 1.0f;
    const float dir_y = d > 1e-6f ? dy / d : 0.0f;
    const float slow = st->ink_mark_t > 0.0f ? 0.66f : 1.0f;
    const float speed_mul = enemy_endless_move_speed_mul(g);

    step_soak(en, ink, fire, st->knockback_t > 0.0f);
    if (en->ai_state == HOROKU_FRESH) {
        /* Faster endless bombs light farther out so the warning never drops below two seconds. */
        const float light_dist = fminf(HOROKU_LIGHT_DIST_MAX_PX, HOROKU_LIGHT_DIST_PX * speed_mul);
        if (d <= light_dist || fire > HOROKU_HEAT_FIRE || st->knockback_t > 0.0f) {
            light_fuse(en);
        }
    }
    if (step_fuse(en, fire, slow)) {
        (void)combat_apply_damage(g, id, 100000, DMG_FIRE | DMG_REACTION, vel->vx, vel->vy);
        return;
    }

    if (st->knockback_t <= 0.0f) {
        if (st->stun_t > 0.0f) {
            vel->vx *= 0.78f;
            vel->vy *= 0.78f;
        } else {
            const bool lit = en->ai_state == HOROKU_LIT || en->ai_state == HOROKU_CHAINED;
            en->phase = (en->phase + (lit ? 190 : 90)) % 6283;
            const float ph = (float)en->phase * 0.001f;
            const float stagger = 0.42f * sinf(ph);
            const float hop = 0.80f + 0.20f * fabsf(cosf(ph));
            const float speed =
                (lit ? HOROKU_RUSH_SPEED : HOROKU_MARCH_SPEED) * hop * slow * speed_mul;
            tr->facing = atan2f(dir_y, dir_x);
            vel->vx += ((dir_x - dir_y * stagger) * speed - vel->vx) * 4.0f * INK_FIXED_DT;
            vel->vy += ((dir_y + dir_x * stagger) * speed - vel->vy) * 4.0f * INK_FIXED_DT;
        }
    }

    vel->vx += fu_px * vel->fluid_coupling * INK_FIXED_DT;
    vel->vy += fv_px * vel->fluid_coupling * INK_FIXED_DT;
    if (vel->mass_tier == MASS_LIGHT && hypotf(fu_px, fv_px) > HOROKU_KNOCK_FLOW_PX &&
        st->knockback_t < 0.90f) {
        st->knockback_t = 0.90f;
    }
}

float horoku_damage_mul(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky)
{
    (void)kx;
    (void)ky;
    if ((dmg_flags & DMG_SECONDARY) == 0u) {
        return 1.0f;
    }
    EnemyComp *en = game_enemy_mut(g, id);
    if (en != NULL) {
        chain_fuse(en, HOROKU_CHAIN_DELAY_S);
    }
    return 0.0f;
}

void horoku_on_damaged(GameState *g, EntityId id, int32_t dealt, uint32_t dmg_flags, float kx,
                       float ky)
{
    (void)dealt;
    (void)kx;
    (void)ky;
    EnemyComp *en = game_enemy_mut(g, id);
    if (en != NULL && (en->ai_state == HOROKU_FRESH ||
                       (en->ai_state == HOROKU_WET && (dmg_flags & DMG_FIRE) != 0u))) {
        light_fuse(en);
    }
}

void horoku_on_death(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky)
{
    (void)dmg_flags;
    (void)kx;
    (void)ky;
    const TransformComp *tr = game_transform(g, id);
    HealthComp *hp = game_health_mut(g, id);
    const EnemyComp *en = game_enemy(g, id);
    if (tr == NULL || hp == NULL || en == NULL || en->ai_state == HOROKU_WET) {
        return;
    }
    /* Still alive while this hook runs: a hook of one of the blast's victims must not kill it
     * a second time. */
    hp->invuln_t = 1.0f;
    blast(g, id, tr->x, tr->y, en->is_elite);
}

bool horoku_on_shrine_contact(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    StatusComp *st = game_status_mut(g, id);
    const EnemyComp *en = game_enemy(g, id);
    if (tr == NULL || vel == NULL || st == NULL || en == NULL || g->shrine_count <= 0) {
        return false;
    }
    const float x = tr->x;
    const float y = tr->y;
    if (en->ai_state == HOROKU_WET) {
        const float dx = x - g->shrines[0].x;
        const float dy = y - g->shrines[0].y;
        const float d = hypotf(dx, dy);
        const float ox = d > 1e-6f ? dx / d : 1.0f;
        const float oy = d > 1e-6f ? dy / d : 0.0f;
        const float rest_r = g->shrines[0].hit_radius_contact + 6.0f;
        tr->x = g->shrines[0].x + ox * rest_r;
        tr->y = g->shrines[0].y + oy * rest_r;
        /* Thrown clear of the shrine, but below slam speed, so relighting still leaves a warning.
         */
        vel->vx = ox * 200.0f;
        vel->vy = oy * 200.0f;
        st->knockback_t = fmaxf(st->knockback_t, 0.55f);
        return true;
    }
    const bool elite = en->is_elite;
    combat_damage_shrine(g, x, y, HOROKU_BLAST_SHRINE_DMG);
    ecs_destroy(&g->ecs, id);
    blast(g, id, x, y, elite);
    return true;
}
