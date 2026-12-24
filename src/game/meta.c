#include "meta.h"

#include "core.h"
#include "game_ids.h"

#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct {
    uint8_t levels;
    int32_t prices[3];
} upgrades[META_UPG_COUNT] = {
    [META_UPG_SHRINE_HP] = {3, {60, 120, 200}}, [META_UPG_INK_MAX] = {3, {40, 90, 150}},
    [META_UPG_REROLLS] = {2, {70, 180}},        [META_UPG_INK_REGEN] = {3, {40, 90, 150}},
    [META_UPG_START_CARD] = {2, {120, 200}},
};

static const int32_t k_relic_prices[META_RELIC_UNLOCK_COUNT] = {80, 100, 100, 120, 140, 160};

#define UNLOCKABLE_RELICS_MASK ((UINT64_C(1) << META_RELIC_UNLOCK_COUNT) - 1)
#define GOALS_MASK ((1 << META_GOAL_COUNT) - 1)
#define YOKAI_MASK ((1 << ENEMY_DEF_COUNT) - 1)
#define OUGI_MASK ((1 << OUGI_COUNT) - 1)
#define OMEN_MASK ((1 << OMEN_COUNT) - 1)

static int32_t clamp_count(int64_t value, int32_t maximum)
{
    if (value < 0) {
        return 0;
    }
    return value > maximum ? maximum : (int32_t)value;
}

SettingsState meta_settings_default(void)
{
    return (SettingsState){
        .master_vol = 80,
        .bgm_vol = 70,
        .se_vol = 85,
        .shake_scale = 100,
        .post_shader_on = true,
        .hints_on = true,
        .ui_lang = (uint8_t)UI_LANG_AUTO,
        .reduce_flash = false,
        .cursor_scale = 100,
        .fullscreen = false,
    };
}

void meta_init_default(MetaState *meta)
{
    if (meta != NULL) {
        *meta = (MetaState){.version = META_SAVE_VERSION, .settings = meta_settings_default()};
    }
}

uint8_t meta_upgrade_max_level(MetaUpgradeKind kind)
{
    if ((unsigned)kind >= META_UPG_COUNT) {
        return 0;
    }
    return upgrades[kind].levels;
}

int32_t meta_upgrade_next_cost(const MetaState *meta, MetaUpgradeKind kind)
{
    if (meta == NULL || (unsigned)kind >= META_UPG_COUNT ||
        meta->upgrade_lv[kind] >= upgrades[kind].levels) {
        return -1;
    }
    return upgrades[kind].prices[meta->upgrade_lv[kind]];
}

bool meta_buy_upgrade(MetaState *meta, MetaUpgradeKind kind)
{
    const int32_t cost = meta_upgrade_next_cost(meta, kind);
    if (cost < 0 || meta->ink_crystals < cost) {
        return false;
    }
    meta->ink_crystals -= cost;
    ++meta->upgrade_lv[kind];
    return true;
}

int32_t meta_relic_unlock_cost(uint32_t slot)
{
    return slot < META_RELIC_UNLOCK_COUNT ? k_relic_prices[slot] : -1;
}

bool meta_is_relic_unlocked(const MetaState *meta, uint32_t slot)
{
    return meta != NULL && slot < META_RELIC_UNLOCK_COUNT &&
           (meta->unlocked_relic_mask & (UINT64_C(1) << slot)) != 0;
}

bool meta_buy_relic_unlock(MetaState *meta, uint32_t slot)
{
    const int32_t cost = meta_relic_unlock_cost(slot);
    if (meta == NULL || cost < 0 || meta->ink_crystals < cost ||
        meta_is_relic_unlocked(meta, slot)) {
        return false;
    }
    meta->ink_crystals -= cost;
    meta->unlocked_relic_mask |= UINT64_C(1) << slot;
    return true;
}

