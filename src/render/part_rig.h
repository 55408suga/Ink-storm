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

enum { RIG_CAP = 40, RIG_SPINE_MAX = 24 };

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
void rig_add_shadow(Rig *rig, float x, float y, float w, float a);
void rig_draw(RenderState *r, const Rig *rig, uint32_t seed, int act);
/* grow は縁取りを四方へ広げる px */
void rig_draw_halo(RenderState *r, const Rig *rig, float grow, Color tint);
void rig_draw_plain(RenderState *r, const Rig *rig, uint32_t seed, int act);
/* 絵を背骨に沿って曲げる帯。spine は頭（x1 側）から尾（x0 側）へ、width は支点から上下への倍率 */
void rig_draw_strip(RenderState *r, YokaiPartId id, bool halo, const Vector2 *spine, int n,
                    float width, Color tint, float tail_alpha);

#endif
