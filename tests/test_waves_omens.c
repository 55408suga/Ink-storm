#include "combat/damage.h"
#include "core.h"
#include "enemies/enemy_defs.h"
#include "enemies/projectiles.h"
#include "game.h"
#include "roguelike/difficulty.h"
#include "roguelike/omens.h"
#include "roguelike/rewards.h"
#include "roguelike/wave_script.h"
#include "roguelike/waves.h"
#include "test_game_util.h"
#include "test_shard.h"
#include "unity.h"

#include <math.h>
#include <string.h>

void setUp(void) {}

void tearDown(void) {}

static GameState *game_at(int32_t act, int32_t wave, uint64_t seed)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, seed);
    GameState *g = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(g);
    game_debug_start_act(g, act);
    game_debug_start_wave(g, wave);
    return g;
}

static int32_t count_defs(const GameState *g, EnemyDefId def)
{
    int32_t n = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const EnemyComp *en = game_enemy(g, id);
        n += id.index != ECS_INVALID_INDEX && en != NULL && en->def_id == def ? 1 : 0;
    }
    return n;
}

static int32_t count_events(const GameState *g, GameEventType type)
{
    int32_t n = 0;
    for (int32_t i = 0; i < g->event_count; ++i) {
        n += g->events[i].type == type ? 1 : 0;
    }
    return n;
}

static void kill_everything(GameState *g)
{
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const EnemyComp *en = game_enemy(g, id);
        if (id.index == ECS_INVALID_INDEX || en == NULL || !game_enemy_is_targetable(g, id)) {
            continue;
        }
        for (int32_t k = 0; k < 40 && ecs_is_alive(&g->ecs, id); ++k) {
            game_health_mut(g, id)->invuln_t = 0.0f;
            if (combat_apply_damage(g, id, 100000, DMG_FIRE | DMG_SLAM, 0.0f, 0.0f) <= 0) {
                break;
            }
        }
    }
    ecs_flush_destroy(&g->ecs);
}

static void keep_shrine_alive(GameState *g)
{
    g->shrines[0].hp = g->shrines[0].max_hp;
    g->shrines[0].invuln_t = 5.0f;
}

typedef struct {
    int32_t formations;
    FormationId seen[8];
    float announced_t[8];
    float first_member_t[8];
    int32_t kills;
    float seconds;
    bool cleared;
} WaveTrace;

/* A player who beats every foe `kill_after_s` after it lands: enough to walk through the script. */
static WaveTrace play_wave(GameState *g, float kill_after_s, float limit_s)
{
    WaveTrace tr = {0};
    float next_kill = kill_after_s;
    int32_t waiting = -1;
    for (int32_t t = 0; (float)t * INK_FIXED_DT < limit_s && g->phase == RUN_PHASE_PLAYING; ++t) {
        keep_shrine_alive(g);
        const FormationId before = g->internal.formation;
        const int32_t left = g->internal.formation_left;
        game_step(g, NULL, NULL);
        tr.seconds += INK_FIXED_DT;
        if (count_events(g, EV_FORMATION) > 0 && tr.formations < 8) {
            waiting = tr.formations++;
            tr.seen[waiting] = g->internal.formation;
            tr.announced_t[waiting] = tr.seconds;
        }
        if (waiting >= 0 && before != FORMATION_NONE && g->internal.formation_left < left) {
            tr.first_member_t[waiting] = tr.seconds;
            waiting = -1;
        }
        if (tr.seconds >= next_kill) {
            next_kill = tr.seconds + kill_after_s;
            kill_everything(g);
        }
    }
    tr.kills = g->run.wave_kills;
    tr.cleared = g->phase != RUN_PHASE_PLAYING;
    return tr;
}

/* ------------------------------------------------------------------ scripts */

static void test_every_wave_opens_builds_to_formations_and_ends_on_a_finale(void)
{
    for (int32_t a = 0; a < GAME_MAIN_ACT_COUNT; ++a) {
        for (int32_t w = 0; w < GAME_BOSS_WAVE_INDEX; ++w) {
            const WaveScript *ws = wave_script_get(a, w);
            TEST_ASSERT_NOT_NULL(ws);
            TEST_ASSERT_EQUAL_INT(BEAT_OPENING, ws->beats[0].kind);
            int32_t formations = 0;
            int32_t last = 0;
            for (int32_t b = 0; b < WAVE_MAX_BEATS && ws->beats[b].kind != BEAT_END; ++b) {
                last = b;
                if (ws->beats[b].kind == BEAT_FORMATION) {
                    ++formations;
                    TEST_ASSERT_EQUAL_INT_MESSAGE(BEAT_BREATHER, ws->beats[b + 1].kind,
                                                  "a formation is followed by a breather");
                }
            }
            TEST_ASSERT_TRUE(last < WAVE_MAX_BEATS - 1);
            TEST_ASSERT_EQUAL_INT(BEAT_FINALE, ws->beats[last].kind);
            TEST_ASSERT_TRUE(formations >= 1 && formations <= 3);
        }
        TEST_ASSERT_NOT_NULL(wave_script_boss(a));
    }
    TEST_ASSERT_NULL(wave_script_get(0, GAME_BOSS_WAVE_INDEX));
    TEST_ASSERT_NULL(wave_script_get(GAME_MAIN_ACT_COUNT, 0));
}

