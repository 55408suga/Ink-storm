#include "ui_kit.h"

#include "core.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

void render_lobby_layout(LobbyLayout *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof *out);
    const float x = 112.0f;
    const float w = 296.0f;
    const float h = 46.0f;
    const float gap = 8.0f;
    const float y0 = 122.0f;
    for (int i = 0; i < LOBBY_MENU_COUNT; ++i) {
        out->items[i] = (Rectangle){x, y0 + (float)i * (h + gap), w, h};
    }
    out->title_rect = (Rectangle){548.0f, 168.0f, 556.0f, 220.0f};
    out->footer_rect = (Rectangle){64.0f, 608.0f, (float)INK_SCREEN_W - 128.0f, 58.0f};
    out->brush_rect = (Rectangle){x, 520.0f, w, 54.0f};
    out->hint_rect = (Rectangle){500.0f, 566.0f, 640.0f, 32.0f};
}

void render_brush_select_layout(BrushSelectLayout *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof *out);
    const float card_w = 344.0f;
    const float gap = 32.0f;
    const float total_w = 3.0f * card_w + 2.0f * gap;
    const float start_x = ((float)INK_SCREEN_W - total_w) * 0.5f;
    for (int i = 0; i < BRUSH_STYLE_COUNT; ++i) {
        out->cards[i] = (Rectangle){start_x + (float)i * (card_w + gap), 120.0f, card_w, 380.0f};
    }
    out->rank_rect = (Rectangle){start_x, 514.0f, total_w, 88.0f};
    out->rank_down_rect = (Rectangle){start_x + 14.0f, 530.0f, 44.0f, 56.0f};
    out->rank_up_rect = (Rectangle){start_x + 286.0f, 530.0f, 44.0f, 56.0f};
    out->back_rect = (Rectangle){((float)INK_SCREEN_W - 240.0f) * 0.5f, 618.0f, 240.0f, 48.0f};
}

static void draw_brush_switcher(RenderState *r, Rectangle box, BrushStyleId style)
{
    const PaletteId accent = style == BRUSH_STYLE_EMBER   ? PAL_SHU
                             : style == BRUSH_STYLE_QUILL ? PAL_AO
                                                          : PAL_SUMI_SCORCH;
    ink_fill_panel(r, box, PAL_GOFUN, 0.88f, accent, 0.85f, 930u);
    const float cy = box.y + box.height * 0.5f;
    ink_teardrop(r, (Vector2){box.x + 18.0f, cy}, (Vector2){-1.0f, 0.0f}, 9.0f, 6.0f,
                 pal_color_alpha(PAL_SUMI_DARK, 0.85f));
    ink_teardrop(r, (Vector2){box.x + box.width - 18.0f, cy}, (Vector2){1.0f, 0.0f}, 9.0f, 6.0f,
                 pal_color_alpha(PAL_SUMI_DARK, 0.85f));
    render_draw_text_fit(r, text_get(TEXT_LOBBY_TEST_BRUSH, r->use_ja),
                         (Vector2){box.x + box.width * 0.5f, box.y + 15.0f}, box.width - 72.0f,
                         15.0f, 12.0f, PAL_SUMI_HEAVY, 0.88f, false);
    render_draw_text_fit(r, text_get(text_brush_name(style), r->use_ja),
                         (Vector2){box.x + box.width * 0.5f, box.y + 35.0f}, box.width - 72.0f,
                         22.0f, 15.0f, accent, 0.98f, false);
}

