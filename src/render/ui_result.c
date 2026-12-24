#include "ui_kit.h"

#include "core.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* The daily scroll ends with its third act so every score covers the same ground. */
bool render_result_offers_endless(const GameState *g)
{
    return g != NULL && g->phase == RUN_PHASE_VICTORY && !g->run.run_settled &&
           g->run.endless_loop == 0 && !g->config.daily;
}

void render_result_layout(bool show_endless, ResultLayout *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof *out);
    const float cx = (float)INK_SCREEN_W * 0.5f;
    if (show_endless) {
        const float bw = 246.0f;
        const float gap = 26.0f;
        const float total_w = bw * 3.0f + gap * 2.0f;
        const float x0 = cx - total_w * 0.5f;
        out->has_endless = true;
        out->endless_rect = (Rectangle){x0, 582.0f, bw, 54.0f};
        out->lobby_rect = (Rectangle){x0 + bw + gap, 582.0f, bw, 54.0f};
        out->retry_rect = (Rectangle){x0 + (bw + gap) * 2.0f, 582.0f, bw, 54.0f};
    } else {
        out->has_endless = false;
        out->lobby_rect = (Rectangle){cx - 260.0f, 582.0f, 236.0f, 54.0f};
        out->retry_rect = (Rectangle){cx + 24.0f, 582.0f, 236.0f, 54.0f};
    }
}

static void draw_number_centered(const RenderState *r, const char *digits, Vector2 center,
                                 float size, PaletteId pal, float alpha)
{
    const float w = render_measure_number_fixed(r, digits, size);
    render_draw_number_fixed(r, digits, (Vector2){center.x - w * 0.5f, center.y - size * 0.5f},
                             size, pal, alpha);
}

static void format_stage_reached(const RenderState *r, const GameState *g, char *out, size_t cap)
{
    const char *prefix = text_get(TEXT_RESULT_REACHED, r->use_ja);
    const int32_t stage_act = g->run.act_index >= 0 ? (g->run.act_index % GAME_MAIN_ACT_COUNT) : 0;
    const bool is_boss = g->run.wave_index >= GAME_BOSS_WAVE_INDEX;

    if (g->run.act_index >= GAME_MAIN_ACT_COUNT) {
        const int32_t loop_n = g->run.act_index / GAME_MAIN_ACT_COUNT;
        if (r->use_ja) {
            if (is_boss) {
                snprintf(out, cap, "%s：%s%d%s %s（%s%d）", prefix,
                         text_get(TEXT_ENDLESS_ACT_PREFIX, true), g->run.act_index + 1,
                         text_get(TEXT_ENDLESS_ACT_SUFFIX, true), text_get(TEXT_HUD_BOSS, true),
                         text_get(TEXT_ENDLESS_LOOP_LABEL, true), loop_n);
            } else {
                snprintf(out, cap, "%s：%s%d%s %s %d/3（%s%d）", prefix,
                         text_get(TEXT_ENDLESS_ACT_PREFIX, true), g->run.act_index + 1,
                         text_get(TEXT_ENDLESS_ACT_SUFFIX, true), text_get(TEXT_HUD_WAVE, true),
                         g->run.wave_index + 1, text_get(TEXT_ENDLESS_LOOP_LABEL, true), loop_n);
            }
        } else {
            if (is_boss) {
                snprintf(out, cap, "%s: Act %d %s (Loop %d)", prefix, g->run.act_index + 1,
                         text_get(TEXT_HUD_BOSS, false), loop_n);
            } else {
                snprintf(out, cap, "%s: Act %d %s %d/3 (Loop %d)", prefix, g->run.act_index + 1,
                         text_get(TEXT_HUD_WAVE, false), g->run.wave_index + 1, loop_n);
            }
        }
        return;
    }

    const TextId short_id = text_act_short(stage_act);
    const TextId sub_id = text_act_subtitle(stage_act);
    const char *act_s = text_get(short_id != TEXT_NONE ? short_id : TEXT_ACT1_SHORT, r->use_ja);
    const char *sub_s = text_get(sub_id != TEXT_NONE ? sub_id : TEXT_ACT1_SUBTITLE, r->use_ja);
    if (r->use_ja) {
        if (is_boss) {
            snprintf(out, cap, "%s：%s・%s（%s）", prefix, act_s, sub_s,
                     text_get(TEXT_HUD_BOSS, true));
        } else {
            snprintf(out, cap, "%s：%s・%s %s %d/3", prefix, act_s, sub_s,
                     text_get(TEXT_HUD_WAVE, true), g->run.wave_index + 1);
        }
    } else {
        if (is_boss) {
            snprintf(out, cap, "%s: %s - %s (%s)", prefix, act_s, sub_s,
                     text_get(TEXT_HUD_BOSS, false));
        } else {
            snprintf(out, cap, "%s: %s - %s %s %d/3", prefix, act_s, sub_s,
                     text_get(TEXT_HUD_WAVE, false), g->run.wave_index + 1);
        }
    }
}