static bool shop_item_at(const MetaState *meta, int32_t i, MetaShopItem *out)
{
    if (i < META_UPG_COUNT) {
        *out = (MetaShopItem){.is_relic = false,
                              .index = i,
                              .cost = meta_upgrade_next_cost(meta, (MetaUpgradeKind)i)};
        return out->cost >= 0;
    }
    const uint32_t slot = (uint32_t)(i - META_UPG_COUNT);
    *out = (MetaShopItem){
        .is_relic = true, .index = (int32_t)slot, .cost = meta_relic_unlock_cost(slot)};
    return !meta_is_relic_unlocked(meta, slot);
}

bool meta_next_purchase(const MetaState *meta, MetaShopItem *out)
{
    if (meta == NULL || out == NULL) {
        return false;
    }
    bool found = false;
    for (int32_t i = 0; i < META_UPG_COUNT + META_RELIC_UNLOCK_COUNT; ++i) {
        MetaShopItem item;
        if (shop_item_at(meta, i, &item) && (!found || item.cost < out->cost)) {
            *out = item;
            found = true;
        }
    }
    return found;
}

int32_t meta_affordable_count(const MetaState *meta)
{
    int32_t n = 0;
    for (int32_t i = 0; meta != NULL && i < META_UPG_COUNT + META_RELIC_UNLOCK_COUNT; ++i) {
        MetaShopItem item;
        n += shop_item_at(meta, i, &item) && item.cost <= meta->ink_crystals ? 1 : 0;
    }
    return n;
}

MetaSettleBreakdown meta_calc_crystals(const MetaRunResult *res)
{
    if (res == NULL) {
        return (MetaSettleBreakdown){0};
    }
    static const int32_t act_rewards[] = {0, 30, 70, 120};
    const int64_t thunderbursts = clamp_count(res->thunderbursts, INT32_MAX);
    const int64_t cataclysms = clamp_count(res->cataclysms, INT32_MAX);
    const int64_t endless_acts = clamp_count(res->endless_acts_cleared, META_MAX_ENDLESS_ACTS);
    const int64_t bonus_crys = clamp_count(res->bonus_crystals, META_MAX_CRYSTALS);
    MetaSettleBreakdown reward = {
        .from_acts = act_rewards[clamp_count(res->acts_cleared, 3)],
        .from_kills = clamp_count((int64_t)res->kills / 5, INT32_MAX),
        .from_chain = clamp_count((int64_t)res->max_chain * 2, 30),
        .from_reactions = clamp_count(thunderbursts + cataclysms * 3, 20),
        .from_endless = clamp_count(endless_acts * 40 + bonus_crys, META_MAX_CRYSTALS),
    };
    const int64_t base = (int64_t)reward.from_acts + reward.from_kills + reward.from_chain +
                         reward.from_reactions + reward.from_endless;
    reward.from_bonus = res->crystal_bonus_x15 ? (int32_t)(base / 2) : 0;
    const int64_t earned = base + reward.from_bonus;
    if (isfinite(res->crystal_mul) && res->crystal_mul > 1.0f) {
        /* The nudge keeps a multiplier such as 1.3f, stored just below 1.3, from losing a crystal.
         */
        const double extra = (double)clamp_count(earned, META_MAX_CRYSTALS) *
                                 fmin((double)res->crystal_mul - 1.0, 9.0) +
                             1e-3;
        reward.from_rank = clamp_count((int64_t)extra, META_MAX_CRYSTALS);
    }
    reward.total_crystals = clamp_count(earned + reward.from_rank, META_MAX_CRYSTALS);
    return reward;
}

static void keep_max(int32_t *slot, int32_t value)
{
    if (value > *slot) {
        *slot = value;
    }
}

static bool raise_record(int32_t *slot, int32_t value)
{
    if (value <= *slot) {
        return false;
    }
    *slot = value;
    return true;
}

static void add_count(int32_t *slot, int32_t value)
{
    *slot = clamp_count((int64_t)*slot + clamp_count(value, META_MAX_COUNTERS), META_MAX_COUNTERS);
}

