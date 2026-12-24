#include "core.h"
#include "game.h"
#include "meta.h"
#include "roguelike/ougi.h"
#include "unity.h"

#include <string.h>

void setUp(void) {}

void tearDown(void) {}

static uint32_t goal_bit(MetaGoalId id) { return UINT32_C(1) << (unsigned)id; }

static MetaState fresh_meta(void)
{
    MetaState meta;
    meta_init_default(&meta);
    return meta;
}

static MetaSettleBreakdown settle(MetaState *meta, MetaRunResult run)
{
    bool settled = false;
    MetaSettleBreakdown out = {0};
    TEST_ASSERT_TRUE(meta_settle_result(meta, &run, &settled, &out));
    return out;
}

static MetaRunResult clear_run(BrushStyleId brush, int32_t rank)
{
    return (MetaRunResult){.acts_cleared = 3,
                           .reached_act = 3,
                           .kills = 100,
                           .cleared = true,
                           .brush_style = brush,
                           .rank = rank};
}

static MetaRunResult lost_run(void) { return (MetaRunResult){.reached_act = 1, .kills = 30}; }

static void test_every_goal_has_a_target_a_reward_and_a_category(void)
{
    int32_t per_category[META_GOAL_CAT_COUNT] = {0};
    for (int32_t i = 0; i < META_GOAL_COUNT; ++i) {
        const MetaGoalId id = (MetaGoalId)i;
        TEST_ASSERT_GREATER_THAN_INT32(0, meta_goal_target(id));
        TEST_ASSERT_GREATER_THAN_INT32(0, meta_goal_reward(id));
        TEST_ASSERT_LESS_THAN(META_GOAL_CAT_COUNT, meta_goal_category(id));
        ++per_category[meta_goal_category(id)];
    }
    for (int32_t c = 0; c < META_GOAL_CAT_COUNT; ++c) {
        TEST_ASSERT_EQUAL_INT32(META_GOALS_PER_CATEGORY, per_category[c]);
    }
    TEST_ASSERT_EQUAL_INT32(0, meta_goal_target(META_GOAL_COUNT));
    TEST_ASSERT_EQUAL_INT32(0, meta_goal_reward((MetaGoalId)-1));
    TEST_ASSERT_EQUAL_INT(META_GOAL_CAT_COUNT, meta_goal_category(META_GOAL_COUNT));
}

