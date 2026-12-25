#include "app_loop.h"

#include "audio_out.h"
#include "core.h"
#include "daily_date.h"
#include "frame_clock.h"
#include "hint_queue.h"
#include "input_latch.h"
#include "input_map.h"
#include "menu_nav.h"
#include "motion_lerp.h"
#include "paths.h"
#include "raylib.h"
#include "save.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    MetaState meta;
    AudioState *audio;
    char save_path[PATH_MAX];
    bool save_enabled;
    bool save_dirty;
    bool cli_use_post;
    bool allow_fullscreen;
    bool quit_requested;
    bool was_focused;
    UiView ui;

    HintQueue hints;

    uint32_t goals_noticed; /* goals this run already announced, bit per MetaGoalId */
    uint32_t goals_queued;
} AppRunContext;

/* GetMonitorRefreshRate is a round trip to the X server (0.6 ms, up to 3 ms), so it is asked only
 * now and then instead of every frame. */
static const int k_rate_check_frames = 2 * INK_TICK_HZ;

static void play_ui_cue(AudioState *audio, AudioUiCue cue)
{
    audio_out_lock();
    audio_trigger_ui_cue(audio, cue);
    audio_out_unlock();
}

static void play_ui_stamp(AudioState *audio)
{
    audio_out_lock();
    audio_trigger_ui_stamp(audio);
    audio_out_unlock();
}

static void set_audio_paused(AudioState *audio, bool paused)
{
    audio_out_lock();
    audio_set_paused(audio, paused);
    audio_out_unlock();
}

static void enter_pause_menu(AppRunContext *ctx, AudioState *audio, InputLatch *latch)
{
    play_ui_cue(audio, AUDIO_UI_CLICK);
    ctx->ui.paused = true;
    ctx->ui.pause_cursor = 0;
    ctx->ui.pause_confirm = PAUSE_CONFIRM_NONE;
    ctx->ui.hover_choice = UI_HOVER_NONE;
    input_latch_clear_skills(latch);
    set_audio_paused(audio, true);
}

static void consume_run_audio(AudioState *audio, const GameState *game)
{
    audio_out_lock();
    audio_consume_events(audio, game);
    audio_out_unlock();
}

static void sync_meta_view(AppRunContext *ctx)
{
    ctx->ui.meta_view = ctx->meta;
    ctx->ui.shake_scale = ctx->meta.settings.shake_scale;
    ctx->ui.reduce_flash = ctx->meta.settings.reduce_flash;
    ctx->ui.cursor_scale = ctx->meta.settings.cursor_scale;
}

static bool is_window_fullscreen_any(void)
{
    return IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE) || IsWindowFullscreen();
}

static bool is_fullscreen_hotkey_pressed(void)
{
    if (IsKeyPressed(KEY_F11)) {
        return true;
    }
    const bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
    return alt && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER));
}

static bool apply_window_fullscreen(AppRunContext *ctx, bool want_fullscreen)
{
    if (!ctx->allow_fullscreen) {
        return true;
    }
    const bool cur = is_window_fullscreen_any();
    if (cur == want_fullscreen) {
        return true;
    }
    if (IsWindowFullscreen()) {
        ToggleFullscreen();
    } else {
        ToggleBorderlessWindowed();
    }
    const bool actual = is_window_fullscreen_any();
    ctx->meta.settings.fullscreen = actual;
    /* Mode switches can momentarily dip WM focus; re-sync so combat does not auto-pause. */
    ctx->was_focused = IsWindowFocused();
    return actual == want_fullscreen;
}

static void apply_all_settings(AppRunContext *ctx, RenderState *render, AudioState *audio)
{
    const SettingsState *st = &ctx->meta.settings;
    audio_out_lock();
    audio_set_volumes(audio, st->master_vol, st->bgm_vol, st->se_vol);
    audio_out_unlock();
    (void)apply_window_fullscreen(ctx, st->fullscreen);
    render_set_post_enabled(render, ctx->cli_use_post && st->post_shader_on);
    render_set_lang_mode(render, (UiLangMode)st->ui_lang);
    sync_meta_view(ctx);
}

static uint64_t next_run_seed(const MetaState *meta)
{
    uint64_t s = UINT64_C(0x494e4b53544f524d) ^ (uint64_t)meta->runs_played;
    return ink_rng_next(&s);
}

static void clear_hint_queue(AppRunContext *ctx)
{
    hint_queue_clear(&ctx->hints);
    ctx->ui.active_hint = HINT_STROKE;
    ctx->ui.active_hint_t = 0.0f;
    ctx->ui.reward_hint = HINT_STROKE;
}

static void persist_meta(AppRunContext *ctx)
{
    if (!save_persist_meta(ctx->save_path, ctx->save_enabled, &ctx->meta, &ctx->save_dirty, NULL)) {
        fprintf(stderr, "INKSTORM: failed to write save file '%s'\n", ctx->save_path);
    }
}

static void flush_dirty_save(AppRunContext *ctx)
{
    if (!save_retry_if_dirty(ctx->save_path, ctx->save_enabled, &ctx->meta, &ctx->save_dirty,
                             NULL)) {
        fprintf(stderr, "INKSTORM: failed to write save file '%s'\n", ctx->save_path);
    }
}

static void begin_run(AppRunContext *ctx, GameState *game, RenderState *render, AudioState *audio,
                      const RunConfig *cfg)
{
    game_init(game, cfg);
    render_reset_vfx(render, cfg->seed);
    render_invalidate_fluid_cache(render);
    ctx->ui.scene = UI_SCENE_RUN;
    ctx->ui.paused = false;
    ctx->ui.pause_confirm = PAUSE_CONFIRM_NONE;
    ctx->ui.settled = false;
    ctx->ui.settle_preview = false;
    ctx->ui.settle = (MetaSettleBreakdown){0};
    ctx->ui.hover_choice = UI_HOVER_NONE;
    ctx->ui.result_cursor = MENU_RESULT_RETRY;
    ctx->ui.reward_hint = HINT_STROKE;
    ctx->ui.toast = (UiToast){0};
    if (game->run.upgrade_count > 0) {
        ctx->ui.toast = (UiToast){.kind = UI_TOAST_START_CARD, .t = UI_TOAST_SECONDS};
    }
    /* Feats an older save already holds are paid at settlement, not announced as new. */
    ctx->goals_noticed = meta_goals_reached(&ctx->meta, &(MetaRunResult){0});
    ctx->goals_queued = 0u;
    clear_hint_queue(ctx);
    sync_meta_view(ctx);
    if (audio != NULL) {
        audio_out_lock();
        audio_set_paused(audio, false);
        audio_set_lobby_mode(audio, false);
        audio_out_unlock();
    }
}