static void absorb_goal_values(MetaState *meta, const MetaRunResult *res)
{
    int32_t *v = meta->goal_value;
    keep_max(&v[META_GOAL_ACT1], clamp_count(res->acts_cleared, 3));
    keep_max(&v[META_GOAL_ACT2], clamp_count(res->acts_cleared, 3));
    keep_max(&v[META_GOAL_ENSO_FIVE], clamp_count(res->enso_best_capture, META_MAX_COUNTERS));
    keep_max(&v[META_GOAL_JUST_RUN], clamp_count(res->just_deflects, META_MAX_COUNTERS));
    keep_max(&v[META_GOAL_DARUMA], clamp_count(res->layer_pops, META_MAX_COUNTERS));
    keep_max(&v[META_GOAL_FLAWLESS], clamp_count(res->flawless_waves, META_MAX_COUNTERS));
    keep_max(&v[META_GOAL_CHAIN], clamp_count(res->max_chain, META_MAX_COUNTERS));
    keep_max(&v[META_GOAL_CATACLYSM], clamp_count(res->cataclysms, META_MAX_COUNTERS));
    add_count(&v[META_GOAL_FIRST_ENSO], res->enso_count);
    add_count(&v[META_GOAL_FIRST_JUST], res->just_deflects);
    add_count(&v[META_GOAL_TREASURE], res->treasure_caught);
    add_count(&v[META_GOAL_KILLS], res->kills);
    add_count(&v[META_GOAL_SEALED], res->enso_captures);
    meta->yokai_mask |= res->kill_mask & (uint32_t)YOKAI_MASK;
    meta->ougi_mask |= res->ougi_mask & (uint32_t)OUGI_MASK;
    meta->omen_mask |= res->omen_mask & (uint32_t)OMEN_MASK;
}

static void absorb_clear(MetaState *meta, const MetaRunResult *res, MetaSettleBreakdown *out)
{
    const int32_t rank = clamp_count(res->rank, META_MAX_RANK);
    const int32_t unlocked = meta_rank_unlocked(meta);
    add_count(&meta->clears, 1);
    /* A daily scroll may sit far above the ranks reached so far; it still opens only one. */
    const int32_t proven = rank < meta->rank_cleared ? rank + 1 : meta->rank_cleared + 1;
    keep_max(&meta->rank_cleared, proven);
    if ((unsigned)res->brush_style < BRUSH_STYLE_COUNT) {
        keep_max(&meta->brush_rank_cleared[res->brush_style], proven);
    }
    if (meta_rank_unlocked(meta) > unlocked) {
        out->rank_opened = meta_rank_unlocked(meta);
        if (!res->daily) {
            meta->rank_selected = out->rank_opened;
        }
    }
}

/* Folds a finished or running result into every record the goals and screens read. */
static void absorb_run(MetaState *meta, const MetaRunResult *res, MetaSettleBreakdown *out)
{
    const int32_t score = clamp_count(res->score, META_MAX_SCORE);
    absorb_goal_values(meta, res);
    add_count(&meta->runs_played, 1);
    if (res->cleared) {
        absorb_clear(meta, res, out);
    }
    if (res->daily) {
        if (meta->daily_tries == 0) {
            add_count(&meta->daily_days, 1);
        }
        add_count(&meta->daily_tries, 1);
        out->record_daily = raise_record(&meta->daily_best, score);
        return;
    }
    out->record_score = raise_record(&meta->best_score, score);
    out->record_act =
        raise_record(&meta->best_act, clamp_count(res->reached_act, META_MAX_BEST_ACT));
    if ((unsigned)res->brush_style < BRUSH_STYLE_COUNT) {
        out->record_brush = raise_record(&meta->brush_best_score[res->brush_style], score);
    }
    if (res->cleared) {
        meta->loss_streak = 0;
    } else if (res->kills >= META_MERCY_MIN_KILLS) {
        add_count(&meta->loss_streak, 1);
    }
}

static uint32_t collect_new_goals(const MetaState *meta)
{
    uint32_t reached = 0u;
    for (int32_t i = 0; i < META_GOAL_COUNT; ++i) {
        const MetaGoalId id = (MetaGoalId)i;
        if (!meta_goal_is_done(meta, id) && meta_goal_progress(meta, id) >= meta_goal_target(id)) {
            reached |= UINT32_C(1) << (unsigned)i;
        }
    }
    return reached;
}

