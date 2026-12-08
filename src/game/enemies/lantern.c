#include "core.h"
#include "enemies/enemy_defs.h"
#include "enemies/projectiles.h"

#include <math.h>
#include <stddef.h>

#define LANTERN_WINDUP_S 0.35f
#define LANTERN_CHARGED_WINDUP_S 0.60f
#define LANTERN_VOLLEY_PERIOD 3
#define LANTERN_VOLLEY_SHOTS 3
#define LANTERN_VOLLEY_SPEED_MUL 1.12f

static bool lantern_volley_unlocked(const GameState *g, const EnemyComp *en)
{
    return en->is_elite || g->run.act_index >= 1;
}

static void fire_orb_fan(GameState *g, ProjKind kind, float x, float y, float base_ang,
                         int32_t count, float step_rad, float speed)
{
    for (int32_t k = 0; k < count; ++k) {
        const float ang = enemy_volley_ray_angle(base_ang, k, count, step_rad);
        (void)projectiles_spawn_dir(g, kind, x, y, cosf(ang), sinf(ang), speed);
    }
}

static void lantern_patrol_step(GameState *g, EntityId id, ProjKind proj_kind, float proj_speed)
{
    TransformComp *tr = game_transform_mut(g, id);
    const StatusComp *st = game_status(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || st == NULL || en == NULL || st->stun_t > 0.0f) {
        return;
    }

    const float slow = st->ink_mark_t > 0.0f ? 0.66f : 1.0f;
    const float ph = (float)en->phase * 0.001f;
    en->phase = (en->phase + 24) % 6283;

    float next_x = tr->x;
    float next_y = tr->y;
    if (tr->x < 120.0f || tr->x > (float)INK_SCREEN_W - 120.0f) {
        next_y = ink_clampf(tr->y + sinf(ph) * 32.0f * slow * INK_FIXED_DT, 108.0f,
                            (float)INK_SCREEN_H - 96.0f);
    } else {
        next_x = ink_clampf(tr->x + cosf(ph) * 40.0f * slow * INK_FIXED_DT, 165.0f,
                            (float)INK_SCREEN_W - 165.0f);
    }
    if (!fluid_is_solid(&g->fluid, next_x, next_y)) {
        tr->x = next_x;
        tr->y = next_y;
    }

    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    tr->facing = atan2f(sy - tr->y, sx - tr->x);

    const bool charged =
        lantern_volley_unlocked(g, en) && enemy_attack_is_charged(en, LANTERN_VOLLEY_PERIOD);
    en->fire_cd -= INK_FIXED_DT * slow;
    if (en->fire_cd <= 0.0f) {
        const float base_ang = atan2f(sy - tr->y, sx - tr->x);
        if (charged) {
            const float step = enemy_charged_volley_step_rad(en->def_id);
            fire_orb_fan(g, proj_kind, tr->x, tr->y, base_ang, LANTERN_VOLLEY_SHOTS, step,
                         proj_speed * LANTERN_VOLLEY_SPEED_MUL);
        } else if (en->is_elite && enemy_endless_loop_n(g) >= 2) {
            fire_orb_fan(g, proj_kind, tr->x, tr->y, base_ang, 2, 0.28f, proj_speed);
        } else {
            (void)projectiles_spawn_dir(g, proj_kind, tr->x, tr->y, sx - tr->x, sy - tr->y,
                                        proj_speed);
        }
        enemy_finish_attack(en);
        const bool next_charged =
            lantern_volley_unlocked(g, en) && enemy_attack_is_charged(en, LANTERN_VOLLEY_PERIOD);
        const float min_cd = next_charged ? LANTERN_CHARGED_WINDUP_S + 0.05f : 0.45f;
        en->fire_cd =
            fmaxf(min_cd, (1.55f + 0.70f * ink_rng_f01(&g->rng)) * enemy_endless_attack_cd_mul(g));
    } else {
        enemy_track_windup(en, charged ? LANTERN_CHARGED_WINDUP_S : LANTERN_WINDUP_S,
                           charged ? LANTERN_VOLLEY_SHOTS : 0);
    }
}

void lantern_fire_spawn(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || en == NULL) {
        return;
    }
    en->phase = (int32_t)(ink_rng_f01(&g->rng) * 6283.0f);
    en->fire_cd =
        fmaxf(0.42f, (0.55f + 0.80f * ink_rng_f01(&g->rng)) * enemy_endless_attack_cd_mul(g));
    en->windup = 0.0f;

    static const float k_spawn_dye[FLUID_MAX_CHANNELS] = {0.42f, 0.30f, 0.0f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 3.6f, 0.0f, 0.0f, k_spawn_dye);
}

void lantern_fire_step(GameState *g, EntityId id)
{
    lantern_patrol_step(g, id, PROJ_FIREBALL, 195.0f);
}

void lantern_storm_spawn(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || en == NULL) {
        return;
    }
    en->phase = (int32_t)(ink_rng_f01(&g->rng) * 6283.0f);
    en->fire_cd =
        fmaxf(0.42f, (0.55f + 0.80f * ink_rng_f01(&g->rng)) * enemy_endless_attack_cd_mul(g));
    en->windup = 0.0f;

    static const float k_spawn_dye[FLUID_MAX_CHANNELS] = {0.42f, 0.0f, 0.35f, 0.0f};
    fluid_splat(&g->fluid, tr->x, tr->y, 3.6f, 0.0f, 0.0f, k_spawn_dye);
}

void lantern_storm_step(GameState *g, EntityId id)
{
    lantern_patrol_step(g, id, PROJ_STORM_ORB, 210.0f);
}
