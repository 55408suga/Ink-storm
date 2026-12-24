#include "roguelike/rewards.h"
#include "ui_kit.h"

#include "core.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

void render_reward_layout(const GameState *g, RewardLayout *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof *out);
    if (g == NULL) {
        return;
    }

    const RewardOffer *rw = &g->run.reward;
    int32_t count = rw->choice_count;
    if (count < 0) {
        count = 0;
    }
    if (count > GAME_MAX_REWARD_CHOICES) {
        count = GAME_MAX_REWARD_CHOICES;
    }
    if (rw->kind == REWARD_KIND_FALLBACK) {
        count = 0;
    }

    const float card_w = 276.0f;
    const float card_h = 356.0f;
    const float gap = 32.0f;
    const float total_w = count > 0 ? ((float)count * card_w + (float)(count - 1) * gap) : 0.0f;
    const float start_x = ((float)INK_SCREEN_W - total_w) * 0.5f;
    const float card_y = 156.0f;

    out->card_count = count;
    for (int32_t i = 0; i < count; ++i) {
        out->cards[i] = (Rectangle){start_x + (float)i * (card_w + gap), card_y, card_w, card_h};
    }

    if (rw->kind == REWARD_KIND_FALLBACK) {
        out->has_repair = true;
        out->has_reroll = false;
        if (rw->crystal_reward > 0) {
            out->has_crystal = true;
            const float cw = 320.0f;
            const float ch = 286.0f;
            const float cgap = 48.0f;
            const float cx = (float)INK_SCREEN_W * 0.5f;
            out->repair_rect = (Rectangle){cx - cw - cgap * 0.5f, 196.0f, cw, ch};
            out->crystal_rect = (Rectangle){cx + cgap * 0.5f, 196.0f, cw, ch};
        } else {
            out->has_crystal = false;
            out->repair_rect =
                (Rectangle){((float)INK_SCREEN_W - 280.0f) * 0.5f, 270.0f, 280.0f, 112.0f};
        }
    } else if (rw->kind == REWARD_KIND_OMEN) {
        out->has_repair = false;
        out->has_crystal = false;
        out->has_reroll = false;
    } else if (rw->kind == REWARD_KIND_RELIC) {
        out->has_repair = false;
        out->has_crystal = false;
        out->has_reroll = true;
        out->reroll_rect =
            (Rectangle){((float)INK_SCREEN_W - 236.0f) * 0.5f, 548.0f, 236.0f, 68.0f};
    } else {
        out->has_repair = true;
        out->has_crystal = false;
        out->has_reroll = true;
        out->reroll_rect = (Rectangle){(float)INK_SCREEN_W * 0.5f - 260.0f, 548.0f, 236.0f, 68.0f};
        out->repair_rect = (Rectangle){(float)INK_SCREEN_W * 0.5f + 24.0f, 548.0f, 236.0f, 68.0f};
    }
}

static void draw_axis_emblem(RenderState *r, Vector2 center, UpgradeAxis axis)
{
    const PaletteId pal = pal_axis_color(axis);
    ink_wash(r, center, 22.0f, 22.0f, 0.2f, (InkTone){.color = pal, .alpha = 0.26f}, 2,
             410u + (uint32_t)axis);
    if (axis == AXIS_GALE) {
        ink_arc_stroke(r, center, 13.0f, 0.2f, 5.4f,
                       (BrushProfile){.w_max = 3.2f,
                                      .w_min_ratio = 0.3f,
                                      .entry = 0.15f,
                                      .exit = 0.35f,
                                      .dry = 0.2f,
                                      .seed = 415u},
                       (InkTone){.color = pal, .alpha = 0.90f});
    } else {
        ink_teardrop(r, center, (Vector2){0.0f, -1.0f}, 14.0f, 11.0f, pal_color_alpha(pal, 0.92f));
    }
}

