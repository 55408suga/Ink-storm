#include "roguelike/waves.h"

#include "core.h"
#include "enemies/enemy_defs.h"
#include "roguelike/difficulty.h"
#include "roguelike/omens.h"
#include "roguelike/stage_gimmicks.h"
#include "roguelike/wave_script.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define FORMATION_WARN_S 0.90f
#define FORMATION_WARN_STEP_S 0.30f
#define FORMATION_QUIET_S 0.80f
#define FORMATION_GATHER_MAX_S 5.0f
#define FORMATION_GATHER_ALIVE 2
#define WAVE_POLL_S 0.25f
#define WAVE_EMPTY_FIELD_S 0.45f
#define TREASURE_CHANCE 0.12f

static int32_t stage_act_index(int32_t act_index)
{
    return act_index < 0 ? 0 : (act_index % GAME_MAIN_ACT_COUNT);
}

static const WaveScript *current_script(const GameState *g)
{
    return wave_script_get(stage_act_index(g->run.act_index), g->run.wave_index);
}

static void clear_ryu_body(GameState *g)
{
    memset(&g->ryu_body, 0, sizeof g->ryu_body);
    g->ryu_body.head_id = (EntityId){ECS_INVALID_INDEX, 0};
    for (int32_t i = 0; i < GAME_RYU_ORB_COUNT; ++i) {
        g->ryu_body.orb_ids[i] = (EntityId){ECS_INVALID_INDEX, 0};
    }
    g->ryu_body.active_orb_slot = -1;
    g->internal.ryu_ward_ping_cd = 0.0f;
}

static uint8_t clamp_reroll_lv(const RunConfig *cfg)
{
    const uint8_t max_lv = meta_upgrade_max_level(META_UPG_REROLLS);
    const uint8_t lv = cfg->meta_upgrade_lv[META_UPG_REROLLS];
    return lv > max_lv ? max_lv : lv;
}

static float rng_range_f(uint64_t *rng, float lo, float hi)
{
    return lo + (hi - lo) * ink_rng_f01(rng);
}

/* 0 means uncapped. */
static int32_t per_type_cap(int32_t act_index, EnemyDefId def_id)
{
    const bool last_act = stage_act_index(act_index) >= 2;
    int32_t base = 0;
    switch (def_id) {
    case ENEMY_KAMAITACHI:
    case ENEMY_INK_LEECH:
    case ENEMY_MIRROR:
        base = 2;
        break;
    case ENEMY_STONE_ONI:
    case ENEMY_IRON_DIVER:
    case ENEMY_NURIKABE:
        base = last_act ? 2 : 1;
        break;
    case ENEMY_SHADOW_DASHER:
        base = last_act ? 3 : 2;
        break;
    case ENEMY_DARUMA:
    case ENEMY_HOROKU:
        base = 3;
        break;
    case ENEMY_OFUDA_FOX:
        base = 1;
        break;
    default:
        return 0;
    }
    int32_t loop_n = act_index / GAME_MAIN_ACT_COUNT;
    if (loop_n < 0) {
        loop_n = 0;
    } else if (loop_n > 3) {
        loop_n = 3;
    }
    return base + loop_n;
}

static bool spawn_pos_is_valid(const GameState *g, float x, float y)
{
    if (fluid_is_solid(&g->fluid, x, y)) {
        return false;
    }
    if (g->shrine_count > 0) {
        const float sdx = x - g->shrines[0].x;
        const float sdy = y - g->shrines[0].y;
        if (sdx * sdx + sdy * sdy < 200.0f * 200.0f) {
            return false;
        }
    }
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        const EnemyComp *en = game_enemy(g, id);
        if (tr == NULL || en == NULL || tr->dissolving) {
            continue;
        }
        const float dx = tr->x - x;
        const float dy = tr->y - y;
        if (dx * dx + dy * dy < 88.0f * 88.0f) {
            return false;
        }
    }
    return true;
}

static bool scan_perimeter_for_valid_spawn(const GameState *g, int32_t start_side, float *out_x,
                                           float *out_y)
{
    static const int32_t k_step_px = 16;
    for (int32_t s = 0; s < 4; ++s) {
        const int32_t side = (start_side + s) & 3;
        if (side == 0 || side == 1) {
            const float x = side == 0 ? 76.0f : (float)INK_SCREEN_W - 76.0f;
            const int32_t y_max = INK_SCREEN_H - 115;
            for (int32_t y_px = 130; y_px <= y_max; y_px += k_step_px) {
                const float y = (float)y_px;
                if (spawn_pos_is_valid(g, x, y)) {
                    *out_x = x;
                    *out_y = y;
                    return true;
                }
            }
        } else {
            const float y = side == 2 ? 96.0f : (float)INK_SCREEN_H - 86.0f;
            const int32_t x_max = INK_SCREEN_W - 210;
            for (int32_t x_px = 210; x_px <= x_max; x_px += k_step_px) {
                const float x = (float)x_px;
                if (spawn_pos_is_valid(g, x, y)) {
                    *out_x = x;
                    *out_y = y;
                    return true;
                }
            }
        }
    }
    return false;
}

