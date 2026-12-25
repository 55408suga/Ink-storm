#include "roguelike/omens.h"

#include "core.h"
#include "roguelike/difficulty.h"
#include "roguelike/upgrades.h"

#include <math.h>
#include <stddef.h>

#define OMEN_HEAL_HP 2
#define OMEN_CRYSTALS 15
#define OMEN_INK_MAX 12.0f
#define OMEN_WIND_PX_S 46.0f
#define OMEN_WIND_CALM_PX 150.0f

static int32_t stage_act(const GameState *g)
{
    return g->run.act_index < 0 ? 0 : g->run.act_index % GAME_MAIN_ACT_COUNT;
}

bool omens_offer_due(const GameState *g, int32_t next_wave_index)
{
    if (g == NULL || next_wave_index < 1 || next_wave_index >= GAME_BOSS_WAVE_INDEX) {
        return false;
    }
    /* The first act teaches one thing at a time, so its Wave 2 stays free of a bargain. */
    return g->run.act_index > 0 || next_wave_index >= 2;
}

static bool omen_fits(const GameState *g, OmenId id)
{
    switch (id) {
    case OMEN_WILD_WIND:
        /* Act 3 already has its own mountain wind; two winds would read as one unreadable one. */
        return stage_act(g) != 2;
    case OMEN_CALM:
    case OMEN_COUNT:
        return false;
    default:
        return true;
    }
}

void omens_generate_offer(GameState *g)
{
    if (g == NULL) {
        return;
    }
    OmenId pool[OMEN_COUNT];
    int32_t n = 0;
    for (int32_t i = 0; i < (int32_t)OMEN_COUNT; ++i) {
        if (omen_fits(g, (OmenId)i)) {
            pool[n++] = (OmenId)i;
        }
    }
    RewardOffer *offer = &g->run.reward;
    const uint32_t serial = offer->serial;
    *offer = (RewardOffer){.kind = REWARD_KIND_OMEN, .serial = serial + 1u};
    if (!g->internal.diff.calm_disabled) {
        offer->choice_ids[offer->choice_count++] = (int32_t)OMEN_CALM;
    }
    while (offer->choice_count < GAME_MAX_REWARD_CHOICES && n > 0) {
        const int32_t pick = (int32_t)(ink_rng_next(&g->rng) % (uint64_t)n);
        offer->choice_ids[offer->choice_count++] = (int32_t)pool[pick];
        pool[pick] = pool[--n];
    }
}

bool omens_pick(GameState *g, int32_t choice_index)
{
    if (g == NULL || g->run.reward.kind != REWARD_KIND_OMEN || choice_index < 0 ||
        choice_index >= g->run.reward.choice_count) {
        return false;
    }
    const int32_t id = g->run.reward.choice_ids[choice_index];
    if ((unsigned)id >= (unsigned)OMEN_COUNT) {
        return false;
    }
    g->run.omen = (OmenId)id;
    if (g->run.omen != OMEN_CALM && g->run.stats.omens_taken < META_MAX_COUNTERS) {
        ++g->run.stats.omens_taken;
    }
    difficulty_recompute(g);
    (void)game_push_event(g, (GameEvent){.type = EV_OMEN_PICK, .value = id, .flags = 0});
    return true;
}

static void grant_boon(GameState *g, BoonId boon)
{
    switch (boon) {
    case BOON_DOUBLE_PICK:
    case BOON_GOLD_CARD:
        g->run.pending_boon = boon;
        break;
    case BOON_HEAL:
        if (g->shrine_count > 0) {
            ShrineState *sh = &g->shrines[0];
            sh->hp = sh->hp + OMEN_HEAL_HP > sh->max_hp ? sh->max_hp : sh->hp + OMEN_HEAL_HP;
        }
        break;
    case BOON_CRYSTALS:
        if (g->run.bonus_crystals < META_MAX_COUNTERS - OMEN_CRYSTALS) {
            g->run.bonus_crystals += OMEN_CRYSTALS;
        }
        break;
    case BOON_INK_MAX:
        g->run.bonus_ink_max += OMEN_INK_MAX;
        roguelike_recompute_modifiers(g);
        break;
    case BOON_NONE:
    case BOON_COUNT:
    default:
        break;
    }
}

