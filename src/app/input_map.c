#include "input_map.h"

#include "menu_nav.h"
#include "raylib.h"
#include "render.h"
#include "roguelike/rewards.h"

#include <stddef.h>

static bool is_alt_down(void) { return IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT); }

static bool is_enter_pressed(void)
{
    return !is_alt_down() && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER));
}

static bool any_nav_key_pressed(void)
{
    return IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_LEFT) ||
           IsKeyPressed(KEY_RIGHT);
}

static bool guide_nav_key_pressed(void)
{
    return any_nav_key_pressed() || IsKeyPressed(KEY_A) || IsKeyPressed(KEY_D) ||
           IsKeyPressed(KEY_SPACE) || is_enter_pressed() || IsKeyPressed(KEY_ONE) ||
           IsKeyPressed(KEY_TWO) || IsKeyPressed(KEY_THREE) || IsKeyPressed(KEY_FOUR) ||
           IsKeyPressed(KEY_FIVE) || IsKeyPressed(KEY_SIX) || IsKeyPressed(KEY_SEVEN) ||
           IsKeyPressed(KEY_EIGHT);
}

/* 1..max for a number key pressed this frame, 0 when there is none. */
static int32_t pressed_digit(int32_t max)
{
    static const int k_keys[9] = {KEY_ONE, KEY_TWO,   KEY_THREE, KEY_FOUR, KEY_FIVE,
                                  KEY_SIX, KEY_SEVEN, KEY_EIGHT, KEY_NINE};
    for (int32_t d = 0; d < 9 && d < max; ++d) {
        if (IsKeyPressed(k_keys[d])) {
            return d + 1;
        }
    }
    return 0;
}

static int32_t pick_hover_ex(UiView *ui, int32_t hit, bool moved, bool nav_key)
{
    const int32_t hover = menu_pointer_visible_hover(&ui->pointer, hit, moved, nav_key);
    ui->hover_choice = hover;
    return hover;
}

static int32_t pick_hover(UiView *ui, int32_t hit, bool moved)
{
    return pick_hover_ex(ui, hit, moved, any_nav_key_pressed());
}

static bool point_in_canvas(Vector2 p)
{
    return p.x >= 0.0f && p.x <= (float)INK_SCREEN_W && p.y >= 0.0f && p.y <= (float)INK_SCREEN_H;
}