static void test_each_goal_completes_from_the_run_that_meets_it(void)
{
    const struct {
        MetaGoalId goal;
        MetaRunResult just_short, enough;
    } cases[] = {
        {META_GOAL_FIRST_ENSO, {.just_deflects = 3}, {.enso_count = 1}},
        {META_GOAL_FIRST_JUST, {.enso_count = 3}, {.just_deflects = 1}},
        {META_GOAL_ACT1, {.reached_act = 1}, {.acts_cleared = 1, .reached_act = 1}},
        {META_GOAL_ACT2, {.acts_cleared = 1, .reached_act = 2}, {.acts_cleared = 2}},
        {META_GOAL_CLEAR, {.acts_cleared = 2}, {.acts_cleared = 3, .cleared = true}},
        {META_GOAL_ENSO_FIVE,
         {.enso_best_capture = 4, .enso_captures = 60},
         {.enso_best_capture = 5}},
        {META_GOAL_JUST_RUN, {.just_deflects = 39}, {.just_deflects = 40}},
        {META_GOAL_DARUMA, {.layer_pops = 4}, {.layer_pops = 5}},
        {META_GOAL_FLAWLESS, {.flawless_waves = 3}, {.flawless_waves = 4}},
        {META_GOAL_CHAIN, {.max_chain = 19}, {.max_chain = 20}},
        {META_GOAL_CATACLYSM, {.cataclysms = 4}, {.cataclysms = 5}},
        {META_GOAL_TREASURE, {.kills = 40}, {.treasure_caught = 1}},
        {META_GOAL_YOKAI_SOME, {.kill_mask = 0x7ff}, {.kill_mask = 0xfff | 0x1000}},
        {META_GOAL_OUGI_FIRST, {.omen_mask = 0x7f}, {.ougi_mask = 0x10}},
        {META_GOAL_OUGI_ALL, {.ougi_mask = 0x7f}, {.ougi_mask = 0xff}},
        {META_GOAL_OMEN_ALL, {.omen_mask = 0x3f}, {.omen_mask = 0x7e}},
        {META_GOAL_KILLS, {.kills = 999}, {.kills = 1000}},
        {META_GOAL_SEALED, {.enso_captures = 299}, {.enso_captures = 300}},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        const uint32_t bit = goal_bit(cases[i].goal);
        MetaState meta = fresh_meta();
        TEST_ASSERT_EQUAL_HEX32(0u, meta_goals_reached(&meta, &cases[i].just_short) & bit);
        TEST_ASSERT_EQUAL_HEX32(0u, settle(&meta, cases[i].just_short).goals_earned & bit);
        TEST_ASSERT_FALSE(meta_goal_is_done(&meta, cases[i].goal));

        meta = fresh_meta();
        TEST_ASSERT_EQUAL_HEX32(bit, meta_goals_reached(&meta, &cases[i].enough) & bit);
        TEST_ASSERT_EQUAL_HEX32(bit, settle(&meta, cases[i].enough).goals_earned & bit);
        TEST_ASSERT_TRUE(meta_goal_is_done(&meta, cases[i].goal));
        TEST_ASSERT_EQUAL_INT32(meta_goal_target(cases[i].goal),
                                meta_goal_progress(&meta, cases[i].goal));
    }
}

static void test_a_goal_pays_its_reward_exactly_once(void)
{
    MetaState meta = fresh_meta();
    const MetaRunResult run = {.enso_count = 2};
    const MetaSettleBreakdown first = settle(&meta, run);
    TEST_ASSERT_EQUAL_HEX32(goal_bit(META_GOAL_FIRST_RUN) | goal_bit(META_GOAL_FIRST_ENSO),
                            first.goals_earned);
    const int32_t paid =
        meta_goal_reward(META_GOAL_FIRST_RUN) + meta_goal_reward(META_GOAL_FIRST_ENSO);
    TEST_ASSERT_EQUAL_INT32(paid, first.from_goals);
    TEST_ASSERT_EQUAL_INT32(0, first.total_crystals);
    TEST_ASSERT_EQUAL_INT32(paid, meta.ink_crystals);
    TEST_ASSERT_EQUAL_INT32(2, meta_goals_done_count(&meta));

    const MetaSettleBreakdown second = settle(&meta, run);
    TEST_ASSERT_EQUAL_HEX32(0u, second.goals_earned);
    TEST_ASSERT_EQUAL_INT32(paid, meta.ink_crystals);
}

static void test_totals_add_up_across_runs_while_bests_do_not(void)
{
    MetaState meta = fresh_meta();
    for (int32_t i = 0; i < 3; ++i) {
        (void)settle(&meta, (MetaRunResult){.kills = 300, .max_chain = 9});
    }
    TEST_ASSERT_EQUAL_INT32(900, meta_goal_progress(&meta, META_GOAL_KILLS));
    TEST_ASSERT_EQUAL_INT32(9, meta_goal_progress(&meta, META_GOAL_CHAIN));
    (void)settle(&meta, (MetaRunResult){.kills = 100});
    TEST_ASSERT_TRUE(meta_goal_is_done(&meta, META_GOAL_KILLS));
}