static void draw_relic_emblem(RenderState *r, Vector2 c, RelicId rid)
{
    ink_wash(r, c, 34.0f, 28.0f, 0.12f, (InkTone){.color = PAL_SUMI_CLEAR, .alpha = 0.42f}, 2,
             420u + (uint32_t)rid);
    switch (rid) {
    case RELIC_VERMILION_INKSTONE: {
        const Vector2 stone[4] = {{c.x - 18.0f, c.y - 12.0f},
                                  {c.x + 18.0f, c.y - 10.0f},
                                  {c.x + 15.0f, c.y + 14.0f},
                                  {c.x - 16.0f, c.y + 12.0f}};
        ink_outline(r, stone, 4, true, 3.2f, (Vector2){0.7f, 0.7f}, 430u);
        ink_wash(r, c, 10.0f, 7.0f, 0.0f, (InkTone){.color = PAL_SHU, .alpha = 0.85f}, 1, 431u);
        break;
    }
    case RELIC_THUNDER_DRUM:
        ink_arc_stroke(r, c, 16.0f, 0.0f, 6.2f,
                       (BrushProfile){.w_max = 3.6f,
                                      .w_min_ratio = 0.3f,
                                      .entry = 0.1f,
                                      .exit = 0.2f,
                                      .dry = 0.1f,
                                      .seed = 432u},
                       (InkTone){.color = PAL_AO, .alpha = 0.92f});
        ink_teardrop(r, c, (Vector2){0.0f, -1.0f}, 9.0f, 7.0f, pal_color_alpha(PAL_AO_HOT, 0.92f));
        break;
    case RELIC_TENGU_FAN:
        for (int k = -1; k <= 1; ++k) {
            const float a = -1.57f + (float)k * 0.48f;
            const Vector2 f[2] = {{c.x, c.y + 14.0f},
                                  {c.x + cosf(a) * 24.0f, c.y + 14.0f + sinf(a) * 24.0f}};
            ink_stroke(r, f, 2,
                       (BrushProfile){.w_max = 4.5f,
                                      .w_min_ratio = 0.25f,
                                      .entry = 0.1f,
                                      .exit = 0.45f,
                                      .dry = 0.2f,
                                      .seed = 433u + (uint32_t)(k + 1)},
                       (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.90f}, 1.0f);
        }
        break;
    case RELIC_PACT_OF_FIRE:
        ink_teardrop(r, c, (Vector2){0.0f, -1.0f}, 18.0f, 13.0f, pal_color_alpha(PAL_SHU, 0.92f));
        ink_teardrop(r, (Vector2){c.x, c.y + 2.0f}, (Vector2){0.0f, -1.0f}, 10.0f, 7.0f,
                     pal_color_alpha(PAL_SHU_HOT, 0.95f));
        break;
    case RELIC_SEAL_OF_TRINITY:
        /* Three-element crest ringed by gold arc */
        ink_arc_stroke(r, c, 19.0f, 0.15f, 5.75f,
                       (BrushProfile){.w_max = 3.2f,
                                      .w_min_ratio = 0.28f,
                                      .entry = 0.12f,
                                      .exit = 0.30f,
                                      .dry = 0.20f,
                                      .seed = 437u},
                       (InkTone){.color = PAL_KIN, .alpha = 0.94f});
        ink_teardrop(r, (Vector2){c.x, c.y - 8.5f}, (Vector2){0.0f, -1.0f}, 8.5f, 6.2f,
                     pal_color_alpha(PAL_SHU, 0.95f));
        ink_teardrop(r, (Vector2){c.x - 8.5f, c.y + 6.5f}, (Vector2){-0.7f, 0.7f}, 8.5f, 6.2f,
                     pal_color_alpha(PAL_AO, 0.95f));
        ink_teardrop(r, (Vector2){c.x + 8.5f, c.y + 6.5f}, (Vector2){0.7f, 0.7f}, 8.5f, 6.2f,
                     pal_color_alpha(PAL_SUMI_SCORCH, 0.95f));
        break;
    case RELIC_INKSTORM_SECRET:
        /* Deep swirling ink enso + gold core flick */
        ink_arc_stroke(r, c, 18.0f, 0.2f, 5.4f,
                       (BrushProfile){.w_max = 5.2f,
                                      .w_min_ratio = 0.22f,
                                      .entry = 0.14f,
                                      .exit = 0.35f,
                                      .dry = 0.35f,
                                      .seed = 438u},
                       (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.96f});
        ink_arc_stroke(r, c, 10.5f, 1.4f, 6.1f,
                       (BrushProfile){.w_max = 3.4f,
                                      .w_min_ratio = 0.25f,
                                      .entry = 0.12f,
                                      .exit = 0.35f,
                                      .dry = 0.20f,
                                      .seed = 439u},
                       (InkTone){.color = PAL_KIN, .alpha = 0.95f});
        break;
    case RELIC_THUNDERFIRE_GEM: {
        /* Crimson-and-azure dual orb with lightning crack */
        ink_teardrop(r, (Vector2){c.x - 4.0f, c.y}, (Vector2){-0.2f, -1.0f}, 16.0f, 11.0f,
                     pal_color_alpha(PAL_SHU, 0.92f));
        ink_teardrop(r, (Vector2){c.x + 5.0f, c.y + 1.0f}, (Vector2){0.2f, -1.0f}, 15.0f, 10.5f,
                     pal_color_alpha(PAL_AO, 0.92f));
        const Vector2 zap[4] = {{c.x - 2.0f, c.y - 12.0f},
                                {c.x + 3.0f, c.y - 2.0f},
                                {c.x - 3.0f, c.y + 3.0f},
                                {c.x + 2.0f, c.y + 12.0f}};
        ink_stroke(r, zap, 4,
                   (BrushProfile){.w_max = 2.8f,
                                  .w_min_ratio = 0.32f,
                                  .entry = 0.10f,
                                  .exit = 0.25f,
                                  .dry = 0.0f,
                                  .seed = 441u},
                   (InkTone){.color = PAL_KIN_HOT, .alpha = 0.96f}, 1.0f);
        break;
    }
    case RELIC_ONI_TILE: {
        /* Stout horned roof tile silhouette */
        const Vector2 tile[6] = {
            {c.x - 16.0f, c.y - 10.0f}, {c.x, c.y - 15.0f}, {c.x + 16.0f, c.y - 10.0f},
            {c.x + 18.0f, c.y + 12.0f}, {c.x, c.y + 15.0f}, {c.x - 18.0f, c.y + 12.0f},
        };
        ink_fill_poly(r, tile, 6, pal_color_alpha(PAL_SUMI_HEAVY, 0.85f));
        ink_outline(r, tile, 6, true, 3.6f, (Vector2){0.7f, 0.7f}, 442u);
        const Vector2 lh[2] = {{c.x - 10.0f, c.y - 11.0f}, {c.x - 16.0f, c.y - 22.0f}};
        const Vector2 rh[2] = {{c.x + 10.0f, c.y - 11.0f}, {c.x + 16.0f, c.y - 22.0f}};
        const BrushProfile hp = {.w_max = 3.4f,
                                 .w_min_ratio = 0.22f,
                                 .entry = 0.12f,
                                 .exit = 0.55f,
                                 .dry = 0.15f,
                                 .seed = 443u};
        ink_stroke(r, lh, 2, hp, (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.96f}, 1.0f);
        ink_stroke(r, rh, 2, hp, (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.96f}, 1.0f);
        ink_teardrop(r, (Vector2){c.x - 6.0f, c.y - 1.0f}, (Vector2){1.0f, 0.0f}, 5.5f, 3.5f,
                     pal_color_alpha(PAL_GOFUN, 0.95f));
        ink_teardrop(r, (Vector2){c.x + 6.0f, c.y - 1.0f}, (Vector2){-1.0f, 0.0f}, 5.5f, 3.5f,
                     pal_color_alpha(PAL_GOFUN, 0.95f));
        break;
    }
    case RELIC_ENDLESS_BRUSH: {
        /* Continuous figure-eight calligraphic brush ribbon */
        const Vector2 loop[9] = {
            {c.x, c.y}, {c.x - 11.0f, c.y - 11.0f}, {c.x - 20.0f, c.y}, {c.x - 11.0f, c.y + 11.0f},
            {c.x, c.y}, {c.x + 11.0f, c.y - 11.0f}, {c.x + 20.0f, c.y}, {c.x + 11.0f, c.y + 11.0f},
            {c.x, c.y},
        };
        ink_stroke(r, loop, 9,
                   (BrushProfile){.w_max = 4.2f,
                                  .w_min_ratio = 0.24f,
                                  .entry = 0.12f,
                                  .exit = 0.30f,
                                  .dry = 0.30f,
                                  .seed = 444u},
                   (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.95f}, 1.0f);
        ink_teardrop(r, (Vector2){c.x + 16.0f, c.y - 2.0f}, (Vector2){0.5f, -0.8f}, 7.0f, 4.5f,
                     pal_color_alpha(PAL_KIN, 0.94f));
        break;
    }
    case RELIC_NIGHT_PARADE_SCROLL: {
        /* Unfurled painted scroll with twin rollers and vermilion seal */
        const Rectangle sc = {c.x - 18.0f, c.y - 11.0f, 36.0f, 22.0f};
        ink_fill_panel(r, sc, PAL_PAPER_ACT1, 0.95f, PAL_SUMI_DARK, 0.92f, 448u);
        const Vector2 lrod[2] = {{c.x - 19.0f, c.y - 14.0f}, {c.x - 19.0f, c.y + 14.0f}};
        const Vector2 rrod[2] = {{c.x + 19.0f, c.y - 14.0f}, {c.x + 19.0f, c.y + 14.0f}};
        const BrushProfile rp = {.w_max = 4.4f,
                                 .w_min_ratio = 0.40f,
                                 .entry = 0.10f,
                                 .exit = 0.10f,
                                 .dry = 0.10f,
                                 .seed = 449u};
        ink_stroke(r, lrod, 2, rp, (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.96f}, 1.0f);
        ink_stroke(r, rrod, 2, rp, (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.96f}, 1.0f);
        ink_teardrop(r, (Vector2){c.x + 7.0f, c.y + 2.0f}, (Vector2){0.0f, -1.0f}, 6.5f, 5.5f,
                     pal_color_alpha(PAL_SHU, 0.94f));
        break;
    }
    default:
        ink_arc_stroke(r, c, 15.0f, 0.3f, 5.5f,
                       (BrushProfile){.w_max = 3.8f,
                                      .w_min_ratio = 0.28f,
                                      .entry = 0.15f,
                                      .exit = 0.35f,
                                      .dry = 0.25f,
                                      .seed = 435u + (uint32_t)rid},
                       (InkTone){.color = PAL_KIN, .alpha = 0.92f});
        ink_wash(r, c, 9.0f, 9.0f, 0.0f, (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.65f}, 1,
                 436u + (uint32_t)rid);
        break;
    }
}

