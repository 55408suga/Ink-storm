#include "yokai_parts.h"

#include "core.h"
#include "sprite_rules.h"
#include "sumi_canvas.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define COUNT_OF(a) ((int)(sizeof(a) / sizeof((a)[0])))

static const float k_part_pi = 3.14159265359f;

typedef void (*PartPaintFn)(SumiCanvas *c);

typedef struct {
    float x0, y0, x1, y1;
    float scale;
    PaletteId bleed;
    PartPaintFn paint;
    YokaiPartShape shape;
    bool halo;
    bool tile; /* 左右をつないで繰り返す。縁の計算も横方向に周期とみなす */
} PartDef;

static SumiBrush brush(PaletteId pal, float alpha, float w, float entry, float exit, float dry)
{
    return (SumiBrush){.pal = pal,
                       .alpha = alpha,
                       .w = w,
                       .entry = entry,
                       .exit = exit,
                       .dry = dry,
                       .clip = false};
}

static SumiBrush brush_in(PaletteId pal, float alpha, float w, float entry, float exit, float dry)
{
    SumiBrush b = brush(pal, alpha, w, entry, exit, dry);
    b.clip = true;
    return b;
}

static void arc_line(SumiCanvas *c, float cx, float cy, float rx, float ry, float a0, float a1,
                     SumiBrush b)
{
    Vector2 pts[13];
    for (int i = 0; i < 13; ++i) {
        const float a = a0 + (a1 - a0) * (float)i / 12.0f;
        pts[i] = (Vector2){cx + cosf(a) * rx, cy + sinf(a) * ry};
    }
    sumi_stroke(c, pts, 13, b);
}

static void spiral_line(SumiCanvas *c, float cx, float cy, float r0, float r1, float a0,
                        float turns, SumiBrush b)
{
    Vector2 pts[20];
    for (int i = 0; i < 20; ++i) {
        const float t = (float)i / 19.0f;
        const float a = a0 + turns * 2.0f * k_part_pi * t;
        const float rad = r0 + (r1 - r0) * t;
        pts[i] = (Vector2){cx + cosf(a) * rad, cy + sinf(a) * rad};
    }
    sumi_stroke(c, pts, 20, b);
}

/* ---- 共有の小物 ---- */

static void paint_soft(SumiCanvas *c)
{
    sumi_blob(c, 0.0f, 0.0f, 15.0f, 15.0f, 0.0f, PAL_GOFUN, 1.0f, 1.0f);
}

static void paint_brush_line(SumiCanvas *c, float entry, float exit, float dry)
{
    static const Vector2 line[] = {{95.0f, 0.0f}, {64.0f, 0.4f}, {32.0f, -0.4f}, {1.0f, 0.0f}};
    sumi_stroke(c, line, COUNT_OF(line), brush(PAL_GOFUN, 1.0f, YOKAI_BRUSH_W, entry, exit, dry));
}

static void paint_brush_clean(SumiCanvas *c) { paint_brush_line(c, 0.14f, 0.55f, 0.0f); }
static void paint_brush_dry(SumiCanvas *c) { paint_brush_line(c, 0.10f, 0.50f, 0.80f); }
static void paint_brush_arc(SumiCanvas *c) { paint_brush_line(c, 0.42f, 0.42f, 0.30f); }
static void paint_brush_even(SumiCanvas *c) { paint_brush_line(c, 0.08f, 0.14f, 0.25f); }

static void paint_dash(SumiCanvas *c)
{
    sumi_line(c, -0.5f * YOKAI_DASH_LEN, 0.0f, 0.5f * YOKAI_DASH_LEN, 0.0f,
              brush(PAL_GOFUN, 1.0f, YOKAI_DASH_W, 0.25f, 0.35f, 0.0f));
}

static void paint_crescent(SumiCanvas *c)
{
    arc_line(c, 0.0f, 0.0f, 32.0f, 32.0f, -1.05f, 1.05f,
             brush(PAL_GOFUN, 1.0f, 6.0f, 0.45f, 0.45f, 0.35f));
    arc_line(c, 0.0f, 0.0f, 36.5f, 36.5f, -0.55f, 0.72f,
             brush(PAL_GOFUN, 0.75f, 1.8f, 0.30f, 0.50f, 0.30f));
}

static void paint_swirl(SumiCanvas *c)
{
    spiral_line(c, 0.0f, 0.0f, 0.8f, 5.6f, 0.4f, 1.55f,
                brush(PAL_GOFUN, 1.0f, 1.9f, 0.12f, 0.35f, 0.1f));
}

static void paint_spark(SumiCanvas *c)
{
    static const float len[7] = {11.0f, 6.5f, 9.5f, 5.5f, 10.5f, 7.0f, 6.0f};
    for (int i = 0; i < 7; ++i) {
        const float a = -1.35f + (float)i * (2.0f * k_part_pi / 7.0f) + ((i & 1) ? 0.12f : -0.08f);
        sumi_line(c, cosf(a) * 0.5f, sinf(a) * 0.5f, cosf(a) * len[i], sinf(a) * len[i],
                  brush(PAL_GOFUN, 1.0f, 3.2f, 0.0f, 0.95f, 0.0f));
    }
    sumi_blob(c, 0.0f, 0.0f, 3.4f, 3.0f, 0.3f, PAL_GOFUN, 1.0f, 0.5f);
}

static void paint_puff(SumiCanvas *c)
{
    static const Vector2 cloud[] = {{-9.0f, 2.0f}, {-8.5f, -4.0f}, {-3.0f, -8.0f}, {3.5f, -7.5f},
                                    {9.0f, -3.5f}, {9.5f, 2.5f},   {4.5f, 7.0f},   {-3.0f, 7.5f}};
    sumi_shape(c, cloud, COUNT_OF(cloud));
    sumi_blob(c, 0.0f, 0.0f, 11.0f, 9.5f, 0.0f, PAL_GOFUN, 0.70f, 0.9f);
    sumi_blob(c, -3.0f, -2.0f, 6.0f, 5.0f, 0.2f, PAL_GOFUN, 0.45f, 0.8f);
    spiral_line(c, 1.5f, 0.0f, 1.5f, 7.0f, 2.2f, 0.9f,
                brush_in(PAL_GOFUN, 0.8f, 2.0f, 0.2f, 0.5f, 0.3f));
}

static void paint_drop(SumiCanvas *c)
{
    static const Vector2 drop[] = {{0.0f, -4.6f}, {1.8f, -0.8f}, {2.2f, 1.6f},
                                   {0.0f, 3.4f},  {-2.2f, 1.6f}, {-1.8f, -0.8f}};
    sumi_shape(c, drop, COUNT_OF(drop));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .ink = 0.02f, .shade = 0.10f, .alpha = 1.0f});
    sumi_contour(c, drop, COUNT_OF(drop), true, true, 1.3f, 0.95f);
}

/* ---- 人魂 ---- */

static const Vector2 k_soul[] = {
    {10.0f, 0.5f},    {8.8f, -5.0f},   {4.0f, -8.8f},   {-3.0f, -9.2f},  {-9.0f, -8.0f},
    {-15.5f, -10.5f}, {-13.5f, -6.4f}, {-20.0f, -5.4f}, {-29.0f, -7.0f}, {-26.5f, -3.4f},
    {-35.0f, -2.4f},  {-45.0f, -3.6f}, {-36.0f, 1.0f},  {-27.0f, 2.2f},  {-32.0f, 6.4f},
    {-21.0f, 4.6f},   {-13.5f, 6.4f},  {-7.5f, 8.6f},   {0.0f, 9.2f},    {6.4f, 6.8f},
};

static void paint_soul(SumiCanvas *c)
{
    sumi_shape(c, k_soul, COUNT_OF(k_soul));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.03f,
                            .shade = 0.05f,
                            .pool = 0.46f,
                            .mottle = 0.10f,
                            .alpha = 0.97f});
    sumi_blob(c, -3.0f, 0.2f, 11.0f, 7.0f, 0.0f, PAL_AO_HOT, 0.42f, 1.0f);
    sumi_lift(c, 1.5f, 0.0f, 8.0f, 6.2f, 0.0f, 0.95f);
    static const Vector2 flow[4][4] = {
        {{-3.0f, -6.4f}, {-11.0f, -5.4f}, {-20.0f, -3.4f}, {-31.0f, -3.6f}},
        {{-5.0f, -1.5f}, {-14.0f, -1.2f}, {-25.0f, 0.2f}, {-40.0f, -2.2f}},
        {{-3.5f, 6.2f}, {-11.0f, 4.6f}, {-19.0f, 2.8f}, {-28.0f, 4.0f}},
        {{-6.0f, 2.6f}, {-13.0f, 2.2f}, {-20.0f, 1.2f}, {-27.0f, 0.8f}},
    };
    for (int i = 0; i < 4; ++i) {
        sumi_stroke(c, flow[i], 4,
                    brush_in(PAL_SUMI_LIGHT, i == 1 ? 0.75f : 0.60f, 1.2f, 0.3f, 0.6f, 0.25f));
    }
    sumi_contour(c, k_soul, COUNT_OF(k_soul), true, true, 2.1f, 0.94f);
}

static void paint_soul_face(SumiCanvas *c)
{
    static const Vector2 eye_l[] = {{-4.0f, -2.2f}, {-2.9f, -0.6f}, {-1.4f, 0.0f}};
    static const Vector2 eye_r[] = {{4.4f, -2.2f}, {3.3f, -0.6f}, {1.8f, 0.0f}};
    sumi_stroke(c, eye_l, 3, brush(PAL_SUMI_SCORCH, 0.94f, 2.3f, 0.25f, 0.3f, 0.0f));
    sumi_stroke(c, eye_r, 3, brush(PAL_SUMI_SCORCH, 0.94f, 2.3f, 0.25f, 0.3f, 0.0f));
    sumi_blob(c, 0.3f, 3.6f, 1.2f, 1.7f, 0.0f, PAL_SUMI_DARK, 0.92f, 0.3f);
}

/* ---- 焙烙小僧 ---- */

static const Vector2 k_pot[] = {
    {0.0f, -31.5f},  {8.6f, -29.8f},   {14.4f, -23.6f},  {16.2f, -15.0f},
    {13.4f, -6.0f},  {6.6f, -0.6f},    {-0.6f, 0.4f},    {-7.4f, -1.2f},
    {-13.8f, -6.8f}, {-15.8f, -15.4f}, {-13.8f, -24.0f}, {-8.0f, -30.0f},
};

static void paint_pot(SumiCanvas *c)
{
    static const Vector2 lip[] = {{-6.4f, -29.0f}, {-5.6f, -34.0f}, {-6.8f, -36.0f},
                                  {0.0f, -37.2f},  {6.8f, -36.0f},  {5.6f, -34.0f},
                                  {6.4f, -29.0f},  {0.0f, -27.8f}};
    sumi_shape(c, lip, COUNT_OF(lip));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.60f,
                            .shade = 0.25f,
                            .pool = 0.12f,
                            .mottle = 0.1f,
                            .alpha = 1.0f});
    sumi_contour(c, lip, COUNT_OF(lip), true, true, 1.8f, 0.96f);

    sumi_shape(c, k_pot, COUNT_OF(k_pot));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.56f,
                            .shade = 0.36f,
                            .pool = 0.16f,
                            .mottle = 0.22f,
                            .alpha = 1.0f});
    /* 轆轤目 */
    for (int i = 0; i < 6; ++i) {
        const float y = -27.0f + (float)i * 4.6f;
        const float half = sqrtf(fmaxf(0.0f, 1.0f - powf((y + 15.5f) / 16.4f, 2.0f))) * 15.6f;
        const Vector2 line[] = {{-half, y - 0.6f}, {0.0f, y + 2.0f}, {half, y - 0.6f}};
        sumi_stroke(
            c, line, 3,
            brush_in((i & 1) ? PAL_SUMI_SCORCH : PAL_SUMI_LIGHT, 0.34f, 1.1f, 0.3f, 0.4f, 0.5f));
    }
    sumi_lift(c, -7.5f, -23.0f, 6.4f, 4.2f, -0.75f, 0.92f);
    sumi_lift(c, -10.8f, -14.0f, 2.2f, 5.0f, 0.1f, 0.45f);
    arc_line(c, 0.0f, -15.5f, 13.6f, 13.4f, 0.25f, 1.25f,
             brush_in(PAL_SUMI_CLEAR, 0.50f, 1.6f, 0.4f, 0.5f, 0.3f));
    /* 首に巻いた縄 */
    static const Vector2 rope[] = {
        {-8.6f, -29.2f}, {-3.0f, -27.0f}, {3.0f, -27.0f}, {8.6f, -29.4f}};
    sumi_stroke(c, rope, 4, brush(PAL_SUMI_SCORCH, 0.95f, 4.4f, 0.1f, 0.12f, 0.0f));
    sumi_stroke(c, rope, 4, brush(PAL_GOFUN, 0.95f, 2.5f, 0.1f, 0.12f, 0.0f));
    for (int i = 0; i < 6; ++i) {
        const float x = -6.6f + (float)i * 2.6f;
        const float y = -27.4f - 0.030f * x * x;
        sumi_line(c, x - 0.8f, y + 1.2f, x + 0.9f, y - 1.2f,
                  brush(PAL_SUMI_DARK, 0.9f, 0.9f, 0.1f, 0.2f, 0.0f));
    }
    sumi_contour(c, k_pot, COUNT_OF(k_pot), true, true, 2.7f, 0.98f);
}

static void paint_pot_hot(SumiCanvas *c)
{
    /* 窯割れから覗く火。爆ぜる直前だけ重ねる */
    static const Vector2 crack[4][4] = {
        {{-1.0f, -28.0f}, {-4.0f, -23.0f}, {-2.6f, -19.6f}, {-6.0f, -15.0f}},
        {{11.0f, -24.0f}, {8.0f, -20.5f}, {10.4f, -16.0f}, {7.6f, -12.0f}},
        {{-13.0f, -10.0f}, {-8.6f, -8.6f}, {-7.0f, -4.8f}, {-3.0f, -3.0f}},
        {{13.0f, -8.0f}, {8.4f, -6.8f}, {6.6f, -3.6f}, {3.0f, -2.2f}},
    };
    for (int i = 0; i < 4; ++i) {
        sumi_stroke(c, crack[i], 4, brush(PAL_SHU, 0.80f, 4.0f, 0.3f, 0.5f, 0.1f));
    }
    for (int i = 0; i < 4; ++i) {
        sumi_stroke(c, crack[i], 4, brush(PAL_SHU_HOT, 1.0f, 1.9f, 0.2f, 0.4f, 0.0f));
    }
}

static void paint_round_eye(SumiCanvas *c, float x, float y, float rx, float ry, float px, float py,
                            float pr)
{
    sumi_blob(c, x, y, rx + 1.1f, ry + 1.1f, 0.0f, PAL_SUMI_SCORCH, 0.98f, 0.12f);
    sumi_blob(c, x, y, rx, ry, 0.0f, PAL_GOFUN, 1.0f, 0.12f);
    sumi_blob(c, px, py, pr, pr * 1.12f, 0.0f, PAL_SUMI_SCORCH, 1.0f, 0.2f);
    sumi_blob(c, px - pr * 0.32f, py - pr * 0.42f, pr * 0.34f, pr * 0.34f, 0.0f, PAL_GOFUN, 0.95f,
              0.4f);
}

static void paint_pot_face_run(SumiCanvas *c)
{
    paint_round_eye(c, -3.8f, -15.6f, 3.7f, 4.0f, -2.2f, -14.8f, 1.8f);
    paint_round_eye(c, 7.2f, -15.8f, 3.4f, 3.9f, 8.4f, -15.0f, 1.8f);
    /* 目の上を土の色で斜めに塗り込め、力んだ目つきにする */
    sumi_line(c, -9.4f, -20.2f, 1.4f, -16.8f, brush(PAL_SUMI_SCORCH, 1.0f, 4.4f, 0.1f, 0.2f, 0.0f));
    sumi_line(c, 12.4f, -20.4f, 3.0f, -16.8f, brush(PAL_SUMI_SCORCH, 1.0f, 4.2f, 0.1f, 0.2f, 0.0f));
    sumi_line(c, -9.0f, -22.2f, 0.0f, -19.0f, brush(PAL_GOFUN, 0.94f, 2.0f, 0.3f, 0.6f, 0.2f));
    sumi_line(c, 12.6f, -22.4f, 4.8f, -19.0f, brush(PAL_GOFUN, 0.94f, 2.0f, 0.3f, 0.6f, 0.2f));
    /* 鬨の声 */
    static const Vector2 cry[] = {{-2.4f, -8.8f}, {2.4f, -9.8f}, {7.4f, -9.2f},
                                  {7.0f, -4.6f},  {2.6f, -2.6f}, {-1.4f, -4.4f}};
    sumi_shape(c, cry, COUNT_OF(cry));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .ink = 1.0f, .alpha = 1.0f});
    sumi_blob(c, 2.8f, -4.0f, 2.6f, 1.5f, 0.0f, PAL_BENGARA, 0.95f, 0.4f);
    sumi_line(c, -0.8f, -9.4f, 0.2f, -6.4f, brush_in(PAL_GOFUN, 1.0f, 1.9f, 0.0f, 0.8f, 0.0f));
    sumi_line(c, 6.0f, -9.6f, 5.2f, -6.6f, brush_in(PAL_GOFUN, 1.0f, 1.9f, 0.0f, 0.8f, 0.0f));
    Vector2 rim[COUNT_OF(cry) + 1];
    memcpy(rim, cry, sizeof cry);
    rim[COUNT_OF(cry)] = cry[0];
    sumi_stroke(c, rim, COUNT_OF(rim), brush(PAL_GOFUN, 0.94f, 1.3f, 0.1f, 0.2f, 0.15f));
}

static void paint_pot_face_panic(SumiCanvas *c)
{
    paint_round_eye(c, -3.8f, -16.4f, 4.4f, 5.2f, -3.2f, -16.0f, 1.2f);
    paint_round_eye(c, 7.2f, -16.6f, 4.2f, 5.1f, 7.8f, -16.2f, 1.2f);
    sumi_line(c, -8.4f, -23.4f, -2.0f, -25.0f, brush(PAL_GOFUN, 0.96f, 2.0f, 0.2f, 0.3f, 0.0f));
    sumi_line(c, 12.0f, -23.6f, 5.6f, -25.2f, brush(PAL_GOFUN, 0.96f, 2.0f, 0.2f, 0.3f, 0.0f));
    static const Vector2 gape[] = {{-1.8f, -7.8f}, {2.0f, -9.4f}, {6.2f, -8.0f},
                                   {6.4f, -4.4f},  {2.2f, -2.8f}, {-1.6f, -4.2f}};
    sumi_shape(c, gape, COUNT_OF(gape));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .ink = 0.98f, .alpha = 1.0f});
    sumi_contour(c, gape, COUNT_OF(gape), true, true, 1.2f, 0.98f);
    sumi_line(c, -0.4f, -8.0f, 5.0f, -8.0f, brush_in(PAL_GOFUN, 0.95f, 1.7f, 0.1f, 0.1f, 0.0f));
    arc_line(c, 2.2f, -5.8f, 4.9f, 4.2f, 0.0f, 2.0f * k_part_pi,
             brush(PAL_GOFUN, 0.80f, 0.8f, 0.0f, 0.0f, 0.1f));
}