void omens_on_wave_clear(GameState *g)
{
    if (g == NULL || g->run.omen == OMEN_CALM) {
        return;
    }
    grant_boon(g, game_omen_boon(g->run.omen));
    g->run.omen = OMEN_CALM;
    difficulty_recompute(g);
}

/* Derived from the seed and the wave clock instead of stored, so the wind needs no extra state. */
static int32_t wind_side(const GameState *g, int32_t segment)
{
    uint64_t s = g->config.seed ^ ((uint64_t)(uint32_t)g->run.act_index << 40) ^
                 ((uint64_t)(uint32_t)g->run.wave_index << 32);
    int32_t side = (int32_t)(ink_rng_next(&s) % UINT64_C(4));
    for (int32_t i = 0; i < segment; ++i) {
        /* Never the same quarter twice in a row: a turn has to be a turn. */
        side = (side + 1 + (int32_t)(ink_rng_next(&s) % UINT64_C(3))) & 3;
    }
    return side;
}

static GameVec2 side_dir(int32_t side)
{
    static const GameVec2 k_dirs[4] = {{1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f}};
    return k_dirs[side & 3];
}

GameVec2 omens_wind_dir(const GameState *g, float phase_t)
{
    if (g == NULL) {
        return (GameVec2){1.0f, 0.0f};
    }
    const int32_t segment = (int32_t)(fmaxf(0.0f, phase_t) / OMEN_WIND_SEGMENT_S);
    return side_dir(wind_side(g, segment));
}

/* The wind keeps its clock during a freeze, so the warning has to be looked for then too. */
void omens_watch_wind(GameState *g)
{
    if (g == NULL || !g->internal.diff.ambient_wind || g->phase != RUN_PHASE_PLAYING) {
        return;
    }
    const float next_t = g->phase_t + OMEN_WIND_WARN_S;
    const int32_t next = (int32_t)(next_t / OMEN_WIND_SEGMENT_S);
    const bool starting = g->phase_t <= 1.5f * INK_FIXED_DT;
    const bool turning = next != (int32_t)((next_t - INK_FIXED_DT) / OMEN_WIND_SEGMENT_S);
    if (!starting && !turning) {
        return;
    }
    const int32_t side = wind_side(g, starting ? 0 : next);
    const GameVec2 dir = side_dir(side);
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_WIND_TELEGRAPH,
                                 .x = (float)INK_SCREEN_W * (0.5f - 0.5f * dir.x),
                                 .y = (float)INK_SCREEN_H * (0.5f - 0.5f * dir.y),
                                 .x2 = dir.x,
                                 .y2 = dir.y,
                                 .value = side,
                                 .flags = 0,
                             });
}

void omens_step(GameState *g)
{
    if (g == NULL || !g->internal.diff.ambient_wind || g->phase != RUN_PHASE_PLAYING) {
        return;
    }
    omens_watch_wind(g);
    if (g->phase_t < OMEN_WIND_WARN_S) {
        return;
    }
    const GameVec2 dir = omens_wind_dir(g, g->phase_t);
    const float into = fmodf(g->phase_t, OMEN_WIND_SEGMENT_S);
    const float speed = GAME_PX_TO_CELLS(OMEN_WIND_PX_S) * ink_clampf(into / 1.2f, 0.0f, 1.0f);
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    const float calm2 = OMEN_WIND_CALM_PX * OMEN_WIND_CALM_PX;
    for (int gy = 1; gy < FLUID_H - 1; ++gy) {
        const float dy = ((float)gy + 0.5f) * FLUID_CELL_PX - sy;
        for (int gx = 1; gx < FLUID_W - 1; ++gx) {
            const int idx = gy * FLUID_W + gx;
            const float dx = ((float)gx + 0.5f) * FLUID_CELL_PX - sx;
            /* The lee of the shrine stays readable: the last stretch of a shot is never bent. */
            if (g->fluid.solid[idx] != 0 || dx * dx + dy * dy < calm2) {
                continue;
            }
            /* Only fills in what is missing downwind; pulling the whole flow toward the wind
             * would eat every brush stroke. */
            const float along = g->fluid.u[idx] * dir.x + g->fluid.v[idx] * dir.y;
            const float add = fmaxf(0.0f, speed - along) * 0.05f;
            g->fluid.u[idx] += dir.x * add;
            g->fluid.v[idx] += dir.y * add;
        }
    }
}
