#ifndef INK_RENDER_INTERNAL_H
#define INK_RENDER_INTERNAL_H

#include "palette.h"
#include "render.h"
#include "render_rules.h"

#include <stdbool.h>
#include <stdint.h>

#define RENDER_FAULT_SHADER (UINT32_C(1) << 0)
#define RENDER_FAULT_FONT (UINT32_C(1) << 1)
#define RENDER_FAULT_SPRITES (UINT32_C(1) << 2)

typedef struct {
    float w_max;
    float w_min_ratio;
    float entry;
    float exit;
    float dry;
    uint32_t seed;
} BrushProfile;

typedef struct {
    PaletteId color;
    float alpha;
} InkTone;

typedef enum { SEAL_HAKUBUN = 0, SEAL_SHUBUN } SealStyle;

/* GPU resource helpers (render.c). A shader that failed to compile still owns its locs array, and
 * an FBO can carry valid ids while its attachments are incomplete. */
void render_discard_shader(Shader shader);

/* Blend mode tracking (counts switches for F1 budget <= 12) */
void render_set_blend(RenderState *r, int mode);
void render_reset_blend(RenderState *r);
void render_begin_scissor(const RenderState *r, Rectangle logical_rc);

/* Paper, background cache & terrain (paper.c) */
#define RENDER_BG_PAD 16
void render_paper_init(RenderState *r);
void render_paper_close(RenderState *r);
void render_paper_prepare_bg(RenderState *r, BgKey key);
void render_paper_draw_bg(RenderState *r, BgKey key);
void render_paper_draw_terrain(RenderState *r, const GameState *g, int act_index);
void render_paper_draw_weather(RenderState *r, const GameState *g, int act_index);
/* Sumi-e landscapes baked into the background cache (scenery.c) */
void render_scenery_draw(RenderState *r, BgKey key);

/* Fluid visualization (fluid_view.c) */
void render_fluid_init(RenderState *r, const RenderOptions *opt);
void render_fluid_close(RenderState *r);
void render_fluid_invalidate(RenderState *r);
bool render_fluid_gpu_active(const RenderState *r);
void render_fluid_update_and_draw(RenderState *r, const GameState *g);

/* Post-processing shader (post_fx.c) */
void render_post_init(RenderState *r, const RenderOptions *opt);
void render_post_close(RenderState *r);
/* 出力先を束縛する前に呼ぶ。false なら直接描画する */
bool render_post_prepare(RenderState *r);
void render_post_draw(const RenderState *r);

/* Fonts & text measurement cache (fonts.c) */
void render_fonts_init(RenderState *r, const RenderOptions *opt);
void render_fonts_close(RenderState *r);
Vector2 render_measure_text(const RenderState *r, const char *text, float size, bool title_font);
void render_draw_text(const RenderState *r, const char *text, Vector2 pos, float size,
                      PaletteId color, float alpha, bool title_font);
void render_draw_text_id(const RenderState *r, TextId id, Vector2 pos, float size, PaletteId color,
                         float alpha, bool title_font);
void render_draw_text_centered(const RenderState *r, const char *text, Vector2 center, float size,
                               PaletteId color, float alpha, bool title_font);
void render_draw_number_fixed(const RenderState *r, const char *digits, Vector2 pos, float size,
                              PaletteId color, float alpha);
float render_measure_number_fixed(const RenderState *r, const char *digits, float size);
void render_draw_text_fit(const RenderState *r, const char *text, Vector2 center, float max_w,
                          float size, float min_size, PaletteId color, float alpha,
                          bool title_font);
float render_draw_text_wrapped(const RenderState *r, const char *text, Rectangle box, float size,
                               float min_size, PaletteId color, float alpha, bool title_font,
                               bool center);
void render_layout_text_fit(const RenderState *r, const char *text, Vector2 center, float max_w,
                            float size, float min_size, bool title_font, RenderCachedText *out);
void render_layout_text_wrapped(const RenderState *r, const char *text, Rectangle box, float size,
                                float min_size, bool title_font, bool center,
                                RenderCachedText *out);
void render_draw_cached_text(const RenderState *r, const RenderCachedText *ct, PaletteId color,
                             float alpha);

/* Entities (draw_entities.c) */
void render_draw_entities(RenderState *r, const GameState *g, int act_index, bool reduce_flash);

/* Overhaul yokai (draw_yokai.c). Covers the dissolve too; false when the entity is not one of them
 */
/* The drawn bodies stand taller than their hit circles; status marks are laid around this instead
 */
TransformComp render_yokai_status_body(const GameState *g, EntityId id);
void render_draw_yokai_halos(RenderState *r, const GameState *g, int act_index);
bool render_draw_yokai(RenderState *r, const GameState *g, EntityId id, uint32_t seed,
                       int act_index, float alpha);
bool render_draw_yokai_ghost(RenderState *r, const GameState *g, const VfxGhost *ghost,
                             int act_index);
/* A 達磨 layer in flight: slot 2 is the lowest drum, 0 the top one; spin in radians */
void render_draw_daruma_layer(RenderState *r, Vector2 at, Vector2 dir, int slot, float spin,
                              int act_index, float alpha);

/* Stage props, 見切り ring, 円相 guide, secret-art bodies and the 宵闇 veil (draw_props.c) */
void render_props_init(RenderState *r);
void render_props_close(RenderState *r);
void render_draw_ground_props(RenderState *r, const GameState *g, int act_index);
void render_draw_flying_props(RenderState *r, const GameState *g, int act_index);
void render_draw_enso_guide(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_darkness(RenderState *r, const GameState *g);
/* Shots, 天狗礫 stones and 火鳥 (draw_shots.c). false without the part atlas: the caller then draws
 * the plain body over the 見切り / 加護 / 円相 marks already laid down */
bool render_draw_shot(RenderState *r, const GameState *g, EntityId id, Vector2 pos, Vector2 dir,
                      float radius, int act_index);

/* VFX (vfx.c) */
void render_vfx_draw_world(RenderState *r, const GameState *g, const UiView *ui);
void render_vfx_draw_flash(RenderState *r, const UiView *ui);
void render_vfx_draw_ui(RenderState *r, const GameState *g);
Vector2 render_vfx_shake_offset(const RenderState *r, const UiView *ui);
/* World camera with shake and impact push-in; the zoom never drops below 1, so the padded
 * background still covers the frame. */
Camera2D render_vfx_camera(const RenderState *r, const UiView *ui, RenderViewport vp);
/* Where a world point lands on the logical screen once shake and punch zoom have moved it. */
Vector2 render_vfx_on_screen(const RenderState *r, const UiView *ui, Vector2 world);

/* Banner & intro durations */
#define RENDER_ENEMY_INTRO_SECONDS VFX_ENEMY_INTRO_SECONDS
#define RENDER_BOSS_BANNER_SECONDS VFX_BOSS_BANNER_SECONDS

/* HUD & UI (hud.c, ui_reward.c, ui_result.c, ui_banner.c, ui_lobby.c, ui_shop.c, ui_pause.c,
 * ui_settings.c, xray.c) */
void render_draw_shrine_hp_bar(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_hud(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_brush_cursor(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_reward_ui(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_result_ui(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_banners(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_clear_banner(RenderState *r);
void render_draw_hint_strip(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_lobby_ui(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_guide_ui(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_brush_select_ui(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_bokuan_ui(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_goals_ui(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_daily_ui(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_pause_ui(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_settings_ui(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_showcase_overlay(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_xray(const RenderState *r, const GameState *g);

#endif