static void draw_kpi_card(RenderState *r, Rectangle rc, TextId label, const char *value,
                          PaletteId pal, bool record, uint32_t seed)
{
    ink_fill_panel(r, rc, PAL_PAPER_ACT1, 0.96f, record ? PAL_KIN : PAL_SUMI_DARK, 0.90f, seed);
    const float cx = rc.x + rc.width * 0.5f;
    render_draw_text_centered(r, text_get(label, r->use_ja), (Vector2){cx, rc.y + 18.0f}, 15.0f,
                              PAL_SUMI_HEAVY, 0.95f, false);
    render_draw_text_fit(r, value, (Vector2){cx, rc.y + 48.0f}, rc.width - 20.0f, 30.0f, 18.0f, pal,
                         0.98f, false);
    if (record) {
        const char *text = text_get(TEXT_RESULT_NEW_RECORD, r->use_ja);
        const float w = ui_tag_width(r, text, 23.0f);
        ui_tag(r, text, (Vector2){rc.x + rc.width - w - 6.0f, rc.y + 2.0f}, 23.0f, PAL_KIN,
               PAL_KIN_HOT, seed + 60u);
    }
}

static void draw_kpi_row(RenderState *r, const GameState *g, const UiView *ui,
                         const MetaSettleBreakdown *st, bool has_breakdown)
{
    const float y = 152.0f;
    const float w = 240.0f;
    const float h = 74.0f;
    const float gap = 16.0f;
    const float x0 = 136.0f;
    char buf[64];
    snprintf(buf, sizeof buf, "%d", g->run.score);
    draw_kpi_card(r, (Rectangle){x0, y, w, h}, TEXT_RESULT_SCORE, buf, PAL_SUMI_SCORCH,
                  st->record_score || st->record_brush || st->record_daily, 512u);
    snprintf(buf, sizeof buf, "%d", g->run.kills);
    draw_kpi_card(r, (Rectangle){x0 + w + gap, y, w, h}, TEXT_RESULT_KILLS, buf, PAL_SUMI_SCORCH,
                  false, 513u);
    snprintf(buf, sizeof buf, "x%d", g->run.max_chain);
    draw_kpi_card(r, (Rectangle){x0 + (w + gap) * 2.0f, y, w, h}, TEXT_RESULT_MAX_CHAIN, buf,
                  PAL_BENGARA, false, 514u);

    const Rectangle c3 = {x0 + (w + gap) * 3.0f, y, w, h};
    const float cx = c3.x + w * 0.5f;
    ink_fill_panel(r, c3, PAL_SUMI_SCORCH, 0.96f, PAL_KIN, 0.96f, 515u);
    const TextId header = (ui != NULL && ui->settle_preview && !ui->settled)
                              ? TEXT_RESULT_CRYSTALS_PREVIEW_SHORT
                              : TEXT_RESULT_CRYSTALS;
    render_draw_text_fit(r, text_get(header, r->use_ja), (Vector2){cx, c3.y + 14.0f}, w - 20.0f,
                         14.0f, 11.0f, PAL_GOFUN, 0.94f, false);
    snprintf(buf, sizeof buf, "+%d", st->total_crystals + st->from_goals);
    draw_number_centered(r, buf, (Vector2){cx, c3.y + 38.0f}, 28.0f, PAL_KIN_HOT, 0.99f);
    if (has_breakdown) {
        snprintf(buf, sizeof buf, "%s %d", text_get(TEXT_RESULT_CRYSTAL_OWNED, r->use_ja),
                 ui->crystals_after);
        render_draw_text_fit(r, buf, (Vector2){cx, c3.y + 62.0f}, w - 20.0f, 14.0f, 11.0f,
                             PAL_GOFUN, 0.90f, false);
    }
}