static int32_t debut_of(EnemyDefId def)
{
    for (int32_t i = 0; i < GAME_MAIN_ACT_COUNT * GAME_BOSS_WAVE_INDEX; ++i) {
        const WaveScript *ws = wave_script_get(i / GAME_BOSS_WAVE_INDEX, i % GAME_BOSS_WAVE_INDEX);
        for (int32_t b = 0; b < WAVE_MAX_BEATS && ws->beats[b].kind != BEAT_END; ++b) {
            for (int32_t k = 0; k < ws->beats[b].seq_n; ++k) {
                if (ws->beats[b].seq[k] == def) {
                    return i;
                }
            }
            if (ws->beats[b].kind == BEAT_FORMATION &&
                formation_member(ws->beats[b].formation, i / GAME_BOSS_WAVE_INDEX, 0) == def) {
                return i;
            }
        }
    }
    return -1;
}

static void test_new_yokai_debut_gradually_and_every_yokai_appears(void)
{
    TEST_ASSERT_EQUAL_INT32(1, debut_of(ENEMY_HITODAMA)); /* 1-2 */
    TEST_ASSERT_EQUAL_INT32(2, debut_of(ENEMY_HOROKU));   /* 1-3 */
    TEST_ASSERT_EQUAL_INT32(3, debut_of(ENEMY_DARUMA));   /* 2-1 */
    TEST_ASSERT_EQUAL_INT32(4, debut_of(ENEMY_MIRROR));   /* 2-2 */
    TEST_ASSERT_EQUAL_INT32(6, debut_of(ENEMY_NURIKABE)); /* 3-1 */
    for (int32_t d = 0; d < (int32_t)ENEMY_DEF_COUNT; ++d) {
        const EnemyDefId def = (EnemyDefId)d;
        if (!game_is_boss_enemy(def) && !game_is_boss_part(def) && def != ENEMY_TANUKI) {
            TEST_ASSERT_TRUE_MESSAGE(debut_of(def) >= 0, "unused yokai");
        }
    }
}

static void test_a_wave_never_mixes_more_than_five_kinds_outside_its_formations(void)
{
    for (int32_t i = 0; i < GAME_MAIN_ACT_COUNT * GAME_BOSS_WAVE_INDEX; ++i) {
        const WaveScript *ws = wave_script_get(i / GAME_BOSS_WAVE_INDEX, i % GAME_BOSS_WAVE_INDEX);
        for (int32_t b = 0; b < WAVE_MAX_BEATS && ws->beats[b].kind != BEAT_END; ++b) {
            uint32_t kinds = 0;
            int32_t n = 0;
            for (int32_t k = 0; k < ws->beats[b].seq_n; ++k) {
                const uint32_t bit = UINT32_C(1) << (unsigned)ws->beats[b].seq[k];
                n += (kinds & bit) == 0u ? 1 : 0;
                kinds |= bit;
            }
            TEST_ASSERT_TRUE(n <= 5);
        }
    }
}

/* ------------------------------------------------------------------ formations */

static void test_formations_warn_before_they_land_where_they_said(void)
{
    static const int32_t k_waves[4][2] = {{0, 0}, {1, 1}, {2, 0}, {2, 2}};
    for (int32_t c = 0; c < 4; ++c) {
        GameState *g = game_at(k_waves[c][0], k_waves[c][1], 70u + (uint64_t)c);
        const WaveTrace tr = play_wave(g, 1.5f, 160.0f);
        TEST_ASSERT_TRUE(tr.cleared);
        TEST_ASSERT_TRUE(tr.formations >= 1);
        for (int32_t f = 0; f < tr.formations; ++f) {
            const float warned = tr.first_member_t[f] - tr.announced_t[f];
            TEST_ASSERT_TRUE_MESSAGE(warned >= 0.7f && warned <= 1.3f, "warning length");
        }
        game_destroy(g);
    }
}

static void test_formation_slots_stay_at_the_edge_and_out_of_solids(void)
{
    for (int32_t act = 0; act < GAME_MAIN_ACT_COUNT; ++act) {
        GameState *g = game_at(act, 0, 5);
        for (int32_t f = 1; f < (int32_t)FORMATION_COUNT; ++f) {
            for (int32_t side = 0; side < 4; ++side) {
                for (int32_t i = 0; i < 9; ++i) {
                    const GameVec2 p = formation_slot((FormationId)f, side, i, 9);
                    TEST_ASSERT_TRUE(p.x >= 60.0f && p.x <= (float)INK_SCREEN_W - 60.0f);
                    TEST_ASSERT_TRUE(p.y >= 80.0f && p.y <= (float)INK_SCREEN_H - 60.0f);
                    TEST_ASSERT_TRUE(hypotf(p.x - g->shrines[0].x, p.y - g->shrines[0].y) >=
                                     240.0f);
                    TEST_ASSERT_FALSE(fluid_is_solid(&g->fluid, p.x, p.y));
                }
            }
        }
        game_destroy(g);
    }
}

