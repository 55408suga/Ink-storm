#include "menu_nav.h"

#include "meta.h"

#include <math.h>
#include <stddef.h>

bool menu_pointer_track(UiPointer *p, float x, float y)
{
    if (p == NULL) {
        return false;
    }
    const bool moved = !p->valid || fabsf(x - p->x) > 0.5f || fabsf(y - p->y) > 0.5f;
    p->x = x;
    p->y = y;
    p->valid = true;
    return moved;
}

/* Re-baseline the tracked logical pointer after a viewport rescale (fullscreen toggle or window
 * resize) without triggering synthetic motion or lifting keyboard hover suppression. */
void menu_pointer_rebase(UiPointer *p, float x, float y)
{
    if (p == NULL) {
        return;
    }
    p->x = x;
    p->y = y;
    p->valid = true;
}

/* A menu or dialog that opens under a resting mouse must keep its default focus (e.g. "No" in a
 * confirmation); hover only takes over once the pointer actually moves inside the new context. */
void menu_pointer_enter_context(UiPointer *p, int32_t context)
{
    if (p != NULL && p->context != context) {
        p->context = context;
        p->hover_suppressed = true;
    }
}

/* A resting mouse keeps re-reporting the same hit every frame; once the keyboard takes over, that
 * stale hover must not snap the cursor back until the mouse actually moves again. */
int32_t menu_pointer_visible_hover(UiPointer *p, int32_t hit, bool moved, bool nav_key)
{
    if (p == NULL) {
        return hit;
    }
    if (nav_key) {
        p->hover_suppressed = true;
    } else if (moved) {
        p->hover_suppressed = false;
    }
    return p->hover_suppressed ? UI_HOVER_NONE : hit;
}

int32_t menu_nav_bokuan(int32_t cursor, MenuNavKey key)
{
    const int32_t upg_n = META_UPG_COUNT;
    const int32_t relic_n = META_RELIC_UNLOCK_COUNT;
    const int32_t back = upg_n + relic_n;
    if (cursor < 0 || cursor > back) {
        return 0;
    }
    if (cursor == back) {
        return key == MENU_NAV_UP ? upg_n - 1 : (key == MENU_NAV_DOWN ? 0 : back);
    }
    if (cursor < upg_n) {
        switch (key) {
        case MENU_NAV_UP:
            return cursor > 0 ? cursor - 1 : back;
        case MENU_NAV_DOWN:
            return cursor + 1 < upg_n ? cursor + 1 : back;
        case MENU_NAV_RIGHT: {
            const int32_t last_row = (relic_n - 1) / 2;
            const int32_t row = cursor < last_row ? cursor : last_row;
            return upg_n + row * 2;
        }
        case MENU_NAV_LEFT:
        default:
            return cursor;
        }
    }
    const int32_t s = cursor - upg_n;
    const int32_t col = s % 2;
    const int32_t row = s / 2;
    switch (key) {
    case MENU_NAV_UP:
        return s >= 2 ? cursor - 2 : back;
    case MENU_NAV_DOWN:
        return s + 2 < relic_n ? cursor + 2 : back;
    case MENU_NAV_LEFT:
        return col == 1 ? cursor - 1 : (row < upg_n ? row : upg_n - 1);
    case MENU_NAV_RIGHT:
    default:
        return (col == 0 && s + 1 < relic_n) ? cursor + 1 : cursor;
    }
}

/* Four columns of goals with the back button under all of them. */
int32_t menu_nav_goals(int32_t cursor, MenuNavKey key)
{
    const int32_t rows = META_GOALS_PER_CATEGORY;
    const int32_t back = META_GOAL_COUNT;
    if (cursor < 0 || cursor > back) {
        return 0;
    }
    if (cursor == back) {
        return key == MENU_NAV_UP ? rows - 1 : (key == MENU_NAV_DOWN ? 0 : back);
    }
    const int32_t col = cursor / rows;
    const int32_t row = cursor % rows;
    switch (key) {
    case MENU_NAV_UP:
        return row > 0 ? cursor - 1 : back;
    case MENU_NAV_DOWN:
        return row + 1 < rows ? cursor + 1 : back;
    case MENU_NAV_LEFT:
        return col > 0 ? cursor - rows : cursor;
    case MENU_NAV_RIGHT:
    default:
        return col + 1 < META_GOAL_CAT_COUNT ? cursor + rows : cursor;
    }
}

int32_t menu_nav_result(int32_t cursor, bool has_endless, MenuNavKey key)
{
    static const int32_t k_with_endless[3] = {MENU_RESULT_ENDLESS, MENU_RESULT_LOBBY,
                                              MENU_RESULT_RETRY};
    static const int32_t k_plain[2] = {MENU_RESULT_LOBBY, MENU_RESULT_RETRY};
    const int32_t *order = has_endless ? k_with_endless : k_plain;
    const int32_t n = has_endless ? 3 : 2;
    int32_t pos = -1;
    for (int32_t i = 0; i < n; ++i) {
        if (order[i] == cursor) {
            pos = i;
        }
    }
    if (pos < 0) {
        return MENU_RESULT_LOBBY;
    }
    if (key == MENU_NAV_LEFT) {
        pos = (pos + n - 1) % n;
    } else if (key == MENU_NAV_RIGHT) {
        pos = (pos + 1) % n;
    }
    return order[pos];
}

int32_t menu_nav_guide_page(int32_t page, int32_t delta)
{
    int64_t next = (int64_t)page + (int64_t)delta;
    if (next < 0) {
        next = 0;
    } else if (next >= GUIDE_SLIDE_COUNT) {
        next = GUIDE_SLIDE_COUNT - 1;
    }
    return (int32_t)next;
}

MenuAction menu_nav_guide_enter_action(int32_t page)
{
    return page >= GUIDE_SLIDE_COUNT - 1 ? MENU_ACT_BACK : MENU_ACT_GUIDE_NEXT;
}

int32_t menu_nav_guide_digit_page(int32_t digit_1_based)
{
    if (digit_1_based < 1 || digit_1_based > GUIDE_SLIDE_COUNT) {
        return -1;
    }
    return digit_1_based - 1;
}

/* A Lobby test stroke may only begin on open canvas, but once begun it keeps painting while the
 * drag crosses buttons, and the press that started it never doubles as a button click. */
bool menu_lobby_stroke_gate(bool *active, bool pressed, bool down, bool press_on_ui)
{
    if (active == NULL) {
        return false;
    }
    if (!down) {
        *active = false;
    } else if (pressed) {
        *active = !press_on_ui;
    }
    return *active;
}

bool menu_action_ends_frame(MenuAction action) { return action != MENU_ACT_NONE; }

/* Auto-pause live combat when the window loses focus. If focus drops during a transient
 * non-playing run phase (e.g. act transition, wave aftermath, or reward), keep *was_focused
 * armed so combat pauses immediately upon entering RUN_PHASE_PLAYING unless focus returns. */
bool app_should_autopause_on_blur(bool *was_focused, bool is_focused, UiScene scene, RunPhase phase,
                                  bool paused)
{
    if (was_focused == NULL) {
        return false;
    }
    if (is_focused) {
        *was_focused = true;
        return false;
    }
    if (scene != UI_SCENE_RUN || paused || phase == RUN_PHASE_SHRINE_BREAK ||
        phase == RUN_PHASE_VICTORY || phase == RUN_PHASE_GAME_OVER) {
        *was_focused = false;
        return false;
    }
    if (*was_focused && phase == RUN_PHASE_PLAYING) {
        *was_focused = false;
        return true;
    }
    return false;
}
