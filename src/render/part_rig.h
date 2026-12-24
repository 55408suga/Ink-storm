#ifndef INK_RENDER_PART_RIG_H
#define INK_RENDER_PART_RIG_H

#include "render_internal.h"
#include "yokai_parts.h"

#include <stdbool.h>
#include <stdint.h>

/* 起動時に描いた部品（yokai_parts）を関節でつないで描く。1 部品は四角形 1 枚 */

/* x' = xx*x + yx*y + tx、y' = xy*x + yy*y + ty */
typedef struct {
    float xx, xy, yx, yy, tx, ty;
} Aff;

typedef struct {
    YokaiPartId id;
    Aff m;
    Color tint;
    float top; /* 上端からこの割合だけを見せる。1 なら全体 */
} RigPart;

enum { RIG_CAP = 40 };

typedef struct {
    RigPart part[RIG_CAP];
    int n;
} Rig;

Aff aff(float x, float y, float rot, float sx, float sy);
Aff aff_mul(Aff a, Aff b); /* b を先に適用する */
Vector2 aff_point(Aff m, float x, float y);
Color rig_alpha(float a);
Color rig_halo_color(int act, float a);

void rig_add(Rig *rig, YokaiPartId id, Aff m, Color tint);
/* 予告の線の 1 粒。紙の縁が要るときは rig_draw_halo を先に呼ぶ */
void rig_add_dash(Rig *rig, Vector2 from, Vector2 to, float w, Color tint);
void rig_add_shadow(Rig *rig, float x, float y, float w, float a);
void rig_draw(RenderState *r, const Rig *rig, uint32_t seed, int act);
/* grow は縁取りを四方へ広げる px */
void rig_draw_halo(RenderState *r, const Rig *rig, float grow, Color tint);
void rig_draw_plain(RenderState *r, const Rig *rig, uint32_t seed, int act);

/* 絵を背骨に沿って曲げる帯。spine は頭（部品の x1 側）から尾（x0 側）へ並べる */
typedef struct {
    YokaiPartId id;
    bool halo;
    const Vector2 *spine;
    const float *widths; /* 点ごとの上下の倍率。NULL なら width で一定 */
    float width;
    int n;
    int tile_segs; /* 絵 1 枚を割り当てる区間の数。0 なら全体で 1 枚 */
    Color tint;
    float tail_alpha;
} RigBand;
void rig_draw_band(RenderState *r, const RigBand *b);

/* 焼いた筆線（YP_BRUSH*）を制御点に沿って曲げる。pts[0] が入り、末尾が払い。w は太さ px */
void rig_draw_brush(RenderState *r, YokaiPartId id, const Vector2 *pts, int n, float w,
                    PaletteId pal, float alpha);
void rig_draw_brush_arc(RenderState *r, Vector2 c, float radius, float a0, float a1, float w,
                        PaletteId pal, float alpha);
/* 閉じた輪。a0 は筆の入り */
void rig_draw_ring(RenderState *r, Vector2 c, float radius, float a0, float w, PaletteId pal,
                   float alpha);

#endif