RawInput input_map_read(const GameState *g, UiView *ui, bool reward_ready)
{
    const Vector2 mouse = render_screen_to_logical(GetMousePosition());
    const bool in_canvas = point_in_canvas(mouse);
    const bool left_down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    const bool left_pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);

    RawInput raw = {
        .mouse_x = mouse.x,
        .mouse_y = mouse.y,
        .left_down = left_down,
        .pick_pressed = -1,
        .out_of_canvas = !in_canvas,
    };

    if (g == NULL) {
        return raw;
    }
    /* The Result screen hover belongs to input_map_read_menu; clearing it here hid every hover. */
    if (g->phase == RUN_PHASE_VICTORY || g->phase == RUN_PHASE_GAME_OVER) {
        return raw;
    }
    if (ui != NULL) {
        ui->hover_choice = UI_HOVER_NONE;
    }

    if (g->phase == RUN_PHASE_REWARD) {
        if (!reward_ready) {
            return raw;
        }
        RewardLayout layout;
        render_reward_layout(g, &layout);

        int32_t hover = UI_HOVER_NONE;
        for (int32_t i = 0; i < layout.card_count; ++i) {
            if (CheckCollisionPointRec(mouse, layout.cards[i])) {
                hover = i;
                break;
            }
        }
        if (hover == UI_HOVER_NONE && layout.has_repair &&
            CheckCollisionPointRec(mouse, layout.repair_rect)) {
            hover = UI_HOVER_REPAIR;
        }
        if (hover == UI_HOVER_NONE && layout.has_crystal &&
            CheckCollisionPointRec(mouse, layout.crystal_rect)) {
            hover = UI_HOVER_CRYSTAL;
        }
        if (hover == UI_HOVER_NONE && layout.has_reroll &&
            CheckCollisionPointRec(mouse, layout.reroll_rect)) {
            hover = UI_HOVER_REROLL;
        }
        if (ui != NULL) {
            ui->hover_choice = hover;
        }

        const bool repair_ok = layout.has_repair && g->run.reward.repair_available;
        const bool crystal_ok = layout.has_crystal && g->run.reward.crystal_reward > 0;
        const bool reroll_ok = layout.has_reroll && rewards_can_reroll(g);

        if (left_pressed && hover != UI_HOVER_NONE) {
            raw.ui_click = true;
            if (hover >= 0 && hover < layout.card_count) {
                raw.pick_pressed = hover;
            } else if (hover == UI_HOVER_REPAIR && repair_ok) {
                raw.repair_pressed = true;
            } else if (hover == UI_HOVER_CRYSTAL && crystal_ok) {
                raw.crystal_pressed = true;
            } else if (hover == UI_HOVER_REROLL && reroll_ok) {
                raw.reroll_pressed = true;
            }
        }

        if (g->run.reward.kind == REWARD_KIND_FALLBACK) {
            if ((IsKeyPressed(KEY_ONE) || IsKeyPressed(KEY_FOUR)) && repair_ok) {
                raw.repair_pressed = true;
            } else if (IsKeyPressed(KEY_TWO) && crystal_ok) {
                raw.crystal_pressed = true;
            }
        } else {
            if (IsKeyPressed(KEY_ONE) && layout.card_count > 0) {
                raw.pick_pressed = 0;
            } else if (IsKeyPressed(KEY_TWO) && layout.card_count > 1) {
                raw.pick_pressed = 1;
            } else if (IsKeyPressed(KEY_THREE) && layout.card_count > 2) {
                raw.pick_pressed = 2;
            }
            if (IsKeyPressed(KEY_FOUR) && repair_ok) {
                raw.repair_pressed = true;
            }
            if (IsKeyPressed(KEY_R) && reroll_ok) {
                raw.reroll_pressed = true;
            }
        }
        if (left_down && (raw.pick_pressed >= 0 || raw.repair_pressed || raw.crystal_pressed ||
                          raw.reroll_pressed)) {
            raw.ui_click = true;
        }
        return raw;
    }

    if (in_canvas) {
        const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        const bool rmb = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
        if ((rmb && !shift) || IsKeyPressed(KEY_E)) {
            raw.cyclone_pressed = true;
        }
        if ((rmb && shift) || IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE) || IsKeyPressed(KEY_Q)) {
            raw.cyclone_ccw_pressed = true;
        }
        if (IsKeyPressed(KEY_SPACE)) {
            raw.gale_pressed = true;
        }
    }
    return raw;
}