static bool pick_spawn_position(GameState *g, EnemyDefId def_id, int32_t edge_hint, float *out_x,
                                float *out_y)
{
    if (def_id == ENEMY_BOSS_TENGU) {
        *out_x = (float)INK_SCREEN_W * 0.5f;
        *out_y = 112.0f;
        return true;
    }
    if (def_id == ENEMY_BOSS_NUE) {
        *out_x = (float)INK_SCREEN_W * 0.5f;
        *out_y = 140.0f;
        return true;
    }
    if (def_id == ENEMY_BOSS_RYU) {
        *out_x = 260.0f;
        *out_y = 150.0f;
        return true;
    }
    int32_t last_side = edge_hint >= 0 ? (edge_hint & 3) : 0;
    for (int32_t tries = 0; tries < 10; ++tries) {
        const int32_t side = edge_hint >= 0 ? (edge_hint + tries) % 4
                                            : (int32_t)(ink_rng_next(&g->rng) % UINT64_C(4));
        last_side = side;
        float cand_x;
        float cand_y;
        if (side == 0) {
            cand_x = 76.0f;
            cand_y = rng_range_f(&g->rng, 130.0f, (float)INK_SCREEN_H - 115.0f);
        } else if (side == 1) {
            cand_x = (float)INK_SCREEN_W - 76.0f;
            cand_y = rng_range_f(&g->rng, 130.0f, (float)INK_SCREEN_H - 115.0f);
        } else if (side == 2) {
            cand_x = rng_range_f(&g->rng, 210.0f, (float)INK_SCREEN_W - 210.0f);
            cand_y = 96.0f;
        } else {
            cand_x = rng_range_f(&g->rng, 210.0f, (float)INK_SCREEN_W - 210.0f);
            cand_y = (float)INK_SCREEN_H - 86.0f;
        }
        if (spawn_pos_is_valid(g, cand_x, cand_y)) {
            *out_x = cand_x;
            *out_y = cand_y;
            return true;
        }
    }
    return scan_perimeter_for_valid_spawn(g, last_side, out_x, out_y);
}

static void record_enemy_intro(GameState *g, EnemyDefId def_id)
{
    const uint32_t bit = UINT32_C(1) << (unsigned)def_id;
    if ((g->internal.seen_enemies_mask & bit) == 0u) {
        g->internal.seen_enemies_mask |= bit;
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_ENEMY_INTRO,
                                     .value = (int32_t)def_id,
                                     .flags = 0,
                                 });
    }
}

static uint32_t roll_elite_flags(GameState *g, EnemyDefId def_id)
{
    const EnemyDef *def = enemy_def_get(def_id);
    uint32_t pool[4];
    int32_t pool_n = 0;
    if (def != NULL && def->mass_tier != MASS_TURRET) {
        pool[pool_n++] = ELITE_RIGID;
    }
    pool[pool_n++] = ELITE_INK_REPEL;
    pool[pool_n++] = ELITE_FIREPROOF;
    pool[pool_n++] = ELITE_STORMPROOF;

    const int32_t mut_count =
        (g->run.act_index >= 2 && (ink_rng_next(&g->rng) & UINT64_C(1)) != 0u) ? 2 : 1;

    uint32_t picked = 0u;
    for (int32_t attempt = 0; attempt < 8; ++attempt) {
        const int32_t i0 = (int32_t)(ink_rng_next(&g->rng) % (uint64_t)pool_n);
        picked = pool[i0];
        if (mut_count == 2 && pool_n >= 2) {
            int32_t i1 = (int32_t)(ink_rng_next(&g->rng) % (uint64_t)(pool_n - 1));
            if (i1 >= i0) {
                ++i1;
            }
            picked |= pool[i1];
        }
        if (picked != g->internal.last_elite_flags) {
            return picked;
        }
    }

    /* Deterministic fallback if random attempts collided with last_elite_flags. */
    for (int32_t i = 0; i < pool_n; ++i) {
        if (mut_count == 1) {
            if (pool[i] != g->internal.last_elite_flags) {
                return pool[i];
            }
        } else {
            for (int32_t j = i + 1; j < pool_n; ++j) {
                const uint32_t combo = pool[i] | pool[j];
                if (combo != g->internal.last_elite_flags) {
                    return combo;
                }
            }
        }
    }
    return picked;
}

static EntityId spawn_wave_enemy(GameState *g, EnemyDefId def_id, int32_t edge_hint)
{
    float x = 0.0f;
    float y = 0.0f;
    if (!pick_spawn_position(g, def_id, edge_hint, &x, &y)) {
        return (EntityId){ECS_INVALID_INDEX, 0};
    }
    const EntityId id = enemy_spawn(g, def_id, x, y);
    if (id.index == ECS_INVALID_INDEX) {
        return id;
    }
    record_enemy_intro(g, def_id);
    if (game_is_boss_enemy(def_id)) {
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_BOSS_ENTER,
                                     .x = x,
                                     .y = y,
                                     .value = (int32_t)def_id,
                                     .flags = 0,
                                 });
    }
    return id;
}

static float effective_spawn_interval(const GameState *g, float base_interval, bool is_boss_wave)
{
    const int32_t loop_n = enemy_endless_loop_n(g);
    float scaled = base_interval;
    if (loop_n > 0) {
        const float floor_s = is_boss_wave ? 0.85f : 0.28f;
        scaled = fmaxf(floor_s, base_interval * powf(0.82f, (float)loop_n));
    }
    const float mul =
        g->internal.mods.spawn_interval_mul > 0.0f ? g->internal.mods.spawn_interval_mul : 1.0f;
    const float rank_mul =
        g->internal.diff.spawn_interval_mul > 0.0f ? g->internal.diff.spawn_interval_mul : 1.0f;
    const float eff = scaled * mul * rank_mul;
    const float min_floor = is_boss_wave ? 0.60f : 0.22f;
    return eff < min_floor ? min_floor : eff;
}

static EnemyDefId pick_intruder_boss_def(const GameState *g, bool is_boss_wave)
{
    const int32_t stage_act = stage_act_index(g->run.act_index);
    const int32_t loop_n = enemy_endless_loop_n(g);
    const int32_t nth = g->internal.wave_intruders_spawned;
    if (is_boss_wave) {
        if (stage_act == 0) {
            return ENEMY_BOSS_NUE;
        }
        if (stage_act == 1) {
            return ENEMY_BOSS_TENGU;
        }
        return (loop_n & 1) == 1 ? ENEMY_BOSS_TENGU : ENEMY_BOSS_NUE;
    }
    EnemyDefId first_def = ENEMY_BOSS_NUE;
    if (stage_act == 0) {
        first_def = ENEMY_BOSS_NUE;
    } else if (stage_act == 1) {
        first_def = ENEMY_BOSS_TENGU;
    } else {
        first_def = ((loop_n + g->run.wave_index) & 1) == 0 ? ENEMY_BOSS_TENGU : ENEMY_BOSS_NUE;
    }
    if (nth > 0) {
        return first_def == ENEMY_BOSS_TENGU ? ENEMY_BOSS_NUE : ENEMY_BOSS_TENGU;
    }
    return first_def;
}