static void draw_mini_shrine_icon(RenderState *r, Vector2 c, bool enabled)
{
    const PaletteId ink = enabled ? PAL_SUMI_DARK : PAL_SUMI_LIGHT;
    const Vector2 roof[3] = {
        {c.x - 16.0f, c.y - 3.0f}, {c.x, c.y - 13.0f}, {c.x + 16.0f, c.y - 3.0f}};
    ink_stroke(r, roof, 3,
               (BrushProfile){.w_max = 3.6f,
                              .w_min_ratio = 0.3f,
                              .entry = 0.15f,
                              .exit = 0.2f,
                              .dry = 0.15f,
                              .seed = 440u},
               (InkTone){.color = ink, .alpha = 0.95f}, 1.0f);
    ink_teardrop(r, (Vector2){c.x, c.y + 4.0f}, (Vector2){0.0f, -1.0f}, 7.0f, 4.5f,
                 pal_color_alpha(enabled ? PAL_SHU : PAL_SUMI_CLEAR, 0.92f));
}

static void draw_crystal_emblem(RenderState *r, Vector2 c)
{
    ink_wash(r, c, 32.0f, 26.0f, 0.12f, (InkTone){.color = PAL_KIN, .alpha = 0.28f}, 2, 490u);
    const Vector2 gem[5] = {
        {c.x, c.y - 22.0f},         {c.x + 15.0f, c.y - 4.0f}, {c.x + 10.0f, c.y + 18.0f},
        {c.x - 11.0f, c.y + 17.0f}, {c.x - 15.0f, c.y - 5.0f},
    };
    ink_fill_poly(r, gem, 5, pal_color_alpha(PAL_SUMI_SCORCH, 0.92f));
    ink_outline_tone(r, gem, 5, true, 3.2f, (Vector2){0.7f, 0.7f},
                     (InkTone){.color = PAL_KIN, .alpha = 0.96f}, 491u);
    ink_teardrop(r, (Vector2){c.x - 4.0f, c.y - 6.0f}, (Vector2){0.6f, -0.8f}, 8.5f, 5.0f,
                 pal_color_alpha(PAL_KIN_HOT, 0.96f));
}

typedef struct {
    int32_t index;
    Rectangle vis; /* the part of the card painted so far */
    float text_a;
    bool hover;
} CardPose;

static void draw_card_highlight(RenderState *r, const CardPose *pose, PaletteId border)
{
    if (!pose->hover || pose->vis.height <= 16.0f) {
        return;
    }
    const Rectangle hi = {pose->vis.x + 5.0f, pose->vis.y + 5.0f, pose->vis.width - 10.0f,
                          pose->vis.height - 10.0f};
    ink_fill_panel(r, hi, PAL_PAPER_ACT1, 0.22f, border, 0.55f, 455u + (uint32_t)pose->index);
}

static void draw_card_rule(RenderState *r, const CardPose *pose, float dy, PaletteId pal)
{
    ui_rule(r, pose->vis.x + 28.0f, pose->vis.x + pose->vis.width - 28.0f, pose->vis.y + dy, pal,
            0.72f * pose->text_a, 460u + (uint32_t)pose->index);
}

static void draw_relic_card(RenderState *r, RelicId rid, const CardPose *pose)
{
    const Rectangle vis = pose->vis;
    const float text_a = pose->text_a;
    const float cx = vis.x + vis.width * 0.5f;
    draw_relic_emblem(r, (Vector2){cx, vis.y + 62.0f + (pose->hover ? -3.0f : 0.0f)}, rid);

    char hdr[32];
    snprintf(hdr, sizeof hdr, "[%d]", pose->index + 1);
    render_draw_text_centered(r, hdr, (Vector2){cx, vis.y + 108.0f}, 18.0f, PAL_BENGARA,
                              0.94f * text_a, false);
    render_draw_text_fit(r, text_get(text_relic_name(rid), r->use_ja),
                         (Vector2){cx, vis.y + 146.0f}, vis.width - 32.0f, 26.0f, 18.0f,
                         PAL_SUMI_SCORCH, 0.98f * text_a, false);
    draw_card_rule(r, pose, 180.0f, PAL_KIN);
    render_draw_text_wrapped(r, text_get(text_relic_effect(rid), r->use_ja),
                             (Rectangle){vis.x + 18.0f, vis.y + 192.0f, vis.width - 36.0f, 64.0f},
                             18.0f, 13.0f, PAL_SUMI_DARK, 0.94f * text_a, false, true);
    const TextId tr_id = text_relic_tradeoff(rid);
    if (tr_id != TEXT_NONE) {
        char tr_buf[160];
        snprintf(tr_buf, sizeof tr_buf, "%s%s", text_get(TEXT_REWARD_TRADEOFF, r->use_ja),
                 text_get(tr_id, r->use_ja));
        render_draw_text_wrapped(
            r, tr_buf, (Rectangle){vis.x + 18.0f, vis.y + 260.0f, vis.width - 36.0f, 52.0f}, 18.0f,
            13.0f, PAL_SHU, 0.96f * text_a, false, true);
    }
}

typedef enum { RECIPE_NONE = 0, RECIPE_SEED, RECIPE_NEEDS, RECIPE_OPENS } RecipeStep;

typedef struct {
    RecipeStep step;
    char art[96];
    char need[160];
} RecipeNote;