uint32_t meta_goals_reached(const MetaState *meta, const MetaRunResult *res)
{
    if (meta == NULL || res == NULL) {
        return 0u;
    }
    MetaState trial = *meta;
    MetaSettleBreakdown ignored = {0};
    absorb_run(&trial, res, &ignored);
    const uint32_t settle_only =
        (UINT32_C(1) << META_GOAL_FIRST_RUN) | (UINT32_C(1) << META_GOAL_DAILY);
    return collect_new_goals(&trial) & ~settle_only;
}

bool meta_settle_result(MetaState *meta, const MetaRunResult *res, bool *run_settled_flag,
                        MetaSettleBreakdown *out_breakdown)
{
    if (meta == NULL || res == NULL || run_settled_flag == NULL || *run_settled_flag) {
        if (out_breakdown != NULL) {
            *out_breakdown = (MetaSettleBreakdown){0};
        }
        return false;
    }
    MetaSettleBreakdown reward = meta_calc_crystals(res);
    absorb_run(meta, res, &reward);
    reward.goals_earned = collect_new_goals(meta);
    for (int32_t i = 0; i < META_GOAL_COUNT; ++i) {
        if ((reward.goals_earned & (UINT32_C(1) << (unsigned)i)) != 0u) {
            reward.from_goals += meta_goal_reward((MetaGoalId)i);
        }
    }
    meta->goals_done_mask |= reward.goals_earned;
    meta->ink_crystals = clamp_count(
        (int64_t)meta->ink_crystals + reward.total_crystals + reward.from_goals, META_MAX_CRYSTALS);
    *run_settled_flag = true;
    if (out_breakdown != NULL) {
        *out_breakdown = reward;
    }
    return true;
}

MetaSettleBreakdown meta_preview_settlement(const MetaState *meta, const MetaRunResult *res,
                                            MetaState *out_after)
{
    MetaState after;
    if (meta != NULL) {
        after = *meta;
    } else {
        meta_init_default(&after);
    }
    MetaSettleBreakdown reward = {0};
    bool settled = false;
    (void)meta_settle_result(&after, res, &settled, &reward);
    if (out_after != NULL) {
        *out_after = after;
    }
    return reward;
}

int32_t meta_rank_unlocked(const MetaState *meta)
{
    return meta != NULL ? clamp_count(meta->rank_cleared, META_MAX_RANK) : 0;
}

bool meta_select_rank(MetaState *meta, int32_t rank)
{
    if (meta == NULL || rank < 0 || rank > meta_rank_unlocked(meta) ||
        rank == meta->rank_selected) {
        return false;
    }
    meta->rank_selected = rank;
    return true;
}

int32_t meta_mercy_hp(const MetaState *meta)
{
    return meta != NULL ? clamp_count((int64_t)meta->loss_streak - 1, META_MAX_MERCY_HP) : 0;
}

bool meta_daily_date_is_valid(int32_t yyyymmdd)
{
    const int32_t year = yyyymmdd / 10000;
    const int32_t month = yyyymmdd / 100 % 100;
    const int32_t day = yyyymmdd % 100;
    return year >= 2000 && year <= 9999 && month >= 1 && month <= 12 && day >= 1 && day <= 31;
}

static uint64_t daily_roll(int32_t yyyymmdd, int32_t draw)
{
    uint64_t state = UINT64_C(0x6869676177617269) ^ (uint64_t)(uint32_t)yyyymmdd;
    uint64_t roll = 0;
    for (int32_t i = 0; i <= draw; ++i) {
        roll = ink_rng_next(&state);
    }
    return roll;
}

BrushStyleId meta_daily_brush(int32_t yyyymmdd)
{
    return (BrushStyleId)(daily_roll(yyyymmdd, 1) % (uint64_t)BRUSH_STYLE_COUNT);
}

int32_t meta_daily_rank(int32_t yyyymmdd) { return (int32_t)(daily_roll(yyyymmdd, 2) % 5u); }