static void test_arrow_wall_ripples_instead_of_firing_one_salvo(void)
{
    GameState *g = game_at(1, 1, 9);
    g->internal.diff = difficulty_neutral();
    kill_everything(g);
    g->internal.wave_beat = 2;
    g->internal.wave_beat_t = 5.0f;
    TEST_ASSERT_EQUAL_INT(FORMATION_ARROW_WALL, wave_script_get(1, 1)->beats[2].formation);
    for (int32_t t = 0;
         t < 480 && !(g->internal.formation != FORMATION_NONE && g->internal.formation_left == 0);
         ++t) {
        keep_shrine_alive(g);
        g->internal.wave_beat_t = fmaxf(g->internal.wave_beat_t, 5.0f);
        game_step(g, NULL, NULL);
    }
    TEST_ASSERT_EQUAL_INT32(6, count_defs(g, ENEMY_ARCHER));
    float cds[8];
    int32_t n = 0;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EnemyComp *en = game_enemy(g, ecs_entity_at(&g->ecs, i));
        if (en != NULL && en->def_id == ENEMY_ARCHER && n < 8) {
            cds[n++] = en->fire_cd;
        }
    }
    for (int32_t i = 0; i < n; ++i) {
        for (int32_t j = i + 1; j < n; ++j) {
            TEST_ASSERT_TRUE(fabsf(cds[i] - cds[j]) > 0.08f);
        }
    }
    game_destroy(g);
}

static void test_river_and_tanuki_do_not_hold_back_the_wave(void)
{
    GameState *g = game_at(0, 1, 4);
    kill_everything(g);
    TEST_ASSERT_EQUAL_INT32(16, hitodama_spawn_river(g, 90.0f, 130.0f, 1.0f, 0.0f, 16));
    (void)game_debug_spawn_enemy(g, ENEMY_TANUKI, 900.0f, 500.0f);
    TEST_ASSERT_EQUAL_INT32(0, waves_count_alive_escorts(g));
    g->internal.wave_beat_left = 10;
    for (int32_t i = 0; i < 6; ++i) {
        g->internal.spawn_cd = 0.0f;
        waves_step_spawns(g);
    }
    TEST_ASSERT_TRUE(waves_count_alive_escorts(g) >= 5);
    game_destroy(g);
}

static void test_quota_adds_up_even_when_scaled(void)
{
    static const OmenId k_omens[2] = {OMEN_CALM, OMEN_NIGHT_PARADE};
    for (int32_t c = 0; c < 2; ++c) {
        GameState *g = game_at(1, 0, 31);
        g->run.omen = k_omens[c];
        game_debug_start_wave(g, 0);
        TEST_ASSERT_EQUAL_INT32(c == 0 ? 25 : 38, g->run.wave_quota);
        const WaveTrace tr = play_wave(g, 1.0f, 200.0f);
        TEST_ASSERT_TRUE(tr.cleared);
        TEST_ASSERT_TRUE(tr.kills >= g->run.wave_quota);
        game_destroy(g);
    }
}

static void test_a_wave_still_ends_when_foes_leave_without_dying(void)
{
    GameState *g = game_at(0, 0, 3);
    for (int32_t t = 0; t < 60 * 60 && g->run.wave_kills == 0; ++t) {
        keep_shrine_alive(g);
        for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
            const EntityId id = ecs_entity_at(&g->ecs, i);
            if (ecs_has_mask(&g->ecs, id, COMP_ENEMY)) {
                ecs_destroy(&g->ecs, id);
            }
        }
        ecs_flush_destroy(&g->ecs);
        game_step(g, NULL, NULL);
    }
    /* Every authored foe vanished, yet new ones keep arriving to finish the quota with. */
    const WaveTrace tr = play_wave(g, 1.0f, 60.0f);
    TEST_ASSERT_TRUE(tr.cleared);
    game_destroy(g);
}