static void paint_pot_face_out(SumiCanvas *c)
{
    const SumiBrush b = brush(PAL_GOFUN, 0.92f, 1.9f, 0.15f, 0.25f, 0.0f);
    static const Vector2 lid_l[] = {{-7.2f, -16.4f}, {-3.6f, -14.4f}, {-0.4f, -16.0f}};
    static const Vector2 lid_r[] = {{3.8f, -16.2f}, {7.2f, -14.6f}, {10.6f, -16.6f}};
    sumi_stroke(c, lid_l, 3, b);
    sumi_stroke(c, lid_r, 3, b);
    static const Vector2 mouth[] = {{-0.6f, -6.0f}, {2.2f, -7.6f}, {5.2f, -6.2f}};
    sumi_stroke(c, mouth, 3, b);
}

static const Vector2 k_pot_body[] = {
    {-5.0f, -11.5f}, {4.6f, -11.8f}, {7.6f, -5.5f}, {9.4f, 1.0f},
    {2.0f, 2.6f},    {-3.6f, 2.8f},  {-8.8f, 1.2f}, {-7.0f, -5.5f},
};

static void paint_pot_body(SumiCanvas *c)
{
    sumi_shape(c, k_pot_body, COUNT_OF(k_pot_body));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.05f,
                            .shade = 0.38f,
                            .pool = 0.24f,
                            .mottle = 0.08f,
                            .alpha = 1.0f});
    for (int i = 0; i < 5; ++i) {
        const float x = -7.0f + (float)i * 3.6f;
        sumi_line(c, x, 2.4f, x + 1.4f, -0.9f,
                  brush_in(PAL_SUMI_HEAVY, 0.7f, 1.3f, 0.1f, 0.6f, 0.1f));
    }
    static const Vector2 lapel[] = {{-3.8f, -11.6f}, {1.6f, -7.0f}, {2.4f, -3.0f}};
    static const Vector2 lapel2[] = {{4.4f, -11.6f}, {1.8f, -7.4f}, {0.0f, -4.6f}};
    sumi_stroke(c, lapel, 3, brush_in(PAL_SUMI_DARK, 0.92f, 2.2f, 0.1f, 0.2f, 0.0f));
    sumi_stroke(c, lapel2, 3, brush_in(PAL_SUMI_DARK, 0.92f, 1.8f, 0.1f, 0.3f, 0.0f));
    static const Vector2 belt[] = {{-8.0f, -3.0f}, {0.0f, -1.6f}, {8.4f, -3.4f}};
    sumi_stroke(c, belt, 3, brush_in(PAL_SUMI_SCORCH, 0.95f, 2.8f, 0.05f, 0.05f, 0.1f));
    sumi_contour(c, k_pot_body, COUNT_OF(k_pot_body), true, true, 1.9f, 0.96f);
}

static void paint_pot_arm(SumiCanvas *c)
{
    sumi_shape_ellipse(c, 1.2f, 8.6f, 2.7f, 2.4f, 0.4f);
    sumi_fill(
        c,
        (SumiWash){.pigment = PAL_GOFUN, .ink = 0.06f, .shade = 0.3f, .pool = 0.2f, .alpha = 1.0f});
    arc_line(c, 1.2f, 8.6f, 2.7f, 2.4f, -0.4f, 5.4f,
             brush(PAL_SUMI_SCORCH, 0.95f, 1.3f, 0, 0.1f, 0));
    static const Vector2 sleeve[] = {
        {-2.6f, -1.8f}, {2.4f, -2.0f}, {4.2f, 5.6f}, {0.6f, 7.2f}, {-3.2f, 6.2f}};
    sumi_shape(c, sleeve, COUNT_OF(sleeve));
    sumi_fill(c,
              (SumiWash){
                  .pigment = PAL_GOFUN, .ink = 0.06f, .shade = 0.34f, .pool = 0.2f, .alpha = 1.0f});
    sumi_contour(c, sleeve, COUNT_OF(sleeve), true, true, 1.6f, 0.95f);
}

static const Vector2 k_leg[] = {{-2.6f, -1.6f}, {2.4f, -1.6f}, {3.2f, 3.6f},  {1.8f, 7.6f},
                                {6.4f, 9.6f},   {6.6f, 11.6f}, {0.0f, 12.2f}, {-2.0f, 10.4f},
                                {-1.8f, 7.0f},  {-3.0f, 3.2f}};

static void paint_leg(SumiCanvas *c, float ink)
{
    sumi_shape(c, k_leg, COUNT_OF(k_leg));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = ink,
                            .shade = 0.24f,
                            .pool = 0.16f,
                            .mottle = 0.06f,
                            .alpha = 1.0f});
    sumi_contour(c, k_leg, COUNT_OF(k_leg), true, true, 1.6f, 0.96f);
    for (int i = 0; i < 2; ++i) {
        const float x = 3.4f + (float)i * 1.6f;
        sumi_line(c, x, 9.8f, x + 0.3f, 11.4f,
                  brush(PAL_SUMI_SCORCH, 0.85f, 0.7f, 0.0f, 0.4f, 0.0f));
    }
}

static void paint_pot_leg(SumiCanvas *c) { paint_leg(c, 0.07f); }
static void paint_tanuki_leg(SumiCanvas *c) { paint_leg(c, 0.66f); }

static void paint_fuse(SumiCanvas *c)
{
    /* 付け根が x = 0、火口が x = 26 */
    static const Vector2 cord[] = {{-1.0f, 0.0f}, {9.0f, 0.3f}, {18.0f, -0.3f}, {27.0f, 0.0f}};
    sumi_stroke(c, cord, 4, brush(PAL_SUMI_SCORCH, 0.98f, 4.4f, 0.0f, 0.0f, 0.0f));
    sumi_stroke(c, cord, 4, brush(PAL_GOFUN, 1.0f, 2.5f, 0.0f, 0.0f, 0.0f));
    for (int i = 0; i < 11; ++i) {
        const float x = 0.2f + (float)i * 2.5f;
        sumi_line(c, x, 1.5f, x + 1.9f, -1.5f,
                  brush(PAL_SUMI_HEAVY, 0.95f, 0.9f, 0.1f, 0.2f, 0.0f));
    }
}

/* ---- 宝狸 ---- */

static const Vector2 k_tanuki_body[] = {
    {1.0f, -25.0f},  {10.0f, -22.5f},  {17.0f, -13.5f}, {20.5f, -1.5f},
    {17.0f, 8.5f},   {6.0f, 13.0f},    {-6.0f, 13.0f},  {-15.0f, 8.5f},
    {-18.5f, -2.0f}, {-14.5f, -14.0f}, {-7.0f, -22.5f},
};

static void fur_ticks(SumiCanvas *c, const Vector2 *pts, int n, float len, PaletteId pal,
                      float alpha)
{
    float cx = 0.0f;
    float cy = 0.0f;
    for (int i = 0; i < n; ++i) {
        cx += pts[i].x / (float)n;
        cy += pts[i].y / (float)n;
    }
    for (int i = 0; i < n; ++i) {
        const Vector2 a = pts[i];
        const Vector2 b = pts[(i + 1) % n];
        for (int k = 0; k < 3; ++k) {
            const float t = ((float)k + 0.3f) / 3.0f;
            const float x = a.x + (b.x - a.x) * t;
            const float y = a.y + (b.y - a.y) * t;
            const float dx = x - cx;
            const float dy = y - cy;
            const float dl = fmaxf(hypotf(dx, dy), 1e-3f);
            const float l = len * (0.7f + 0.5f * (float)((i * 5 + k * 3) % 4) / 3.0f);
            const float ux = dx / dl;
            const float uy = dy / dl + 0.35f;
            const Vector2 tick[2] = {{x - ux * l * 0.85f, y - uy * l * 0.85f},
                                     {x + ux * l * 0.10f, y + uy * l * 0.10f}};
            sumi_stroke(c, tick, 2, brush(pal, alpha, 1.2f, 0.5f, 0.3f, 0.1f));
        }
    }
}

static void paint_tanuki_body(SumiCanvas *c)
{
    sumi_shape(c, k_tanuki_body, COUNT_OF(k_tanuki_body));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.44f,
                            .shade = 0.34f,
                            .pool = 0.16f,
                            .mottle = 0.26f,
                            .alpha = 1.0f});
    sumi_lift(c, -9.0f, -13.0f, 6.0f, 8.0f, 0.5f, 0.50f);
    fur_ticks(c, k_tanuki_body, COUNT_OF(k_tanuki_body), 5.0f, PAL_SUMI_SCORCH, 0.70f);
    sumi_contour(c, k_tanuki_body, COUNT_OF(k_tanuki_body), true, true, 2.6f, 0.98f);

    static const Vector2 belly[] = {{8.0f, -14.5f}, {15.0f, -9.0f}, {17.6f, 0.0f},
                                    {13.8f, 7.6f},  {5.4f, 10.0f},  {-3.0f, 7.2f},
                                    {-6.0f, -1.0f}, {-2.4f, -10.0f}};
    sumi_shape(c, belly, COUNT_OF(belly));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.0f,
                            .shade = 0.20f,
                            .pool = 0.20f,
                            .mottle = 0.06f,
                            .alpha = 1.0f});
    sumi_contour(c, belly, COUNT_OF(belly), true, true, 1.2f, 0.70f);
    spiral_line(c, 7.0f, 1.4f, 0.5f, 3.2f, 0.6f, 1.2f,
                brush(PAL_SUMI_HEAVY, 0.80f, 1.2f, 0.2f, 0.4f, 0));
    arc_line(c, 6.0f, -1.0f, 9.6f, 9.0f, 0.35f, 1.15f,
             brush_in(PAL_SUMI_LIGHT, 0.7f, 1.1f, 0.3f, 0.5f, 0.2f));
}

static const Vector2 k_tanuki_head[] = {
    {-3.0f, -22.4f}, {5.0f, -22.6f},  {12.0f, -18.6f},  {15.8f, -12.4f},  {19.0f, -8.4f},
    {18.0f, -3.6f},  {12.0f, 0.2f},   {3.0f, 3.0f},     {-7.0f, 2.6f},    {-17.0f, 2.0f},
    {-14.8f, -3.6f}, {-19.0f, -8.6f}, {-13.4f, -13.0f}, {-10.4f, -19.0f},
};

static void paint_tanuki_head(SumiCanvas *c)
{
    static const float ear_x[2] = {-9.6f, 5.0f};
    static const float ear_y[2] = {-21.4f, -23.4f};
    for (int i = 0; i < 2; ++i) {
        sumi_shape_ellipse(c, ear_x[i], ear_y[i], 4.8f, 5.0f, i == 0 ? -0.5f : 0.2f);
        sumi_fill(
            c, (SumiWash){
                   .pigment = PAL_GOFUN, .ink = 0.80f, .shade = 0.2f, .pool = 0.1f, .alpha = 1.0f});
        sumi_lift(c, ear_x[i] + 0.6f, ear_y[i] + 1.0f, 2.8f, 3.0f, 0.0f, 0.7f);
        arc_line(c, ear_x[i], ear_y[i], 4.8f, 5.0f, 2.4f, 7.0f,
                 brush(PAL_SUMI_SCORCH, 0.96f, 1.8f, 0.1f, 0.1f, 0.0f));
    }
    sumi_shape(c, k_tanuki_head, COUNT_OF(k_tanuki_head));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.30f,
                            .shade = 0.24f,
                            .pool = 0.18f,
                            .mottle = 0.20f,
                            .alpha = 1.0f});
    /* 額から鼻先への白い筋と頬。隈との差でたぬきの面になる */
    sumi_lift(c, 12.4f, -4.6f, 9.0f, 5.4f, 0.15f, 1.0f);
    sumi_lift(c, 4.4f, -16.0f, 3.4f, 7.4f, 0.10f, 0.95f);
    sumi_lift(c, -8.6f, -0.6f, 7.0f, 3.0f, 0.1f, 0.85f);
    for (int i = 0; i < 6; ++i) {
        const float y = -10.0f + (float)i * 2.2f;
        sumi_line(c, -9.0f, y - 0.8f, -16.8f + (float)(i % 2) * 1.6f, y + 1.6f,
                  brush_in(PAL_SUMI_SCORCH, 0.72f, 1.3f, 0.4f, 0.5f, 0.1f));
    }
    static const Vector2 patch_l[] = {{-12.0f, -5.6f}, {-9.4f, -11.6f}, {-4.4f, -15.0f},
                                      {1.0f, -14.0f},  {2.6f, -9.8f},   {-0.6f, -6.4f},
                                      {-6.0f, -3.6f}};
    static const Vector2 patch_r[] = {{6.4f, -13.4f},  {9.4f, -16.0f}, {13.0f, -14.2f},
                                      {14.6f, -10.4f}, {12.6f, -7.8f}, {8.4f, -8.2f}};
    const SumiWash mask = {
        .pigment = PAL_GOFUN, .ink = 0.90f, .shade = 0.06f, .mottle = 0.12f, .alpha = 0.97f};
    sumi_shape(c, patch_l, COUNT_OF(patch_l));
    sumi_fill(c, mask);
    sumi_shape(c, patch_r, COUNT_OF(patch_r));
    sumi_fill(c, mask);
    fur_ticks(c, patch_l, COUNT_OF(patch_l), 2.6f, PAL_SUMI_SCORCH, 0.8f);
    paint_round_eye(c, -1.8f, -10.0f, 2.5f, 2.8f, -0.9f, -9.8f, 1.5f);
    paint_round_eye(c, 10.0f, -11.4f, 2.2f, 2.6f, 10.8f, -11.2f, 1.4f);
    sumi_line(c, -8.0f, -17.0f, -1.6f, -18.4f, brush(PAL_GOFUN, 0.95f, 2.2f, 0.3f, 0.5f, 0.1f));
    sumi_line(c, 14.0f, -17.2f, 9.0f, -19.0f, brush(PAL_GOFUN, 0.95f, 2.0f, 0.3f, 0.5f, 0.1f));
    sumi_blob(c, 18.0f, -8.6f, 2.9f, 2.3f, 0.2f, PAL_SUMI_SCORCH, 1.0f, 0.2f);
    sumi_blob(c, 17.3f, -9.4f, 0.9f, 0.6f, 0.0f, PAL_GOFUN, 0.9f, 0.4f);
    static const Vector2 smirk[] = {{16.8f, -5.0f}, {13.4f, -2.2f}, {8.4f, -2.0f}, {5.4f, -4.6f}};
    sumi_stroke(c, smirk, 4, brush(PAL_SUMI_SCORCH, 0.95f, 1.5f, 0.15f, 0.3f, 0.0f));
    sumi_contour(c, k_tanuki_head, COUNT_OF(k_tanuki_head), true, true, 2.4f, 0.98f);
}

static const Vector2 k_tanuki_tail[] = {
    {1.5f, -3.2f},  {-7.0f, -8.0f}, {-17.0f, -12.0f}, {-27.0f, -10.5f}, {-33.5f, -3.0f},
    {-29.0f, 4.6f}, {-19.0f, 7.4f}, {-8.0f, 5.6f},    {1.5f, 3.4f},
};

static void paint_tanuki_tail(SumiCanvas *c)
{
    sumi_shape(c, k_tanuki_tail, COUNT_OF(k_tanuki_tail));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.18f,
                            .shade = 0.26f,
                            .pool = 0.2f,
                            .mottle = 0.2f,
                            .alpha = 1.0f});
    static const float band_x[3] = {-7.5f, -17.0f, -27.5f};
    for (int i = 0; i < 3; ++i) {
        const float x = band_x[i];
        const Vector2 band[] = {{x + 2.0f, -14.0f}, {x - 1.6f, -2.0f}, {x + 0.8f, 9.0f}};
        sumi_stroke(c, band, 3, brush_in(PAL_SUMI_SCORCH, 0.88f, 5.4f, 0.1f, 0.2f, 0.35f));
    }
    fur_ticks(c, k_tanuki_tail, COUNT_OF(k_tanuki_tail), 4.6f, PAL_SUMI_SCORCH, 0.70f);
    sumi_contour(c, k_tanuki_tail, COUNT_OF(k_tanuki_tail), true, true, 2.1f, 0.96f);
}

static void paint_tanuki_arm(SumiCanvas *c)
{
    static const Vector2 arm[] = {{-3.2f, -2.0f}, {3.0f, -2.2f}, {4.0f, 4.0f}, {4.4f, 9.0f},
                                  {1.0f, 11.0f},  {-2.6f, 9.2f}, {-3.8f, 4.0f}};
    sumi_shape(c, arm, COUNT_OF(arm));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.60f,
                            .shade = 0.24f,
                            .pool = 0.14f,
                            .mottle = 0.12f,
                            .alpha = 1.0f});
    sumi_contour(c, arm, COUNT_OF(arm), true, true, 1.8f, 0.96f);
}

static const Vector2 k_bundle[] = {
    {12.5f, -9.0f}, {14.5f, 1.0f},   {10.0f, 10.5f},  {0.0f, 14.0f},  {-10.5f, 11.5f},
    {-16.5f, 3.0f}, {-14.5f, -7.5f}, {-6.5f, -13.0f}, {4.0f, -13.5f},
};

static void paint_coin(SumiCanvas *c, float x, float y, float rx, float ry, float rot)
{
    Vector2 pts[10];
    for (int i = 0; i < 10; ++i) {
        const float a = k_part_pi * (float)i / 5.0f;
        const float lx = cosf(a) * rx;
        const float ly = sinf(a) * ry;
        pts[i] =
            (Vector2){x + lx * cosf(rot) - ly * sinf(rot), y + lx * sinf(rot) + ly * cosf(rot)};
    }
    sumi_shape(c, pts, 10);
    sumi_fill(c, (SumiWash){.pigment = PAL_KIN_HOT, .shade = 0.35f, .pool = 0.25f, .alpha = 1.0f});
    /* 小判の打ち目 */
    for (int i = -1; i <= 1; ++i) {
        const float o = (float)i * rx * 0.42f;
        const float hx = -sinf(rot) * ry * 0.5f;
        const float hy = cosf(rot) * ry * 0.5f;
        const float mx = x + cosf(rot) * o;
        const float my = y + sinf(rot) * o;
        sumi_line(c, mx - hx, my - hy, mx + hx, my + hy,
                  brush_in(PAL_SUMI_HEAVY, 0.7f, 0.8f, 0.1f, 0.2f, 0.0f));
    }
    sumi_contour(c, pts, 10, true, true, 1.7f, 0.96f);
}

static void paint_bundle(SumiCanvas *c)
{
    paint_coin(c, 7.4f, -13.4f, 6.6f, 4.2f, -1.0f);
    paint_coin(c, -6.4f, -14.2f, 6.8f, 4.4f, -2.0f);
    paint_coin(c, 0.6f, -16.4f, 7.2f, 4.6f, -1.5f);
    sumi_shape(c, k_bundle, COUNT_OF(k_bundle));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.80f,
                            .shade = 0.16f,
                            .pool = 0.06f,
                            .mottle = 0.16f,
                            .alpha = 1.0f});
    sumi_lift(c, -7.0f, -6.0f, 5.0f, 4.0f, -0.6f, 0.28f);
    /* 唐草 */
    const SumiBrush vine = brush_in(PAL_GOFUN, 0.88f, 1.35f, 0.15f, 0.35f, 0.05f);
    spiral_line(c, -7.4f, 0.4f, 0.6f, 4.2f, 0.2f, 1.25f, vine);
    spiral_line(c, 4.8f, 5.0f, 0.6f, 4.0f, 2.8f, -1.25f, vine);
    spiral_line(c, 4.6f, -6.4f, 0.5f, 3.2f, 1.2f, 1.2f, vine);
    spiral_line(c, -3.4f, 9.6f, 0.5f, 2.6f, 4.0f, -1.1f, vine);
    static const Vector2 stem[] = {{-12.0f, 5.4f}, {-3.0f, 3.4f}, {1.0f, -1.6f}, {10.0f, -1.0f}};
    sumi_stroke(c, stem, 4, vine);
    sumi_contour(c, k_bundle, COUNT_OF(k_bundle), true, true, 2.4f, 0.98f);
    /* 結び目 */
    static const Vector2 knot_a[] = {{10.0f, -8.0f}, {16.0f, -13.0f}, {21.0f, -12.4f}};
    static const Vector2 knot_b[] = {{10.0f, -7.0f}, {17.0f, -8.4f}, {21.0f, -5.0f}};
    sumi_stroke(c, knot_a, 3, brush(PAL_SUMI_SCORCH, 0.98f, 5.6f, 0.1f, 0.45f, 0.0f));
    sumi_stroke(c, knot_b, 3, brush(PAL_SUMI_SCORCH, 0.98f, 5.2f, 0.1f, 0.45f, 0.0f));
    sumi_line(c, 12.0f, -9.8f, 18.0f, -12.6f, brush(PAL_SUMI_LIGHT, 0.7f, 1.0f, 0.2f, 0.4f, 0.1f));
}