EntityId waves_spawn_intruder_boss(GameState *g, bool is_boss_wave)
{
    const EntityId invalid = {ECS_INVALID_INDEX, 0};
    if (g == NULL || enemy_endless_loop_n(g) <= 0) {
        return invalid;
    }
    if (g->internal.intruder_boss_id.index != ECS_INVALID_INDEX &&
        ecs_is_alive(&g->ecs, g->internal.intruder_boss_id)) {
        return invalid;
    }
    if (is_boss_wave && g->internal.boss_wave_intruder_spawned) {
        return invalid;
    }

    const EnemyDefId chosen = pick_intruder_boss_def(g, is_boss_wave);
    bool spawn_left =
        ((g->run.act_index + g->run.wave_index + g->internal.wave_intruders_spawned) & 1) == 0;
    if (g->run.boss_id.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, g->run.boss_id)) {
        const TransformComp *btr = game_transform(g, g->run.boss_id);
        if (btr != NULL) {
            spawn_left = btr->x >= (float)INK_SCREEN_W * 0.5f;
        }
    }
    const float sx_pos = (chosen == ENEMY_BOSS_TENGU)
                             ? (spawn_left ? 260.0f : (float)INK_SCREEN_W - 260.0f)
                             : (spawn_left ? 220.0f : (float)INK_SCREEN_W - 220.0f);
    const float sy_pos = (chosen == ENEMY_BOSS_TENGU) ? 120.0f : 170.0f;

    /* Preserve main boss tracking fields while enemy_spawn runs the boss spawn hook. */
    const EntityId saved_boss_id = g->run.boss_id;
    const float saved_last_x = g->internal.last_boss_x;
    const float saved_last_y = g->internal.last_boss_y;
    const BossTelegraphCue saved_cue = g->internal.boss_telegraph_cue;

    const EntityId id = enemy_spawn(g, chosen, sx_pos, sy_pos);

    g->run.boss_id = saved_boss_id;
    g->internal.last_boss_x = saved_last_x;
    g->internal.last_boss_y = saved_last_y;
    g->internal.boss_telegraph_cue = saved_cue;

    if (id.index == ECS_INVALID_INDEX) {
        return invalid;
    }

    EnemyComp *en = game_enemy_mut(g, id);
    HealthComp *hp = game_health_mut(g, id);
    if (en != NULL) {
        en->elite_flags |= ENEMY_FLAG_INTRUDER_BOSS;
    }
    if (hp != NULL) {
        const float hp_frac = is_boss_wave ? 0.45f : 0.50f;
        const int32_t scaled_hp = (int32_t)floorf((float)hp->max_hp * hp_frac + 0.5f);
        hp->max_hp = scaled_hp > 1 ? scaled_hp : 1;
        hp->hp = hp->max_hp;
    }

    g->internal.intruder_boss_id = id;
    if (is_boss_wave) {
        g->internal.boss_wave_intruder_spawned = true;
    } else {
        ++g->internal.wave_intruders_spawned;
    }

    record_enemy_intro(g, chosen);
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_BOSS_ENTER,
                                 .x = sx_pos,
                                 .y = sy_pos,
                                 .value = (int32_t)chosen,
                                 .flags = EVF_BOSS_INTRUDER,
                             });
    return id;
}

/* Rivers and the treasure tanuki come on top of a wave; they must not hold back its real foes. */
static bool is_quota_free(const EnemyComp *en)
{
    return (en->elite_flags & ENEMY_FLAG_NO_QUOTA) != 0u || en->def_id == ENEMY_HITODAMA ||
           en->def_id == ENEMY_TANUKI;
}

int32_t waves_count_alive_escorts(const GameState *g)
{
    if (g == NULL) {
        return 0;
    }
    int32_t escorts = 0;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        const EnemyComp *en = game_enemy(g, id);
        if (tr != NULL && en != NULL && !tr->dissolving && !game_is_boss_enemy(en->def_id) &&
            !game_is_boss_part(en->def_id) && !is_quota_free(en)) {
            ++escorts;
        }
    }
    return escorts;
}

EntityId waves_spawn_summoned_escort(GameState *g, EnemyDefId def_id, float x, float y)
{
    const EntityId invalid = {ECS_INVALID_INDEX, 0};
    if (g == NULL || game_is_boss_enemy(def_id) || game_is_boss_part(def_id)) {
        return invalid;
    }
    const int32_t max_escorts = 4 + g->internal.mods.max_alive_add;
    if (waves_count_alive_escorts(g) >= max_escorts) {
        return invalid;
    }
    const EntityId id = enemy_spawn(g, def_id, x, y);
    if (id.index == ECS_INVALID_INDEX) {
        return invalid;
    }
    EnemyComp *en = game_enemy_mut(g, id);
    if (en != NULL) {
        en->elite_flags |= ENEMY_FLAG_SUMMONED;
    }
    record_enemy_intro(g, def_id);
    return id;
}

