#include "part_rig.h"

#include "core.h"
#include "draw_entities_internal.h"
#include "ink_prims.h"
#include "rlgl.h"

#include <math.h>
#include <stddef.h>

static float clamp01(float v) { return isfinite(v) ? ink_clampf(v, 0.0f, 1.0f) : 0.0f; }

Aff aff(float x, float y, float rot, float sx, float sy)
{
    const float c = cosf(rot);
    const float s = sinf(rot);
    return (Aff){c * sx, s * sx, -s * sy, c * sy, x, y};
}

Aff aff_mul(Aff a, Aff b)
{
    return (Aff){a.xx * b.xx + a.yx * b.xy,        a.xy * b.xx + a.yy * b.xy,
                 a.xx * b.yx + a.yx * b.yy,        a.xy * b.yx + a.yy * b.yy,
                 a.xx * b.tx + a.yx * b.ty + a.tx, a.xy * b.tx + a.yy * b.ty + a.ty};
}

Vector2 aff_point(Aff m, float x, float y)
{
    return (Vector2){m.xx * x + m.yx * y + m.tx, m.xy * x + m.yy * y + m.ty};
}

Color rig_alpha(float a)
{
    Color c = pal_white();
    c.a = (unsigned char)(clamp01(a) * 255.0f + 0.5f);
    return c;
}

void rig_add(Rig *rig, YokaiPartId id, Aff m, Color tint)
{
    if (rig->n < RIG_CAP && tint.a > 0) {
        rig->part[rig->n++] = (RigPart){.id = id, .m = m, .tint = tint, .top = 1.0f};
    }
}

/* grow は縁取りを四方へ広げる px */
static void emit_part(RenderState *r, const RigPart *p, bool halo, float grow, Color tint)
{
    const YokaiPartCell *cell = &r->yokai.cells[p->id];
    const float w = cell->x1 - cell->x0;
    const float h = cell->y1 - cell->y0;
    const float gx = grow / fmaxf(hypotf(p->m.xx, p->m.xy), 0.05f);
    const float gy = grow / fmaxf(hypotf(p->m.yx, p->m.yy), 0.05f);
    const float shown = clamp01(p->top);
    const Vector2 v[4] = {
        aff_point(p->m, cell->x0 - gx, cell->y0 - gy),
        aff_point(p->m, cell->x0 - gx, cell->y0 + h * shown + gy),
        aff_point(p->m, cell->x0 + w + gx, cell->y0 + h * shown + gy),
        aff_point(p->m, cell->x0 + w + gx, cell->y0 - gy),
    };
    const float iu = 1.0f / (float)YOKAI_ATLAS_W;
    const float iv = 1.0f / (float)YOKAI_ATLAS_H;
    const float u0 = (float)(halo ? cell->hx : cell->tx) * iu;
    const float v0 = (float)(halo ? cell->hy : cell->ty) * iv;
    const float u1 = u0 + (float)(halo ? cell->hw : cell->tw) * iu;
    const float v1 = v0 + (float)(halo ? cell->hh : cell->th) * iv * shown;
    const float u[4] = {u0, u0, u1, u1};
    const float tv[4] = {v0, v1, v1, v0};
    const bool mirrored = p->m.xx * p->m.yy - p->m.xy * p->m.yx < 0.0f;
    rlColor4ub(tint.r, tint.g, tint.b, tint.a);
    for (int i = 0; i < 4; ++i) {
        const int k = mirrored ? 3 - i : i;
        rlTexCoord2f(u[k], tv[k]);
        rlVertex2f(v[k].x, v[k].y);
    }
    r->metrics.prim_verts += 4;
}

static bool atlas_begin(RenderState *r, int quads)
{
    if (r->yokai.atlas.id == 0 || quads <= 0) {
        return false;
    }
    rlCheckRenderBatchLimit(quads * 4);
    rlSetTexture(r->yokai.atlas.id);
    rlBegin(RL_QUADS);
    rlNormal3f(0.0f, 0.0f, 1.0f);
    return true;
}

static void atlas_end(void)
{
    rlEnd();
    rlSetTexture(0);
}

/* アトラスのない環境では、同じ関節に外形だけを筆で描く */
void rig_draw_plain(RenderState *r, const Rig *rig, uint32_t seed, int act)
{
    Vector2 pts[32];
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < rig->n; ++i) {
            const RigPart *p = &rig->part[i];
            const YokaiPartShape sh = yokai_part_shape(p->id);
            if (sh.pts == NULL || sh.n > 32 || p->top < 0.5f) {
                continue;
            }
            for (int k = 0; k < sh.n; ++k) {
                pts[k] = aff_point(p->m, sh.pts[k].x, sh.pts[k].y);
            }
            const float a = (float)p->tint.a / 255.0f;
            if (pass == 0) {
                if (a > 0.5f) {
                    ink_knockout(r, pts, sh.n, 3.0f, act);
                }
                continue;
            }
            ink_fill_poly(r, pts, sh.n, pal_color_alpha(sh.fill, sh.alpha * a));
            ink_outline_tone(r, pts, sh.n, true, 2.8f, (Vector2){0.6f, 0.8f},
                             (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.95f * a},
                             seed + (uint32_t)i * 7u);
        }
    }
    for (int i = 0; i < rig->n; ++i) {
        const RigPart *p = &rig->part[i];
        const float a = (float)p->tint.a / 255.0f;
        float ex = 5.0f;
        float ey = 0.0f;
        PaletteId pal = PAL_SUMI_SCORCH;
        switch (p->id) {
        case YP_SOUL_FACE:
            ex = 2.8f;
            break;
        case YP_POT_FACE_RUN:
        case YP_POT_FACE_PANIC:
        case YP_POT_FACE_OUT:
            ey = -16.0f;
            pal = PAL_GOFUN;
            break;
        case YP_TANUKI_HEAD:
            ey = -11.0f;
            break;
        case YP_DARUMA_HEAD:
            ey = -25.0f;
            ex = 7.0f;
            pal = PAL_GOFUN;
            break;
        case YP_MIRROR_FACE:
            ex = 6.6f;
            break;
        case YP_WALL_EYES:
            ex = 8.4f;
            break;
        default:
            continue;
        }
        render_draw_eye_brush(r, aff_point(p->m, -ex, ey), 3.4f, pal, a);
        render_draw_eye_brush(r, aff_point(p->m, ex, ey), 3.4f, pal, a);
    }
}