static const Vector2 k_leaf[] = {
    {-1.0f, 0.4f}, {2.0f, -4.6f}, {8.0f, -5.4f}, {15.0f, 0.0f}, {8.6f, 3.8f}, {2.6f, 3.4f},
};

static void paint_leaf(SumiCanvas *c)
{
    sumi_shape(c, k_leaf, COUNT_OF(k_leaf));
    sumi_fill(c, (SumiWash){.pigment = PAL_KIN,
                            .ink = 0.0f,
                            .shade = 0.28f,
                            .pool = 0.30f,
                            .mottle = 0.12f,
                            .alpha = 1.0f});
    sumi_blob(c, 5.0f, -2.6f, 3.6f, 1.8f, -0.2f, PAL_KIN_HOT, 0.8f, 0.9f);
    sumi_line(c, -2.6f, 1.0f, 12.0f, -0.6f, brush(PAL_SUMI_SCORCH, 0.9f, 1.1f, 0.05f, 0.5f, 0.0f));
    for (int i = 0; i < 3; ++i) {
        const float x = 3.0f + (float)i * 3.0f;
        sumi_line(c, x, 0.2f, x + 2.4f, -3.4f,
                  brush_in(PAL_SUMI_DARK, 0.7f, 0.8f, 0.1f, 0.5f, 0.0f));
        sumi_line(c, x, 0.4f, x + 2.2f, 3.0f,
                  brush_in(PAL_SUMI_DARK, 0.7f, 0.8f, 0.1f, 0.5f, 0.0f));
    }
    sumi_contour(c, k_leaf, COUNT_OF(k_leaf), true, true, 1.6f, 0.97f);
}

/* ---- 達磨 ---- */

static const Vector2 k_daruma[] = {
    {0.0f, -47.0f},  {11.0f, -45.0f},  {19.5f, -36.5f},  {23.8f, -23.0f},
    {21.5f, -9.0f},  {14.0f, -1.0f},   {0.0f, 1.0f},     {-14.5f, -1.0f},
    {-22.0f, -9.5f}, {-23.4f, -23.0f}, {-18.8f, -37.0f}, {-10.5f, -45.4f},
};

static void paint_daruma_eye(SumiCanvas *c, float x, float y, bool opened)
{
    sumi_blob(c, x, y, 4.9f, 5.1f, 0.0f, PAL_SUMI_SCORCH, 1.0f, 0.10f);
    sumi_blob(c, x, y, 3.7f, 3.9f, 0.0f, PAL_GOFUN, 1.0f, 0.12f);
    if (opened) {
        sumi_blob(c, x + 0.3f, y + 0.2f, 2.3f, 2.5f, 0.0f, PAL_SUMI_SCORCH, 1.0f, 0.15f);
        sumi_blob(c, x - 0.6f, y - 0.9f, 0.7f, 0.7f, 0.0f, PAL_GOFUN, 0.95f, 0.4f);
    }
}

static void paint_daruma_head(SumiCanvas *c)
{
    sumi_shape(c, k_daruma, COUNT_OF(k_daruma));
    sumi_fill(c, (SumiWash){.pigment = PAL_BENGARA,
                            .ink = 0.02f,
                            .shade = 0.52f,
                            .pool = 0.34f,
                            .mottle = 0.20f,
                            .alpha = 1.0f});
    sumi_lift(c, -11.0f, -39.0f, 6.5f, 3.4f, -0.75f, 0.55f);
    /* 衣のひだ */
    static const Vector2 fold[4][3] = {
        {{-19.6f, -13.0f}, {-11.0f, -6.0f}, {0.0f, -4.6f}},
        {{19.8f, -13.0f}, {11.0f, -6.0f}, {0.0f, -4.6f}},
        {{-16.0f, -6.0f}, {-8.0f, -2.0f}, {-1.0f, -1.4f}},
        {{16.4f, -6.0f}, {9.0f, -2.0f}, {2.0f, -1.4f}},
    };
    for (int i = 0; i < 4; ++i) {
        sumi_stroke(c, fold[i], 3, brush_in(PAL_SUMI_SCORCH, 0.85f, 2.4f, 0.2f, 0.5f, 0.25f));
    }
    sumi_contour(c, k_daruma, COUNT_OF(k_daruma), true, true, 3.0f, 0.98f);

    static const Vector2 face[] = {
        {0.0f, -35.6f}, {8.0f, -38.0f},   {15.0f, -32.0f},  {16.2f, -22.0f},  {11.6f, -13.6f},
        {0.0f, -11.0f}, {-11.6f, -13.6f}, {-16.0f, -22.0f}, {-14.8f, -32.0f}, {-8.0f, -38.0f}};
    sumi_shape(c, face, COUNT_OF(face));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.0f,
                            .shade = 0.20f,
                            .pool = 0.22f,
                            .mottle = 0.06f,
                            .alpha = 1.0f});
    sumi_contour(c, face, COUNT_OF(face), true, true, 2.0f, 0.96f);
    paint_daruma_eye(c, -7.0f, -24.6f, true);
    paint_daruma_eye(c, 7.0f, -24.6f, false);
    /* 鶴の眉 */
    static const Vector2 brow_l[] = {
        {-1.6f, -29.0f}, {-6.6f, -33.4f}, {-12.6f, -32.0f}, {-15.6f, -26.6f}};
    static const Vector2 brow_r[] = {
        {1.6f, -29.0f}, {6.6f, -33.4f}, {12.8f, -32.0f}, {15.8f, -26.6f}};
    sumi_stroke(c, brow_l, 4, brush(PAL_SUMI_SCORCH, 1.0f, 5.0f, 0.15f, 0.55f, 0.12f));
    sumi_stroke(c, brow_r, 4, brush(PAL_SUMI_SCORCH, 1.0f, 5.0f, 0.15f, 0.55f, 0.12f));
    static const Vector2 nose[] = {
        {-2.6f, -20.0f}, {-1.6f, -18.0f}, {1.8f, -18.0f}, {2.8f, -20.2f}};
    sumi_stroke(c, nose, 4, brush(PAL_SUMI_SCORCH, 0.9f, 1.4f, 0.2f, 0.2f, 0.0f));
    /* 亀の髭 */
    for (int s = -1; s <= 1; s += 2) {
        const float k = (float)s;
        for (int i = 0; i < 4; ++i) {
            const float o = (float)i;
            const Vector2 hair[] = {{k * (9.4f + o * 1.3f), -18.8f + o * 0.5f},
                                    {k * (10.2f + o * 1.0f), -15.6f + o * 0.7f},
                                    {k * (6.4f + o * 1.3f), -12.8f + o * 0.35f}};
            sumi_stroke(c, hair, 3, brush(PAL_SUMI_SCORCH, 0.92f, 1.7f, 0.15f, 0.6f, 0.0f));
        }
    }
    static const Vector2 mouth[] = {
        {-5.0f, -13.6f}, {-2.0f, -15.4f}, {2.0f, -15.4f}, {5.0f, -13.4f}};
    sumi_stroke(c, mouth, 4, brush(PAL_SUMI_SCORCH, 0.98f, 2.0f, 0.15f, 0.2f, 0.0f));
}

static const Vector2 k_layer[] = {
    {-26.0f, -13.0f}, {-22.0f, -15.2f}, {0.0f, -16.6f},  {22.0f, -15.2f},
    {26.0f, -13.0f},  {26.6f, -6.0f},   {25.0f, -1.2f},  {14.0f, 1.8f},
    {0.0f, 2.6f},     {-14.0f, 1.8f},   {-25.0f, -1.2f}, {-26.6f, -6.0f},
};

static void paint_layer(SumiCanvas *c, PaletteId pigment, float ink, PaletteId band, float band_a)
{
    sumi_shape(c, k_layer, COUNT_OF(k_layer));
    sumi_fill(c, (SumiWash){.pigment = pigment,
                            .ink = ink,
                            .shade = 0.30f,
                            .pool = 0.18f,
                            .mottle = 0.16f,
                            .alpha = 1.0f});
    /* 木口の面と胴の境 */
    static const Vector2 top[] = {
        {-25.0f, -12.6f}, {-12.0f, -9.6f}, {0.0f, -9.0f}, {12.0f, -9.6f}, {25.0f, -12.6f}};
    static const Vector2 belt[] = {
        {-26.0f, -5.0f}, {-12.0f, -2.2f}, {0.0f, -1.6f}, {12.0f, -2.2f}, {26.0f, -5.0f}};
    sumi_stroke(c, belt, 5, brush_in(band, band_a, 4.6f, 0.03f, 0.05f, 0.30f));
    sumi_lift(c, -8.0f, -12.6f, 15.0f, 3.0f, 0.0f, 0.60f);
    sumi_stroke(c, top, 5, brush_in(PAL_SUMI_SCORCH, 0.86f, 1.6f, 0.1f, 0.2f, 0.12f));
    for (int i = 0; i < 6; ++i) {
        const float x = 9.0f + (float)i * 2.9f;
        sumi_line(c, x, -8.6f, x + 0.6f, 0.4f,
                  brush_in(PAL_SUMI_SCORCH, 0.40f, 1.0f, 0.2f, 0.5f, 0.3f));
    }
    sumi_contour(c, k_layer, COUNT_OF(k_layer), true, true, 2.7f, 0.98f);
}

static void paint_layer_a(SumiCanvas *c) { paint_layer(c, PAL_GOFUN, 0.66f, PAL_GOFUN, 0.80f); }
static void paint_layer_b(SumiCanvas *c) { paint_layer(c, PAL_GOFUN, 0.06f, PAL_SUMI_DARK, 0.86f); }
static void paint_layer_c(SumiCanvas *c) { paint_layer(c, PAL_BENGARA, 0.02f, PAL_GOFUN, 0.85f); }

/* ---- 雲外鏡 ---- */

static const Vector2 k_mirror_rim[] = {
    {25.8f, 0.0f},  {21.8f, 9.0f},   {18.2f, 18.2f},   {9.0f, 21.8f},
    {0.0f, 25.8f},  {-9.0f, 21.8f},  {-18.2f, 18.2f},  {-21.8f, 9.0f},
    {-25.8f, 0.0f}, {-21.8f, -9.0f}, {-18.2f, -18.2f}, {-9.0f, -21.8f},
    {0.0f, -25.8f}, {9.0f, -21.8f},  {18.2f, -18.2f},  {21.8f, -9.0f},
};

static void paint_mirror_rim(SumiCanvas *c)
{
    /* 八稜の縁。完全な円にせず、稜の間をわずかにくぼませる */
    sumi_shape(c, k_mirror_rim, COUNT_OF(k_mirror_rim));
    sumi_fill(c, (SumiWash){.pigment = PAL_KIN,
                            .ink = 0.10f,
                            .shade = 0.50f,
                            .pool = 0.30f,
                            .mottle = 0.30f,
                            .alpha = 1.0f});
    sumi_lift(c, -13.0f, -15.0f, 8.0f, 5.0f, -0.8f, 0.45f);
    sumi_contour(c, k_mirror_rim, COUNT_OF(k_mirror_rim), true, true, 2.8f, 0.98f);
}

static void paint_mirror_disc(SumiCanvas *c)
{
    paint_mirror_rim(c);
    for (int i = 0; i < 8; ++i) {
        const float a = k_part_pi * ((float)i + 0.5f) / 4.0f;
        const float x = cosf(a) * 21.6f;
        const float y = sinf(a) * 21.6f;
        spiral_line(c, x, y, 0.3f, 2.1f, a, 1.1f,
                    brush(PAL_SUMI_SCORCH, 0.90f, 1.0f, 0.1f, 0.3f, 0.0f));
    }
    sumi_shape_ellipse(c, 0.0f, 0.0f, 18.2f, 18.2f, 0.0f);
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.02f,
                            .shade = 0.34f,
                            .pool = 0.42f,
                            .mottle = 0.12f,
                            .alpha = 1.0f});
    /* 鏡面の照り */
    static const Vector2 gleam[] = {{-13.0f, 3.0f}, {-4.0f, -6.0f}, {5.0f, -14.0f}};
    sumi_stroke(c, gleam, 3, brush_in(PAL_GOFUN, 0.95f, 5.0f, 0.3f, 0.4f, 0.35f));
    static const Vector2 gleam2[] = {{-6.0f, 10.0f}, {3.0f, 1.0f}, {13.0f, -8.0f}};
    sumi_stroke(c, gleam2, 3, brush_in(PAL_GOFUN, 0.75f, 2.0f, 0.3f, 0.4f, 0.35f));
    arc_line(c, 0.0f, 0.0f, 18.2f, 18.2f, 0.0f, 2.0f * k_part_pi,
             brush(PAL_SUMI_SCORCH, 0.95f, 2.0f, 0.0f, 0.0f, 0.05f));
}

static void paint_mirror_back(SumiCanvas *c)
{
    paint_mirror_rim(c);
    for (int k = 0; k < 2; ++k) {
        const float rr = k == 0 ? 19.0f : 12.4f;
        arc_line(c, 0.0f, 0.0f, rr, rr, 0.0f, 2.0f * k_part_pi,
                 brush(PAL_SUMI_SCORCH, 0.90f, 1.7f, 0.0f, 0.0f, 0.15f));
        arc_line(c, -0.6f, -0.6f, rr - 1.4f, rr - 1.4f, 2.6f, 5.2f,
                 brush(PAL_KIN_HOT, 0.75f, 1.1f, 0.3f, 0.3f, 0.1f));
    }
    for (int i = 0; i < 8; ++i) {
        const float a = k_part_pi * (float)i / 4.0f;
        spiral_line(c, cosf(a) * 15.6f, sinf(a) * 15.6f, 0.3f, 2.3f, a + 1.0f, -1.1f,
                    brush(PAL_SUMI_SCORCH, 0.88f, 1.0f, 0.1f, 0.3f, 0.0f));
    }
    sumi_shape_ellipse(c, 0.0f, 0.0f, 5.4f, 5.2f, 0.0f);
    sumi_fill(
        c,
        (SumiWash){.pigment = PAL_KIN, .ink = 0.02f, .shade = 0.55f, .pool = 0.35f, .alpha = 1.0f});
    sumi_lift(c, -1.6f, -1.8f, 2.4f, 2.0f, 0.0f, 0.9f);
    arc_line(c, 0.0f, 0.0f, 5.4f, 5.2f, 0.0f, 2.0f * k_part_pi,
             brush(PAL_SUMI_SCORCH, 0.96f, 1.8f, 0.0f, 0.0f, 0.0f));
}

static void paint_mirror_face(SumiCanvas *c)
{
    /* 能面に寄せる: 額の高い置き眉、伏せた細い目、小さな口 */
    for (int s = -1; s <= 1; s += 2) {
        const float k = (float)s;
        sumi_blob(c, k * 6.0f, -10.4f, 3.9f, 1.9f, k * 0.16f, PAL_SUMI_DARK, 0.85f, 0.8f);
        const Vector2 lid[] = {{k * 2.2f, -1.4f}, {k * 6.0f, -3.8f}, {k * 11.6f, -4.2f}};
        const Vector2 low[] = {{k * 3.0f, -0.6f}, {k * 6.8f, -0.8f}, {k * 10.4f, -2.8f}};
        sumi_blob(c, k * 6.4f, -1.9f, 1.8f, 1.3f, 0.0f, PAL_SUMI_SCORCH, 1.0f, 0.25f);
        sumi_stroke(c, low, 3, brush(PAL_SUMI_DARK, 0.80f, 1.0f, 0.2f, 0.4f, 0.0f));
        sumi_stroke(c, lid, 3, brush(PAL_SUMI_SCORCH, 1.0f, 2.3f, 0.15f, 0.5f, 0.0f));
        const Vector2 cheek[] = {{k * 9.4f, 3.0f}, {k * 8.4f, 6.4f}, {k * 5.6f, 8.6f}};
        sumi_stroke(c, cheek, 3, brush(PAL_SUMI_LIGHT, 0.70f, 1.2f, 0.4f, 0.5f, 0.2f));
    }
    static const Vector2 nose[] = {{-1.2f, -1.6f}, {-1.6f, 3.0f}, {0.6f, 4.0f}, {1.8f, 3.2f}};
    sumi_stroke(c, nose, 4, brush(PAL_SUMI_DARK, 0.80f, 1.1f, 0.35f, 0.2f, 0.0f));
    static const Vector2 lips[] = {
        {-3.8f, 7.4f}, {0.0f, 6.8f}, {3.8f, 7.2f}, {1.4f, 9.2f}, {-1.4f, 9.2f}};
    sumi_shape(c, lips, COUNT_OF(lips));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .ink = 0.95f, .alpha = 0.98f});
    sumi_line(c, -4.8f, 7.0f, 4.8f, 6.8f, brush(PAL_SUMI_SCORCH, 0.98f, 1.3f, 0.3f, 0.3f, 0.0f));
}

static void paint_mirror_fog(SumiCanvas *c)
{
    sumi_shape_ellipse(c, 0.0f, 0.0f, 18.4f, 18.4f, 0.0f);
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.78f,
                            .shade = 0.10f,
                            .pool = 0.16f,
                            .mottle = 0.42f,
                            .alpha = 0.95f});
    sumi_lift(c, -6.0f, -7.0f, 7.0f, 4.0f, -0.6f, 0.28f);
    static const float drip_x[4] = {-9.0f, -2.5f, 5.0f, 11.0f};
    static const float drip_y[4] = {17.0f, 21.0f, 24.5f, 16.5f};
    for (int i = 0; i < 4; ++i) {
        sumi_line(c, drip_x[i], 10.0f, drip_x[i] + 0.5f, drip_y[i],
                  brush(PAL_SUMI_SCORCH, 0.94f, 2.8f, 0.2f, 0.15f, 0.0f));
    }
    static const Vector2 smear[] = {{-12.0f, 1.0f}, {-3.0f, -4.0f}, {7.0f, 1.5f}, {13.0f, -3.0f}};
    sumi_stroke(c, smear, 4, brush_in(PAL_SUMI_CLEAR, 0.45f, 3.4f, 0.2f, 0.5f, 0.6f));
}

static const Vector2 k_mirror_grip[] = {{-22.0f, -4.6f}, {-32.0f, -3.4f}, {-41.0f, -4.4f},
                                        {-44.5f, 0.0f},  {-41.0f, 4.4f},  {-32.0f, 3.4f},
                                        {-22.0f, 4.6f}};

