#include "meta.h"

#include "game_ids.h"

#include <stddef.h>

typedef enum {
    GOAL_FROM_VALUE = 0,
    GOAL_FROM_RUNS,
    GOAL_FROM_CLEARS,
    GOAL_FROM_ACTS,
    GOAL_FROM_YOKAI,
    GOAL_FROM_OUGI,
    GOAL_FROM_OMENS,
    GOAL_FROM_BRUSHES,
    GOAL_FROM_RANK,
    GOAL_FROM_DAILY
} GoalSource;

typedef struct {
    GoalSource source;
    int32_t target;
    int32_t reward;
} GoalDef;

/* Dragon Orbs are parts of Ippitsu-Ryu, not a yokai of their own. */
#define GOAL_YOKAI_KINDS ((int32_t)ENEMY_DEF_COUNT - 1)
#define GOAL_YOKAI_MASK                                                                            \
    (((UINT32_C(1) << ENEMY_DEF_COUNT) - 1u) & ~(UINT32_C(1) << ENEMY_BOSS_RYU_ORB))
#define GOAL_OUGI_MASK ((UINT32_C(1) << OUGI_COUNT) - 1u)
#define GOAL_OMEN_MASK (((UINT32_C(1) << OMEN_COUNT) - 1u) & ~(UINT32_C(1) << OMEN_CALM))

static const GoalDef k_goals[META_GOAL_COUNT] = {
    [META_GOAL_FIRST_RUN] = {GOAL_FROM_RUNS, 1, 20},
    [META_GOAL_FIRST_ENSO] = {GOAL_FROM_VALUE, 1, 15},
    [META_GOAL_FIRST_JUST] = {GOAL_FROM_VALUE, 1, 15},
    [META_GOAL_ACT1] = {GOAL_FROM_ACTS, 1, 30},
    [META_GOAL_ACT2] = {GOAL_FROM_ACTS, 2, 45},
    [META_GOAL_CLEAR] = {GOAL_FROM_CLEARS, 1, 90},

    [META_GOAL_ENSO_FIVE] = {GOAL_FROM_VALUE, 5, 40},
    [META_GOAL_JUST_RUN] = {GOAL_FROM_VALUE, 12, 40},
    [META_GOAL_DARUMA] = {GOAL_FROM_VALUE, 5, 30},
    [META_GOAL_FLAWLESS] = {GOAL_FROM_VALUE, 4, 40},
    [META_GOAL_CHAIN] = {GOAL_FROM_VALUE, 20, 30},
    [META_GOAL_CATACLYSM] = {GOAL_FROM_VALUE, 5, 40},

    [META_GOAL_TREASURE] = {GOAL_FROM_VALUE, 1, 25},
    [META_GOAL_YOKAI_SOME] = {GOAL_FROM_YOKAI, 12, 40},
    [META_GOAL_YOKAI_ALL] = {GOAL_FROM_YOKAI, GOAL_YOKAI_KINDS, 100},
    [META_GOAL_OUGI_FIRST] = {GOAL_FROM_OUGI, 1, 40},
    [META_GOAL_OUGI_ALL] = {GOAL_FROM_OUGI, OUGI_COUNT, 150},
    [META_GOAL_OMEN_ALL] = {GOAL_FROM_OMENS, OMEN_COUNT - 1, 60},

    [META_GOAL_KILLS] = {GOAL_FROM_VALUE, 1000, 60},
    [META_GOAL_SEALED] = {GOAL_FROM_VALUE, 300, 60},
    [META_GOAL_THREE_BRUSHES] = {GOAL_FROM_BRUSHES, BRUSH_STYLE_COUNT, 80},
    [META_GOAL_RANK_FIVE] = {GOAL_FROM_RANK, 5, 120},
    [META_GOAL_RANK_TEN] = {GOAL_FROM_RANK, 10, 250},
    [META_GOAL_DAILY] = {GOAL_FROM_DAILY, 7, 70},
};

static bool goal_is_valid(MetaGoalId id) { return (unsigned)id < (unsigned)META_GOAL_COUNT; }

static int32_t count_bits(uint32_t mask)
{
    int32_t n = 0;
    for (; mask != 0u; mask &= mask - 1u) {
        ++n;
    }
    return n;
}