void rig_draw(RenderState *r, const Rig *rig, uint32_t seed, int act)
{
    if (atlas_begin(r, rig->n)) {
        for (int i = 0; i < rig->n; ++i) {
            emit_part(r, &rig->part[i], false, 0.0f, rig->part[i].tint);
        }
        atlas_end();
    } else {
        rig_draw_plain(r, rig, seed, act);
    }
}

Color rig_halo_color(int act, float a)
{
    Color c = ink_knockout_color(act);
    c.a = (unsigned char)((float)c.a * clamp01(a) + 0.5f);
    return c;
}

void rig_draw_halo(RenderState *r, const Rig *rig, float grow, Color tint)
{
    if (!atlas_begin(r, rig->n)) {
        return;
    }
    for (int i = 0; i < rig->n; ++i) {
        const RigPart *p = &rig->part[i];
        if (r->yokai.cells[p->id].hw > 0 && p->tint.a > 96) {
            emit_part(r, p, true, grow, tint);
        }
    }
    atlas_end();
}

/* 絵を背骨に沿って曲げる帯。spine は頭（x1 側）から尾（x0 側）へ、half は支点から上下への幅 */
void rig_draw_band(RenderState *r, const RigBand *b)
{
    const int n = b->n;
    if (n < 2 || !atlas_begin(r, n)) {
        return;
    }
    const YokaiPartCell *cell = &r->yokai.cells[b->id];
    const float iu = 1.0f / (float)YOKAI_ATLAS_W;
    const float iv = 1.0f / (float)YOKAI_ATLAS_H;
    /* 継ぎ目で隣の余白を拾わないよう、端の 1 texel を使わない */
    const float trim = b->tile_segs > 0 ? 1.0f : 0.0f;
    const float u0 = ((float)(b->halo ? cell->hx : cell->tx) + trim) * iu;
    const float uw = ((float)(b->halo ? cell->hw : cell->tw) - 2.0f * trim) * iu;
    const float v0 = (float)(b->halo ? cell->hy : cell->ty) * iv;
    const float v1 = v0 + (float)(b->halo ? cell->hh : cell->th) * iv;
    const int span = b->tile_segs > 0 ? b->tile_segs : n - 1;
    Vector2 top_prev = {0};
    Vector2 bot_prev = {0};
    float a_prev = 1.0f;
    for (int i = 0; i < n; ++i) {
        const Vector2 p = b->spine[i > 0 ? i - 1 : 0];
        const Vector2 q = b->spine[i + 1 < n ? i + 1 : n - 1];
        const float dx = p.x - q.x;
        const float dy = p.y - q.y;
        const float w =
            (b->widths != NULL ? b->widths[i] : b->width) / fmaxf(hypotf(dx, dy), 1e-3f);
        const Vector2 up = {dy * w, -dx * w};
        const Vector2 at = b->spine[i];
        const Vector2 top = {at.x - up.x * cell->y0, at.y - up.y * cell->y0};
        const Vector2 bot = {at.x - up.x * cell->y1, at.y - up.y * cell->y1};
        const float fade = 1.0f + (b->tail_alpha - 1.0f) * (float)i / (float)(n - 1);
        if (i > 0) {
            const int k0 = (i - 1) % span;
            const float ua = u0 + uw * (1.0f - (float)k0 / (float)span);
            const float ub = u0 + uw * (1.0f - (float)(k0 + 1) / (float)span);
            const Vector2 c[4] = {top, bot, bot_prev, top_prev};
            const float cu[4] = {ub, ub, ua, ua};
            const float cv[4] = {v0, v1, v1, v0};
            const float ca[4] = {fade, fade, a_prev, a_prev};
            for (int k = 0; k < 4; ++k) {
                rlColor4ub(b->tint.r, b->tint.g, b->tint.b,
                           (unsigned char)((float)b->tint.a * ca[k]));
                rlTexCoord2f(cu[k], cv[k]);
                rlVertex2f(c[k].x, c[k].y);
            }
            r->metrics.prim_verts += 4;
        }
        top_prev = top;
        bot_prev = bot;
        a_prev = fade;
    }
    atlas_end();
}

void rig_add_shadow(Rig *rig, float x, float y, float w, float a)
{
    rig_add(rig, YP_SOFT, aff(x, y, 0.0f, w / 15.0f, w * 0.30f / 15.0f),
            pal_color_alpha(PAL_SUMI_HEAVY, a));
}