static void start_new_run(AppRunContext *ctx, GameState *game, RenderState *render,
                          AudioState *audio, BrushStyleId brush)
{
    flush_dirty_save(ctx);
    const RunConfig cfg = meta_build_run_config(&ctx->meta, brush, next_run_seed(&ctx->meta));
    ctx->ui.selected_brush = cfg.brush_style;
    begin_run(ctx, game, render, audio, &cfg);
}

static void start_daily_run(AppRunContext *ctx, GameState *game, RenderState *render,
                            AudioState *audio, int32_t date)
{
    meta_open_daily(&ctx->meta, date);
    flush_dirty_save(ctx);
    const RunConfig cfg = meta_daily_run_config(ctx->meta.daily_date);
    begin_run(ctx, game, render, audio, &cfg);
}

/* A daily run restarts on the scroll it was opened from, even when midnight passed meanwhile. */
static void start_same_run_again(AppRunContext *ctx, GameState *game, RenderState *render,
                                 AudioState *audio)
{
    if (game->config.daily) {
        start_daily_run(ctx, game, render, audio, ctx->meta.daily_date);
    } else {
        start_new_run(ctx, game, render, audio, ctx->ui.selected_brush);
    }
}

static void enter_lobby_scene(AppRunContext *ctx, GameState *game, RenderState *render,
                              AudioState *audio)
{
    flush_dirty_save(ctx);
    ctx->ui.scene = UI_SCENE_TITLE_LOBBY;
    ctx->ui.paused = false;
    ctx->ui.pause_confirm = PAUSE_CONFIRM_NONE;
    ctx->ui.hover_choice = UI_HOVER_NONE;
    ctx->ui.lobby_stroke_active = false;
    ctx->ui.daily_today = daily_date_today();
    clear_hint_queue(ctx);
    const RunConfig sandbox_cfg =
        meta_build_run_config(&ctx->meta, ctx->ui.selected_brush, UINT64_C(1));
    game_init_sandbox(game, &sandbox_cfg);
    render_reset_vfx(render, UINT64_C(1));
    render_invalidate_fluid_cache(render);
    sync_meta_view(ctx);
    if (audio != NULL) {
        audio_out_lock();
        audio_set_paused(audio, false);
        audio_set_lobby_mode(audio, true);
        audio_out_unlock();
    }
}

static void consume_hint_events(AppRunContext *ctx, const GameState *game)
{
    const int32_t count = game->event_count > GAME_MAX_EVENTS ? GAME_MAX_EVENTS : game->event_count;
    for (int32_t i = 0; i < count; ++i) {
        const GameEvent *ev = &game->events[i];
        if (ev->type != EV_HINT_TRIGGER) {
            continue;
        }
        const int32_t raw_id = ev->value;
        if (raw_id < 0 || raw_id >= HINT_COUNT) {
            continue;
        }
        const HintId id = (HintId)raw_id;
        const bool showing = ctx->ui.active_hint == id && ctx->ui.active_hint_t > 0.0f;
        if (!ctx->meta.settings.hints_on || meta_is_hint_seen(&ctx->meta, (uint32_t)raw_id) ||
            showing) {
            continue;
        }
        /* These explain the offer on screen, where the combat hint strip is hidden. */
        if (id == HINT_OMEN || id == HINT_OUGI) {
            ctx->ui.reward_hint = id;
            meta_mark_hint_seen(&ctx->meta, (uint32_t)raw_id);
            sync_meta_view(ctx);
            persist_meta(ctx);
            continue;
        }
        (void)hint_queue_push(&ctx->hints, id);
    }
}

static bool hint_strip_visible(const AppRunContext *ctx, const GameState *game)
{
    return !ctx->ui.paused && game->phase != RUN_PHASE_REWARD && game->phase != RUN_PHASE_VICTORY &&
           game->phase != RUN_PHASE_GAME_OVER && game->phase != RUN_PHASE_WAVE_AFTERMATH;
}

/* A hint counts as seen only once it is actually on screen. */
static void step_hint_queue(AppRunContext *ctx, const GameState *game, float dt)
{
    const int32_t started =
        hint_queue_step_enabled(&ctx->hints, &ctx->ui.active_hint, &ctx->ui.active_hint_t, dt,
                                hint_strip_visible(ctx, game), ctx->meta.settings.hints_on);
    if (started >= 0) {
        meta_mark_hint_seen(&ctx->meta, (uint32_t)started);
        sync_meta_view(ctx);
        persist_meta(ctx);
    }
}

static void show_settlement(AppRunContext *ctx, const MetaSettleBreakdown *br)
{
    ctx->ui.settled = true;
    ctx->ui.settle_preview = false;
    ctx->ui.settle = *br;
    ctx->ui.crystals_after = ctx->meta.ink_crystals;
    ctx->ui.result_meta = ctx->meta;
    sync_meta_view(ctx);
}

static void settle_run_now(AppRunContext *ctx, GameState *game)
{
    MetaSettleBreakdown br = {0};
    if (meta_settle_run(&ctx->meta, game, &br)) {
        show_settlement(ctx, &br);
        persist_meta(ctx);
    }
}

static void settle_victory_if_pending(AppRunContext *ctx, GameState *game)
{
    if (game->phase == RUN_PHASE_VICTORY && !game->run.run_settled) {
        settle_run_now(ctx, game);
    }
}