static float draw_panel_header(RenderState *r, Rectangle panel, TextId label, float y,
                               uint32_t seed)
{
    ui_text_left(r, text_get(label, r->use_ja), (Vector2){panel.x + 16.0f, y}, panel.width - 32.0f,
                 17.0f, 13.0f, PAL_SUMI_DARK, 0.97f);
    ui_rule(r, panel.x + 16.0f, panel.x + panel.width - 16.0f, y + 23.0f, PAL_SUMI_LIGHT, 0.72f,
            seed);
    return y + 30.0f;
}

static float draw_earned_goals(RenderState *r, Rectangle panel, uint32_t mask, float y)
{
    enum { MAX_ROWS = 3 };
    int32_t total = 0;
    for (int i = 0; i < META_GOAL_COUNT; ++i) {
        total += (mask & (UINT32_C(1) << (unsigned)i)) != 0u ? 1 : 0;
    }
    if (total == 0) {
        return y;
    }
    y = draw_panel_header(r, panel, TEXT_RESULT_GOALS_HDR, y, 521u);
    const int32_t shown = total > MAX_ROWS ? MAX_ROWS - 1 : total;
    int32_t row = 0;
    char buf[64];
    for (int i = 0; i < META_GOAL_COUNT && row < shown; ++i) {
        if ((mask & (UINT32_C(1) << (unsigned)i)) == 0u) {
            continue;
        }
        const MetaGoalId id = (MetaGoalId)i;
        const Rectangle rc = {panel.x + 12.0f, y + (float)row * 29.0f, panel.width - 24.0f, 26.0f};
        const float right = rc.x + rc.width - 12.0f;
        ink_fill_panel(r, rc, PAL_SUMI_SCORCH, 0.95f, PAL_KIN, 0.94f, 522u + (uint32_t)row);
        ui_text_left(r, text_get(text_goal_name(id), r->use_ja),
                     (Vector2){rc.x + 12.0f, rc.y + 4.0f}, rc.width - 90.0f, 17.0f, 12.0f,
                     PAL_GOFUN, 0.98f);
        snprintf(buf, sizeof buf, "+%d", meta_goal_reward(id));
        ui_text_right(r, buf, (Vector2){right, rc.y + 4.0f}, 60.0f, 17.0f, 12.0f, PAL_KIN_HOT,
                      0.98f);
        ++row;
    }
    if (total > shown) {
        snprintf(buf, sizeof buf, "%s +%d", text_get(TEXT_RESULT_MORE_ITEMS, r->use_ja),
                 total - shown);
        ui_text_left(r, buf, (Vector2){panel.x + 24.0f, y + (float)row * 29.0f + 4.0f},
                     panel.width - 48.0f, 16.0f, 12.0f, PAL_BENGARA, 0.96f);
        ++row;
    }
    return y + (float)row * 29.0f + 8.0f;
}

