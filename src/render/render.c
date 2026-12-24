#include "render.h"

#include "core.h"
#include "render_internal.h"
#include "rlgl.h"
#include "sprites.h"
#include "yokai_atlas.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* rlgl's default batch owns one vertex buffer. Every mid-frame flush (blend, shader or target
 * change) rewrites it while the GPU still reads the previous flush, so the driver stalls the queue
 * to synchronize. One buffer per flush for two frames in flight avoids the wait. */
enum { RENDER_BATCH_BUFFERS = 16, RENDER_BATCH_QUADS = 2048 };

bool render_texture_usable(RenderTexture2D target)
{
    return IsRenderTextureValid(target) && rlFramebufferComplete(target.id);
}

void render_discard_shader(Shader shader)
{
    if (shader.id == rlGetShaderIdDefault()) {
        return; /* raylib shares the default shader and its locations */
    }
    if (shader.id == 0) {
        if (shader.locs != NULL) {
            MemFree(shader.locs);
        }
        return;
    }
    UnloadShader(shader);
}

void render_set_blend(RenderState *r, int mode)
{
    if (r == NULL || r->cur_blend == mode) {
        return;
    }
    if (r->cur_blend != BLEND_ALPHA) {
        EndBlendMode();
        r->metrics.blend_switches++;
    }
    if (mode != BLEND_ALPHA) {
        BeginBlendMode(mode);
        r->metrics.blend_switches++;
    }
    r->cur_blend = mode;
}

void render_reset_blend(RenderState *r)
{
    if (r == NULL) {
        return;
    }
    if (r->cur_blend != BLEND_ALPHA) {
        EndBlendMode();
        r->cur_blend = BLEND_ALPHA;
        r->metrics.blend_switches++;
    }
}

void render_begin_scissor(const RenderState *r, Rectangle logical_rc)
{
    const RenderViewport vp =
        r != NULL ? r->viewport : render_viewport_fit(INK_SCREEN_W, INK_SCREEN_H);
    const int tw = (r != NULL && r->target_w > 0) ? r->target_w : INK_SCREEN_W;
    const int th = (r != NULL && r->target_h > 0) ? r->target_h : INK_SCREEN_H;
    const RenderScissor sc = render_scissor_from_logical(
        vp, logical_rc.x, logical_rc.y, logical_rc.width, logical_rc.height, tw, th);
    BeginScissorMode(sc.x, sc.y, sc.w, sc.h);
}

Vector2 render_screen_to_logical(Vector2 screen_pos)
{
    const RenderViewport vp = render_viewport_fit(GetScreenWidth(), GetScreenHeight());
    float lx = 0.0f;
    float ly = 0.0f;
    render_window_to_logical(vp, screen_pos.x, screen_pos.y, &lx, &ly);
    return (Vector2){lx, ly};
}

void render_init(RenderState *r, const RenderOptions *opt)
{
    if (r == NULL) {
        return;
    }
    memset(r, 0, sizeof *r);
    r->cur_blend = BLEND_ALPHA;
    r->viewport = render_viewport_fit(INK_SCREEN_W, INK_SCREEN_H);
    r->target_w = INK_SCREEN_W;
    r->target_h = INK_SCREEN_H;
    r->bg_cached_kind = -1;
    r->bg_cached_act = -1;
    r->ryu_trail_id = (EntityId){ECS_INVALID_INDEX, 0};
    r->prev_nue_id = (EntityId){ECS_INVALID_INDEX, 0};

    r->batch = malloc(sizeof *r->batch);
    if (r->batch != NULL) {
        *r->batch = rlLoadRenderBatch(RENDER_BATCH_BUFFERS, RENDER_BATCH_QUADS);
        rlSetRenderBatchActive(r->batch);
    }

    SpriteLoad *sprite_load = render_sprites_load_begin(opt);
    YokaiLoad *yokai_load = render_yokai_load_begin(opt);
    render_paper_init(r);
    render_post_init(r, opt);
    render_fluid_init(r, opt);
    render_fonts_init(r, opt);
    render_sprites_init(r, opt, sprite_load);
    render_yokai_init(r, yokai_load);
    render_props_init(r);
    render_reset_vfx(r, UINT64_C(1));
}

