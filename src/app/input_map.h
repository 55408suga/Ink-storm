#ifndef INK_APP_INPUT_MAP_H
#define INK_APP_INPUT_MAP_H

#include "game.h"
#include "input_latch.h"
#include "ui_view.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    MENU_ACT_NONE = 0,
    MENU_ACT_TOGGLE_PAUSE,
    MENU_ACT_LOBBY_SORTIE,
    MENU_ACT_LOBBY_DAILY,
    MENU_ACT_LOBBY_GOALS,
    MENU_ACT_LOBBY_GUIDE,
    MENU_ACT_LOBBY_BOKUAN,
    MENU_ACT_LOBBY_SETTINGS,
    MENU_ACT_LOBBY_QUIT,
    MENU_ACT_GUIDE_PREV,
    MENU_ACT_GUIDE_NEXT,
    MENU_ACT_GUIDE_JUMP,
    MENU_ACT_BRUSH_PICK,
    MENU_ACT_RANK_CHANGE, /* delta: -1 or +1 */
    MENU_ACT_DAILY_START,
    MENU_ACT_BACK,
    MENU_ACT_SHOP_BUY_UPG,
    MENU_ACT_SHOP_BUY_RELIC,
    MENU_ACT_SETTINGS_CHANGE,
    MENU_ACT_SETTINGS_RESET_HINTS,
    MENU_ACT_SETTINGS_RESET_DEFAULTS,
    MENU_ACT_PAUSE_RESUME,
    MENU_ACT_PAUSE_RESTART,
    MENU_ACT_PAUSE_SETTINGS,
    MENU_ACT_PAUSE_LOBBY,
    MENU_ACT_CONFIRM_YES,
    MENU_ACT_CONFIRM_NO,
    MENU_ACT_RESULT_ENDLESS,
    MENU_ACT_RESULT_LOBBY,
    MENU_ACT_RESULT_RETRY,
    MENU_ACT_INSTANT_RETRY, /* [R] from the moment the shrine breaks, without waiting for a scroll
                             */
    MENU_ACT_SKIP_ACT_TITLE
} MenuAction;

typedef struct {
    MenuAction action;
    int32_t arg;
    int32_t delta;
    float mouse_x, mouse_y;
    bool left_down;
    bool out_of_canvas;
    bool ui_clicked;
    bool lobby_paint;
    bool lobby_stroke_started;
    bool lobby_cyclone;
    bool lobby_cyclone_ccw;
    bool lobby_gale;
    int32_t lobby_brush_step;
} MenuInput;

RawInput input_map_read(const GameState *g, UiView *ui, bool reward_ready);
MenuInput input_map_read_menu(const GameState *g, UiView *ui);

#endif
