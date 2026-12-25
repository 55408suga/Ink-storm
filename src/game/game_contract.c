#include "game.h"

#include "core.h"
#include "enemies/enemy_defs.h"

#include <stddef.h>
#include <string.h>

typedef struct {
    UpgradeAxis axis;
    uint8_t max_level;
} UpgradeMeta;

static const UpgradeMeta k_upgrade_meta[UPG_COUNT] = {
    [UPG_EMBER_TIP] = {.axis = AXIS_BLAZE, .max_level = 3},
    [UPG_WILDFIRE] = {.axis = AXIS_BLAZE, .max_level = 3},
    [UPG_CHARGED_SEAL] = {.axis = AXIS_THUNDER, .max_level = 3},
    [UPG_CHAIN_LIGHTNING] = {.axis = AXIS_THUNDER, .max_level = 3},
    [UPG_GREAT_VORTEX] = {.axis = AXIS_GALE, .max_level = 3},
    [UPG_SLAM_SHOCKWAVE] = {.axis = AXIS_GALE, .max_level = 3},
    [UPG_RICH_INK] = {.axis = AXIS_INKWAY, .max_level = 3},
    [UPG_LASTING_SURGE] = {.axis = AXIS_INKWAY, .max_level = 3},
    [UPG_FLAME_GALE] = {.axis = AXIS_BLAZE, .max_level = 3},
    [UPG_INFERNO] = {.axis = AXIS_BLAZE, .max_level = 3},
    [UPG_PHOENIX_ARROW] = {.axis = AXIS_BLAZE, .max_level = 3},
    [UPG_THUNDER_ARROW] = {.axis = AXIS_THUNDER, .max_level = 3},
    [UPG_SWIFT_THUNDER] = {.axis = AXIS_THUNDER, .max_level = 3},
    [UPG_THUNDERBURST_FUSE] = {.axis = AXIS_THUNDER, .max_level = 3},
    [UPG_MIGHTY_STROKE] = {.axis = AXIS_GALE, .max_level = 3},
    [UPG_MAELSTROM_BIND] = {.axis = AXIS_GALE, .max_level = 3},
    [UPG_TAILWIND] = {.axis = AXIS_GALE, .max_level = 3},
    [UPG_INK_MAGNET] = {.axis = AXIS_INKWAY, .max_level = 3},
    [UPG_CHAIN_PRIMER] = {.axis = AXIS_INKWAY, .max_level = 3},
    [UPG_DRY_MASTERY] = {.axis = AXIS_INKWAY, .max_level = 3},
    [UPG_SHRINE_WARD] = {.axis = AXIS_COMMON, .max_level = 3},
    [UPG_DEEP_INK] = {.axis = AXIS_COMMON, .max_level = 3},
    [UPG_DEEP_MARK] = {.axis = AXIS_COMMON, .max_level = 3},
    [UPG_BARRIER] = {.axis = AXIS_COMMON, .max_level = 3},
    [UPG_LINGERING_EMBERS] = {.axis = AXIS_BLAZE, .max_level = 3},
    [UPG_STORM_BRUSH] = {.axis = AXIS_THUNDER, .max_level = 3},
    [UPG_DOUBLE_GALE] = {.axis = AXIS_GALE, .max_level = 3},
    [UPG_INKSTONE_BLESSING] = {.axis = AXIS_INKWAY, .max_level = 3},
};

typedef struct {
    UpgradeAxis axis;
    UpgradeId parts[2];
} OugiMeta;

static const OugiMeta k_ougi_meta[OUGI_COUNT] = {
    [OUGI_PHOENIX_DANCE] = {AXIS_BLAZE, {UPG_PHOENIX_ARROW, UPG_INFERNO}},
    [OUGI_SCORCHED_EARTH] = {AXIS_BLAZE, {UPG_WILDFIRE, UPG_EMBER_TIP}},
    [OUGI_RAIJIN_CALL] = {AXIS_THUNDER, {UPG_CHAIN_LIGHTNING, UPG_SWIFT_THUNDER}},
    [OUGI_STORM_EYE] = {AXIS_THUNDER, {UPG_CHARGED_SEAL, UPG_THUNDERBURST_FUSE}},
    [OUGI_TENGU_HAIL] = {AXIS_GALE, {UPG_SLAM_SHOCKWAVE, UPG_MIGHTY_STROKE}},
    [OUGI_WALKING_TYPHOON] = {AXIS_GALE, {UPG_GREAT_VORTEX, UPG_MAELSTROM_BIND}},
    [OUGI_SELFLESS_STATE] = {AXIS_INKWAY, {UPG_LASTING_SURGE, UPG_CHAIN_PRIMER}},
    [OUGI_INK_DRAGON] = {AXIS_INKWAY, {UPG_RICH_INK, UPG_INK_MAGNET}},
};