static void test_live_check_leaves_finished_run_goals_and_the_save_alone(void)
{
    const MetaState before = fresh_meta();
    MetaState meta = before;
    const MetaRunResult run = {.daily = true, .enso_count = 1};
    meta.daily_days = 6;
    const uint32_t reached = meta_goals_reached(&meta, &run);
    TEST_ASSERT_EQUAL_HEX32(goal_bit(META_GOAL_FIRST_ENSO), reached);
    TEST_ASSERT_EQUAL_INT32(before.runs_played, meta.runs_played);
    TEST_ASSERT_EQUAL_HEX32(0u, meta.goals_done_mask);
    TEST_ASSERT_EQUAL_HEX32(0u, meta_goals_reached(NULL, &run));
    TEST_ASSERT_EQUAL_HEX32(0u, meta_goals_reached(&meta, NULL));
}

static void test_all_yokai_goal_ignores_dragon_orbs_and_reports_the_rest(void)
{
    MetaState meta = fresh_meta();
    const uint32_t all = (UINT32_C(1) << ENEMY_DEF_COUNT) - 1u;
    meta.yokai_mask = all & ~(UINT32_C(1) << ENEMY_BOSS_RYU_ORB) & ~(UINT32_C(1) << ENEMY_TANUKI);
    TEST_ASSERT_EQUAL_HEX32(UINT32_C(1) << ENEMY_TANUKI, meta_missing_yokai_mask(&meta));
    TEST_ASSERT_EQUAL_INT32(meta_goal_target(META_GOAL_YOKAI_ALL) - 1,
                            meta_goal_progress(&meta, META_GOAL_YOKAI_ALL));
    const MetaSettleBreakdown out =
        settle(&meta, (MetaRunResult){.kill_mask = UINT32_C(1) << ENEMY_TANUKI});
    TEST_ASSERT_BITS_HIGH(goal_bit(META_GOAL_YOKAI_ALL), out.goals_earned);
    TEST_ASSERT_EQUAL_HEX32(0u, meta_missing_yokai_mask(&meta));
}

static void test_clearing_the_highest_rank_opens_the_next(void)
{
    MetaState meta = fresh_meta();
    TEST_ASSERT_EQUAL_INT32(0, meta_rank_unlocked(&meta));
    TEST_ASSERT_FALSE(meta_select_rank(&meta, 1));

    TEST_ASSERT_EQUAL_INT32(1, settle(&meta, clear_run(BRUSH_STYLE_EMBER, 0)).rank_opened);
    TEST_ASSERT_EQUAL_INT32(1, meta_rank_unlocked(&meta));
    TEST_ASSERT_EQUAL_INT32(1, meta.rank_selected);
    TEST_ASSERT_EQUAL_INT32(1, meta.brush_rank_cleared[BRUSH_STYLE_EMBER]);
    TEST_ASSERT_EQUAL_INT32(0, meta.brush_rank_cleared[BRUSH_STYLE_HEAVY]);

    TEST_ASSERT_TRUE(meta_select_rank(&meta, 0));
    TEST_ASSERT_EQUAL_INT32(0, settle(&meta, clear_run(BRUSH_STYLE_EMBER, 0)).rank_opened);
    TEST_ASSERT_EQUAL_INT32(0, meta.rank_selected);
    TEST_ASSERT_EQUAL_INT32(0, settle(&meta, lost_run()).rank_opened);

    for (int32_t rank = 1; rank <= META_MAX_RANK; ++rank) {
        (void)settle(&meta, clear_run(BRUSH_STYLE_HEAVY, rank));
        TEST_ASSERT_EQUAL_INT32(rank >= 5 ? 5 : rank,
                                meta_goal_progress(&meta, META_GOAL_RANK_FIVE));
    }
    TEST_ASSERT_EQUAL_INT32(META_MAX_RANK, meta_rank_unlocked(&meta));
    TEST_ASSERT_TRUE(meta_goal_is_done(&meta, META_GOAL_RANK_TEN));
    TEST_ASSERT_EQUAL_INT32(0, settle(&meta, clear_run(BRUSH_STYLE_HEAVY, 10)).rank_opened);
}