static void draw_footer_records(RenderState *r, Rectangle footer, const MetaState *m)
{
    enum { SLOTS = 5 };
    ink_fill_panel(r, footer, PAL_GOFUN, 0.88f, PAL_SUMI_LIGHT, 0.72f, 920u);
    char vals[SLOTS][32];
    snprintf(vals[0], sizeof vals[0], "%d", m->ink_crystals);
    snprintf(vals[1], sizeof vals[1], "%d", m->best_act);
    snprintf(vals[2], sizeof vals[2], "%d", m->best_score);
    snprintf(vals[3], sizeof vals[3], "%d", m->clears);
    snprintf(vals[4], sizeof vals[4], "%d", meta_rank_unlocked(m));
    static const TextId k_labels[SLOTS] = {TEXT_LOBBY_CRYSTALS, TEXT_LOBBY_BEST_ACT,
                                           TEXT_LOBBY_BEST_SCORE, TEXT_LOBBY_CLEARS,
                                           TEXT_RANK_LABEL};
    static const PaletteId k_val_pal[SLOTS] = {PAL_BENGARA, PAL_SUMI_SCORCH, PAL_SUMI_SCORCH,
                                               PAL_SHU, PAL_SUMI_SCORCH};
    const float slot_w = (footer.width - 32.0f) / (float)SLOTS;
    const float fy = footer.y + 19.0f;
    for (int i = 0; i < SLOTS; ++i) {
        const char *label = text_get(k_labels[i], r->use_ja);
        const float label_w = render_measure_text(r, label, 18.0f, false).x;
        const float val_w = render_measure_number_fixed(r, vals[i], 20.0f);
        const float total = label_w + 12.0f + val_w;
        const float x = footer.x + 16.0f + slot_w * (float)i + fmaxf(0.0f, (slot_w - total) * 0.5f);
        render_draw_text(r, label, (Vector2){x, fy + 1.0f}, 18.0f, PAL_SUMI_HEAVY, 0.95f, false);
        render_draw_number_fixed(r, vals[i], (Vector2){x + label_w + 12.0f, fy}, 20.0f,
                                 k_val_pal[i], 0.97f);
    }
}

static bool lobby_badge(const RenderState *r, const UiView *ui, int item, char *out, size_t cap)
{
    const MetaState *m = &ui->meta_view;
    if (item == LOBBY_ITEM_GUIDE && m->runs_played == 0) {
        snprintf(out, cap, "%s", text_get(TEXT_LOBBY_GUIDE_BADGE, r->use_ja));
        return true;
    }
    if (item == LOBBY_ITEM_DAILY && m->runs_played > 0 &&
        (m->daily_date != ui->daily_today || m->daily_tries == 0)) {
        snprintf(out, cap, "%s", text_get(TEXT_LOBBY_BADGE_NEW, r->use_ja));
        return true;
    }
    if (item == LOBBY_ITEM_GOALS) {
        snprintf(out, cap, "%d/%d", meta_goals_done_count(m), META_GOAL_COUNT);
        return true;
    }
    if (item == LOBBY_ITEM_BOKUAN && meta_affordable_count(m) > 0) {
        snprintf(out, cap, "%s", text_get(TEXT_LOBBY_BADGE_BUY, r->use_ja));
        return true;
    }
    return false;
}

static void draw_lobby_item(RenderState *r, const UiView *ui, int item, Rectangle rect, bool sel)
{
    static const TextId k_menu_ids[LOBBY_MENU_COUNT] = {
        [LOBBY_ITEM_SORTIE] = TEXT_LOBBY_SORTIE, [LOBBY_ITEM_DAILY] = TEXT_LOBBY_DAILY,
        [LOBBY_ITEM_GOALS] = TEXT_LOBBY_GOALS,   [LOBBY_ITEM_BOKUAN] = TEXT_LOBBY_BOKUAN,
        [LOBBY_ITEM_GUIDE] = TEXT_LOBBY_GUIDE,   [LOBBY_ITEM_SETTINGS] = TEXT_LOBBY_SETTINGS,
        [LOBBY_ITEM_QUIT] = TEXT_LOBBY_QUIT,
    };
    ink_fill_panel(r, rect, PAL_GOFUN, sel ? 0.96f : 0.88f, sel ? PAL_SHU : PAL_SUMI_DARK, 0.92f,
                   910u + (uint32_t)item);
    const Vector2 c = ui_center(rect);
    if (sel) {
        ink_teardrop(r, (Vector2){rect.x + 22.0f, c.y}, (Vector2){1.0f, 0.0f}, 9.0f, 6.0f,
                     pal_color_alpha(PAL_SHU, 0.92f));
    }
    render_draw_text_fit(r, text_get(k_menu_ids[item], r->use_ja), c, rect.width - 148.0f, 22.0f,
                         15.0f, sel ? PAL_SHU : PAL_SUMI_SCORCH, 0.96f, false);
    char badge[32];
    if (!lobby_badge(r, ui, item, badge, sizeof badge)) {
        return;
    }
    if (item == LOBBY_ITEM_GOALS) {
        ui_text_right(r, badge, (Vector2){rect.x + rect.width - 14.0f, c.y - 8.0f}, 60.0f, 16.0f,
                      12.0f, PAL_SUMI_HEAVY, 0.90f);
        return;
    }
    const float w = 62.0f;
    const Rectangle rc = {rect.x + rect.width - w - 10.0f, c.y - 12.0f, w, 24.0f};
    ink_fill_panel(r, rc, sel ? PAL_SUMI_SCORCH : PAL_SHU, 0.96f, PAL_KIN, 0.95f, 918u);
    render_draw_text_fit(r, badge, ui_center(rc), w - 8.0f, 14.0f, 10.0f,
                         sel ? PAL_KIN_HOT : PAL_GOFUN, 0.98f, false);
}