static const BoonId k_omen_boons[OMEN_COUNT] = {
    [OMEN_CALM] = BOON_NONE,         [OMEN_NIGHT_PARADE] = BOON_DOUBLE_PICK,
    [OMEN_DARKNESS] = BOON_CRYSTALS, [OMEN_WILD_WIND] = BOON_CRYSTALS,
    [OMEN_DRY_INK] = BOON_INK_MAX,   [OMEN_ELITE_HUNT] = BOON_GOLD_CARD,
    [OMEN_BLOOD_MOON] = BOON_HEAL,
};

/* Counted here so the goals see every push, even one a full queue drops. */
static void tally_goal_event(RunStats *st, const GameEvent *ev)
{
    if (ev->type == EV_LAYER_POP) {
        ++st->layer_pops;
    } else if (ev->type == EV_OMEN_PICK && ev->value >= 0 && ev->value < OMEN_COUNT) {
        st->omen_mask |= UINT32_C(1) << (unsigned)ev->value;
    }
}

bool game_push_event(GameState *g, GameEvent ev)
{
    if (g == NULL) {
        return false;
    }
    tally_goal_event(&g->run.stats, &ev);
    const bool is_launch = ev.type == EV_ENEMY_FIRE;
    const bool is_warn = ev.type == EV_BOSS_TELEGRAPH;
    if (is_launch || is_warn) {
        if (is_launch && (unsigned)ev.value >= (unsigned)PROJ_KIND_COUNT) {
            return false;
        }
        if (is_warn &&
            (ev.value <= (int32_t)BOSS_CUE_NONE || ev.value >= (int32_t)BOSS_CUE_COUNT)) {
            return false;
        }
        if (g->event_count < 0) {
            return false;
        }
        const int32_t count = g->event_count > GAME_MAX_EVENTS ? GAME_MAX_EVENTS : g->event_count;
        for (int32_t i = 0; i < count; ++i) {
            if (is_launch) {
                if (g->events[i].type == EV_ENEMY_FIRE && g->events[i].value == ev.value) {
                    return false;
                }
            } else if (g->events[i].type == EV_BOSS_TELEGRAPH &&
                       ((g->events[i].flags & EVF_BOSS_INTRUDER) ==
                        (ev.flags & EVF_BOSS_INTRUDER))) {
                return false;
            }
        }
        if (count < GAME_MAX_EVENTS) {
            g->events[g->event_count++] = ev;
            return true;
        }
        return false;
    }

    if (g->event_count >= 0 && g->event_count < GAME_MAX_EVENTS) {
        g->events[g->event_count++] = ev;
        return true;
    }
    if (g->event_count == GAME_MAX_EVENTS) {
        int32_t victim_fire = -1;
        int32_t victim_warn = -1;
        for (int32_t i = GAME_MAX_EVENTS - 1; i >= 0; --i) {
            if (victim_fire < 0 && g->events[i].type == EV_ENEMY_FIRE) {
                victim_fire = i;
                break;
            }
            if (victim_warn < 0 && g->events[i].type == EV_BOSS_TELEGRAPH) {
                victim_warn = i;
            }
        }
        const int32_t victim = victim_fire >= 0 ? victim_fire : victim_warn;
        if (victim >= 0) {
            if (victim + 1 < GAME_MAX_EVENTS) {
                memmove(&g->events[victim], &g->events[victim + 1],
                        (size_t)(GAME_MAX_EVENTS - 1 - victim) * sizeof g->events[0]);
            }
            g->events[GAME_MAX_EVENTS - 1] = ev;
            return true;
        }
    }
    if (g->dropped_events < UINT32_MAX) {
        ++g->dropped_events;
    }
    return false;
}

