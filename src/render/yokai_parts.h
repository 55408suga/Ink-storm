#ifndef INK_RENDER_YOKAI_PARTS_H
#define INK_RENDER_YOKAI_PARTS_H

#include "palette.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 新しい妖と仕掛けの部品の絵。起動時に CPU で描いて 1 枚のアトラスへ並べる。
 * どの絵も右向き・右下が影で、原点 (0, 0) が関節（支点）になる */

#define YOKAI_ATLAS_W 2048
#define YOKAI_ATLAS_H 1024

typedef enum {
    /* 共有の小物。白く描いた SOFT から PUFF までは描くときに色を掛ける */
    YP_SOFT = 0,
    YP_BRUSH,      /* x1 側で入り、x0 側へ払う筆線 */
    YP_BRUSH_DRY,  /* 払いがかすれる */
    YP_BRUSH_ARC,  /* 両端が細る */
    YP_BRUSH_EVEN, /* 端だけが細る。閉じた輪に使う */
    YP_CRESCENT,
    YP_SWIRL,
    YP_SPARK,
    YP_PUFF,
    YP_DROP,
    YP_DASH, /* 予告の破線の 1 粒。長い筆線を縮めると隣の絵を拾って濁る */
    /* 人魂 */
    YP_SOUL,
    YP_SOUL_FACE,
    /* 焙烙小僧 */
    YP_POT,
    YP_POT_HOT,
    YP_POT_FACE_RUN,
    YP_POT_FACE_PANIC,
    YP_POT_FACE_OUT,
    YP_POT_BODY,
    YP_POT_ARM,
    YP_POT_LEG,
    YP_FUSE,
    /* 宝狸 */
    YP_TANUKI_BODY,
    YP_TANUKI_HEAD,
    YP_TANUKI_TAIL,
    YP_TANUKI_ARM,
    YP_TANUKI_LEG,
    YP_BUNDLE,
    YP_LEAF,
    /* 達磨 */
    YP_DARUMA_HEAD,
    YP_DARUMA_LAYER_A,
    YP_DARUMA_LAYER_B,
    YP_DARUMA_LAYER_C,
    /* 雲外鏡 */
    YP_MIRROR_DISC,
    YP_MIRROR_BACK,
    YP_MIRROR_FACE,
    YP_MIRROR_FOG,
    YP_MIRROR_HANDLE,
    YP_CLOUD,
    /* 塗壁 */
    YP_WALL_TALL,
    YP_WALL_TALL_CRACK,
    YP_WALL_WIDE,
    YP_WALL_WIDE_CRACK,
    YP_WALL_EYES,
    /* 影走り */
    YP_SHADE_CLOAK,
    YP_SHADE_HEAD,
    YP_SHADE_EYES,
    YP_SHADE_ARM,
    YP_SHADE_LEG,
    /* 鉄鬼。BROKEN は鎧が割れている間 */
    YP_IRON_HELM,
    YP_IRON_HELM_BROKEN,
    YP_IRON_EYES,
    YP_IRON_BODY,
    YP_IRON_BODY_BROKEN,
    YP_IRON_PLATE,
    YP_IRON_ARM,
    YP_IRON_LEG,
    /* 仕掛け */
    YP_BAMBOO,
    YP_BAMBOO_STAND,
    YP_BAMBOO_ROCK,
    YP_SHIDE,
    YP_STREAMER,
    /* 弾。どれも +x へ飛ぶ */
    YP_SHOT_ARROW,
    YP_SHOT_FIRE,
    YP_SHOT_ORB,
    YP_SHOT_SICKLE,
    YP_SHOT_OFUDA,
    /* 奥義: 墨龍・天狗礫・火鳥。胴は左右がつながる 1 節 */
    YP_DRAGON_BODY,
    YP_DRAGON_HEAD,
    YP_DRAGON_TAIL,
    YP_DRAGON_CLAW,
    YP_STONE,
    YP_BIRD,
    YP_BIRD_WING,
    YP_BIRD_TAIL,
    YP_COUNT
} YokaiPartId;

/* 筆線の絵の太さ。帯の倍率は「描きたい太さ / この値」 */
#define YOKAI_BRUSH_W 10.0f
#define YOKAI_DASH_LEN 14.0f
#define YOKAI_DASH_W 4.6f

typedef struct {
    float x0, y0, x1, y1; /* 支点から見た範囲 px */
    int tx, ty, tw, th;   /* 絵の区画 */
    int hx, hy, hw, hh;   /* 紙抜き縁の区画。縁を持たない部品は 0 */
} YokaiPartCell;

/* 全部品をアトラスへ詰める。入り切らなければ false */
bool yokai_parts_layout(YokaiPartCell out[YP_COUNT]);
/* 1 部品を描いて自分の区画だけに書く。部品どうしは独立で、別スレッドから同時に呼べる。
 * grain は sumi_canvas_grain_init 済みの紙の粒（読むだけ）、atlas は RGBA8 で 0 埋め済み */
bool yokai_part_paint(YokaiPartId id, const YokaiPartCell *cell, float *grain,
                      unsigned char *atlas);

typedef struct {
    const Vector2 *pts; /* NULL なら代わりの形を持たない */
    int n;
    PaletteId fill;
    float alpha;
} YokaiPartShape;

/* アトラスを作れない環境で、同じ関節のまま筆描画プリミティブへ落とすための外形 */
YokaiPartShape yokai_part_shape(YokaiPartId id);

#endif