static bool scene_draws_combat_world(const UiView *ui)
{
    if (ui == NULL) {
        return true;
    }
    switch (ui->scene) {
    case UI_SCENE_RUN:
        return true;
    case UI_SCENE_SETTINGS:
        return ui->settings_return_scene == UI_SCENE_RUN;
    case UI_SCENE_SHOWCASE:
        return ui->showcase_page <= 3 || (ui->showcase_page == 5 && ui->showcase_subpage == 1) ||
               ui->showcase_page >= 6;
    case UI_SCENE_TITLE_LOBBY:
    case UI_SCENE_BRUSH_SELECT:
    case UI_SCENE_BOKUAN:
    case UI_SCENE_GUIDE:
    case UI_SCENE_GOALS:
    case UI_SCENE_DAILY:
    default:
        return false;
    }
}

static bool scene_is_lobby_canvas(const UiView *ui)
{
    if (ui == NULL) {
        return false;
    }
    return ui->scene == UI_SCENE_TITLE_LOBBY || ui->scene == UI_SCENE_BRUSH_SELECT ||
           ui->scene == UI_SCENE_BOKUAN || ui->scene == UI_SCENE_GUIDE ||
           ui->scene == UI_SCENE_GOALS || ui->scene == UI_SCENE_DAILY ||
           (ui->scene == UI_SCENE_SETTINGS && ui->settings_return_scene != UI_SCENE_RUN);
}

static void draw_world_layers(RenderState *r, const GameState *g, const UiView *ui,
                              RenderViewport vp, bool clear_bg)
{
    const bool combat = scene_draws_combat_world(ui);
    const int act = combat ? g->run.act_index : 0;
    const Vector2 shake = combat ? render_vfx_shake_offset(r, ui) : (Vector2){0.0f, 0.0f};

    Camera2D cam = {0};
    cam.offset = (Vector2){vp.x + shake.x * vp.scale, vp.y + shake.y * vp.scale};
    cam.zoom = vp.scale;

    BeginMode2D(cam);
    /* 1 & 2. Opaque washi + sumi-e scenery (cached; padded so shake never exposes an edge) */
    if (clear_bg) {
        ClearBackground(pal_color(PAL_PAPER_ACT1));
    } else {
        DrawRectangle(-RENDER_BG_PAD, -RENDER_BG_PAD, INK_SCREEN_W + 2 * RENDER_BG_PAD,
                      INK_SCREEN_H + 2 * RENDER_BG_PAD, pal_color(PAL_PAPER_ACT1));
    }
    render_paper_draw_bg(r, render_bg_key(combat, act));
    /* 3. Fluid (GPU sumi shader, or multiply ink + premultiplied fire/storm on the CPU path) */
    render_fluid_update_and_draw(r, g);
    if (combat) {
        /* 4. Terrain above the ink it parts (Act 2 torii & rocks, Act 3 rocks & spirit pillars) */
        render_paper_draw_terrain(r, g, act);
        render_draw_ground_props(r, g, act);
        /* 5 & 6. Ink orbs, projectiles, shrines, enemies, boss */
        render_draw_entities(r, g, act, ui != NULL && ui->reduce_flash);
        render_draw_flying_props(r, g, act);
        /* 7. World VFX & Act 3 rain / wind telegraph */
        render_draw_darkness(r, g);
        render_vfx_draw_world(r, g, ui);
        render_draw_enso_guide(r, g, ui);
        render_paper_draw_weather(r, g, act);
    } else if (scene_is_lobby_canvas(ui)) {
        render_vfx_draw_world(r, g, ui);
    }
    render_reset_blend(r);
    EndMode2D();
    /* Drawn outside the shaken camera so a flash never leaves an unflashed border strip. */
    const Camera2D flash_cam = {.offset = {vp.x, vp.y}, .zoom = vp.scale};
    BeginMode2D(flash_cam);
    render_vfx_draw_flash(r, ui);
    render_reset_blend(r);
    EndMode2D();
}