/* How far taking this card would bring the 奥義 it belongs to. */
static RecipeNote recipe_note(const RenderState *r, const GameState *g, UpgradeId uid,
                              uint8_t next_lv)
{
    RecipeNote note = {.step = RECIPE_NONE};
    UpgradeId partner = UPG_COUNT;
    const OugiId ougi = game_upgrade_ougi(uid, &partner);
    if (ougi == OUGI_COUNT || game_has_ougi(g, ougi) || game_ougi_ready(g, ougi)) {
        return note;
    }
    const uint8_t have = game_upgrade_level(g, partner);
    const bool this_done = next_lv >= GAME_OUGI_RECIPE_LEVEL;
    const bool partner_done = have >= GAME_OUGI_RECIPE_LEVEL;
    const char *art = text_get(text_ougi_name(ougi), r->use_ja);
    const char *partner_name = text_get(text_upgrade_name(partner), r->use_ja);
    if (this_done && partner_done) {
        note.step = RECIPE_OPENS;
        text_fill(note.art, sizeof note.art, TEXT_REWARD_OUGI_OPENS, r->use_ja, &art, 1);
        return note;
    }
    if (!this_done && have == 0) {
        note.step = RECIPE_SEED;
        text_fill(note.art, sizeof note.art, TEXT_REWARD_OUGI_SEED, r->use_ja, &art, 1);
        text_fill(note.need, sizeof note.need, TEXT_REWARD_OUGI_PAIR, r->use_ja, &partner_name, 1);
        return note;
    }
    char list[128];
    const char *arg = list;
    const char *this_name = text_get(TEXT_REWARD_THIS_CARD, r->use_ja);
    snprintf(list, sizeof list, "%s%s%s %s%d", partner_done ? "" : partner_name,
             partner_done || this_done ? "" : text_get(TEXT_LIST_SEPARATOR, r->use_ja),
             this_done ? "" : this_name, text_get(TEXT_REWARD_LV, r->use_ja),
             GAME_OUGI_RECIPE_LEVEL);
    note.step = RECIPE_NEEDS;
    text_fill(note.art, sizeof note.art, TEXT_REWARD_OUGI_TOWARD, r->use_ja, &art, 1);
    text_fill(note.need, sizeof note.need, TEXT_REWARD_OUGI_LEFT, r->use_ja, &arg, 1);
    return note;
}

static void draw_recipe_strip(RenderState *r, const GameState *g, UpgradeId uid, uint8_t next_lv,
                              const CardPose *pose)
{
    const RecipeNote note = recipe_note(r, g, uid, next_lv);
    if (note.step == RECIPE_NONE) {
        return;
    }
    const Rectangle rc = {pose->vis.x + 14.0f, pose->vis.y + 294.0f, pose->vis.width - 28.0f,
                          50.0f};
    const Vector2 c = ui_center(rc);
    const float w = rc.width - 18.0f;
    const float a = pose->text_a;
    if (note.step == RECIPE_OPENS) {
        ink_fill_panel(r, rc, PAL_SUMI_SCORCH, 0.96f * a, PAL_KIN, 0.95f * a, 465u + (uint32_t)uid);
        render_draw_text_fit(r, note.art, c, w, 18.0f, 11.0f, PAL_KIN_HOT, 0.98f * a, false);
        return;
    }
    const bool needs = note.step == RECIPE_NEEDS;
    ink_fill_panel(r, rc, PAL_PAPER_ACT2, (needs ? 0.90f : 0.50f) * a,
                   needs ? PAL_KIN : PAL_SUMI_LIGHT, (needs ? 0.94f : 0.55f) * a,
                   465u + (uint32_t)uid);
    render_draw_text_fit(r, note.art, (Vector2){c.x, rc.y + 15.0f}, w, 15.0f, 10.0f, PAL_SUMI_DARK,
                         0.94f * a, false);
    render_draw_text_fit(r, note.need, (Vector2){c.x, rc.y + 35.0f}, w, 16.0f, 10.0f,
                         needs ? PAL_BENGARA : PAL_SUMI_HEAVY, 0.97f * a, false);
}

static void draw_upgrade_card(RenderState *r, const GameState *g, const CardPose *pose)
{
    const RewardOffer *rw = &g->run.reward;
    const Rectangle vis = pose->vis;
    const float text_a = pose->text_a;
    const float cx = vis.x + vis.width * 0.5f;
    const UpgradeId uid = (UpgradeId)rw->choice_ids[pose->index];
    const UpgradeAxis axis = game_upgrade_axis(uid);
    const uint8_t cur_lv = game_upgrade_level(g, uid);
    const uint8_t next_lv =
        rw->choice_next_level[pose->index] > 0 ? rw->choice_next_level[pose->index] : 1;

    draw_axis_emblem(r, (Vector2){cx, vis.y + 44.0f + (pose->hover ? -3.0f : 0.0f)}, axis);
    char buf[64];
    snprintf(buf, sizeof buf, "[%d] %s", pose->index + 1,
             text_get(text_axis_name(axis), r->use_ja));
    render_draw_text_centered(r, buf, (Vector2){cx, vis.y + 84.0f}, 18.0f,
                              axis == AXIS_INKWAY ? PAL_BENGARA : pal_axis_color(axis),
                              0.94f * text_a, false);
    render_draw_text_fit(r, text_get(text_upgrade_name(uid), r->use_ja),
                         (Vector2){cx, vis.y + 120.0f}, vis.width - 32.0f, 26.0f, 18.0f,
                         PAL_SUMI_SCORCH, 0.98f * text_a, false);
    snprintf(buf, sizeof buf, "%s %u -> %u", text_get(TEXT_REWARD_LV, r->use_ja), (unsigned)cur_lv,
             (unsigned)next_lv);
    render_draw_text_centered(r, buf, (Vector2){cx, vis.y + 158.0f}, 20.0f,
                              rw->choice_gold[pose->index] ? PAL_BENGARA : PAL_SUMI_HEAVY,
                              0.94f * text_a, false);
    draw_card_rule(r, pose, 184.0f, PAL_SUMI_LIGHT);
    render_draw_text_wrapped(r, text_get(text_upgrade_effect(uid, (int)next_lv), r->use_ja),
                             (Rectangle){vis.x + 18.0f, vis.y + 194.0f, vis.width - 36.0f, 92.0f},
                             18.0f, 13.0f, PAL_SUMI_DARK, 0.94f * text_a, false, true);
    draw_recipe_strip(r, g, uid, next_lv, pose);
}

