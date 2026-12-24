#include "ui_kit.h"

#include "core.h"

#include <stdio.h>
#include <string.h>

void render_daily_layout(DailyLayout *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof *out);
    const float cx = (float)INK_SCREEN_W * 0.5f;
    out->panel_rect = (Rectangle){cx - 420.0f, 70.0f, 840.0f, 580.0f};
    out->start_rect = (Rectangle){cx - 264.0f, 566.0f, 300.0f, 54.0f};
    out->back_rect = (Rectangle){cx + 60.0f, 566.0f, 204.0f, 54.0f};
}

static void draw_info_card(RenderState *r, Rectangle rc, TextId label, const char *value,
                           const char *note, PaletteId value_pal, uint32_t seed)
{
    ink_fill_panel(r, rc, PAL_PAPER_ACT1, 0.94f, PAL_SUMI_DARK, 0.88f, seed);
    const float cx = rc.x + rc.width * 0.5f;
    render_draw_text_fit(r, text_get(label, r->use_ja), (Vector2){cx, rc.y + 24.0f},
                         rc.width - 24.0f, 17.0f, 12.0f, PAL_SUMI_HEAVY, 0.94f, false);
    render_draw_text_fit(r, value, (Vector2){cx, rc.y + 62.0f}, rc.width - 24.0f, 30.0f, 16.0f,
                         value_pal, 0.98f, false);
    render_draw_text_wrapped(r, note,
                             (Rectangle){rc.x + 12.0f, rc.y + 88.0f, rc.width - 24.0f, 40.0f},
                             16.0f, 12.0f, PAL_SUMI_DARK, 0.92f, false, true);
}

void render_draw_daily_ui(RenderState *r, const GameState *g, const UiView *ui)
{
    if (r == NULL || g == NULL || ui == NULL) {
        return;
    }
    DailyLayout layout;
    render_daily_layout(&layout);
    const MetaState *m = &ui->meta_view;
    const int32_t date = ui->daily_today;
    const bool has_record = m->daily_date == date && m->daily_tries > 0;
    const Rectangle panel = layout.panel_rect;
    const float cx = panel.x + panel.width * 0.5f;

    ui_veil(r, PAL_PAPER_ACT1, 0.72f);
    ink_fill_panel(r, panel, PAL_GOFUN, 0.97f, PAL_SUMI_DARK, 0.92f, 1650u);
    for (int side = 0; side < 2; ++side) {
        const Rectangle rod = {side == 0 ? panel.x - 14.0f : panel.x + panel.width - 2.0f,
                               panel.y - 10.0f, 16.0f, panel.height + 20.0f};
        ink_fill_panel(r, rod, PAL_SUMI_HEAVY, 0.96f, PAL_SUMI_SCORCH, 0.92f,
                       1651u + (uint32_t)side);
    }

    render_draw_text_centered(r, text_get(TEXT_DAILY_TITLE, r->use_ja),
                              (Vector2){cx, panel.y + 52.0f}, 42.0f, PAL_SUMI_SCORCH, 0.98f, true);
    char year[8];
    char month[8];
    char day[8];
    char buf[128];
    snprintf(year, sizeof year, "%d", date / 10000 % 10000);
    snprintf(month, sizeof month, r->use_ja ? "%d" : "%02d", date / 100 % 100);
    snprintf(day, sizeof day, r->use_ja ? "%d" : "%02d", date % 100);
    const char *ymd[3] = {year, month, day};
    text_fill(buf, sizeof buf, TEXT_DAILY_DATE, r->use_ja, ymd, 3);
    render_draw_text_centered(r, buf, (Vector2){cx, panel.y + 96.0f}, 22.0f, PAL_BENGARA, 0.96f,
                              false);
    ui_rule(r, panel.x + 60.0f, panel.x + panel.width - 60.0f, panel.y + 122.0f, PAL_SUMI_LIGHT,
            0.78f, 1653u);

    const float card_w = 248.0f;
    const float gap = 18.0f;
    const float x0 = cx - (card_w * 3.0f + gap * 2.0f) * 0.5f;
    const float y0 = panel.y + 140.0f;
    const BrushStyleId brush = meta_daily_brush(date);
    const int32_t rank = meta_daily_rank(date);
    draw_info_card(r, (Rectangle){x0, y0, card_w, 136.0f}, TEXT_DAILY_BRUSH,
                   text_get(text_brush_name(brush), r->use_ja),
                   text_get(text_brush_recommended(brush), r->use_ja),
                   brush == BRUSH_STYLE_EMBER
                       ? PAL_SHU
                       : (brush == BRUSH_STYLE_QUILL ? PAL_AO : PAL_SUMI_SCORCH),
                   1655u);
    snprintf(buf, sizeof buf, "%d %s", rank, text_get(text_rank_name(rank), r->use_ja));
    char hardship[256];
    snprintf(hardship, sizeof hardship, "%s%s%s", text_get(text_rank_desc(rank), r->use_ja),
             rank >= 2 ? "\n" : "", rank >= 2 ? text_get(TEXT_RANK_STACK, r->use_ja) : "");
    draw_info_card(r, (Rectangle){x0 + card_w + gap, y0, card_w, 136.0f}, TEXT_DAILY_RANK, buf,
                   hardship, PAL_BENGARA, 1656u);

    char num[16];
    char note[64];
    const char *arg = num;
    if (has_record) {
        snprintf(num, sizeof num, "%d", m->daily_tries);
        text_fill(note, sizeof note, TEXT_DAILY_TRIES, r->use_ja, &arg, 1);
        snprintf(buf, sizeof buf, "%d", m->daily_best);
    } else {
        snprintf(num, sizeof num, "%d", m->daily_days);
        text_fill(note, sizeof note, TEXT_DAILY_DAYS, r->use_ja, &arg, 1);
        snprintf(buf, sizeof buf, "%s", text_get(TEXT_DAILY_NONE, r->use_ja));
    }
    draw_info_card(r, (Rectangle){x0 + (card_w + gap) * 2.0f, y0, card_w, 136.0f}, TEXT_DAILY_BEST,
                   buf, note, has_record ? PAL_SHU : PAL_SUMI_LIGHT, 1657u);

    static const TextId k_rules[3] = {TEXT_DAILY_RULE_SAME, TEXT_DAILY_RULE_BARE,
                                      TEXT_DAILY_RULE_BEST};
    for (int i = 0; i < 3; ++i) {
        const float y = panel.y + 318.0f + (float)i * 48.0f;
        ink_teardrop(r, (Vector2){x0 + 10.0f, y + 12.0f}, (Vector2){0.0f, -1.0f}, 7.0f, 5.4f,
                     pal_color_alpha(PAL_SHU, 0.92f));
        ui_text_left(r, text_get(k_rules[i], r->use_ja), (Vector2){x0 + 30.0f, y},
                     panel.width - 100.0f, 20.0f, 14.0f, PAL_SUMI_DARK, 0.96f);
    }

    const int32_t focus = ui->hover_choice >= 0 ? ui->hover_choice : ui->daily_cursor;
    ui_button(r, layout.start_rect, text_get(TEXT_DAILY_START, r->use_ja), focus == 0, PAL_BENGARA,
              1658u);
    ui_button(r, layout.back_rect, text_get(TEXT_SETTINGS_BACK, r->use_ja), focus == 1,
              PAL_SUMI_DARK, 1659u);
}