static void clear_transient_field_state(GameState *g)
{
    memset(g->internal.cyclones, 0, sizeof g->internal.cyclones);
    memset(g->internal.maelstrom_bind_t, 0, sizeof g->internal.maelstrom_bind_t);
    memset(g->internal.maelstrom_hit_cd, 0, sizeof g->internal.maelstrom_hit_cd);
    g->internal.wind_telegraph_t = 0.0f;
    g->internal.wind_active_t = 0.0f;
    g->internal.thunderburst_hitstop_cd = 0.0f;
    g->internal.stroke_active = false;
    g->internal.stroke_x0 = 0.0f;
    g->internal.stroke_y0 = 0.0f;
    g->internal.stroke_x1 = 0.0f;
    g->internal.stroke_y1 = 0.0f;
    g->internal.stroke_rad_px = 0.0f;
    g->internal.ink_regen_pause_t = 0.0f;
    g->internal.cyclone_pair_t = 0.0f;
    g->internal.cyclone_pair_spin = 0;
    if (stage_act_index(g->run.act_index) == 2) {
        g->internal.wind_timer = 12.0f - 1.5f;
    }
}

/* ------------------------------------------------------------------ quota arithmetic */

static bool beat_is_elastic(const WaveBeat *beat)
{
    return beat->kind == BEAT_BUILD || beat->kind == BEAT_FINALE;
}

static bool beat_fills_quota(const WaveBeat *beat)
{
    return beat->kind != BEAT_FORMATION || beat->formation != FORMATION_SPIRIT_RIVER;
}

static int32_t formation_size(const GameState *g, const WaveBeat *beat)
{
    const int32_t loop_n = enemy_endless_loop_n(g);
    return beat->count + (loop_n < 3 ? loop_n : 3);
}

static int32_t script_spawn_total(const WaveScript *ws)
{
    int32_t total = 0;
    for (int32_t i = 0; i < WAVE_MAX_BEATS && ws->beats[i].kind != BEAT_END; ++i) {
        total += beat_fills_quota(&ws->beats[i]) ? ws->beats[i].count : 0;
    }
    return total;
}

static int32_t scaled_quota(const GameState *g)
{
    const WaveScript *ws = current_script(g);
    if (ws == NULL) {
        return 0;
    }
    const int32_t loop_n = enemy_endless_loop_n(g);
    const int32_t base =
        script_spawn_total(ws) - ws->spare + 5 * loop_n + 2 * g->run.wave_index * loop_n;
    const float mul = g->internal.diff.quota_mul > 0.0f ? g->internal.diff.quota_mul : 1.0f;
    return (int32_t)floorf((float)base * mul + 0.5f);
}

/* Openings and formations keep their authored size; endless loops and 百鬼 are absorbed by the
 * build and finale beats, so the beats of one wave always add up to its quota plus the spare. */
static int32_t beat_spawn_total(const GameState *g, const WaveScript *ws, int32_t beat_index)
{
    const WaveBeat *beat = &ws->beats[beat_index];
    if (beat->kind == BEAT_FORMATION) {
        return formation_size(g, beat);
    }
    if (!beat_is_elastic(beat)) {
        return beat->kind == BEAT_OPENING ? beat->count : 0;
    }
    int32_t fixed = 0;
    int32_t elastic = 0;
    int32_t last_elastic = beat_index;
    for (int32_t i = 0; i < WAVE_MAX_BEATS && ws->beats[i].kind != BEAT_END; ++i) {
        const WaveBeat *b = &ws->beats[i];
        if (beat_is_elastic(b)) {
            elastic += b->count;
            last_elastic = i;
        } else if (b->kind == BEAT_FORMATION && beat_fills_quota(b)) {
            fixed += formation_size(g, b);
        } else if (b->kind == BEAT_OPENING) {
            fixed += b->count;
        }
    }
    const int32_t want = g->run.wave_quota + ws->spare - fixed;
    int32_t before = 0;
    for (int32_t i = 0; i < last_elastic; ++i) {
        if (beat_is_elastic(&ws->beats[i])) {
            const int32_t share = elastic > 0 ? want * ws->beats[i].count / elastic : 0;
            if (i == beat_index) {
                return share > 1 ? share : 1;
            }
            before += share > 1 ? share : 1;
        }
    }
    return want - before > 1 ? want - before : 1;
}

/* ------------------------------------------------------------------ spawning */

typedef struct {
    int32_t alive;
    int32_t souls;
    int32_t elites;
    int32_t type_counts[ENEMY_DEF_COUNT];
} FieldCensus;

static FieldCensus count_field(const GameState *g, bool is_boss_wave)
{
    FieldCensus c = {0};
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        const TransformComp *tr = game_transform(g, id);
        const EnemyComp *en = game_enemy(g, id);
        if (tr == NULL || en == NULL || tr->dissolving) {
            continue;
        }
        if ((unsigned)en->def_id < (unsigned)ENEMY_DEF_COUNT) {
            ++c.type_counts[en->def_id];
        }
        c.elites += en->is_elite ? 1 : 0;
        c.souls += en->def_id == ENEMY_HITODAMA ? 1 : 0;
        const bool is_intruder = (en->elite_flags & ENEMY_FLAG_INTRUDER_BOSS) != 0u;
        if (!is_intruder && !is_quota_free(en) && !game_is_boss_part(en->def_id) &&
            (!is_boss_wave || !game_is_boss_enemy(en->def_id))) {
            ++c.alive;
        }
    }
    return c;
}

static int32_t scaled_max_alive(const GameState *g, int32_t base, bool is_boss_wave)
{
    const int32_t loop_n = enemy_endless_loop_n(g);
    const int32_t endless =
        is_boss_wave ? (loop_n < 6 ? loop_n : 6) : (2 * loop_n < 10 ? 2 * loop_n : 10);
    return base + endless + g->internal.mods.max_alive_add + g->internal.diff.max_alive_add;
}