void render_draw_lobby_ui(RenderState *r, const GameState *g, const UiView *ui)
{
    if (r == NULL || g == NULL || ui == NULL) {
        return;
    }

    LobbyLayout layout;
    render_lobby_layout(&layout);

    /* Calligraphic title "墨嵐" & vermilion seal on right-center */
    const char *title_str = text_get(TEXT_GAME_TITLE, r->use_ja);
    const float title_px = r->use_ja ? 88.0f : 72.0f;
    const Vector2 title_m = render_measure_text(r, title_str, title_px, true);
    const Vector2 title_center = {800.0f, 258.0f};
    ink_fill_panel(r, layout.title_rect, PAL_GOFUN, 0.62f, PAL_SUMI_CLEAR, 0.0f, 900u);
    render_draw_text_centered(r, title_str, title_center, title_px, PAL_SUMI_SCORCH, 0.98f, true);
    const float seal_x =
        fminf(title_center.x + title_m.x * 0.5f + 46.0f, (float)INK_SCREEN_W - 60.0f);
    seal_stamp(r, TEXT_SEAL_INKSTORM, (Vector2){seal_x, 286.0f}, 58.0f, SEAL_HAKUBUN, 0.85f);

    const Vector2 rule_pts[2] = {{610.0f, 326.0f}, {970.0f, 326.0f}};
    ink_stroke(r, rule_pts, 2,
               (BrushProfile){.w_max = 3.6f,
                              .w_min_ratio = 0.25f,
                              .entry = 0.14f,
                              .exit = 0.35f,
                              .dry = 0.40f,
                              .seed = 902u},
               (InkTone){.color = PAL_SUMI_HEAVY, .alpha = 0.82f}, 1.0f);

    render_draw_text_centered(r, text_get(TEXT_LOBBY_SUBTITLE, r->use_ja),
                              (Vector2){810.0f, 346.0f}, 20.0f, PAL_SUMI_HEAVY, 0.94f, false);
    render_draw_text_fit(r, text_get(TEXT_LOBBY_LORE, r->use_ja), (Vector2){826.0f, 372.0f},
                         layout.title_rect.width - 36.0f, 15.0f, 11.0f, PAL_BENGARA, 0.90f, false);

    const int32_t active = ui->hover_choice >= 0 && ui->hover_choice < LOBBY_MENU_COUNT
                               ? ui->hover_choice
                               : ui->lobby_cursor;
    for (int i = 0; i < LOBBY_MENU_COUNT; ++i) {
        draw_lobby_item(r, ui, i, layout.items[i], active == i);
    }

    draw_brush_switcher(r, layout.brush_rect, ui->selected_brush);
    draw_footer_records(r, layout.footer_rect, &ui->meta_view);

    /* Canvas hint sits on its own washi pill so test strokes never drown it out. */
    const char *hint = text_get(TEXT_LOBBY_CANVAS_HINT, r->use_ja);
    const float hint_w =
        fminf(layout.hint_rect.width, render_measure_text(r, hint, 18.0f, false).x + 32.0f);
    const Rectangle pill = {layout.hint_rect.x + (layout.hint_rect.width - hint_w) * 0.5f,
                            layout.hint_rect.y, hint_w, layout.hint_rect.height};
    ink_fill_panel(r, pill, PAL_GOFUN, 0.84f, PAL_SUMI_LIGHT, 0.45f, 925u);
    render_draw_text_fit(r, hint,
                         (Vector2){pill.x + pill.width * 0.5f, pill.y + pill.height * 0.5f},
                         pill.width - 20.0f, 18.0f, 13.0f, PAL_SUMI_HEAVY, 0.92f, false);

    if (ui->lobby_canvas_hover) {
        render_draw_brush_cursor(r, g, ui);
    }
}

