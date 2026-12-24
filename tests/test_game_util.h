#ifndef INK_TEST_GAME_UTIL_H
#define INK_TEST_GAME_UTIL_H

#include "combat/damage.h"
#include "game.h"
#include "roguelike/difficulty.h"
#include "unity.h"

/* Enemy rules are specified at neutral pressure; the campaign ramp has tests of its own. */
static inline void test_start_neutral_wave(GameState *g, int32_t wave_index)
{
    game_debug_start_wave(g, wave_index);
    g->internal.diff = difficulty_neutral();
}

/* Forgets recent damage, so the next hit on a boss lands without burst resistance. */
static inline void test_rest_boss_bar(GameState *g, EntityId boss)
{
    BossComp *b = game_boss_mut(g, boss);
    TEST_ASSERT_NOT_NULL(b);
    b->burst = 0.0f;
}

/* Brings a boss to exactly `hp` with a last ordinary hit, which is how phases are crossed. */
static inline void test_hit_boss_down_to(GameState *g, EntityId boss, int32_t hp)
{
    HealthComp *h = game_health_mut(g, boss);
    TEST_ASSERT_NOT_NULL(h);
    test_rest_boss_bar(g, boss);
    h->hp = hp + 1;
    TEST_ASSERT_EQUAL_INT32(1, combat_apply_damage(g, boss, 1, DMG_PHYSICAL, 0.0f, 0.0f));
}

/* Crosses the HP line between two phases of a boss. */
static inline void test_cross_boss_phase(GameState *g, EntityId boss)
{
    const EnemyComp *en = game_enemy(g, boss);
    const HealthComp *h = game_health(g, boss);
    TEST_ASSERT_NOT_NULL(en);
    TEST_ASSERT_NOT_NULL(h);
    test_hit_boss_down_to(g, boss,
                          en->def_id == ENEMY_BOSS_RYU ? h->max_hp * 2 / 5 : h->max_hp / 2);
}

/* Destroys one 龍玉; a single hit can no longer do that from full health. */
static inline void test_break_part(GameState *g, EntityId part)
{
    test_hit_boss_down_to(g, part, 0);
}

#endif