static void test_treasure_appears_at_most_once_per_act(void)
{
    int32_t with_treasure = 0;
    for (uint64_t seed = 0; seed < 12; ++seed) {
        GameState *g = game_at(1, 0, 900u + seed);
        int32_t seen = 0;
        for (int32_t w = 0; w < GAME_BOSS_WAVE_INDEX; ++w) {
            game_debug_start_wave(g, w);
            for (int32_t t = 0; t < 60 * 60 && g->phase == RUN_PHASE_PLAYING; ++t) {
                keep_shrine_alive(g);
                /* Straight to the script: the fight itself does not matter here. */
                waves_step_spawns(g);
                for (int32_t i = 0; i < g->event_count; ++i) {
                    seen += g->events[i].type == EV_TREASURE &&
                                    g->events[i].value == (int32_t)TREASURE_EV_APPEAR
                                ? 1
                                : 0;
                }
                g->event_count = 0;
                if (t % 60 == 0) {
                    kill_everything(g);
                    g->event_count = 0;
                    g->hitstop_t = 0.0f;
                }
                if (game_wave_goal_met(g)) {
                    break;
                }
            }
        }
        TEST_ASSERT_TRUE(seen <= 1);
        with_treasure += g->internal.treasure_spawned_act ? 1 : 0;
        game_destroy(g);
    }
    TEST_ASSERT_TRUE(with_treasure >= 1 && with_treasure <= 11);
}

static void test_clearing_a_wave_heals_only_a_wounded_shrine(void)
{
    static const int32_t k_cases[4][2] = {{1, 2}, {4, 5}, {5, 5}, {8, 8}};
    for (int32_t c = 0; c < 4; ++c) {
        GameState *g = game_at(0, 0, 8);
        TEST_ASSERT_EQUAL_INT32(8, g->shrines[0].max_hp);
        g->shrines[0].hp = k_cases[c][0];
        game_debug_force_wave_clear(g);
        game_step(g, NULL, NULL);
        TEST_ASSERT_EQUAL_INT(RUN_PHASE_WAVE_AFTERMATH, g->phase);
        TEST_ASSERT_EQUAL_INT32(k_cases[c][1], g->shrines[0].hp);
        game_destroy(g);
    }
}

/* ------------------------------------------------------------------ omens */

static void test_omens_are_offered_before_waves_2_and_3_but_not_in_the_first_lesson(void)
{
    GameState *g = game_at(0, 0, 1);
    TEST_ASSERT_FALSE(omens_offer_due(g, 1));
    TEST_ASSERT_TRUE(omens_offer_due(g, 2));
    TEST_ASSERT_FALSE(omens_offer_due(g, GAME_BOSS_WAVE_INDEX));
    g->run.act_index = 1;
    TEST_ASSERT_FALSE(omens_offer_due(g, 0));
    TEST_ASSERT_TRUE(omens_offer_due(g, 1));
    TEST_ASSERT_TRUE(omens_offer_due(g, 2));
    TEST_ASSERT_FALSE(omens_offer_due(g, GAME_BOSS_WAVE_INDEX));
    game_destroy(g);
}

static void test_omen_offer_has_calm_first_and_two_other_distinct_omens(void)
{
    GameState *g = game_at(1, 0, 77);
    uint32_t seen = 0;
    for (int32_t k = 0; k < 60; ++k) {
        g->run.act_index = k % 2 == 0 ? 1 : 2;
        omens_generate_offer(g);
        const RewardOffer *o = &g->run.reward;
        TEST_ASSERT_EQUAL_INT(REWARD_KIND_OMEN, o->kind);
        TEST_ASSERT_EQUAL_INT32(3, o->choice_count);
        TEST_ASSERT_EQUAL_INT32(OMEN_CALM, o->choice_ids[0]);
        TEST_ASSERT_TRUE(o->choice_ids[1] != o->choice_ids[2]);
        for (int32_t i = 1; i < 3; ++i) {
            TEST_ASSERT_TRUE(o->choice_ids[i] > (int32_t)OMEN_CALM &&
                             o->choice_ids[i] < (int32_t)OMEN_COUNT);
            /* The third act has a mountain wind of its own. */
            TEST_ASSERT_FALSE(g->run.act_index == 2 && o->choice_ids[i] == (int32_t)OMEN_WILD_WIND);
            seen |= UINT32_C(1) << (unsigned)o->choice_ids[i];
        }
    }
    TEST_ASSERT_EQUAL_HEX32(0x7Eu, seen);

    g->internal.diff.calm_disabled = true;
    g->run.act_index = 1;
    omens_generate_offer(g);
    TEST_ASSERT_EQUAL_INT32(3, g->run.reward.choice_count);
    for (int32_t i = 0; i < 3; ++i) {
        TEST_ASSERT_TRUE(g->run.reward.choice_ids[i] != (int32_t)OMEN_CALM);
    }
    game_destroy(g);
}

