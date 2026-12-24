#include "ui_kit.h"

#include "core.h"

#include <stdio.h>
#include <string.h>

void render_goals_layout(GoalsLayout *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof *out);
    const float w = 278.0f;
    const float gap = 16.0f;
    const float x0 = 60.0f;
    const float y0 = 112.0f;
    const float cell_h = 62.0f;
    const float cell_step = 67.0f;
    for (int c = 0; c < META_GOAL_CAT_COUNT; ++c) {
        out->columns[c] = (Rectangle){x0 + (float)c * (w + gap), y0, w, 450.0f};
        for (int row = 0; row < META_GOALS_PER_CATEGORY; ++row) {
            out->cells[c * META_GOALS_PER_CATEGORY + row] = (Rectangle){
                out->columns[c].x + 10.0f, y0 + 42.0f + (float)row * cell_step, w - 20.0f, cell_h};
        }
    }
    out->detail_rect = (Rectangle){x0, 574.0f, 4.0f * w + 3.0f * gap, 54.0f};
    out->back_rect = (Rectangle){((float)INK_SCREEN_W - 240.0f) * 0.5f, 642.0f, 240.0f, 46.0f};
}

static void draw_goal_cell(RenderState *r, const MetaState *m, MetaGoalId id, Rectangle rc,
                           bool focused)
{
    const bool done = meta_goal_is_done(m, id);
    const int32_t have = meta_goal_progress(m, id);
    const int32_t target = meta_goal_target(id);
    ink_fill_panel(r, rc, done ? PAL_PAPER_ACT2 : PAL_GOFUN, 0.96f,
                   focused ? PAL_SHU : (done ? PAL_KIN : PAL_SUMI_LIGHT), 0.90f,
                   1600u + (uint32_t)id);

    const float tx = rc.x + 12.0f;
    const float right = rc.x + rc.width - 12.0f;
    const float reserve = 58.0f;
    ui_text_left(r, text_get(text_goal_name(id), r->use_ja), (Vector2){tx, rc.y + 7.0f},
                 rc.width - 24.0f - reserve, 18.0f, 13.0f, done ? PAL_BENGARA : PAL_SUMI_SCORCH,
                 0.98f);
    char buf[32];
    if (done) {
        /* A page of stamps would break the two-seal rule, so finished goals carry a word. */
        ui_text_right(r, text_get(TEXT_GOALS_DONE, r->use_ja), (Vector2){right, rc.y + 8.0f}, 54.0f,
                      16.0f, 12.0f, PAL_SHU, 0.96f);
    } else {
        snprintf(buf, sizeof buf, "+%d", meta_goal_reward(id));
        const float w = ui_text_right(r, buf, (Vector2){right, rc.y + 8.0f}, 44.0f, 16.0f, 12.0f,
                                      PAL_BENGARA, 0.96f);
        ui_crystal(r, (Vector2){right - w - 10.0f, rc.y + 16.0f}, 7.0f);
    }
    ui_text_left(r, text_get(text_goal_desc(id), r->use_ja), (Vector2){tx, rc.y + 28.0f},
                 rc.width - 24.0f, 15.0f, 11.0f, PAL_SUMI_HEAVY, done ? 0.80f : 0.95f);
    if (!done) {
        snprintf(buf, sizeof buf, "%d/%d", have, target);
        const float w = render_measure_number_fixed(r, buf, 13.0f);
        render_draw_number_fixed(r, buf, (Vector2){right - w, rc.y + 46.0f}, 13.0f, PAL_SUMI_HEAVY,
                                 0.92f);
        ui_progress(r, (Rectangle){tx, rc.y + 50.0f, right - w - 8.0f - tx, 6.0f},
                    target > 0 ? (float)have / (float)target : 0.0f,
                    have * 2 >= target ? PAL_KIN : PAL_SUMI_HEAVY);
    }
}

static void append_name(const RenderState *r, char *buf, size_t cap, const char *name, bool *first)
{
    const size_t n = strlen(buf);
    if (n + 1 < cap) {
        snprintf(buf + n, cap - n, "%s%s", *first ? "" : text_get(TEXT_LIST_SEPARATOR, r->use_ja),
                 name);
        *first = false;
    }
}

