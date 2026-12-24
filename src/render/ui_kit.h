#ifndef INK_RENDER_UI_KIT_H
#define INK_RENDER_UI_KIT_H

#include "ink_prims.h"
#include "render_internal.h"

/* Small widgets shared by the menu, reward and result screens. */
Vector2 ui_center(Rectangle rc);
void ui_rect(RenderState *r, Rectangle rc, Color c);
void ui_veil(RenderState *r, PaletteId paper, float alpha);
void ui_rule(RenderState *r, float x0, float x1, float y, PaletteId pal, float alpha,
             uint32_t seed);
void ui_button(RenderState *r, Rectangle rc, const char *label, bool focused, PaletteId idle_border,
               uint32_t seed);
/* Dims a button that cannot be used right now. */
void ui_button_off(RenderState *r, Rectangle rc, const char *label, uint32_t seed);
void ui_progress(RenderState *r, Rectangle rc, float ratio, PaletteId fill);
/* Shrinks to max_w before drawing; returns the drawn width. */
float ui_text_left(RenderState *r, const char *text, Vector2 pos, float max_w, float size,
                   float min_size, PaletteId pal, float alpha);
float ui_text_right(RenderState *r, const char *text, Vector2 right, float max_w, float size,
                    float min_size, PaletteId pal, float alpha);
/* Dark lacquer label sized to its text, anchored at its left edge; returns the width. */
float ui_tag(RenderState *r, const char *text, Vector2 left_center, float height, PaletteId border,
             PaletteId text_pal, uint32_t seed);
float ui_tag_width(const RenderState *r, const char *text, float height);
void ui_crystal(RenderState *r, Vector2 center, float size);

#endif