static void show_next_goal_toast(AppRunContext *ctx, const MetaRunResult *res)
{
    int32_t id = 0;
    while (id < META_GOAL_COUNT && (ctx->goals_queued & (UINT32_C(1) << (unsigned)id)) == 0u) {
        ++id;
    }
    if (id >= META_GOAL_COUNT) {
        return;
    }
    ctx->goals_queued &= ~(UINT32_C(1) << (unsigned)id);
    MetaState after;
    MetaGoalId next = META_GOAL_COUNT;
    (void)meta_preview_settlement(&ctx->meta, res, &after);
    (void)meta_nearest_goals(&after, &next, 1);
    play_ui_cue(ctx->audio, AUDIO_UI_GOAL);
    ctx->ui.toast = (UiToast){.kind = UI_TOAST_GOAL,
                              .arg = id,
                              .t = UI_TOAST_SECONDS,
                              .next = (int32_t)next,
                              .next_have = meta_goal_progress(&after, next)};
}

/* Goals reached mid-run are announced at once and paid when the run settles. Notices wait while a
 * reward screen covers them. */
static void step_goal_toasts(AppRunContext *ctx, const GameState *game)
{
    enum { CHECK_TICKS = 15 };
    if (game->phase == RUN_PHASE_REWARD || game->run.run_settled) {
        return;
    }
    if (ctx->ui.toast.t > 0.0f) {
        ctx->ui.toast.t = fmaxf(0.0f, ctx->ui.toast.t - INK_FIXED_DT);
    }
    if (game->ticks % CHECK_TICKS != 0u) {
        return;
    }
    const MetaRunResult res = game_run_result(game);
    const uint32_t fresh = meta_goals_reached(&ctx->meta, &res) & ~ctx->goals_noticed;
    ctx->goals_noticed |= fresh;
    ctx->goals_queued |= fresh;
    if (ctx->ui.toast.t <= 0.0f) {
        show_next_goal_toast(ctx, &res);
    }
}

static void drop_stale_reward_hint(AppRunContext *ctx, const GameState *game)
{
    const RewardOffer *offer = &game->run.reward;
    const bool fits = game->phase == RUN_PHASE_REWARD &&
                      (ctx->ui.reward_hint == HINT_OMEN ? offer->kind == REWARD_KIND_OMEN
                                                        : offer->choice_is_ougi[0]);
    if (!fits) {
        ctx->ui.reward_hint = HINT_STROKE;
    }
}

static void app_after_tick(AppRunContext *ctx, GameState *game)
{
    consume_hint_events(ctx, game);
    drop_stale_reward_hint(ctx, game);
    step_goal_toasts(ctx, game);
    if (render_result_offers_endless(game)) {
        /* Deferred settlement: preview crystals without committing so player may enter Endless */
        const MetaRunResult res = game_run_result(game);
        if (!ctx->ui.settle_preview) {
            ctx->ui.result_cursor = MENU_RESULT_ENDLESS;
        }
        ctx->ui.settle = meta_preview_settlement(&ctx->meta, &res, &ctx->ui.result_meta);
        ctx->ui.settle_preview = true;
        ctx->ui.settled = false;
        ctx->ui.crystals_after = ctx->ui.result_meta.ink_crystals;
    } else if ((game->phase == RUN_PHASE_GAME_OVER || game->phase == RUN_PHASE_VICTORY) &&
               !game->run.run_settled) {
        settle_run_now(ctx, game);
    }
}

/* Runs a phase that takes no input to its end at once, so nobody has to sit through it twice. */
static void fast_forward_phase(AppRunContext *ctx, GameState *game, RenderState *render,
                               AudioState *audio, RunPhase phase, float until_s)
{
    enum { MAX_TICKS = 4 * INK_TICK_HZ };
    for (int t = 0; t < MAX_TICKS && game->phase == phase && game->phase_t < until_s; ++t) {
        game_step(game, NULL, NULL);
        consume_run_audio(audio, game);
        render_consume_events(render, game);
        render_update_vfx(render, game, INK_FIXED_DT);
        app_after_tick(ctx, game);
    }
}

static bool is_active_run_scene(const UiView *ui)
{
    return ui->scene == UI_SCENE_RUN ||
           (ui->scene == UI_SCENE_SETTINGS && ui->settings_return_scene == UI_SCENE_RUN);
}

static void finish_current_run_on_leave(AppRunContext *ctx, GameState *game)
{
    MetaSettleBreakdown br = {0};
    if (save_resolve_and_settle_run(&ctx->meta, game, &br)) {
        show_settlement(ctx, &br);
        persist_meta(ctx);
    }
}

static void app_finish_run_on_exit(AppRunContext *ctx, GameState *game)
{
    MetaSettleBreakdown br = {0};
    const bool was_settled = game != NULL && game->run.run_settled;
    if (!save_finish_run_on_exit(ctx->save_path, ctx->save_enabled, &ctx->meta, &ctx->save_dirty,
                                 game, is_active_run_scene(&ctx->ui), &br, NULL)) {
        fprintf(stderr, "INKSTORM: failed to write save file '%s'\n", ctx->save_path);
    }
    if (!was_settled && game != NULL && game->run.run_settled) {
        show_settlement(ctx, &br);
    }
}