static void draw_nearest_goals(RenderState *r, Rectangle panel, const MetaState *after, float y)
{
    MetaGoalId near[3];
    const int32_t n = meta_nearest_goals(after, near, 3);
    y = draw_panel_header(r, panel, TEXT_RESULT_NEAR_HDR, y, 526u);
    if (n == 0) {
        ui_text_left(r, text_get(TEXT_RESULT_ALL_GOALS, r->use_ja), (Vector2){panel.x + 20.0f, y},
                     panel.width - 40.0f, 18.0f, 13.0f, PAL_BENGARA, 0.98f);
        return;
    }
    const float step = fminf(64.0f, (panel.y + panel.height - 8.0f - y) / (float)n);
    const float x = panel.x + 18.0f;
    const float right = panel.x + panel.width - 18.0f;
    char buf[64];
    for (int32_t i = 0; i < n; ++i) {
        const float ry = y + (float)i * step;
        const int32_t have = meta_goal_progress(after, near[i]);
        const int32_t target = meta_goal_target(near[i]);
        const float name_w =
            ui_text_left(r, text_get(text_goal_name(near[i]), r->use_ja), (Vector2){x, ry}, 150.0f,
                         17.0f, 12.0f, PAL_SUMI_SCORCH, 0.98f);
        snprintf(buf, sizeof buf, "%d/%d", have, target);
        const float num_w =
            ui_text_right(r, buf, (Vector2){right, ry}, 90.0f, 17.0f, 12.0f, PAL_BENGARA, 0.98f);
        const float bar_y = ry + fminf(24.0f, step - 14.0f);
        if (step >= 50.0f) {
            ui_text_left(r, text_get(text_goal_desc(near[i]), r->use_ja), (Vector2){x, ry + 22.0f},
                         right - x, 14.0f, 11.0f, PAL_SUMI_HEAVY, 0.92f);
            ui_progress(r, (Rectangle){x, ry + 43.0f, right - x, 7.0f}, (float)have / (float)target,
                        PAL_KIN);
        } else {
            ui_text_left(r, text_get(text_goal_desc(near[i]), r->use_ja),
                         (Vector2){x + name_w + 10.0f, ry + 2.0f},
                         right - num_w - 10.0f - (x + name_w + 10.0f), 13.0f, 10.0f, PAL_SUMI_HEAVY,
                         0.88f);
            ui_progress(r, (Rectangle){x, bar_y, right - x, 7.0f}, (float)have / (float)target,
                        PAL_KIN);
        }
    }
}

static void draw_shop_reach(RenderState *r, Rectangle rc, const MetaState *after)
{
    MetaShopItem item;
    if (!meta_next_purchase(after, &item)) {
        return;
    }
    char num[16];
    char buf[160];
    const bool ready = item.cost <= after->ink_crystals;
    if (ready) {
        const char *arg = num;
        snprintf(num, sizeof num, "%d", meta_affordable_count(after));
        text_fill(buf, sizeof buf, TEXT_RESULT_SHOP_READY, r->use_ja, &arg, 1);
    } else {
        const TextId name = item.is_relic ? text_shop_relic_name((uint32_t)item.index)
                                          : text_shop_upgrade_name((MetaUpgradeKind)item.index);
        const char *args[2] = {text_get(name, r->use_ja), num};
        snprintf(num, sizeof num, "%d", item.cost - after->ink_crystals);
        text_fill(buf, sizeof buf, TEXT_RESULT_SHOP_NEXT, r->use_ja, args, 2);
    }
    ink_fill_panel(r, rc, ready ? PAL_PAPER_ACT2 : PAL_GOFUN, 0.95f,
                   ready ? PAL_KIN : PAL_SUMI_LIGHT, 0.90f, 536u);
    render_draw_text_wrapped(
        r, buf, (Rectangle){rc.x + 12.0f, rc.y + 5.0f, rc.width - 24.0f, rc.height - 10.0f}, 15.0f,
        11.0f, ready ? PAL_SHU : PAL_SUMI_DARK, 0.97f, false, true);
}

static void draw_ledger(RenderState *r, Rectangle panel, const MetaSettleBreakdown *st,
                        const MetaState *after)
{
    const struct {
        TextId label;
        int32_t value;
        bool always;
    } rows[] = {
        {TEXT_RESULT_CRYSTAL_ACTS, st->from_acts, true},
        {TEXT_RESULT_CRYSTAL_KILLS, st->from_kills, true},
        {TEXT_RESULT_CRYSTAL_CHAIN, st->from_chain, true},
        {TEXT_RESULT_CRYSTAL_REACTIONS, st->from_reactions, true},
        {TEXT_RESULT_CRYSTAL_ENDLESS, st->from_endless, false},
        {TEXT_RESULT_CRYSTAL_BONUS_SHORT, st->from_bonus, false},
        {TEXT_RESULT_CRYSTAL_RANK, st->from_rank, false},
        {TEXT_RESULT_CRYSTAL_GOALS, st->from_goals, false},
    };
    ink_fill_panel(r, panel, PAL_PAPER_ACT1, 0.92f, PAL_SUMI_LIGHT, 0.85f, 530u);
    float y = draw_panel_header(r, panel, TEXT_RESULT_BREAKDOWN_HDR, panel.y + 10.0f, 531u);
    const float x = panel.x + 20.0f;
    const float right = panel.x + panel.width - 20.0f;
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; ++i) {
        if (!rows[i].always && rows[i].value <= 0) {
            continue;
        }
        const bool bonus = !rows[i].always;
        char buf[24];
        ui_text_left(r, text_get(rows[i].label, r->use_ja), (Vector2){x, y}, 150.0f, 16.0f, 12.0f,
                     bonus ? PAL_BENGARA : PAL_SUMI_DARK, 0.95f);
        snprintf(buf, sizeof buf, "+%d", rows[i].value);
        ui_text_right(r, buf, (Vector2){right, y}, 90.0f, 16.0f, 12.0f,
                      bonus ? PAL_BENGARA : PAL_SUMI_SCORCH, 0.98f);
        y += 24.0f;
    }
    draw_shop_reach(
        r, (Rectangle){panel.x + 12.0f, panel.y + panel.height - 58.0f, panel.width - 24.0f, 46.0f},
        after);
}