static void test_picking_an_omen_starts_the_wave_under_it_and_pays_on_clear(void)
{
    typedef struct {
        OmenId omen;
        BoonId boon;
    } Case;
    static const Case k_cases[6] = {
        {OMEN_NIGHT_PARADE, BOON_DOUBLE_PICK}, {OMEN_DARKNESS, BOON_CRYSTALS},
        {OMEN_WILD_WIND, BOON_CRYSTALS},       {OMEN_DRY_INK, BOON_INK_MAX},
        {OMEN_ELITE_HUNT, BOON_GOLD_CARD},     {OMEN_BLOOD_MOON, BOON_HEAL},
    };
    for (int32_t c = 0; c < 6; ++c) {
        GameState *g = game_at(1, 0, 12u + (uint64_t)c);
        game_debug_force_wave_clear(g);
        for (int32_t t = 0; t < 90 && g->phase != RUN_PHASE_REWARD; ++t) {
            game_step(g, NULL, NULL);
        }
        TEST_ASSERT_EQUAL_INT(REWARD_KIND_UPGRADE, g->run.reward.kind);
        const GameCommand pick = {.type = CMD_PICK_REWARD, .arg = 0};
        game_step(g, NULL, &pick);
        TEST_ASSERT_EQUAL_INT(RUN_PHASE_REWARD, g->phase);
        TEST_ASSERT_EQUAL_INT(REWARD_KIND_OMEN, g->run.reward.kind);
        TEST_ASSERT_FALSE(rewards_can_reroll(g));

        g->run.reward.choice_ids[1] = (int32_t)k_cases[c].omen;
        const GameCommand omen = {.type = CMD_PICK_REWARD, .arg = 1};
        game_step(g, NULL, &omen);
        TEST_ASSERT_EQUAL_INT32(1, count_events(g, EV_OMEN_PICK));
        TEST_ASSERT_EQUAL_INT(RUN_PHASE_PLAYING, g->phase);
        TEST_ASSERT_EQUAL_INT32(1, g->run.wave_index);
        TEST_ASSERT_EQUAL_INT(k_cases[c].omen, g->run.omen);
        TEST_ASSERT_EQUAL_INT32(1, g->run.stats.omens_taken);

        g->shrines[0].hp = 5;
        const int32_t crystals = g->run.bonus_crystals;
        const float ink_max = g->player.ink_max;
        game_debug_force_wave_clear(g);
        game_step(g, NULL, NULL);
        TEST_ASSERT_EQUAL_INT(OMEN_CALM, g->run.omen);
        TEST_ASSERT_EQUAL_INT32(k_cases[c].boon == BOON_HEAL ? 7 : 5, g->shrines[0].hp);
        TEST_ASSERT_EQUAL_INT32(crystals + (k_cases[c].boon == BOON_CRYSTALS ? 15 : 0),
                                g->run.bonus_crystals);
        TEST_ASSERT_FLOAT_WITHIN(1e-3f, ink_max + (k_cases[c].boon == BOON_INK_MAX ? 12.0f : 0.0f),
                                 g->player.ink_max);
        const bool deferred =
            k_cases[c].boon == BOON_DOUBLE_PICK || k_cases[c].boon == BOON_GOLD_CARD;
        TEST_ASSERT_EQUAL_INT(deferred ? k_cases[c].boon : BOON_NONE, g->run.pending_boon);
        game_destroy(g);
    }
}

static void test_omen_effects_reach_the_rules(void)
{
    GameState *g = game_at(1, 1, 6);
    const DifficultyMods calm = g->internal.diff;
    const float regen = g->internal.mods.ink_regen_mul;

    g->run.omen = OMEN_DRY_INK;
    difficulty_recompute(g);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f * regen, g->internal.mods.ink_regen_mul);

    g->run.omen = OMEN_BLOOD_MOON;
    difficulty_recompute(g);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, regen, g->internal.mods.ink_regen_mul);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, calm.attack_cd_mul * 0.75f, enemy_endless_attack_cd_mul(g));
    const EntityId shot = projectiles_spawn_dir(g, PROJ_ARROW, 200.0f, 360.0f, 1.0f, 0.0f, 200.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 200.0f * calm.proj_speed_mul * 1.12f,
                             game_velocity(g, shot)->vx);

    g->run.omen = OMEN_ELITE_HUNT;
    game_debug_start_wave(g, 1);
    int32_t elites = 0;
    for (int32_t i = 0; i < 80; ++i) {
        g->internal.wave_beat = 1;
        g->internal.wave_beat_left = 100;
        g->internal.spawn_cd = 0.0f;
        waves_step_spawns(g);
        elites = g->internal.wave_elites_spawned;
        kill_everything(g);
        g->run.wave_kills = 0;
    }
    TEST_ASSERT_EQUAL_INT32(5, elites);
    game_destroy(g);
}