static void init_save_context(AppRunContext *ctx, const CliOptions *opts)
{
    meta_init_default(&ctx->meta);
    ctx->save_path[0] = '\0';
    ctx->save_enabled = (opts->save_mode != SAVE_MODE_DISABLED);
    if (!ctx->save_enabled) {
        return;
    }

    char exe_dir[PATH_MAX];
    const char *exe_arg = app_executable_dir(exe_dir, sizeof exe_dir) ? exe_dir : NULL;
    const char *explicit_p = opts->save_mode == SAVE_MODE_EXPLICIT ? opts->save_path : NULL;
#ifdef _WIN32
    const char *data_home = getenv("LOCALAPPDATA");
    if (data_home == NULL || data_home[0] == '\0') {
        data_home = getenv("APPDATA");
    }
    const char *home_dir = getenv("USERPROFILE");
#else
    const char *data_home = getenv("XDG_DATA_HOME");
    const char *home_dir = getenv("HOME");
#endif
    if (!save_resolve_path(explicit_p, data_home, home_dir, exe_arg, ctx->save_path,
                           sizeof ctx->save_path)) {
        fputs("INKSTORM: unable to resolve save path; running without save\n", stderr);
        ctx->save_enabled = false;
        return;
    }

    const SaveLoadResult res = save_load(ctx->save_path, &ctx->meta);
    if (res == SAVE_LOAD_CORRUPT || res == SAVE_LOAD_IO_ERROR) {
        fprintf(stderr, "INKSTORM: save file '%s' unreadable (%s); using defaults\n",
                ctx->save_path, res == SAVE_LOAD_CORRUPT ? "corrupt" : "io error");
        char bak_path[PATH_MAX];
        const SaveBackupResult kept =
            save_backup_unreadable(ctx->save_path, bak_path, sizeof bak_path);
        if (kept == SAVE_BACKUP_FAILED) {
            /* Without a verified copy, writing defaults would destroy the only record of the run
             * history, so this session plays without saving instead. */
            fprintf(stderr,
                    "INKSTORM: could not back up the unreadable save; saving is disabled for "
                    "this session to keep '%s' intact\n",
                    ctx->save_path);
            ctx->save_enabled = false;
        } else if (kept == SAVE_BACKUP_CREATED) {
            fprintf(stderr, "INKSTORM: kept a copy of the unreadable save at '%s'\n", bak_path);
        }
    }
}

static void apply_settings_change(AppRunContext *ctx, RenderState *render, AudioState *audio,
                                  int32_t row, int32_t delta)
{
    SettingsState *st = &ctx->meta.settings;
    if (row == 0) {
        const int v = (int)st->master_vol + delta * 10;
        st->master_vol = (uint8_t)(v < 0 ? 0 : (v > 100 ? 100 : v));
    } else if (row == 1) {
        const int v = (int)st->bgm_vol + delta * 10;
        st->bgm_vol = (uint8_t)(v < 0 ? 0 : (v > 100 ? 100 : v));
    } else if (row == 2) {
        const int v = (int)st->se_vol + delta * 10;
        st->se_vol = (uint8_t)(v < 0 ? 0 : (v > 100 ? 100 : v));
    } else if (row == 3) {
        const bool want = !st->fullscreen;
        st->fullscreen = want;
        if (!apply_window_fullscreen(ctx, want)) {
            sync_meta_view(ctx);
            play_ui_cue(audio, AUDIO_UI_DENY);
            return;
        }
    } else if (row == 4) {
        if (!ctx->cli_use_post || !render_post_available(render)) {
            play_ui_cue(audio, AUDIO_UI_DENY);
            return;
        }
        st->post_shader_on = !st->post_shader_on;
    } else if (row == 5) {
        if (delta > 0) {
            st->shake_scale = st->shake_scale == 0 ? 50 : (st->shake_scale == 50 ? 100 : 0);
        } else {
            st->shake_scale = st->shake_scale == 100 ? 50 : (st->shake_scale == 50 ? 0 : 100);
        }
    } else if (row == 6) {
        st->hints_on = !st->hints_on;
        if (!st->hints_on) {
            clear_hint_queue(ctx);
        }
    } else if (row == 7) {
        const int next_lang =
            ((int)st->ui_lang + (delta > 0 ? 1 : (UI_LANG_COUNT - 1))) % (int)UI_LANG_COUNT;
        st->ui_lang = (uint8_t)next_lang;
    } else if (row == 8) {
        st->reduce_flash = !st->reduce_flash;
    } else if (row == 9) {
        if (delta > 0) {
            st->cursor_scale =
                st->cursor_scale == 100 ? 125 : (st->cursor_scale == 125 ? 150 : 100);
        } else {
            st->cursor_scale =
                st->cursor_scale == 150 ? 125 : (st->cursor_scale == 125 ? 100 : 150);
        }
    }

    apply_all_settings(ctx, render, audio);
    persist_meta(ctx);
    if (row == 0 || row == 2) {
        play_ui_cue(audio, AUDIO_UI_PREVIEW);
    } else {
        play_ui_cue(audio, AUDIO_UI_CLICK);
    }
}

/* The Lobby canvas runs the real brush, skills and element reactions on a sandbox GameState so
 * what the player feels there is exactly what each brush does in a run. */
static void step_lobby_sandbox(const AppRunContext *ctx, GameState *game, RenderState *render,
                               AudioState *audio, InputLatch *latch, bool interactive,
                               int32_t remaining_ticks)
{
    game_sandbox_set_brush(game, ctx->ui.selected_brush);
    const BrushInput in = input_latch_take_subtick(latch, remaining_ticks);
    game_step_sandbox(game, interactive ? &in : NULL);
    audio_out_lock();
    audio_consume_lobby_events(audio, game);
    audio_out_unlock();
    render_consume_events(render, game);
    render_update_vfx(render, game, INK_FIXED_DT);
}

static void cycle_lobby_brush(AppRunContext *ctx, AudioState *audio, int32_t step)
{
    if (step == 0) {
        return;
    }
    const int32_t n = BRUSH_STYLE_COUNT;
    ctx->ui.selected_brush = (BrushStyleId)((((int32_t)ctx->ui.selected_brush + step) % n + n) % n);
    play_ui_cue(audio, AUDIO_UI_CLICK);
}

static void on_scene_entered(AppRunContext *ctx, InputLatch *latch, const MenuInput *menu)
{
    flush_dirty_save(ctx);
    if (ctx->ui.scene == UI_SCENE_TITLE_LOBBY) {
        ctx->ui.lobby_stroke_active = false;
        input_latch_reset_for_ui_transition(latch, menu->mouse_x, menu->mouse_y, menu->left_down);
    }
}

/* Meta upgrades bought in the Bokuan change ink and regen; the Lobby test brush must use them
 * right away, without wiping what is already on the canvas. */
