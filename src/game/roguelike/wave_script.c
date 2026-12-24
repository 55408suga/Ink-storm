#include "roguelike/wave_script.h"

#include "core.h"

#include <math.h>
#include <stddef.h>

#define SEQ(...)                                                                                   \
    .seq = {__VA_ARGS__},                                                                          \
    .seq_n = (int32_t)(sizeof((EnemyDefId[]){__VA_ARGS__}) / sizeof(EnemyDefId))
#define OPENING(n, pause, ...)                                                                     \
    {.kind = BEAT_OPENING, .count = (n), .interval = (pause), SEQ(__VA_ARGS__)}
#define BUILD(n, alive, every, ...)                                                                \
    {.kind = BEAT_BUILD, .count = (n), .max_alive = (alive), .interval = (every), SEQ(__VA_ARGS__)}
#define FINALE(n, alive, every, ...)                                                               \
    {.kind = BEAT_FINALE, .count = (n), .max_alive = (alive), .interval = (every), SEQ(__VA_ARGS__)}
#define FORMATION(id, n) {.kind = BEAT_FORMATION, .formation = (id), .count = (n)}
#define BREATHER(secs) {.kind = BEAT_BREATHER, .interval = (secs)}

static const WaveScript k_waves[GAME_MAIN_ACT_COUNT][GAME_BOSS_WAVE_INDEX] =
    {
        {
            /* 1-1: can you turn a shot around? */
            {.spare = 2,
             .beats =
                 {
                     OPENING(4, 1.8f, ENEMY_ARCHER, ENEMY_ARCHER, ENEMY_LANTERN_FIRE, ENEMY_ARCHER),
                     BUILD(3, 5, 1.5f, ENEMY_ARCHER, ENEMY_ARCHER, ENEMY_LANTERN_FIRE),
                     FORMATION(FORMATION_ARROW_WALL, 3),
                     BREATHER(2.4f),
                     FINALE(4, 6, 1.0f, ENEMY_ARCHER, ENEMY_LANTERN_FIRE, ENEMY_ARCHER),
                 }},
            /* 1-2: things that walk, and a river worth waiting for. */
            {.spare = 2,
             .beats =
                 {
                     OPENING(4, 2.4f, ENEMY_UMBRELLA, ENEMY_ARCHER, ENEMY_UMBRELLA, ENEMY_ARCHER),
                     BUILD(6, 5, 1.6f, ENEMY_UMBRELLA, ENEMY_ARCHER, ENEMY_LANTERN_FIRE),
                     FORMATION(FORMATION_SPIRIT_RIVER, 10),
                     BREATHER(2.0f),
                     BUILD(4, 5, 1.4f, ENEMY_ARCHER, ENEMY_UMBRELLA),
                     FORMATION(FORMATION_PINCER, 4),
                     BREATHER(2.2f),
                     FINALE(6, 6, 1.1f, ENEMY_ARCHER, ENEMY_UMBRELLA, ENEMY_LANTERN_FIRE),
                 }},
            /* 1-3: where should the bomb go off? */
            {.spare = 2,
             .beats =
                 {
                     OPENING(4, 2.4f, ENEMY_HOROKU, ENEMY_ARCHER, ENEMY_SHADOW_DASHER,
                             ENEMY_ARCHER),
                     BUILD(7, 6, 1.45f, ENEMY_HOROKU, ENEMY_ARCHER, ENEMY_UMBRELLA, ENEMY_ARCHER),
                     FORMATION(FORMATION_PINCER, 6),
                     BREATHER(2.2f),
                     BUILD(4, 6, 1.3f, ENEMY_SHADOW_DASHER, ENEMY_ARCHER),
                     FORMATION(FORMATION_ARROW_WALL, 5),
                     BREATHER(2.2f),
                     FINALE(8, 7, 1.0f, ENEMY_HOROKU, ENEMY_ARCHER, ENEMY_SHADOW_DASHER,
                            ENEMY_UMBRELLA),
                 }},
        },
        {
            /* 2-1: heavies the wind will not move. Which way does each layer fly? */
            {.spare = 2,
             .beats =
                 {
                     OPENING(4, 2.4f, ENEMY_DARUMA, ENEMY_LANTERN_STORM, ENEMY_KAMAITACHI,
                             ENEMY_ARCHER),
                     BUILD(7, 6, 1.45f, ENEMY_ARCHER, ENEMY_KAMAITACHI, ENEMY_LANTERN_STORM,
                           ENEMY_DARUMA),
                     FORMATION(FORMATION_DARUMA_MARCH, 3),
                     BREATHER(2.4f),
                     BUILD(4, 6, 1.3f, ENEMY_ARCHER, ENEMY_KAMAITACHI),
                     FORMATION(FORMATION_SPIRIT_RIVER, 12),
                     BREATHER(2.0f),
                     FINALE(9, 7, 1.0f, ENEMY_LANTERN_STORM, ENEMY_DARUMA, ENEMY_ARCHER,
                            ENEMY_KAMAITACHI),
                 }},
            /* 2-2: a mirror stands between the shots and their owners. */
            {.spare = 3,
             .beats =
                 {
                     OPENING(4, 2.4f, ENEMY_MIRROR, ENEMY_ARCHER, ENEMY_STONE_ONI, ENEMY_ARCHER),
                     BUILD(7, 6, 1.4f, ENEMY_ARCHER, ENEMY_LANTERN_STORM, ENEMY_ARCHER,
                           ENEMY_MIRROR),
                     FORMATION(FORMATION_ARROW_WALL, 6),
                     BREATHER(2.2f),
                     BUILD(5, 7, 1.25f, ENEMY_STONE_ONI, ENEMY_ARCHER, ENEMY_LANTERN_STORM),
                     FORMATION(FORMATION_DARUMA_MARCH, 3),
                     BREATHER(2.2f),
                     FINALE(10, 8, 0.95f, ENEMY_ARCHER, ENEMY_MIRROR, ENEMY_LANTERN_STORM,
                            ENEMY_STONE_ONI, ENEMY_ARCHER),
                 }},
            /* 2-3: everything runs at you. */
            {.spare = 2,
             .beats =
                 {
                     OPENING(5, 2.2f, ENEMY_IRON_DIVER, ENEMY_SHADOW_DASHER, ENEMY_ARCHER,
                             ENEMY_UMBRELLA, ENEMY_ARCHER),
                     BUILD(7, 7, 1.3f, ENEMY_SHADOW_DASHER, ENEMY_ARCHER, ENEMY_HOROKU,
                           ENEMY_ARCHER),
                     FORMATION(FORMATION_CHARGE, 6),
                     BREATHER(2.2f),
                     BUILD(5, 7, 1.2f, ENEMY_IRON_DIVER, ENEMY_ARCHER, ENEMY_UMBRELLA),
                     FORMATION(FORMATION_PINCER, 6),
                     BREATHER(2.2f),
                     FINALE(10, 8, 0.9f, ENEMY_SHADOW_DASHER, ENEMY_ARCHER, ENEMY_HOROKU,
                            ENEMY_IRON_DIVER, ENEMY_ARCHER),
                 }},
        },
        {
            /* 3-1: walls to slam against, and fire next to thunder. */
            {.spare = 3,
             .beats =
                 {
                     OPENING(5, 2.2f, ENEMY_NURIKABE, ENEMY_INK_LEECH, ENEMY_LANTERN_FIRE,
                             ENEMY_SHADOW_DASHER, ENEMY_LANTERN_STORM),
                     BUILD(7, 7, 1.25f, ENEMY_LANTERN_FIRE, ENEMY_SHADOW_DASHER,
                           ENEMY_LANTERN_STORM, ENEMY_INK_LEECH),
                     FORMATION(FORMATION_ELEMENT_RING, 6),
                     BREATHER(2.2f),
                     BUILD(5, 7, 1.15f, ENEMY_HOROKU, ENEMY_NURIKABE, ENEMY_LANTERN_FIRE),
                     FORMATION(FORMATION_CHARGE, 6),
                     BREATHER(2.0f),
                     FINALE(8, 8, 0.9f, ENEMY_LANTERN_STORM, ENEMY_SHADOW_DASHER,
                            ENEMY_LANTERN_FIRE, ENEMY_HOROKU),
                 }},
            /* 3-2: a fox keeps the pack alive. Whom do you stop first? */
            {.spare = 3,
             .beats =
                 {
                     OPENING(5, 2.2f, ENEMY_OFUDA_FOX, ENEMY_STONE_ONI, ENEMY_ARCHER,
                             ENEMY_KAMAITACHI, ENEMY_ARCHER),
                     BUILD(9, 7, 1.2f, ENEMY_ARCHER, ENEMY_KAMAITACHI, ENEMY_INK_LEECH,
                           ENEMY_ARCHER, ENEMY_STONE_ONI),
                     FORMATION(FORMATION_ARROW_WALL, 7),
                     BREATHER(2.2f),
                     BUILD(6, 8, 1.1f, ENEMY_OFUDA_FOX, ENEMY_KAMAITACHI, ENEMY_ARCHER),
                     FORMATION(FORMATION_SPIRIT_RIVER, 14),
                     BREATHER(2.0f),
                     FINALE(12, 8, 0.85f, ENEMY_ARCHER, ENEMY_STONE_ONI, ENEMY_KAMAITACHI,
                            ENEMY_OFUDA_FOX, ENEMY_ARCHER),
                 }},
            /* 3-3: the parade before the dragon. */
            {.spare = 3,
             .beats =
                 {
                     OPENING(5, 2.2f, ENEMY_MIRROR, ENEMY_DARUMA, ENEMY_ARCHER, ENEMY_IRON_DIVER,
                             ENEMY_LANTERN_FIRE),
                     BUILD(8, 8, 1.15f, ENEMY_ARCHER, ENEMY_DARUMA, ENEMY_LANTERN_STORM,
                           ENEMY_HOROKU),
                     FORMATION(FORMATION_DARUMA_MARCH, 4),
                     BREATHER(2.2f),
                     BUILD(5, 8, 1.05f, ENEMY_IRON_DIVER, ENEMY_ARCHER, ENEMY_LANTERN_FIRE),
                     FORMATION(FORMATION_ELEMENT_RING, 6),
                     BREATHER(2.0f),
                     FORMATION(FORMATION_CHARGE, 8),
                     BREATHER(1.8f),
                     FINALE(12, 9, 0.8f, ENEMY_ARCHER, ENEMY_IRON_DIVER, ENEMY_LANTERN_STORM,
                            ENEMY_DARUMA, ENEMY_LANTERN_FIRE),
                 }},
        },
};