/* Gold ink runs around the emblem once when the card first appears, then keeps turning slowly. */
static void draw_ougi_emblem(RenderState *r, Vector2 c, OugiId ougi, float since)
{
    const PaletteId axis = ui_axis_on_lacquer(game_ougi_axis(ougi));
    const float sweep = ink_clampf(since / 0.70f, 0.0f, 1.0f);
    const float glow = 0.24f + 0.50f * ink_clampf(1.0f - since / 1.1f, 0.0f, 1.0f);
    const float turn = since * 0.35f - 1.2f;
    ink_radial_glow(r, c, 74.0f, 60.0f, pal_color_alpha(PAL_KIN_HOT, glow),
                    pal_color_alpha(PAL_KIN, 0.0f));
    ink_arc_stroke(r, c, 34.0f, turn, turn + 6.0f * sweep,
                   (BrushProfile){.w_max = 8.0f,
                                  .w_min_ratio = 0.22f,
                                  .entry = 0.12f,
                                  .exit = 0.35f,
                                  .dry = 0.30f,
                                  .seed = 471u},
                   (InkTone){.color = PAL_KIN, .alpha = 0.97f});
    ink_teardrop(r, c, (Vector2){0.0f, -1.0f}, 19.0f, 14.0f, pal_color_alpha(axis, 0.95f));
    ink_teardrop(r, (Vector2){c.x, c.y + 2.0f}, (Vector2){0.0f, -1.0f}, 9.0f, 6.5f,
                 pal_color_alpha(PAL_KIN_HOT, 0.96f));
    for (int k = 0; k < 8; ++k) {
        const float a = (float)k * 0.785f + turn;
        const float reach = 40.0f + 18.0f * sweep;
        const Vector2 dir = {cosf(a), sinf(a)};
        ink_teardrop(r, (Vector2){c.x + dir.x * reach, c.y + dir.y * reach * 0.82f}, dir, 5.5f,
                     3.0f, pal_color_alpha(PAL_KIN_HOT, 0.85f * sweep));
    }
}

static void draw_ougi_card(RenderState *r, const GameState *g, const CardPose *pose)
{
    const Rectangle vis = pose->vis;
    const float text_a = pose->text_a;
    const float cx = vis.x + vis.width * 0.5f;
    const OugiId ougi = (OugiId)g->run.reward.choice_ids[pose->index];
    draw_ougi_emblem(r, (Vector2){cx, vis.y + 78.0f}, ougi,
                     fmaxf(0.0f, r->vfx_time - r->reveal_t0));

    char buf[160];
    snprintf(buf, sizeof buf, "[%d] %s", pose->index + 1, text_get(TEXT_OUGI_LABEL, r->use_ja));
    render_draw_text_centered(r, buf, (Vector2){cx, vis.y + 150.0f}, 18.0f, PAL_KIN_HOT,
                              0.96f * text_a, false);
    render_draw_text_fit(r, text_get(text_ougi_name(ougi), r->use_ja),
                         (Vector2){cx, vis.y + 184.0f}, vis.width - 32.0f, 30.0f, 19.0f, PAL_GOFUN,
                         0.99f * text_a, false);
    draw_card_rule(r, pose, 208.0f, PAL_KIN);
    render_draw_text_wrapped(r, text_get(text_ougi_effect(ougi), r->use_ja),
                             (Rectangle){vis.x + 20.0f, vis.y + 216.0f, vis.width - 40.0f, 78.0f},
                             18.0f, 13.0f, PAL_GOFUN, 0.96f * text_a, false, true);
    UpgradeId parts[2];
    if (game_ougi_recipe(ougi, parts)) {
        snprintf(buf, sizeof buf, "%s + %s", text_get(text_upgrade_name(parts[0]), r->use_ja),
                 text_get(text_upgrade_name(parts[1]), r->use_ja));
        render_draw_text_fit(r, buf, (Vector2){cx, vis.y + 312.0f}, vis.width - 32.0f, 16.0f, 11.0f,
                             PAL_KIN_HOT, 0.94f * text_a, false);
        render_draw_text_fit(r, text_get(TEXT_REWARD_OUGI_LEARN, r->use_ja),
                             (Vector2){cx, vis.y + 334.0f}, vis.width - 32.0f, 14.0f, 10.0f,
                             PAL_SUMI_CLEAR, 0.94f * text_a, false);
    }
}

static void draw_omen_emblem(RenderState *r, Vector2 c, OmenId omen)
{
    ink_wash(
        r, c, 40.0f, 30.0f, 0.1f,
        (InkTone){.color = omen == OMEN_CALM ? PAL_SUMI_CLEAR : PAL_SUMI_HEAVY, .alpha = 0.32f}, 2,
        1700u + (uint32_t)omen);
    const BrushProfile line = {.w_max = 5.0f,
                               .w_min_ratio = 0.25f,
                               .entry = 0.14f,
                               .exit = 0.40f,
                               .dry = 0.28f,
                               .seed = 1710u + (uint32_t)omen};
    switch (omen) {
    case OMEN_NIGHT_PARADE:
        for (int k = 0; k < 5; ++k) {
            const Vector2 p = {c.x - 32.0f + (float)k * 16.0f, c.y + ((k % 2) != 0 ? -8.0f : 6.0f)};
            ink_teardrop(r, p, (Vector2){0.0f, -1.0f}, 13.0f, 9.0f,
                         pal_color_alpha(PAL_SUMI_SCORCH, 0.94f));
            ink_teardrop(r, (Vector2){p.x, p.y + 1.0f}, (Vector2){1.0f, 0.0f}, 3.6f, 2.4f,
                         pal_color_alpha(PAL_SHU_HOT, 0.98f));
        }
        break;
    case OMEN_DARKNESS:
        ink_arc_stroke(r, c, 20.0f, 0.9f, 5.0f,
                       (BrushProfile){.w_max = 13.0f,
                                      .w_min_ratio = 0.10f,
                                      .entry = 0.40f,
                                      .exit = 0.40f,
                                      .dry = 0.05f,
                                      .seed = 1720u},
                       (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.97f});
        break;
    case OMEN_WILD_WIND:
        for (int k = 0; k < 3; ++k) {
            const float y = c.y - 14.0f + (float)k * 14.0f;
            const Vector2 w[4] = {{c.x - 36.0f, y + 5.0f},
                                  {c.x - 8.0f, y - 5.0f},
                                  {c.x + 16.0f, y + 3.0f},
                                  {c.x + 36.0f, y - 8.0f}};
            ink_stroke(r, w, 4, line, (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.92f}, 1.0f);
        }
        break;
    case OMEN_DRY_INK: {
        const Vector2 stroke[3] = {
            {c.x - 34.0f, c.y + 8.0f}, {c.x, c.y - 6.0f}, {c.x + 34.0f, c.y}};
        ink_stroke(r, stroke, 3,
                   (BrushProfile){.w_max = 17.0f,
                                  .w_min_ratio = 0.2f,
                                  .entry = 0.1f,
                                  .exit = 0.5f,
                                  .dry = 0.95f,
                                  .seed = 1721u},
                   (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.92f}, 1.0f);
        break;
    }
    case OMEN_ELITE_HUNT:
        for (int side = -1; side <= 1; side += 2) {
            const Vector2 horn[3] = {{c.x + (float)side * 7.0f, c.y + 14.0f},
                                     {c.x + (float)side * 22.0f, c.y + 2.0f},
                                     {c.x + (float)side * 20.0f, c.y - 24.0f}};
            ink_stroke(r, horn, 3,
                       (BrushProfile){.w_max = 11.0f,
                                      .w_min_ratio = 0.12f,
                                      .entry = 0.05f,
                                      .exit = 0.70f,
                                      .dry = 0.1f,
                                      .seed = 1722u},
                       (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.96f}, 1.0f);
        }
        ink_teardrop(r, (Vector2){c.x, c.y + 14.0f}, (Vector2){0.0f, 1.0f}, 10.0f, 8.0f,
                     pal_color_alpha(PAL_SHU, 0.94f));
        break;
    case OMEN_BLOOD_MOON:
        ink_radial_glow(r, c, 38.0f, 38.0f, pal_color_alpha(PAL_SHU, 0.55f),
                        pal_color_alpha(PAL_SHU, 0.0f));
        ink_wash(r, c, 22.0f, 22.0f, 0.0f, (InkTone){.color = PAL_SHU, .alpha = 0.94f}, 2, 1723u);
        break;
    case OMEN_CALM:
    default: {
        const Vector2 sea[2] = {{c.x - 38.0f, c.y + 6.0f}, {c.x + 38.0f, c.y + 6.0f}};
        ink_stroke(r, sea, 2, line, (InkTone){.color = PAL_SUMI_LIGHT, .alpha = 0.92f}, 1.0f);
        ink_arc_stroke(r, (Vector2){c.x, c.y - 6.0f}, 11.0f, 0.3f, 6.2f, line,
                       (InkTone){.color = PAL_SUMI_LIGHT, .alpha = 0.85f});
        break;
    }
    }
}