static void paint_mirror_handle(SumiCanvas *c)
{
    /* 正面と反対側（-x）へ伸びる柄。どちらが背かを影だけで読ませる */
    static const Vector2 tassel[3][4] = {
        {{-43.0f, 0.0f}, {-49.0f, 3.0f}, {-52.0f, 8.0f}, {-58.0f, 9.0f}},
        {{-43.0f, 0.0f}, {-50.0f, 0.0f}, {-55.0f, 2.6f}, {-61.0f, 0.6f}},
        {{-43.0f, 0.0f}, {-49.0f, -3.0f}, {-54.0f, -4.4f}, {-58.0f, -8.0f}},
    };
    for (int i = 0; i < 3; ++i) {
        sumi_stroke(c, tassel[i], 4, brush(PAL_SUMI_SCORCH, 0.94f, 2.6f, 0.05f, 0.6f, 0.25f));
    }
    sumi_shape(c, k_mirror_grip, COUNT_OF(k_mirror_grip));
    sumi_fill(c, (SumiWash){.pigment = PAL_KIN,
                            .ink = 0.20f,
                            .shade = 0.44f,
                            .pool = 0.30f,
                            .mottle = 0.2f,
                            .alpha = 1.0f});
    for (int i = 0; i < 5; ++i) {
        const float x = -27.0f - (float)i * 3.2f;
        sumi_line(c, x + 1.4f, -4.4f, x - 1.4f, 4.4f,
                  brush_in(PAL_SUMI_SCORCH, 0.92f, 1.7f, 0, 0, 0));
    }
    sumi_contour(c, k_mirror_grip, COUNT_OF(k_mirror_grip), true, true, 2.3f, 0.97f);
}

static void paint_cloud(SumiCanvas *c)
{
    static const Vector2 mist[] = {{-26.0f, 2.0f}, {-20.0f, -4.0f}, {-9.0f, -6.4f},
                                   {4.0f, -5.4f},  {15.0f, -6.6f},  {25.0f, -1.0f},
                                   {20.0f, 4.0f},  {6.0f, 5.4f},    {-10.0f, 6.0f}};
    sumi_shape(c, mist, COUNT_OF(mist));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.10f,
                            .shade = 0.16f,
                            .pool = 0.22f,
                            .mottle = 0.2f,
                            .alpha = 0.92f});
    spiral_line(c, -13.0f, 0.0f, 0.8f, 5.0f, 3.4f, 1.1f,
                brush_in(PAL_SUMI_HEAVY, 0.80f, 1.5f, 0.1f, 0.4f, 0.2f));
    spiral_line(c, 2.0f, 0.4f, 0.8f, 4.6f, 3.0f, 1.0f,
                brush_in(PAL_SUMI_HEAVY, 0.80f, 1.5f, 0.1f, 0.4f, 0.2f));
    spiral_line(c, 15.0f, 0.0f, 0.8f, 4.6f, 3.6f, 1.1f,
                brush_in(PAL_SUMI_HEAVY, 0.80f, 1.5f, 0.1f, 0.4f, 0.2f));
    sumi_contour(c, mist, COUNT_OF(mist), true, true, 1.7f, 0.85f);
}

/* ---- 塗壁 ---- */

static const Vector2 k_wall_tall[] = {
    {-21.0f, -37.0f}, {-13.0f, -39.4f}, {-3.0f, -38.0f},  {7.0f, -39.8f},  {17.0f, -38.0f},
    {21.6f, -34.0f},  {20.6f, -18.0f},  {22.0f, -2.0f},   {21.0f, 14.0f},  {23.0f, 28.0f},
    {20.0f, 37.0f},   {8.0f, 38.4f},    {-5.0f, 37.4f},   {-18.0f, 38.6f}, {-23.0f, 34.0f},
    {-21.4f, 18.0f},  {-22.6f, 2.0f},   {-21.0f, -16.0f},
};
static const Vector2 k_wall_wide[] = {
    {-37.0f, -21.0f}, {-20.0f, -23.0f}, {-4.0f, -21.6f}, {14.0f, -23.4f}, {32.0f, -21.8f},
    {38.0f, -17.0f},  {36.6f, -3.0f},   {39.0f, 11.0f},  {36.0f, 21.0f},  {20.0f, 22.4f},
    {0.0f, 21.2f},    {-20.0f, 22.6f},  {-36.0f, 21.0f}, {-39.0f, 12.0f}, {-37.4f, -4.0f},
};

static void paint_wall(SumiCanvas *c, const Vector2 *pts, int n, float hw, float hh)
{
    sumi_shape(c, pts, n);
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.14f,
                            .shade = 0.36f,
                            .pool = 0.28f,
                            .mottle = 0.30f,
                            .alpha = 1.0f});
    sumi_glaze(c, 0.0f, hh * 1.05f, hw * 1.5f, hh * 0.55f, 0.0f, 0.62f);
    sumi_glaze(c, hw * 0.95f, 0.0f, hw * 0.55f, hh * 1.3f, 0.0f, 0.45f);
    /* 鏝の跡 */
    for (int i = 0; i < 9; ++i) {
        const float y = -hh * 0.92f + (float)i * hh * 0.225f;
        const float s = (i & 1) ? 1.0f : -1.0f;
        const float x0 = -hw * (0.80f - 0.12f * (float)(i % 3));
        const Vector2 trowel[] = {
            {x0, y}, {x0 + hw * 0.6f, y - s * 2.6f}, {x0 + hw * 1.3f, y + s * 1.4f}};
        sumi_stroke(c, trowel, 3,
                    brush_in((i % 3) ? PAL_SUMI_LIGHT : PAL_GOFUN, 0.55f, 2.6f, 0.2f, 0.5f, 0.75f));
    }
    /* 藁すさ */
    for (int i = 0; i < 16; ++i) {
        const float x = hw * (-0.8f + 1.6f * (float)((i * 7) % 16) / 16.0f);
        const float y = hh * (-0.85f + 1.7f * (float)((i * 11 + 3) % 16) / 16.0f);
        const float a = (float)i * 1.9f;
        sumi_line(c, x, y, x + cosf(a) * 3.4f, y + sinf(a) * 2.0f,
                  brush_in(PAL_SUMI_HEAVY, 0.60f, 0.8f, 0.1f, 0.4f, 0.0f));
    }
    /* 剥げた角から見える下塗りの土と、割れた竹小舞 */
    const float ex = hw * 0.62f;
    const float ey = -hh + fminf(hw, hh) * 0.42f;
    const float es = fminf(hw, hh) * 0.40f;
    const Vector2 bare[] = {{ex - es * 1.2f, ey - es * 1.3f}, {ex + es * 0.2f, ey - es * 1.6f},
                            {ex + es * 1.0f, ey - es * 1.0f}, {ex + es * 0.95f, ey + es * 0.9f},
                            {ex + es * 0.5f, ey + es * 1.3f}, {ex + es * 0.2f, ey + es * 0.3f},
                            {ex - es * 0.5f, ey + es * 0.1f}, {ex - es * 0.7f, ey - es * 0.7f}};
    sumi_shape(c, bare, COUNT_OF(bare));
    sumi_fill(c, (SumiWash){.pigment = PAL_BENGARA,
                            .ink = 0.52f,
                            .shade = 0.20f,
                            .pool = 0.30f,
                            .mottle = 0.40f,
                            .alpha = 0.97f});
    static const float slat[3] = {-0.62f, 0.10f, 0.66f};
    for (int i = 0; i < 3; ++i) {
        const float x = ex + slat[i] * es;
        sumi_line(c, x, ey - es * 1.6f, x + 0.8f, ey + es * (i == 2 ? 1.0f : 0.05f),
                  brush_in(PAL_SUMI_CLEAR, 0.92f, 2.0f, 0.0f, 0.35f, 0.3f));
        sumi_line(c, x + 1.1f, ey - es * 1.6f, x + 1.8f, ey + es * (i == 2 ? 0.9f : 0.0f),
                  brush_in(PAL_SUMI_SCORCH, 0.75f, 0.8f, 0.0f, 0.35f, 0.1f));
    }
    sumi_contour(c, bare, COUNT_OF(bare), true, false, 1.5f, 0.92f);
    sumi_contour(c, pts, n, true, true, 3.6f, 0.98f);
}

static void paint_wall_tall(SumiCanvas *c)
{
    paint_wall(c, k_wall_tall, COUNT_OF(k_wall_tall), 21.0f, 38.0f);
}
static void paint_wall_wide(SumiCanvas *c)
{
    paint_wall(c, k_wall_wide, COUNT_OF(k_wall_wide), 38.0f, 22.0f);
}

static void paint_wall_crack(SumiCanvas *c, float hw, float hh)
{
    static const Vector2 net[6][5] = {
        {{-0.10f, -0.98f}, {-0.24f, -0.70f}, {-0.04f, -0.46f}, {-0.30f, -0.18f}, {-0.16f, 0.10f}},
        {{0.96f, -0.10f}, {0.62f, 0.02f}, {0.44f, -0.14f}, {0.18f, 0.12f}, {-0.16f, 0.10f}},
        {{-0.16f, 0.10f}, {-0.34f, 0.36f}, {-0.12f, 0.58f}, {-0.30f, 0.80f}, {-0.20f, 0.98f}},
        {{-0.98f, 0.20f}, {-0.70f, 0.14f}, {-0.56f, 0.32f}, {-0.40f, 0.30f}, {-0.34f, 0.36f}},
        {{0.44f, -0.14f}, {0.52f, 0.30f}, {0.34f, 0.52f}, {0.50f, 0.78f}, {0.42f, 0.98f}},
        {{-0.24f, -0.70f}, {-0.52f, -0.62f}, {-0.70f, -0.44f}, {-0.86f, -0.50f}, {-0.98f, -0.40f}},
    };
    for (int i = 0; i < 6; ++i) {
        Vector2 p[5];
        for (int k = 0; k < 5; ++k) {
            p[k] = (Vector2){net[i][k].x * hw, net[i][k].y * hh};
        }
        sumi_stroke(c, p, 5, brush(PAL_BENGARA, 0.92f, i < 3 ? 5.0f : 3.8f, 0.15f, 0.35f, 0.25f));
        sumi_stroke(c, p, 5,
                    brush(PAL_SUMI_SCORCH, 0.98f, i < 3 ? 2.6f : 1.8f, 0.10f, 0.40f, 0.0f));
    }
}

static void paint_wall_tall_crack(SumiCanvas *c) { paint_wall_crack(c, 21.0f, 38.0f); }
static void paint_wall_wide_crack(SumiCanvas *c) { paint_wall_crack(c, 38.0f, 22.0f); }

static void paint_wall_eyes(SumiCanvas *c)
{
    for (int s = -1; s <= 1; s += 2) {
        const float x = (float)s * 8.4f;
        sumi_blob(c, x, 0.4f, 6.0f, 5.0f, 0.0f, PAL_SUMI_SCORCH, 1.0f, 0.10f);
        sumi_blob(c, x, 0.9f, 4.7f, 3.8f, 0.0f, PAL_GOFUN, 1.0f, 0.12f);
        sumi_blob(c, x + 0.6f, 1.3f, 2.2f, 2.4f, 0.0f, PAL_SUMI_SCORCH, 1.0f, 0.15f);
        sumi_blob(c, x - 0.1f, 0.4f, 0.7f, 0.7f, 0.0f, PAL_GOFUN, 0.95f, 0.4f);
        /* 重い瞼 */
        const Vector2 lid[] = {
            {x - 7.4f, -0.6f}, {x - 3.0f, -3.0f}, {x + 3.0f, -3.0f}, {x + 7.4f, -0.4f}};
        sumi_stroke(c, lid, 4, brush(PAL_SUMI_SCORCH, 1.0f, 4.2f, 0.25f, 0.3f, 0.0f));
        const Vector2 bag[] = {{x - 4.6f, 7.0f}, {x, 8.2f}, {x + 4.8f, 6.8f}};
        sumi_stroke(c, bag, 3, brush(PAL_SUMI_HEAVY, 0.72f, 1.3f, 0.3f, 0.4f, 0.2f));
    }
}

/* ---- 影走り ---- */

static const Vector2 k_shade_cloak[] = {
    {13.0f, -8.0f},  {7.0f, -14.5f},  {-4.0f, -14.0f}, {-14.0f, -9.5f},
    {-27.0f, -6.0f}, {-19.0f, -0.6f}, {-29.0f, 6.0f},  {-17.0f, 6.6f},
    {-20.0f, 15.0f}, {-8.0f, 9.6f},   {1.0f, 9.0f},    {10.0f, 3.6f},
};

static void paint_shade_cloak(SumiCanvas *c)
{
    sumi_shape(c, k_shade_cloak, COUNT_OF(k_shade_cloak));
    sumi_fill(
        c, (SumiWash){
               .pigment = PAL_GOFUN, .ink = 0.88f, .shade = 0.12f, .mottle = 0.20f, .alpha = 1.0f});
    /* 濡れた背の照りと、裾へ流れる布目 */
    sumi_lift(c, -1.0f, -11.4f, 9.0f, 2.6f, -0.10f, 0.42f);
    static const Vector2 fold[5][3] = {
        {{8.0f, -10.0f}, {-6.0f, -8.0f}, {-22.0f, -5.4f}},
        {{7.0f, -6.6f}, {-7.0f, -3.0f}, {-19.0f, 0.8f}},
        {{6.0f, -3.0f}, {-6.0f, 1.4f}, {-24.0f, 5.6f}},
        {{5.0f, 1.0f}, {-4.0f, 5.0f}, {-16.0f, 12.0f}},
        {{10.0f, -5.0f}, {4.0f, 0.0f}, {-1.0f, 7.0f}},
    };
    for (int i = 0; i < 5; ++i) {
        sumi_stroke(
            c, fold[i], 3,
            brush_in(i == 0 ? PAL_SUMI_CLEAR : PAL_SUMI_LIGHT, 0.72f, 1.4f, 0.15f, 0.65f, 0.35f));
    }
    /* 帯 */
    static const Vector2 belt[] = {{8.6f, 4.4f}, {1.0f, 3.4f}, {-7.0f, 7.8f}};
    sumi_stroke(c, belt, 3, brush_in(PAL_SHU, 0.95f, 2.8f, 0.1f, 0.2f, 0.1f));
    sumi_contour(c, k_shade_cloak, COUNT_OF(k_shade_cloak), true, true, 2.4f, 1.0f);
}

static const Vector2 k_shade_hood[] = {
    {9.4f, -13.0f},  {4.0f, -18.4f},  {-4.0f, -18.6f}, {-12.0f, -14.0f}, {-21.0f, -14.6f},
    {-14.0f, -7.0f}, {-10.0f, -0.6f}, {-2.0f, 3.4f},   {6.0f, 2.8f},     {11.0f, -3.0f},
};

static void paint_shade_head(SumiCanvas *c)
{
    sumi_shape(c, k_shade_hood, COUNT_OF(k_shade_hood));
    sumi_fill(
        c, (SumiWash){
               .pigment = PAL_GOFUN, .ink = 0.88f, .shade = 0.12f, .mottle = 0.16f, .alpha = 1.0f});
    sumi_lift(c, -4.0f, -15.6f, 5.6f, 2.0f, -0.2f, 0.45f);
    static const Vector2 seam[] = {{2.0f, -17.0f}, {-7.0f, -12.4f}, {-16.0f, -12.8f}};
    sumi_stroke(c, seam, 3, brush_in(PAL_SUMI_LIGHT, 0.75f, 1.3f, 0.1f, 0.6f, 0.2f));
    sumi_contour(c, k_shade_hood, COUNT_OF(k_shade_hood), true, true, 2.2f, 1.0f);
    /* 闇に浮く胡粉の面。この妖で唯一の白で、遠目にも頭の向きが読める */
    static const Vector2 mask[] = {{11.2f, -9.4f}, {7.4f, -14.0f}, {1.4f, -13.6f}, {-1.6f, -8.0f},
                                   {0.4f, -1.6f},  {5.4f, 1.8f},   {9.8f, -1.6f}};
    sumi_shape(c, mask, COUNT_OF(mask));
    sumi_fill(
        c,
        (SumiWash){
            .pigment = PAL_GOFUN, .shade = 0.22f, .pool = 0.22f, .mottle = 0.05f, .alpha = 1.0f});
    sumi_line(c, 0.6f, -8.8f, 5.0f, -6.8f, brush(PAL_SUMI_SCORCH, 1.0f, 2.4f, 0.2f, 0.4f, 0.0f));
    sumi_line(c, 11.0f, -8.6f, 7.8f, -6.8f, brush(PAL_SUMI_SCORCH, 1.0f, 2.2f, 0.2f, 0.4f, 0.0f));
    sumi_line(c, 1.8f, -4.6f, 2.6f, 0.0f, brush_in(PAL_SHU, 0.95f, 1.6f, 0.1f, 0.6f, 0.0f));
    sumi_line(c, 4.6f, -1.6f, 8.8f, -2.4f, brush(PAL_SUMI_DARK, 0.95f, 1.0f, 0.2f, 0.3f, 0.0f));
    sumi_contour(c, mask, COUNT_OF(mask), true, true, 1.6f, 1.0f);
}

static void paint_shade_eyes(SumiCanvas *c)
{
    /* 構えに入ると面の目孔から灯る。頭と同じ原点 */
    sumi_blob(c, 5.6f, -7.6f, 10.0f, 6.4f, 0.0f, PAL_SHU, 0.62f, 1.0f);
    sumi_line(c, 0.4f, -9.2f, 5.4f, -6.8f, brush(PAL_SHU_HOT, 1.0f, 2.8f, 0.2f, 0.4f, 0.0f));
    sumi_line(c, 11.4f, -8.9f, 7.6f, -6.8f, brush(PAL_SHU_HOT, 1.0f, 2.6f, 0.2f, 0.4f, 0.0f));
    sumi_line(c, 1.8f, -8.5f, 4.6f, -7.2f, brush(PAL_GOFUN, 1.0f, 1.2f, 0.2f, 0.3f, 0.0f));
    sumi_line(c, 10.4f, -8.3f, 8.4f, -7.2f, brush(PAL_GOFUN, 1.0f, 1.1f, 0.2f, 0.3f, 0.0f));
}

static const Vector2 k_shade_blade[] = {
    {34.0f, 0.4f}, {24.0f, -3.2f}, {16.6f, -1.6f}, {16.6f, 1.8f}, {24.0f, 3.4f}};

static void paint_shade_arm(SumiCanvas *c)
{
    /* 肩が原点、苦無の切先が +x */
    sumi_shape_poly(c, k_shade_blade, COUNT_OF(k_shade_blade));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .shade = 0.26f, .pool = 0.10f, .alpha = 1.0f});
    sumi_line(c, 17.0f, 0.2f, 32.0f, 0.4f, brush_in(PAL_SUMI_HEAVY, 0.85f, 1.0f, 0.0f, 0.5f, 0.0f));
    sumi_contour(c, k_shade_blade, COUNT_OF(k_shade_blade), true, false, 1.5f, 1.0f);
    static const Vector2 sleeve[] = {{-2.0f, 0.0f}, {5.0f, 1.4f}, {11.0f, 0.4f}, {17.0f, 0.2f}};
    sumi_stroke(c, sleeve, 4, brush(PAL_SUMI_SCORCH, 1.0f, 6.6f, 0.05f, 0.25f, 0.0f));
    for (int i = 0; i < 3; ++i) {
        const float x = 7.4f + (float)i * 2.2f;
        sumi_line(c, x, -1.8f, x + 0.9f, 2.6f, brush(PAL_GOFUN, 0.85f, 1.0f, 0.1f, 0.2f, 0.0f));
    }
}

static const Vector2 k_shade_leg[] = {{-3.0f, -2.0f}, {3.0f, -2.0f}, {5.0f, 5.0f},
                                      {1.6f, 9.4f},   {5.8f, 12.4f}, {6.0f, 14.6f},
                                      {-1.4f, 14.4f}, {-2.4f, 9.4f}, {-0.6f, 5.0f}};