static void draw_feats(RenderState *r, const GameState *g, Rectangle panel, float y)
{
    const RunStats *s = &g->run.stats;
    const struct {
        TextId label;
        int32_t value;
        PaletteId pal;
    } cells[8] = {
        {TEXT_RESULT_FEAT_ENSO, s->enso_count, PAL_SUMI_SCORCH},
        {TEXT_RESULT_BLAZING_LABEL, g->run.ignitions, PAL_SHU},
        {TEXT_RESULT_FEAT_BEST_SEAL, s->enso_best_capture, PAL_SUMI_SCORCH},
        {TEXT_RESULT_TEMPEST_LABEL, g->run.storm_zaps, PAL_AO},
        {TEXT_RESULT_FEAT_JUST, s->just_deflects, PAL_SUMI_SCORCH},
        {TEXT_RESULT_THUNDERBURST_LABEL, g->run.thunderbursts, PAL_BENGARA},
        {TEXT_RESULT_FEAT_FLAWLESS, s->flawless_waves, PAL_SUMI_SCORCH},
        {TEXT_RESULT_CATACLYSM_LABEL, g->run.cataclysms, PAL_BENGARA},
    };
    const float col_w = (panel.width - 32.0f - 20.0f) * 0.5f;
    for (int i = 0; i < 8; ++i) {
        const float x = panel.x + 16.0f + (float)(i % 2) * (col_w + 20.0f);
        const float cy = y + (float)(i / 2) * 23.0f;
        char buf[16];
        snprintf(buf, sizeof buf, "%d", cells[i].value);
        const float w = ui_text_right(r, buf, (Vector2){x + col_w, cy}, 60.0f, 16.0f, 12.0f,
                                      cells[i].pal, 0.98f);
        ui_text_left(r, text_get(cells[i].label, r->use_ja), (Vector2){x, cy}, col_w - w - 8.0f,
                     15.0f, 11.0f, PAL_SUMI_HEAVY, 0.94f);
    }
}

typedef struct {
    char text[96];
    PaletteId mark;
    PaletteId pal;
} BuildEntry;

enum { BUILD_ENTRY_CAP = OUGI_COUNT + GAME_MAX_OWNED_RELICS + GAME_MAX_OWNED_UPGRADES };

/* Rarest first, so 奥義 and relics are never the ones hidden behind "+N more". */
static int32_t collect_build(const RenderState *r, const GameState *g, BuildEntry *out)
{
    int32_t n = 0;
    for (int32_t i = 0; i < (int32_t)OUGI_COUNT; ++i) {
        if (game_has_ougi(g, (OugiId)i)) {
            out[n] = (BuildEntry){.mark = PAL_KIN, .pal = PAL_BENGARA};
            snprintf(out[n].text, sizeof out[n].text, "%s",
                     text_get(text_ougi_name((OugiId)i), r->use_ja));
            ++n;
        }
    }
    for (int32_t i = 0; i < g->run.relic_count && i < GAME_MAX_OWNED_RELICS; ++i) {
        out[n] = (BuildEntry){.mark = PAL_KIN, .pal = PAL_SUMI_SCORCH};
        snprintf(out[n].text, sizeof out[n].text, "%s",
                 text_get(text_relic_name(g->run.relics[i]), r->use_ja));
        ++n;
    }
    for (int32_t i = 0; i < g->run.upgrade_count && i < GAME_MAX_OWNED_UPGRADES; ++i) {
        const OwnedUpgrade *ou = &g->run.upgrades[i];
        out[n] =
            (BuildEntry){.mark = pal_axis_color(game_upgrade_axis(ou->id)), .pal = PAL_SUMI_DARK};
        snprintf(out[n].text, sizeof out[n].text, "%s %u",
                 text_get(text_upgrade_name(ou->id), r->use_ja), (unsigned)ou->level);
        ++n;
    }
    return n;
}