/* Next enemy of the authored sequence that is still below its cap, or ENEMY_DEF_COUNT. */
static EnemyDefId next_in_sequence(GameState *g, const EnemyDefId *seq, int32_t seq_n,
                                   const FieldCensus *census)
{
    for (int32_t k = 0; k < seq_n; ++k) {
        const EnemyDefId def_id = seq[(g->internal.wave_seq + k) % seq_n];
        const int32_t cap = per_type_cap(g->run.act_index, def_id);
        if (cap <= 0 || census->type_counts[def_id] < cap) {
            g->internal.wave_seq = (g->internal.wave_seq + k + 1) % seq_n;
            return def_id;
        }
    }
    return ENEMY_DEF_COUNT;
}

/* Elites only come from the build and finale beats; endless scales +10n% (cap 55%). */
static void maybe_make_elite(GameState *g, EntityId id, EnemyDefId def_id,
                             const FieldCensus *census)
{
    if (def_id == ENEMY_OFUDA_FOX || def_id == ENEMY_HITODAMA || def_id == ENEMY_TANUKI) {
        return;
    }
    const DifficultyMods *d = &g->internal.diff;
    const int32_t loop_n = enemy_endless_loop_n(g);
    const int32_t stage_act = stage_act_index(g->run.act_index);
    if (loop_n == 0 && stage_act < d->min_elite_act) {
        return;
    }
    static const float k_base_prob[GAME_MAIN_ACT_COUNT] = {0.06f, 0.08f, 0.12f};
    const float base_prob = loop_n > 0 && stage_act == 0 ? 0.0f : k_base_prob[stage_act];
    const float prob = fminf(0.55f, base_prob + 0.10f * (float)loop_n + d->elite_prob_add);
    const int32_t hunt = d->elite_prob_add > 0.0f ? 1 : 0;
    const int32_t max_concurrent = (stage_act == 2 ? 2 : 1) + loop_n + hunt;
    const int32_t max_per_wave = (stage_act == 2 ? 3 : 2) + loop_n + 3 * hunt;
    if (prob <= 0.0f || census->elites >= (max_concurrent < 6 ? max_concurrent : 6) ||
        g->internal.wave_elites_spawned >= (max_per_wave < 6 ? max_per_wave : 6) ||
        ink_rng_f01(&g->rng) >= prob) {
        return;
    }
    const uint32_t flags = roll_elite_flags(g, def_id);
    enemy_apply_elite(g, id, flags);
    ++g->internal.wave_elites_spawned;
    g->internal.last_elite_flags = flags & ELITE_ALL_MASK;
}

static bool is_turret(EnemyDefId def_id)
{
    const EnemyDef *def = enemy_def_get(def_id);
    return def != NULL && def->mass_tier == MASS_TURRET && def_id != ENEMY_NURIKABE;
}

/* The opening arrives as a picture, so its shooters take turns instead of firing one salvo. */
static void spawn_opening(GameState *g, const WaveBeat *beat)
{
    int32_t shooters = 0;
    for (int32_t i = 0; i < beat->count; ++i) {
        const EnemyDefId def_id = beat->seq[i % beat->seq_n];
        const EntityId id = spawn_wave_enemy(g, def_id, i % 4);
        EnemyComp *en = game_enemy_mut(g, id);
        if (en != NULL && is_turret(def_id)) {
            en->fire_cd = fmaxf(en->fire_cd, 0.95f + 0.50f * (float)shooters);
            ++shooters;
        }
    }
}

static void enter_beat(GameState *g, const WaveScript *ws, int32_t beat_index)
{
    const WaveBeat *beat = &ws->beats[beat_index];
    g->internal.wave_beat = beat_index;
    g->internal.wave_beat_t = 0.0f;
    g->internal.wave_beat_left = beat_spawn_total(g, ws, beat_index);
    if (beat_is_elastic(beat) && beat->seq_n > 0) {
        g->internal.wave_seq = (int32_t)(ink_rng_next(&g->rng) % (uint64_t)beat->seq_n);
    }
}

/* ------------------------------------------------------------------ formations */

static bool slot_is_free(const GameState *g, float x, float y)
{
    if (fluid_is_solid(&g->fluid, x, y)) {
        return false;
    }
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const TransformComp *tr = game_transform(g, id);
        if (id.index == ECS_INVALID_INDEX || tr == NULL || game_enemy(g, id) == NULL ||
            tr->dissolving) {
            continue;
        }
        if (hypotf(tr->x - x, tr->y - y) < 44.0f) {
            return false;
        }
    }
    return true;
}

bool waves_formation_slot(const GameState *g, int32_t idx, FormationSlot *out)
{
    const WaveScript *ws = g != NULL ? current_script(g) : NULL;
    if (ws == NULL || out == NULL || g->internal.formation == FORMATION_NONE || idx < 0 ||
        g->internal.wave_beat < 0 || g->internal.wave_beat >= WAVE_MAX_BEATS) {
        return false;
    }
    const FormationId id = g->internal.formation;
    const int32_t total =
        id == FORMATION_SPIRIT_RIVER ? 1 : formation_size(g, &ws->beats[g->internal.wave_beat]);
    if (idx >= total) {
        return false;
    }
    const GameVec2 at = formation_slot(id, g->internal.formation_side, idx, total);
    *out = (FormationSlot){
        .def_id = formation_member(id, stage_act_index(g->run.act_index), idx),
        .x = at.x,
        .y = at.y,
    };
    return true;
}

/* A foe already standing on the slot pushes the newcomer along the edge. */
static GameVec2 free_spot_near(const GameState *g, const FormationSlot *slot)
{
    static const float k_nudge[5] = {0.0f, 46.0f, -46.0f, 92.0f, -92.0f};
    const bool on_long_side = slot->x < 120.0f || slot->x > (float)INK_SCREEN_W - 120.0f;
    for (int32_t k = 0; k < 5; ++k) {
        const float x = on_long_side ? slot->x : slot->x + k_nudge[k];
        const float y = on_long_side ? slot->y + k_nudge[k] : slot->y;
        if (slot_is_free(g, x, y)) {
            return (GameVec2){x, y};
        }
    }
    return (GameVec2){slot->x, slot->y};
}