RunConfig meta_daily_run_config(int32_t yyyymmdd)
{
    RunConfig config = meta_run_config_preset(meta_daily_brush(yyyymmdd), daily_roll(yyyymmdd, 0));
    config.rank = meta_daily_rank(yyyymmdd);
    /* Everyone meets the same scroll: no bought upgrades, every relic in the pool. */
    config.unlocked_relic_mask = UNLOCKABLE_RELICS_MASK;
    config.daily = true;
    return config;
}

void meta_open_daily(MetaState *meta, int32_t yyyymmdd)
{
    if (meta == NULL || !meta_daily_date_is_valid(yyyymmdd) || yyyymmdd == meta->daily_date) {
        return;
    }
    meta->daily_date = yyyymmdd;
    meta->daily_best = 0;
    meta->daily_tries = 0;
}

RunConfig meta_run_config_preset(BrushStyleId style, uint64_t seed)
{
    return (RunConfig){.seed = seed,
                       .brush_style =
                           (unsigned)style < BRUSH_STYLE_COUNT ? style : BRUSH_STYLE_HEAVY};
}

RunConfig meta_build_run_config(const MetaState *meta, BrushStyleId style, uint64_t seed)
{
    RunConfig config = meta_run_config_preset(style, seed);
    if (meta != NULL) {
        memcpy(config.meta_upgrade_lv, meta->upgrade_lv, sizeof config.meta_upgrade_lv);
        config.unlocked_relic_mask = meta->unlocked_relic_mask & UNLOCKABLE_RELICS_MASK;
        config.rank = clamp_count(meta->rank_selected, meta_rank_unlocked(meta));
        config.mercy_hp = meta_mercy_hp(meta);
    }
    return config;
}

bool meta_is_hint_seen(const MetaState *meta, uint32_t hint_bit)
{
    return meta != NULL && hint_bit < META_HINT_BITS &&
           (meta->seen_hints_mask & (UINT32_C(1) << hint_bit)) != 0;
}

void meta_mark_hint_seen(MetaState *meta, uint32_t hint_bit)
{
    if (meta != NULL && hint_bit < META_HINT_BITS) {
        meta->seen_hints_mask |= UINT32_C(1) << hint_bit;
    }
}

enum { SAVE_FIELD_CAP = 80 };

typedef struct {
    const char *begin;
    const char *end;
} TextSpan;

static TextSpan trim_space_tab(const char *begin, const char *end)
{
    while (begin < end && (*begin == ' ' || *begin == '\t')) {
        ++begin;
    }
    while (begin < end && (end[-1] == ' ' || end[-1] == '\t')) {
        --end;
    }
    return (TextSpan){begin, end};
}

typedef struct {
    const char *key;
    union {
        uint32_t *u32;
        int32_t *i32;
        uint8_t *byte;
        uint64_t *u64;
        bool *toggle;
    } dest;
    enum { VERSION, COUNT, BYTE, RELIC_MASK, HINT_MASK, BITS, SHAKE, CURSOR_SCALE, TOGGLE } kind;
    int32_t maximum; /* upper bound, or the accepted bits for BITS */
} SaveField;

/* One table drives both directions so a key can never be written without being read back. The
 * order is the file order. */