static void paint_shade_leg(SumiCanvas *c)
{
    sumi_shape(c, k_shade_leg, COUNT_OF(k_shade_leg));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .ink = 0.90f, .shade = 0.10f, .alpha = 1.0f});
    for (int i = 0; i < 3; ++i) {
        const float y = 6.4f + (float)i * 1.9f;
        sumi_line(c, -3.0f, y + 0.8f, 5.0f, y - 0.6f,
                  brush_in(PAL_GOFUN, 0.80f, 0.9f, 0.1f, 0.2f, 0.0f));
    }
    sumi_contour(c, k_shade_leg, COUNT_OF(k_shade_leg), true, true, 1.7f, 1.0f);
}

/* ---- 鉄鬼 ---- */

/* 小札の一段: 墨の境目と、縦に並ぶ縅の糸 */
static void lame_row(SumiCanvas *c, float y, float half, float sag, float drop, PaletteId lace)
{
    const Vector2 edge[] = {{-half, y},
                            {-half * 0.5f, y + sag * 0.75f},
                            {0.0f, y + sag},
                            {half * 0.5f, y + sag * 0.75f},
                            {half, y}};
    const int n = (int)(half / 1.9f);
    for (int i = -n; i <= n; ++i) {
        const float x = (float)i * 1.9f + 0.6f;
        const float at = y + sag * (1.0f - (x / half) * (x / half)) - drop;
        sumi_line(c, x, at + 0.8f, x, at + drop - 0.6f,
                  brush_in(lace, (i & 1) ? 0.55f : 0.85f, 0.9f, 0.1f, 0.2f, 0.1f));
    }
    sumi_stroke(c, edge, 5, brush_in(PAL_SUMI_SCORCH, 0.95f, 1.7f, 0.05f, 0.05f, 0.1f));
}

static const Vector2 k_iron_body[] = {
    {-17.0f, -13.0f}, {-8.0f, -16.0f}, {8.0f, -16.0f},  {17.0f, -13.0f}, {20.5f, -2.0f},
    {17.0f, 8.0f},    {24.0f, 19.0f},  {12.0f, 21.4f},  {0.0f, 22.6f},   {-12.0f, 21.4f},
    {-24.0f, 19.0f},  {-17.0f, 8.0f},  {-20.5f, -2.0f},
};

static void paint_iron_body(SumiCanvas *c)
{
    sumi_shape(c, k_iron_body, COUNT_OF(k_iron_body));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.60f,
                            .shade = 0.34f,
                            .pool = 0.14f,
                            .mottle = 0.22f,
                            .alpha = 1.0f});
    sumi_lift(c, -8.0f, -9.4f, 7.0f, 3.4f, -0.2f, 0.55f);
    lame_row(c, -5.0f, 19.0f, 2.6f, 4.0f, PAL_KIN);
    lame_row(c, 0.6f, 19.0f, 2.6f, 4.0f, PAL_KIN);
    lame_row(c, 13.0f, 22.0f, 2.0f, 3.6f, PAL_SUMI_CLEAR);
    lame_row(c, 18.0f, 24.0f, 2.0f, 3.6f, PAL_SUMI_CLEAR);
    static const float split[4] = {-13.0f, -4.6f, 4.8f, 13.2f};
    for (int i = 0; i < 4; ++i) {
        sumi_line(c, split[i] * 0.86f, 9.4f, split[i], 22.4f,
                  brush_in(PAL_SUMI_SCORCH, 1.0f, 2.2f, 0.05f, 0.1f, 0.0f));
    }
    static const Vector2 sash[] = {{-17.0f, 6.0f}, {0.0f, 9.0f}, {17.0f, 6.0f}};
    sumi_stroke(c, sash, 3, brush_in(PAL_SUMI_SCORCH, 1.0f, 4.0f, 0.0f, 0.0f, 0.0f));
    sumi_stroke(c, sash, 3, brush_in(PAL_KIN, 0.95f, 1.5f, 0.0f, 0.0f, 0.1f));
    sumi_contour(c, k_iron_body, COUNT_OF(k_iron_body), true, true, 3.2f, 1.0f);
}

static void crack_line(SumiCanvas *c, const Vector2 *pts, int n, float w)
{
    sumi_stroke(c, pts, n, brush_in(PAL_SHU, 0.95f, w * 1.9f, 0.15f, 0.35f, 0.1f));
    sumi_stroke(c, pts, n, brush_in(PAL_SUMI_SCORCH, 1.0f, w, 0.1f, 0.4f, 0.0f));
}

static void paint_iron_body_broken(SumiCanvas *c)
{
    sumi_shape(c, k_iron_body, COUNT_OF(k_iron_body));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.34f,
                            .shade = 0.34f,
                            .pool = 0.20f,
                            .mottle = 0.30f,
                            .alpha = 1.0f});
    lame_row(c, -5.0f, 19.0f, 2.6f, 4.0f, PAL_SUMI_HEAVY);
    lame_row(c, 13.0f, 22.0f, 2.0f, 3.6f, PAL_SUMI_HEAVY);
    static const float split[3] = {-13.0f, 4.8f, 13.2f};
    for (int i = 0; i < 3; ++i) {
        sumi_line(c, split[i] * 0.86f, 9.4f, split[i], 22.4f,
                  brush_in(PAL_SUMI_SCORCH, 0.9f, 1.8f, 0.05f, 0.1f, 0.2f));
    }
    static const Vector2 crack[3][5] = {
        {{-13.0f, -14.0f}, {-6.0f, -8.0f}, {-8.0f, -2.0f}, {1.0f, 2.0f}, {5.0f, 9.0f}},
        {{17.0f, -9.0f}, {9.0f, -5.0f}, {7.0f, 0.0f}, {1.0f, 2.0f}, {-6.0f, 6.0f}},
        {{5.0f, 9.0f}, {10.0f, 13.0f}, {8.0f, 17.0f}, {13.0f, 20.0f}, {14.0f, 22.0f}},
    };
    /* 胸板が抜けて、下の白い鎧下が覗く */
    static const Vector2 hole[] = {{-7.4f, -4.0f}, {-1.6f, -7.6f}, {5.4f, -5.0f},
                                   {7.0f, 1.0f},   {1.6f, 5.0f},   {-5.0f, 3.4f}};
    sumi_shape_poly(c, hole, COUNT_OF(hole));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .shade = 0.16f, .pool = 0.30f, .alpha = 1.0f});
    sumi_line(c, -4.0f, -4.0f, 4.0f, 3.0f, brush_in(PAL_SUMI_LIGHT, 0.8f, 1.2f, 0.2f, 0.4f, 0.1f));
    sumi_contour(c, hole, COUNT_OF(hole), true, false, 2.2f, 1.0f);
    sumi_shape(c, k_iron_body, COUNT_OF(k_iron_body));
    for (int i = 0; i < 3; ++i) {
        crack_line(c, crack[i], 5, 1.8f);
    }
    sumi_contour(c, k_iron_body, COUNT_OF(k_iron_body), true, true, 3.0f, 1.0f);
}

static const Vector2 k_iron_helm[] = {
    {-17.0f, -14.0f}, {-18.0f, -25.0f}, {-11.0f, -33.4f}, {0.0f, -36.4f},
    {11.0f, -33.4f},  {18.0f, -25.0f},  {17.0f, -14.0f},  {0.0f, -10.4f},
};

static void horn_stroke(SumiCanvas *c, const Vector2 *pts, int n)
{
    sumi_stroke(c, pts, n, brush(PAL_SUMI_SCORCH, 1.0f, 9.2f, 0.0f, 0.55f, 0.0f));
    sumi_stroke(c, pts, n, brush(PAL_KIN, 1.0f, 5.6f, 0.0f, 0.62f, 0.05f));
    sumi_stroke(c, pts, n, brush(PAL_KIN_HOT, 0.9f, 1.8f, 0.2f, 0.7f, 0.1f));
}

static void paint_iron_helm_state(SumiCanvas *c, bool broken)
{
    /* 錣 */
    static const Vector2 guard[] = {{-17.0f, -20.0f}, {-24.0f, -11.0f}, {-29.0f, -3.0f},
                                    {-22.0f, 2.0f},   {0.0f, 5.4f},     {22.0f, 2.0f},
                                    {29.0f, -3.0f},   {24.0f, -11.0f},  {17.0f, -20.0f}};
    const float iron = broken ? 0.40f : 0.66f;
    sumi_shape(c, guard, COUNT_OF(guard));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = iron - 0.06f,
                            .shade = 0.30f,
                            .pool = 0.14f,
                            .mottle = 0.18f,
                            .alpha = 1.0f});
    lame_row(c, -8.6f, 24.0f, 4.6f, 3.4f, broken ? PAL_SUMI_HEAVY : PAL_KIN);
    lame_row(c, -2.8f, 28.0f, 5.0f, 3.4f, broken ? PAL_SUMI_HEAVY : PAL_KIN);
    sumi_contour(c, guard, COUNT_OF(guard), true, true, 2.8f, 1.0f);

    /* 面の奥の闇と、鉄の頬当て */
    static const Vector2 face[] = {{-12.4f, -14.0f}, {0.0f, -17.0f}, {12.4f, -14.0f},
                                   {11.4f, -4.6f},   {6.0f, 2.2f},   {0.0f, 4.2f},
                                   {-6.0f, 2.2f},    {-11.4f, -4.6f}};
    sumi_shape(c, face, COUNT_OF(face));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .ink = 1.0f, .alpha = 1.0f});
    static const Vector2 cheek[] = {{-11.0f, -7.0f}, {-4.6f, -5.0f}, {0.0f, -7.4f}, {4.6f, -5.0f},
                                    {11.0f, -7.0f},  {7.4f, 1.2f},   {0.0f, 4.4f},  {-7.4f, 1.2f}};
    sumi_shape(c, cheek, COUNT_OF(cheek));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.44f,
                            .shade = 0.30f,
                            .pool = 0.20f,
                            .mottle = 0.12f,
                            .alpha = 1.0f});
    sumi_contour(c, cheek, COUNT_OF(cheek), true, true, 1.6f, 1.0f);
    sumi_line(c, -5.6f, -1.0f, 5.6f, -1.0f, brush(PAL_SUMI_SCORCH, 1.0f, 2.6f, 0.2f, 0.2f, 0.0f));
    for (int s = -1; s <= 1; s += 2) {
        const float k = (float)s;
        sumi_line(c, k * 4.0f, 0.0f, k * 3.2f, -4.8f,
                  brush(PAL_GOFUN, 1.0f, 2.0f, 0.0f, 0.9f, 0.0f));
        sumi_line(c, k * 3.0f, -5.8f, k * 9.6f, -3.0f,
                  brush(PAL_GOFUN, 0.75f, 1.4f, 0.2f, 0.6f, 0.3f));
    }

    /* 鉢と筋 */
    sumi_shape(c, k_iron_helm, COUNT_OF(k_iron_helm));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = iron,
                            .shade = 0.32f,
                            .pool = 0.12f,
                            .mottle = 0.18f,
                            .alpha = 1.0f});
    sumi_lift(c, -8.0f, -28.0f, 6.0f, 4.0f, -0.7f, 0.70f);
    for (int i = -3; i <= 3; ++i) {
        const float k = (float)i;
        const Vector2 rib[] = {{k * 1.0f, -35.4f}, {k * 4.4f, -27.0f}, {k * 5.6f, -13.0f}};
        sumi_stroke(c, rib, 3, brush_in(PAL_SUMI_SCORCH, 0.70f, 1.2f, 0.1f, 0.1f, 0.1f));
    }
    if (broken) {
        static const Vector2 split[] = {
            {-9.0f, -34.0f}, {-5.0f, -27.0f}, {-10.0f, -22.0f}, {-4.0f, -16.0f}, {-6.0f, -10.0f}};
        crack_line(c, split, 5, 2.0f);
    }
    sumi_contour(c, k_iron_helm, COUNT_OF(k_iron_helm), true, true, 3.0f, 1.0f);
    static const Vector2 visor[] = {
        {-19.0f, -13.4f}, {-9.0f, -16.6f}, {0.0f, -17.6f}, {9.0f, -16.6f}, {19.0f, -13.4f}};
    sumi_stroke(c, visor, 5, brush(PAL_SUMI_SCORCH, 1.0f, 5.0f, 0.1f, 0.1f, 0.0f));
    sumi_stroke(c, visor, 5,
                brush(broken ? PAL_SUMI_CLEAR : PAL_KIN, 0.95f, 1.7f, 0.1f, 0.1f, 0.1f));

    /* 鍬形。割れると片方が折れる */
    static const Vector2 horn_l[] = {
        {-3.0f, -25.0f}, {-13.0f, -31.0f}, {-23.0f, -40.0f}, {-26.0f, -55.0f}};
    static const Vector2 horn_r[] = {
        {3.0f, -25.0f}, {13.0f, -31.0f}, {23.0f, -40.0f}, {26.0f, -55.0f}};
    static const Vector2 stub[] = {{3.0f, -25.0f}, {10.0f, -29.0f}, {16.0f, -33.0f}};
    horn_stroke(c, horn_l, 4);
    if (broken) {
        horn_stroke(c, stub, 3);
    } else {
        horn_stroke(c, horn_r, 4);
    }
    sumi_blob(c, 0.0f, -25.0f, 5.8f, 5.8f, 0.0f, PAL_SUMI_SCORCH, 1.0f, 0.12f);
    sumi_blob(c, 0.0f, -25.0f, 4.4f, 4.4f, 0.0f, PAL_KIN, 1.0f, 0.14f);
    sumi_blob(c, -1.0f, -26.2f, 2.2f, 2.0f, 0.0f, PAL_KIN_HOT, 1.0f, 0.6f);
}

static void paint_iron_helm(SumiCanvas *c) { paint_iron_helm_state(c, false); }
static void paint_iron_helm_broken(SumiCanvas *c) { paint_iron_helm_state(c, true); }

static void paint_iron_eyes(SumiCanvas *c)
{
    for (int s = -1; s <= 1; s += 2) {
        const float k = (float)s;
        sumi_blob(c, k * 5.4f, -10.6f, 6.4f, 4.2f, 0.0f, PAL_SHU, 0.70f, 1.0f);
        const Vector2 slit[] = {{k * 2.0f, -9.4f}, {k * 5.4f, -10.6f}, {k * 9.6f, -12.6f}};
        sumi_stroke(c, slit, 3, brush(PAL_SHU, 1.0f, 3.6f, 0.15f, 0.4f, 0.0f));
        sumi_stroke(c, slit, 3, brush(PAL_SHU_HOT, 1.0f, 2.0f, 0.2f, 0.4f, 0.0f));
    }
}

static const Vector2 k_iron_plate[] = {{-8.0f, -3.0f}, {6.0f, -4.0f}, {10.0f, 7.0f},
                                       {10.4f, 19.0f}, {0.0f, 21.4f}, {-9.0f, 19.4f},
                                       {-9.6f, 7.0f}};

static void paint_iron_plate(SumiCanvas *c)
{
    sumi_shape(c, k_iron_plate, COUNT_OF(k_iron_plate));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.56f,
                            .shade = 0.34f,
                            .pool = 0.14f,
                            .mottle = 0.18f,
                            .alpha = 1.0f});
    sumi_lift(c, -3.0f, 0.0f, 5.0f, 2.4f, -0.1f, 0.6f);
    for (int i = 0; i < 4; ++i) {
        lame_row(c, 3.6f + (float)i * 4.6f, 9.8f, 1.2f, 3.4f, PAL_KIN);
    }
    sumi_contour(c, k_iron_plate, COUNT_OF(k_iron_plate), true, true, 2.6f, 1.0f);
}

static void paint_iron_arm(SumiCanvas *c)
{
    static const Vector2 sleeve[] = {{0.0f, -1.0f}, {2.4f, 7.0f}, {1.0f, 15.0f}};
    sumi_stroke(c, sleeve, 3, brush(PAL_SUMI_SCORCH, 1.0f, 11.0f, 0.0f, 0.1f, 0.0f));
    sumi_stroke(c, sleeve, 3, brush(PAL_SUMI_HEAVY, 1.0f, 7.0f, 0.0f, 0.1f, 0.1f));
    for (int i = 0; i < 3; ++i) {
        const float y = 4.0f + (float)i * 3.6f;
        sumi_line(c, -3.0f, y + 0.8f, 5.6f, y - 0.6f,
                  brush(PAL_SUMI_CLEAR, 0.75f, 1.0f, 0.1f, 0.2f, 0.1f));
    }
    sumi_shape_ellipse(c, 1.0f, 19.0f, 7.4f, 6.4f, 0.1f);
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.62f,
                            .shade = 0.30f,
                            .pool = 0.14f,
                            .mottle = 0.16f,
                            .alpha = 1.0f});
    sumi_lift(c, -1.4f, 16.6f, 3.6f, 2.0f, -0.3f, 0.7f);
    for (int i = -1; i <= 1; ++i) {
        const float x = 1.0f + (float)i * 3.6f;
        sumi_line(c, x, 20.0f, x + 0.2f, 24.6f,
                  brush(PAL_SUMI_SCORCH, 0.95f, 1.2f, 0.1f, 0.3f, 0.0f));
    }
    arc_line(c, 1.0f, 19.0f, 7.4f, 6.4f, 0.0f, 2.0f * k_part_pi,
             brush(PAL_SUMI_SCORCH, 1.0f, 2.4f, 0.0f, 0.0f, 0.0f));
}

static const Vector2 k_iron_leg[] = {{-6.4f, -3.0f}, {6.4f, -3.0f}, {7.4f, 5.0f},   {6.8f, 9.6f},
                                     {10.4f, 13.0f}, {9.6f, 16.0f}, {-7.6f, 16.0f}, {-7.0f, 9.0f}};

static void paint_iron_leg(SumiCanvas *c)
{
    sumi_shape(c, k_iron_leg, COUNT_OF(k_iron_leg));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.62f,
                            .shade = 0.30f,
                            .pool = 0.14f,
                            .mottle = 0.16f,
                            .alpha = 1.0f});
    sumi_line(c, -2.4f, 2.0f, -2.8f, 12.0f, brush_in(PAL_SUMI_CLEAR, 0.8f, 1.8f, 0.1f, 0.4f, 0.2f));
    sumi_line(c, 2.4f, 2.0f, 2.6f, 12.0f, brush_in(PAL_SUMI_SCORCH, 0.9f, 1.4f, 0.1f, 0.2f, 0.1f));
    sumi_line(c, -8.0f, 1.0f, 8.0f, 0.6f, brush_in(PAL_KIN, 0.9f, 1.3f, 0.1f, 0.1f, 0.1f));
    sumi_contour(c, k_iron_leg, COUNT_OF(k_iron_leg), true, true, 2.4f, 1.0f);
}

/* ---- 仕掛け ---- */

static const Vector2 k_bamboo[] = {
    {-27.0f, -5.8f}, {-10.0f, -6.6f}, {10.0f, -6.2f}, {31.0f, -6.6f}, {22.0f, 6.4f},
    {4.0f, 6.2f},    {-12.0f, 6.6f},  {-27.0f, 5.8f}, {-29.0f, 0.0f},
};

