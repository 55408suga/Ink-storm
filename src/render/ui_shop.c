#include "ui_kit.h"

#include "core.h"

#include <stdio.h>
#include <string.h>

void render_bokuan_layout(BokuanLayout *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof *out);

    /* Left hanging scroll: permanent upgrades */
    const float lx = 72.0f;
    const float lw = 510.0f;
    const float lh = 76.0f;
    const float lgap = 8.0f;
    const float ly0 = 166.0f;
    for (int i = 0; i < META_UPG_COUNT; ++i) {
        out->upgrades[i] = (Rectangle){lx, ly0 + (float)i * (lh + lgap), lw, lh};
    }

    /* Right hanging scroll: 6 relic unlock slots (2 columns x 3 rows) */
    const float rx0 = 626.0f;
    const float rw = 282.0f;
    const float rh = 128.0f;
    const float rgap_x = 18.0f;
    const float rgap_y = 14.0f;
    const float ry0 = 166.0f;
    for (int s = 0; s < META_RELIC_UNLOCK_COUNT; ++s) {
        const int col = s % 2;
        const int row = s / 2;
        out->relics[s] =
            (Rectangle){rx0 + (float)col * (rw + rgap_x), ry0 + (float)row * (rh + rgap_y), rw, rh};
    }

    out->back_rect = (Rectangle){((float)INK_SCREEN_W - 260.0f) * 0.5f, 622.0f, 260.0f, 54.0f};
}

static void draw_price(RenderState *r, Vector2 right, int32_t cost, bool afford)
{
    char buf[24];
    snprintf(buf, sizeof buf, "%d", cost);
    const PaletteId pal = afford ? PAL_SHU : PAL_SUMI_LIGHT;
    const float w = ui_text_right(r, buf, right, 80.0f, 20.0f, 14.0f, pal, 0.97f);
    ui_crystal(r, (Vector2){right.x - w - 13.0f, right.y + 10.0f}, 8.5f);
}

static void draw_upgrade_row(RenderState *r, const MetaState *meta, MetaUpgradeKind kind,
                             Rectangle rc, bool sel)
{
    const uint8_t max_lv = meta_upgrade_max_level(kind);
    const int32_t cost = meta_upgrade_next_cost(meta, kind);
    const bool maxed = cost < 0;
    ink_fill_panel(r, rc, PAL_GOFUN, maxed ? 0.88f : 0.96f,
                   sel ? PAL_SHU : (maxed ? PAL_KIN : PAL_SUMI_DARK), 0.92f,
                   1020u + (uint32_t)kind);
    const float text_w = rc.width - 150.0f;
    ui_text_left(r, text_get(text_shop_upgrade_name(kind), r->use_ja),
                 (Vector2){rc.x + 18.0f, rc.y + 13.0f}, text_w, 21.0f, 15.0f, PAL_SUMI_SCORCH,
                 0.98f);
    ui_text_left(r, text_get(text_shop_upgrade_desc(kind), r->use_ja),
                 (Vector2){rc.x + 18.0f, rc.y + 44.0f}, text_w, 17.0f, 12.0f, PAL_SUMI_HEAVY,
                 0.94f);

    const float right = rc.x + rc.width - 18.0f;
    for (int32_t k = 0; k < (int32_t)max_lv; ++k) {
        const Vector2 p = {right - 6.0f - (float)((int32_t)max_lv - 1 - k) * 20.0f, rc.y + 24.0f};
        const bool owned = k < (int32_t)meta->upgrade_lv[kind];
        ink_teardrop(r, p, (Vector2){0.0f, -1.0f}, 7.5f, 6.4f,
                     pal_color_alpha(owned ? PAL_KIN : PAL_SUMI_CLEAR, owned ? 0.96f : 0.66f));
    }
    if (maxed) {
        ui_text_right(r, text_get(TEXT_BOKUAN_MAXED, r->use_ja), (Vector2){right, rc.y + 43.0f},
                      110.0f, 18.0f, 13.0f, PAL_BENGARA, 0.98f);
    } else {
        draw_price(r, (Vector2){right, rc.y + 42.0f}, cost, meta->ink_crystals >= cost);
    }
}

