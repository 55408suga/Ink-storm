#ifndef INK_RENDER_PROP_RULES_H
#define INK_RENDER_PROP_RULES_H

#include "game.h"

#include <stdbool.h>
#include <stdint.h>

/* raylib に依存しない仕掛け・誘導・宵闇の描画判定（単体テスト対象） */

/* 見切りの輪: 近づく敵弾の濃さ。輪の外 PROP_RING_APPROACH_PX で 0、輪の上と内側で 1 */
#define PROP_RING_APPROACH_PX 84.0f
float prop_ring_heat(float dist_px);

typedef struct {
    float tilt; /* 筒の傾き rad。負で口が上、正で口が下 */
    float pour; /* 口から流れ出る量 0..1 */
    float idle; /* 倒れた後の休み 0..1。1 の間は溜まらない */
} PropShishi;
PropShishi prop_shishi_pose(const GimmickComp *gim, float time_s);

/* 筆先から閉じる点までを、筆の勢いのまま結ぶ弧。点数を返し、案内しないときは 0 */
int32_t prop_enso_ghost(const EnsoState *e, GameVec2 *out, int32_t cap);
/* 囲んだ数を置く場所。輪の外側で、画面からはみ出さない */
GameVec2 prop_enso_badge_pos(const EnsoState *e);

/* 三柱結界: 同じ属性で灯っている霊柱を集める */
int32_t prop_lit_pillars(const GameState *g, GimmickElemKind elem, GameVec2 *out, int32_t cap);

/* 鳥居: 返し弾が今の速さのまま開口を抜けるなら、近いほど 1 へ。dx, dy は弾から門の中心まで */
#define PROP_GATE_APPROACH_PX 420.0f
float prop_gate_approach(float dx, float dy, float vx, float vy, float half_gap);

/* 宵闇: 流体と同じ格子の低解像度の幕。濃さは PROP_VEIL_MAX を超えず、紙と墨の差が必ず残る */
#define PROP_VEIL_W FLUID_W
#define PROP_VEIL_H FLUID_H
#define PROP_VEIL_MAX 0.68f
#define PROP_VEIL_SHOT_MAX 0.30f /* 敵弾の位置での上限 */
enum { PROP_MAX_LIGHTS = 320 };

typedef struct {
    float x, y, radius;
    float strength; /* 0..1 */
    float warmth;   /* 0..1。灯や火の色味 */
} PropLight;

int32_t prop_veil_lights(const GameState *g, PropLight *out, int32_t cap);
/* dark・warm は PROP_VEIL_W * PROP_VEIL_H 個 */
void prop_veil_build(const PropLight *lights, int32_t n, const FluidState *fluid, float fade,
                     uint8_t *dark, uint8_t *warm);
float prop_veil_fade_step(float fade, bool active, float dt);

#endif