static int32_t goal_raw_value(const MetaState *meta, MetaGoalId id)
{
    switch (k_goals[id].source) {
    case GOAL_FROM_VALUE:
        return meta->goal_value[id];
    case GOAL_FROM_RUNS:
        return meta->runs_played;
    case GOAL_FROM_CLEARS:
        return meta->clears;
    case GOAL_FROM_ACTS: {
        /* Saves older than the goals only know the act they reached. */
        const int32_t reached = meta->best_act - 1;
        return meta->goal_value[id] > reached ? meta->goal_value[id] : reached;
    }
    case GOAL_FROM_YOKAI:
        return count_bits(meta->yokai_mask & GOAL_YOKAI_MASK);
    case GOAL_FROM_OUGI:
        return count_bits(meta->ougi_mask & GOAL_OUGI_MASK);
    case GOAL_FROM_OMENS:
        return count_bits(meta->omen_mask & GOAL_OMEN_MASK);
    case GOAL_FROM_BRUSHES: {
        int32_t n = 0;
        for (int32_t b = 0; b < BRUSH_STYLE_COUNT; ++b) {
            n += meta->brush_rank_cleared[b] > 0 ? 1 : 0;
        }
        return n;
    }
    case GOAL_FROM_RANK:
        return meta->rank_cleared - 1;
    case GOAL_FROM_DAILY:
        return meta->daily_days;
    default:
        return 0;
    }
}

bool meta_goal_is_done(const MetaState *meta, MetaGoalId id)
{
    return meta != NULL && goal_is_valid(id) &&
           (meta->goals_done_mask & (UINT32_C(1) << (unsigned)id)) != 0u;
}

int32_t meta_goal_target(MetaGoalId id) { return goal_is_valid(id) ? k_goals[id].target : 0; }

int32_t meta_goal_reward(MetaGoalId id) { return goal_is_valid(id) ? k_goals[id].reward : 0; }

int32_t meta_goal_progress(const MetaState *meta, MetaGoalId id)
{
    if (meta == NULL || !goal_is_valid(id)) {
        return 0;
    }
    const int32_t target = k_goals[id].target;
    if (meta_goal_is_done(meta, id)) {
        return target;
    }
    const int32_t raw = goal_raw_value(meta, id);
    return raw < 0 ? 0 : (raw > target ? target : raw);
}

MetaGoalCategory meta_goal_category(MetaGoalId id)
{
    return goal_is_valid(id) ? (MetaGoalCategory)((int)id / META_GOALS_PER_CATEGORY)
                             : META_GOAL_CAT_COUNT;
}

int32_t meta_goals_done_count(const MetaState *meta)
{
    return meta != NULL
               ? count_bits(meta->goals_done_mask & ((UINT32_C(1) << META_GOAL_COUNT) - 1u))
               : 0;
}

int32_t meta_nearest_goals(const MetaState *meta, MetaGoalId *out, int32_t cap)
{
    if (meta == NULL || out == NULL || cap <= 0) {
        return 0;
    }
    int32_t count = 0;
    for (int32_t i = 0; i < META_GOAL_COUNT; ++i) {
        const MetaGoalId id = (MetaGoalId)i;
        if (meta_goal_is_done(meta, id)) {
            continue;
        }
        const int64_t have = meta_goal_progress(meta, id);
        const int64_t target = k_goals[id].target;
        int32_t at = count;
        while (at > 0) {
            const MetaGoalId prev = out[at - 1];
            const int64_t prev_have = meta_goal_progress(meta, prev);
            if (have * (int64_t)k_goals[prev].target <= prev_have * target) {
                break;
            }
            --at;
        }
        if (at >= cap) {
            continue;
        }
        const int32_t last = count < cap ? count : cap - 1;
        for (int32_t k = last; k > at; --k) {
            out[k] = out[k - 1];
        }
        out[at] = id;
        if (count < cap) {
            ++count;
        }
    }
    return count;
}

uint32_t meta_missing_yokai_mask(const MetaState *meta)
{
    return meta != NULL ? (GOAL_YOKAI_MASK & ~meta->yokai_mask) : GOAL_YOKAI_MASK;
}