static size_t build_save_fields(MetaState *m, SaveField out[SAVE_FIELD_CAP])
{
    static const char *const k_upgrade_keys[META_UPG_COUNT] = {
        [META_UPG_SHRINE_HP] = "upg_shrine_hp",   [META_UPG_INK_MAX] = "upg_ink_max",
        [META_UPG_REROLLS] = "upg_rerolls",       [META_UPG_INK_REGEN] = "upg_ink_regen",
        [META_UPG_START_CARD] = "upg_start_card",
    };
    /* Goals derived from other counters have no key of their own. */
    static const char *const k_goal_keys[META_GOAL_COUNT] = {
        [META_GOAL_FIRST_ENSO] = "goal_enso_total",
        [META_GOAL_FIRST_JUST] = "goal_just_total",
        [META_GOAL_ACT1] = "goal_acts",
        [META_GOAL_ENSO_FIVE] = "goal_enso_best",
        [META_GOAL_JUST_RUN] = "goal_just_best",
        [META_GOAL_DARUMA] = "goal_daruma_best",
        [META_GOAL_FLAWLESS] = "goal_flawless_best",
        [META_GOAL_CHAIN] = "goal_chain_best",
        [META_GOAL_CATACLYSM] = "goal_cataclysm_best",
        [META_GOAL_TREASURE] = "goal_treasure_total",
        [META_GOAL_KILLS] = "goal_kill_total",
        [META_GOAL_SEALED] = "goal_sealed_total",
    };
    const SaveField head[] = {
        {"version", {.u32 = &m->version}, VERSION, 0},
        {"ink_crystals", {.i32 = &m->ink_crystals}, COUNT, META_MAX_CRYSTALS},
    };
    const SaveField tail[] = {
        {"unlocked_relic_mask", {.u64 = &m->unlocked_relic_mask}, RELIC_MASK, 0},
        {"best_score", {.i32 = &m->best_score}, COUNT, META_MAX_SCORE},
        {"best_act", {.i32 = &m->best_act}, COUNT, META_MAX_BEST_ACT},
        {"runs_played", {.i32 = &m->runs_played}, COUNT, META_MAX_COUNTERS},
        {"clears", {.i32 = &m->clears}, COUNT, META_MAX_COUNTERS},
        {"seen_hints_mask", {.u32 = &m->seen_hints_mask}, HINT_MASK, 0},
        {"opt_master_vol", {.byte = &m->settings.master_vol}, BYTE, 100},
        {"opt_bgm_vol", {.byte = &m->settings.bgm_vol}, BYTE, 100},
        {"opt_se_vol", {.byte = &m->settings.se_vol}, BYTE, 100},
        {"opt_shake_scale", {.byte = &m->settings.shake_scale}, SHAKE, 0},
        {"opt_post_shader", {.toggle = &m->settings.post_shader_on}, TOGGLE, 0},
        {"opt_hints", {.toggle = &m->settings.hints_on}, TOGGLE, 0},
        {"opt_lang", {.byte = &m->settings.ui_lang}, BYTE, UI_LANG_COUNT - 1},
        {"opt_reduce_flash", {.toggle = &m->settings.reduce_flash}, TOGGLE, 0},
        {"opt_cursor_scale", {.byte = &m->settings.cursor_scale}, CURSOR_SCALE, 0},
        {"opt_fullscreen", {.toggle = &m->settings.fullscreen}, TOGGLE, 0},
        {"rank_cleared", {.i32 = &m->rank_cleared}, COUNT, META_MAX_RANK + 1},
        {"rank_selected", {.i32 = &m->rank_selected}, COUNT, META_MAX_RANK},
        {"loss_streak", {.i32 = &m->loss_streak}, COUNT, META_MAX_COUNTERS},
        {"best_score_heavy",
         {.i32 = &m->brush_best_score[BRUSH_STYLE_HEAVY]},
         COUNT,
         META_MAX_SCORE},
        {"best_score_ember",
         {.i32 = &m->brush_best_score[BRUSH_STYLE_EMBER]},
         COUNT,
         META_MAX_SCORE},
        {"best_score_quill",
         {.i32 = &m->brush_best_score[BRUSH_STYLE_QUILL]},
         COUNT,
         META_MAX_SCORE},
        {"rank_cleared_heavy",
         {.i32 = &m->brush_rank_cleared[BRUSH_STYLE_HEAVY]},
         COUNT,
         META_MAX_RANK + 1},
        {"rank_cleared_ember",
         {.i32 = &m->brush_rank_cleared[BRUSH_STYLE_EMBER]},
         COUNT,
         META_MAX_RANK + 1},
        {"rank_cleared_quill",
         {.i32 = &m->brush_rank_cleared[BRUSH_STYLE_QUILL]},
         COUNT,
         META_MAX_RANK + 1},
        {"goals_done_mask", {.u32 = &m->goals_done_mask}, BITS, GOALS_MASK},
        {"yokai_mask", {.u32 = &m->yokai_mask}, BITS, YOKAI_MASK},
        {"ougi_mask", {.u32 = &m->ougi_mask}, BITS, OUGI_MASK},
        {"omen_mask", {.u32 = &m->omen_mask}, BITS, OMEN_MASK},
        {"daily_date", {.i32 = &m->daily_date}, COUNT, 99991231},
        {"daily_best", {.i32 = &m->daily_best}, COUNT, META_MAX_SCORE},
        {"daily_tries", {.i32 = &m->daily_tries}, COUNT, META_MAX_COUNTERS},
        {"daily_days", {.i32 = &m->daily_days}, COUNT, META_MAX_COUNTERS},
    };
    _Static_assert(sizeof head / sizeof head[0] + sizeof tail / sizeof tail[0] + META_UPG_COUNT +
                           META_GOAL_COUNT <=
                       SAVE_FIELD_CAP,
                   "SAVE_FIELD_CAP is too small");
    size_t n = 0;
    for (size_t i = 0; i < sizeof head / sizeof head[0]; ++i) {
        out[n++] = head[i];
    }
    for (int32_t k = 0; k < META_UPG_COUNT; ++k) {
        out[n++] =
            (SaveField){k_upgrade_keys[k], {.byte = &m->upgrade_lv[k]}, BYTE, upgrades[k].levels};
    }
    for (size_t i = 0; i < sizeof tail / sizeof tail[0]; ++i) {
        out[n++] = tail[i];
    }
    for (int32_t k = 0; k < META_GOAL_COUNT; ++k) {
        if (k_goal_keys[k] != NULL) {
            out[n++] =
                (SaveField){k_goal_keys[k], {.i32 = &m->goal_value[k]}, COUNT, META_MAX_COUNTERS};
        }
    }
    return n;
}