static void draw_ui_layers(RenderState *r, const GameState *g, const UiView *ui)
{
    /* 9. HUD & UI always drawn directly AFTER post shader so text stays sharp */
    const UiScene scene = ui != NULL ? ui->scene : UI_SCENE_RUN;
    switch (scene) {
    case UI_SCENE_TITLE_LOBBY:
        render_draw_lobby_ui(r, g, ui);
        break;
    case UI_SCENE_BRUSH_SELECT:
        render_draw_brush_select_ui(r, g, ui);
        break;
    case UI_SCENE_BOKUAN:
        render_draw_bokuan_ui(r, g, ui);
        break;
    case UI_SCENE_SETTINGS:
        render_draw_settings_ui(r, g, ui);
        break;
    case UI_SCENE_GUIDE:
        render_draw_guide_ui(r, g, ui);
        break;
    case UI_SCENE_GOALS:
        render_draw_goals_ui(r, g, ui);
        break;
    case UI_SCENE_DAILY:
        render_draw_daily_ui(r, g, ui);
        break;
    case UI_SCENE_SHOWCASE:
        if (ui->showcase_page <= 2) {
            render_draw_clear_banner(r);
            render_vfx_draw_ui(r, g);
            render_draw_shrine_hp_bar(r, g, ui);
            render_draw_hud(r, g, ui);
            render_draw_banners(r, g, ui);
        } else if (ui->showcase_page == 3) {
            render_draw_reward_ui(r, g, ui);
        } else if (ui->showcase_page == 4) {
            if (ui->showcase_subpage == 0) {
                render_draw_lobby_ui(r, g, ui);
            } else if (ui->showcase_subpage == 1) {
                render_draw_brush_select_ui(r, g, ui);
            } else if (ui->showcase_subpage >= 2 && ui->showcase_subpage < 2 + GUIDE_SLIDE_COUNT) {
                UiView guide_ui = *ui;
                guide_ui.guide_page = ui->showcase_subpage - 2;
                render_draw_guide_ui(r, g, &guide_ui);
            } else if (ui->showcase_subpage == 2 + GUIDE_SLIDE_COUNT) {
                render_draw_goals_ui(r, g, ui);
            } else {
                render_draw_daily_ui(r, g, ui);
            }
        } else if (ui->showcase_page == 5) {
            if (ui->showcase_subpage == 0) {
                render_draw_bokuan_ui(r, g, ui);
            } else if (ui->showcase_subpage == 1) {
                render_draw_pause_ui(r, g, ui);
            } else {
                render_draw_settings_ui(r, g, ui);
            }
        } else if (ui->showcase_page == 6) {
            render_draw_result_ui(r, g, ui);
        }
        render_draw_showcase_overlay(r, g, ui);
        break;
    case UI_SCENE_RUN:
    default:
        render_draw_clear_banner(r);
        render_vfx_draw_ui(r, g);
        render_draw_shrine_hp_bar(r, g, ui);
        render_draw_hud(r, g, ui);
        render_draw_banners(r, g, ui);
        render_draw_hint_strip(r, g, ui);
        render_draw_reward_ui(r, g, ui);
        render_draw_result_ui(r, g, ui);
        if (ui != NULL && ui->paused) {
            render_draw_pause_ui(r, g, ui);
        }
        break;
    }

    if (ui != NULL && ui->xray) {
        render_draw_xray(r, g);
    }
    render_reset_blend(r);
}

static void draw_letterbox_bars(RenderViewport vp, int target_w, int target_h)
{
    const Color bar = pal_color(PAL_SUMI_SCORCH);
    const float tw = (float)target_w;
    const float th = (float)target_h;
    if (vp.x > 0.0f) {
        DrawRectangleRec((Rectangle){0.0f, 0.0f, ceilf(vp.x), th}, bar);
    }
    const float right_x = floorf(vp.x + vp.w);
    if (right_x < tw) {
        DrawRectangleRec((Rectangle){right_x, 0.0f, tw - right_x, th}, bar);
    }
    if (vp.y > 0.0f) {
        DrawRectangleRec((Rectangle){0.0f, 0.0f, tw, ceilf(vp.y)}, bar);
    }
    const float bot_y = floorf(vp.y + vp.h);
    if (bot_y < th) {
        DrawRectangleRec((Rectangle){0.0f, bot_y, tw, th - bot_y}, bar);
    }
}

