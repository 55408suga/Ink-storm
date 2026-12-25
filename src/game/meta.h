#ifndef INK_META_H
#define INK_META_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define META_SAVE_VERSION 1
#define META_MAX_CRYSTALS 9999999
#define META_MAX_SCORE 999999999
#define META_MAX_COUNTERS 9999999
#define ENDLESS_MAX_LOOP_N 100
#define META_MAX_ENDLESS_ACTS (ENDLESS_MAX_LOOP_N * 3)
#define META_MAX_BEST_ACT (3 + META_MAX_ENDLESS_ACTS)
#define META_RELIC_UNLOCK_COUNT 6
#define META_HINT_BITS 32
#define META_SERIALIZE_CAP 2560
#define META_MAX_RANK 10
#define META_MAX_MERCY_HP 3
/* A defeat below this many kills is an abandoned start, not a loss worth consoling. */
#define META_MERCY_MIN_KILLS 10
#define META_GOALS_PER_CATEGORY 6

typedef enum {
    META_UPG_SHRINE_HP = 0,
    META_UPG_INK_MAX,
    META_UPG_REROLLS,
    META_UPG_INK_REGEN,
    META_UPG_START_CARD, /* Lv1: open with one half of an 奥義 recipe, Lv2: with both halves */
    META_UPG_COUNT
} MetaUpgradeKind;

typedef enum {
    BRUSH_STYLE_HEAVY = 0,
    BRUSH_STYLE_EMBER,
    BRUSH_STYLE_QUILL,
    BRUSH_STYLE_COUNT
} BrushStyleId;

/* 願掛け. Append only: goals_done_mask stores these values as bit positions. Six per category. */
typedef enum {
    META_GOAL_FIRST_RUN = 0,
    META_GOAL_FIRST_ENSO,
    META_GOAL_FIRST_JUST,
    META_GOAL_ACT1,
    META_GOAL_ACT2,
    META_GOAL_CLEAR,
    META_GOAL_ENSO_FIVE,
    META_GOAL_JUST_RUN,
    META_GOAL_DARUMA,
    META_GOAL_FLAWLESS,
    META_GOAL_CHAIN,
    META_GOAL_CATACLYSM,
    META_GOAL_TREASURE,
    META_GOAL_YOKAI_SOME,
    META_GOAL_YOKAI_ALL,
    META_GOAL_OUGI_FIRST,
    META_GOAL_OUGI_ALL,
    META_GOAL_OMEN_ALL,
    META_GOAL_KILLS,
    META_GOAL_SEALED,
    META_GOAL_THREE_BRUSHES,
    META_GOAL_RANK_FIVE,
    META_GOAL_RANK_TEN,
    META_GOAL_DAILY,
    META_GOAL_COUNT
} MetaGoalId;

typedef enum {
    META_GOAL_CAT_FIRST_STEPS = 0,
    META_GOAL_CAT_MASTERY,
    META_GOAL_CAT_DISCOVERY,
    META_GOAL_CAT_DEVOTION,
    META_GOAL_CAT_COUNT
} MetaGoalCategory;

typedef enum { UI_LANG_AUTO = 0, UI_LANG_JA, UI_LANG_EN, UI_LANG_COUNT } UiLangMode;

typedef struct {
    uint8_t master_vol;
    uint8_t bgm_vol;
    uint8_t se_vol;
    uint8_t shake_scale;
    bool post_shader_on;
    bool hints_on;
    uint8_t ui_lang;      /* UiLangMode (0=AUTO, 1=JA, 2=EN), default UI_LANG_AUTO (0) */
    bool reduce_flash;    /* Suppress screen-wide flashing, default false */
    uint8_t cursor_scale; /* 100 / 125 / 150, default 100 */
    bool fullscreen;      /* Borderless fullscreen mode, default false */
} SettingsState;

typedef struct {
    uint32_t version;
    int32_t ink_crystals;
    uint8_t upgrade_lv[META_UPG_COUNT];
    uint64_t unlocked_relic_mask;
    int32_t best_score;
    int32_t best_act;
    int32_t runs_played;
    int32_t clears;
    uint32_t seen_hints_mask;
    SettingsState settings;

    int32_t rank_cleared;  /* highest cleared 位階 + 1; 0 before the first clear */
    int32_t rank_selected; /* 0..meta_rank_unlocked() */
    int32_t loss_streak;
    int32_t brush_best_score[BRUSH_STYLE_COUNT];
    int32_t brush_rank_cleared[BRUSH_STYLE_COUNT]; /* + 1, like rank_cleared */
    uint32_t goals_done_mask;                      /* bit per MetaGoalId, reward already paid */
    int32_t goal_value[META_GOAL_COUNT]; /* best single run or running total; 0 when derived */
    uint32_t yokai_mask, ougi_mask, omen_mask;
    int32_t daily_date; /* YYYYMMDD the daily record below belongs to; 0 before the first */
    int32_t daily_best;
    int32_t daily_tries;
    int32_t daily_days; /* distinct days with at least one settled daily run */
} MetaState;

typedef struct {
    uint64_t seed;
    BrushStyleId brush_style;
    uint8_t meta_upgrade_lv[META_UPG_COUNT];
    uint64_t unlocked_relic_mask;
    int32_t endless_loop; /* 0 for the main run, 1 for the first endless loop. */
    int32_t rank;         /* 位階 0..META_MAX_RANK; each step adds one standing hardship. */
    int32_t mercy_hp;     /* Extra shrine HP after consecutive defeats, 0..META_MAX_MERCY_HP. */
    bool daily;           /* 日替わりの巻: date-seeded run scored on its own table. */
} RunConfig;