static void refresh_sandbox_meta(const AppRunContext *ctx, GameState *game)
{
    const RunConfig cfg = meta_build_run_config(&ctx->meta, ctx->ui.selected_brush, UINT64_C(1));
    game_sandbox_apply_config(game, &cfg);
}

/* The act title has been read once by now; leave just enough of it to orient the player. */
#define RETRY_TITLE_FROM_S 1.15f

static void retry_run(AppRunContext *ctx, GameState *game, RenderState *render, AudioState *audio,
                      FrameClock *clock, InputLatch *latch, const MenuInput *menu)
{
    play_ui_stamp(audio);
    fast_forward_phase(ctx, game, render, audio, RUN_PHASE_SHRINE_BREAK, INFINITY);
    settle_victory_if_pending(ctx, game);
    start_same_run_again(ctx, game, render, audio);
    fast_forward_phase(ctx, game, render, audio, RUN_PHASE_ACT_TRANSITION, RETRY_TITLE_FROM_S);
    frame_clock_reset(clock);
    input_latch_reset_for_ui_transition(latch, menu->mouse_x, menu->mouse_y, menu->left_down);
}

static void open_lobby_page(AppRunContext *ctx, AudioState *audio, UiScene scene)
{
    play_ui_cue(audio, AUDIO_UI_SCROLL);
    ctx->ui.scene = scene;
    ctx->ui.hover_choice = UI_HOVER_NONE;
    sync_meta_view(ctx);
}