/* Hardship on dark lacquer, boon on gold-edged paper: readable as a trade before reading a word. */
static void draw_omen_side(RenderState *r, Rectangle rc, TextId label, const char *text, bool good,
                           bool idle, float alpha, uint32_t seed)
{
    const PaletteId fill = idle ? PAL_PAPER_ACT1 : (good ? PAL_PAPER_ACT2 : PAL_SUMI_SCORCH);
    const PaletteId border = idle ? PAL_SUMI_CLEAR : (good ? PAL_KIN : PAL_SHU);
    const PaletteId ink = idle ? PAL_SUMI_HEAVY : (good ? PAL_SUMI_SCORCH : PAL_GOFUN);
    const PaletteId head = idle ? PAL_SUMI_LIGHT : (good ? PAL_BENGARA : PAL_SHU_HOT);
    ink_fill_panel(r, rc, fill, 0.95f * alpha, border, 0.92f * alpha, seed);
    ui_text_left(r, text_get(label, r->use_ja), (Vector2){rc.x + 14.0f, rc.y + 9.0f}, 90.0f, 15.0f,
                 12.0f, head, 0.98f * alpha);
    /* One slightly smaller line reads better than a second line holding a single character. */
    const float text_w = rc.width - 28.0f;
    float size = 18.0f;
    if (render_measure_text(r, text, 16.0f, false).x <= text_w) {
        while (render_measure_text(r, text, size, false).x > text_w) {
            size -= 0.5f;
        }
    }
    render_draw_text_wrapped(r, text,
                             (Rectangle){rc.x + 14.0f, rc.y + 28.0f, text_w, rc.height - 36.0f},
                             size, 13.0f, ink, 0.97f * alpha, false, false);
}

static void draw_omen_card(RenderState *r, OmenId omen, const CardPose *pose)
{
    const Rectangle vis = pose->vis;
    const float text_a = pose->text_a;
    const float cx = vis.x + vis.width * 0.5f;
    const bool calm = omen == OMEN_CALM;
    draw_omen_emblem(r, (Vector2){cx, vis.y + 52.0f + (pose->hover ? -3.0f : 0.0f)}, omen);
    char buf[96];
    snprintf(buf, sizeof buf, "[%d] %s", pose->index + 1,
             text_get(text_omen_name(omen), r->use_ja));
    render_draw_text_fit(r, buf, (Vector2){cx, vis.y + 114.0f}, vis.width - 28.0f, 27.0f, 18.0f,
                         calm ? PAL_SUMI_HEAVY : PAL_SUMI_SCORCH, 0.98f * text_a, false);

    const float bx = vis.x + 16.0f;
    const float bw = vis.width - 32.0f;
    draw_omen_side(r, (Rectangle){bx, vis.y + 144.0f, bw, 94.0f}, TEXT_OMEN_HARDSHIP,
                   text_get(text_omen_cost(omen), r->use_ja), false, calm, text_a,
                   1730u + (uint32_t)pose->index);
    draw_omen_side(r, (Rectangle){bx, vis.y + 248.0f, bw, 94.0f}, TEXT_OMEN_BOON,
                   text_get(text_boon_desc(game_omen_boon(omen)), r->use_ja), true, calm, text_a,
                   1735u + (uint32_t)pose->index);
}

static void draw_reward_card(RenderState *r, const GameState *g, const CardPose *pose)
{
    const RewardOffer *rw = &g->run.reward;
    const int32_t i = pose->index;
    const bool upgrade = rw->kind == REWARD_KIND_UPGRADE;
    const bool ougi = upgrade && rw->choice_is_ougi[i];
    const bool gold = upgrade && !ougi && rw->choice_gold[i];
    PaletteId fill = PAL_GOFUN;
    PaletteId border = PAL_SUMI_DARK;
    PaletteId glow = PAL_SHU;
    if (ougi) {
        fill = PAL_SUMI_SCORCH;
        border = PAL_KIN;
        glow = PAL_KIN_HOT;
    } else if (rw->kind == REWARD_KIND_RELIC) {
        border = pose->hover ? PAL_SHU : PAL_KIN;
    } else if (rw->kind == REWARD_KIND_OMEN) {
        border = pose->hover ? PAL_SHU : PAL_SUMI_DARK;
    } else {
        glow = pal_axis_color(game_upgrade_axis((UpgradeId)rw->choice_ids[i]));
        border = gold ? PAL_KIN : (pose->hover ? glow : PAL_SUMI_DARK);
    }
    ink_fill_panel(r, pose->vis, fill, 0.96f, border, 0.95f, 450u + (uint32_t)i);
    if (gold && pose->vis.height > 24.0f) {
        const Rectangle inner = {pose->vis.x + 5.0f, pose->vis.y + 5.0f, pose->vis.width - 10.0f,
                                 pose->vis.height - 10.0f};
        ink_fill_panel(r, inner, PAL_KIN, 0.13f, PAL_KIN, 0.85f, 475u + (uint32_t)i);
    }
    if (ougi && pose->hover) {
        const Rectangle inner = {pose->vis.x + 6.0f, pose->vis.y + 6.0f, pose->vis.width - 12.0f,
                                 pose->vis.height - 12.0f};
        ink_fill_panel(r, inner, PAL_KIN, 0.10f, PAL_KIN_HOT, 0.90f, 477u + (uint32_t)i);
    } else {
        draw_card_highlight(r, pose, glow);
    }
    if (pose->text_a <= 0.01f || pose->vis.height < 2.0f) {
        return;
    }

    render_reset_blend(r);
    render_begin_scissor(r, pose->vis);
    if (rw->kind == REWARD_KIND_OMEN) {
        draw_omen_card(r, (OmenId)rw->choice_ids[i], pose);
    } else if (rw->kind == REWARD_KIND_RELIC) {
        draw_relic_card(r, (RelicId)rw->choice_ids[i], pose);
    } else if (ougi) {
        draw_ougi_card(r, g, pose);
    } else {
        draw_upgrade_card(r, g, pose);
    }
    render_reset_blend(r);
    EndScissorMode();

    if (gold) {
        const char *label = text_get(TEXT_REWARD_GOLD_LABEL, r->use_ja);
        const float w = ui_tag_width(r, label, 28.0f);
        ui_tag(r, label, (Vector2){pose->vis.x + (pose->vis.width - w) * 0.5f, pose->vis.y + 2.0f},
               28.0f, PAL_KIN, PAL_KIN_HOT, 478u);
    }
    if (pose->hover) {
        seal_stamp(r, TEXT_SEAL_DONE,
                   (Vector2){pose->vis.x + pose->vis.width - 30.0f, pose->vis.y + 34.0f}, 34.0f,
                   SEAL_SHUBUN, 0.5f);
    }
}