static void paint_bamboo(SumiCanvas *c)
{
    sumi_shape_poly(c, k_bamboo, COUNT_OF(k_bamboo));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.12f,
                            .shade = 0.10f,
                            .pool = 0.18f,
                            .mottle = 0.16f,
                            .alpha = 1.0f});
    sumi_glaze(c, 0.0f, 7.0f, 32.0f, 6.0f, 0.0f, 0.62f);
    sumi_lift(c, -4.0f, -3.6f, 26.0f, 1.8f, 0.0f, 0.8f);
    for (int i = 0; i < 5; ++i) {
        const float y = -4.4f + (float)i * 2.3f;
        sumi_line(c, -25.0f + (float)i * 3.0f, y, 18.0f - (float)i * 2.0f, y + 0.4f,
                  brush_in(PAL_SUMI_LIGHT, 0.45f, 0.8f, 0.2f, 0.5f, 0.5f));
    }
    /* 溜まり具合を見せる割れ目 */
    static const Vector2 slot[] = {{-23.0f, 0.4f}, {-18.0f, -2.2f}, {12.0f, -2.2f},
                                   {18.0f, 0.2f},  {12.0f, 2.8f},   {-18.0f, 2.8f}};
    sumi_shape(c, slot, COUNT_OF(slot));
    sumi_fill(
        c, (SumiWash){
               .pigment = PAL_GOFUN, .ink = 0.34f, .shade = 0.10f, .pool = 0.30f, .alpha = 1.0f});
    sumi_contour(c, slot, COUNT_OF(slot), true, true, 1.1f, 0.85f);
    /* 節 */
    static const float node_x[3] = {-15.0f, 2.5f, 19.5f};
    for (int i = 0; i < 3; ++i) {
        for (int s = 0; s < 2; ++s) {
            const float y0 = s == 0 ? -7.4f : 3.4f;
            const float y1 = s == 0 ? -2.8f : 7.4f;
            sumi_line(c, node_x[i], y0, node_x[i] - 0.4f, y1,
                      brush(PAL_SUMI_SCORCH, 0.92f, 1.8f, 0, 0, 0.1f));
            sumi_line(c, node_x[i] + 2.0f, y0 + 0.6f, node_x[i] + 1.7f, y1 - 0.4f,
                      brush(PAL_GOFUN, 0.80f, 1.0f, 0, 0, 0.1f));
        }
    }
    sumi_contour(c, k_bamboo, COUNT_OF(k_bamboo), true, false, 2.4f, 0.97f);
    /* 斜めに切った口 */
    static const Vector2 mouth[] = {{30.0f, -6.0f}, {29.0f, -1.0f}, {24.0f, 5.4f},
                                    {21.6f, 5.8f},  {23.4f, 0.0f},  {27.4f, -5.2f}};
    sumi_shape(c, mouth, COUNT_OF(mouth));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .ink = 0.96f, .alpha = 1.0f});
    sumi_contour(c, mouth, COUNT_OF(mouth), true, true, 1.5f, 0.97f);
}

static void paint_bamboo_stand(SumiCanvas *c)
{
    /* 支点が原点。奥と手前の杭で筒を挟む */
    static const float px[2] = {-3.4f, 4.0f};
    for (int i = 0; i < 2; ++i) {
        const float x = px[i];
        const Vector2 post[] = {
            {x - 2.8f, -9.0f}, {x + 2.4f, -9.6f}, {x + 3.0f, 23.0f}, {x - 3.2f, 23.6f}};
        sumi_shape_poly(c, post, 4);
        sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                                .ink = 0.52f,
                                .shade = 0.30f,
                                .pool = 0.14f,
                                .mottle = 0.25f,
                                .alpha = 1.0f});
        sumi_line(c, x - 0.6f, -7.0f, x - 0.2f, 21.0f,
                  brush_in(PAL_GOFUN, 0.45f, 1.1f, 0.2f, 0.5f, 0.5f));
        sumi_contour(c, post, 4, true, false, 1.9f, 0.96f);
    }
    for (int k = 0; k < 3; ++k) {
        sumi_line(c, -8.0f, 9.0f + (float)k * 1.7f, 9.0f, 8.0f + (float)k * 1.7f,
                  brush(k == 1 ? PAL_GOFUN : PAL_SUMI_SCORCH, 0.92f, 1.5f, 0.05f, 0.1f, 0.0f));
    }
}

static const Vector2 k_rock[] = {{-15.0f, 7.0f}, {-14.0f, -2.0f}, {-7.0f, -8.0f},
                                 {2.0f, -7.0f},  {10.0f, -8.4f},  {16.0f, -1.0f},
                                 {17.0f, 6.0f},  {8.0f, 9.6f},    {-6.0f, 9.0f}};

static void paint_bamboo_rock(SumiCanvas *c)
{
    sumi_shape(c, k_rock, COUNT_OF(k_rock));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.30f,
                            .shade = 0.42f,
                            .pool = 0.22f,
                            .mottle = 0.36f,
                            .alpha = 1.0f});
    sumi_lift(c, -5.0f, -4.4f, 7.0f, 2.6f, -0.2f, 0.7f);
    static const Vector2 cut[4][3] = {
        {{-6.0f, -6.6f}, {-4.0f, 0.0f}, {-7.0f, 6.6f}},
        {{3.0f, -6.0f}, {5.6f, 0.0f}, {3.0f, 8.0f}},
        {{10.0f, -6.6f}, {11.6f, 0.6f}, {9.6f, 7.0f}},
        {{-12.0f, 0.0f}, {-9.0f, 3.0f}, {-10.0f, 6.6f}},
    };
    for (int i = 0; i < 4; ++i) {
        sumi_stroke(c, cut[i], 3, brush_in(PAL_SUMI_SCORCH, 0.80f, 1.9f, 0.1f, 0.6f, 0.45f));
    }
    sumi_contour(c, k_rock, COUNT_OF(k_rock), true, true, 2.6f, 0.97f);
}

static void paint_shide(SumiCanvas *c)
{
    static const Vector2 paper[] = {{-3.0f, 0.0f}, {3.0f, 0.0f},   {2.4f, 5.0f},  {6.0f, 5.4f},
                                    {4.6f, 11.0f}, {8.0f, 11.6f},  {5.0f, 19.0f}, {0.0f, 18.0f},
                                    {2.0f, 12.4f}, {-1.4f, 12.0f}, {0.0f, 6.4f},  {-3.4f, 6.0f}};
    sumi_shape_poly(c, paper, COUNT_OF(paper));
    sumi_fill(c,
              (SumiWash){
                  .pigment = PAL_GOFUN, .ink = 0.0f, .shade = 0.16f, .pool = 0.10f, .alpha = 1.0f});
    sumi_contour(c, paper, COUNT_OF(paper), true, false, 1.2f, 0.90f);
}

static void paint_streamer(SumiCanvas *c)
{
    /* 付け根が x1 側、垂れた先が x = 0。紙の帯に稲妻形の折りを入れた紙垂 */
    static const Vector2 slip[] = {{63.0f, -3.0f}, {46.0f, -3.6f}, {45.0f, -6.0f}, {28.0f, -4.6f},
                                   {27.0f, -7.4f}, {8.0f, -5.2f},  {1.0f, -1.0f},  {9.0f, 3.6f},
                                   {26.0f, 1.6f},  {27.0f, 4.4f},  {45.0f, 2.2f},  {46.0f, 4.4f},
                                   {63.0f, 3.0f}};
    sumi_shape_poly(c, slip, COUNT_OF(slip));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .shade = 0.10f, .pool = 0.14f, .alpha = 1.0f});
    sumi_line(c, 45.4f, -4.0f, 45.8f, 2.6f, brush_in(PAL_SUMI_LIGHT, 0.9f, 1.2f, 0.1f, 0.1f, 0.0f));
    sumi_line(c, 27.2f, -5.0f, 26.6f, 2.0f, brush_in(PAL_SUMI_LIGHT, 0.9f, 1.2f, 0.1f, 0.1f, 0.0f));
    sumi_contour(c, slip, COUNT_OF(slip), true, false, 1.5f, 0.95f);
}

/* ---- 弾 ---- */

static void paint_flame_shape(SumiCanvas *c, const Vector2 *pts, int n)
{
    sumi_shape(c, pts, n);
    sumi_fill(
        c, (SumiWash){
               .pigment = PAL_SHU, .shade = 0.10f, .pool = 0.24f, .mottle = 0.10f, .alpha = 1.0f});
}

static void paint_shot_arrow(SumiCanvas *c)
{
    sumi_line(c, 11.0f, 0.0f, -17.0f, 0.0f, brush(PAL_SUMI_SCORCH, 1.0f, 2.6f, 0.0f, 0.1f, 0.0f));
    static const Vector2 head[] = {{20.0f, 0.0f}, {9.0f, -4.6f}, {11.4f, 0.0f}, {9.0f, 4.6f}};
    sumi_shape_poly(c, head, 4);
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .ink = 0.66f, .shade = 0.3f, .alpha = 1.0f});
    sumi_contour(c, head, 4, true, false, 1.7f, 1.0f);
    for (int s = -1; s <= 1; s += 2) {
        const float k = (float)s;
        const Vector2 vane[] = {
            {-6.0f, k * 0.8f}, {-10.0f, k * 5.4f}, {-19.0f, k * 6.2f}, {-16.0f, k * 0.8f}};
        sumi_shape_poly(c, vane, 4);
        sumi_fill(
            c,
            (SumiWash){
                .pigment = PAL_GOFUN, .ink = 0.04f, .shade = 0.12f, .pool = 0.1f, .alpha = 1.0f});
        sumi_line(c, -11.0f, k * 1.0f, -15.0f, k * 5.6f,
                  brush_in(PAL_SUMI_DARK, 0.95f, 2.4f, 0.0f, 0.0f, 0.0f));
        sumi_contour(c, vane, 4, true, false, 1.2f, 0.98f);
    }
}

static const Vector2 k_shot_fire[] = {{13.0f, 0.0f},   {9.4f, -6.4f},   {1.0f, -8.6f},
                                      {-8.0f, -7.0f},  {-18.0f, -9.0f}, {-13.0f, -3.4f},
                                      {-27.0f, -2.4f}, {-15.0f, 1.8f},  {-21.0f, 7.6f},
                                      {-9.0f, 6.4f},   {0.0f, 8.6f},    {9.0f, 6.4f}};

static void paint_shot_fire(SumiCanvas *c)
{
    paint_flame_shape(c, k_shot_fire, COUNT_OF(k_shot_fire));
    sumi_blob(c, 0.0f, 0.0f, 11.0f, 6.4f, 0.0f, PAL_SHU_HOT, 1.0f, 0.7f);
    sumi_blob(c, 4.0f, 0.0f, 6.0f, 4.0f, 0.0f, PAL_KIN_HOT, 1.0f, 0.7f);
    sumi_blob(c, 5.4f, 0.0f, 2.8f, 2.0f, 0.0f, PAL_GOFUN, 0.9f, 0.8f);
    static const Vector2 lick[2][3] = {{{-3.0f, -4.4f}, {-9.0f, -4.2f}, {-15.0f, -7.0f}},
                                       {{-3.0f, 3.8f}, {-9.0f, 3.4f}, {-16.0f, 5.0f}}};
    for (int i = 0; i < 2; ++i) {
        sumi_stroke(c, lick[i], 3, brush_in(PAL_SHU_HOT, 0.9f, 2.4f, 0.2f, 0.6f, 0.0f));
    }
    sumi_contour(c, k_shot_fire, COUNT_OF(k_shot_fire), true, true, 1.6f, 0.92f);
}

static void paint_shot_orb(SumiCanvas *c)
{
    sumi_shape_ellipse(c, 0.0f, 0.0f, 9.6f, 9.4f, 0.0f);
    sumi_fill(
        c, (SumiWash){
               .pigment = PAL_AO, .shade = 0.22f, .pool = 0.34f, .mottle = 0.12f, .alpha = 1.0f});
    sumi_blob(c, -0.6f, -0.8f, 6.4f, 6.0f, 0.0f, PAL_AO_HOT, 1.0f, 0.8f);
    sumi_blob(c, -1.2f, -1.4f, 3.0f, 2.8f, 0.0f, PAL_GOFUN, 1.0f, 0.8f);
    arc_line(c, 0.0f, 0.0f, 9.6f, 9.4f, 0.0f, 2.0f * k_part_pi,
             brush(PAL_SUMI_SCORCH, 0.96f, 1.8f, 0.0f, 0.0f, 0.0f));
    /* 三方へ走る短い稲妻 */
    for (int i = 0; i < 3; ++i) {
        const float a = 0.5f + (float)i * 2.0944f;
        const float b = a + 0.30f;
        const Vector2 bolt[] = {{cosf(a) * 9.0f, sinf(a) * 9.0f},
                                {cosf(b) * 13.0f, sinf(b) * 13.0f},
                                {cosf(a - 0.1f) * 13.6f, sinf(a - 0.1f) * 13.6f},
                                {cosf(b) * 18.5f, sinf(b) * 18.5f}};
        for (int k = 0; k < 3; ++k) {
            sumi_line(c, bolt[k].x, bolt[k].y, bolt[k + 1].x, bolt[k + 1].y,
                      brush(PAL_AO, 1.0f, 2.8f - 0.5f * (float)k, 0.0f, 0.1f, 0.0f));
        }
        for (int k = 0; k < 3; ++k) {
            sumi_line(c, bolt[k].x, bolt[k].y, bolt[k + 1].x, bolt[k + 1].y,
                      brush(PAL_AO_HOT, 1.0f, 1.3f - 0.2f * (float)k, 0.0f, 0.1f, 0.0f));
        }
    }
}

static const Vector2 k_shot_sickle[] = {
    {-9.0f, -17.0f}, {1.0f, -13.6f}, {8.4f, -6.6f}, {10.8f, 0.0f}, {8.4f, 6.6f},
    {1.0f, 13.6f},   {-9.0f, 17.0f}, {-1.6f, 9.6f}, {2.0f, 0.0f},  {-1.6f, -9.6f}};

static void paint_shot_sickle(SumiCanvas *c)
{
    for (int i = -1; i <= 1; ++i) {
        const float y = (float)i * 7.0f;
        sumi_line(c, 0.0f, y, -19.0f + fabsf((float)i) * 5.0f, y * 1.2f,
                  brush(PAL_SUMI_HEAVY, 0.75f, 2.0f, 0.2f, 0.7f, 0.4f));
    }
    sumi_shape(c, k_shot_sickle, COUNT_OF(k_shot_sickle));
    sumi_fill(c,
              (SumiWash){
                  .pigment = PAL_GOFUN, .ink = 0.04f, .shade = 0.16f, .pool = 0.2f, .alpha = 1.0f});
    static const Vector2 edge[] = {
        {-4.0f, -13.0f}, {4.4f, -6.0f}, {6.4f, 0.0f}, {4.4f, 6.0f}, {-4.0f, 13.0f}};
    sumi_stroke(c, edge, 5, brush_in(PAL_SUMI_HEAVY, 0.85f, 2.4f, 0.3f, 0.3f, 0.1f));
    sumi_contour(c, k_shot_sickle, COUNT_OF(k_shot_sickle), true, true, 2.0f, 0.98f);
}

static const Vector2 k_shot_ofuda[] = {
    {-13.0f, -6.6f}, {12.6f, -7.0f}, {13.2f, 6.4f}, {-13.4f, 6.8f}};

static void paint_shot_ofuda(SumiCanvas *c)
{
    sumi_shape_poly(c, k_shot_ofuda, 4);
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.0f,
                            .shade = 0.14f,
                            .pool = 0.16f,
                            .mottle = 0.06f,
                            .alpha = 1.0f});
    sumi_line(c, -11.0f, -4.6f, 10.6f, -4.8f, brush_in(PAL_BENGARA, 0.85f, 1.0f, 0.0f, 0.1f, 0.0f));
    sumi_line(c, -11.0f, 4.8f, 10.8f, 4.6f, brush_in(PAL_BENGARA, 0.85f, 1.0f, 0.0f, 0.1f, 0.0f));
    /* 読める字にしない、呪の運筆だけ */
    static const Vector2 rune[3][3] = {{{9.0f, -2.4f}, {7.6f, 0.6f}, {8.6f, 2.8f}},
                                       {{4.6f, 2.6f}, {1.6f, -2.8f}, {-0.6f, 2.6f}},
                                       {{-3.6f, -2.0f}, {-6.6f, 0.4f}, {-10.0f, -0.6f}}};
    for (int i = 0; i < 3; ++i) {
        sumi_stroke(c, rune[i], 3, brush_in(PAL_SUMI_SCORCH, 1.0f, 2.2f, 0.1f, 0.4f, 0.0f));
    }
    sumi_contour(c, k_shot_ofuda, 4, true, false, 1.9f, 0.98f);
}

/* ---- 奥義 ---- */

/* 墨龍は幕ボスの一筆龍と紛れないよう、濡れた焦墨の塊に胡粉の線で鱗を抜く（白黒を反転させる） */
#define DRAGON_TILE_PX 64.0f

static void paint_dragon_body(SumiCanvas *c)
{
    static const Vector2 trunk[] = {
        {-8.0f, -17.0f}, {72.0f, -17.0f}, {72.0f, 16.0f}, {-8.0f, 16.0f}};
    /* 背びれは胴の下に敷く */
    for (int i = -1; i < 5; ++i) {
        const float x = (float)i * 16.0f + 4.0f;
        const Vector2 fin[] = {{x + 13.0f, -14.0f},
                               {x + 6.0f, -20.0f},
                               {x - 5.0f, -28.0f},
                               {x - 1.0f, -20.0f},
                               {x, -13.0f}};
        sumi_shape(c, fin, COUNT_OF(fin));
        sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .ink = 0.93f, .shade = 0.05f, .alpha = 1.0f});
        sumi_line(c, x + 9.0f, -16.0f, x - 3.0f, -26.0f,
                  brush_in(PAL_KIN, 0.95f, 1.8f, 0.2f, 0.5f, 0.0f));
    }
    sumi_shape_poly(c, trunk, 4);
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .ink = 0.95f, .pool = 0.05f, .alpha = 1.0f});
    /* 鱗: 半分ずらした列を背から腹へ細らせる */
    for (int row = 0; row < 3; ++row) {
        const float y = -9.5f + (float)row * 7.4f;
        for (int i = -1; i < 9; ++i) {
            const float x = (float)i * 8.0f + ((row & 1) ? 4.0f : 0.0f);
            const Vector2 scale[] = {{x + 5.4f, y - 3.8f},
                                     {x - 1.4f, y - 1.6f},
                                     {x - 1.4f, y + 2.0f},
                                     {x + 5.4f, y + 4.0f}};
            sumi_stroke(c, scale, 4,
                        brush_in(PAL_GOFUN, 0.92f - 0.10f * (float)row, 1.5f, 0.35f, 0.45f, 0.10f));
        }
    }
    /* 腹の蛇腹 */
    static const Vector2 seam[] = {{-8.0f, 9.4f}, {24.0f, 9.4f}, {72.0f, 9.4f}};
    sumi_stroke(c, seam, 3, brush_in(PAL_KIN, 0.90f, 1.5f, 0.0f, 0.0f, 0.10f));
    for (int i = -1; i < 9; ++i) {
        const float x = (float)i * 8.0f;
        sumi_line(c, x + 2.0f, 10.4f, x - 1.6f, 15.2f,
                  brush_in(PAL_GOFUN, 0.80f, 1.6f, 0.1f, 0.4f, 0.1f));
    }
}

static const Vector2 k_dragon_skull[] = {
    {-14.0f, 10.0f}, {-18.0f, -4.0f}, {-10.0f, -18.0f}, {4.0f, -24.0f},
    {17.0f, -27.0f}, {26.0f, -21.0f}, {38.0f, -17.0f},  {48.0f, -21.5f},
    {57.0f, -19.0f}, {63.0f, -11.0f}, {60.0f, -4.5f},   {49.0f, -1.6f},
    {36.0f, -3.0f},  {24.0f, 1.0f},   {14.0f, 8.0f},    {2.0f, 14.0f},
};