static const BossWaveScript k_boss_waves[GAME_MAIN_ACT_COUNT] = {
    {.boss = ENEMY_BOSS_TENGU,
     .escort_n = 1,
     .escorts = {ENEMY_ARCHER},
     .max_alive = 2,
     .interval = 5.0f,
     SEQ(ENEMY_UMBRELLA, ENEMY_ARCHER)},
    {.boss = ENEMY_BOSS_NUE,
     .escort_n = 1,
     .escorts = {ENEMY_ARCHER},
     .max_alive = 2,
     .interval = 5.5f,
     SEQ(ENEMY_ARCHER, ENEMY_HOROKU, ENEMY_LANTERN_FIRE)},
    {.boss = ENEMY_BOSS_RYU,
     .escort_n = 0,
     .max_alive = 2,
     .interval = 6.0f,
     SEQ(ENEMY_UMBRELLA, ENEMY_LANTERN_FIRE, ENEMY_LANTERN_STORM)},
};

const WaveScript *wave_script_get(int32_t stage_act, int32_t wave_index)
{
    if (stage_act < 0 || stage_act >= GAME_MAIN_ACT_COUNT || wave_index < 0 ||
        wave_index >= GAME_BOSS_WAVE_INDEX) {
        return NULL;
    }
    return &k_waves[stage_act][wave_index];
}