static void test_wild_wind_blows_everywhere_but_around_the_shrine_and_announces_each_turn(void)
{
    GameState *g = game_at(1, 1, 21);
    g->run.omen = OMEN_WILD_WIND;
    game_debug_start_wave(g, 1);
    kill_everything(g);
    g->internal.spawn_cd = 999.0f;
    fluid_reset(&g->fluid);
    int32_t warnings = 0;
    GameVec2 warned = {0};
    for (int32_t t = 0; t < 60 * 20; ++t) {
        const GameVec2 was = omens_wind_dir(g, g->phase_t);
        game_step(g, NULL, NULL);
        const GameVec2 now = omens_wind_dir(g, g->phase_t);
        for (int32_t i = 0; i < g->event_count; ++i) {
            if (g->events[i].type == EV_WIND_TELEGRAPH) {
                ++warnings;
                warned = (GameVec2){g->events[i].x2, g->events[i].y2};
            }
        }
        if (t > 0 && (was.x != now.x || was.y != now.y)) {
            TEST_ASSERT_FLOAT_WITHIN(1e-6f, warned.x, now.x);
            TEST_ASSERT_FLOAT_WITHIN(1e-6f, warned.y, now.y);
        }
        if (t == 60 * 6) {
            float u = 0.0f;
            float v = 0.0f;
            fluid_sample(&g->fluid, 200.0f, 600.0f, &u, &v, NULL);
            TEST_ASSERT_TRUE(u * now.x + v * now.y > 1.0f);
        }
    }
    TEST_ASSERT_EQUAL_INT32(3, warnings); /* the start and the turns at 8s and 16s */
    game_destroy(g);
}

static void test_a_turn_of_the_wind_is_announced_even_during_a_freeze(void)
{
    GameState *g = game_at(1, 1, 21);
    g->run.omen = OMEN_WILD_WIND;
    game_debug_start_wave(g, 1);
    kill_everything(g);
    g->internal.spawn_cd = 999.0f;
    int32_t warnings = 0;
    bool froze = false;
    while (g->phase_t < 7.5f) {
        if (!froze && g->phase_t > 6.3f) {
            g->hitstop_t = 0.4f;
            froze = true;
        }
        game_step(g, NULL, NULL);
        for (int32_t i = 0; i < g->event_count; ++i) {
            warnings += g->events[i].type == EV_WIND_TELEGRAPH ? 1 : 0;
        }
    }
    TEST_ASSERT_EQUAL_INT32(2, warnings); /* the start and the turn at 8s */
    game_destroy(g);
}

/* ------------------------------------------------------------------ ranks */

static void test_ranks_stack_exactly_one_hardship_per_step(void)
{
    const DifficultyMods r0 = difficulty_for_rank(0);
    const DifficultyMods neutral = difficulty_neutral();
    TEST_ASSERT_EQUAL_MEMORY(&neutral, &r0, sizeof r0);
    const DifficultyMods r10 = difficulty_for_rank(META_MAX_RANK);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.20f, difficulty_for_rank(1).proj_speed_mul);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.20f, difficulty_for_rank(2).boss_hp_mul);
    TEST_ASSERT_EQUAL_INT32(1, difficulty_for_rank(2).min_elite_act);
    TEST_ASSERT_EQUAL_INT32(0, difficulty_for_rank(3).min_elite_act);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.75f, difficulty_for_rank(4).ink_regen_mul);
    TEST_ASSERT_EQUAL_INT32(-3, difficulty_for_rank(5).shrine_hp_add);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.80f, difficulty_for_rank(6).attack_cd_mul);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.32f, difficulty_for_rank(6).proj_speed_mul);
    TEST_ASSERT_EQUAL_INT32(3, difficulty_for_rank(7).max_alive_add);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.72f, difficulty_for_rank(7).spawn_interval_mul);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.35f, difficulty_for_rank(8).enemy_hp_mul);
    TEST_ASSERT_TRUE(difficulty_for_rank(9).boss_cd_mul < 1.0f);
    TEST_ASSERT_TRUE(difficulty_for_rank(9).boss_hp_mul > 1.20f);
    TEST_ASSERT_FALSE(difficulty_for_rank(9).calm_disabled);
    TEST_ASSERT_TRUE(r10.calm_disabled);
    TEST_ASSERT_FALSE(difficulty_for_rank(9).clear_heal_off);
    TEST_ASSERT_TRUE(r10.clear_heal_off);
    /* Everything below stays in force at the top. */
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.32f, r10.proj_speed_mul);
    TEST_ASSERT_EQUAL_INT32(-3, r10.shrine_hp_add);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 2.0f, r10.score_mul);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 2.0f, r10.crystal_mul);
}

static void test_rank_changes_shrine_boss_and_foe_health(void)
{
    RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, 5);
    cfg.rank = 9;
    cfg.mercy_hp = 1;
    GameState *g = game_create(&cfg);
    TEST_ASSERT_NOT_NULL(g);
    TEST_ASSERT_EQUAL_INT32(8 - 3 + 1, g->shrines[0].max_hp);
    TEST_ASSERT_EQUAL_INT32(g->shrines[0].max_hp, g->shrines[0].hp);
    game_debug_start_act(g, 0);
    game_debug_start_wave(g, GAME_BOSS_WAVE_INDEX);
    const float base = (float)enemy_def_get(ENEMY_BOSS_TENGU)->base_hp;
    TEST_ASSERT_INT32_WITHIN(1, (int32_t)(base * 1.2f * 1.25f),
                             game_health(g, g->run.boss_id)->max_hp);
    const EntityId foe = game_debug_spawn_enemy(g, ENEMY_UMBRELLA, 200.0f, 200.0f);
    TEST_ASSERT_INT32_WITHIN(1, 41, game_health(g, foe)->max_hp);
    enemy_apply_elite(g, foe, ELITE_FIREPROOF);
    TEST_ASSERT_INT32_WITHIN(1, 101, game_health(g, foe)->max_hp);
    game_destroy(g);
}

