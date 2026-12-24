#ifndef INK_RENDER_YOKAI_POSE_H
#define INK_RENDER_YOKAI_POSE_H

#include "part_rig.h"
#include "render_internal.h"
#include "sprite_rules.h"

#include <stdbool.h>
#include <stdint.h>

/* draw_yokai.c と draw_armed_yokai.c が共有する、1 体を描くための文脈 */

typedef struct {
    RenderState *r;
    const GameState *g;
    EntityId id;
    const TransformComp *tr;
    const EnemyComp *en;
    const StatusComp *st; /* 倒れた後は NULL */
    const HealthComp *hp; /* 倒れた後は NULL */
    const YokaiMemo *memo;
    SpritePose pose; /* 現れる・打たれる・目を回す。全妖で共通の動き */
    float knock;     /* 共通の動きを持たない見本帳でだけ使う被弾の揺れ */
    float t;
    float phase;
    float k;      /* 当たり判定の大きさに合わせた倍率 */
    float foot;   /* 体の中心から足元まで。共通の動きの支点 */
    float alpha;  /* 被弾・墨還りを含む濃さ */
    float ground; /* 接地の影の濃さ。倒れて宙を舞う間は 0 */
    float hit;    /* 被弾直後 1 → 0 */
    float gone;   /* 墨還り 0 → 1 */
    float turn;   /* 左右の向き。裏返しの途中は 0 をまたぐ */
    float speed;
    float vx, vy;
    uint32_t seed;
    int act;
} YokaiCtx;

/* 立ち姿の根元。被弾の潰れと小さなふるえを含む */
Aff yokai_body_root(const YokaiCtx *c, float dx, float dy, float lean, float sx, float sy);
/* 今の ai_state に入ってからの秒数。現れてから一度も変わっていなければ大きな値 */
float yokai_state_age(const YokaiCtx *c);

/* 影走り。under は体の下に敷く残像・襟巻・突進の予告 */
void yokai_pose_dasher(const YokaiCtx *c, Rig *rig);
void yokai_draw_dasher_under(const YokaiCtx *c, const Rig *rig);

/* 鉄鬼。under は着地の予告、over は装甲の状態を示す弧 */
void yokai_pose_diver(const YokaiCtx *c, Rig *rig);
void yokai_draw_diver_under(const YokaiCtx *c);
void yokai_draw_diver_over(const YokaiCtx *c);

#endif