const BossWaveScript *wave_script_boss(int32_t stage_act)
{
    return stage_act >= 0 && stage_act < GAME_MAIN_ACT_COUNT ? &k_boss_waves[stage_act] : NULL;
}

float formation_stagger_s(FormationId id)
{
    switch (id) {
    case FORMATION_ARROW_WALL:
        return 0.12f;
    case FORMATION_PINCER:
        return 0.42f;
    case FORMATION_DARUMA_MARCH:
        return 1.20f;
    case FORMATION_CHARGE:
        return 0.70f;
    case FORMATION_ELEMENT_RING:
        return 0.18f;
    case FORMATION_SPIRIT_RIVER:
    case FORMATION_NONE:
    case FORMATION_COUNT:
    default:
        return 0.25f;
    }
}

float formation_hold_s(FormationId id)
{
    switch (id) {
    case FORMATION_SPIRIT_RIVER:
        return 8.0f;
    case FORMATION_DARUMA_MARCH:
        return 9.0f;
    case FORMATION_ARROW_WALL:
    case FORMATION_ELEMENT_RING:
        return 8.0f;
    default:
        return 6.5f;
    }
}

EnemyDefId formation_member(FormationId id, int32_t stage_act, int32_t idx)
{
    switch (id) {
    case FORMATION_SPIRIT_RIVER:
        return ENEMY_HITODAMA;
    case FORMATION_DARUMA_MARCH:
        return ENEMY_DARUMA;
    case FORMATION_PINCER:
        /* Mirrored pairs, so both flanks always bring the same threat. */
        return stage_act > 0 && (idx / 2) % 2 == 1 ? ENEMY_SHADOW_DASHER : ENEMY_UMBRELLA;
    case FORMATION_CHARGE:
        return idx % 2 == 0 ? ENEMY_SHADOW_DASHER : ENEMY_UMBRELLA;
    case FORMATION_ELEMENT_RING:
        return idx % 2 == 0 ? ENEMY_LANTERN_FIRE : ENEMY_LANTERN_STORM;
    case FORMATION_ARROW_WALL:
    case FORMATION_NONE:
    case FORMATION_COUNT:
    default:
        return ENEMY_ARCHER;
    }
}