static int write_save_field(const SaveField *field, char *buf, size_t size)
{
    switch (field->kind) {
    case VERSION:
        return snprintf(buf, size, "%s=%" PRIu32 "\n", field->key, *field->dest.u32);
    case COUNT:
        return snprintf(buf, size, "%s=%" PRId32 "\n", field->key, *field->dest.i32);
    case RELIC_MASK:
        return snprintf(buf, size, "%s=0x%016" PRIx64 "\n", field->key, *field->dest.u64);
    case HINT_MASK:
    case BITS:
        return snprintf(buf, size, "%s=0x%08" PRIx32 "\n", field->key, *field->dest.u32);
    case TOGGLE:
        return snprintf(buf, size, "%s=%d\n", field->key, *field->dest.toggle ? 1 : 0);
    case BYTE:
    case SHAKE:
    case CURSOR_SCALE:
    default:
        return snprintf(buf, size, "%s=%u\n", field->key, (unsigned)*field->dest.byte);
    }
}

size_t meta_serialize(const MetaState *meta, char *buf, size_t buf_size)
{
    if (buf == NULL) {
        buf_size = 0;
    }
    if (buf_size > 0) {
        buf[0] = '\0';
    }
    if (meta == NULL) {
        return 0;
    }
    MetaState copy = *meta;
    SaveField fields[SAVE_FIELD_CAP];
    const size_t count = build_save_fields(&copy, fields);
    size_t length = 0;
    for (size_t i = 0; i < count; ++i) {
        const bool fits = length < buf_size;
        const int n =
            write_save_field(&fields[i], fits ? buf + length : NULL, fits ? buf_size - length : 0);
        if (n < 0) {
            if (buf_size > 0) {
                buf[0] = '\0';
            }
            return 0;
        }
        length += (size_t)n;
    }
    return length;
}

static bool read_save_mask(const SaveField *field, const char *number)
{
    if (number[0] == '-') {
        return false;
    }
    const bool hex = number[0] == '0' && (number[1] == 'x' || number[1] == 'X');
    char *end;
    const uint64_t bits = strtoull(number, &end, hex ? 16 : 10);
    if (*end != '\0') {
        return false;
    }
    if (field->kind == RELIC_MASK) {
        *field->dest.u64 = bits & UNLOCKABLE_RELICS_MASK;
    } else if (field->kind == BITS) {
        *field->dest.u32 = (uint32_t)bits & (uint32_t)field->maximum;
    } else {
        *field->dest.u32 = (uint32_t)bits;
    }
    return true;
}