typedef struct {
    int32_t acts_cleared; /* Main campaign only. */
    int32_t endless_acts_cleared;
    int32_t reached_act; /* Includes endless acts, starting at act 4. */
    int32_t kills;
    int32_t max_chain;
    int32_t thunderbursts;
    int32_t cataclysms;
    int32_t score;
    bool cleared;
    bool crystal_bonus_x15;
    int32_t bonus_crystals;

    BrushStyleId brush_style;
    int32_t rank;
    bool daily;
    float crystal_mul; /* 位階 and 凶兆 payout; anything at or below 1 pays the plain amount */
    int32_t enso_count, enso_captures, enso_best_capture;
    int32_t just_deflects, layer_pops, flawless_waves, treasure_caught;
    uint32_t kill_mask, ougi_mask, omen_mask;
} MetaRunResult;

typedef struct {
    int32_t from_acts, from_kills, from_chain, from_reactions, from_endless;
    int32_t from_bonus;
    int32_t total_crystals; /* the run's own earnings; goal rewards are paid on top */
    int32_t from_rank;
    int32_t from_goals;
    uint32_t goals_earned; /* bit per MetaGoalId completed by this settlement */
    int32_t rank_opened;   /* 位階 this clear unlocked, 0 when none */
    bool record_score, record_brush, record_act, record_daily;
} MetaSettleBreakdown;

typedef struct {
    bool is_relic;
    int32_t index; /* MetaUpgradeKind or relic slot */
    int32_t cost;
} MetaShopItem;

void meta_init_default(MetaState *meta);
SettingsState meta_settings_default(void);

uint8_t meta_upgrade_max_level(MetaUpgradeKind kind);
int32_t meta_upgrade_next_cost(const MetaState *meta, MetaUpgradeKind kind);
bool meta_buy_upgrade(MetaState *meta, MetaUpgradeKind kind);
int32_t meta_relic_unlock_cost(uint32_t slot);
bool meta_is_relic_unlocked(const MetaState *meta, uint32_t slot);
bool meta_buy_relic_unlock(MetaState *meta, uint32_t slot);
/* Cheapest item still for sale; false once everything is bought. */
bool meta_next_purchase(const MetaState *meta, MetaShopItem *out);
int32_t meta_affordable_count(const MetaState *meta);

/* The goals a run reached so far, for live notices. Goals that count finished runs stay out. */
uint32_t meta_goals_reached(const MetaState *meta, const MetaRunResult *res);
bool meta_goal_is_done(const MetaState *meta, MetaGoalId id);
int32_t meta_goal_progress(const MetaState *meta, MetaGoalId id);
int32_t meta_goal_target(MetaGoalId id);
int32_t meta_goal_reward(MetaGoalId id);
MetaGoalCategory meta_goal_category(MetaGoalId id);
int32_t meta_goals_done_count(const MetaState *meta);
/* Fills out with up to cap unfinished goals, closest to completion first. */
int32_t meta_nearest_goals(const MetaState *meta, MetaGoalId *out, int32_t cap);
/* Yokai kinds the 図鑑 goals still wait for, as a bit per EnemyDefId. */
uint32_t meta_missing_yokai_mask(const MetaState *meta);

int32_t meta_rank_unlocked(const MetaState *meta);
bool meta_select_rank(MetaState *meta, int32_t rank);
int32_t meta_mercy_hp(const MetaState *meta);

MetaSettleBreakdown meta_calc_crystals(const MetaRunResult *res);
/* Each run owns a flag initialized to false. Only its first settlement pays out. */
bool meta_settle_result(MetaState *meta, const MetaRunResult *res, bool *run_settled_flag,
                        MetaSettleBreakdown *out_breakdown);

/* Settles a copy, so screens can show the outcome before the run is committed. */
MetaSettleBreakdown meta_preview_settlement(const MetaState *meta, const MetaRunResult *res,
                                            MetaState *out_after);

/* 日替わりの巻: everything follows from the calendar date the app passes in. */
bool meta_daily_date_is_valid(int32_t yyyymmdd);
int32_t meta_daily_rank(int32_t yyyymmdd);
BrushStyleId meta_daily_brush(int32_t yyyymmdd);
RunConfig meta_daily_run_config(int32_t yyyymmdd);
/* Starts a fresh daily record for any other valid date, earlier ones included: refusing to go back
 * would leave a player whose clock once ran ahead stuck on that day's scroll. */
void meta_open_daily(MetaState *meta, int32_t yyyymmdd);

RunConfig meta_build_run_config(const MetaState *meta, BrushStyleId style, uint64_t seed);
RunConfig meta_run_config_preset(BrushStyleId style, uint64_t seed);
bool meta_is_hint_seen(const MetaState *meta, uint32_t hint_bit);
void meta_mark_hint_seen(MetaState *meta, uint32_t hint_bit);

/* Returns the required byte count excluding NUL, including when buf is NULL. */
size_t meta_serialize(const MetaState *meta, char *buf, size_t buf_size);
/* Invalid input resets the entire destination to the defaults. */
bool meta_deserialize(MetaState *meta, const char *text);

#endif
