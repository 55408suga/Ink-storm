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
/* 形を持たない小物の代わり。影・光・弧だけは意味を担うので落とさない */
static void draw_plain_mark(RenderState *r, const RigPart *p)
{
    const Vector2 c = {p->m.tx, p->m.ty};
    const float kx = hypotf(p->m.xx, p->m.xy);
    const float ky = hypotf(p->m.yx, p->m.yy);
    if (p->id == YP_SOFT) {
        Color rim = p->tint;
        rim.a = 0;
        ink_radial_glow(r, c, 15.0f * kx, 15.0f * ky, p->tint, rim);
    } else if (p->id == YP_PUFF) {
        ink_teardrop(r, c, (Vector2){0.0f, -1.0f}, 9.0f * ky, 12.0f * kx, p->tint);
    } else if (p->id == YP_DASH) {
        const float x = 0.5f * YOKAI_DASH_LEN;
        const float y = 0.4f * YOKAI_DASH_W;
        const Vector2 bar[4] = {aff_point(p->m, -x, -y), aff_point(p->m, x, -y),
                                aff_point(p->m, x, y), aff_point(p->m, -x, y)};
        ink_fill_poly(r, bar, 4, p->tint);
    } else if (p->id == YP_CRESCENT) {
        const float a = atan2f(p->m.xy, p->m.xx);
        const Vector2 arc[3] = {
            {c.x + cosf(a - 1.0f) * 32.0f * kx, c.y + sinf(a - 1.0f) * 32.0f * kx},
            {c.x + cosf(a) * 32.0f * kx, c.y + sinf(a) * 32.0f * kx},
            {c.x + cosf(a + 1.0f) * 32.0f * kx, c.y + sinf(a + 1.0f) * 32.0f * kx}};
        ink_stroke(
            r, arc, 3,
            (BrushProfile){
                .w_max = 5.0f * kx, .w_min_ratio = 0.3f, .entry = 0.4f, .exit = 0.4f, .seed = 31u},
            (InkTone){.color = PAL_KIN, .alpha = (float)p->tint.a / 255.0f}, 1.0f);
    }
}

/* 鍬形は一対がそろっているかで装甲の状態を示すので、外形だけの姿でも省かない */
static void draw_plain_horns(RenderState *r, const RigPart *p)
{
    const bool broken = p->id == YP_IRON_HELM_BROKEN;
    for (int s = -1; s <= (broken ? 0 : 1); s += 2) {
        const float k = (float)s;
        const Vector2 horn[3] = {aff_point(p->m, 3.0f * k, -25.0f),
                                 aff_point(p->m, 20.0f * k, -36.0f),
                                 aff_point(p->m, 26.0f * k, -55.0f)};
        const float a = (float)p->tint.a / 255.0f;
        ink_stroke(r, horn, 3,
                   (BrushProfile){.w_max = 6.4f, .w_min_ratio = 0.25f, .exit = 0.5f, .seed = 41u},
                   (InkTone){.color = PAL_SUMI_SCORCH, .alpha = a}, 1.0f);
        ink_stroke(r, horn, 3,
                   (BrushProfile){.w_max = 3.6f, .w_min_ratio = 0.25f, .exit = 0.5f, .seed = 41u},
                   (InkTone){.color = PAL_KIN, .alpha = a}, 1.0f);
    }
}

enum { PLAIN_MAX_PTS = 32 };

/* Keeps the part of a closed outline above `y_max`; each crossing edge adds one point. */
static int clip_below(const Vector2 *in, int n, float y_max, Vector2 out[PLAIN_MAX_PTS * 2])
{
    int kept = 0;
    for (int i = 0; i < n; ++i) {
        const Vector2 a = in[i];
        const Vector2 b = in[(i + 1) % n];
        if (a.y <= y_max) {
            out[kept++] = a;
        }
        if ((a.y <= y_max) != (b.y <= y_max)) {
            const float t = (y_max - a.y) / (b.y - a.y);
            out[kept++] = (Vector2){a.x + (b.x - a.x) * t, y_max};
        }
    }
    return kept;
}

