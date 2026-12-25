#include "roguelike/rewards.h"

#include "core.h"
#include "roguelike/hints.h"
#include "roguelike/omens.h"
#include "roguelike/ougi.h"
#include "roguelike/relics.h"
#include "roguelike/upgrades.h"
#include "roguelike/waves.h"

#include <stddef.h>
#include <string.h>

#define GOLD_CARD_CHANCE 0.06f

static bool already_chosen(const RewardOffer *offer, UpgradeId id)
{
    for (int32_t i = 0; i < offer->choice_count; ++i) {
        if (!offer->choice_is_ougi[i] && offer->choice_ids[i] == (int32_t)id) {
            return true;
        }
    }
    return false;
}

static void copy_pool(UpgradeId dst[UPG_COUNT], const UpgradeId src[UPG_COUNT], int32_t count)
{
    for (int32_t i = 0; i < count; ++i) {
        dst[i] = src[i];
    }
}

static bool id_in_list(const int32_t *ids, int32_t n, int32_t id)
{
    for (int32_t i = 0; i < n; ++i) {
        if (ids[i] == id) {
            return true;
        }
    }
    return false;
}

static bool upgrade_offerable(const GameState *g, UpgradeId id)
{
    return game_upgrade_level(g, id) < game_upgrade_max_level(id);
}

static bool relic_offerable(const GameState *g, RelicId id)
{
    return game_is_relic_unlocked(g, id) && !game_has_relic(g, id);
}

/* Builds the candidate pool, leaving out `exclude` unless that would shrink the pool below a
 * full offer; excluded ids are then restored in order so a reroll still fills every slot. */
static int32_t build_upgrade_pool(const GameState *g, const int32_t *exclude, int32_t n_exclude,
                                  UpgradeId out[UPG_COUNT])
{
    int32_t count = 0;
    int32_t eligible = 0;
    for (int32_t i = 0; i < (int32_t)UPG_COUNT; ++i) {
        const UpgradeId id = (UpgradeId)i;
        if (!upgrade_offerable(g, id)) {
            continue;
        }
        ++eligible;
        if (!id_in_list(exclude, n_exclude, i)) {
            out[count++] = id;
        }
    }
    const int32_t want = eligible < GAME_MAX_REWARD_CHOICES ? eligible : GAME_MAX_REWARD_CHOICES;
    for (int32_t k = 0; k < n_exclude && count < want; ++k) {
        const int32_t id = exclude[k];
        if (id >= 0 && id < (int32_t)UPG_COUNT && upgrade_offerable(g, (UpgradeId)id)) {
            out[count++] = (UpgradeId)id;
        }
    }
    return count;
}

static UpgradeAxis offer_choice_axis(const RewardOffer *offer, int32_t slot)
{
    return offer->choice_is_ougi[slot] ? game_ougi_axis((OugiId)offer->choice_ids[slot])
                                       : game_upgrade_axis((UpgradeId)offer->choice_ids[slot]);
}

static int32_t count_ready_ougi(const GameState *g)
{
    int32_t n = 0;
    for (int32_t i = 0; i < (int32_t)OUGI_COUNT; ++i) {
        n += game_ougi_ready(g, (OugiId)i) ? 1 : 0;
    }
    return n;
}

/* Readiness comes from the owned cards, so an 奥義 passed over simply waits for its next turn. */
static void offer_ready_ougi(GameState *g)
{
    RewardOffer *offer = &g->run.reward;
    for (int32_t k = 0; k < (int32_t)OUGI_COUNT; ++k) {
        const int32_t id = (g->internal.ougi_offer_next + k) % (int32_t)OUGI_COUNT;
        if (game_ougi_ready(g, (OugiId)id)) {
            offer->choice_ids[0] = id;
            offer->choice_next_level[0] = 1u;
            offer->choice_is_ougi[0] = true;
            offer->choice_count = 1;
            g->internal.ougi_offer_next = (id + 1) % (int32_t)OUGI_COUNT;
            return;
        }
    }
}

static bool can_be_gold(const GameState *g, UpgradeId id)
{
    return game_upgrade_level(g, id) + 2 <= game_upgrade_max_level(id);
}

static bool offer_has_gold_candidate(const GameState *g)
{
    const RewardOffer *offer = &g->run.reward;
    for (int32_t i = 0; i < offer->choice_count; ++i) {
        if (!offer->choice_is_ougi[i] && can_be_gold(g, (UpgradeId)offer->choice_ids[i])) {
            return true;
        }
    }
    return false;
}