MenuInput input_map_read_menu(const GameState *g, UiView *ui)
{
    const Vector2 mouse = render_screen_to_logical(GetMousePosition());
    const bool in_canvas = point_in_canvas(mouse);
    const bool left_down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    const bool left_pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);

    MenuInput out = {
        .action = MENU_ACT_NONE,
        .arg = 0,
        .delta = 0,
        .mouse_x = mouse.x,
        .mouse_y = mouse.y,
        .left_down = left_down,
        .out_of_canvas = !in_canvas,
        .ui_clicked = false,
        .lobby_paint = false,
        .lobby_stroke_started = false,
        .lobby_cyclone = false,
        .lobby_cyclone_ccw = false,
        .lobby_gale = false,
        .lobby_brush_step = 0,
    };

    if (ui == NULL) {
        return out;
    }

    if (IsKeyPressed(KEY_F1)) {
        ui->xray = !ui->xray;
    }
    const bool moved = menu_pointer_track(&ui->pointer, mouse.x, mouse.y);
    const bool result_open = ui->scene == UI_SCENE_RUN && g != NULL &&
                             (g->phase == RUN_PHASE_VICTORY || g->phase == RUN_PHASE_GAME_OVER);
    menu_pointer_enter_context(&ui->pointer, (int32_t)ui->scene * 64 + (result_open ? 32 : 0) +
                                                 (ui->paused ? 16 : 0) +
                                                 (int32_t)ui->pause_confirm);

    if (ui->scene == UI_SCENE_TITLE_LOBBY) {
        LobbyLayout layout;
        render_lobby_layout(&layout);
        int32_t hit = UI_HOVER_NONE;
        for (int32_t i = 0; i < LOBBY_MENU_COUNT; ++i) {
            if (CheckCollisionPointRec(mouse, layout.items[i])) {
                hit = i;
                break;
            }
        }
        const bool on_brush = CheckCollisionPointRec(mouse, layout.brush_rect);
        const bool on_ui = !in_canvas || hit >= 0 || on_brush ||
                           CheckCollisionPointRec(mouse, layout.title_rect) ||
                           CheckCollisionPointRec(mouse, layout.footer_rect) ||
                           CheckCollisionPointRec(mouse, layout.hint_rect);
        const bool was_stroking = ui->lobby_stroke_active;
        const bool stroking =
            menu_lobby_stroke_gate(&ui->lobby_stroke_active, left_pressed, left_down, on_ui);
        if (stroking || was_stroking) {
            hit = UI_HOVER_NONE;
        }
        ui->lobby_canvas_hover = in_canvas && (!on_ui || stroking);
        const int32_t hover = pick_hover(ui, hit, moved);
        if (hover >= 0) {
            ui->lobby_cursor = hover;
        }

        if (IsKeyPressed(KEY_UP)) {
            ui->lobby_cursor = (ui->lobby_cursor + LOBBY_MENU_COUNT - 1) % LOBBY_MENU_COUNT;
        } else if (IsKeyPressed(KEY_DOWN)) {
            ui->lobby_cursor = (ui->lobby_cursor + 1) % LOBBY_MENU_COUNT;
        }
        if (IsKeyPressed(KEY_LEFT)) {
            out.lobby_brush_step = -1;
        } else if (IsKeyPressed(KEY_RIGHT)) {
            out.lobby_brush_step = 1;
        } else if (left_pressed && on_brush && !stroking) {
            const bool left_half = mouse.x < layout.brush_rect.x + layout.brush_rect.width * 0.5f;
            out.lobby_brush_step = left_half ? -1 : 1;
            out.ui_clicked = true;
        }

        int32_t pick = -1;
        if (left_pressed && hit >= 0 && !stroking) {
            pick = hit;
            out.ui_clicked = true;
        } else if (is_enter_pressed()) {
            pick = ui->lobby_cursor;
        } else if (IsKeyPressed(KEY_ESCAPE)) {
            pick = LOBBY_ITEM_QUIT;
        } else {
            pick = pressed_digit(LOBBY_MENU_COUNT) - 1;
        }

        static const MenuAction k_actions[LOBBY_MENU_COUNT] = {
            [LOBBY_ITEM_SORTIE] = MENU_ACT_LOBBY_SORTIE,
            [LOBBY_ITEM_DAILY] = MENU_ACT_LOBBY_DAILY,
            [LOBBY_ITEM_GOALS] = MENU_ACT_LOBBY_GOALS,
            [LOBBY_ITEM_BOKUAN] = MENU_ACT_LOBBY_BOKUAN,
            [LOBBY_ITEM_GUIDE] = MENU_ACT_LOBBY_GUIDE,
            [LOBBY_ITEM_SETTINGS] = MENU_ACT_LOBBY_SETTINGS,
            [LOBBY_ITEM_QUIT] = MENU_ACT_LOBBY_QUIT,
        };
        if (pick >= 0 && pick < LOBBY_MENU_COUNT) {
            out.action = k_actions[pick];
        } else {
            const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
            const bool rmb = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
            out.lobby_paint = stroking && in_canvas;
            out.lobby_stroke_started = stroking && !was_stroking && in_canvas;
            out.lobby_cyclone = in_canvas && ((rmb && !shift) || IsKeyPressed(KEY_E));
            out.lobby_cyclone_ccw =
                in_canvas && ((rmb && shift) || IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE) ||
                              IsKeyPressed(KEY_Q));
            out.lobby_gale = in_canvas && IsKeyPressed(KEY_SPACE);
        }
        return out;
    }

    if (ui->scene == UI_SCENE_GUIDE) {
        GuideLayout layout;
        render_guide_layout(&layout);
        int32_t hit = UI_HOVER_NONE;
        for (int32_t i = 0; i < GUIDE_SLIDE_COUNT; ++i) {
            if (CheckCollisionPointRec(mouse, layout.dots[i])) {
                hit = i;
                break;
            }
        }
        if (hit == UI_HOVER_NONE && CheckCollisionPointRec(mouse, layout.prev_rect)) {
            hit = GUIDE_HOVER_PREV;
        } else if (hit == UI_HOVER_NONE && CheckCollisionPointRec(mouse, layout.next_rect)) {
            hit = GUIDE_HOVER_NEXT;
        } else if (hit == UI_HOVER_NONE && CheckCollisionPointRec(mouse, layout.close_rect)) {
            hit = GUIDE_HOVER_CLOSE;
        }
        (void)pick_hover_ex(ui, hit, moved, guide_nav_key_pressed());

        if (IsKeyPressed(KEY_ESCAPE) || (left_pressed && hit == GUIDE_HOVER_CLOSE)) {
            out.action = MENU_ACT_BACK;
            out.ui_clicked = left_pressed;
        } else if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A) ||
                   (left_pressed && hit == GUIDE_HOVER_PREV)) {
            out.action = MENU_ACT_GUIDE_PREV;
            out.ui_clicked = left_pressed;
        } else if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D) || IsKeyPressed(KEY_SPACE) ||
                   (left_pressed && hit == GUIDE_HOVER_NEXT)) {
            out.action = MENU_ACT_GUIDE_NEXT;
            out.ui_clicked = left_pressed;
        } else if (is_enter_pressed()) {
            out.action = menu_nav_guide_enter_action(ui->guide_page);
        } else if (left_pressed && hit >= 0 && hit < GUIDE_SLIDE_COUNT) {
            out.action = MENU_ACT_GUIDE_JUMP;
            out.arg = hit;
            out.ui_clicked = true;
        } else {
            const int32_t target_page = menu_nav_guide_digit_page(pressed_digit(GUIDE_SLIDE_COUNT));
            if (target_page >= 0) {
                out.action = MENU_ACT_GUIDE_JUMP;
                out.arg = target_page;
            }
        }
        return out;
    }

    if (ui->scene == UI_SCENE_BRUSH_SELECT) {
        BrushSelectLayout layout;
        render_brush_select_layout(&layout);
        int32_t hit = UI_HOVER_NONE;
        for (int32_t i = 0; i < BRUSH_STYLE_COUNT; ++i) {
            if (CheckCollisionPointRec(mouse, layout.cards[i])) {
                hit = i;
                break;
            }
        }
        if (hit == UI_HOVER_NONE && CheckCollisionPointRec(mouse, layout.back_rect)) {
            hit = BRUSH_HOVER_BACK;
        } else if (hit == UI_HOVER_NONE && CheckCollisionPointRec(mouse, layout.rank_down_rect)) {
            hit = BRUSH_HOVER_RANK_DOWN;
        } else if (hit == UI_HOVER_NONE && CheckCollisionPointRec(mouse, layout.rank_up_rect)) {
            hit = BRUSH_HOVER_RANK_UP;
        }
        const int32_t hover = pick_hover(ui, hit, moved);
        if (hover >= 0 && hover < BRUSH_STYLE_COUNT) {
            ui->selected_brush = (BrushStyleId)hover;
        }

        if (IsKeyPressed(KEY_LEFT)) {
            ui->selected_brush = (BrushStyleId)(((int)ui->selected_brush + BRUSH_STYLE_COUNT - 1) %
                                                BRUSH_STYLE_COUNT);
        } else if (IsKeyPressed(KEY_RIGHT)) {
            ui->selected_brush = (BrushStyleId)(((int)ui->selected_brush + 1) % BRUSH_STYLE_COUNT);
        }

        const float wheel =
            CheckCollisionPointRec(mouse, layout.rank_rect) ? GetMouseWheelMove() : 0.0f;
        if (IsKeyPressed(KEY_ESCAPE) || (left_pressed && hit == BRUSH_HOVER_BACK)) {
            out.action = MENU_ACT_BACK;
            out.ui_clicked = left_pressed;
        } else if (IsKeyPressed(KEY_UP) || wheel > 0.0f ||
                   (left_pressed && hit == BRUSH_HOVER_RANK_UP)) {
            out.action = MENU_ACT_RANK_CHANGE;
            out.delta = 1;
            out.ui_clicked = left_pressed;
        } else if (IsKeyPressed(KEY_DOWN) || wheel < 0.0f ||
                   (left_pressed && hit == BRUSH_HOVER_RANK_DOWN)) {
            out.action = MENU_ACT_RANK_CHANGE;
            out.delta = -1;
            out.ui_clicked = left_pressed;
        } else if (left_pressed && hit >= 0 && hit < BRUSH_STYLE_COUNT) {
            out.action = MENU_ACT_BRUSH_PICK;
            out.arg = hit;
            out.ui_clicked = true;
        } else if (IsKeyPressed(KEY_ONE)) {
            out.action = MENU_ACT_BRUSH_PICK;
            out.arg = BRUSH_STYLE_HEAVY;
        } else if (IsKeyPressed(KEY_TWO)) {
            out.action = MENU_ACT_BRUSH_PICK;
            out.arg = BRUSH_STYLE_EMBER;
        } else if (IsKeyPressed(KEY_THREE)) {
            out.action = MENU_ACT_BRUSH_PICK;
            out.arg = BRUSH_STYLE_QUILL;
        } else if (is_enter_pressed()) {
            out.action = MENU_ACT_BRUSH_PICK;
            out.arg = (int32_t)ui->selected_brush;
        }
        return out;
    }

    if (ui->scene == UI_SCENE_GOALS) {
        GoalsLayout layout;
        render_goals_layout(&layout);
        int32_t hit = UI_HOVER_NONE;
        for (int32_t i = 0; i < META_GOAL_COUNT; ++i) {
            if (CheckCollisionPointRec(mouse, layout.cells[i])) {
                hit = i;
                break;
            }
        }
        if (hit == UI_HOVER_NONE && CheckCollisionPointRec(mouse, layout.back_rect)) {
            hit = META_GOAL_COUNT;
        }
        const int32_t hover = pick_hover(ui, hit, moved);
        if (hover >= 0) {
            ui->goals_cursor = hover;
        }
        static const struct {
            int key;
            MenuNavKey nav;
        } k_arrows[4] = {{KEY_UP, MENU_NAV_UP},
                         {KEY_DOWN, MENU_NAV_DOWN},
                         {KEY_LEFT, MENU_NAV_LEFT},
                         {KEY_RIGHT, MENU_NAV_RIGHT}};
        for (int k = 0; k < 4; ++k) {
            if (IsKeyPressed(k_arrows[k].key)) {
                ui->goals_cursor = menu_nav_goals(ui->goals_cursor, k_arrows[k].nav);
                break;
            }
        }
        if (IsKeyPressed(KEY_ESCAPE) || (left_pressed && hit == META_GOAL_COUNT) ||
            (is_enter_pressed() && ui->goals_cursor == META_GOAL_COUNT)) {
            out.action = MENU_ACT_BACK;
            out.ui_clicked = left_pressed;
        }
        return out;
    }

    if (ui->scene == UI_SCENE_DAILY) {
        DailyLayout layout;
        render_daily_layout(&layout);
        int32_t hit = UI_HOVER_NONE;
        if (CheckCollisionPointRec(mouse, layout.start_rect)) {
            hit = 0;
        } else if (CheckCollisionPointRec(mouse, layout.back_rect)) {
            hit = 1;
        }
        const int32_t hover = pick_hover(ui, hit, moved);
        if (hover >= 0) {
            ui->daily_cursor = hover;
        }
        if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_RIGHT)) {
            ui->daily_cursor = 1 - ui->daily_cursor;
        }
        if (IsKeyPressed(KEY_ESCAPE) || (left_pressed && hit == 1) ||
            (is_enter_pressed() && ui->daily_cursor == 1)) {
            out.action = MENU_ACT_BACK;
            out.ui_clicked = left_pressed;
        } else if ((left_pressed && hit == 0) || is_enter_pressed()) {
            out.action = MENU_ACT_DAILY_START;
            out.ui_clicked = left_pressed;
        }
        return out;
    }

    if (ui->scene == UI_SCENE_BOKUAN) {
        BokuanLayout layout;
        render_bokuan_layout(&layout);
        const int32_t total = META_UPG_COUNT + META_RELIC_UNLOCK_COUNT;
        int32_t hit = UI_HOVER_NONE;
        for (int32_t i = 0; i < META_UPG_COUNT; ++i) {
            if (CheckCollisionPointRec(mouse, layout.upgrades[i])) {
                hit = i;
                break;
            }
        }
        if (hit == UI_HOVER_NONE) {
            for (int32_t s = 0; s < META_RELIC_UNLOCK_COUNT; ++s) {
                if (CheckCollisionPointRec(mouse, layout.relics[s])) {
                    hit = META_UPG_COUNT + s;
                    break;
                }
            }
        }
        if (hit == UI_HOVER_NONE && CheckCollisionPointRec(mouse, layout.back_rect)) {
            hit = total;
        }
        const int32_t hover = pick_hover(ui, hit, moved);
        if (hover >= 0) {
            ui->shop_cursor = hover;
        }

        if (IsKeyPressed(KEY_UP)) {
            ui->shop_cursor = menu_nav_bokuan(ui->shop_cursor, MENU_NAV_UP);
        } else if (IsKeyPressed(KEY_DOWN)) {
            ui->shop_cursor = menu_nav_bokuan(ui->shop_cursor, MENU_NAV_DOWN);
        } else if (IsKeyPressed(KEY_LEFT)) {
            ui->shop_cursor = menu_nav_bokuan(ui->shop_cursor, MENU_NAV_LEFT);
        } else if (IsKeyPressed(KEY_RIGHT)) {
            ui->shop_cursor = menu_nav_bokuan(ui->shop_cursor, MENU_NAV_RIGHT);
        }

        if (IsKeyPressed(KEY_ESCAPE) || (left_pressed && hit == total)) {
            out.action = MENU_ACT_BACK;
            out.ui_clicked = left_pressed;
            return out;
        }
        int32_t act_idx = -1;
        if (left_pressed && hit >= 0 && hit < total) {
            act_idx = hit;
            out.ui_clicked = true;
        } else if (is_enter_pressed()) {
            if (ui->shop_cursor == total) {
                out.action = MENU_ACT_BACK;
                return out;
            }
            act_idx = ui->shop_cursor;
        }
        if (act_idx >= 0 && act_idx < META_UPG_COUNT) {
            out.action = MENU_ACT_SHOP_BUY_UPG;
            out.arg = act_idx;
        } else if (act_idx >= META_UPG_COUNT && act_idx < total) {
            out.action = MENU_ACT_SHOP_BUY_RELIC;
            out.arg = act_idx - META_UPG_COUNT;
        }
        return out;
    }

    if (ui->scene == UI_SCENE_SETTINGS) {
        SettingsLayout layout;
        render_settings_layout(&layout);
        const int32_t focus_count =
            SETTINGS_ROW_COUNT + 3; /* 0..9 rows, 10 hints, 11 def, 12 back */
        const int32_t idx_hints = SETTINGS_ROW_COUNT;
        const int32_t idx_defaults = SETTINGS_ROW_COUNT + 1;
        const int32_t idx_back = SETTINGS_ROW_COUNT + 2;

        int32_t hit = UI_HOVER_NONE;
        for (int32_t i = 0; i < SETTINGS_ROW_COUNT; ++i) {
            if (CheckCollisionPointRec(mouse, layout.rows[i])) {
                hit = i;
                break;
            }
        }
        if (hit == UI_HOVER_NONE && CheckCollisionPointRec(mouse, layout.reset_hints_rect)) {
            hit = idx_hints;
        } else if (hit == UI_HOVER_NONE &&
                   CheckCollisionPointRec(mouse, layout.reset_defaults_rect)) {
            hit = idx_defaults;
        } else if (hit == UI_HOVER_NONE && CheckCollisionPointRec(mouse, layout.back_rect)) {
            hit = idx_back;
        }
        const int32_t hover = pick_hover(ui, hit, moved);
        if (hover >= 0) {
            ui->settings_cursor = hover;
        }

        if (IsKeyPressed(KEY_UP)) {
            ui->settings_cursor = (ui->settings_cursor + focus_count - 1) % focus_count;
        } else if (IsKeyPressed(KEY_DOWN)) {
            ui->settings_cursor = (ui->settings_cursor + 1) % focus_count;
        } else if (ui->settings_cursor == idx_hints && IsKeyPressed(KEY_RIGHT)) {
            ui->settings_cursor = idx_defaults;
        } else if (ui->settings_cursor == idx_defaults && IsKeyPressed(KEY_LEFT)) {
            ui->settings_cursor = idx_hints;
        }

        if (IsKeyPressed(KEY_ESCAPE) || (left_pressed && hit == idx_back) ||
            (is_enter_pressed() && ui->settings_cursor == idx_back)) {
            out.action = MENU_ACT_BACK;
            out.ui_clicked = left_pressed;
            return out;
        }
        if ((left_pressed && hit == idx_hints) ||
            (is_enter_pressed() && ui->settings_cursor == idx_hints)) {
            out.action = MENU_ACT_SETTINGS_RESET_HINTS;
            out.ui_clicked = left_pressed;
            return out;
        }
        if ((left_pressed && hit == idx_defaults) ||
            (is_enter_pressed() && ui->settings_cursor == idx_defaults)) {
            out.action = MENU_ACT_SETTINGS_RESET_DEFAULTS;
            out.ui_clicked = left_pressed;
            return out;
        }

        if (left_pressed && hit >= 0 && hit < SETTINGS_ROW_COUNT) {
            out.ui_clicked = true;
            ui->settings_cursor = hit;
            if (CheckCollisionPointRec(mouse, layout.minus_rects[hit])) {
                out.action = MENU_ACT_SETTINGS_CHANGE;
                out.arg = hit;
                out.delta = -1;
            } else if (CheckCollisionPointRec(mouse, layout.plus_rects[hit]) || hit >= 3) {
                out.action = MENU_ACT_SETTINGS_CHANGE;
                out.arg = hit;
                out.delta = 1;
            }
            return out;
        }

        if (ui->settings_cursor >= 0 && ui->settings_cursor < SETTINGS_ROW_COUNT) {
            if (IsKeyPressed(KEY_LEFT)) {
                out.action = MENU_ACT_SETTINGS_CHANGE;
                out.arg = ui->settings_cursor;
                out.delta = -1;
            } else if (IsKeyPressed(KEY_RIGHT) || is_enter_pressed()) {
                out.action = MENU_ACT_SETTINGS_CHANGE;
                out.arg = ui->settings_cursor;
                out.delta = 1;
            }
        }
        return out;
    }

    /* UI_SCENE_RUN */
    if (g != NULL && !ui->paused && IsKeyPressed(KEY_R) &&
        (g->phase == RUN_PHASE_SHRINE_BREAK || g->phase == RUN_PHASE_GAME_OVER ||
         g->phase == RUN_PHASE_VICTORY)) {
        out.action = MENU_ACT_INSTANT_RETRY;
        return out;
    }
    if (g != NULL && (g->phase == RUN_PHASE_VICTORY || g->phase == RUN_PHASE_GAME_OVER)) {
        const bool show_endless = render_result_offers_endless(g);
        ResultLayout layout;
        render_result_layout(show_endless, &layout);
        int32_t hit = UI_HOVER_NONE;
        if (layout.has_endless && CheckCollisionPointRec(mouse, layout.endless_rect)) {
            hit = MENU_RESULT_ENDLESS;
        } else if (CheckCollisionPointRec(mouse, layout.lobby_rect)) {
            hit = MENU_RESULT_LOBBY;
        } else if (CheckCollisionPointRec(mouse, layout.retry_rect)) {
            hit = MENU_RESULT_RETRY;
        }
        if (!layout.has_endless && ui->result_cursor == MENU_RESULT_ENDLESS) {
            ui->result_cursor = MENU_RESULT_LOBBY;
        }
        const int32_t hover = pick_hover(ui, hit, moved);
        if (hover >= 0) {
            ui->result_cursor = hover;
        }
        if (IsKeyPressed(KEY_LEFT)) {
            ui->result_cursor =
                menu_nav_result(ui->result_cursor, layout.has_endless, MENU_NAV_LEFT);
        } else if (IsKeyPressed(KEY_RIGHT)) {
            ui->result_cursor =
                menu_nav_result(ui->result_cursor, layout.has_endless, MENU_NAV_RIGHT);
        }

        int32_t pick = -1;
        if (left_pressed && hit >= 0) {
            pick = hit;
            out.ui_clicked = true;
        } else if (is_enter_pressed()) {
            pick = ui->result_cursor;
        } else if (IsKeyPressed(KEY_ESCAPE)) {
            pick = MENU_RESULT_LOBBY;
        }
        if (pick == MENU_RESULT_ENDLESS && layout.has_endless) {
            out.action = MENU_ACT_RESULT_ENDLESS;
        } else if (pick == MENU_RESULT_RETRY) {
            out.action = MENU_ACT_RESULT_RETRY;
        } else if (pick == MENU_RESULT_LOBBY) {
            out.action = MENU_ACT_RESULT_LOBBY;
        }
        return out;
    }

    if (ui->paused) {
        PauseLayout layout;
        render_pause_layout(&layout);
        if (ui->pause_confirm != PAUSE_CONFIRM_NONE) {
            int32_t hit = UI_HOVER_NONE;
            if (CheckCollisionPointRec(mouse, layout.confirm_yes)) {
                hit = 0;
            } else if (CheckCollisionPointRec(mouse, layout.confirm_no)) {
                hit = 1;
            }
            const int32_t hover = pick_hover(ui, hit, moved);
            if (hover >= 0) {
                ui->confirm_cursor = hover;
            }
            if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_RIGHT)) {
                ui->confirm_cursor = 1 - ui->confirm_cursor;
            }
            if (IsKeyPressed(KEY_ESCAPE) || (left_pressed && hit == 1)) {
                out.action = MENU_ACT_CONFIRM_NO;
                out.ui_clicked = left_pressed;
            } else if (left_pressed && hit == 0) {
                out.action = MENU_ACT_CONFIRM_YES;
                out.ui_clicked = true;
            } else if (is_enter_pressed()) {
                out.action = ui->confirm_cursor == 0 ? MENU_ACT_CONFIRM_YES : MENU_ACT_CONFIRM_NO;
            }
            return out;
        }

        int32_t hit = UI_HOVER_NONE;
        for (int32_t i = 0; i < 4; ++i) {
            if (CheckCollisionPointRec(mouse, layout.items[i])) {
                hit = i;
                break;
            }
        }
        const int32_t hover = pick_hover(ui, hit, moved);
        if (hover >= 0) {
            ui->pause_cursor = hover;
        }
        if (IsKeyPressed(KEY_UP)) {
            ui->pause_cursor = (ui->pause_cursor + 3) % 4;
        } else if (IsKeyPressed(KEY_DOWN)) {
            ui->pause_cursor = (ui->pause_cursor + 1) % 4;
        }

        int32_t pick = -1;
        if (IsKeyPressed(KEY_ESCAPE)) {
            pick = 0;
        } else if (left_pressed && hit >= 0) {
            pick = hit;
            out.ui_clicked = true;
        } else if (is_enter_pressed()) {
            pick = ui->pause_cursor;
        } else if (IsKeyPressed(KEY_ONE)) {
            pick = 0;
        } else if (IsKeyPressed(KEY_TWO)) {
            pick = 1;
        } else if (IsKeyPressed(KEY_THREE)) {
            pick = 2;
        } else if (IsKeyPressed(KEY_FOUR)) {
            pick = 3;
        }

        if (pick == 0) {
            out.action = MENU_ACT_PAUSE_RESUME;
        } else if (pick == 1) {
            out.action = MENU_ACT_PAUSE_RESTART;
        } else if (pick == 2) {
            out.action = MENU_ACT_PAUSE_SETTINGS;
        } else if (pick == 3) {
            out.action = MENU_ACT_PAUSE_LOBBY;
        }
        return out;
    }

    if (IsKeyPressed(KEY_ESCAPE)) {
        out.action = MENU_ACT_TOGGLE_PAUSE;
    } else if (g != NULL && g->phase == RUN_PHASE_ACT_TRANSITION && g->phase_t >= 0.35f &&
               (left_pressed || is_enter_pressed() || IsKeyPressed(KEY_SPACE))) {
        out.action = MENU_ACT_SKIP_ACT_TITLE;
        out.ui_clicked = left_pressed;
    }
    return out;
}
