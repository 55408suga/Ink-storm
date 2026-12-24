#ifndef INK_GAME_WAVE_SCRIPT_H
#define INK_GAME_WAVE_SCRIPT_H

#include "game.h"

#include <stdint.h>

/* One more than the longest script, so every script ends in a BEAT_END. */
#define WAVE_MAX_BEATS 11
#define BEAT_MAX_SEQ 8

typedef enum {
    BEAT_END = 0,
    BEAT_OPENING,   /* spawns its whole sequence at once */
    BEAT_BUILD,     /* one enemy per interval up to max_alive */
    BEAT_FORMATION, /* waits for the field to thin out, warns, then lands a set piece */
    BEAT_BREATHER,  /* nothing spawns */
    BEAT_FINALE     /* a denser build; grows with the build beats when the quota is scaled */
} BeatKind;

typedef struct {
    BeatKind kind;
    FormationId formation;
    int32_t count;
    int32_t max_alive;
    float interval; /* seconds between spawns, or the length of an opening pause or breather */
    int32_t seq_n;
    EnemyDefId seq[BEAT_MAX_SEQ];
} WaveBeat;

typedef struct {
    /* Spawned beyond the quota, so a wave never hangs on its last straggler. */
    int32_t spare;
    WaveBeat beats[WAVE_MAX_BEATS];
} WaveScript;

typedef struct {
    EnemyDefId boss;
    int32_t escort_n;
    EnemyDefId escorts[3];
    int32_t max_alive;
    float interval;
    int32_t seq_n;
    EnemyDefId seq[BEAT_MAX_SEQ];
} BossWaveScript;

/* stage_act is 0..GAME_MAIN_ACT_COUNT-1; wave_index is a normal wave. */
const WaveScript *wave_script_get(int32_t stage_act, int32_t wave_index);
const BossWaveScript *wave_script_boss(int32_t stage_act);

/* Seconds between two members of a formation, and how long it may hold the wave afterwards. */
float formation_stagger_s(FormationId id);
float formation_hold_s(FormationId id);
/* Kind and landing point of member `idx` of `total` attacking from `side`
 * (0 left, 1 right, 2 top, 3 bottom). 魂流し has a single member: the source of the river. */
EnemyDefId formation_member(FormationId id, int32_t stage_act, int32_t idx);
GameVec2 formation_slot(FormationId id, int32_t side, int32_t idx, int32_t total);

#endif