static void test_top_rank_leaves_a_hurt_shrine_unhealed_after_a_wave(void)
{
    for (int32_t rank = META_MAX_RANK - 1; rank <= META_MAX_RANK; ++rank) {
        RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, 5);
        cfg.rank = rank;
        GameState *g = game_create(&cfg);
        TEST_ASSERT_NOT_NULL(g);
        game_debug_start_act(g, 0);
        game_debug_start_wave(g, 0);
        g->shrines[0].hp = 1;
        waves_on_clear(g);
        TEST_ASSERT_EQUAL_INT32(rank == META_MAX_RANK ? 1 : 2, g->shrines[0].hp);
        game_destroy(g);
    }
}

/* ------------------------------------------------------------------ bosses and chains */

static void test_no_hit_or_second_can_melt_a_boss_and_phases_cannot_be_skipped(void)
{
    GameState *g = game_at(0, GAME_BOSS_WAVE_INDEX, 2);
    const EntityId boss = g->run.boss_id;
    HealthComp *hp = game_health_mut(g, boss);
    const BossComp *bc = game_boss(g, boss);
    const int32_t full = hp->max_hp;

    const int32_t hardest = combat_apply_damage(g, boss, 100000, DMG_FIRE, 0.0f, 0.0f);
    TEST_ASSERT_TRUE(hardest <= (full * 11 + 50) / 100);
    int32_t lost = full - hp->hp;
    for (int32_t t = 0; t < INK_TICK_HZ; ++t) {
        ++g->ticks;
        lost += combat_apply_damage(g, boss, 200, DMG_FIRE, 0.0f, 0.0f);
    }
    TEST_ASSERT_EQUAL_INT32(0, bc->phase_idx == 0 ? 0 : hp->hp - full / 2);
    for (int32_t t = 0; t < 60 * INK_TICK_HZ && bc->phase_idx == 0; ++t) {
        ++g->ticks;
        (void)combat_apply_damage(g, boss, 200, DMG_FIRE, 0.0f, 0.0f);
        TEST_ASSERT_TRUE(hp->hp >= full / 2);
    }
    TEST_ASSERT_EQUAL_INT32(1, bc->phase_idx);
    TEST_ASSERT_EQUAL_INT32(full / 2, hp->hp);
    game_destroy(g);
}

static void test_a_rested_boss_takes_ordinary_hits_in_full(void)
{
    GameState *g = game_at(0, GAME_BOSS_WAVE_INDEX, 2);
    const EntityId boss = g->run.boss_id;
    TEST_ASSERT_EQUAL_INT32(20, combat_apply_damage(g, boss, 20, DMG_DEFLECTED, 0.0f, 0.0f));
    const int32_t crowded = combat_apply_damage(g, boss, 20, DMG_DEFLECTED, 0.0f, 0.0f);
    TEST_ASSERT_TRUE(crowded < 20 && crowded >= 14);
    g->ticks += 4u * (uint64_t)INK_TICK_HZ;
    TEST_ASSERT_EQUAL_INT32(20, combat_apply_damage(g, boss, 20, DMG_DEFLECTED, 0.0f, 0.0f));
    game_destroy(g);
}

static void test_long_chains_get_less_grace_milestone_surges_and_capped_score(void)
{
    GameState *g = game_at(0, 0, 2);
    g->internal.spawn_cd = 999.0f;
    kill_everything(g);
    g->run.wave_kills = 0;
    g->run.wave_quota = 1000;
    g->run.chain = 0;
    g->run.chain_t = 0.0f;
    g->player.surge_t = 0.0f;
    const float base = game_chain_grace(g);
    const int32_t archer = enemy_def_get(ENEMY_ARCHER)->score;
    float last_grace = base;
    for (int32_t k = 1; k <= 80; ++k) {
        const EntityId foe = game_debug_spawn_enemy(g, ENEMY_ARCHER, 300.0f, 200.0f);
        g->player.surge_t = 0.0f;
        const int32_t score = g->run.score;
        (void)combat_apply_damage(g, foe, 100, DMG_PHYSICAL, 0.0f, 0.0f);
        ecs_flush_destroy(&g->ecs);
        TEST_ASSERT_EQUAL_INT32(k, g->run.chain);
        TEST_ASSERT_EQUAL_INT(k % 5 == 0, g->player.surge_t > 0.0f);
        TEST_ASSERT_TRUE(g->run.chain_t <= last_grace + 1e-5f);
        TEST_ASSERT_TRUE(g->run.score - score <= archer * 20);
        last_grace = g->run.chain_t;
        if (k <= 10) {
            TEST_ASSERT_FLOAT_WITHIN(1e-4f, base, g->run.chain_t);
        }
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, base * 0.45f, last_grace);
    game_destroy(g);
}

