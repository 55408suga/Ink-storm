#include "ui_kit.h"

#include "core.h"

#include <math.h>
#include <stdio.h>

Vector2 ui_center(Rectangle rc)
{
    return (Vector2){rc.x + rc.width * 0.5f, rc.y + rc.height * 0.5f};
}

void ui_rect(RenderState *r, Rectangle rc, Color c)
{
    if (rc.width <= 0.5f || rc.height <= 0.5f || c.a == 0) {
        return;
    }
    const Vector2 pts[4] = {
        {rc.x, rc.y},
        {rc.x + rc.width, rc.y},
        {rc.x + rc.width, rc.y + rc.height},
        {rc.x, rc.y + rc.height},
    };
    ink_fill_poly(r, pts, 4, c);
}

void ui_veil(RenderState *r, PaletteId paper, float alpha)
{
    ui_rect(r, (Rectangle){0.0f, 0.0f, (float)INK_SCREEN_W, (float)INK_SCREEN_H},
            pal_color_alpha(paper, alpha));
}

void ui_rule(RenderState *r, float x0, float x1, float y, PaletteId pal, float alpha, uint32_t seed)
{
    const Vector2 pts[2] = {{x0, y}, {x1, y}};
    ink_stroke(r, pts, 2,
               (BrushProfile){.w_max = 2.2f,
                              .w_min_ratio = 0.30f,
                              .entry = 0.12f,
                              .exit = 0.25f,
                              .dry = 0.32f,
                              .seed = seed},
               (InkTone){.color = pal, .alpha = alpha}, 1.0f);
}

void ui_button(RenderState *r, Rectangle rc, const char *label, bool focused, PaletteId idle_border,
               uint32_t seed)
{
    ink_fill_panel(r, rc, focused ? PAL_PAPER_ACT1 : PAL_GOFUN, 0.97f,
                   focused ? PAL_SHU : idle_border, 0.94f, seed);
    const bool pointer = focused && rc.width >= 120.0f;
    if (pointer) {
        ink_teardrop(r, (Vector2){rc.x + 20.0f, rc.y + rc.height * 0.5f}, (Vector2){1.0f, 0.0f},
                     9.0f, 6.0f, pal_color_alpha(PAL_SHU, 0.92f));
    }
    const Vector2 c = ui_center(rc);
    render_draw_text_fit(r, label, (Vector2){c.x + (pointer ? 7.0f : 0.0f), c.y}, rc.width - 56.0f,
                         20.0f, 14.0f, focused ? PAL_SHU : PAL_SUMI_SCORCH, 0.98f, false);
}

void ui_button_off(RenderState *r, Rectangle rc, const char *label, uint32_t seed)
{
    ink_fill_panel(r, rc, PAL_PAPER_ACT1, 0.60f, PAL_SUMI_CLEAR, 0.75f, seed);
    render_draw_text_fit(r, label, ui_center(rc), rc.width - 12.0f, 20.0f, 13.0f, PAL_SUMI_LIGHT,
                         0.80f, false);
}

void ui_progress(RenderState *r, Rectangle rc, float ratio, PaletteId fill)
{
    ui_rect(r, rc, pal_color_alpha(PAL_SUMI_CLEAR, 0.80f));
    ui_rect(r, (Rectangle){rc.x + 1.0f, rc.y + 1.0f, rc.width - 2.0f, rc.height - 2.0f},
            pal_color_alpha(PAL_GOFUN, 0.96f));
    const float w = (rc.width - 2.0f) * ink_clampf(ratio, 0.0f, 1.0f);
    ui_rect(r, (Rectangle){rc.x + 1.0f, rc.y + 1.0f, w, rc.height - 2.0f},
            pal_color_alpha(fill, 0.96f));
}

static float fit_size(const RenderState *r, const char *text, float max_w, float size,
                      float min_size)
{
    while (size > min_size && render_measure_text(r, text, size, false).x > max_w) {
        size -= 0.5f;
    }
    return size;
}