static void draw_brush_trial_demo(RenderState *r, Rectangle box, BrushStyleId style, float t)
{
    ink_fill_panel(r, box, PAL_PAPER_ACT1, 0.92f, PAL_SUMI_CLEAR, 0.65f, 940u + (uint32_t)style);

    const float cx = box.x + box.width * 0.5f;
    const float cy = box.y + box.height * 0.5f;
    const float phase = fmodf(t * 0.55f + (float)style * 0.33f, 1.0f);
    const float reveal = ink_clampf(phase * 1.45f, 0.12f, 1.0f);

    Vector2 pts[10];
    for (int k = 0; k < 10; ++k) {
        const float u = (float)k / 9.0f;
        const float x = box.x + 28.0f + u * (box.width - 56.0f);
        const float amp = style == BRUSH_STYLE_QUILL ? 26.0f : 20.0f;
        const float y = cy + sinf(u * 6.283f + (float)style * 0.8f) * amp;
        pts[k] = (Vector2){x, y};
    }

    if (style == BRUSH_STYLE_HEAVY) {
        ink_stroke(r, pts, 10,
                   (BrushProfile){.w_max = 16.0f,
                                  .w_min_ratio = 0.25f,
                                  .entry = 0.14f,
                                  .exit = 0.30f,
                                  .dry = 0.35f,
                                  .seed = 950u},
                   (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.94f}, reveal);
    } else if (style == BRUSH_STYLE_EMBER) {
        ink_stroke(r, pts, 10,
                   (BrushProfile){.w_max = 10.5f,
                                  .w_min_ratio = 0.24f,
                                  .entry = 0.14f,
                                  .exit = 0.32f,
                                  .dry = 0.28f,
                                  .seed = 951u},
                   (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.90f}, reveal);
        ink_stroke(r, pts, 10,
                   (BrushProfile){.w_max = 5.0f,
                                  .w_min_ratio = 0.22f,
                                  .entry = 0.16f,
                                  .exit = 0.35f,
                                  .dry = 0.30f,
                                  .seed = 952u},
                   (InkTone){.color = PAL_SHU, .alpha = 0.88f}, reveal);
        const int tip = (int)(reveal * 8.0f);
        for (int e = 0; e < 3; ++e) {
            const float ang = t * 4.0f + (float)e * 2.1f;
            const Vector2 ep = {pts[tip].x + cosf(ang) * 12.0f,
                                pts[tip].y + sinf(ang) * 10.0f - 4.0f};
            ink_teardrop(r, ep, (Vector2){0.2f, -1.0f}, 7.0f, 4.0f,
                         pal_color_alpha(PAL_SHU_HOT, 0.92f));
        }
    } else {
        ink_stroke(r, pts, 10,
                   (BrushProfile){.w_max = 5.4f,
                                  .w_min_ratio = 0.22f,
                                  .entry = 0.10f,
                                  .exit = 0.45f,
                                  .dry = 0.22f,
                                  .seed = 953u},
                   (InkTone){.color = PAL_SUMI_HEAVY, .alpha = 0.90f}, reveal);
        const int tip = (int)(reveal * 8.0f);
        const Vector2 z[3] = {
            {pts[tip].x - 10.0f, pts[tip].y - 8.0f},
            {pts[tip].x + 2.0f, pts[tip].y - 16.0f},
            {pts[tip].x + 12.0f, pts[tip].y - 4.0f},
        };
        ink_stroke(r, z, 3,
                   (BrushProfile){.w_max = 2.4f,
                                  .w_min_ratio = 0.35f,
                                  .entry = 0.1f,
                                  .exit = 0.2f,
                                  .dry = 0.0f,
                                  .seed = 954u},
                   (InkTone){.color = PAL_AO_HOT, .alpha = 0.95f}, 1.0f);
        ink_arc_stroke(r, (Vector2){cx, cy}, 26.0f, t * 2.5f, t * 2.5f + 3.4f,
                       (BrushProfile){.w_max = 2.6f,
                                      .w_min_ratio = 0.3f,
                                      .entry = 0.15f,
                                      .exit = 0.35f,
                                      .dry = 0.2f,
                                      .seed = 955u},
                       (InkTone){.color = PAL_AO, .alpha = 0.72f});
    }
}

