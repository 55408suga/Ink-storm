#ifndef INK_GAME_H
#define INK_GAME_H

#include "ecs.h"
#include "fluid.h"
#include "game_components.h"
#include "game_events.h"
#include "game_ids.h"
#include "game_internal.h"
#include "meta.h"

#include <stdbool.h>
#include <stdint.h>

#define GAME_MAX_SHRINES 4
#define GAME_MAX_EVENTS 128
#define GAME_MAX_REWARD_CHOICES 3
#define GAME_MAX_OWNED_UPGRADES 32
#define GAME_MAX_OWNED_RELICS 16
#define GAME_MAX_PENDING_IMPULSE 8
#define GAME_MAIN_ACT_COUNT 3
#define GAME_BOSS_WAVE_INDEX 3
#define GAME_OUGI_RECIPE_LEVEL 2
#define GAME_ENSO_PATH_CAP 128
#define GAME_JUST_RING_PX 128.0f

typedef enum {
    RUN_PHASE_PLAYING = 0,
    RUN_PHASE_WAVE_AFTERMATH,
    RUN_PHASE_REWARD,
    RUN_PHASE_ACT_TRANSITION,
    RUN_PHASE_SHRINE_BREAK,
    RUN_PHASE_VICTORY,
    RUN_PHASE_GAME_OVER
} RunPhase;

typedef struct {
    float x, y;
    float hit_radius_proj;
    float hit_radius_contact;
    int32_t hp, max_hp;
    float invuln_t;
} ShrineState;

#define GAME_BASE_INK_MAX 150.0f

typedef struct {
    float ink, ink_max;
    bool dry;
    bool painting;
    float stroke_speed;
    float idle_t;
    float cyclone_cd, cyclone_cd_total;
    float cyclone_ccw_cd;
    float gale_cd, gale_cd_total;
    int32_t gale_charges;
    int32_t gale_max_charges;
    float surge_t;
    float cursor_x, cursor_y;
    float aim_x, aim_y;
} PlayerState;

/* 円相: the live brush path, resampled at a fixed spacing, plus what closing it now would catch.
 * pts[(head + i) % GAME_ENSO_PATH_CAP] is ordered oldest to newest. */
typedef struct {
    GameVec2 pts[GAME_ENSO_PATH_CAP];
    int32_t head, count;
    float cd, cd_total;
    /* Stroke tip is near an earlier part of the path and the loop is large enough to seal. */
    bool closable;
    float close_x, close_y;
    int32_t preview_count;
} EnsoState;

typedef struct {
    UpgradeId id;
    uint8_t level;
} OwnedUpgrade;

/* Per-run tallies for the result screen, goals (願掛け) and hints. Never read by combat rules. */
typedef struct {
    int32_t enso_count, enso_captures, enso_best_capture;
    int32_t deflects, just_deflects;
    int32_t torii_blessings, shishiodoshi_tips, pillar_trinities;
    int32_t slam_kills;
    int32_t treasure_caught, treasure_escaped;
    int32_t bosses_slain, flawless_waves;
    int32_t omens_taken;
    int32_t shrine_damage_total, shrine_damage_wave;
    uint32_t kill_mask; /* bit per EnemyDefId */
    int32_t layer_pops; /* 達磨 layers knocked out, tallied from EV_LAYER_POP */
    uint32_t omen_mask; /* bit per OmenId picked, tallied from EV_OMEN_PICK */
} RunStats;

typedef enum {
    REWARD_KIND_NONE = 0,
    REWARD_KIND_UPGRADE,
    REWARD_KIND_RELIC,
    REWARD_KIND_FALLBACK,
    REWARD_KIND_OMEN /* choice_ids hold OmenId; picked with CMD_PICK_REWARD */
} RewardKind;

typedef struct {
    RewardKind kind;
    int32_t choice_count;
    int32_t choice_ids[GAME_MAX_REWARD_CHOICES];
    uint8_t choice_next_level[GAME_MAX_REWARD_CHOICES];
    bool choice_is_ougi[GAME_MAX_REWARD_CHOICES]; /* choice_ids[i] is an OugiId */
    bool choice_gold[GAME_MAX_REWARD_CHOICES];    /* grants two levels at once */
    bool repair_available;
    int32_t repair_amount;
    int32_t crystal_reward;
    uint32_t serial;
} RewardOffer;