/* Text still too wide at min_size is cut with an ellipsis by the wrapped drawer. */
static float draw_clipped(const RenderState *r, const char *text, float x, float y, float max_w,
                          float size, PaletteId pal, float alpha)
{
    (void)render_draw_text_wrapped(r, text, (Rectangle){x, y, max_w, size * 1.2f}, size, size, pal,
                                   alpha, false, false);
    return max_w;
}

float ui_text_left(const RenderState *r, const char *text, Vector2 pos, float max_w, float size,
                   float min_size, PaletteId pal, float alpha)
{
    if (text == NULL || text[0] == '\0') {
        return 0.0f;
    }
    const float s = fit_size(r, text, max_w, size, min_size);
    const float y = pos.y + (size - s) * 0.5f;
    const float w = render_measure_text(r, text, s, false).x;
    if (w > max_w) {
        return draw_clipped(r, text, pos.x, y, max_w, s, pal, alpha);
    }
    render_draw_text(r, text, (Vector2){pos.x, y}, s, pal, alpha, false);
    return w;
}

float ui_text_right(const RenderState *r, const char *text, Vector2 right, float max_w, float size,
                    float min_size, PaletteId pal, float alpha)
{
    if (text == NULL || text[0] == '\0') {
        return 0.0f;
    }
    const float s = fit_size(r, text, max_w, size, min_size);
    const float y = right.y + (size - s) * 0.5f;
    const float w = render_measure_text(r, text, s, false).x;
    if (w > max_w) {
        return draw_clipped(r, text, right.x - max_w, y, max_w, s, pal, alpha);
    }
    render_draw_text(r, text, (Vector2){right.x - w, y}, s, pal, alpha, false);
    return w;
}

void ui_more_label(const RenderState *r, int32_t hidden, char *out, size_t cap)
{
    const char *word = text_get(TEXT_RESULT_MORE_ITEMS, r->use_ja);
    if (r->use_ja) {
        snprintf(out, cap, "%s +%d", word, hidden);
    } else {
        snprintf(out, cap, "+%d %s", hidden, word);
    }
}

float ui_tag_width(const RenderState *r, const char *text, float height)
{
    return render_measure_text(r, text, height * 0.60f, false).x + height * 0.75f;
}

float ui_tag(RenderState *r, const char *text, Vector2 left_center, float height, PaletteId border,
             PaletteId text_pal, uint32_t seed)
{
    const float w = ui_tag_width(r, text, height);
    const Rectangle rc = {left_center.x, left_center.y - height * 0.5f, w, height};
    ink_fill_panel(r, rc, PAL_SUMI_SCORCH, 0.95f, border, 0.94f, seed);
    render_draw_text_centered(r, text, ui_center(rc), height * 0.60f, text_pal, 0.98f, false);
    return w;
}

PaletteId ui_axis_on_lacquer(UpgradeAxis axis)
{
    return axis == AXIS_GALE ? PAL_GOFUN : pal_axis_color(axis);
}

void ui_crystal(RenderState *r, Vector2 c, float size)
{
    const Vector2 gem[5] = {
        {c.x, c.y - size},
        {c.x + size * 0.68f, c.y - size * 0.18f},
        {c.x + size * 0.45f, c.y + size * 0.82f},
        {c.x - size * 0.50f, c.y + size * 0.77f},
        {c.x - size * 0.68f, c.y - size * 0.23f},
    };
    ink_fill_poly(r, gem, 5, pal_color_alpha(PAL_SUMI_SCORCH, 0.94f));
    ink_teardrop(r, (Vector2){c.x - size * 0.15f, c.y - size * 0.15f}, (Vector2){0.6f, -0.8f},
                 size * 0.62f, size * 0.36f, pal_color_alpha(PAL_KIN_HOT, 0.96f));
}
