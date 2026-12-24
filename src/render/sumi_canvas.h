#ifndef INK_RENDER_SUMI_CANVAS_H
#define INK_RENDER_SUMI_CANVAS_H

#include "palette.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* CPU の水墨画布。起動時に 1 度だけ部品の絵を描き、アトラスへ焼く。GL は呼ばない。
 * 座標はゲーム内 px（原点は部品の支点）で、画布の texel へは scale を掛けて写す */

#define SUMI_GRAIN_PX 128

typedef struct {
    int x0, y0, x1, y1; /* 半開区間 */
} SumiBox;

typedef struct {
    int w, h;
    float scale;
    float ox, oy;  /* 画布左上の座標 */
    float *rgba;   /* 乗算済み */
    float *clip;   /* 現在の形の被覆率 */
    float *inset;  /* 現在の形の縁から内側への距離 px */
    float *cov;    /* 1 筆ぶんの被覆率。各筆の終わりに 0 へ戻す */
    float *grain;  /* 継ぎ目のない SUMI_GRAIN_PX 四方の紙の粒 */
    SumiBox box;   /* 現在の形の範囲 */
    uint32_t seed; /* 筆ごとに進める */
} SumiCanvas;

typedef struct {
    PaletteId pigment;
    float ink;    /* 面全体の墨の濃さ 0..1 */
    float shade;  /* 右下の影側に足す濃さ */
    float pool;   /* 縁の墨溜まり */
    float mottle; /* たらし込みのむら */
    float alpha;
} SumiWash;

typedef struct {
    PaletteId pal;
    float alpha;
    float w;     /* 最大の太さ px */
    float entry; /* 入りの長さの比 */
    float exit;  /* 払いの長さの比 */
    float dry;   /* かすれ 0..1 */
    bool clip;   /* 現在の形の内側だけに描く */
} SumiBrush;

/* 1 枚の画布に要る float の個数（rgba・clip・inset・cov・grain） */
size_t sumi_canvas_floats(int w, int h);
/* mem は sumi_canvas_floats(max_w, max_h) 個以上。借用で、解放は呼び出し側 */
void sumi_canvas_grain_init(float *grain);
bool sumi_canvas_begin(SumiCanvas *c, float *mem, size_t mem_floats, int w, int h, float scale,
                       float ox, float oy, uint32_t seed);

/* 閉じた Catmull-Rom 曲線を現在の形にする */
void sumi_shape(SumiCanvas *c, const Vector2 *pts, int n);
/* 角を丸めない折れ線の形 */
void sumi_shape_poly(SumiCanvas *c, const Vector2 *pts, int n);
void sumi_shape_ellipse(SumiCanvas *c, float cx, float cy, float rx, float ry, float rot);

void sumi_fill(SumiCanvas *c, SumiWash wash);
/* 形の内側へ墨を差す・胡粉を置く柔らかい斑 */
void sumi_glaze(SumiCanvas *c, float cx, float cy, float rx, float ry, float rot, float amount);
void sumi_lift(SumiCanvas *c, float cx, float cy, float rx, float ry, float rot, float amount);
void sumi_erase(SumiCanvas *c, float amount);

void sumi_stroke(SumiCanvas *c, const Vector2 *pts, int n, SumiBrush b);
void sumi_line(SumiCanvas *c, float x0, float y0, float x1, float y1, SumiBrush b);
/* 光は左上。影側を太くした輪郭線を、所々かすれさせて引く */
void sumi_contour(SumiCanvas *c, const Vector2 *pts, int n, bool closed, bool smooth, float w,
                  float alpha);
void sumi_blob(SumiCanvas *c, float cx, float cy, float rx, float ry, float rot, PaletteId pal,
               float alpha, float softness);

/* 乗算済み float を直線アルファの RGBA8 にする。透明域の RGB は bleed で埋め、ミップの縁を汚さない
 */
void sumi_canvas_export(const SumiCanvas *c, PaletteId bleed, unsigned char *out);

#endif