static void handle_menu_action(AppRunContext *ctx, GameState *game, RenderState *render,
                               AudioState *audio, FrameClock *clock, InputLatch *latch,
                               const MenuInput *menu)
{
    switch (menu->action) {
    case MENU_ACT_LOBBY_SORTIE:
        play_ui_stamp(audio);
        ctx->ui.scene = UI_SCENE_BRUSH_SELECT;
        ctx->ui.hover_choice = UI_HOVER_NONE;
        break;
    case MENU_ACT_LOBBY_DAILY:
        ctx->ui.daily_today = daily_date_today();
        ctx->ui.daily_cursor = 0;
        open_lobby_page(ctx, audio, UI_SCENE_DAILY);
        break;
    case MENU_ACT_LOBBY_GOALS: {
        MetaGoalId near = META_GOAL_FIRST_RUN;
        (void)meta_nearest_goals(&ctx->meta, &near, 1);
        ctx->ui.goals_cursor = (int32_t)near;
        open_lobby_page(ctx, audio, UI_SCENE_GOALS);
        break;
    }
    case MENU_ACT_RANK_CHANGE:
        if (meta_select_rank(&ctx->meta, ctx->meta.rank_selected + menu->delta)) {
            play_ui_cue(audio, AUDIO_UI_CLICK);
            ctx->save_dirty = ctx->save_enabled;
            sync_meta_view(ctx);
            refresh_sandbox_meta(ctx, game);
        } else {
            play_ui_cue(audio, AUDIO_UI_DENY);
        }
        break;
    case MENU_ACT_DAILY_START:
        play_ui_stamp(audio);
        start_daily_run(ctx, game, render, audio, ctx->ui.daily_today);
        frame_clock_reset(clock);
        input_latch_reset_for_ui_transition(latch, menu->mouse_x, menu->mouse_y, menu->left_down);
        break;
    case MENU_ACT_SKIP_ACT_TITLE:
        /* Anchored, not reset: the press that skips the title may already be the first stroke. */
        fast_forward_phase(ctx, game, render, audio, RUN_PHASE_ACT_TRANSITION, INFINITY);
        frame_clock_reset(clock);
        input_latch_anchor(latch, menu->mouse_x, menu->mouse_y);
        break;
    case MENU_ACT_INSTANT_RETRY:
        retry_run(ctx, game, render, audio, clock, latch, menu);
        break;
    case MENU_ACT_LOBBY_GUIDE:
        play_ui_stamp(audio);
        ctx->ui.scene = UI_SCENE_GUIDE;
        ctx->ui.guide_page = 0;
        ctx->ui.hover_choice = UI_HOVER_NONE;
        break;
    case MENU_ACT_GUIDE_PREV: {
        const int32_t next = menu_nav_guide_page(ctx->ui.guide_page, -1);
        if (next != ctx->ui.guide_page) {
            ctx->ui.guide_page = next;
            play_ui_cue(audio, AUDIO_UI_CLICK);
        }
        break;
    }
    case MENU_ACT_GUIDE_NEXT:
        if (ctx->ui.guide_page >= GUIDE_SLIDE_COUNT - 1) {
            play_ui_cue(audio, AUDIO_UI_BACK);
            ctx->ui.scene = UI_SCENE_TITLE_LOBBY;
            ctx->ui.hover_choice = UI_HOVER_NONE;
            sync_meta_view(ctx);
        } else {
            ctx->ui.guide_page = menu_nav_guide_page(ctx->ui.guide_page, 1);
            play_ui_cue(audio, AUDIO_UI_CLICK);
        }
        break;
    case MENU_ACT_GUIDE_JUMP: {
        const int32_t target = menu_nav_guide_page(menu->arg, 0);
        if (target != ctx->ui.guide_page) {
            ctx->ui.guide_page = target;
            play_ui_cue(audio, AUDIO_UI_CLICK);
        }
        break;
    }
    case MENU_ACT_LOBBY_BOKUAN:
        play_ui_stamp(audio);
        ctx->ui.scene = UI_SCENE_BOKUAN;
        ctx->ui.shop_cursor = 0;
        ctx->ui.hover_choice = UI_HOVER_NONE;
        sync_meta_view(ctx);
        break;
    case MENU_ACT_LOBBY_SETTINGS:
        play_ui_stamp(audio);
        ctx->ui.settings_return_scene = UI_SCENE_TITLE_LOBBY;
        ctx->ui.scene = UI_SCENE_SETTINGS;
        ctx->ui.settings_cursor = 0;
        ctx->ui.settings_notice_t = 0.0f;
        ctx->ui.settings_notice_kind = 0;
        ctx->ui.hover_choice = UI_HOVER_NONE;
        sync_meta_view(ctx);
        break;
    case MENU_ACT_LOBBY_QUIT:
        ctx->quit_requested = true;
        break;
    case MENU_ACT_BRUSH_PICK:
        play_ui_stamp(audio);
        start_new_run(ctx, game, render, audio, (BrushStyleId)menu->arg);
        frame_clock_reset(clock);
        input_latch_reset_for_ui_transition(latch, menu->mouse_x, menu->mouse_y, menu->left_down);
        break;
    case MENU_ACT_BACK:
        play_ui_cue(audio, AUDIO_UI_BACK);
        if (ctx->ui.scene == UI_SCENE_SETTINGS) {
            persist_meta(ctx);
            ctx->ui.settings_notice_t = 0.0f;
            ctx->ui.settings_notice_kind = 0;
            ctx->ui.scene = ctx->ui.settings_return_scene;
            ctx->ui.hover_choice = UI_HOVER_NONE;
        } else {
            ctx->ui.scene = UI_SCENE_TITLE_LOBBY;
            ctx->ui.hover_choice = UI_HOVER_NONE;
            sync_meta_view(ctx);
        }
        break;
    case MENU_ACT_SHOP_BUY_UPG:
        if (meta_buy_upgrade(&ctx->meta, (MetaUpgradeKind)menu->arg)) {
            play_ui_stamp(audio);
            sync_meta_view(ctx);
            persist_meta(ctx);
            refresh_sandbox_meta(ctx, game);
        } else {
            play_ui_cue(audio, AUDIO_UI_DENY);
        }
        break;
    case MENU_ACT_SHOP_BUY_RELIC:
        if (meta_buy_relic_unlock(&ctx->meta, (uint32_t)menu->arg)) {
            play_ui_stamp(audio);
            sync_meta_view(ctx);
            persist_meta(ctx);
            refresh_sandbox_meta(ctx, game);
        } else {
            play_ui_cue(audio, AUDIO_UI_DENY);
        }
        break;
    case MENU_ACT_SETTINGS_CHANGE:
        apply_settings_change(ctx, render, audio, menu->arg, menu->delta);
        break;
    case MENU_ACT_SETTINGS_RESET_HINTS:
        ctx->meta.seen_hints_mask = 0u;
        play_ui_stamp(audio);
        ctx->ui.settings_notice_kind = 1;
        ctx->ui.settings_notice_t = 1.8f;
        sync_meta_view(ctx);
        persist_meta(ctx);
        break;
    case MENU_ACT_SETTINGS_RESET_DEFAULTS:
        ctx->meta.settings = meta_settings_default();
        apply_all_settings(ctx, render, audio);
        play_ui_stamp(audio);
        ctx->ui.settings_notice_kind = 2;
        ctx->ui.settings_notice_t = 1.8f;
        persist_meta(ctx);
        break;
    case MENU_ACT_TOGGLE_PAUSE:
        enter_pause_menu(ctx, audio, latch);
        break;
    case MENU_ACT_PAUSE_RESUME:
        play_ui_cue(audio, AUDIO_UI_BACK);
        ctx->ui.paused = false;
        ctx->ui.pause_confirm = PAUSE_CONFIRM_NONE;
        ctx->ui.hover_choice = UI_HOVER_NONE;
        set_audio_paused(audio, false);
        frame_clock_reset(clock);
        /* Always re-anchor the latch: a stale pre-pause position would replay as one huge stroke
         * and a queued key would fire on the first resumed tick. */
        input_latch_reset_for_ui_transition(latch, menu->mouse_x, menu->mouse_y, menu->left_down);
        break;
    case MENU_ACT_PAUSE_RESTART:
        ctx->ui.pause_confirm = PAUSE_CONFIRM_RESTART;
        ctx->ui.confirm_cursor = 1;
        ctx->ui.hover_choice = UI_HOVER_NONE;
        break;
    case MENU_ACT_PAUSE_SETTINGS:
        ctx->ui.settings_return_scene = UI_SCENE_RUN;
        ctx->ui.scene = UI_SCENE_SETTINGS;
        ctx->ui.settings_cursor = 0;
        ctx->ui.settings_notice_t = 0.0f;
        ctx->ui.settings_notice_kind = 0;
        ctx->ui.hover_choice = UI_HOVER_NONE;
        sync_meta_view(ctx);
        break;
    case MENU_ACT_PAUSE_LOBBY:
        ctx->ui.pause_confirm = PAUSE_CONFIRM_LOBBY;
        ctx->ui.confirm_cursor = 1;
        ctx->ui.hover_choice = UI_HOVER_NONE;
        break;
    case MENU_ACT_CONFIRM_NO:
        play_ui_cue(audio, AUDIO_UI_BACK);
        ctx->ui.pause_confirm = PAUSE_CONFIRM_NONE;
        ctx->ui.hover_choice = UI_HOVER_NONE;
        break;
    case MENU_ACT_CONFIRM_YES: {
        const PauseConfirmKind kind = ctx->ui.pause_confirm;
        ctx->ui.pause_confirm = PAUSE_CONFIRM_NONE;
        finish_current_run_on_leave(ctx, game);
        if (kind == PAUSE_CONFIRM_RESTART) {
            start_same_run_again(ctx, game, render, audio);
            frame_clock_reset(clock);
            input_latch_reset_for_ui_transition(latch, menu->mouse_x, menu->mouse_y,
                                                menu->left_down);
        } else {
            enter_lobby_scene(ctx, game, render, audio);
            frame_clock_reset(clock);
        }
        break;
    }
    case MENU_ACT_RESULT_ENDLESS:
        if (render->victory_scroll_t >= 0.75f && render_result_offers_endless(game)) {
            flush_dirty_save(ctx);
            play_ui_stamp(audio);
            const GameCommand cmd = {.type = CMD_START_ENDLESS, .arg = 0};
            game_step(game, NULL, &cmd);
            ctx->ui.settle_preview = false;
            ctx->ui.settled = false;
            ctx->ui.hover_choice = UI_HOVER_NONE;
            render->victory_scroll_t = 0.0f;
            consume_run_audio(audio, game);
            render_consume_events(render, game);
            frame_clock_reset(clock);
            input_latch_reset_for_ui_transition(latch, menu->mouse_x, menu->mouse_y,
                                                menu->left_down);
        }
        break;
    case MENU_ACT_RESULT_LOBBY:
        if (render->victory_scroll_t >= 0.75f) {
            play_ui_cue(audio, AUDIO_UI_BACK);
            settle_victory_if_pending(ctx, game);
            flush_dirty_save(ctx);
            enter_lobby_scene(ctx, game, render, audio);
            frame_clock_reset(clock);
        }
        break;
    case MENU_ACT_RESULT_RETRY:
        if (render->victory_scroll_t >= 0.75f) {
            retry_run(ctx, game, render, audio, clock, latch, menu);
        }
        break;
    case MENU_ACT_NONE:
    default:
        break;
    }
}

