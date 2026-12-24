#ifndef INK_APP_MOTION_LERP_H
#define INK_APP_MOTION_LERP_H

#include "game.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t index;
    int32_t trail_slot; /* 位置と同じ値を持つ弾の軌跡の先端。なければ -1 */
    GameVec2 pos;       /* 描画後に書き戻す本来の値 */
} MotionPatch;

/* 60 Hz より速い画面で、直近 2 ティックの間の位置を描画の間だけ GameState に載せる */
typedef struct {
    bool valid;
    uint64_t tick;
    uint32_t count;
    uint32_t gen[ECS_MAX_ENTITIES];
    bool alive[ECS_MAX_ENTITIES];
    GameVec2 pos[ECS_MAX_ENTITIES];
    uint32_t patch_count;
    MotionPatch patch[ECS_MAX_ENTITIES];
    int32_t ryu_slot; /* 一筆龍の胴の軌跡の先端。なければ -1 */
    GameVec2 ryu_pos;
} MotionLerp;

void motion_lerp_reset(MotionLerp *m);
void motion_lerp_capture(MotionLerp *m, const GameState *g); /* 各ティックの直前 */
/* 描画の直前に載せ、直後に必ず restore する。restore 後の状態は apply 前とビット単位で同じ */
void motion_lerp_apply(MotionLerp *m, GameState *g, float alpha);
void motion_lerp_restore(MotionLerp *m, GameState *g);

#endif