static void test_a_hard_daily_clear_opens_one_rank_not_all_below_it(void)
{
    MetaState meta = fresh_meta();
    MetaRunResult run = clear_run(BRUSH_STYLE_QUILL, 4);
    run.daily = true;
    TEST_ASSERT_EQUAL_INT32(1, settle(&meta, run).rank_opened);
    TEST_ASSERT_EQUAL_INT32(1, meta_rank_unlocked(&meta));
    TEST_ASSERT_EQUAL_INT32(1, meta.brush_rank_cleared[BRUSH_STYLE_QUILL]);
    TEST_ASSERT_EQUAL_INT32(0, meta.rank_selected);
}

static void test_mercy_grows_with_consecutive_losses_and_a_clear_ends_it(void)
{
    const int32_t expected[] = {0, 1, 2, 3, 3};
    MetaState meta = fresh_meta();
    TEST_ASSERT_EQUAL_INT32(0, meta_mercy_hp(&meta));
    for (size_t i = 0; i < sizeof expected / sizeof expected[0]; ++i) {
        (void)settle(&meta, lost_run());
        TEST_ASSERT_EQUAL_INT32(expected[i], meta_mercy_hp(&meta));
    }
    TEST_ASSERT_EQUAL_INT32(3, meta_build_run_config(&meta, BRUSH_STYLE_HEAVY, 1).mercy_hp);

    const int32_t streak = meta.loss_streak;
    (void)settle(&meta, (MetaRunResult){.kills = META_MERCY_MIN_KILLS - 1});
    (void)settle(&meta, (MetaRunResult){.kills = 50, .daily = true});
    TEST_ASSERT_EQUAL_INT32(streak, meta.loss_streak);

    (void)settle(&meta, clear_run(BRUSH_STYLE_HEAVY, 0));
    TEST_ASSERT_EQUAL_INT32(0, meta_mercy_hp(&meta));
}

static void test_records_are_kept_per_brush_and_flagged(void)
{
    MetaState meta = fresh_meta();
    MetaSettleBreakdown out = settle(
        &meta, (MetaRunResult){.score = 500, .reached_act = 2, .brush_style = BRUSH_STYLE_QUILL});
    TEST_ASSERT_TRUE(out.record_score && out.record_brush && out.record_act);
    out = settle(&meta,
                 (MetaRunResult){.score = 300, .reached_act = 1, .brush_style = BRUSH_STYLE_HEAVY});
    TEST_ASSERT_FALSE(out.record_score || out.record_act);
    TEST_ASSERT_TRUE(out.record_brush);
    TEST_ASSERT_EQUAL_INT32(500, meta.brush_best_score[BRUSH_STYLE_QUILL]);
    TEST_ASSERT_EQUAL_INT32(300, meta.brush_best_score[BRUSH_STYLE_HEAVY]);
    TEST_ASSERT_EQUAL_INT32(500, meta.best_score);
}

static void test_daily_config_depends_only_on_the_date(void)
{
    int32_t brushes_seen = 0;
    int32_t brush_mask = 0;
    uint64_t last_seed = 0;
    for (int32_t date = 20261201; date <= 20261231; ++date) {
        const RunConfig cfg = meta_daily_run_config(date);
        const RunConfig again = meta_daily_run_config(date);
        TEST_ASSERT_EQUAL_HEX64(cfg.seed, again.seed);
        TEST_ASSERT_EQUAL_INT(meta_daily_brush(date), cfg.brush_style);
        TEST_ASSERT_EQUAL_INT32(meta_daily_rank(date), cfg.rank);
        TEST_ASSERT_TRUE(cfg.daily);
        TEST_ASSERT_EQUAL_INT32(0, cfg.mercy_hp);
        TEST_ASSERT_INT32_WITHIN(2, 2, cfg.rank);
        TEST_ASSERT_NOT_EQUAL_HEX64(last_seed, cfg.seed);
        for (int32_t k = 0; k < META_UPG_COUNT; ++k) {
            TEST_ASSERT_EQUAL_UINT8(0, cfg.meta_upgrade_lv[k]);
        }
        last_seed = cfg.seed;
        brush_mask |= 1 << (int32_t)cfg.brush_style;
    }
    for (int32_t b = 0; b < BRUSH_STYLE_COUNT; ++b) {
        brushes_seen += (brush_mask >> b) & 1;
    }
    TEST_ASSERT_EQUAL_INT32(BRUSH_STYLE_COUNT, brushes_seen);
}