static bool offer_shows_gold(const RewardOffer *offer)
{
    for (int32_t i = 0; i < GAME_MAX_REWARD_CHOICES; ++i) {
        if (offer->choice_gold[i]) {
            return true;
        }
    }
    return false;
}

static void gild_one_card(GameState *g)
{
    RewardOffer *offer = &g->run.reward;
    int32_t slots[GAME_MAX_REWARD_CHOICES];
    int32_t n = 0;
    for (int32_t i = 0; i < offer->choice_count; ++i) {
        if (!offer->choice_is_ougi[i] && can_be_gold(g, (UpgradeId)offer->choice_ids[i])) {
            slots[n++] = i;
        }
    }
    if (n > 0) {
        const int32_t slot = slots[ink_rng_next(&g->rng) % (uint64_t)n];
        offer->choice_gold[slot] = true;
        ++offer->choice_next_level[slot];
    }
}

/* Raises cards that advance an 奥義 recipe whose other half the player already holds: twice as
 * likely to join the deck, three times as likely to be finished once owned. */
static uint32_t recipe_weight_mul(const GameState *g, UpgradeId id)
{
    const uint8_t level = game_upgrade_level(g, id);
    if (level >= GAME_OUGI_RECIPE_LEVEL) {
        return 1u;
    }
    for (int32_t i = 0; i < (int32_t)OUGI_COUNT; ++i) {
        UpgradeId parts[2];
        if (game_ougi_recipe((OugiId)i, parts) && (parts[0] == id || parts[1] == id) &&
            game_upgrade_level(g, parts[0] == id ? parts[1] : parts[0]) > 0) {
            return level > 0 ? 3u : 2u;
        }
    }
    return 1u;
}

static uint32_t offer_weight(const GameState *g, UpgradeId id)
{
    const uint32_t base =
        game_is_recommended_axis(g->config.brush_style, game_upgrade_axis(id)) ? 3u : 2u;
    return base * recipe_weight_mul(g, id);
}

typedef struct {
    const int32_t *exclude;
    int32_t n_exclude;
    bool force_gold;
} OfferRequest;