typedef struct {
    int32_t act_index, act_count;
    int32_t wave_index;
    int32_t wave_kills, wave_quota;
    int32_t acts_cleared;
    int32_t endless_loop;
    int32_t endless_acts_cleared;
    int32_t bonus_crystals;
    int32_t kills;
    int32_t score;
    int32_t chain, max_chain;
    float chain_t;
    int32_t ignitions, storm_zaps, thunderbursts, cataclysms;
    int32_t rerolls_left;
    RewardOffer reward;
    OwnedUpgrade upgrades[GAME_MAX_OWNED_UPGRADES];
    int32_t upgrade_count;
    RelicId relics[GAME_MAX_OWNED_RELICS];
    int32_t relic_count;
    uint32_t ougi_mask; /* bit per OugiId */
    OmenId omen;        /* active for the current wave, OMEN_CALM otherwise */
    BoonId pending_boon;
    int32_t extra_picks; /* additional cards still pickable from the current reward */
    float bonus_ink_max;
    RunStats stats;
    EntityId boss_id;
    bool run_settled;
} RunProgress;

typedef struct {
    float x, y, rad_cells, peak_speed;
} PendingImpulse;

#define GAME_RYU_TRAIL_CAP 128
#define GAME_RYU_ORB_COUNT 3

typedef struct {
    EntityId head_id;
    EntityId orb_ids[GAME_RYU_ORB_COUNT];
    uint8_t orb_broken_mask;
    int32_t active_orb_slot;
    GameVec2 trail[GAME_RYU_TRAIL_CAP];
    int32_t trail_head;
    int32_t trail_count;
} RyuBodyState;

typedef struct GameState GameState;

struct GameState {
    FluidState fluid;
    EcsWorld ecs;
    GameComponents comps;
    RunConfig config;
    uint64_t rng;
    uint64_t ticks;
    RunPhase phase;
    float phase_t;
    float hitstop_t;
    PlayerState player;
    EnsoState enso;
    ShrineState shrines[GAME_MAX_SHRINES];
    int32_t shrine_count;
    RunProgress run;
    GameEvent events[GAME_MAX_EVENTS];
    int32_t event_count;
    uint32_t dropped_events;
    PendingImpulse pending_impulses[GAME_MAX_PENDING_IMPULSE];
    int32_t pending_impulse_count;
    RyuBodyState ryu_body;
    GameInternal internal;
};

typedef enum {
    GAME_HASH_CORE = 0,
    GAME_HASH_FLUID,
    GAME_HASH_ECS,
    GAME_HASH_COMPONENTS,
    GAME_HASH_RUN,
    GAME_HASH_EVENTS,
    GAME_HASH_INTERNAL,
    GAME_HASH_SECTION_COUNT
} GameHashSection;

/* The caller owns the returned state and releases it with game_destroy. */
GameState *game_create(const RunConfig *cfg);
void game_destroy(GameState *g);
void game_init(GameState *g, const RunConfig *cfg);
void game_step(GameState *g, const BrushInput *in, const GameCommand *cmd);
uint64_t game_hash_section(const GameState *g, GameHashSection section);
void game_hash_sections(const GameState *g, uint64_t out[GAME_HASH_SECTION_COUNT]);
uint64_t game_hash(const GameState *g);
bool game_push_event(GameState *g, GameEvent ev);
void game_drop_pending_boss_telegraph(GameState *g);
void game_drop_pending_boss_telegraph_ex(GameState *g, bool intruder);

MetaRunResult game_run_result(const GameState *g);
bool meta_settle_run(MetaState *meta, GameState *g, MetaSettleBreakdown *out_breakdown);