void game_drop_pending_boss_telegraph_ex(GameState *g, bool intruder)
{
    if (g == NULL || g->event_count <= 0) {
        return;
    }
    const uint32_t want_flag = intruder ? EVF_BOSS_INTRUDER : 0u;
    const int32_t count = g->event_count > GAME_MAX_EVENTS ? GAME_MAX_EVENTS : g->event_count;
    int32_t write = 0;
    for (int32_t i = 0; i < count; ++i) {
        if (g->events[i].type == EV_BOSS_TELEGRAPH &&
            (g->events[i].flags & EVF_BOSS_INTRUDER) == want_flag) {
            continue;
        }
        if (write != i) {
            g->events[write] = g->events[i];
        }
        ++write;
    }
    g->event_count = write;
}

void game_drop_pending_boss_telegraph(GameState *g)
{
    game_drop_pending_boss_telegraph_ex(g, false);
}

MetaRunResult game_run_result(const GameState *g)
{
    MetaRunResult res = {0};
    if (g == NULL) {
        return res;
    }
    res.acts_cleared = g->run.acts_cleared;
    res.endless_acts_cleared = g->run.endless_acts_cleared;
    res.reached_act = g->run.act_index + 1;
    res.kills = g->run.kills;
    res.max_chain = g->run.max_chain;
    res.thunderbursts = g->run.thunderbursts;
    res.cataclysms = g->run.cataclysms;
    res.score = g->run.score;
    res.cleared = g->run.acts_cleared >= GAME_MAIN_ACT_COUNT;
    res.crystal_bonus_x15 = game_has_relic(g, RELIC_NIGHT_PARADE_SCROLL);
    res.bonus_crystals = g->run.bonus_crystals;
    res.brush_style = g->config.brush_style;
    res.rank = g->config.rank;
    res.daily = g->config.daily;
    res.crystal_mul = g->internal.diff.crystal_mul;
    const RunStats *st = &g->run.stats;
    res.enso_count = st->enso_count;
    res.enso_captures = st->enso_captures;
    res.enso_best_capture = st->enso_best_capture;
    res.just_deflects = st->just_deflects;
    res.layer_pops = st->layer_pops;
    res.flawless_waves = st->flawless_waves;
    res.treasure_caught = st->treasure_caught;
    res.kill_mask = st->kill_mask;
    res.ougi_mask = g->run.ougi_mask;
    res.omen_mask = st->omen_mask;
    return res;
}

bool meta_settle_run(MetaState *meta, GameState *g, MetaSettleBreakdown *out_breakdown)
{
    if (g == NULL) {
        if (out_breakdown != NULL) {
            *out_breakdown = (MetaSettleBreakdown){0};
        }
        return false;
    }
    const MetaRunResult res = game_run_result(g);
    return meta_settle_result(meta, &res, &g->run.run_settled, out_breakdown);
}

UpgradeAxis game_upgrade_axis(UpgradeId id)
{
    if ((unsigned)id >= (unsigned)UPG_COUNT) {
        return AXIS_COMMON;
    }
    return k_upgrade_meta[id].axis;
}

uint8_t game_upgrade_max_level(UpgradeId id)
{
    if ((unsigned)id >= (unsigned)UPG_COUNT) {
        return 0;
    }
    return k_upgrade_meta[id].max_level;
}

uint8_t game_upgrade_level(const GameState *g, UpgradeId id)
{
    if (g == NULL || (unsigned)id >= (unsigned)UPG_COUNT) {
        return 0;
    }
    int32_t count = g->run.upgrade_count;
    if (count > GAME_MAX_OWNED_UPGRADES) {
        count = GAME_MAX_OWNED_UPGRADES;
    }
    for (int32_t i = 0; i < count; ++i) {
        if (g->run.upgrades[i].id == id) {
            return g->run.upgrades[i].level;
        }
    }
    return 0;
}

bool game_is_recommended_axis(BrushStyleId style, UpgradeAxis axis)
{
    switch (style) {
    case BRUSH_STYLE_HEAVY:
        return axis == AXIS_GALE || axis == AXIS_INKWAY;
    case BRUSH_STYLE_EMBER:
        return axis == AXIS_BLAZE || axis == AXIS_THUNDER;
    case BRUSH_STYLE_QUILL:
        return axis == AXIS_THUNDER || axis == AXIS_INKWAY;
    default:
        return false;
    }
}