static void paint_dragon_mane(SumiCanvas *c, PaletteId pal, float alpha, float w, float back)
{
    static const Vector2 lock[8][3] = {
        {{4.0f, -20.0f}, {-16.0f, -29.0f}, {-40.0f, -27.0f}},
        {{-4.0f, -17.0f}, {-26.0f, -21.0f}, {-50.0f, -14.0f}},
        {{-9.0f, -9.0f}, {-31.0f, -11.0f}, {-56.0f, -2.0f}},
        {{-10.0f, -1.0f}, {-32.0f, 0.0f}, {-53.0f, 10.0f}},
        {{-8.0f, 6.0f}, {-27.0f, 11.0f}, {-45.0f, 22.0f}},
        {{-1.0f, 11.0f}, {-16.0f, 20.0f}, {-32.0f, 31.0f}},
        {{8.0f, 12.0f}, {-3.0f, 24.0f}, {-16.0f, 36.0f}},
        {{18.0f, 12.0f}, {10.0f, 25.0f}, {1.0f, 35.0f}},
    };
    for (int i = 0; i < 8; ++i) {
        Vector2 p[3];
        for (int k = 0; k < 3; ++k) {
            p[k] = (Vector2){lock[i][k].x + (k == 2 ? back : 0.0f), lock[i][k].y};
        }
        sumi_stroke(c, p, 3, brush(pal, alpha, w * (i < 5 ? 1.0f : 0.8f), 0.05f, 0.75f, 0.15f));
    }
}

static void paint_dragon_head(SumiCanvas *c)
{
    paint_dragon_mane(c, PAL_SUMI_SCORCH, 1.0f, 12.0f, 0.0f);
    paint_dragon_mane(c, PAL_GOFUN, 0.85f, 1.8f, 7.0f);
    /* 角 */
    static const Vector2 horn[2][4] = {
        {{11.0f, -24.0f}, {-3.0f, -38.0f}, {-20.0f, -44.0f}, {-40.0f, -45.0f}},
        {{19.0f, -25.0f}, {10.0f, -40.0f}, {-4.0f, -50.0f}, {-22.0f, -56.0f}},
    };
    static const Vector2 tine[2][3] = {
        {{-9.0f, -40.0f}, {-13.0f, -47.0f}, {-24.0f, -52.0f}},
        {{4.0f, -44.0f}, {4.0f, -52.0f}, {-3.0f, -60.0f}},
    };
    for (int i = 0; i < 2; ++i) {
        sumi_stroke(c, horn[i], 4, brush(PAL_SUMI_SCORCH, 1.0f, 8.4f, 0.0f, 0.6f, 0.0f));
        sumi_stroke(c, tine[i], 3, brush(PAL_SUMI_SCORCH, 1.0f, 5.4f, 0.0f, 0.7f, 0.0f));
        sumi_stroke(c, horn[i], 4, brush(PAL_KIN, 1.0f, 4.4f, 0.0f, 0.7f, 0.10f));
        sumi_stroke(c, tine[i], 3, brush(PAL_KIN, 1.0f, 2.4f, 0.0f, 0.8f, 0.10f));
    }
    /* 口の中と下顎 */
    static const Vector2 maw[] = {{8.0f, 4.0f},   {26.0f, -2.0f}, {50.0f, -3.0f},
                                  {50.0f, 14.0f}, {28.0f, 18.0f}, {10.0f, 14.0f}};
    sumi_shape(c, maw, COUNT_OF(maw));
    sumi_fill(
        c, (SumiWash){
               .pigment = PAL_BENGARA, .ink = 0.30f, .shade = 0.2f, .pool = 0.4f, .alpha = 1.0f});
    static const Vector2 tongue[] = {{16.0f, 11.0f}, {30.0f, 7.0f}, {42.0f, 8.0f}, {50.0f, 3.0f}};
    sumi_stroke(c, tongue, 4, brush(PAL_SHU, 0.95f, 4.2f, 0.1f, 0.6f, 0.0f));
    static const Vector2 jaw[] = {{-6.0f, 12.0f}, {8.0f, 9.0f},   {20.0f, 14.0f}, {36.0f, 16.0f},
                                  {48.0f, 12.0f}, {56.0f, 10.0f}, {55.0f, 17.0f}, {42.0f, 23.0f},
                                  {24.0f, 23.0f}, {6.0f, 20.0f}};
    sumi_shape(c, jaw, COUNT_OF(jaw));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .ink = 0.94f, .alpha = 1.0f});
    static const Vector2 jaw_line[] = {
        {6.0f, 13.0f}, {22.0f, 18.0f}, {38.0f, 19.4f}, {52.0f, 14.0f}};
    sumi_stroke(c, jaw_line, 4, brush_in(PAL_GOFUN, 0.88f, 1.7f, 0.2f, 0.4f, 0.1f));
    /* 頭 */
    sumi_shape(c, k_dragon_skull, COUNT_OF(k_dragon_skull));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN, .ink = 0.94f, .pool = 0.05f, .alpha = 1.0f});
    static const Vector2 ridge[] = {{-6.0f, -12.0f}, {8.0f, -17.0f},  {20.0f, -20.0f},
                                    {29.0f, -14.6f}, {42.0f, -13.0f}, {52.0f, -16.0f}};
    sumi_stroke(c, ridge, 6, brush_in(PAL_GOFUN, 0.95f, 2.2f, 0.2f, 0.4f, 0.10f));
    static const Vector2 lip[] = {
        {60.0f, -6.0f}, {48.0f, -4.2f}, {35.0f, -5.8f}, {22.0f, -1.0f}, {12.0f, 6.0f}};
    sumi_stroke(c, lip, 5, brush_in(PAL_GOFUN, 0.92f, 1.8f, 0.15f, 0.4f, 0.05f));
    for (int i = 0; i < 4; ++i) {
        const float x = -10.0f + (float)i * 6.0f;
        const Vector2 plate[] = {{x + 4.0f, -10.0f + (float)i},
                                 {x - 1.0f, -5.0f + (float)i},
                                 {x + 3.0f, 1.0f + (float)i}};
        sumi_stroke(c, plate, 3, brush_in(PAL_GOFUN, 0.75f, 1.4f, 0.3f, 0.4f, 0.1f));
    }
    for (int i = 0; i < 3; ++i) {
        const float x = 33.0f + (float)i * 5.0f;
        sumi_line(c, x, -12.0f, x + 1.8f, -7.4f,
                  brush_in(PAL_GOFUN, 0.70f, 1.2f, 0.2f, 0.5f, 0.1f));
    }
    sumi_blob(c, 55.0f, -13.4f, 3.0f, 2.0f, -0.5f, PAL_GOFUN, 0.95f, 0.3f);
    sumi_blob(c, 55.4f, -13.2f, 1.7f, 1.1f, -0.5f, PAL_SUMI_SCORCH, 1.0f, 0.3f);
    /* 牙 */
    static const float fang_x[4] = {27.0f, 35.0f, 44.0f, 52.0f};
    static const float fang_l[4] = {5.0f, 6.5f, 8.0f, 6.0f};
    for (int i = 0; i < 4; ++i) {
        sumi_line(c, fang_x[i], -3.4f, fang_x[i] - 1.4f, -3.0f + fang_l[i],
                  brush(PAL_GOFUN, 1.0f, 3.2f, 0.0f, 0.95f, 0.0f));
        if (i > 0) {
            sumi_line(c, fang_x[i] - 4.0f, 14.0f, fang_x[i] - 4.6f, 14.0f - fang_l[i] * 0.8f,
                      brush(PAL_GOFUN, 1.0f, 2.8f, 0.0f, 0.95f, 0.0f));
        }
    }
    /* 目。睨みの眉を重ねる */
    static const Vector2 eye[] = {
        {19.0f, -13.6f}, {25.0f, -17.0f}, {32.0f, -12.4f}, {26.0f, -9.8f}};
    sumi_shape(c, eye, COUNT_OF(eye));
    sumi_fill(c, (SumiWash){.pigment = PAL_KIN_HOT, .pool = 0.12f, .alpha = 1.0f});
    sumi_blob(c, 27.0f, -12.8f, 1.7f, 2.6f, 0.0f, PAL_SUMI_SCORCH, 1.0f, 0.2f);
    static const Vector2 brow[] = {{8.0f, -23.0f}, {20.0f, -20.6f}, {33.0f, -13.6f}};
    sumi_stroke(c, brow, 3, brush(PAL_SUMI_SCORCH, 1.0f, 6.0f, 0.3f, 0.5f, 0.0f));
    static const Vector2 brow_hi[] = {{6.0f, -25.6f}, {19.0f, -23.8f}, {31.0f, -17.2f}};
    sumi_stroke(c, brow_hi, 3, brush(PAL_GOFUN, 0.95f, 2.0f, 0.3f, 0.5f, 0.1f));
}

static void paint_dragon_tail(SumiCanvas *c)
{
    /* 付け根が x = 0、先が -x。筆の払いがそのまま尾の房になる */
    static const Vector2 lock[6][4] = {
        {{6.0f, 0.0f}, {-16.0f, -4.0f}, {-36.0f, -14.0f}, {-60.0f, -14.0f}},
        {{6.0f, 0.0f}, {-18.0f, 0.0f}, {-42.0f, -3.0f}, {-72.0f, 2.0f}},
        {{6.0f, 0.0f}, {-16.0f, 4.0f}, {-36.0f, 10.0f}, {-62.0f, 18.0f}},
        {{2.0f, 2.0f}, {-10.0f, 8.0f}, {-24.0f, 18.0f}, {-40.0f, 28.0f}},
        {{2.0f, -2.0f}, {-10.0f, -8.0f}, {-22.0f, -20.0f}, {-38.0f, -29.0f}},
        {{4.0f, 0.0f}, {-18.0f, 3.0f}, {-38.0f, 4.0f}, {-58.0f, 9.0f}},
    };
    for (int i = 0; i < 6; ++i) {
        sumi_stroke(
            c, lock[i], 4,
            brush(PAL_SUMI_SCORCH, 1.0f, 13.0f - (float)(i / 3) * 3.0f, 0.02f, 0.75f, 0.20f));
    }
    for (int i = 0; i < 5; ++i) {
        sumi_stroke(c, lock[i], 4,
                    brush(i == 1 ? PAL_KIN : PAL_GOFUN, 0.90f, 1.9f, 0.4f, 0.6f, 0.15f));
    }
}

static void paint_dragon_claw(SumiCanvas *c)
{
    static const Vector2 leg[] = {{-4.0f, -6.0f}, {8.0f, 4.0f}, {4.0f, 17.0f}, {13.0f, 25.0f}};
    sumi_stroke(c, leg, 4, brush(PAL_SUMI_SCORCH, 1.0f, 14.0f, 0.0f, 0.3f, 0.0f));
    static const Vector2 toe[4][3] = {
        {{12.0f, 24.0f}, {21.0f, 21.0f}, {29.0f, 25.0f}},
        {{12.0f, 25.0f}, {20.0f, 28.0f}, {25.0f, 35.0f}},
        {{11.0f, 26.0f}, {13.0f, 33.0f}, {12.0f, 40.0f}},
        {{8.0f, 24.0f}, {1.0f, 28.0f}, {-3.0f, 34.0f}},
    };
    for (int i = 0; i < 4; ++i) {
        sumi_stroke(c, toe[i], 3, brush(PAL_SUMI_SCORCH, 1.0f, 6.0f, 0.0f, 0.5f, 0.0f));
        sumi_line(c, toe[i][1].x, toe[i][1].y, toe[i][2].x, toe[i][2].y,
                  brush(PAL_KIN_HOT, 1.0f, 2.8f, 0.1f, 0.9f, 0.0f));
    }
    static const Vector2 shin[] = {{1.0f, -3.0f}, {9.0f, 6.0f}, {6.0f, 17.0f}};
    sumi_stroke(c, shin, 3, brush(PAL_GOFUN, 0.88f, 1.8f, 0.2f, 0.5f, 0.1f));
}

static const Vector2 k_stone[] = {{-9.0f, -2.0f}, {-5.0f, -8.6f}, {3.0f, -8.0f}, {9.4f, -3.0f},
                                  {7.6f, 5.0f},   {0.0f, 8.8f},   {-7.6f, 5.4f}};

static void paint_stone(SumiCanvas *c)
{
    sumi_shape_poly(c, k_stone, COUNT_OF(k_stone));
    sumi_fill(c, (SumiWash){.pigment = PAL_GOFUN,
                            .ink = 0.34f,
                            .shade = 0.44f,
                            .pool = 0.18f,
                            .mottle = 0.36f,
                            .alpha = 1.0f});
    sumi_lift(c, -3.4f, -4.4f, 4.2f, 2.6f, -0.4f, 0.8f);
    sumi_line(c, -5.0f, -7.6f, -1.0f, 0.6f,
              brush_in(PAL_SUMI_SCORCH, 0.85f, 1.5f, 0.1f, 0.5f, 0.2f));
    sumi_line(c, -1.0f, 0.6f, 7.6f, -1.6f,
              brush_in(PAL_SUMI_SCORCH, 0.85f, 1.4f, 0.1f, 0.5f, 0.2f));
    sumi_line(c, -1.0f, 0.6f, -1.8f, 7.6f,
              brush_in(PAL_SUMI_SCORCH, 0.80f, 1.3f, 0.1f, 0.5f, 0.2f));
    sumi_contour(c, k_stone, COUNT_OF(k_stone), true, false, 2.3f, 0.98f);
}

static const Vector2 k_bird[] = {{22.0f, 0.4f},   {15.0f, -3.4f}, {10.0f, -5.6f}, {2.0f, -6.0f},
                                 {-10.0f, -3.4f}, {-15.0f, 0.0f}, {-9.0f, 4.0f},  {2.0f, 5.8f},
                                 {11.0f, 4.0f},   {15.6f, 1.6f}};

static void paint_bird(SumiCanvas *c)
{
    /* 冠羽 */
    for (int i = 0; i < 3; ++i) {
        const Vector2 crest[] = {{10.0f, -4.0f},
                                 {2.0f - (float)i * 2.0f, -9.0f - (float)i * 1.4f},
                                 {-6.0f - (float)i * 3.0f, -10.0f - (float)i * 3.4f}};
        sumi_stroke(c, crest, 3,
                    brush(i == 1 ? PAL_KIN_HOT : PAL_SHU, 0.95f, 2.6f, 0.1f, 0.7f, 0.0f));
    }
    paint_flame_shape(c, k_bird, COUNT_OF(k_bird));
    sumi_blob(c, 2.0f, 0.4f, 10.0f, 3.6f, 0.0f, PAL_SHU_HOT, 0.95f, 0.8f);
    sumi_blob(c, 6.0f, 0.4f, 5.0f, 2.0f, 0.0f, PAL_KIN_HOT, 0.90f, 0.9f);
    sumi_contour(c, k_bird, COUNT_OF(k_bird), true, true, 1.7f, 0.96f);
    sumi_line(c, 15.0f, 0.0f, 23.6f, 0.8f, brush(PAL_SUMI_SCORCH, 1.0f, 2.6f, 0.0f, 0.8f, 0.0f));
    sumi_blob(c, 12.4f, -1.6f, 1.5f, 1.3f, 0.0f, PAL_SUMI_SCORCH, 1.0f, 0.3f);
}

static const Vector2 k_bird_wing[] = {
    {8.0f, 2.0f},     {10.0f, -10.0f},  {7.0f, -24.0f},   {-2.0f, -38.0f},  {-14.0f, -49.0f},
    {-13.0f, -38.0f}, {-25.0f, -43.0f}, {-20.0f, -32.0f}, {-32.0f, -32.0f}, {-23.0f, -23.0f},
    {-33.0f, -19.0f}, {-22.0f, -13.0f}, {-28.0f, -6.0f},  {-14.0f, -3.0f},  {-5.0f, 2.0f},
};

static void paint_bird_wing(SumiCanvas *c)
{
    paint_flame_shape(c, k_bird_wing, COUNT_OF(k_bird_wing));
    sumi_glaze(c, 6.0f, -14.0f, 6.0f, 20.0f, 0.2f, 0.35f);
    static const Vector2 quill[5][3] = {
        {{5.0f, -8.0f}, {1.0f, -28.0f}, {-11.0f, -45.0f}},
        {{3.0f, -7.0f}, {-6.0f, -25.0f}, {-21.0f, -39.6f}},
        {{2.0f, -6.0f}, {-9.0f, -20.0f}, {-27.0f, -30.0f}},
        {{1.0f, -4.6f}, {-10.0f, -14.0f}, {-28.0f, -18.6f}},
        {{0.0f, -2.6f}, {-9.0f, -7.0f}, {-23.0f, -7.0f}},
    };
    for (int i = 0; i < 5; ++i) {
        sumi_stroke(c, quill[i], 3, brush_in(PAL_SHU_HOT, 1.0f, 6.0f, 0.15f, 0.55f, 0.05f));
        sumi_stroke(c, quill[i], 3, brush_in(PAL_KIN_HOT, 0.95f, 2.4f, 0.2f, 0.6f, 0.05f));
        sumi_stroke(c, quill[i], 3, brush_in(PAL_SUMI_SCORCH, 0.70f, 0.9f, 0.1f, 0.6f, 0.05f));
    }
    static const Vector2 lead[] = {{7.6f, 0.0f}, {8.6f, -12.0f}, {5.0f, -26.0f}, {-4.0f, -39.0f}};
    sumi_stroke(c, lead, 4, brush_in(PAL_BENGARA, 0.95f, 4.0f, 0.1f, 0.5f, 0.1f));
    sumi_contour(c, k_bird_wing, COUNT_OF(k_bird_wing), true, true, 2.1f, 0.98f);
}

static void paint_bird_tail(SumiCanvas *c)
{
    static const Vector2 plume[3][4] = {
        {{4.0f, -1.0f}, {-14.0f, -5.0f}, {-30.0f, -8.0f}, {-46.0f, -6.0f}},
        {{4.0f, 0.0f}, {-16.0f, 0.0f}, {-34.0f, 1.0f}, {-56.0f, -1.0f}},
        {{4.0f, 1.0f}, {-14.0f, 5.0f}, {-29.0f, 8.0f}, {-44.0f, 7.0f}},
    };
    for (int i = 0; i < 3; ++i) {
        sumi_stroke(c, plume[i], 4, brush(PAL_SHU, 0.95f, 6.4f, 0.1f, 0.7f, 0.15f));
        sumi_stroke(c, plume[i], 4, brush(PAL_SHU_HOT, 0.95f, 3.2f, 0.1f, 0.7f, 0.1f));
    }
    sumi_stroke(c, plume[1], 4, brush(PAL_KIN_HOT, 0.95f, 1.5f, 0.1f, 0.6f, 0.0f));
}

/* Formatter versions disagree on macros that expand to a braced initializer. */
/* clang-format off */
#define SHAPE(points, pal, a) {.pts = (points), .n = COUNT_OF(points), .fill = (pal), .alpha = (a)}
#define NO_SHAPE {.pts = NULL}
/* clang-format on */