static void draw_relic_slot(RenderState *r, const MetaState *meta, uint32_t slot, Rectangle rc,
                            bool sel)
{
    const bool unlocked = meta_is_relic_unlocked(meta, slot);
    const int32_t cost = meta_relic_unlock_cost(slot);
    ink_fill_panel(r, rc, PAL_GOFUN, unlocked ? 0.88f : 0.96f,
                   sel ? PAL_SHU : (unlocked ? PAL_KIN : PAL_SUMI_DARK), 0.92f, 1040u + slot);
    ui_text_left(r, text_get(text_shop_relic_name(slot), r->use_ja),
                 (Vector2){rc.x + 16.0f, rc.y + 13.0f}, rc.width - 32.0f, 20.0f, 14.0f,
                 PAL_SUMI_SCORCH, 0.98f);
    render_draw_text_wrapped(r, text_get(text_shop_relic_desc(slot), r->use_ja),
                             (Rectangle){rc.x + 16.0f, rc.y + 42.0f, rc.width - 32.0f, 46.0f},
                             17.0f, 12.0f, PAL_SUMI_HEAVY, 0.92f, false, false);
    if (unlocked) {
        ui_text_left(r, text_get(TEXT_BOKUAN_UNLOCKED, r->use_ja),
                     (Vector2){rc.x + 16.0f, rc.y + 96.0f}, 160.0f, 18.0f, 13.0f, PAL_BENGARA,
                     0.98f);
    } else {
        draw_price(r, (Vector2){rc.x + rc.width - 18.0f, rc.y + 94.0f}, cost,
                   meta->ink_crystals >= cost);
    }
}

void render_draw_bokuan_ui(RenderState *r, const GameState *g, const UiView *ui)
{
    if (r == NULL || g == NULL || ui == NULL) {
        return;
    }
    ui_veil(r, PAL_PAPER_ACT1, 0.72f);
    const MetaState *meta = &ui->meta_view;
    const float cx = (float)INK_SCREEN_W * 0.5f;

    render_draw_text_centered(r, text_get(TEXT_BOKUAN_TITLE, r->use_ja), (Vector2){cx, 60.0f},
                              46.0f, PAL_SUMI_SCORCH, 0.98f, true);
    render_draw_text_centered(r, text_get(TEXT_BOKUAN_HINT, r->use_ja), (Vector2){cx, 102.0f},
                              18.0f, PAL_SUMI_HEAVY, 0.90f, false);

    const Rectangle purse = {(float)INK_SCREEN_W - 278.0f, 38.0f, 222.0f, 48.0f};
    ink_fill_panel(r, purse, PAL_GOFUN, 0.95f, PAL_KIN, 0.92f, 1010u);
    ui_text_left(r, text_get(TEXT_LOBBY_CRYSTALS, r->use_ja),
                 (Vector2){purse.x + 16.0f, purse.y + 15.0f}, 88.0f, 18.0f, 13.0f, PAL_SUMI_HEAVY,
                 0.95f);
    char cbuf[32];
    snprintf(cbuf, sizeof cbuf, "%d", meta->ink_crystals);
    ui_text_right(r, cbuf, (Vector2){purse.x + purse.width - 16.0f, purse.y + 13.0f}, 96.0f, 22.0f,
                  14.0f, PAL_BENGARA, 0.98f);

    ink_fill_panel(r, (Rectangle){56.0f, 126.0f, 542.0f, 476.0f}, PAL_PAPER_ACT2, 0.78f,
                   PAL_SUMI_DARK, 0.85f, 1011u);
    ink_fill_panel(r, (Rectangle){610.0f, 126.0f, 614.0f, 476.0f}, PAL_PAPER_ACT2, 0.78f,
                   PAL_SUMI_DARK, 0.85f, 1012u);
    render_draw_text_id(r, TEXT_BOKUAN_UPGRADES_HDR, (Vector2){76.0f, 134.0f}, 22.0f,
                        PAL_SUMI_SCORCH, 0.96f, false);
    render_draw_text_id(r, TEXT_BOKUAN_RELICS_HDR, (Vector2){630.0f, 134.0f}, 22.0f,
                        PAL_SUMI_SCORCH, 0.96f, false);

    BokuanLayout layout;
    render_bokuan_layout(&layout);
    const int32_t total_items = META_UPG_COUNT + META_RELIC_UNLOCK_COUNT;
    const int32_t active = (ui->hover_choice >= 0 && ui->hover_choice <= total_items)
                               ? ui->hover_choice
                               : ui->shop_cursor;
    for (int i = 0; i < META_UPG_COUNT; ++i) {
        draw_upgrade_row(r, meta, (MetaUpgradeKind)i, layout.upgrades[i], active == i);
    }
    for (uint32_t s = 0; s < (uint32_t)META_RELIC_UNLOCK_COUNT; ++s) {
        draw_relic_slot(r, meta, s, layout.relics[s], active == META_UPG_COUNT + (int32_t)s);
    }
    ui_button(r, layout.back_rect, text_get(TEXT_BOKUAN_BACK, r->use_ja), active == total_items,
              PAL_SUMI_DARK, 1060u);
}