static void generate_upgrade_offer(GameState *g, OfferRequest req)
{
    const int32_t *exclude = req.exclude;
    const int32_t n_exclude = req.n_exclude;
    RewardOffer *offer = &g->run.reward;
    UpgradeId base[UPG_COUNT];
    const int32_t base_count = build_upgrade_pool(g, exclude, n_exclude, base);

    memset(offer->choice_ids, 0, sizeof offer->choice_ids);
    memset(offer->choice_next_level, 0, sizeof offer->choice_next_level);
    memset(offer->choice_is_ougi, 0, sizeof offer->choice_is_ougi);
    memset(offer->choice_gold, 0, sizeof offer->choice_gold);
    offer->choice_count = 0;
    offer_ready_ougi(g);

    if (base_count == 0 && offer->choice_count == 0) {
        offer->kind = REWARD_KIND_FALLBACK;
        offer->repair_available = true;
        offer->repair_amount = 1;
        offer->crystal_reward = 10;
        ++offer->serial;
        g->internal.first_reward_offered = true;
        return;
    }

    offer->kind = REWARD_KIND_UPGRADE;
    const bool is_first = !g->internal.first_reward_offered;
    const bool boon_gold = g->run.pending_boon == BOON_GOLD_CARD;
    const float gold_roll = ink_rng_f01(&g->rng);
    const bool want_gold = boon_gold || req.force_gold || gold_roll < GOLD_CARD_CHANCE;
    const int32_t first_card = offer->choice_count;

    for (int32_t slot = first_card; slot < GAME_MAX_REWARD_CHOICES; ++slot) {
        UpgradeId pool[UPG_COUNT];
        int32_t pool_count = 0;
        for (int32_t i = 0; i < base_count; ++i) {
            if (!already_chosen(offer, base[i])) {
                pool[pool_count++] = base[i];
            }
        }
        if (pool_count == 0) {
            break;
        }

        /* On reroll, reserve the first card slot for an unseen candidate when any eligible unseen
         * card exists so the slot-2 diversity fallback can never reproduce the exact prior set. */
        if (slot == first_card && exclude != NULL && n_exclude > 0) {
            UpgradeId unseen[UPG_COUNT];
            int32_t unseen_count = 0;
            for (int32_t i = 0; i < pool_count; ++i) {
                if (!id_in_list(exclude, n_exclude, (int32_t)pool[i])) {
                    unseen[unseen_count++] = pool[i];
                }
            }
            if (unseen_count > 0) {
                copy_pool(pool, unseen, unseen_count);
                pool_count = unseen_count;
            }
        }

        /* 2.2: First offer of the run restricts its first card to recommended axes if non-empty. */
        if (is_first && slot == first_card) {
            UpgradeId filtered[UPG_COUNT];
            int32_t filtered_count = 0;
            for (int32_t i = 0; i < pool_count; ++i) {
                if (game_is_recommended_axis(g->config.brush_style, game_upgrade_axis(pool[i]))) {
                    filtered[filtered_count++] = pool[i];
                }
            }
            if (filtered_count > 0) {
                copy_pool(pool, filtered, filtered_count);
                pool_count = filtered_count;
            }
        }

        /* 2.3: Slot 2 avoids repeating the same axis if slots 0 and 1 share an axis.
         * On reroll, if all fresh candidates share that axis, reintroduce eligible prior cards
         * on another axis to uphold the two-axis diversity contract. */
        if (slot == 2) {
            const UpgradeAxis axis0 = offer_choice_axis(offer, 0);
            const UpgradeAxis axis1 = offer_choice_axis(offer, 1);
            if (axis0 == axis1) {
                UpgradeId filtered[UPG_COUNT];
                int32_t filtered_count = 0;
                for (int32_t i = 0; i < pool_count; ++i) {
                    if (game_upgrade_axis(pool[i]) != axis0) {
                        filtered[filtered_count++] = pool[i];
                    }
                }
                if (filtered_count == 0 && exclude != NULL && n_exclude > 0) {
                    for (int32_t k = 0; k < n_exclude; ++k) {
                        const int32_t id = exclude[k];
                        if (id < 0 || id >= (int32_t)UPG_COUNT) {
                            continue;
                        }
                        const UpgradeId uid = (UpgradeId)id;
                        if (!upgrade_offerable(g, uid) || game_upgrade_axis(uid) == axis0 ||
                            already_chosen(offer, uid)) {
                            continue;
                        }
                        bool dup = false;
                        for (int32_t f = 0; f < filtered_count; ++f) {
                            if (filtered[f] == uid) {
                                dup = true;
                                break;
                            }
                        }
                        if (!dup) {
                            filtered[filtered_count++] = uid;
                        }
                    }
                }
                if (filtered_count > 0) {
                    copy_pool(pool, filtered, filtered_count);
                    pool_count = filtered_count;
                }
            }
        }

        /* A promised gold card must find a home, even if that narrows the last slot. */
        if (want_gold && slot == GAME_MAX_REWARD_CHOICES - 1 && !offer_has_gold_candidate(g)) {
            UpgradeId filtered[UPG_COUNT];
            int32_t filtered_count = 0;
            for (int32_t i = 0; i < pool_count; ++i) {
                if (can_be_gold(g, pool[i])) {
                    filtered[filtered_count++] = pool[i];
                }
            }
            /* A reroll hides the cards just shown, but the gold one may be the only card left that
             * can be gold. */
            for (int32_t i = 0; filtered_count == 0 && req.force_gold && i < n_exclude; ++i) {
                const UpgradeId shown = (UpgradeId)exclude[i];
                if (can_be_gold(g, shown) && !already_chosen(offer, shown)) {
                    filtered[filtered_count++] = shown;
                }
            }
            if (filtered_count > 0) {
                copy_pool(pool, filtered, filtered_count);
                pool_count = filtered_count;
            }
        }

        /* 2.4: Always draw once; < 0.4 narrows to owned upgrades (Lv1..2) if non-empty. */
        const float owned_roll = ink_rng_f01(&g->rng);
        if (owned_roll < 0.4f) {
            UpgradeId filtered[UPG_COUNT];
            int32_t filtered_count = 0;
            for (int32_t i = 0; i < pool_count; ++i) {
                if (game_upgrade_level(g, pool[i]) > 0) {
                    filtered[filtered_count++] = pool[i];
                }
            }
            if (filtered_count > 0) {
                copy_pool(pool, filtered, filtered_count);
                pool_count = filtered_count;
            }
        }

        /* 2.5: Always draw weighted choice (recommended axis = 3, other = 2, times the bonus for a
         * card that advances a started 奥義 recipe). */
        uint64_t total_weight = 0;
        uint32_t weights[UPG_COUNT];
        for (int32_t i = 0; i < pool_count; ++i) {
            weights[i] = offer_weight(g, pool[i]);
            total_weight += weights[i];
        }
        if (total_weight == 0) {
            break;
        }
        const uint64_t pick_val = ink_rng_next(&g->rng) % total_weight;
        uint64_t acc = 0;
        UpgradeId chosen = pool[pool_count - 1];
        for (int32_t i = 0; i < pool_count; ++i) {
            acc += weights[i];
            if (pick_val < acc) {
                chosen = pool[i];
                break;
            }
        }

        offer->choice_ids[slot] = (int32_t)chosen;
        offer->choice_next_level[slot] = (uint8_t)(game_upgrade_level(g, chosen) + 1u);
        offer->choice_count = slot + 1;
    }

    if (want_gold) {
        gild_one_card(g);
        if (boon_gold && offer_shows_gold(offer)) {
            g->run.pending_boon = BOON_NONE;
        }
    }
    offer->repair_available = g->shrine_count > 0 && g->shrines[0].hp < g->shrines[0].max_hp;
    offer->repair_amount = 1;
    offer->crystal_reward = 0;
    ++offer->serial;
    g->internal.first_reward_offered = true;
    hints_check_offer(g);
}