static void draw_build_panel(RenderState *r, const GameState *g, Rectangle panel)
{
    ink_fill_panel(r, panel, PAL_PAPER_ACT1, 0.92f, PAL_SUMI_LIGHT, 0.85f, 540u);
    float y = draw_panel_header(r, panel, TEXT_RESULT_FEATS_HDR, panel.y + 10.0f, 541u);
    draw_feats(r, g, panel, y);
    y = draw_panel_header(r, panel, TEXT_RESULT_UPGRADES, y + 98.0f, 542u);

    BuildEntry entries[BUILD_ENTRY_CAP];
    const int32_t n = collect_build(r, g, entries);
    if (n == 0) {
        ui_text_left(r, text_get(TEXT_PAUSE_NONE, r->use_ja), (Vector2){panel.x + 20.0f, y}, 200.0f,
                     16.0f, 13.0f, PAL_SUMI_HEAVY, 0.88f);
        return;
    }
    const int32_t rows = (int32_t)((panel.y + panel.height - 8.0f - y) / 21.0f);
    const int32_t cap = rows * 2;
    const int32_t shown = n > cap ? cap - 1 : n;
    const float col_w = (panel.width - 32.0f) * 0.5f;
    for (int32_t i = 0; i < shown + (n > cap ? 1 : 0); ++i) {
        const float x = panel.x + 16.0f + (float)(i % 2) * col_w;
        const float cy = y + (float)(i / 2) * 21.0f;
        if (i == shown) {
            char buf[32];
            snprintf(buf, sizeof buf, "%s +%d", text_get(TEXT_RESULT_MORE_ITEMS, r->use_ja),
                     n - shown);
            ui_text_left(r, buf, (Vector2){x + 14.0f, cy}, col_w - 20.0f, 15.0f, 11.0f, PAL_SHU,
                         0.96f);
            break;
        }
        ui_rect(r, (Rectangle){x, cy + 2.0f, 5.0f, 14.0f}, pal_color_alpha(entries[i].mark, 0.95f));
        ui_text_left(r, entries[i].text, (Vector2){x + 12.0f, cy}, col_w - 18.0f, 15.0f, 10.0f,
                     entries[i].pal, 0.96f);
    }
}

static void draw_result_button(RenderState *r, Rectangle rect, const char *label, bool focused,
                               PaletteId idle_border, uint32_t seed)
{
    ink_fill_panel(r, rect, focused ? PAL_PAPER_ACT1 : PAL_GOFUN, 0.98f,
                   focused ? PAL_SHU : idle_border, 0.94f, seed);
    if (focused) {
        ink_teardrop(r, (Vector2){rect.x + 22.0f, rect.y + rect.height * 0.5f},
                     (Vector2){1.0f, 0.0f}, 9.0f, 6.0f, pal_color_alpha(PAL_SHU, 0.92f));
    }
    render_draw_text_fit(r, label,
                         (Vector2){rect.x + rect.width * 0.5f + (focused ? 8.0f : 0.0f),
                                   rect.y + rect.height * 0.5f},
                         rect.width - 52.0f, 20.0f, 14.0f, focused ? PAL_SHU : PAL_SUMI_SCORCH,
                         0.98f, false);
}

static void format_retry_label(const RenderState *r, const GameState *g,
                               const MetaSettleBreakdown *st, char *out, size_t cap)
{
    if (g->config.daily) {
        snprintf(out, cap, "%s", text_get(TEXT_RESULT_DAILY_AGAIN, r->use_ja));
    } else if (st->rank_opened > 0) {
        char num[16];
        const char *arg = num;
        snprintf(num, sizeof num, "%d", st->rank_opened);
        text_fill(out, cap, TEXT_RESULT_NEXT_RANK, r->use_ja, &arg, 1);
    } else {
        snprintf(out, cap, "%s", text_get(TEXT_RESULT_RETRY_NOW, r->use_ja));
    }
}