bool game_has_ougi(const GameState *g, OugiId id)
{
    return g != NULL && (unsigned)id < (unsigned)OUGI_COUNT &&
           (g->run.ougi_mask & (UINT32_C(1) << (unsigned)id)) != 0u;
}

UpgradeAxis game_ougi_axis(OugiId id)
{
    return (unsigned)id < (unsigned)OUGI_COUNT ? k_ougi_meta[id].axis : AXIS_COMMON;
}

bool game_ougi_recipe(OugiId id, UpgradeId out[2])
{
    if (out == NULL || (unsigned)id >= (unsigned)OUGI_COUNT) {
        return false;
    }
    out[0] = k_ougi_meta[id].parts[0];
    out[1] = k_ougi_meta[id].parts[1];
    return true;
}

bool game_ougi_ready(const GameState *g, OugiId id)
{
    UpgradeId parts[2];
    return g != NULL && game_ougi_recipe(id, parts) && !game_has_ougi(g, id) &&
           game_upgrade_level(g, parts[0]) >= GAME_OUGI_RECIPE_LEVEL &&
           game_upgrade_level(g, parts[1]) >= GAME_OUGI_RECIPE_LEVEL;
}

OugiId game_upgrade_ougi(UpgradeId id, UpgradeId *out_partner)
{
    for (int32_t i = 0; i < (int32_t)OUGI_COUNT; ++i) {
        const UpgradeId *parts = k_ougi_meta[i].parts;
        for (int32_t k = 0; k < 2; ++k) {
            if (parts[k] == id) {
                if (out_partner != NULL) {
                    *out_partner = parts[1 - k];
                }
                return (OugiId)i;
            }
        }
    }
    return OUGI_COUNT;
}

void game_payout_mul(const GameState *g, float *out_score, float *out_crystals)
{
    if (out_score != NULL) {
        *out_score = g != NULL ? g->internal.diff.score_mul : 1.0f;
    }
    if (out_crystals != NULL) {
        *out_crystals = g != NULL ? g->internal.diff.crystal_mul : 1.0f;
    }
}

float game_chain_grace(const GameState *g)
{
    return g != NULL ? g->internal.mods.chain_grace : 0.0f;
}

float game_treasure_time_left(const GameState *g)
{
    const uint32_t hw = g != NULL ? g->ecs.high_water : 0u;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const EnemyComp *en = game_enemy(g, id);
        const TransformComp *tr = game_transform(g, id);
        if (en != NULL && tr != NULL && en->def_id == ENEMY_TANUKI && !tr->dissolving) {
            return en->phase > 0 ? (float)en->phase * INK_FIXED_DT : 0.0f;
        }
    }
    return -1.0f;
}

BoonId game_omen_boon(OmenId id)
{
    return (unsigned)id < (unsigned)OMEN_COUNT ? k_omen_boons[id] : BOON_NONE;
}

bool game_has_relic(const GameState *g, RelicId id)
{
    if (g == NULL || (unsigned)id >= (unsigned)RELIC_COUNT) {
        return false;
    }
    int32_t count = g->run.relic_count;
    if (count <= 0) {
        return false;
    }
    if (count > GAME_MAX_OWNED_RELICS) {
        count = GAME_MAX_OWNED_RELICS;
    }
    for (int32_t i = 0; i < count; ++i) {
        if (g->run.relics[i] == id) {
            return true;
        }
    }
    return false;
}

bool game_is_boss_enemy(EnemyDefId id)
{
    return id == ENEMY_BOSS_TENGU || id == ENEMY_BOSS_NUE || id == ENEMY_BOSS_RYU;
}

bool game_is_boss_part(EnemyDefId id) { return id == ENEMY_BOSS_RYU_ORB; }