/* ------------------------------------------------------------------ determinism */

static void test_scripted_waves_with_omens_replay_bit_for_bit(void)
{
    static const OmenId k_omens[3] = {OMEN_WILD_WIND, OMEN_NIGHT_PARADE, OMEN_ELITE_HUNT};
    for (int32_t c = 0; c < 3; ++c) {
        GameState *a = game_at(1, 0, 400);
        GameState *b = game_at(1, 0, 400);
        a->run.omen = k_omens[c];
        b->run.omen = k_omens[c];
        game_debug_start_wave(a, 1);
        game_debug_start_wave(b, 1);
        for (int32_t t = 0; t < 900 && a->phase == RUN_PHASE_PLAYING; ++t) {
            keep_shrine_alive(a);
            keep_shrine_alive(b);
            const BrushInput in = game_autoplay_input(a);
            game_step(a, &in, NULL);
            game_step(b, &in, NULL);
            if (t % 30 == 0) {
                TEST_ASSERT_EQUAL_HEX64(game_hash(a), game_hash(b));
            }
        }
        TEST_ASSERT_EQUAL_HEX64(game_hash(a), game_hash(b));
        game_destroy(b);
        game_destroy(a);
    }
}

static void test_autoplay_answers_an_omen_offer(void)
{
    GameState *g = game_at(1, 0, 3);
    g->phase = RUN_PHASE_REWARD;
    omens_generate_offer(g);
    g->shrines[0].hp = 2;
    const GameCommand cmd = game_autoplay_command(g);
    TEST_ASSERT_EQUAL_INT(CMD_PICK_REWARD, cmd.type);
    TEST_ASSERT_EQUAL_INT32(0, cmd.arg);
    g->shrines[0].hp = g->shrines[0].max_hp;
    const GameCommand bold = game_autoplay_command(g);
    TEST_ASSERT_EQUAL_INT(CMD_PICK_REWARD, bold.type);
    TEST_ASSERT_TRUE(bold.arg >= 0 && bold.arg < g->run.reward.choice_count);
    game_destroy(g);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_every_wave_opens_builds_to_formations_and_ends_on_a_finale);
    RUN_TEST(test_new_yokai_debut_gradually_and_every_yokai_appears);
    RUN_TEST(test_a_wave_never_mixes_more_than_five_kinds_outside_its_formations);
    RUN_TEST(test_formations_warn_before_they_land_where_they_said);
    RUN_TEST(test_formation_slots_stay_at_the_edge_and_out_of_solids);
    RUN_TEST(test_arrow_wall_ripples_instead_of_firing_one_salvo);
    RUN_TEST(test_river_and_tanuki_do_not_hold_back_the_wave);
    RUN_TEST(test_quota_adds_up_even_when_scaled);
    RUN_TEST(test_a_wave_still_ends_when_foes_leave_without_dying);
    RUN_TEST(test_treasure_appears_at_most_once_per_act);
    RUN_TEST(test_clearing_a_wave_heals_only_a_wounded_shrine);
    RUN_TEST(test_omens_are_offered_before_waves_2_and_3_but_not_in_the_first_lesson);
    RUN_TEST(test_omen_offer_has_calm_first_and_two_other_distinct_omens);
    RUN_TEST(test_picking_an_omen_starts_the_wave_under_it_and_pays_on_clear);
    RUN_TEST(test_omen_effects_reach_the_rules);
    RUN_TEST(test_wild_wind_blows_everywhere_but_around_the_shrine_and_announces_each_turn);
    RUN_TEST(test_a_turn_of_the_wind_is_announced_even_during_a_freeze);
    RUN_TEST(test_ranks_stack_exactly_one_hardship_per_step);
    RUN_TEST(test_rank_changes_shrine_boss_and_foe_health);
    RUN_TEST(test_top_rank_leaves_a_hurt_shrine_unhealed_after_a_wave);
    RUN_TEST(test_no_hit_or_second_can_melt_a_boss_and_phases_cannot_be_skipped);
    RUN_TEST(test_a_rested_boss_takes_ordinary_hits_in_full);
    RUN_TEST(test_long_chains_get_less_grace_milestone_surges_and_capped_score);
    RUN_TEST(test_scripted_waves_with_omens_replay_bit_for_bit);
    RUN_TEST(test_autoplay_answers_an_omen_offer);
    return UNITY_END();
}