static GameVec2 edge_point(int32_t side, float t)
{
    const float w = (float)INK_SCREEN_W;
    const float h = (float)INK_SCREEN_H;
    switch (side & 3) {
    case 0:
        return (GameVec2){76.0f, 140.0f + (h - 270.0f) * t};
    case 1:
        return (GameVec2){w - 76.0f, 140.0f + (h - 270.0f) * t};
    case 2:
        return (GameVec2){250.0f + (w - 500.0f) * t, 96.0f};
    default:
        return (GameVec2){250.0f + (w - 500.0f) * t, h - 86.0f};
    }
}

GameVec2 formation_slot(FormationId id, int32_t side, int32_t idx, int32_t total)
{
    const float cx = (float)INK_SCREEN_W * 0.5f;
    const float cy = (float)INK_SCREEN_H * 0.5f;
    static const float k_lanes[3] = {0.50f, 0.28f, 0.72f};
    switch (id) {
    case FORMATION_ARROW_WALL:
        return edge_point(side, total > 1 ? (float)idx / (float)(total - 1) : 0.5f);
    case FORMATION_PINCER: {
        /* Left and right (or top and bottom) at once, one lane per pair. */
        const int32_t flank = (side & 2) | (idx & 1);
        return edge_point(flank, k_lanes[(idx / 2) % 3]);
    }
    case FORMATION_SPIRIT_RIVER: {
        const float x = (side & 1) == 0 ? 90.0f : (float)INK_SCREEN_W - 90.0f;
        const float y = (side & 2) == 0 ? 130.0f : (float)INK_SCREEN_H - 120.0f;
        return (GameVec2){x, y};
    }
    case FORMATION_DARUMA_MARCH:
        return edge_point(side & 1, k_lanes[idx % 3]);
    case FORMATION_CHARGE:
        return edge_point(side & 1, k_lanes[(idx + 1) % 3]);
    case FORMATION_ELEMENT_RING: {
        const float a = 6.2831853f * ((float)idx + 0.5f) / (float)(total > 0 ? total : 1);
        return (GameVec2){cx + cosf(a) * 520.0f, cy + sinf(a) * 258.0f};
    }
    case FORMATION_NONE:
    case FORMATION_COUNT:
    default:
        return edge_point(side, 0.5f);
    }
}