void render_draw_result_ui(RenderState *r, const GameState *g, const UiView *ui)
{
    if (r == NULL || g == NULL ||
        (g->phase != RUN_PHASE_VICTORY && g->phase != RUN_PHASE_GAME_OVER)) {
        return;
    }

    const float open = ink_clampf(r->victory_scroll_t, 0.05f, 1.0f);
    const Vector2 full[4] = {{0.0f, 0.0f},
                             {(float)INK_SCREEN_W, 0.0f},
                             {(float)INK_SCREEN_W, (float)INK_SCREEN_H},
                             {0.0f, (float)INK_SCREEN_H}};
    ink_fill_poly(r, full, 4, pal_color_alpha(pal_paper_for_act(g->run.act_index), 0.78f));

    /* The scroll unrolls from the center and every card is anchored to the fully open sheet,
     * clipped to the visible paper, so content never shifts mid-unfurl. */
    const float scroll_full_w = 1080.0f;
    const float scroll_h = 616.0f;
    const float scroll_y = 52.0f;
    const float scroll_w = scroll_full_w * open;
    const float scroll_x = ((float)INK_SCREEN_W - scroll_w) * 0.5f;
    const Rectangle scroll = {scroll_x, scroll_y, scroll_w, scroll_h};
    const Rectangle sheet = {((float)INK_SCREEN_W - scroll_full_w) * 0.5f, scroll_y, scroll_full_w,
                             scroll_h};
    ink_fill_panel(r, scroll, PAL_GOFUN, 0.97f, PAL_SUMI_DARK, 0.92f, 500u);

    const Rectangle left_rod = {scroll.x - 14.0f, scroll.y - 10.0f, 16.0f, scroll.height + 20.0f};
    const Rectangle right_rod = {scroll.x + scroll.width - 2.0f, scroll.y - 10.0f, 16.0f,
                                 scroll.height + 20.0f};
    ink_fill_panel(r, left_rod, PAL_SUMI_HEAVY, 0.96f, PAL_SUMI_SCORCH, 0.92f, 501u);
    ink_fill_panel(r, right_rod, PAL_SUMI_HEAVY, 0.96f, PAL_SUMI_SCORCH, 0.92f, 502u);

    if (open < 0.75f) {
        return;
    }
    render_reset_blend(r);
    render_begin_scissor(r, scroll);

    const bool win = (g->phase == RUN_PHASE_VICTORY);
    const float cx = (float)INK_SCREEN_W * 0.5f;

    /* Header: Brush title, Stage Reached pill, top-right Hanko seal */
    render_draw_text_centered(
        r, text_get(win ? TEXT_RESULT_VICTORY : TEXT_RESULT_DEFEAT, r->use_ja),
        (Vector2){cx, 90.0f}, 40.0f, win ? PAL_SUMI_SCORCH : PAL_BENGARA, 0.98f, true);

    char stage_buf[128];
    format_stage_reached(r, g, stage_buf, sizeof stage_buf);
    const float pill_w =
        ink_clampf(render_measure_text(r, stage_buf, 16.0f, false).x + 44.0f, 260.0f, 680.0f);
    const Rectangle stage_pill = {cx - pill_w * 0.5f, 114.0f, pill_w, 28.0f};
    ink_fill_panel(r, stage_pill, PAL_PAPER_ACT1, 0.96f, PAL_SUMI_DARK, 0.86f, 505u);
    render_draw_text_fit(r, stage_buf, (Vector2){cx, stage_pill.y + stage_pill.height * 0.5f},
                         stage_pill.width - 24.0f, 16.0f, 12.0f, PAL_SUMI_SCORCH, 0.97f, false);

    seal_stamp(r, win ? TEXT_SEAL_SLAY : TEXT_SEAL_PURIFY,
               (Vector2){sheet.x + sheet.width - 66.0f, 100.0f}, 54.0f, SEAL_HAKUBUN, open);

    if (g->config.daily || g->config.rank > 0) {
        char tag[64];
        if (g->config.daily) {
            snprintf(tag, sizeof tag, "%s", text_get(TEXT_LOBBY_DAILY, r->use_ja));
        } else {
            snprintf(tag, sizeof tag, "%s %d", text_get(TEXT_RANK_LABEL, r->use_ja),
                     g->config.rank);
        }
        ui_tag(r, tag, (Vector2){sheet.x + 36.0f, 100.0f}, 32.0f, PAL_BENGARA, PAL_GOFUN, 506u);
    }

    /* Row 1: 4 Hero KPI Cards */
    const bool has_breakdown = (ui != NULL && (ui->settled || ui->settle_preview));
    const MetaSettleBreakdown st = has_breakdown ? ui->settle : (MetaSettleBreakdown){0};
    draw_kpi_row(r, g, ui, &st, has_breakdown);

    const MetaState fallback = {0};
    const MetaState *after = ui != NULL ? &ui->result_meta : &fallback;
    const Rectangle goals_panel = {136.0f, 240.0f, 360.0f, 298.0f};
    ink_fill_panel(r, goals_panel, PAL_PAPER_ACT1, 0.92f, PAL_BENGARA, 0.85f, 520u);
    draw_nearest_goals(r, goals_panel, after,
                       draw_earned_goals(r, goals_panel, st.goals_earned, goals_panel.y + 10.0f));
    draw_ledger(r, (Rectangle){508.0f, 240.0f, 280.0f, 298.0f}, &st, after);
    draw_build_panel(r, g, (Rectangle){800.0f, 240.0f, 344.0f, 298.0f});

    char seed_buf[64];
    snprintf(seed_buf, sizeof seed_buf, "%s: 0x%016" PRIx64, text_get(TEXT_RESULT_SEED, r->use_ja),
             g->config.seed);
    render_draw_text(r, seed_buf, (Vector2){136.0f, 549.0f}, 14.0f, PAL_SUMI_HEAVY, 0.90f, false);
    if (st.rank_opened > 0) {
        char num[16];
        char opened[128];
        const char *args[2] = {num, text_get(text_rank_name(st.rank_opened), r->use_ja)};
        snprintf(num, sizeof num, "%d", st.rank_opened);
        text_fill(opened, sizeof opened, TEXT_RESULT_RANK_OPENED, r->use_ja, args, 2);
        const float tag_w = ui_tag_width(r, opened, 30.0f);
        ui_tag(r, opened, (Vector2){1144.0f - tag_w, 557.0f}, 30.0f, PAL_KIN, PAL_KIN_HOT, 545u);
    } else {
        const TextId lore = win ? TEXT_RESULT_LORE_VICTORY
                                : ((g->run.endless_loop > 0 || g->run.endless_acts_cleared > 0)
                                       ? TEXT_RESULT_LORE_ENDLESS
                                       : TEXT_RESULT_LORE_DEFEAT);
        ui_text_right(r, text_get(lore, r->use_ja), (Vector2){1144.0f, 549.0f}, 700.0f, 15.0f,
                      11.0f, PAL_BENGARA, 0.92f);
    }

    const bool show_endless = render_result_offers_endless(g);
    ResultLayout layout;
    render_result_layout(show_endless, &layout);
    int32_t hov = UI_HOVER_NONE;
    if (ui != NULL) {
        hov = ui->hover_choice >= 0 ? ui->hover_choice : ui->result_cursor;
    }
    if (!layout.has_endless && hov == 2) {
        hov = 0;
    }

    if (layout.has_endless) {
        draw_result_button(r, layout.endless_rect, text_get(TEXT_RESULT_ENDLESS, r->use_ja),
                           hov == 2, PAL_BENGARA, 570u);
    }
    draw_result_button(r, layout.lobby_rect, text_get(TEXT_RESULT_TO_LOBBY, r->use_ja), hov == 0,
                       PAL_SUMI_DARK, 571u);
    char retry[64];
    format_retry_label(r, g, &st, retry, sizeof retry);
    draw_result_button(r, layout.retry_rect, retry, hov == 1, PAL_BENGARA, 572u);

    render_reset_blend(r);
    EndScissorMode();
}