static void draw_brush_card(RenderState *r, Rectangle card, BrushStyleId style, bool sel,
                            const MetaState *m)
{
    const uint32_t seed = (uint32_t)style;
    const PaletteId accent = style == BRUSH_STYLE_EMBER   ? PAL_SHU
                             : style == BRUSH_STYLE_QUILL ? PAL_AO
                                                          : PAL_KIN;
    const PaletteId border = sel ? accent : PAL_SUMI_DARK;
    ink_fill_panel(r, card, PAL_GOFUN, 0.96f, border, 0.94f, 960u + seed);
    if (sel) {
        const Rectangle inner = {card.x + 5.0f, card.y + 5.0f, card.width - 10.0f,
                                 card.height - 10.0f};
        ink_fill_panel(r, inner, border, 0.08f, border, 0.72f, 965u + seed);
    }

    const float ccx = card.x + card.width * 0.5f;
    char buf[96];
    snprintf(buf, sizeof buf, "[%d] %s", (int)style + 1,
             text_get(text_brush_name(style), r->use_ja));
    render_draw_text_fit(r, buf, (Vector2){ccx, card.y + 32.0f}, card.width - 96.0f, 27.0f, 18.0f,
                         PAL_SUMI_SCORCH, 0.98f, false);

    draw_brush_trial_demo(r, (Rectangle){card.x + 22.0f, card.y + 58.0f, card.width - 44.0f, 98.0f},
                          style, r->vfx_time);
    render_draw_text_wrapped(
        r, text_get(text_brush_desc(style), r->use_ja),
        (Rectangle){card.x + 22.0f, card.y + 164.0f, card.width - 44.0f, 48.0f}, 18.0f, 14.0f,
        PAL_SUMI_DARK, 0.94f, false, true);
    ui_rule(r, card.x + 26.0f, card.x + card.width - 26.0f, card.y + 219.0f, PAL_SUMI_LIGHT, 0.70f,
            970u + seed);
    render_draw_text_wrapped(
        r, text_get(text_brush_stats(style), r->use_ja),
        (Rectangle){card.x + 22.0f, card.y + 226.0f, card.width - 44.0f, 60.0f}, 18.0f, 14.0f,
        PAL_SUMI_HEAVY, 0.94f, false, true);
    snprintf(buf, sizeof buf, "%s%s", text_get(TEXT_BRUSH_REC_LABEL, r->use_ja),
             text_get(text_brush_recommended(style), r->use_ja));
    render_draw_text_fit(r, buf, (Vector2){ccx, card.y + 305.0f}, card.width - 40.0f, 17.0f, 12.0f,
                         sel ? (style == BRUSH_STYLE_HEAVY ? PAL_BENGARA : accent) : PAL_SUMI_DARK,
                         0.96f, false);

    const Rectangle foot = {card.x + 14.0f, card.y + card.height - 50.0f, card.width - 28.0f,
                            36.0f};
    ui_rect(r, foot, pal_color_alpha(PAL_PAPER_ACT2, 0.62f));
    char num[24];
    const char *arg = num;
    snprintf(num, sizeof num, "%d", m->brush_best_score[style]);
    text_fill(buf, sizeof buf, TEXT_BRUSH_BEST, r->use_ja, &arg, 1);
    ui_text_left(r, buf, (Vector2){foot.x + 12.0f, foot.y + 10.0f}, foot.width * 0.52f, 16.0f,
                 12.0f, PAL_SUMI_DARK, 0.95f);
    const bool cleared = m->brush_rank_cleared[style] > 0;
    if (cleared) {
        snprintf(num, sizeof num, "%d", m->brush_rank_cleared[style] - 1);
        text_fill(buf, sizeof buf, TEXT_BRUSH_RANK_CLEARED, r->use_ja, &arg, 1);
    } else {
        snprintf(buf, sizeof buf, "%s", text_get(TEXT_BRUSH_NOT_CLEARED, r->use_ja));
    }
    ui_text_right(r, buf, (Vector2){foot.x + foot.width - 12.0f, foot.y + 10.0f},
                  foot.width * 0.44f, 16.0f, 12.0f, cleared ? PAL_BENGARA : PAL_SUMI_LIGHT, 0.96f);

    if (sel) {
        seal_stamp(r, TEXT_SEAL_DONE, (Vector2){card.x + card.width - 32.0f, card.y + 32.0f}, 34.0f,
                   SEAL_SHUBUN, 0.7f);
    }
}