static const PartDef k_parts[YP_COUNT] = {
    [YP_SOFT] = {-16, -16, 16, 16, 2.0f, PAL_GOFUN, paint_soft, NO_SHAPE, false},
    [YP_BRUSH] = {0, -8, 96, 8, 2.5f, PAL_GOFUN, paint_brush_clean, NO_SHAPE, false},
    [YP_BRUSH_DRY] = {0, -8, 96, 8, 2.5f, PAL_GOFUN, paint_brush_dry, NO_SHAPE, false},
    [YP_BRUSH_ARC] = {0, -8, 96, 8, 2.5f, PAL_GOFUN, paint_brush_arc, NO_SHAPE, false},
    [YP_BRUSH_EVEN] = {0, -8, 96, 8, 2.5f, PAL_GOFUN, paint_brush_even, NO_SHAPE, false},
    [YP_DASH] = {-15, -10, 15, 10, 2.0f, PAL_GOFUN, paint_dash, NO_SHAPE, true},
    [YP_CRESCENT] = {8, -36, 42, 36, 2.5f, PAL_GOFUN, paint_crescent, NO_SHAPE, false},
    [YP_SWIRL] = {-8, -8, 8, 8, 4.0f, PAL_GOFUN, paint_swirl, NO_SHAPE, false},
    [YP_SPARK] = {-13, -13, 13, 13, 4.0f, PAL_GOFUN, paint_spark, NO_SHAPE, false},
    [YP_PUFF] = {-13, -12, 13, 12, 3.0f, PAL_GOFUN, paint_puff, NO_SHAPE, false},
    [YP_DROP] = {-4, -6, 4, 5, 4.0f, PAL_SUMI_DARK, paint_drop, NO_SHAPE, false},
    [YP_SOUL] = {-54, -18, 18, 18, 3.5f, PAL_SUMI_LIGHT, paint_soul,
                 SHAPE(k_soul, PAL_GOFUN, 0.92f), true},
    [YP_SOUL_FACE] = {-8, -6, 8, 8, 4.0f, PAL_SUMI_DARK, paint_soul_face, NO_SHAPE, false},
    [YP_POT] = {-24, -45, 24, 8, 3.0f, PAL_SUMI_DARK, paint_pot, SHAPE(k_pot, PAL_SUMI_DARK, 0.96f),
                true},
    [YP_POT_HOT] = {-18, -34, 18, 2, 3.0f, PAL_SHU, paint_pot_hot, NO_SHAPE, false},
    [YP_POT_FACE_RUN] = {-14, -28, 16, 0, 3.0f, PAL_SUMI_DARK, paint_pot_face_run, NO_SHAPE, false},
    [YP_POT_FACE_PANIC] = {-14, -28, 16, 0, 3.0f, PAL_SUMI_DARK, paint_pot_face_panic, NO_SHAPE,
                           false},
    [YP_POT_FACE_OUT] = {-14, -24, 16, 0, 3.0f, PAL_GOFUN, paint_pot_face_out, NO_SHAPE, false},
    [YP_POT_BODY] = {-17, -20, 17, 10, 3.0f, PAL_SUMI_DARK, paint_pot_body,
                     SHAPE(k_pot_body, PAL_GOFUN, 0.96f), true},
    [YP_POT_ARM] = {-10, -11, 12, 19, 3.0f, PAL_SUMI_DARK, paint_pot_arm, NO_SHAPE, true},
    [YP_POT_LEG] = {-10, -9, 14, 20, 3.0f, PAL_SUMI_DARK, paint_pot_leg,
                    SHAPE(k_leg, PAL_GOFUN, 0.96f), true},
    [YP_FUSE] = {-2, -4, 28, 4, 4.0f, PAL_SUMI_DARK, paint_fuse, NO_SHAPE, false},
    [YP_TANUKI_BODY] = {-26, -33, 28, 22, 3.0f, PAL_SUMI_DARK, paint_tanuki_body,
                        SHAPE(k_tanuki_body, PAL_SUMI_LIGHT, 0.96f), true},
    [YP_TANUKI_HEAD] = {-28, -36, 30, 12, 3.0f, PAL_SUMI_DARK, paint_tanuki_head,
                        SHAPE(k_tanuki_head, PAL_SUMI_CLEAR, 0.96f), true},
    [YP_TANUKI_TAIL] = {-42, -21, 12, 15, 3.0f, PAL_SUMI_DARK, paint_tanuki_tail,
                        SHAPE(k_tanuki_tail, PAL_SUMI_HEAVY, 0.96f), true},
    [YP_TANUKI_ARM] = {-11, -10, 12, 19, 3.0f, PAL_SUMI_DARK, paint_tanuki_arm, NO_SHAPE, true},
    [YP_TANUKI_LEG] = {-10, -9, 14, 20, 3.0f, PAL_SUMI_DARK, paint_tanuki_leg,
                       SHAPE(k_leg, PAL_SUMI_HEAVY, 0.96f), true},
    [YP_BUNDLE] = {-25, -31, 30, 22, 3.0f, PAL_SUMI_DARK, paint_bundle,
                   SHAPE(k_bundle, PAL_SUMI_DARK, 0.96f), true},
    [YP_LEAF] = {-10, -13, 23, 12, 3.0f, PAL_SUMI_DARK, paint_leaf, SHAPE(k_leaf, PAL_KIN, 0.96f),
                 true},
    [YP_DARUMA_HEAD] = {-32, -56, 32, 10, 3.0f, PAL_SUMI_DARK, paint_daruma_head,
                        SHAPE(k_daruma, PAL_BENGARA, 0.96f), true},
    [YP_DARUMA_LAYER_A] = {-35, -25, 35, 11, 3.0f, PAL_SUMI_DARK, paint_layer_a,
                           SHAPE(k_layer, PAL_SUMI_HEAVY, 0.96f), true},
    [YP_DARUMA_LAYER_B] = {-35, -25, 35, 11, 3.0f, PAL_SUMI_DARK, paint_layer_b,
                           SHAPE(k_layer, PAL_GOFUN, 0.96f), true},
    [YP_DARUMA_LAYER_C] = {-35, -25, 35, 11, 3.0f, PAL_SUMI_DARK, paint_layer_c,
                           SHAPE(k_layer, PAL_BENGARA, 0.96f), true},
    [YP_MIRROR_DISC] = {-34, -34, 34, 34, 3.0f, PAL_SUMI_DARK, paint_mirror_disc,
                        SHAPE(k_mirror_rim, PAL_KIN, 0.97f), true},
    [YP_MIRROR_BACK] = {-34, -34, 34, 34, 3.0f, PAL_SUMI_DARK, paint_mirror_back, NO_SHAPE, false},
    [YP_MIRROR_FACE] = {-16, -14, 16, 13, 3.0f, PAL_SUMI_DARK, paint_mirror_face, NO_SHAPE, false},
    [YP_MIRROR_FOG] = {-21, -21, 21, 27, 3.0f, PAL_SUMI_DARK, paint_mirror_fog, NO_SHAPE, false},
    [YP_MIRROR_HANDLE] = {-70, -17, -11, 18, 3.0f, PAL_SUMI_DARK, paint_mirror_handle,
                          SHAPE(k_mirror_grip, PAL_KIN, 0.97f), true},
    [YP_CLOUD] = {-35, -15, 34, 15, 2.5f, PAL_SUMI_LIGHT, paint_cloud, NO_SHAPE, true},
    [YP_WALL_TALL] = {-32, -51, 32, 48, 3.0f, PAL_SUMI_DARK, paint_wall_tall,
                      SHAPE(k_wall_tall, PAL_SUMI_CLEAR, 0.97f), true},
    [YP_WALL_TALL_CRACK] = {-24, -41, 24, 41, 2.5f, PAL_SUMI_DARK, paint_wall_tall_crack, NO_SHAPE,
                            false},
    [YP_WALL_WIDE] = {-48, -35, 48, 32, 3.0f, PAL_SUMI_DARK, paint_wall_wide,
                      SHAPE(k_wall_wide, PAL_SUMI_CLEAR, 0.97f), true},
    [YP_WALL_WIDE_CRACK] = {-41, -25, 41, 25, 2.5f, PAL_SUMI_DARK, paint_wall_wide_crack, NO_SHAPE,
                            false},
    [YP_WALL_EYES] = {-18, -8, 18, 11, 3.0f, PAL_SUMI_DARK, paint_wall_eyes, NO_SHAPE, false},
    [YP_SHADE_CLOAK] = {-38, -23, 21, 24, 3.0f, PAL_SUMI_SCORCH, paint_shade_cloak,
                        SHAPE(k_shade_cloak, PAL_SUMI_SCORCH, 0.97f), true},
    [YP_SHADE_HEAD] = {-30, -27, 20, 12, 3.0f, PAL_SUMI_SCORCH, paint_shade_head,
                       SHAPE(k_shade_hood, PAL_SUMI_DARK, 0.97f), true},
    [YP_SHADE_EYES] = {-6, -16, 18, 1, 3.0f, PAL_SHU, paint_shade_eyes, NO_SHAPE, false},
    [YP_SHADE_ARM] = {-14, -12, 43, 12, 3.0f, PAL_SUMI_SCORCH, paint_shade_arm,
                      SHAPE(k_shade_blade, PAL_GOFUN, 0.97f), true},
    [YP_SHADE_LEG] = {-11, -10, 15, 23, 3.0f, PAL_SUMI_SCORCH, paint_shade_leg,
                      SHAPE(k_shade_leg, PAL_SUMI_SCORCH, 0.97f), true},
    [YP_IRON_HELM] = {-39, -66, 39, 15, 2.5f, PAL_SUMI_SCORCH, paint_iron_helm,
                      SHAPE(k_iron_helm, PAL_SUMI_DARK, 0.97f), true},
    [YP_IRON_HELM_BROKEN] = {-39, -66, 39, 15, 2.5f, PAL_SUMI_SCORCH, paint_iron_helm_broken,
                             SHAPE(k_iron_helm, PAL_SUMI_LIGHT, 0.97f), true},
    [YP_IRON_EYES] = {-13, -17, 13, -5, 3.0f, PAL_SHU, paint_iron_eyes, NO_SHAPE, false},
    [YP_IRON_BODY] = {-34, -26, 34, 32, 2.5f, PAL_SUMI_SCORCH, paint_iron_body,
                      SHAPE(k_iron_body, PAL_SUMI_DARK, 0.97f), true},
    [YP_IRON_BODY_BROKEN] = {-34, -26, 34, 32, 2.5f, PAL_SUMI_SCORCH, paint_iron_body_broken,
                             SHAPE(k_iron_body, PAL_SUMI_CLEAR, 0.97f), true},
    [YP_IRON_PLATE] = {-19, -13, 20, 31, 2.5f, PAL_SUMI_SCORCH, paint_iron_plate,
                       SHAPE(k_iron_plate, PAL_SUMI_HEAVY, 0.97f), true},
    [YP_IRON_ARM] = {-16, -15, 18, 35, 2.5f, PAL_SUMI_SCORCH, paint_iron_arm, NO_SHAPE, true},
    [YP_IRON_LEG] = {-17, -12, 20, 26, 2.5f, PAL_SUMI_SCORCH, paint_iron_leg,
                     SHAPE(k_iron_leg, PAL_SUMI_HEAVY, 0.97f), true},
    [YP_BAMBOO] = {-38, -16, 40, 16, 3.0f, PAL_SUMI_DARK, paint_bamboo,
                   SHAPE(k_bamboo, PAL_SUMI_CLEAR, 0.96f), true},
    [YP_BAMBOO_STAND] = {-17, -18, 18, 32, 3.0f, PAL_SUMI_DARK, paint_bamboo_stand, NO_SHAPE, true},
    [YP_BAMBOO_ROCK] = {-24, -17, 26, 18, 3.0f, PAL_SUMI_DARK, paint_bamboo_rock,
                        SHAPE(k_rock, PAL_SUMI_LIGHT, 0.96f), true},
    [YP_SHIDE] = {-6, -2, 11, 22, 3.0f, PAL_SUMI_DARK, paint_shide, NO_SHAPE, false},
    [YP_SHOT_ARROW] = {-28, -15, 29, 15, 3.0f, PAL_SUMI_DARK, paint_shot_arrow, NO_SHAPE, true},
    [YP_SHOT_FIRE] = {-36, -18, 22, 18, 3.0f, PAL_SHU, paint_shot_fire,
                      SHAPE(k_shot_fire, PAL_SHU, 0.97f), true},
    [YP_SHOT_ORB] = {-27, -27, 27, 27, 3.0f, PAL_AO, paint_shot_orb, NO_SHAPE, true},
    [YP_SHOT_SICKLE] = {-28, -26, 20, 26, 3.0f, PAL_SUMI_DARK, paint_shot_sickle,
                        SHAPE(k_shot_sickle, PAL_GOFUN, 0.97f), true},
    [YP_SHOT_OFUDA] = {-22, -16, 22, 16, 3.0f, PAL_SUMI_DARK, paint_shot_ofuda,
                       SHAPE(k_shot_ofuda, PAL_GOFUN, 0.97f), true},
    [YP_STREAMER] = {0, -10, 64, 7, 3.0f, PAL_SUMI_LIGHT, paint_streamer, NO_SHAPE, false},
    [YP_DRAGON_BODY] = {0, -37, DRAGON_TILE_PX, 24, 2.5f, PAL_SUMI_SCORCH, paint_dragon_body,
                        NO_SHAPE, true, true},
    [YP_DRAGON_HEAD] = {-66, -70, 72, 46, 2.5f, PAL_SUMI_SCORCH, paint_dragon_head,
                        SHAPE(k_dragon_skull, PAL_SUMI_SCORCH, 0.97f), true},
    [YP_DRAGON_TAIL] = {-80, -38, 22, 38, 2.0f, PAL_SUMI_SCORCH, paint_dragon_tail, NO_SHAPE, true},
    [YP_DRAGON_CLAW] = {-21, -23, 37, 48, 2.0f, PAL_SUMI_SCORCH, paint_dragon_claw, NO_SHAPE, true},
    [YP_STONE] = {-17, -16, 17, 17, 3.0f, PAL_SUMI_DARK, paint_stone,
                  SHAPE(k_stone, PAL_SUMI_LIGHT, 0.97f), true},
    [YP_BIRD] = {-23, -26, 31, 13, 3.0f, PAL_SHU, paint_bird, SHAPE(k_bird, PAL_SHU, 0.97f), true},
    [YP_BIRD_WING] = {-42, -58, 20, 12, 2.5f, PAL_SHU, paint_bird_wing,
                      SHAPE(k_bird_wing, PAL_SHU, 0.97f), true},
    [YP_BIRD_TAIL] = {-63, -17, 14, 17, 2.5f, PAL_SHU, paint_bird_tail, NO_SHAPE, true},
};

YokaiPartShape yokai_part_shape(YokaiPartId id)
{
    if (id < 0 || id >= YP_COUNT) {
        return (YokaiPartShape){0};
    }
    return k_parts[id].shape;
}

typedef struct {
    int x, y, row_h;
} Shelf;

static bool shelf_put(Shelf *s, int w, int h, int *x, int *y)
{
    enum { PAD = 1, GAP = 2 * PAD };
    if (s->x + w + GAP > YOKAI_ATLAS_W) {
        s->x = 0;
        s->y += s->row_h;
        s->row_h = 0;
    }
    if (w + GAP > YOKAI_ATLAS_W || s->y + h + GAP > YOKAI_ATLAS_H) {
        return false;
    }
    *x = s->x + PAD;
    *y = s->y + PAD;
    s->x += w + GAP;
    s->row_h = h + GAP > s->row_h ? h + GAP : s->row_h;
    return true;
}

static int even_texels(float len, float scale)
{
    const int n = (int)ceilf(len * scale);
    return n + (n & 1);
}

bool yokai_parts_layout(YokaiPartCell out[YP_COUNT])
{
    if (out == NULL) {
        return false;
    }
    /* 絵と縁を同じ高さ順で棚に並べると、段の無駄が小さく 1 枚に収まる */
    int order[YP_COUNT * 2];
    int heights[YP_COUNT * 2];
    int n = 0;
    for (int i = 0; i < YP_COUNT; ++i) {
        const PartDef *d = &k_parts[i];
        out[i] = (YokaiPartCell){.x0 = d->x0, .y0 = d->y0, .x1 = d->x1, .y1 = d->y1};
        out[i].tw = even_texels(d->x1 - d->x0, d->scale);
        out[i].th = even_texels(d->y1 - d->y0, d->scale);
        order[n] = i;
        heights[n++] = out[i].th;
        if (d->halo) {
            out[i].hw = out[i].tw / 2;
            out[i].hh = out[i].th / 2;
            order[n] = YP_COUNT + i;
            heights[n++] = out[i].hh;
        }
    }
    for (int i = 1; i < n; ++i) {
        const int o = order[i];
        const int h = heights[i];
        int k = i;
        while (k > 0 && heights[k - 1] < h) {
            heights[k] = heights[k - 1];
            order[k] = order[k - 1];
            --k;
        }
        heights[k] = h;
        order[k] = o;
    }
    Shelf shelf = {0, 0, 0};
    for (int i = 0; i < n; ++i) {
        const bool halo = order[i] >= YP_COUNT;
        YokaiPartCell *cell = &out[halo ? order[i] - YP_COUNT : order[i]];
        const bool ok = halo ? shelf_put(&shelf, cell->hw, cell->hh, &cell->hx, &cell->hy)
                             : shelf_put(&shelf, cell->tw, cell->th, &cell->tx, &cell->ty);
        if (!ok) {
            return false;
        }
    }
    return true;
}

static bool store_halo(const YokaiPartCell *cell, float scale, bool tile, const unsigned char *rgba,
                       uint8_t *work, unsigned char *atlas)
{
    const size_t n = (size_t)cell->tw * (size_t)cell->th;
    const size_t half = (size_t)cell->hw * (size_t)cell->hh;
    uint8_t *alpha = work;
    uint8_t *mask = work + n;
    for (size_t i = 0; i < n; ++i) {
        alpha[i] = rgba[i * 4u + 3u];
    }
    const int32_t pad = (int32_t)lroundf(3.0f * scale * 0.5f);
    const int32_t feather = (int32_t)lroundf(1.5f * scale * 0.5f);
    if (!sprite_halo_from_alpha_ex(alpha, cell->tw, cell->th, pad, feather < 1 ? 1 : feather, tile,
                                   mask, mask + half)) {
        return false;
    }
    for (int y = 0; y < cell->hh; ++y) {
        unsigned char *row =
            atlas + ((size_t)(cell->hy + y) * YOKAI_ATLAS_W + (size_t)cell->hx) * 4u;
        for (int x = 0; x < cell->hw; ++x) {
            row[x * 4 + 0] = 255u;
            row[x * 4 + 1] = 255u;
            row[x * 4 + 2] = 255u;
            row[x * 4 + 3] = mask[(size_t)y * (size_t)cell->hw + (size_t)x];
        }
    }
    return true;
}

bool yokai_part_paint(YokaiPartId id, const YokaiPartCell *cell, float *grain, unsigned char *atlas)
{
    if (id < 0 || id >= YP_COUNT || cell == NULL || grain == NULL || atlas == NULL) {
        return false;
    }
    const PartDef *d = &k_parts[id];
    const size_t texels = (size_t)cell->tw * (size_t)cell->th;
    const size_t floats = sumi_canvas_floats(cell->tw, cell->th);
    float *mem = malloc(floats * sizeof *mem);
    unsigned char *bytes = malloc(texels * 6u);
    SumiCanvas canvas = {.grain = grain};
    bool ok = mem != NULL && bytes != NULL &&
              sumi_canvas_begin(&canvas, mem, floats, cell->tw, cell->th, d->scale, d->x0, d->y0,
                                100u + (uint32_t)id * 97u);
    if (ok) {
        d->paint(&canvas);
        sumi_canvas_export(&canvas, d->bleed, bytes);
        for (int y = 0; y < cell->th; ++y) {
            memcpy(atlas + ((size_t)(cell->ty + y) * YOKAI_ATLAS_W + (size_t)cell->tx) * 4u,
                   bytes + (size_t)y * (size_t)cell->tw * 4u, (size_t)cell->tw * 4u);
        }
        ok = !d->halo || store_halo(cell, d->scale, d->tile, bytes, bytes + texels * 4u, atlas);
    }
    free(bytes);
    free(mem);
    return ok;
}