static void clear_offer(GameState *g)
{
    RewardOffer *offer = &g->run.reward;
    const uint32_t serial = offer->serial;
    *offer = (RewardOffer){.kind = REWARD_KIND_NONE, .serial = serial};
}

/* Normal-wave reward exit: remaining extra picks -> omen choice -> next wave. */
static void leave_upgrade_reward(GameState *g)
{
    if (g->run.extra_picks > 0) {
        --g->run.extra_picks;
        generate_upgrade_offer(g, (OfferRequest){0});
        if (g->run.reward.kind == REWARD_KIND_UPGRADE) {
            return;
        }
    }
    g->run.extra_picks = 0;
    clear_offer(g);
    const int32_t next_wave = g->run.wave_index + 1;
    if (omens_offer_due(g, next_wave)) {
        omens_generate_offer(g);
        if (g->run.reward.kind == REWARD_KIND_OMEN) {
            hints_check_offer(g);
            return;
        }
    }
    waves_start_wave(g, next_wave);
}

void rewards_generate_offer(GameState *g)
{
    if (g == NULL) {
        return;
    }
    if (g->run.pending_boon == BOON_DOUBLE_PICK) {
        g->run.pending_boon = BOON_NONE;
        g->run.extra_picks = 1;
    }
    generate_upgrade_offer(g, (OfferRequest){0});
}

static void clear_reward_and_advance_act(GameState *g)
{
    clear_offer(g);
    g->internal.wave_clear_is_boss = false;
    ++g->run.act_index;
    g->run.endless_loop = g->run.act_index / GAME_MAIN_ACT_COUNT;
    g->run.wave_index = 0;
    g->internal.act_prepared = false;
    g->phase = RUN_PHASE_ACT_TRANSITION;
    g->phase_t = 0.0f;
}