static void test_daily_record_stays_separate_and_resets_with_the_date(void)
{
    MetaState meta = fresh_meta();
    meta.best_score = 100;
    meta_open_daily(&meta, 20261224);
    MetaRunResult run = {.score = 9000, .daily = true, .reached_act = 3};
    TEST_ASSERT_TRUE(settle(&meta, run).record_daily);
    run.score = 8000;
    TEST_ASSERT_FALSE(settle(&meta, run).record_daily);
    TEST_ASSERT_EQUAL_INT32(100, meta.best_score);
    TEST_ASSERT_EQUAL_INT32(0, meta.brush_best_score[BRUSH_STYLE_HEAVY]);
    TEST_ASSERT_EQUAL_INT32(9000, meta.daily_best);
    TEST_ASSERT_EQUAL_INT32(2, meta.daily_tries);
    TEST_ASSERT_EQUAL_INT32(1, meta.daily_days);

    meta_open_daily(&meta, 20261224);
    TEST_ASSERT_EQUAL_INT32(9000, meta.daily_best);
    meta_open_daily(&meta, 20261340);
    TEST_ASSERT_EQUAL_INT32(20261224, meta.daily_date);
    meta_open_daily(&meta, 20261225);
    TEST_ASSERT_EQUAL_INT32(20261225, meta.daily_date);
    TEST_ASSERT_EQUAL_INT32(0, meta.daily_best);
    (void)settle(&meta, run);
    TEST_ASSERT_EQUAL_INT32(2, meta.daily_days);
}

static void test_nearest_goals_come_closest_first_and_skip_finished_ones(void)
{
    MetaState meta = fresh_meta();
    meta.goals_done_mask = goal_bit(META_GOAL_FIRST_RUN);
    meta.goal_value[META_GOAL_KILLS] = 950;
    meta.goal_value[META_GOAL_CHAIN] = 16;
    meta.goal_value[META_GOAL_FLAWLESS] = 3;
    MetaGoalId out[3];
    TEST_ASSERT_EQUAL_INT32(3, meta_nearest_goals(&meta, out, 3));
    TEST_ASSERT_EQUAL_INT(META_GOAL_KILLS, out[0]);
    TEST_ASSERT_EQUAL_INT(META_GOAL_CHAIN, out[1]);
    TEST_ASSERT_EQUAL_INT(META_GOAL_FLAWLESS, out[2]);

    meta = fresh_meta();
    TEST_ASSERT_EQUAL_INT32(2, meta_nearest_goals(&meta, out, 2));
    TEST_ASSERT_EQUAL_INT(META_GOAL_FIRST_RUN, out[0]);
    TEST_ASSERT_EQUAL_INT(META_GOAL_FIRST_ENSO, out[1]);

    meta.goals_done_mask = (UINT32_C(1) << META_GOAL_COUNT) - 1u;
    TEST_ASSERT_EQUAL_INT32(0, meta_nearest_goals(&meta, out, 3));
}