typedef struct {
    int display_hz;
    int target_fps;
    FramePacer pacer;
    MotionLerp motion;
} FrameTiming;

static void set_target_fps(FrameTiming *ft, int fps)
{
    if (fps == ft->target_fps) {
        return;
    }
    /* raylib logs every change, and the pacer makes one after each late frame. */
    SetTraceLogLevel(LOG_WARNING);
    SetTargetFPS(fps);
    SetTraceLogLevel(LOG_INFO);
    ft->target_fps = fps;
}

static void sync_display_rate(FrameTiming *ft, FrameClock *clock)
{
    const int hz = frame_display_hz(GetMonitorRefreshRate(GetCurrentMonitor()));
    if (hz == ft->display_hz) {
        return;
    }
    ft->display_hz = hz;
    frame_clock_init(clock, hz);
    frame_pacer_init(&ft->pacer, hz);
    motion_lerp_reset(&ft->motion);
}

int app_run_window_loop(GameState *game, AudioState *audio, RenderState *render,
                        const CliOptions *opts, uint32_t fault_mask)
{
    AppRunContext ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.audio = audio;
    ctx.cli_use_post = opts->use_post;
    ctx.allow_fullscreen = (opts->smoke_frames == 0);
    init_save_context(&ctx, opts);

    if (opts->smoke_frames > 0) {
        SetConfigFlags(FLAG_WINDOW_HIDDEN);
    } else {
        SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    }
    InitWindow(INK_SCREEN_W, INK_SCREEN_H, "INKSTORM");
    if (!IsWindowReady()) {
        return EXIT_FAILURE;
    }
    if (opts->smoke_frames == 0) {
        SetWindowMinSize(640, 360);
    }
    SetExitKey(KEY_NULL);
    SetTargetFPS(INK_TICK_HZ);
    ctx.was_focused = IsWindowFocused();

    char font_path[PATH_MAX];
    char title_font_path[PATH_MAX];
    const bool has_font =
        app_resolve_asset_path("fonts/ui_mincho.ttf", font_path, sizeof font_path);
    const bool has_title_font =
        app_resolve_asset_path("fonts/title_brush.ttf", title_font_path, sizeof title_font_path);
    char sprite_dir[PATH_MAX];
    const bool has_sprites = app_resolve_asset_path("sprites", sprite_dir, sizeof sprite_dir);
    const RenderOptions render_opts = {
        .use_post = opts->use_post,
        .fault_mask = fault_mask,
        .font_path = has_font ? font_path : NULL,
        .title_font_path = has_title_font ? title_font_path : NULL,
        .sprite_dir = has_sprites ? sprite_dir : NULL,
    };
    render_init(render, &render_opts);
    audio_init(audio, UINT64_C(1));

    ctx.ui.hover_choice = UI_HOVER_NONE;
    ctx.ui.selected_brush = BRUSH_STYLE_HEAVY;
    apply_all_settings(&ctx, render, audio);

    if (opts->smoke_frames > 0) {
        start_new_run(&ctx, game, render, audio, BRUSH_STYLE_HEAVY);
    } else {
        enter_lobby_scene(&ctx, game, render, audio);
    }

    AudioOut audio_out = {0};
    if (opts->smoke_frames == 0) {
        /* Opening the audio device takes up to 0.1 s; show the lobby before it, not after. */
        render_draw(render, game, &ctx.ui);
        audio_out_init(&audio_out, audio);
    }

    FrameClock clock;
    frame_clock_init(&clock, INK_TICK_HZ);
    FrameTiming timing = {.target_fps = INK_TICK_HZ};
    sync_display_rate(&timing, &clock);
    int frames_to_rate_check = k_rate_check_frames;

    const Vector2 init_mouse = render_screen_to_logical(GetMousePosition());
    InputLatch latch;
    input_latch_init(&latch, init_mouse.x, init_mouse.y);
    UiScene prev_scene = ctx.ui.scene;
    int prev_win_w = GetScreenWidth();
    int prev_win_h = GetScreenHeight();

    int remaining_frames = opts->smoke_frames;
    while (remaining_frames > 0 || (!WindowShouldClose() && !ctx.quit_requested)) {
        if (remaining_frames > 0) {
            const BrushInput in = game_autoplay_input(game);
            const GameCommand cmd = game_autoplay_command(game);
            game_step(game, &in, &cmd);
            consume_run_audio(audio, game);
            render_consume_events(render, game);
            render_update_vfx(render, game, INK_FIXED_DT);
            app_after_tick(&ctx, game);
            step_hint_queue(&ctx, game, INK_FIXED_DT);
        } else {
            set_target_fps(&timing, frame_pacer_target_fps(&timing.pacer, GetTime()));
            if (--frames_to_rate_check <= 0) {
                frames_to_rate_check = k_rate_check_frames;
                sync_display_rate(&timing, &clock);
            }
            if (is_fullscreen_hotkey_pressed()) {
                const bool want = !is_window_fullscreen_any();
                if (apply_window_fullscreen(&ctx, want)) {
                    ctx.meta.settings.fullscreen = is_window_fullscreen_any();
                    sync_meta_view(&ctx);
                    persist_meta(&ctx);
                }
                const Vector2 mapped = render_screen_to_logical(GetMousePosition());
                input_latch_anchor(&latch, mapped.x, mapped.y);
                menu_pointer_rebase(&ctx.ui.pointer, mapped.x, mapped.y);
                prev_win_w = GetScreenWidth();
                prev_win_h = GetScreenHeight();
            }

            const MenuInput menu = input_map_read_menu(game, &ctx.ui);
            handle_menu_action(&ctx, game, render, audio, &clock, &latch, &menu);

            const int cur_win_w = GetScreenWidth();
            const int cur_win_h = GetScreenHeight();
            if (cur_win_w != prev_win_w || cur_win_h != prev_win_h) {
                prev_win_w = cur_win_w;
                prev_win_h = cur_win_h;
                const Vector2 mapped = render_screen_to_logical(GetMousePosition());
                input_latch_anchor(&latch, mapped.x, mapped.y);
                menu_pointer_rebase(&ctx.ui.pointer, mapped.x, mapped.y);
            }

            if (ctx.quit_requested) {
                break;
            }
            if (ctx.ui.scene != prev_scene) {
                on_scene_entered(&ctx, &latch, &menu);
                prev_scene = ctx.ui.scene;
            }

            if (app_should_autopause_on_blur(&ctx.was_focused, IsWindowFocused(), ctx.ui.scene,
                                             game->phase, ctx.ui.paused)) {
                enter_pause_menu(&ctx, audio, &latch);
            }

            if (ctx.ui.scene == UI_SCENE_SETTINGS && ctx.ui.settings_notice_t > 0.0f) {
                const float dt = ink_clampf(GetFrameTime(), 0.0f, 0.1f);
                ctx.ui.settings_notice_t = fmaxf(0.0f, ctx.ui.settings_notice_t - dt);
            }

            /* A frame that handled a menu transition must not also read gameplay input or run
             * ticks: the click/key that resumed or started a run would otherwise land on the run
             * (e.g. picking a reward card) in the same frame. */
            const bool frame_free = !menu_action_ends_frame(menu.action);
            if (frame_free && ctx.ui.scene == UI_SCENE_RUN && !ctx.ui.paused) {
                const bool reward_ready =
                    render->reward_anim_t >= 0.98f && render->reward_reroll_t <= 0.0f;
                const RawInput raw = input_map_read(game, &ctx.ui, reward_ready);
                input_latch_feed(&latch, &raw);

                const int ticks = frame_clock_advance(&clock, (double)GetFrameTime());
                for (int t = 0; t < ticks; ++t) {
                    const RunPhase prev_phase = game->phase;
                    const BrushInput in =
                        input_latch_take_subtick_for_game(&latch, ticks - t, game);
                    GameCommand cmd = input_latch_take_command(&latch, game->phase);
                    if (game->phase == RUN_PHASE_REWARD &&
                        (render->reward_anim_t < 0.98f || render->reward_reroll_t > 0.0f)) {
                        cmd = (GameCommand){.type = CMD_NONE, .arg = 0};
                    }
                    if (timing.display_hz > INK_TICK_HZ) {
                        motion_lerp_capture(&timing.motion, game);
                    }
                    game_step(game, &in, &cmd);
                    if (game->phase != prev_phase) {
                        input_latch_clear_skills(&latch);
                    }
                    consume_run_audio(audio, game);
                    render_consume_events(render, game);
                    render_update_vfx(render, game, INK_FIXED_DT);
                    app_after_tick(&ctx, game);
                    step_hint_queue(&ctx, game, INK_FIXED_DT);
                    if (prev_phase == RUN_PHASE_REWARD && game->phase != RUN_PHASE_REWARD) {
                        input_latch_reset_for_ui_transition(&latch, raw.mouse_x, raw.mouse_y,
                                                            raw.left_down);
                        frame_clock_reset(&clock);
                        break;
                    }
                }
            } else if (frame_free && !is_active_run_scene(&ctx.ui)) {
                /* The sandbox counts ticks from zero again, so an old capture could match one. */
                motion_lerp_reset(&timing.motion);
                const bool interactive = ctx.ui.scene == UI_SCENE_TITLE_LOBBY;
                if (interactive) {
                    cycle_lobby_brush(&ctx, audio, menu.lobby_brush_step);
                    /* A stroke starts where the button went down, not where the pointer was on
                     * the previous tick (possibly over a menu button). */
                    if (menu.lobby_stroke_started) {
                        input_latch_anchor(&latch, menu.mouse_x, menu.mouse_y);
                    }
                    const RawInput raw = {
                        .mouse_x = menu.mouse_x,
                        .mouse_y = menu.mouse_y,
                        .left_down = menu.lobby_paint,
                        .cyclone_pressed = menu.lobby_cyclone,
                        .cyclone_ccw_pressed = menu.lobby_cyclone_ccw,
                        .gale_pressed = menu.lobby_gale,
                        .pick_pressed = -1,
                        .out_of_canvas = menu.out_of_canvas,
                    };
                    input_latch_feed(&latch, &raw);
                }
                const int ticks = frame_clock_advance(&clock, (double)GetFrameTime());
                for (int t = 0; t < ticks; ++t) {
                    step_lobby_sandbox(&ctx, game, render, audio, &latch, interactive, ticks - t);
                }
            }
            audio_out_pump(&audio_out, audio);
        }

        render->sub_tick =
            timing.display_hz > INK_TICK_HZ ? 1.0f - frame_clock_alpha(&clock) : 0.0f;
        motion_lerp_apply(&timing.motion, game, frame_clock_alpha(&clock));
        render_draw(render, game, &ctx.ui);
        motion_lerp_restore(&timing.motion, game);
        if (remaining_frames > 0 && --remaining_frames == 0) {
            break;
        }
    }

    if (opts->smoke_frames == 0) {
        app_finish_run_on_exit(&ctx, game);
        audio_out_close(&audio_out);
    }

    render_close(render);
    CloseWindow();
    return EXIT_SUCCESS;
}