static void draw_rank_pips(RenderState *r, float right, float y, const MetaState *m)
{
    const float step = 21.0f;
    const int32_t unlocked = meta_rank_unlocked(m);
    for (int32_t k = 0; k <= META_MAX_RANK; ++k) {
        const Vector2 p = {right - (float)(META_MAX_RANK - k) * step, y};
        const bool cleared = k < m->rank_cleared;
        const PaletteId pal =
            cleared ? PAL_SUMI_SCORCH : (k <= unlocked ? PAL_SUMI_DARK : PAL_SUMI_CLEAR);
        if (cleared) {
            ink_teardrop(r, p, (Vector2){0.0f, -1.0f}, 6.0f, 5.6f, pal_color_alpha(pal, 0.94f));
        } else {
            ink_arc_stroke(r, p, 5.2f, 0.4f, 6.4f,
                           (BrushProfile){.w_max = 1.8f,
                                          .w_min_ratio = 0.5f,
                                          .entry = 0.1f,
                                          .exit = 0.1f,
                                          .dry = 0.0f,
                                          .seed = 985u + (uint32_t)k},
                           (InkTone){.color = pal, .alpha = 0.90f});
        }
        if (k == m->rank_selected) {
            ink_arc_stroke(r, p, 9.2f, 0.0f, 6.4f,
                           (BrushProfile){.w_max = 2.4f,
                                          .w_min_ratio = 0.5f,
                                          .entry = 0.1f,
                                          .exit = 0.1f,
                                          .dry = 0.0f,
                                          .seed = 984u},
                           (InkTone){.color = PAL_SHU, .alpha = 0.96f});
        }
    }
}