static void test_preview_matches_the_settlement_without_touching_the_save(void)
{
    MetaState meta = fresh_meta();
    const MetaRunResult run = clear_run(BRUSH_STYLE_HEAVY, 0);
    MetaState after;
    const MetaSettleBreakdown preview = meta_preview_settlement(&meta, &run, &after);
    TEST_ASSERT_EQUAL_INT32(0, meta.runs_played);
    const MetaSettleBreakdown real = settle(&meta, run);
    TEST_ASSERT_EQUAL_INT32(real.total_crystals, preview.total_crystals);
    TEST_ASSERT_EQUAL_INT32(real.from_goals, preview.from_goals);
    TEST_ASSERT_EQUAL_HEX32(real.goals_earned, preview.goals_earned);
    TEST_ASSERT_EQUAL_INT32(meta.ink_crystals, after.ink_crystals);
}

static void test_next_purchase_is_the_cheapest_item_left(void)
{
    MetaState meta = fresh_meta();
    MetaShopItem item;
    TEST_ASSERT_TRUE(meta_next_purchase(&meta, &item));
    TEST_ASSERT_FALSE(item.is_relic);
    TEST_ASSERT_EQUAL_INT32(40, item.cost);
    TEST_ASSERT_EQUAL_INT32(0, meta_affordable_count(&meta));
    meta.ink_crystals = 60;
    TEST_ASSERT_EQUAL_INT32(3, meta_affordable_count(&meta));

    for (int32_t k = 0; k < META_UPG_COUNT; ++k) {
        meta.upgrade_lv[k] = meta_upgrade_max_level((MetaUpgradeKind)k);
    }
    TEST_ASSERT_TRUE(meta_next_purchase(&meta, &item));
    TEST_ASSERT_TRUE(item.is_relic);
    meta.unlocked_relic_mask = (UINT64_C(1) << META_RELIC_UNLOCK_COUNT) - 1u;
    TEST_ASSERT_FALSE(meta_next_purchase(&meta, &item));
}

static void test_save_rejects_values_that_disagree_with_each_other(void)
{
    MetaState meta;
    TEST_ASSERT_TRUE(meta_deserialize(&meta,
                                      "version=1\nclears=0\nrank_cleared=3\nrank_selected=9\n"
                                      "rank_cleared_heavy=8\ngoals_done_mask=0xffffffff\n"
                                      "yokai_mask=0xffffffff\nougi_mask=0xffff\n"
                                      "omen_mask=0xffff\ndaily_date=20269999\n"
                                      "daily_best=500\ndaily_tries=2\ndaily_days=4\n"));
    TEST_ASSERT_EQUAL_INT32(3, meta.rank_selected);
    TEST_ASSERT_EQUAL_INT32(3, meta.brush_rank_cleared[BRUSH_STYLE_HEAVY]);
    TEST_ASSERT_EQUAL_HEX32((UINT32_C(1) << META_GOAL_COUNT) - 1u, meta.goals_done_mask);
    TEST_ASSERT_EQUAL_HEX32((UINT32_C(1) << ENEMY_DEF_COUNT) - 1u, meta.yokai_mask);
    TEST_ASSERT_EQUAL_HEX32((UINT32_C(1) << OUGI_COUNT) - 1u, meta.ougi_mask);
    TEST_ASSERT_EQUAL_HEX32((UINT32_C(1) << OMEN_COUNT) - 1u, meta.omen_mask);
    TEST_ASSERT_EQUAL_INT32(0, meta.daily_date);
    TEST_ASSERT_EQUAL_INT32(0, meta.daily_best);
    TEST_ASSERT_EQUAL_INT32(4, meta.daily_days);
}

static void test_a_save_from_before_the_goals_keeps_its_progress(void)
{
    MetaState meta;
    TEST_ASSERT_TRUE(meta_deserialize(&meta, "version=1\nbest_act=3\nruns_played=9\nclears=2\n"));
    TEST_ASSERT_EQUAL_INT32(1, meta_rank_unlocked(&meta));
    TEST_ASSERT_EQUAL_INT32(0, meta.rank_selected);
    TEST_ASSERT_EQUAL_INT32(2, meta_goal_progress(&meta, META_GOAL_ACT2));
    const uint32_t old_feats = goal_bit(META_GOAL_FIRST_RUN) | goal_bit(META_GOAL_ACT1) |
                               goal_bit(META_GOAL_ACT2) | goal_bit(META_GOAL_CLEAR);
    TEST_ASSERT_BITS_HIGH(old_feats, settle(&meta, lost_run()).goals_earned);
}