static void draw_reward_buttons(RenderState *r, const GameState *g, const UiView *ui)
{
    const RewardOffer *rw = &g->run.reward;
    const int32_t hover = ui != NULL ? ui->hover_choice : UI_HOVER_NONE;
    RewardLayout layout;
    render_reward_layout(g, &layout);
    if (layout.has_reroll) {
        const bool can_reroll = rewards_can_reroll(g);
        const bool hov = hover == UI_HOVER_REROLL && can_reroll;
        ink_fill_panel(r, layout.reroll_rect, can_reroll ? PAL_GOFUN : PAL_SUMI_CLEAR,
                       can_reroll ? 0.94f : 0.45f,
                       hov ? PAL_SHU : (can_reroll ? PAL_SUMI_DARK : PAL_SUMI_LIGHT), 0.90f, 480u);
        char rb[64];
        snprintf(rb, sizeof rb, "%s (%d)", text_get(TEXT_REWARD_REROLL, r->use_ja),
                 g->run.rerolls_left);
        render_draw_text_fit(r, rb,
                             (Vector2){layout.reroll_rect.x + layout.reroll_rect.width * 0.5f,
                                       layout.reroll_rect.y + layout.reroll_rect.height * 0.5f},
                             layout.reroll_rect.width - 24.0f, 20.0f, 14.0f,
                             can_reroll ? PAL_SUMI_SCORCH : PAL_SUMI_LIGHT, 0.95f, false);
    }

    if (layout.has_repair) {
        const bool can_rep = rw->repair_available;
        const bool hov = hover == UI_HOVER_REPAIR && can_rep;
        if (rw->kind == REWARD_KIND_FALLBACK && layout.has_crystal) {
            const Rectangle card = layout.repair_rect;
            const float rcx = card.x + card.width * 0.5f;
            ink_fill_panel(r, card, can_rep ? PAL_GOFUN : PAL_SUMI_CLEAR, can_rep ? 0.96f : 0.45f,
                           hov ? PAL_SHU : (can_rep ? PAL_SUMI_DARK : PAL_SUMI_LIGHT), 0.94f, 481u);
            if (hov) {
                const Rectangle hi = {card.x + 5.0f, card.y + 5.0f, card.width - 10.0f,
                                      card.height - 10.0f};
                ink_fill_panel(r, hi, PAL_PAPER_ACT1, 0.22f, PAL_SHU, 0.55f, 483u);
            }
            draw_mini_shrine_icon(r, (Vector2){rcx, card.y + 62.0f + (hov ? -3.0f : 0.0f)},
                                  can_rep);
            render_draw_text_centered(r, "[1] / [4]", (Vector2){rcx, card.y + 104.0f}, 18.0f,
                                      PAL_SUMI_HEAVY, 0.92f, false);
            const int32_t rep_amt = rw->repair_amount > 0 ? rw->repair_amount : 1;
            char rep_buf[64];
            snprintf(rep_buf, sizeof rep_buf, "%s +%d",
                     text_get(TEXT_REWARD_REPAIR_SHORT, r->use_ja), rep_amt);
            render_draw_text_centered(r, rep_buf, (Vector2){rcx, card.y + 150.0f}, 26.0f,
                                      can_rep ? PAL_SUMI_SCORCH : PAL_SUMI_LIGHT, 0.98f, false);
            if (rewards_repair_converts_excess(g)) {
                render_draw_text_fit(r, text_get(TEXT_REWARD_REPAIR_EXCESS, r->use_ja),
                                     (Vector2){rcx, card.y + 206.0f}, card.width - 32.0f, 18.0f,
                                     13.0f, PAL_BENGARA, 0.94f, false);
            }
            if (hov) {
                seal_stamp(r, TEXT_SEAL_DONE,
                           (Vector2){card.x + card.width - 32.0f, card.y + card.height - 32.0f},
                           34.0f, SEAL_SHUBUN, 0.5f);
            }
        } else {
            ink_fill_panel(r, layout.repair_rect, can_rep ? PAL_GOFUN : PAL_SUMI_CLEAR,
                           can_rep ? 0.94f : 0.45f,
                           hov ? PAL_SHU : (can_rep ? PAL_SUMI_DARK : PAL_SUMI_LIGHT), 0.90f, 481u);
            draw_mini_shrine_icon(
                r,
                (Vector2){layout.repair_rect.x + 30.0f,
                          layout.repair_rect.y + layout.repair_rect.height * 0.5f},
                can_rep);
            render_draw_text_fit(
                r, text_get(TEXT_REWARD_REPAIR, r->use_ja),
                (Vector2){layout.repair_rect.x + layout.repair_rect.width * 0.5f + 18.0f,
                          layout.repair_rect.y + layout.repair_rect.height * 0.5f},
                layout.repair_rect.width - 76.0f, 19.0f, 13.0f,
                can_rep ? PAL_SUMI_SCORCH : PAL_SUMI_LIGHT, 0.95f, false);
        }
    }

    if (layout.has_crystal) {
        const Rectangle card = layout.crystal_rect;
        const bool hov = (hover == UI_HOVER_CRYSTAL);
        const float ccx = card.x + card.width * 0.5f;
        ink_fill_panel(r, card, PAL_GOFUN, 0.96f, hov ? PAL_SHU : PAL_KIN, 0.94f, 482u);
        if (hov) {
            const Rectangle hi = {card.x + 5.0f, card.y + 5.0f, card.width - 10.0f,
                                  card.height - 10.0f};
            ink_fill_panel(r, hi, PAL_PAPER_ACT1, 0.22f, PAL_SHU, 0.55f, 484u);
        }
        draw_crystal_emblem(r, (Vector2){ccx, card.y + 62.0f + (hov ? -3.0f : 0.0f)});
        render_draw_text_centered(r, "[2]", (Vector2){ccx, card.y + 104.0f}, 18.0f, PAL_BENGARA,
                                  0.94f, false);
        render_draw_text_centered(r, text_get(TEXT_REWARD_CRYSTAL_TITLE, r->use_ja),
                                  (Vector2){ccx, card.y + 150.0f}, 26.0f, PAL_SUMI_SCORCH, 0.98f,
                                  false);
        char cry_buf[64];
        snprintf(cry_buf, sizeof cry_buf, "+%d %s", rw->crystal_reward,
                 text_get(TEXT_BOKUAN_COST_UNIT, r->use_ja));
        render_draw_text_centered(r, cry_buf, (Vector2){ccx, card.y + 206.0f}, 24.0f, PAL_BENGARA,
                                  0.98f, false);
        if (hov) {
            seal_stamp(r, TEXT_SEAL_DONE,
                       (Vector2){card.x + card.width - 32.0f, card.y + card.height - 32.0f}, 34.0f,
                       SEAL_SHUBUN, 0.5f);
        }
    }
}