static void render_draw_internal(RenderState *r, const GameState *g, const UiView *ui,
                                 bool to_texture, RenderTexture2D target)
{
    const double t0 = GetTime();
    r->metrics = (RenderMetrics){0};
    r->cur_blend = BLEND_ALPHA;
    ++r->frames_drawn;

    const int raw_w = to_texture ? target.texture.width : GetScreenWidth();
    const int raw_h = to_texture ? target.texture.height : GetScreenHeight();
    const int target_w = raw_w > 0 ? raw_w : INK_SCREEN_W;
    const int target_h = raw_h > 0 ? raw_h : INK_SCREEN_H;
    const RenderViewport vp = render_viewport_fit(target_w, target_h);
    const RenderViewport identity_vp = render_viewport_fit(INK_SCREEN_W, INK_SCREEN_H);
    const bool has_bars = vp.x > 0.0f || vp.y > 0.0f || vp.x + vp.w < (float)target_w ||
                          vp.y + vp.h < (float)target_h;
    const Camera2D ui_cam = {.offset = {vp.x, vp.y}, .zoom = vp.scale};
    r->viewport = vp;
    r->target_w = target_w;
    r->target_h = target_h;

    /* Bake act edge background into r->bg_cache BEFORE entering scene/target/window FBO
     * so EndTextureMode() inside bake_background never unbinds the active render target. */
    const bool combat = scene_draws_combat_world(ui);
    const int act = combat ? g->run.act_index : 0;
    render_paper_prepare_bg(r, render_bg_key(combat, act));

    if (render_post_prepare(r)) {
        BeginTextureMode(r->scene);
        draw_world_layers(r, g, ui, identity_vp, true);
        EndTextureMode();

        if (to_texture) {
            BeginTextureMode(target);
        } else {
            BeginDrawing();
        }
        if (has_bars) {
            ClearBackground(pal_color(PAL_SUMI_SCORCH));
        }
        /* 8. Post shader (paper fiber, subtle pooling edge, warm vignette) */
        render_post_draw(r);
        BeginMode2D(ui_cam);
        draw_ui_layers(r, g, ui);
        EndMode2D();
    } else {
        if (to_texture) {
            BeginTextureMode(target);
        } else {
            BeginDrawing();
        }
        ClearBackground(has_bars ? pal_color(PAL_SUMI_SCORCH) : pal_color(PAL_PAPER_ACT1));
        draw_world_layers(r, g, ui, vp, false);
        BeginMode2D(ui_cam);
        draw_ui_layers(r, g, ui);
        EndMode2D();
    }

    if (has_bars) {
        draw_letterbox_bars(vp, target_w, target_h);
    }

    rlDrawRenderBatchActive();
    r->metrics.draw_ms = (GetTime() - t0) * 1000.0;
    r->last_metrics = r->metrics;
    if (to_texture) {
        EndTextureMode();
    } else {
        EndDrawing();
    }
}

void render_draw(RenderState *r, const GameState *g, const UiView *ui)
{
    if (r == NULL || g == NULL) {
        return;
    }
    const RenderTexture2D unused = {0};
    render_draw_internal(r, g, ui, false, unused);
}

void render_draw_to_texture(RenderState *r, const GameState *g, const UiView *ui,
                            RenderTexture2D target)
{
    if (r == NULL || g == NULL || target.id == 0 || target.id == r->scene.id ||
        target.id == r->bg_cache.id) {
        return;
    }
    render_draw_internal(r, g, ui, true, target);
}

void render_invalidate_fluid_cache(RenderState *r) { render_fluid_invalidate(r); }

void render_close(RenderState *r)
{
    if (r == NULL) {
        return;
    }
    render_props_close(r);
    render_yokai_close(r);
    render_sprites_close(r);
    render_fonts_close(r);
    render_post_close(r);
    render_fluid_close(r);
    render_paper_close(r);
    if (r->batch != NULL) {
        rlSetRenderBatchActive(NULL);
        rlUnloadRenderBatch(*r->batch);
        free(r->batch);
    }
    memset(r, 0, sizeof *r);
}