void rig_draw_plain(RenderState *r, const Rig *rig, uint32_t seed, int act)
{
    Vector2 pts[PLAIN_MAX_PTS * 2];
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < rig->n; ++i) {
            const RigPart *p = &rig->part[i];
            const YokaiPartShape sh = yokai_part_shape(p->id);
            if (pass == 1 && sh.pts == NULL) {
                draw_plain_mark(r, p);
            }
            if (sh.pts == NULL || sh.n > PLAIN_MAX_PTS) {
                continue;
            }
            const YokaiPartCell *cell = &r->yokai.cells[p->id];
            const float y_max =
                p->top < 1.0f ? cell->y0 + (cell->y1 - cell->y0) * clamp01(p->top) : INFINITY;
            const int n = clip_below(sh.pts, sh.n, y_max, pts);
            if (n < 3) {
                continue;
            }
            for (int k = 0; k < n; ++k) {
                pts[k] = aff_point(p->m, pts[k].x, pts[k].y);
            }
            const float a = (float)p->tint.a / 255.0f;
            if (pass == 0) {
                if (a > 0.5f) {
                    ink_knockout(r, pts, n, 3.0f, act);
                }
                continue;
            }
            ink_fill_poly(r, pts, n, pal_color_alpha(sh.fill, sh.alpha * a));
            ink_outline_tone(r, pts, n, true, 2.8f, (Vector2){0.6f, 0.8f},
                             (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.95f * a},
                             seed + (uint32_t)i * 7u);
        }
    }
    for (int i = 0; i < rig->n; ++i) {
        const RigPart *p = &rig->part[i];
        const float a = (float)p->tint.a / 255.0f;
        float mx = 0.0f;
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
        case YP_SHADE_HEAD:
        case YP_SHADE_EYES:
            mx = 6.4f;
            ex = 3.0f;
            ey = -7.6f;
            pal = p->id == YP_SHADE_EYES ? PAL_SHU_HOT : PAL_GOFUN;
            break;
        case YP_IRON_HELM:
        case YP_IRON_HELM_BROKEN:
            draw_plain_horns(r, p);
            continue;
        case YP_IRON_EYES:
            ex = 5.6f;
            ey = -10.6f;
            pal = PAL_SHU_HOT;
            break;
        default:
            continue;
        }
        render_draw_eye_brush(r, aff_point(p->m, mx - ex, ey), 3.4f, pal, a);
        render_draw_eye_brush(r, aff_point(p->m, mx + ex, ey), 3.4f, pal, a);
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
        const bool mirrored = w < 0.0f;
        const float fade = 1.0f + (b->tail_alpha - 1.0f) * (float)i / (float)(n - 1);
        if (i > 0) {
            const int k0 = (i - 1) % span;
            const float ua = u0 + uw * (1.0f - (float)k0 / (float)span);
            const float ub = u0 + uw * (1.0f - (float)(k0 + 1) / (float)span);
            const Vector2 c[4] = {top, bot, bot_prev, top_prev};
            const float cu[4] = {ub, ub, ua, ua};
            const float cv[4] = {v0, v1, v1, v0};
            const float ca[4] = {fade, fade, a_prev, a_prev};
            for (int j = 0; j < 4; ++j) {
                /* 幅を負にすると背と腹が入れ替わり、頂点の回りも逆になって裏面として捨てられる */
                const int k = mirrored ? 3 - j : j;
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

void rig_add_dash(Rig *rig, Vector2 from, Vector2 to, float w, Color tint)
{
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    rig_add(rig, YP_DASH,
            aff((from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f, atan2f(dy, dx),
                hypotf(dx, dy) / YOKAI_DASH_LEN, w / YOKAI_DASH_W),
            tint);
}

void rig_add_shadow(Rig *rig, float x, float y, float w, float a)
{
    rig_add(rig, YP_SOFT, aff(x, y, 0.0f, w / 15.0f, w * 0.30f / 15.0f),
            pal_color_alpha(PAL_SUMI_HEAVY, a));
}

static Vector2 curve_point(const Vector2 *p, int n, int seg, float t)
{
    const Vector2 a = p[seg > 0 ? seg - 1 : 0];
    const Vector2 b = p[seg];
    const Vector2 c = p[seg + 1];
    const Vector2 d = p[seg + 2 < n ? seg + 2 : n - 1];
    const float t2 = t * t;
    const float t3 = t2 * t;
    const float ka = -0.5f * t3 + t2 - 0.5f * t;
    const float kb = 1.5f * t3 - 2.5f * t2 + 1.0f;
    const float kc = -1.5f * t3 + 2.0f * t2 + 0.5f * t;
    const float kd = 0.5f * t3 - 0.5f * t2;
    return (Vector2){ka * a.x + kb * b.x + kc * c.x + kd * d.x,
                     ka * a.y + kb * b.y + kc * c.y + kd * d.y};
}

void rig_draw_brush(RenderState *r, YokaiPartId id, const Vector2 *pts, int n, float w,
                    PaletteId pal, float alpha)
{
    enum { BRUSH_PTS = 25 };
    if (r == NULL || pts == NULL || n < 2 || w <= 0.0f || alpha <= 0.004f) {
        return;
    }
    if (r->yokai.atlas.id == 0) {
        const bool arc = id == YP_BRUSH_ARC;
        ink_stroke(r, pts, n,
                   (BrushProfile){.w_max = w,
                                  .w_min_ratio = 0.25f,
                                  .entry = arc ? 0.4f : 0.08f,
                                  .exit = arc ? 0.4f : 0.45f,
                                  .dry = id == YP_BRUSH_DRY ? 0.5f : 0.0f,
                                  .seed = 97u},
                   (InkTone){.color = pal, .alpha = alpha}, 1.0f);
        return;
    }
    Vector2 path[BRUSH_PTS];
    const int segs = n - 1;
    const int want = n == 2 ? 1 : segs * 5;
    const int count = want > BRUSH_PTS - 1 ? BRUSH_PTS - 1 : want;
    for (int i = 0; i <= count; ++i) {
        const float s = (float)i / (float)count * (float)segs;
        const int seg = (int)s < segs ? (int)s : segs - 1;
        path[i] = curve_point(pts, n, seg, s - (float)seg);
    }
    rig_draw_band(r, &(RigBand){.id = id,
                                .spine = path,
                                .n = count + 1,
                                .width = w / YOKAI_BRUSH_W,
                                .tint = pal_color_alpha(pal, alpha),
                                .tail_alpha = 1.0f});
}

void rig_draw_brush_arc(RenderState *r, Vector2 c, float radius, float a0, float a1, float w,
                        PaletteId pal, float alpha)
{
    enum { ARC_PTS = 9 };
    Vector2 pts[ARC_PTS];
    for (int i = 0; i < ARC_PTS; ++i) {
        const float a = a0 + (a1 - a0) * (float)i / (float)(ARC_PTS - 1);
        pts[i] = (Vector2){c.x + cosf(a) * radius, c.y + sinf(a) * radius};
    }
    rig_draw_brush(r, YP_BRUSH_ARC, pts, ARC_PTS, w, pal, alpha);
}

void rig_draw_ring(RenderState *r, Vector2 c, float radius, float a0, float w, PaletteId pal,
                   float alpha)
{
    enum { RING_PTS = 33 };
    if (r == NULL || w <= 0.0f || radius <= 0.0f || alpha <= 0.004f) {
        return;
    }
    Vector2 pts[RING_PTS];
    /* 入りの上へ払いを少し重ね、継ぎ目を筆の重なりに見せる */
    const float sweep = 6.28318530718f + fminf(0.5f, 9.0f / radius);
    for (int i = 0; i < RING_PTS; ++i) {
        const float a = a0 + sweep * (float)i / (float)(RING_PTS - 1);
        pts[i] = (Vector2){c.x + cosf(a) * radius, c.y + sinf(a) * radius};
    }
    if (r->yokai.atlas.id == 0) {
        ink_stroke(r, pts, RING_PTS,
                   (BrushProfile){
                       .w_max = w, .w_min_ratio = 0.5f, .entry = 0.05f, .exit = 0.08f, .seed = 97u},
                   (InkTone){.color = pal, .alpha = alpha}, 1.0f);
        return;
    }
    rig_draw_band(r, &(RigBand){.id = YP_BRUSH_EVEN,
                                .spine = pts,
                                .n = RING_PTS,
                                .width = w / YOKAI_BRUSH_W,
                                .tint = pal_color_alpha(pal, alpha),
                                .tail_alpha = 1.0f});
}