static void draw_reward_heading(RenderState *r, const GameState *g, const RewardLayout *layout)
{
    const RewardKind kind = g->run.reward.kind;
    TextId heading = TEXT_REWARD_TITLE;
    TextId hint = TEXT_REWARD_HINT;
    if (kind == REWARD_KIND_FALLBACK) {
        heading = TEXT_REWARD_FALLBACK_TITLE;
        hint = layout->has_crystal ? TEXT_REWARD_FALLBACK_HINT : TEXT_REWARD_FALLBACK_SINGLE_HINT;
    } else if (kind == REWARD_KIND_RELIC) {
        heading = TEXT_REWARD_RELIC_TITLE;
    } else if (kind == REWARD_KIND_OMEN) {
        heading = TEXT_OMEN_TITLE;
        hint = TEXT_OMEN_HINT;
    }
    const float cx = (float)INK_SCREEN_W * 0.5f;
    const char *title = text_get(heading, r->use_ja);
    render_draw_text_centered(r, title, (Vector2){cx, 88.0f}, 42.0f, PAL_SUMI_SCORCH, 0.96f, true);
    render_draw_text_centered(r, text_get(hint, r->use_ja), (Vector2){cx, 128.0f}, 18.0f,
                              PAL_SUMI_HEAVY, 0.88f, false);
    if (g->run.extra_picks > 0 && kind == REWARD_KIND_UPGRADE) {
        char num[16];
        char buf[48];
        const char *arg = num;
        snprintf(num, sizeof num, "%d", g->run.extra_picks + 1);
        text_fill(buf, sizeof buf, TEXT_REWARD_PICKS_LEFT, r->use_ja, &arg, 1);
        const float title_w = render_measure_text(r, title, 42.0f, true).x;
        ui_tag(r, buf, (Vector2){cx + title_w * 0.5f + 28.0f, 90.0f}, 34.0f, PAL_KIN, PAL_KIN_HOT,
               479u);
    }
}

/* First-time hints about the offer itself: the combat hint strip is hidden here. */
static void draw_reward_hint(RenderState *r, const UiView *ui)
{
    if (ui == NULL || (ui->reward_hint != HINT_OMEN && ui->reward_hint != HINT_OUGI)) {
        return;
    }
    const char *msg = text_get(text_hint_message(ui->reward_hint), r->use_ja);
    const float w = fminf(860.0f, render_measure_text(r, msg, 20.0f, false).x + 56.0f);
    const Rectangle rc = {((float)INK_SCREEN_W - w) * 0.5f, 638.0f, w, 42.0f};
    ink_fill_panel(r, rc, PAL_GOFUN, 0.95f, PAL_KIN, 0.92f, 485u);
    render_draw_text_fit(r, msg, ui_center(rc), w - 32.0f, 20.0f, 14.0f, PAL_SUMI_SCORCH, 0.98f,
                         false);
}

void render_draw_reward_ui(RenderState *r, const GameState *g, const UiView *ui)
{
    if (r == NULL || g == NULL || g->phase != RUN_PHASE_REWARD) {
        return;
    }
    const RewardOffer *rw = &g->run.reward;
    RewardLayout layout;
    render_reward_layout(g, &layout);
    if (r->reveal_serial != rw->serial || r->reveal_t0 > r->vfx_time) {
        r->reveal_serial = rw->serial;
        r->reveal_t0 = r->vfx_time;
    }

    ui_veil(r, pal_paper_for_act(g->run.act_index), 0.72f);
    if (rw->kind == REWARD_KIND_OMEN) {
        ui_veil(r, PAL_SUMI_SCORCH, 0.20f);
    }
    if (rw->kind == REWARD_KIND_RELIC) {
        const Rectangle scroll = {138.0f, 130.0f, (float)INK_SCREEN_W - 276.0f, 404.0f};
        ink_fill_panel(r, scroll, PAL_PAPER_ACT1, 0.90f, PAL_KIN, 0.85f, 445u);
        const Rectangle lrod = {scroll.x - 14.0f, scroll.y - 8.0f, 16.0f, scroll.height + 16.0f};
        const Rectangle rrod = {scroll.x + scroll.width - 2.0f, scroll.y - 8.0f, 16.0f,
                                scroll.height + 16.0f};
        ink_fill_panel(r, lrod, PAL_SUMI_HEAVY, 0.95f, PAL_SUMI_SCORCH, 0.90f, 446u);
        ink_fill_panel(r, rrod, PAL_SUMI_HEAVY, 0.95f, PAL_SUMI_SCORCH, 0.90f, 447u);
    }
    draw_reward_heading(r, g, &layout);

    const float anim = r->reward_reroll_t > 0.0f ? (1.0f - r->reward_reroll_t / 0.40f)
                                                 : ink_clampf(r->reward_anim_t, 0.0f, 1.0f);
    const int32_t hover = ui != NULL ? ui->hover_choice : UI_HOVER_NONE;
    for (int32_t i = 0; i < layout.card_count; ++i) {
        const Rectangle card = layout.cards[i];
        const CardPose pose = {
            .index = i,
            .vis = {card.x, card.y, card.width, card.height * ink_clampf(anim, 0.25f, 1.0f)},
            .text_a = ink_clampf((anim - 0.40f) / 0.45f, 0.0f, 1.0f),
            .hover = hover == i && anim >= 0.98f,
        };
        draw_reward_card(r, g, &pose);
    }
    draw_reward_buttons(r, g, ui);
    draw_reward_hint(r, ui);
}