bool game_enemy_is_targetable(const GameState *g, EntityId id)
{
    if (g == NULL || !ecs_is_alive(&g->ecs, id)) {
        return false;
    }
    const TransformComp *tr = game_transform(g, id);
    const EnemyComp *en = game_enemy(g, id);
    if (tr == NULL || en == NULL || tr->dissolving) {
        return false;
    }
    if (en->def_id == ENEMY_BOSS_RYU) {
        const BossComp *b = game_boss(g, id);
        if (b != NULL && b->phase_idx < 1 && g->ryu_body.head_id.index == id.index &&
            g->ryu_body.head_id.gen == id.gen) {
            return false;
        }
    }
    if (en->def_id == ENEMY_NURIKABE && nurikabe_is_buried(en)) {
        return false;
    }
    if (game_is_boss_part(en->def_id) && (tr->x < 0.0f || tr->x > (float)INK_SCREEN_W ||
                                          tr->y < 0.0f || tr->y > (float)INK_SCREEN_H)) {
        return false;
    }
    return true;
}

bool game_shrine_can_be_hit(const GameState *g)
{
    return g != NULL && g->shrine_count > 0 && g->shrines[0].hp > 0 &&
           g->shrines[0].invuln_t <= 0.0f && !game_wave_goal_met(g);
}

bool game_wave_goal_met(const GameState *g)
{
    if (g == NULL || g->phase != RUN_PHASE_PLAYING) {
        return false;
    }
    if (g->run.wave_index == GAME_BOSS_WAVE_INDEX) {
        return g->run.boss_id.index == ECS_INVALID_INDEX || !ecs_is_alive(&g->ecs, g->run.boss_id);
    }
    return g->run.wave_index >= 0 && g->run.wave_quota > 0 &&
           g->run.wave_kills >= g->run.wave_quota;
}

int32_t game_relic_unlock_slot(RelicId id)
{
    if (id >= RELIC_SEAL_OF_TRINITY && id < RELIC_COUNT) {
        return (int32_t)(id - RELIC_SEAL_OF_TRINITY);
    }
    return -1;
}

bool game_is_relic_unlocked(const GameState *g, RelicId id)
{
    if ((unsigned)id >= (unsigned)RELIC_COUNT) {
        return false;
    }
    const int32_t slot = game_relic_unlock_slot(id);
    if (slot < 0) {
        return true;
    }
    return g != NULL && (g->config.unlocked_relic_mask & (UINT64_C(1) << (unsigned)slot)) != 0;
}

MassTier game_effective_mass_tier(const GameState *g, MassTier raw)
{
    if (g != NULL && g->internal.mods.oni_tile && raw == MASS_HEAVY) {
        return MASS_MEDIUM;
    }
    return raw;
}

static void zero_component_slots(GameState *g, uint32_t index, uint64_t mask)
{
    if ((mask & COMP_TRANSFORM) != 0) {
        memset(&g->comps.transform[index], 0, sizeof g->comps.transform[index]);
    }
    if ((mask & COMP_VELOCITY) != 0) {
        memset(&g->comps.velocity[index], 0, sizeof g->comps.velocity[index]);
    }
    if ((mask & COMP_HEALTH) != 0) {
        memset(&g->comps.health[index], 0, sizeof g->comps.health[index]);
    }
    if ((mask & COMP_STATUS) != 0) {
        memset(&g->comps.status[index], 0, sizeof g->comps.status[index]);
    }
    if ((mask & COMP_ENEMY) != 0) {
        memset(&g->comps.enemy[index], 0, sizeof g->comps.enemy[index]);
    }
    if ((mask & COMP_BOSS) != 0) {
        memset(&g->comps.boss[index], 0, sizeof g->comps.boss[index]);
    }
    if ((mask & COMP_PROJ) != 0) {
        memset(&g->comps.proj[index], 0, sizeof g->comps.proj[index]);
        g->comps.proj[index].preferred_target = (EntityId){ECS_INVALID_INDEX, 0};
    }
    if ((mask & COMP_INK_ORB) != 0) {
        memset(&g->comps.orb[index], 0, sizeof g->comps.orb[index]);
    }
    if ((mask & COMP_GIMMICK) != 0) {
        memset(&g->comps.gimmick[index], 0, sizeof g->comps.gimmick[index]);
        g->comps.gimmick[index].owner_id = (EntityId){ECS_INVALID_INDEX, 0};
    }
}