static void generate_relic_offer(GameState *g, const int32_t *exclude, int32_t n_exclude)
{
    RewardOffer *offer = &g->run.reward;
    RelicId pool[RELIC_COUNT];
    int32_t pool_count = 0;
    int32_t eligible = 0;
    for (int32_t i = 0; i < (int32_t)RELIC_COUNT; ++i) {
        const RelicId id = (RelicId)i;
        if (!relic_offerable(g, id)) {
            continue;
        }
        ++eligible;
        if (!id_in_list(exclude, n_exclude, i)) {
            pool[pool_count++] = id;
        }
    }
    const int32_t want = eligible < GAME_MAX_REWARD_CHOICES ? eligible : GAME_MAX_REWARD_CHOICES;
    for (int32_t k = 0; k < n_exclude && pool_count < want; ++k) {
        const int32_t id = exclude[k];
        if (id >= 0 && id < (int32_t)RELIC_COUNT && relic_offerable(g, (RelicId)id)) {
            pool[pool_count++] = (RelicId)id;
        }
    }

    memset(offer->choice_ids, 0, sizeof offer->choice_ids);
    memset(offer->choice_next_level, 0, sizeof offer->choice_next_level);
    memset(offer->choice_is_ougi, 0, sizeof offer->choice_is_ougi);
    memset(offer->choice_gold, 0, sizeof offer->choice_gold);
    offer->choice_count = 0;

    if (pool_count == 0) {
        offer->kind = REWARD_KIND_FALLBACK;
        offer->repair_available = true;
        offer->repair_amount = 3;
        offer->crystal_reward = 30;
        ++offer->serial;
        return;
    }

    offer->kind = REWARD_KIND_RELIC;
    offer->repair_available = false;
    offer->repair_amount = 0;
    offer->crystal_reward = 0;

    for (int32_t slot = 0; slot < GAME_MAX_REWARD_CHOICES && pool_count > 0; ++slot) {
        const int32_t pick = (int32_t)(ink_rng_next(&g->rng) % (uint64_t)pool_count);
        offer->choice_ids[slot] = (int32_t)pool[pick];
        offer->choice_next_level[slot] = 1u;
        offer->choice_count = slot + 1;
        for (int32_t k = pick; k + 1 < pool_count; ++k) {
            pool[k] = pool[k + 1];
        }
        --pool_count;
    }
    ++offer->serial;
}

void rewards_generate_relic_offer(GameState *g)
{
    if (g == NULL) {
        return;
    }
    generate_relic_offer(g, NULL, 0);
}

static int32_t count_offerable(const GameState *g, RewardKind kind)
{
    int32_t n = 0;
    if (kind == REWARD_KIND_RELIC) {
        for (int32_t i = 0; i < (int32_t)RELIC_COUNT; ++i) {
            n += relic_offerable(g, (RelicId)i) ? 1 : 0;
        }
    } else {
        for (int32_t i = 0; i < (int32_t)UPG_COUNT; ++i) {
            n += upgrade_offerable(g, (UpgradeId)i) ? 1 : 0;
        }
    }
    return n;
}

bool rewards_pick_reward(GameState *g, int32_t choice_index)
{
    if (g == NULL || g->phase != RUN_PHASE_REWARD || choice_index < 0 ||
        choice_index >= g->run.reward.choice_count || choice_index >= GAME_MAX_REWARD_CHOICES) {
        return false;
    }
    if (g->run.reward.kind == REWARD_KIND_OMEN) {
        if (!omens_pick(g, choice_index)) {
            return false;
        }
        clear_offer(g);
        waves_start_wave(g, g->run.wave_index + 1);
        return true;
    }
    if (g->run.reward.kind == REWARD_KIND_UPGRADE && g->run.reward.choice_is_ougi[choice_index]) {
        const OugiId ougi = (OugiId)g->run.reward.choice_ids[choice_index];
        if (!roguelike_grant_ougi(g, ougi)) {
            return false;
        }
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_REWARD_PICK,
                                     .value = (int32_t)ougi,
                                     .flags = EVF_REWARD_OUGI,
                                 });
        leave_upgrade_reward(g);
        return true;
    }
    if (g->run.reward.kind == REWARD_KIND_UPGRADE) {
        const UpgradeId chosen = (UpgradeId)g->run.reward.choice_ids[choice_index];
        const bool gold = g->run.reward.choice_gold[choice_index];
        if (!roguelike_grant_upgrade(g, chosen)) {
            return false;
        }
        if (gold) {
            (void)roguelike_grant_upgrade(g, chosen);
        }
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_REWARD_PICK,
                                     .value = (int32_t)chosen,
                                     .flags = gold ? EVF_REWARD_GOLD : 0u,
                                 });
        leave_upgrade_reward(g);
        return true;
    }
    if (g->run.reward.kind == REWARD_KIND_RELIC) {
        const RelicId chosen = (RelicId)g->run.reward.choice_ids[choice_index];
        if (!roguelike_grant_relic(g, chosen)) {
            return false;
        }
        (void)game_push_event(g, (GameEvent){
                                     .type = EV_REWARD_PICK,
                                     .value = (int32_t)chosen,
                                     .flags = EVF_REWARD_RELIC,
                                 });
        clear_reward_and_advance_act(g);
        return true;
    }
    return false;
}

/* Upgrade cards only: OugiId and UpgradeId share number ranges, so an 奥義 must never end up in the
 * exclusion list of a reroll. */