/* Ink wells up where the formation will land, so the warning is on the paper and not only in the
 * banner. */
static void bloom_formation_slots(GameState *g)
{
    static const float k_bloom_dye[FLUID_MAX_CHANNELS] = {0.24f, 0.0f, 0.0f, 0.0f};
    FormationSlot slot;
    for (int32_t i = 0; waves_formation_slot(g, i, &slot); ++i) {
        const GameVec2 at = g->internal.formation == FORMATION_SPIRIT_RIVER
                                ? (GameVec2){slot.x, slot.y}
                                : free_spot_near(g, &slot);
        if (!fluid_is_solid(&g->fluid, at.x, at.y)) {
            fluid_splat(&g->fluid, at.x, at.y, 2.8f, 0.0f, 0.0f, k_bloom_dye);
        }
    }
}

static int32_t pick_formation_side(GameState *g, FormationId id)
{
    const int32_t roll = (int32_t)(ink_rng_next(&g->rng) % UINT64_C(4));
    const bool first_act = stage_act_index(g->run.act_index) == 0;
    if (id == FORMATION_ARROW_WALL || id == FORMATION_PINCER) {
        /* From above and below a shot needs barely a second to arrive; the first act shows these
         * formations from the long sides only. */
        return first_act ? (roll & 1) : roll;
    }
    return roll;
}

static void announce_formation(GameState *g, const WaveBeat *beat)
{
    g->internal.formation = beat->formation;
    g->internal.formation_side = pick_formation_side(g, beat->formation);
    g->internal.formation_left =
        beat->formation == FORMATION_SPIRIT_RIVER ? 1 : formation_size(g, beat);
    g->internal.formation_t = 0.0f;
    g->internal.formation_cd = 0.0f;
    float ox = (float)INK_SCREEN_W * 0.5f;
    float oy = (float)INK_SCREEN_H * 0.5f;
    FormationSlot slot;
    if (beat->formation == FORMATION_ARROW_WALL || beat->formation == FORMATION_CHARGE ||
        beat->formation == FORMATION_DARUMA_MARCH) {
        const GameVec2 mid = formation_slot(FORMATION_NONE, g->internal.formation_side, 0, 1);
        ox = mid.x;
        oy = mid.y;
    } else if (beat->formation == FORMATION_SPIRIT_RIVER && waves_formation_slot(g, 0, &slot)) {
        ox = slot.x;
        oy = slot.y;
    }
    bloom_formation_slots(g);
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_FORMATION,
                                 .x = ox,
                                 .y = oy,
                                 .value = (int32_t)beat->formation,
                                 .flags = 0,
                             });
}

static void spawn_formation_member(GameState *g, const WaveBeat *beat, int32_t idx)
{
    FormationSlot slot;
    if (!waves_formation_slot(g, idx, &slot)) {
        return;
    }
    if (beat->formation == FORMATION_SPIRIT_RIVER) {
        const float dir_x = slot.x < (float)INK_SCREEN_W * 0.5f ? 1.0f : -1.0f;
        if (hitodama_spawn_river(g, slot.x, slot.y, dir_x, 0.0f, formation_size(g, beat)) > 0) {
            record_enemy_intro(g, ENEMY_HITODAMA);
        }
        return;
    }
    const GameVec2 at = free_spot_near(g, &slot);
    const EntityId id = enemy_spawn(g, slot.def_id, at.x, at.y);
    EnemyComp *en = game_enemy_mut(g, id);
    if (en == NULL) {
        return;
    }
    record_enemy_intro(g, slot.def_id);
    if (is_turret(slot.def_id)) {
        /* One shot after another: a salvo would be a dice roll, a ripple is a question. */
        en->fire_cd = 1.05f + 0.26f * (float)idx;
    }
}

/* Returns the delay until the next look; finishing the set piece enters the following beat. */
static float step_formation(GameState *g, const WaveScript *ws, const WaveBeat *beat,
                            const FieldCensus *census)
{
    GameInternal *in = &g->internal;
    if (in->formation == FORMATION_NONE) {
        const bool crowded = census->alive > FORMATION_GATHER_ALIVE + in->diff.max_alive_add;
        if (in->wave_beat_t < FORMATION_QUIET_S ||
            (crowded && in->wave_beat_t < FORMATION_GATHER_MAX_S)) {
            return WAVE_POLL_S;
        }
        announce_formation(g, beat);
        return FORMATION_WARN_STEP_S;
    }
    if (in->formation_t + 0.5f * INK_FIXED_DT < FORMATION_WARN_S) {
        bloom_formation_slots(g);
        return FORMATION_WARN_STEP_S;
    }
    if (in->formation_left > 0) {
        const int32_t total =
            beat->formation == FORMATION_SPIRIT_RIVER ? 1 : formation_size(g, beat);
        spawn_formation_member(g, beat, total - in->formation_left);
        --in->formation_left;
        in->formation_cd = formation_hold_s(beat->formation);
        return formation_stagger_s(beat->formation);
    }
    const int32_t remaining =
        beat->formation == FORMATION_SPIRIT_RIVER ? census->souls - 2 : census->alive - 1;
    if (remaining > 0 && in->formation_cd > 0.0f) {
        return WAVE_POLL_S;
    }
    in->formation = FORMATION_NONE;
    ++in->formations_done;
    enter_beat(g, ws, in->wave_beat + 1);
    return WAVE_POLL_S;
}

static void maybe_spawn_treasure(GameState *g)
{
    if (g->internal.treasure_spawned_act || (g->run.act_index == 0 && g->run.wave_index == 0) ||
        ink_rng_f01(&g->rng) >= TREASURE_CHANCE) {
        return;
    }
    const EntityId id = spawn_wave_enemy(g, ENEMY_TANUKI, -1);
    g->internal.treasure_spawned_act = id.index != ECS_INVALID_INDEX;
}