UpgradeAxis game_upgrade_axis(UpgradeId id);
uint8_t game_upgrade_max_level(UpgradeId id);
uint8_t game_upgrade_level(const GameState *g, UpgradeId id);
bool game_is_recommended_axis(BrushStyleId style, UpgradeAxis axis);
bool game_has_ougi(const GameState *g, OugiId id);
UpgradeAxis game_ougi_axis(OugiId id);
/* Writes the two upgrades the ougi grows from; false for an invalid id. */
bool game_ougi_recipe(OugiId id, UpgradeId out[2]);
bool game_ougi_ready(const GameState *g, OugiId id); /* recipe met and not owned yet */
/* The ougi whose recipe uses this upgrade and the other half of it; OUGI_COUNT when none. */
OugiId game_upgrade_ougi(UpgradeId id, UpgradeId *out_partner);
/* Progress 0..1 toward the next shot of an 奥義 that counts up to it, -1 for the others. */
float game_ougi_charge(const GameState *g, OugiId id);
/* What the current 位階 and 凶兆 pay, as multipliers. */
void game_payout_mul(const GameState *g, float *out_score, float *out_crystals);
/* Seconds a fresh kill keeps the chain alive, before longer chains shorten it. */
float game_chain_grace(const GameState *g);
/* Seconds until the 宝狸 on the field gives up, -1 when there is none. */
float game_treasure_time_left(const GameState *g);
BoonId game_omen_boon(OmenId id);
bool game_has_relic(const GameState *g, RelicId id);
bool game_is_boss_enemy(EnemyDefId id);
bool game_is_boss_part(EnemyDefId id);
bool game_enemy_is_targetable(const GameState *g, EntityId id);
bool game_wave_goal_met(const GameState *g);
/* Full length of the current chain grace: what run.chain_t was set to by the last kill. */
float game_chain_grace(const GameState *g);
bool game_aftermath_reaches_victory(const GameState *g);
bool game_shrine_can_be_hit(const GameState *g);
bool game_lightning_strike_is_primed(const GameState *g, float lx, float ly);
int32_t game_relic_unlock_slot(RelicId id);
bool game_is_relic_unlocked(const GameState *g, RelicId id);
MassTier game_effective_mass_tier(const GameState *g, MassTier raw);

EntityId game_spawn_entity(GameState *g, uint64_t comp_mask);
bool game_add_components(GameState *g, EntityId id, uint64_t comp_mask);

const TransformComp *game_transform(const GameState *g, EntityId id);
TransformComp *game_transform_mut(GameState *g, EntityId id);
const VelocityComp *game_velocity(const GameState *g, EntityId id);
VelocityComp *game_velocity_mut(GameState *g, EntityId id);
const HealthComp *game_health(const GameState *g, EntityId id);
HealthComp *game_health_mut(GameState *g, EntityId id);
const StatusComp *game_status(const GameState *g, EntityId id);
StatusComp *game_status_mut(GameState *g, EntityId id);
const EnemyComp *game_enemy(const GameState *g, EntityId id);
EnemyComp *game_enemy_mut(GameState *g, EntityId id);
const BossComp *game_boss(const GameState *g, EntityId id);
BossComp *game_boss_mut(GameState *g, EntityId id);
const ProjComp *game_proj(const GameState *g, EntityId id);
ProjComp *game_proj_mut(GameState *g, EntityId id);
const InkOrbComp *game_orb(const GameState *g, EntityId id);
InkOrbComp *game_orb_mut(GameState *g, EntityId id);
const GimmickComp *game_gimmick(const GameState *g, EntityId id);
GimmickComp *game_gimmick_mut(GameState *g, EntityId id);
/* Point of a GIMMICK_INK_DRAGON body `back_px` behind its head, 0..GIMMICK_DRAGON_BODY_PX. */
GameVec2 game_ink_dragon_point(const TransformComp *tr, const GimmickComp *gim, float back_px);

EntityId game_debug_spawn_enemy(GameState *g, EnemyDefId def, float x, float y);
EntityId game_debug_spawn_projectile(GameState *g, ProjKind kind, float x, float y, float vx,
                                     float vy);
EntityId game_debug_spawn_orb(GameState *g, float x, float y);
void game_debug_start_act(GameState *g, int32_t act_index);
void game_debug_start_wave(GameState *g, int32_t wave_index);
void game_debug_force_wave_clear(GameState *g);
/* Lobby brush sandbox: same stroke/skill/element path as combat, without waves or enemies. */
void game_init_sandbox(GameState *g, const RunConfig *cfg);
void game_sandbox_set_brush(GameState *g, BrushStyleId brush);
void game_sandbox_apply_config(GameState *g, const RunConfig *cfg);
void game_step_sandbox(GameState *g, const BrushInput *in);

/* Live position of a player's spinning cyclone; the cast event only knows where it started, and
 * 歩む颱風 moves it. Returns false for an idle slot. */
typedef struct {
    float x, y, radius_px;
    float life_frac; /* 1 at the cast, 0 when spent */
    bool ccw;
} CycloneView;
bool game_cyclone_view(const GameState *g, int32_t slot, CycloneView *out);

BrushInput game_autoplay_input(const GameState *g);
GameCommand game_autoplay_command(const GameState *g);

#endif
