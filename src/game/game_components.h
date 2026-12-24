#ifndef INK_GAME_COMPONENTS_H
#define INK_GAME_COMPONENTS_H

#include "ecs.h"
#include "game_ids.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PROJ_TRAIL_LEN 20
#define PROJ_MAX_HIT_IDS 6

#define COMP_TRANSFORM (UINT64_C(1) << 0)
#define COMP_VELOCITY (UINT64_C(1) << 1)
#define COMP_HEALTH (UINT64_C(1) << 2)
#define COMP_STATUS (UINT64_C(1) << 3)
#define COMP_ENEMY (UINT64_C(1) << 4)
#define COMP_BOSS (UINT64_C(1) << 5)
#define COMP_PROJ (UINT64_C(1) << 6)
#define COMP_INK_ORB (UINT64_C(1) << 7)
#define COMP_GIMMICK (UINT64_C(1) << 8)
#define COMP_ALL_MASK                                                                              \
    (COMP_TRANSFORM | COMP_VELOCITY | COMP_HEALTH | COMP_STATUS | COMP_ENEMY | COMP_BOSS |         \
     COMP_PROJ | COMP_INK_ORB | COMP_GIMMICK)

typedef struct {
    float x, y, radius, facing;
    bool dissolving;
    float dissolve_t;
} TransformComp;

typedef struct {
    float vx, vy;
    MassTier mass_tier;
    float drag, fluid_coupling;
} VelocityComp;

typedef struct {
    int32_t hp, max_hp;
    float flash_t, invuln_t;
} HealthComp;

typedef struct {
    float ink_mark_t, burn_acc, charge_t, knockback_t, stun_t, barrier_t;
    /* > 0 shortly after the player's stroke passed over; pause before the next rusher parry pays */
    float brush_touch_t, parry_cd;
} StatusComp;

typedef struct {
    EnemyDefId def_id;
    bool is_elite;
    uint32_t elite_flags;
    int32_t phase;
    float fire_cd;
    int32_t ai_state;
    float absorbed_ink;
    float windup;
    int32_t shot_count;
    int32_t charge_shots;
    float target_x, target_y;
} EnemyComp;

typedef struct {
    int32_t pattern;
    float pattern_timer;
    int32_t phase_idx;
    float gale_dx, gale_dy, gale_t;
    int32_t part_id;
    EntityId parent_id;
    int32_t telegraph_pattern;
    float telegraph;
    /* Stagger accumulation (0..threshold) and idle timer before decay */
    float stagger;
    float stagger_idle_t;
    /* Active Break duration (> 0), post-break guard cooldown, and BossBreakKind */
    float break_t;
    float break_guard_t;
    int32_t break_kind;
    /* Tengu queued volley countdown and pattern after gust */
    float volley_t;
    int32_t volley_pattern;
    /* Nue grounded window length and lightning-link extension granted this stop */
    float window_total;
    float window_bonus;
    /* Per-boss telegraph cue latch so dual bosses do not overwrite each other's cue state */
    int32_t cue_latch;
} BossComp;

typedef struct {
    ProjKind kind;
    bool deflected, burning, electrified, accelerated;
    /* 見切り deflection / passed through a torii gate after being deflected */
    bool just, blessed;
    /* > 0 shortly after the player's stroke passed over the shot */
    float brush_touch_t;
    /* Damage scale of a shot turned by a 円相; 0 for any other shot */
    float seal_power;
    bool fluid_pushed;
    float fluid_turn_rad;
    int32_t pierce, bounces_left;
    float age;
    float auto_deflect_grace_t;
    EntityId preferred_target;
    GameVec2 trail[PROJ_TRAIL_LEN];
    int32_t trail_n;
    EntityId hit_ids[PROJ_MAX_HIT_IDS];
    int32_t hit_n;
} ProjComp;

typedef struct {
    int32_t value;
    float age;
} InkOrbComp;

typedef struct {
    int32_t kind, elem_kind;
    float timer, param_a, param_b;
    EntityId owner_id;
} GimmickComp;

static inline float gimmick_kamaitachi_spin_dir(const GimmickComp *gim)
{
    return (gim != NULL && gim->param_a > 0.0f) ? 1.0f : -1.0f;
}

typedef struct {
    TransformComp transform[ECS_MAX_ENTITIES];
    VelocityComp velocity[ECS_MAX_ENTITIES];
    HealthComp health[ECS_MAX_ENTITIES];
    StatusComp status[ECS_MAX_ENTITIES];
    EnemyComp enemy[ECS_MAX_ENTITIES];
    BossComp boss[ECS_MAX_ENTITIES];
    ProjComp proj[ECS_MAX_ENTITIES];
    InkOrbComp orb[ECS_MAX_ENTITIES];
    GimmickComp gimmick[ECS_MAX_ENTITIES];
} GameComponents;

#endif