/* ------------------------------------------------------------------ beats */

static float spawn_from_sequence(GameState *g, const EnemyDefId *seq, int32_t seq_n,
                                 const FieldCensus *census, float interval)
{
    const EnemyDefId def_id = next_in_sequence(g, seq, seq_n, census);
    if (def_id == ENEMY_DEF_COUNT) {
        return WAVE_POLL_S;
    }
    const EntityId id = spawn_wave_enemy(g, def_id, -1);
    if (id.index == ECS_INVALID_INDEX) {
        return WAVE_POLL_S;
    }
    if (g->run.wave_index < GAME_BOSS_WAVE_INDEX) {
        maybe_make_elite(g, id, def_id, census);
    }
    --g->internal.wave_beat_left;
    return interval;
}

static const WaveBeat *last_elastic_beat(const WaveScript *ws)
{
    const WaveBeat *found = NULL;
    for (int32_t i = 0; i < WAVE_MAX_BEATS && ws->beats[i].kind != BEAT_END; ++i) {
        if (beat_is_elastic(&ws->beats[i])) {
            found = &ws->beats[i];
        }
    }
    return found;
}

/* Runs the current beat once and returns the seconds until it should run again. */
static float step_beat(GameState *g, const WaveScript *ws)
{
    const int32_t index = g->internal.wave_beat;
    const FieldCensus census = count_field(g, false);
    if (index < 0 || index >= WAVE_MAX_BEATS || ws->beats[index].kind == BEAT_END) {
        /* Everything authored has landed. Something may have left without being beaten, and a last
         * straggler gives the player nothing to work with, so a thin field keeps being fed. */
        const WaveBeat *beat = last_elastic_beat(ws);
        if (beat == NULL || census.alive > 2) {
            return WAVE_POLL_S;
        }
        return spawn_from_sequence(g, beat->seq, beat->seq_n, &census,
                                   effective_spawn_interval(g, 1.6f, false));
    }
    const WaveBeat *beat = &ws->beats[index];
    switch (beat->kind) {
    case BEAT_BUILD:
    case BEAT_FINALE: {
        if (g->internal.wave_beat_left <= 0) {
            enter_beat(g, ws, index + 1);
            return WAVE_POLL_S;
        }
        if (census.alive >= scaled_max_alive(g, beat->max_alive, false)) {
            return WAVE_POLL_S;
        }
        const float interval = effective_spawn_interval(g, beat->interval, false);
        return spawn_from_sequence(g, beat->seq, beat->seq_n, &census,
                                   census.alive == 0 ? fminf(WAVE_EMPTY_FIELD_S, interval)
                                                     : interval);
    }
    case BEAT_FORMATION:
        return step_formation(g, ws, beat, &census);
    case BEAT_BREATHER:
        if (g->internal.wave_beat_t <= WAVE_POLL_S + INK_FIXED_DT) {
            maybe_spawn_treasure(g);
            return fmaxf(WAVE_POLL_S + 2.0f * INK_FIXED_DT, beat->interval);
        }
        enter_beat(g, ws, index + 1);
        return INK_FIXED_DT;
    case BEAT_OPENING:
    case BEAT_END:
    default:
        enter_beat(g, ws, index + 1);
        return WAVE_POLL_S;
    }
}

static float step_boss_escorts(GameState *g)
{
    const BossWaveScript *bs = wave_script_boss(stage_act_index(g->run.act_index));
    const FieldCensus census = count_field(g, true);
    if (bs == NULL || census.alive >= scaled_max_alive(g, bs->max_alive, true)) {
        return WAVE_POLL_S;
    }
    return spawn_from_sequence(g, bs->seq, bs->seq_n, &census,
                               effective_spawn_interval(g, bs->interval, true));
}

void waves_prepare_act(GameState *g)
{
    if (g == NULL) {
        return;
    }
    nurikabe_lower_all_walls(g);
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        if (ecs_has_mask(&g->ecs, id, COMP_ENEMY) || ecs_has_mask(&g->ecs, id, COMP_PROJ) ||
            ecs_has_mask(&g->ecs, id, COMP_INK_ORB) || ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            ecs_destroy(&g->ecs, id);
        }
    }
    ecs_flush_destroy(&g->ecs);

    g->run.boss_id = (EntityId){ECS_INVALID_INDEX, 0};
    g->internal.intruder_boss_id = (EntityId){ECS_INVALID_INDEX, 0};
    g->internal.wave_intruders_spawned = 0;
    g->internal.boss_wave_intruder_spawned = false;
    g->internal.boss_deflect_hitstop_cd = 0.0f;
    clear_ryu_body(g);
    g->hitstop_t = 0.0f;
    g->pending_impulse_count = 0;
    g->internal.boss_vortex_t = 0.0f;
    g->internal.ryu_coil_t = 0.0f;
    g->internal.ryu_coil_angle = 0.0f;
    g->internal.ryu_coil_active = false;
    g->internal.ryu_ward_ping_cd = 0.0f;
    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
    g->internal.nue_trail_t[0] = 0.0f;
    g->internal.nue_trail_t[1] = 0.0f;
    clear_transient_field_state(g);

    fluid_reset(&g->fluid);
    stage_gimmicks_setup_act(g, g->run.act_index);
    g->run.rerolls_left = 1 + (int32_t)clamp_reroll_lv(&g->config);
    g->internal.act_prepared = true;
    g->internal.treasure_spawned_act = false;
}