static void test_largest_save_fits_the_serialize_cap(void)
{
    MetaState meta = fresh_meta();
    meta.ink_crystals = meta.best_score = meta.runs_played = meta.clears = INT32_MIN;
    meta.best_act = meta.rank_cleared = meta.rank_selected = meta.loss_streak = INT32_MIN;
    for (int32_t b = 0; b < BRUSH_STYLE_COUNT; ++b) {
        meta.brush_best_score[b] = meta.brush_rank_cleared[b] = INT32_MIN;
    }
    for (int32_t i = 0; i < META_GOAL_COUNT; ++i) {
        meta.goal_value[i] = INT32_MIN;
    }
    meta.daily_date = meta.daily_best = meta.daily_tries = meta.daily_days = INT32_MIN;
    TEST_ASSERT_LESS_THAN_size_t(META_SERIALIZE_CAP, meta_serialize(&meta, NULL, 0));
}

static void test_run_result_carries_what_the_goals_read(void)
{
    RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_QUILL, UINT64_C(5));
    cfg.rank = 4;
    cfg.daily = true;
    GameState *g = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(g);
    (void)game_push_event(g, (GameEvent){.type = EV_LAYER_POP, .value = 2});
    (void)game_push_event(g, (GameEvent){.type = EV_LAYER_POP, .value = 1});
    (void)game_push_event(g, (GameEvent){.type = EV_OMEN_PICK, .value = OMEN_BLOOD_MOON});
    (void)game_push_event(g, (GameEvent){.type = EV_OMEN_PICK, .value = OMEN_COUNT});
    g->run.stats.enso_best_capture = 6;
    g->run.stats.just_deflects = 7;
    g->internal.diff.crystal_mul = 1.5f;
    TEST_ASSERT_TRUE(roguelike_grant_ougi(g, OUGI_INK_DRAGON));
    const MetaRunResult res = game_run_result(g);
    TEST_ASSERT_EQUAL_INT(BRUSH_STYLE_QUILL, res.brush_style);
    TEST_ASSERT_EQUAL_INT32(4, res.rank);
    TEST_ASSERT_TRUE(res.daily);
    TEST_ASSERT_EQUAL_FLOAT(1.5f, res.crystal_mul);
    TEST_ASSERT_EQUAL_INT32(2, res.layer_pops);
    TEST_ASSERT_EQUAL_HEX32(UINT32_C(1) << OMEN_BLOOD_MOON, res.omen_mask);
    TEST_ASSERT_EQUAL_INT32(6, res.enso_best_capture);
    TEST_ASSERT_EQUAL_INT32(7, res.just_deflects);
    TEST_ASSERT_EQUAL_HEX32(UINT32_C(1) << OUGI_INK_DRAGON, res.ougi_mask);
    game_destroy(g);
}