static bool read_save_field(const SaveField *field, TextSpan value)
{
    char number[32];
    const size_t length = (size_t)(value.end - value.begin);
    if (length == 0 || length >= sizeof number || isspace((unsigned char)*value.begin)) {
        return false;
    }
    memcpy(number, value.begin, length);
    number[length] = '\0';
    if (field->kind == RELIC_MASK || field->kind == HINT_MASK || field->kind == BITS) {
        return read_save_mask(field, number);
    }
    char *end;
    /* strtoll also saturates on ERANGE. Apply the field's narrower bounds below. */
    const int64_t parsed = strtoll(number, &end, 10);
    if (*end != '\0') {
        return false;
    }
    switch (field->kind) {
    case VERSION:
        *field->dest.u32 = parsed == META_SAVE_VERSION ? META_SAVE_VERSION : 0;
        break;
    case COUNT:
        *field->dest.i32 = clamp_count(parsed, field->maximum);
        break;
    case BYTE:
        *field->dest.byte = (uint8_t)clamp_count(parsed, field->maximum);
        break;
    case SHAKE:
        *field->dest.byte = parsed < 25 ? 0 : (parsed < 75 ? 50 : 100);
        break;
    case CURSOR_SCALE:
        *field->dest.byte = parsed < 113 ? 100 : (parsed < 138 ? 125 : 150);
        break;
    case TOGGLE:
        *field->dest.toggle = parsed != 0;
        break;
    default:
        return false;
    }
    return true;
}

static bool read_save_line(const SaveField *fields, size_t count, const char *begin,
                           const char *end)
{
    if (begin < end && end[-1] == '\r') {
        --end;
    }
    const TextSpan line = trim_space_tab(begin, end);
    if (line.begin == line.end || *line.begin == '#') {
        return true;
    }
    const char *equal = memchr(line.begin, '=', (size_t)(line.end - line.begin));
    if (equal == NULL) {
        return false;
    }
    const TextSpan key = trim_space_tab(line.begin, equal);
    const size_t length = (size_t)(key.end - key.begin);
    if (length == 0) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        if (strlen(fields[i].key) == length && memcmp(fields[i].key, key.begin, length) == 0) {
            return read_save_field(&fields[i], trim_space_tab(equal + 1, line.end));
        }
    }
    return true; /* Unknown keys may contain arbitrary values. */
}

/* Saves from before the ranks carry clears but no rank keys, and hand-edited ones may disagree
 * with themselves. */
static void reconcile_loaded_meta(MetaState *m)
{
    if (m->clears > 0 && m->rank_cleared < 1) {
        m->rank_cleared = 1;
    }
    for (int32_t b = 0; b < BRUSH_STYLE_COUNT; ++b) {
        m->brush_rank_cleared[b] = clamp_count(m->brush_rank_cleared[b], m->rank_cleared);
    }
    m->rank_selected = clamp_count(m->rank_selected, meta_rank_unlocked(m));
    m->goal_value[META_GOAL_ACT1] = clamp_count(m->goal_value[META_GOAL_ACT1], 3);
    m->goal_value[META_GOAL_ACT2] = m->goal_value[META_GOAL_ACT1];
    if (!meta_daily_date_is_valid(m->daily_date)) {
        m->daily_date = 0;
        m->daily_best = 0;
        m->daily_tries = 0;
    }
}

bool meta_deserialize(MetaState *meta, const char *text)
{
    if (meta == NULL) {
        return false;
    }
    MetaState tmp;
    meta_init_default(&tmp);
    tmp.version = 0; /* A compatible version must appear explicitly. */
    SaveField fields[SAVE_FIELD_CAP];
    const size_t field_count = build_save_fields(&tmp, fields);
    if (text != NULL) {
        while (*text != '\0') {
            const char *end = text + strcspn(text, "\n");
            if (!read_save_line(fields, field_count, text, end)) {
                meta_init_default(meta);
                return false;
            }
            text = *end == '\n' ? end + 1 : end;
        }
        if (tmp.version == META_SAVE_VERSION) {
            reconcile_loaded_meta(&tmp);
            *meta = tmp;
            return true;
        }
    }
    meta_init_default(meta);
    return false;
}