static int32_t shown_card_ids(const GameState *g, int32_t out[GAME_MAX_REWARD_CHOICES])
{
    const RewardOffer *offer = &g->run.reward;
    int32_t n = 0;
    for (int32_t i = 0; i < offer->choice_count && i < GAME_MAX_REWARD_CHOICES; ++i) {
        if (!offer->choice_is_ougi[i]) {
            out[n++] = offer->choice_ids[i];
        }
    }
    return n;
}

bool rewards_can_reroll(const GameState *g)
{
    if (g == NULL || g->phase != RUN_PHASE_REWARD || g->run.rerolls_left <= 0 ||
        (g->run.reward.kind != REWARD_KIND_UPGRADE && g->run.reward.kind != REWARD_KIND_RELIC)) {
        return false;
    }
    int32_t shown[GAME_MAX_REWARD_CHOICES];
    return count_offerable(g, g->run.reward.kind) > shown_card_ids(g, shown) ||
           (g->run.reward.kind == REWARD_KIND_UPGRADE && count_ready_ougi(g) > 1);
}

bool rewards_reroll(GameState *g)
{
    if (!rewards_can_reroll(g)) {
        return false;
    }
    int32_t previous[GAME_MAX_REWARD_CHOICES];
    const int32_t shown = shown_card_ids(g, previous);
    --g->run.rerolls_left;
    if (g->run.reward.kind == REWARD_KIND_RELIC) {
        generate_relic_offer(g, previous, shown);
    } else {
        /* A gold card already on the table may come from a boon the player paid for. */
        generate_upgrade_offer(g, (OfferRequest){.exclude = previous,
                                                 .n_exclude = shown,
                                                 .force_gold = offer_shows_gold(&g->run.reward)});
    }
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_REWARD_REROLL,
                                 .value = g->run.rerolls_left,
                                 .flags = 0,
                             });
    return true;
}

static void add_bonus_crystals(GameState *g, int64_t gain)
{
    if (gain <= 0) {
        return;
    }
    const int64_t cur = g->run.bonus_crystals > 0 ? (int64_t)g->run.bonus_crystals : 0;
    const int64_t next =
        gain > (int64_t)META_MAX_CRYSTALS - cur ? (int64_t)META_MAX_CRYSTALS : cur + gain;
    g->run.bonus_crystals = (int32_t)next;
}

bool rewards_repair_converts_excess(const GameState *g)
{
    return g != NULL && g->run.reward.kind == REWARD_KIND_FALLBACK &&
           g->run.reward.repair_amount > 1;
}

bool rewards_repair_shrine(GameState *g)
{
    if (g == NULL || g->phase != RUN_PHASE_REWARD || !g->run.reward.repair_available) {
        return false;
    }
    const int32_t amount = g->run.reward.repair_amount > 0 ? g->run.reward.repair_amount : 1;
    if (g->shrine_count > 0) {
        ShrineState *sh = &g->shrines[0];
        int32_t missing = sh->max_hp - sh->hp;
        if (missing < 0) {
            missing = 0;
        }
        const int32_t healed = amount < missing ? amount : missing;
        const int32_t overflow = amount - healed;
        sh->hp += healed;
        if (g->internal.wave_clear_is_boss && rewards_repair_converts_excess(g) && overflow > 0) {
            add_bonus_crystals(g, (int64_t)overflow * 15);
        }
    }
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_REWARD_PICK,
                                 .value = -1,
                                 .flags = EVF_REWARD_REPAIR,
                             });
    if (g->internal.wave_clear_is_boss) {
        clear_reward_and_advance_act(g);
    } else {
        leave_upgrade_reward(g);
    }
    return true;
}

bool rewards_pick_endless_crystal(GameState *g)
{
    if (g == NULL || g->phase != RUN_PHASE_REWARD || g->run.reward.kind != REWARD_KIND_FALLBACK ||
        g->run.reward.crystal_reward <= 0) {
        return false;
    }
    const int32_t gain = g->run.reward.crystal_reward;
    add_bonus_crystals(g, (int64_t)gain);
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_REWARD_PICK,
                                 .value = gain,
                                 .flags = EVF_REWARD_CRYSTAL,
                             });
    if (g->internal.wave_clear_is_boss) {
        clear_reward_and_advance_act(g);
    } else {
        leave_upgrade_reward(g);
    }
    return true;
}
