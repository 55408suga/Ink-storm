#ifndef INK_GAME_ENEMY_DEFS_H
#define INK_GAME_ENEMY_DEFS_H

#include "game.h"

#include <stdint.h>

typedef struct {
    EnemyDefId id;
    int32_t base_hp;
    float radius;
    MassTier mass_tier;
    float fluid_coupling;
    int32_t score;
    int32_t orb_count;
    void (*spawn_fn)(GameState *g, EntityId id);
    void (*ai_step_fn)(GameState *g, EntityId id);
    /* Optional hooks, NULL when unused. They keep per-enemy rules out of the shared combat code. */
    /* Scales incoming damage before rounding; a result <= 0 cancels the hit entirely. */
    float (*damage_mul_fn)(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky);
    /* Runs after HP was reduced and the enemy survived. */
    void (*on_damaged_fn)(GameState *g, EntityId id, int32_t dealt, uint32_t dmg_flags, float kx,
                          float ky);
    /* Runs while the components are still readable, before the entity is queued for destruction. */
    void (*on_death_fn)(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky);
    /* Shrine contact; returns true when the hook applied the damage and the rebound itself. */
    bool (*on_shrine_contact_fn)(GameState *g, EntityId id);
    /* Hit a wall, pillar or border without dying. */
    void (*on_solid_fn)(GameState *g, EntityId id);
    /* A deflected shot is about to hit; returns true when the hook consumed or reflected it. */
    bool (*guard_proj_fn)(GameState *g, EntityId id, EntityId proj_id);
    /* The wave was cleared while this enemy was still alive; it dissolves without dying. */
    void (*on_purify_fn)(GameState *g, EntityId id);
} EnemyDef;

const EnemyDef *enemy_def_get(EnemyDefId id);
int32_t enemy_endless_loop_n(const GameState *g);
float enemy_endless_boss_cd_mul(const GameState *g);
float enemy_endless_attack_cd_mul(const GameState *g);
float enemy_endless_move_speed_mul(const GameState *g);
bool enemy_attack_is_charged(const EnemyComp *en, int32_t period);
void enemy_track_windup(EnemyComp *en, float windup_s, int32_t charge_shots);
void enemy_finish_attack(EnemyComp *en);
float enemy_charged_volley_step_rad(EnemyDefId def_id);
float enemy_volley_ray_angle(float base_ang, int32_t idx, int32_t count, float step_rad);
void enemy_on_solid_collision(GameState *g, EntityId id);
EntityId enemy_spawn(GameState *g, EnemyDefId def_id, float x, float y);
void enemy_apply_elite(GameState *g, EntityId id, uint32_t elite_flags);
void enemies_ai_step(GameState *g);

/* Per-enemy hooks implemented in their dedicated translation units. */
void archer_spawn(GameState *g, EntityId id);
void archer_step(GameState *g, EntityId id);

void lantern_fire_spawn(GameState *g, EntityId id);
void lantern_fire_step(GameState *g, EntityId id);

void lantern_storm_spawn(GameState *g, EntityId id);
void lantern_storm_step(GameState *g, EntityId id);

void umbrella_spawn(GameState *g, EntityId id);
void umbrella_step(GameState *g, EntityId id);

void kamaitachi_spawn(GameState *g, EntityId id);
void kamaitachi_step(GameState *g, EntityId id);

void stone_oni_spawn(GameState *g, EntityId id);
void stone_oni_step(GameState *g, EntityId id);
void stone_oni_on_solid_hit(EnemyComp *en);

void ink_leech_spawn(GameState *g, EntityId id);
void ink_leech_step(GameState *g, EntityId id);

void boss_tengu_spawn(GameState *g, EntityId id);
void boss_tengu_step(GameState *g, EntityId id);

void boss_nue_spawn(GameState *g, EntityId id);
void boss_nue_step(GameState *g, EntityId id);

void boss_ryu_spawn(GameState *g, EntityId id);
void boss_ryu_step(GameState *g, EntityId id);

void ofuda_fox_spawn(GameState *g, EntityId id);
void ofuda_fox_step(GameState *g, EntityId id);

void shadow_dasher_spawn(GameState *g, EntityId id);
void shadow_dasher_step(GameState *g, EntityId id);
void shadow_dasher_on_solid_hit(GameState *g, EnemyComp *en);

void iron_diver_spawn(GameState *g, EntityId id);
void iron_diver_step(GameState *g, EntityId id);
bool iron_diver_is_airborne(const EnemyComp *en);
float iron_diver_visual_lift_px(const EnemyComp *en);
bool iron_diver_is_armor_broken(const EnemyComp *en);
bool iron_diver_can_gale_parry(const EnemyComp *en);
bool iron_diver_shatter_armor(GameState *g, EntityId id, float stun_s);
void iron_diver_on_shrine_hit(EnemyComp *en);

/* EnemyComp.ai_state of the yokai below; render and audio read these. */
typedef enum { HITODAMA_LEAD = 0, HITODAMA_FOLLOW, HITODAMA_EMERGE } HitodamaState;
typedef enum { HOROKU_FRESH = 0, HOROKU_LIT, HOROKU_WET, HOROKU_CHAINED } HorokuState;
typedef enum { TANUKI_SNIFF = 0, TANUKI_DASH, TANUKI_DIZZY, TANUKI_VANISH } TanukiState;

#define HITODAMA_RIVER_MAX 16

void hitodama_spawn(GameState *g, EntityId id);
void hitodama_step(GameState *g, EntityId id);
bool hitodama_on_shrine_contact(GameState *g, EntityId id);
void hitodama_on_solid(GameState *g, EntityId id);
/* Pours count souls (capped at HITODAMA_RIVER_MAX) out of (x, y), one after another, heading along
 * dir before they curve toward the shrine; a zero dir heads straight for it. Returns how many were
 * spawned, 0 when the source is inside a solid. */
int32_t hitodama_spawn_river(GameState *g, float x, float y, float dir_x, float dir_y,
                             int32_t count);

void horoku_spawn(GameState *g, EntityId id);
void horoku_step(GameState *g, EntityId id);
float horoku_damage_mul(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky);
void horoku_on_damaged(GameState *g, EntityId id, int32_t dealt, uint32_t dmg_flags, float kx,
                       float ky);
void horoku_on_death(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky);
bool horoku_on_shrine_contact(GameState *g, EntityId id);

float horoku_blast_radius_px(const EnemyComp *en);

void tanuki_spawn(GameState *g, EntityId id);
void tanuki_step(GameState *g, EntityId id);
float tanuki_damage_mul(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky);
void tanuki_on_death(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky);
bool tanuki_on_shrine_contact(GameState *g, EntityId id);
void tanuki_on_solid(GameState *g, EntityId id);
void tanuki_on_purify(GameState *g, EntityId id);
bool tanuki_is_panicking(const EnemyComp *en);

void daruma_spawn(GameState *g, EntityId id);
void daruma_step(GameState *g, EntityId id);

void mirror_spawn(GameState *g, EntityId id);
void mirror_step(GameState *g, EntityId id);

void nurikabe_spawn(GameState *g, EntityId id);
void nurikabe_step(GameState *g, EntityId id);

#endif