void waves_start_wave(GameState *g, int32_t wave_index)
{
    if (g == NULL || wave_index < 0 || wave_index > GAME_BOSS_WAVE_INDEX) {
        return;
    }
    nurikabe_lower_all_walls(g);

    /* Clear leftover enemies, projectiles, and non-pillar gimmicks before starting cleanly. */
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        if (ecs_has_mask(&g->ecs, id, COMP_ENEMY) || ecs_has_mask(&g->ecs, id, COMP_PROJ)) {
            ecs_destroy(&g->ecs, id);
        } else if (ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            const GimmickComp *gim = game_gimmick(g, id);
            if (gim != NULL && !gimmick_persists_across_waves(gim)) {
                ecs_destroy(&g->ecs, id);
            }
        }
    }
    ecs_flush_destroy(&g->ecs);

    g->run.stats.shrine_damage_wave = 0;
    g->run.wave_index = wave_index;
    difficulty_recompute(g);
    g->run.wave_kills = 0;
    g->run.wave_quota = scaled_quota(g);
    g->run.boss_id = (EntityId){ECS_INVALID_INDEX, 0};
    g->internal.intruder_boss_id = (EntityId){ECS_INVALID_INDEX, 0};
    g->internal.wave_intruders_spawned = 0;
    g->internal.boss_wave_intruder_spawned = false;
    g->internal.boss_deflect_hitstop_cd = 0.0f;
    clear_ryu_body(g);
    g->hitstop_t = 0.0f;
    g->pending_impulse_count = 0;
    g->phase = RUN_PHASE_PLAYING;
    g->phase_t = 0.0f;
    g->internal.boss_vortex_t = 0.0f;
    g->internal.wave_elites_spawned = 0;
    g->internal.last_elite_flags = 0u;
    g->internal.nue_trail_t[0] = 0.0f;
    g->internal.nue_trail_t[1] = 0.0f;
    g->internal.ryu_coil_t = 0.0f;
    g->internal.ryu_coil_angle = 0.0f;
    g->internal.ryu_coil_active = false;
    g->internal.ryu_ward_ping_cd = 0.0f;
    g->internal.boss_telegraph_cue = BOSS_CUE_NONE;
    clear_transient_field_state(g);

    g->player.ink = g->player.ink_max;
    g->player.dry = false;
    g->player.cyclone_cd = 0.0f;
    g->player.cyclone_ccw_cd = 0.0f;

    g->internal.formation = FORMATION_NONE;
    g->internal.formation_t = 0.0f;
    g->internal.formation_cd = 0.0f;
    g->internal.formation_left = 0;
    g->internal.formation_side = 0;
    g->internal.formations_done = 0;
    g->internal.wave_beat = 0;
    g->internal.wave_beat_t = 0.0f;
    g->internal.wave_beat_left = 0;
    g->internal.wave_seq = 0;

    const int32_t stage_act = stage_act_index(g->run.act_index);
    if (wave_index == GAME_BOSS_WAVE_INDEX) {
        const BossWaveScript *bs = wave_script_boss(stage_act);
        (void)spawn_wave_enemy(g, bs->boss, 0);
        for (int32_t i = 0; i < bs->escort_n; ++i) {
            (void)spawn_wave_enemy(g, bs->escorts[i], i % 2);
        }
        g->internal.spawn_cd = effective_spawn_interval(g, bs->interval, true);
        return;
    }
    const WaveScript *ws = wave_script_get(stage_act, wave_index);
    const WaveBeat *opening = &ws->beats[0];
    spawn_opening(g, opening);
    enter_beat(g, ws, 1);
    g->internal.spawn_cd = effective_spawn_interval(g, opening->interval, false);
}

static void step_wave_intruders(GameState *g)
{
    const int32_t loop_n = enemy_endless_loop_n(g);
    if (loop_n < 1 || g->run.wave_quota <= 0) {
        return;
    }
    const bool intruder_alive = g->internal.intruder_boss_id.index != ECS_INVALID_INDEX &&
                                ecs_is_alive(&g->ecs, g->internal.intruder_boss_id);
    if (intruder_alive) {
        return;
    }
    if (g->internal.wave_intruders_spawned == 0) {
        const bool eligible_wave = (loop_n == 1 && g->run.wave_index >= 1) || (loop_n >= 2);
        if (eligible_wave && g->run.wave_kills * 5 >= g->run.wave_quota * 2) {
            (void)waves_spawn_intruder_boss(g, false);
        }
    } else if (g->internal.wave_intruders_spawned == 1 && loop_n >= 3 && g->run.wave_index == 2 &&
               g->run.wave_kills * 4 >= g->run.wave_quota * 3) {
        (void)waves_spawn_intruder_boss(g, false);
    }
}

void waves_step_spawns(GameState *g)
{
    if (g == NULL || g->run.wave_index < 0 || g->run.wave_index > GAME_BOSS_WAVE_INDEX) {
        return;
    }
    omens_step(g);
    if (game_wave_goal_met(g)) {
        return;
    }
    const bool is_boss_wave = g->run.wave_index == GAME_BOSS_WAVE_INDEX;
    if (!is_boss_wave) {
        step_wave_intruders(g);
    }

    g->internal.wave_beat_t += INK_FIXED_DT;
    if (g->internal.formation != FORMATION_NONE) {
        g->internal.formation_t += INK_FIXED_DT;
        g->internal.formation_cd = fmaxf(0.0f, g->internal.formation_cd - INK_FIXED_DT);
    }
    /* Every beat runs on this one timer, so holding it freezes the whole script. */
    g->internal.spawn_cd -= INK_FIXED_DT;
    if (g->internal.spawn_cd > 1e-4f) {
        return;
    }
    const WaveScript *ws = current_script(g);
    g->internal.spawn_cd =
        is_boss_wave ? step_boss_escorts(g) : (ws != NULL ? step_beat(g, ws) : WAVE_POLL_S);
}

void waves_on_clear(GameState *g)
{
    if (g == NULL || g->shrine_count <= 0 || g->internal.diff.clear_heal_off) {
        return;
    }
    ShrineState *sh = &g->shrines[0];
    if (sh->hp > 0 && sh->hp * 2 <= sh->max_hp) {
        ++sh->hp;
    }
}