/* Names what a discovery goal still waits for, so the player knows what to look out for. */
static bool format_missing(const RenderState *r, const MetaState *m, MetaGoalId id, char *buf,
                           size_t cap)
{
    bool first = true;
    if (id == META_GOAL_YOKAI_SOME || id == META_GOAL_YOKAI_ALL) {
        snprintf(buf, cap, "%s", text_get(TEXT_GOALS_MISSING_YOKAI, r->use_ja));
        const uint32_t missing = meta_missing_yokai_mask(m);
        for (int i = 0; i < ENEMY_DEF_COUNT; ++i) {
            if ((missing & (UINT32_C(1) << (unsigned)i)) != 0u) {
                append_name(r, buf, cap, text_get(text_enemy_name((EnemyDefId)i), r->use_ja),
                            &first);
            }
        }
    } else if (id == META_GOAL_OUGI_FIRST || id == META_GOAL_OUGI_ALL) {
        snprintf(buf, cap, "%s", text_get(TEXT_GOALS_MISSING_OUGI, r->use_ja));
        for (int i = 0; i < OUGI_COUNT; ++i) {
            if ((m->ougi_mask & (UINT32_C(1) << (unsigned)i)) == 0u) {
                append_name(r, buf, cap, text_get(text_ougi_name((OugiId)i), r->use_ja), &first);
            }
        }
    } else if (id == META_GOAL_OMEN_ALL) {
        snprintf(buf, cap, "%s", text_get(TEXT_GOALS_MISSING_OMEN, r->use_ja));
        for (int i = (int)OMEN_CALM + 1; i < OMEN_COUNT; ++i) {
            if ((m->omen_mask & (UINT32_C(1) << (unsigned)i)) == 0u) {
                append_name(r, buf, cap, text_get(text_omen_name((OmenId)i), r->use_ja), &first);
            }
        }
    }
    return !first;
}

static void draw_goal_detail(RenderState *r, const MetaState *m, MetaGoalId id, Rectangle rc)
{
    ink_fill_panel(r, rc, PAL_GOFUN, 0.95f, PAL_SUMI_DARK, 0.88f, 1630u);
    const Vector2 c = ui_center(rc);
    char buf[512];
    char missing[384];
    snprintf(buf, sizeof buf, "%s - %s", text_get(text_goal_name(id), r->use_ja),
             text_get(text_goal_desc(id), r->use_ja));
    if (!meta_goal_is_done(m, id) && format_missing(r, m, id, missing, sizeof missing)) {
        render_draw_text_fit(r, buf, (Vector2){c.x, rc.y + 17.0f}, rc.width - 40.0f, 18.0f, 13.0f,
                             PAL_SUMI_SCORCH, 0.98f, false);
        render_draw_text_fit(r, missing, (Vector2){c.x, rc.y + 38.0f}, rc.width - 40.0f, 16.0f,
                             11.0f, PAL_BENGARA, 0.95f, false);
    } else {
        render_draw_text_fit(r, buf, c, rc.width - 40.0f, 20.0f, 13.0f, PAL_SUMI_SCORCH, 0.98f,
                             false);
    }
}

void render_draw_goals_ui(RenderState *r, const GameState *g, const UiView *ui)
{
    if (r == NULL || g == NULL || ui == NULL) {
        return;
    }
    const MetaState *m = &ui->meta_view;
    const float cx = (float)INK_SCREEN_W * 0.5f;
    ui_veil(r, PAL_PAPER_ACT1, 0.72f);
    render_draw_text_centered(r, text_get(TEXT_GOALS_TITLE, r->use_ja), (Vector2){cx, 48.0f}, 42.0f,
                              PAL_SUMI_SCORCH, 0.98f, true);
    render_draw_text_centered(r, text_get(TEXT_GOALS_HINT, r->use_ja), (Vector2){cx, 88.0f}, 18.0f,
                              PAL_SUMI_HEAVY, 0.90f, false);

    char done_s[8];
    char all_s[8];
    char buf[64];
    snprintf(done_s, sizeof done_s, "%d", meta_goals_done_count(m));
    snprintf(all_s, sizeof all_s, "%d", META_GOAL_COUNT);
    const char *args[2] = {done_s, all_s};
    text_fill(buf, sizeof buf, TEXT_GOALS_COUNT, r->use_ja, args, 2);
    const float tag_h = 34.0f;
    ui_tag(r, buf, (Vector2){1220.0f - ui_tag_width(r, buf, tag_h), 48.0f}, tag_h, PAL_KIN,
           PAL_KIN_HOT, 1631u);

    GoalsLayout layout;
    render_goals_layout(&layout);
    const int32_t focus = ui->hover_choice >= 0 && ui->hover_choice <= META_GOAL_COUNT
                              ? ui->hover_choice
                              : ui->goals_cursor;
    for (int c = 0; c < META_GOAL_CAT_COUNT; ++c) {
        const Rectangle col = layout.columns[c];
        ink_fill_panel(r, col, PAL_PAPER_ACT1, 0.86f, PAL_SUMI_DARK, 0.86f, 1635u + (uint32_t)c);
        render_draw_text_fit(r, text_get(text_goal_category((MetaGoalCategory)c), r->use_ja),
                             (Vector2){col.x + col.width * 0.5f, col.y + 21.0f}, col.width - 24.0f,
                             21.0f, 15.0f, PAL_SUMI_SCORCH, 0.98f, false);
    }
    for (int i = 0; i < META_GOAL_COUNT; ++i) {
        draw_goal_cell(r, m, (MetaGoalId)i, layout.cells[i], focus == i);
    }
    const MetaGoalId shown =
        focus >= 0 && focus < META_GOAL_COUNT ? (MetaGoalId)focus : META_GOAL_FIRST_RUN;
    draw_goal_detail(r, m, shown, layout.detail_rect);
    ui_button(r, layout.back_rect, text_get(TEXT_BOKUAN_BACK, r->use_ja), focus == META_GOAL_COUNT,
              PAL_SUMI_DARK, 1640u);
}