static void test_start_card_unlock_opens_the_way_to_a_fitting_ougi(void)
{
    for (int32_t b = 0; b < BRUSH_STYLE_COUNT; ++b) {
        for (uint8_t level = 0; level <= 2; ++level) {
            RunConfig cfg = meta_run_config_preset((BrushStyleId)b, UINT64_C(77) + (uint64_t)b);
            cfg.meta_upgrade_lv[META_UPG_START_CARD] = level;
            GameState *a = game_create(&cfg);
            GameState *again = game_create(&cfg);
            TEST_ASSERT_TRUE(a != NULL && again != NULL);
            TEST_ASSERT_EQUAL_INT32(level, a->run.upgrade_count);
            TEST_ASSERT_EQUAL_HEX64(game_hash(a), game_hash(again));
            if (level > 0) {
                const OugiId ougi = game_upgrade_ougi(a->run.upgrades[0].id, NULL);
                TEST_ASSERT_NOT_EQUAL(OUGI_COUNT, ougi);
                TEST_ASSERT_TRUE(game_is_recommended_axis((BrushStyleId)b, game_ougi_axis(ougi)));
                TEST_ASSERT_EQUAL_UINT8(1, a->run.upgrades[0].level);
            }
            if (level == 2) {
                UpgradeId partner = UPG_COUNT;
                (void)game_upgrade_ougi(a->run.upgrades[0].id, &partner);
                TEST_ASSERT_EQUAL_INT(partner, a->run.upgrades[1].id);
            }
            game_init_sandbox(a, &cfg);
            TEST_ASSERT_EQUAL_INT32(0, a->run.upgrade_count);
            game_destroy(again);
            game_destroy(a);
        }
    }
}

static void test_each_recipe_card_knows_its_ougi_and_partner(void)
{
    int32_t halves = 0;
    for (int32_t i = 0; i < (int32_t)UPG_COUNT; ++i) {
        UpgradeId partner = UPG_COUNT;
        const OugiId ougi = game_upgrade_ougi((UpgradeId)i, &partner);
        if (ougi == OUGI_COUNT) {
            continue;
        }
        UpgradeId back = UPG_COUNT;
        TEST_ASSERT_EQUAL_INT(ougi, game_upgrade_ougi(partner, &back));
        TEST_ASSERT_EQUAL_INT(i, back);
        ++halves;
    }
    TEST_ASSERT_EQUAL_INT32(2 * OUGI_COUNT, halves);
}

static void test_treasure_clock_follows_the_tanuki_on_the_field(void)
{
    GameState *g = game_create(NULL);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_EQUAL_FLOAT(-1.0f, game_treasure_time_left(g));
    (void)game_debug_spawn_enemy(g, ENEMY_TANUKI, 200.0f, 200.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 9.0f, game_treasure_time_left(g));
    game_destroy(g);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_every_goal_has_a_target_a_reward_and_a_category);
    RUN_TEST(test_each_goal_completes_from_the_run_that_meets_it);
    RUN_TEST(test_a_goal_pays_its_reward_exactly_once);
    RUN_TEST(test_totals_add_up_across_runs_while_bests_do_not);
    RUN_TEST(test_live_check_leaves_finished_run_goals_and_the_save_alone);
    RUN_TEST(test_all_yokai_goal_ignores_dragon_orbs_and_reports_the_rest);
    RUN_TEST(test_clearing_the_highest_rank_opens_the_next);
    RUN_TEST(test_a_hard_daily_clear_opens_one_rank_not_all_below_it);
    RUN_TEST(test_mercy_grows_with_consecutive_losses_and_a_clear_ends_it);
    RUN_TEST(test_records_are_kept_per_brush_and_flagged);
    RUN_TEST(test_daily_config_depends_only_on_the_date);
    RUN_TEST(test_daily_record_stays_separate_and_resets_with_the_date);
    RUN_TEST(test_nearest_goals_come_closest_first_and_skip_finished_ones);
    RUN_TEST(test_preview_matches_the_settlement_without_touching_the_save);
    RUN_TEST(test_next_purchase_is_the_cheapest_item_left);
    RUN_TEST(test_save_rejects_values_that_disagree_with_each_other);
    RUN_TEST(test_a_save_from_before_the_goals_keeps_its_progress);
    RUN_TEST(test_largest_save_fits_the_serialize_cap);
    RUN_TEST(test_run_result_carries_what_the_goals_read);
    RUN_TEST(test_start_card_unlock_opens_the_way_to_a_fitting_ougi);
    RUN_TEST(test_each_recipe_card_knows_its_ougi_and_partner);
    RUN_TEST(test_treasure_clock_follows_the_tanuki_on_the_field);
    return UNITY_END();
}