EntityId game_spawn_entity(GameState *g, uint64_t comp_mask)
{
    const EntityId invalid = {ECS_INVALID_INDEX, 0};
    if (g == NULL || comp_mask == 0 || (comp_mask & ~COMP_ALL_MASK) != 0) {
        return invalid;
    }
    const EntityId id = ecs_spawn(&g->ecs);
    if (id.index == ECS_INVALID_INDEX) {
        return invalid;
    }
    zero_component_slots(g, id.index, comp_mask);
    /* Per-slot timers are indexed by ECS slot, so a recycled slot must not inherit the previous
     * occupant's Maelstrom bind (stun), collision cooldown or bite mark of the 墨龍. */
    g->internal.maelstrom_bind_t[id.index] = 0.0f;
    g->internal.maelstrom_hit_cd[id.index] = 0.0f;
    g->internal.dragon_bitten[id.index / 32u] &= ~(UINT32_C(1) << (id.index % 32u));
    if (!ecs_add_mask(&g->ecs, id, comp_mask)) {
        ecs_destroy(&g->ecs, id);
        return invalid;
    }
    return id;
}

bool game_add_components(GameState *g, EntityId id, uint64_t comp_mask)
{
    if (g == NULL || comp_mask == 0 || (comp_mask & ~COMP_ALL_MASK) != 0 ||
        !ecs_is_alive(&g->ecs, id)) {
        return false;
    }
    const uint64_t newly_added = comp_mask & ~g->ecs.comp_mask[id.index];
    zero_component_slots(g, id.index, newly_added);
    return ecs_add_mask(&g->ecs, id, comp_mask);
}

const TransformComp *game_transform(const GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_TRANSFORM) ? &g->comps.transform[id.index]
                                                                  : NULL;
}

TransformComp *game_transform_mut(GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_TRANSFORM) ? &g->comps.transform[id.index]
                                                                  : NULL;
}

const VelocityComp *game_velocity(const GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_VELOCITY) ? &g->comps.velocity[id.index]
                                                                 : NULL;
}

VelocityComp *game_velocity_mut(GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_VELOCITY) ? &g->comps.velocity[id.index]
                                                                 : NULL;
}

const HealthComp *game_health(const GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_HEALTH) ? &g->comps.health[id.index] : NULL;
}

HealthComp *game_health_mut(GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_HEALTH) ? &g->comps.health[id.index] : NULL;
}

const StatusComp *game_status(const GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_STATUS) ? &g->comps.status[id.index] : NULL;
}

StatusComp *game_status_mut(GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_STATUS) ? &g->comps.status[id.index] : NULL;
}

const EnemyComp *game_enemy(const GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_ENEMY) ? &g->comps.enemy[id.index] : NULL;
}

EnemyComp *game_enemy_mut(GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_ENEMY) ? &g->comps.enemy[id.index] : NULL;
}

const BossComp *game_boss(const GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_BOSS) ? &g->comps.boss[id.index] : NULL;
}

BossComp *game_boss_mut(GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_BOSS) ? &g->comps.boss[id.index] : NULL;
}

const ProjComp *game_proj(const GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_PROJ) ? &g->comps.proj[id.index] : NULL;
}

ProjComp *game_proj_mut(GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_PROJ) ? &g->comps.proj[id.index] : NULL;
}

const InkOrbComp *game_orb(const GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_INK_ORB) ? &g->comps.orb[id.index] : NULL;
}

InkOrbComp *game_orb_mut(GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_INK_ORB) ? &g->comps.orb[id.index] : NULL;
}

const GimmickComp *game_gimmick(const GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_GIMMICK) ? &g->comps.gimmick[id.index]
                                                                : NULL;
}

GimmickComp *game_gimmick_mut(GameState *g, EntityId id)
{
    return g != NULL && ecs_has_mask(&g->ecs, id, COMP_GIMMICK) ? &g->comps.gimmick[id.index]
                                                                : NULL;
}

bool game_cyclone_view(const GameState *g, int32_t slot, CycloneView *out)
{
    if (g == NULL || out == NULL || slot < 0 || slot >= GAME_MAX_ACTIVE_CYCLONES ||
        !g->internal.cyclones[slot].active) {
        return false;
    }
    const ActiveCyclone *c = &g->internal.cyclones[slot];
    *out = (CycloneView){
        .x = c->x,
        .y = c->y,
        .radius_px = c->rad_cells * FLUID_CELL_PX,
        .life_frac = c->max_life > 0.0f ? c->life / c->max_life : 0.0f,
        .ccw = c->spin < 0.0f,
    };
    return true;
}