static void draw_rank_selector(RenderState *r, const GameState *g, const UiView *ui,
                               const BrushSelectLayout *layout)
{
    const MetaState *m = &ui->meta_view;
    const int32_t rank = m->rank_selected;
    const int32_t unlocked = meta_rank_unlocked(m);
    const Rectangle box = layout->rank_rect;
    ink_fill_panel(r, box, PAL_GOFUN, 0.95f, rank > 0 ? PAL_BENGARA : PAL_SUMI_DARK, 0.92f, 990u);

    if (rank > 0) {
        ui_button(r, layout->rank_down_rect, "", ui->hover_choice == BRUSH_HOVER_RANK_DOWN,
                  PAL_SUMI_DARK, 991u);
        render_draw_text_centered(r, "-", ui_center(layout->rank_down_rect), 30.0f, PAL_SUMI_SCORCH,
                                  0.96f, false);
    } else {
        ui_button_off(r, layout->rank_down_rect, "-", 991u);
    }
    if (rank < unlocked) {
        ui_button(r, layout->rank_up_rect, "", ui->hover_choice == BRUSH_HOVER_RANK_UP,
                  PAL_SUMI_DARK, 992u);
        render_draw_text_centered(r, "+", ui_center(layout->rank_up_rect), 30.0f, PAL_SUMI_SCORCH,
                                  0.96f, false);
    } else {
        ui_button_off(r, layout->rank_up_rect, "+", 992u);
    }

    char buf[128];
    const float left = layout->rank_down_rect.x + layout->rank_down_rect.width;
    const float mid = (left + layout->rank_up_rect.x) * 0.5f;
    const float mid_w = layout->rank_up_rect.x - left - 16.0f;
    snprintf(buf, sizeof buf, "%s %d", text_get(TEXT_RANK_LABEL, r->use_ja), rank);
    render_draw_text_fit(r, buf, (Vector2){mid, box.y + 30.0f}, mid_w, 18.0f, 13.0f, PAL_SUMI_HEAVY,
                         0.94f, false);
    render_draw_text_fit(r, text_get(text_rank_name(rank), r->use_ja),
                         (Vector2){mid, box.y + 57.0f}, mid_w, 25.0f, 15.0f,
                         rank > 0 ? PAL_BENGARA : PAL_SUMI_SCORCH, 0.98f, false);

    const float tx = layout->rank_up_rect.x + layout->rank_up_rect.width + 24.0f;
    const float pip_right = box.x + box.width - 24.0f;
    const float pip_left = pip_right - 21.0f * (float)META_MAX_RANK - 24.0f;
    const float text_w = pip_left - tx - 12.0f;
    ui_text_left(r, text_get(text_rank_desc(rank), r->use_ja), (Vector2){tx, box.y + 18.0f}, text_w,
                 20.0f, 14.0f, PAL_SUMI_SCORCH, 0.98f);

    /* The lobby sandbox already runs under the selected rank, so its payout is the real one. */
    float score_x = 1.0f;
    float crystal_x = 1.0f;
    game_payout_mul(g, &score_x, &crystal_x);
    char score_mul[16];
    char crystal_mul[16];
    snprintf(score_mul, sizeof score_mul, "%.3g", (double)score_x);
    snprintf(crystal_mul, sizeof crystal_mul, "%.3g", (double)crystal_x);
    float x = tx;
    if (score_x > 1.0f || crystal_x > 1.0f) {
        const char *payout[2] = {score_mul, crystal_mul};
        text_fill(buf, sizeof buf, TEXT_RANK_PAYOUT, r->use_ja, payout, 2);
        x += ui_text_left(r, buf, (Vector2){x, box.y + 53.0f}, text_w, 16.0f, 12.0f, PAL_BENGARA,
                          0.96f) +
             18.0f;
    }
    if (rank >= 2) {
        ui_text_left(r, text_get(TEXT_RANK_STACK, r->use_ja), (Vector2){x, box.y + 53.0f},
                     fmaxf(40.0f, tx + text_w - x), 16.0f, 11.0f, PAL_SUMI_HEAVY, 0.90f);
    }

    draw_rank_pips(r, pip_right - 10.0f, box.y + 28.0f, m);
    const int32_t mercy = meta_mercy_hp(m);
    char num[16];
    const char *arg = num;
    if (mercy > 0) {
        snprintf(num, sizeof num, "%d", mercy);
        text_fill(buf, sizeof buf, TEXT_RANK_MERCY, r->use_ja, &arg, 1);
    } else if (unlocked >= META_MAX_RANK) {
        snprintf(buf, sizeof buf, "%s", text_get(TEXT_RANK_ALL_OPEN, r->use_ja));
    } else {
        snprintf(num, sizeof num, "%d", unlocked);
        text_fill(buf, sizeof buf, TEXT_RANK_LOCKED, r->use_ja, &arg, 1);
    }
    ui_text_right(r, buf, (Vector2){pip_right, box.y + 53.0f}, pip_right - pip_left + 20.0f, 16.0f,
                  11.0f, mercy > 0 ? PAL_SHU : PAL_SUMI_HEAVY, 0.94f);
}

void render_draw_brush_select_ui(RenderState *r, const GameState *g, const UiView *ui)
{
    if (r == NULL || g == NULL || ui == NULL) {
        return;
    }
    ui_veil(r, PAL_PAPER_ACT1, 0.65f);
    const float cx = (float)INK_SCREEN_W * 0.5f;
    render_draw_text_centered(r, text_get(TEXT_BRUSH_SELECT_TITLE, r->use_ja), (Vector2){cx, 54.0f},
                              44.0f, PAL_SUMI_SCORCH, 0.98f, true);
    render_draw_text_centered(r, text_get(TEXT_BRUSH_SELECT_HINT, r->use_ja), (Vector2){cx, 96.0f},
                              18.0f, PAL_SUMI_HEAVY, 0.90f, false);

    BrushSelectLayout layout;
    render_brush_select_layout(&layout);
    const int32_t active = ui->hover_choice >= 0 && ui->hover_choice < BRUSH_STYLE_COUNT
                               ? ui->hover_choice
                               : (int32_t)ui->selected_brush;
    for (int i = 0; i < BRUSH_STYLE_COUNT; ++i) {
        draw_brush_card(r, layout.cards[i], (BrushStyleId)i, active == i, &ui->meta_view);
    }
    draw_rank_selector(r, g, ui, &layout);
    ui_button(r, layout.back_rect, text_get(TEXT_BOKUAN_BACK, r->use_ja),
              ui->hover_choice == BRUSH_HOVER_BACK, PAL_SUMI_DARK, 980u);
}
