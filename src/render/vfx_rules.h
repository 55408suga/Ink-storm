#ifndef INK_RENDER_VFX_RULES_H
#define INK_RENDER_VFX_RULES_H

#include "game.h"

#include <stdbool.h>
#include <stdint.h>

#define VFX_ENEMY_INTRO_SECONDS 3.5f
#define VFX_BOSS_BANNER_SECONDS 2.2f
#define VFX_HINT_SHOW_SECONDS 4.0f
#define VFX_MAX_SHAKES 8
#define VFX_MAX_PUNCH_ZOOM 0.04f
#define VFX_CHAIN_CAP 12
#define VFX_ENSO_LOOP_PTS 48
#define VFX_BOSS_DEATH_BURST_SECONDS 0.50f
#define VFX_BOSS_DEATH_SECONDS 1.40f
#define VFX_MAX_URGENT 3
#define VFX_URGENT_SECONDS 0.95f
#define VFX_TALL_BANNER_SECONDS 2.1f
/* Big effects on screen at once (art-direction.md §7). */
#define VFX_MAX_MAJOR 2
/* The largest catch whose ring is not a big effect. */
#define VFX_ENSO_MODEST_CATCH 5

typedef struct {
    float amp;
    float t;
} VfxShakeSlot;

typedef struct {
    VfxShakeSlot slots[VFX_MAX_SHAKES];
} VfxShakePool;

typedef struct {
    bool active;
    int32_t priority;
    float age;
} VfxSealRank;

typedef struct {
    float fx_cd;
    float shake_cd;
    float streak_t;
    float callout_cd;
} VfxThunderburstThrottle;

typedef struct {
    bool full_burst;
    bool show_callout;
    float shake_amp;
    float shake_dur;
} VfxThunderburstFx;

typedef enum {
    VFX_BOSS_CUE_NONE = 0,
    VFX_BOSS_CUE_TENGU_P1,
    VFX_BOSS_CUE_TENGU_P2,
    VFX_BOSS_CUE_NUE_MOVING,
    VFX_BOSS_CUE_NUE_GROUNDED,
    VFX_BOSS_CUE_RYU_P1,
    VFX_BOSS_CUE_RYU_P2,
    VFX_BOSS_CUE_RYU_P3,
    VFX_BOSS_CUE_RYU_FLINCH,
    VFX_BOSS_CUE_BREAK,
    VFX_BOSS_CUE_VORTEX_CLASH,
    VFX_BOSS_CUE_TENGU_FEATHER,
    VFX_BOSS_CUE_RYU_LIGHTNING_ROD,
    VFX_BOSS_CUE_COUNT
} VfxBossCue;

typedef struct {
    bool visible;
    float alpha;
    float scale;
    bool alert;
} VfxShrineBar;

/* One camera push-in at a time; the focus stays fixed on screen while the zoom eases back. */
typedef struct {
    float x, y;
    float amp;
    float t, dur;
} VfxPunch;

typedef struct {
    int32_t tier; /* 0: one foe, 1: two, 2: showpiece (3+), 3: grand (6+) */
    float stroke_w;
    float wash_a; /* how far the paper inside clears when the loop shuts */
    float life;
    float punch, punch_dur;
    float shake, shake_dur;
    float callout_size;
    bool flash;
} VfxEnsoStyle;

typedef struct {
    float energy; /* 0..1, saturates at VFX_CHAIN_CAP */
    int32_t flicks;
    int32_t drops;
    float reach;
    float punch;
    bool gold;
} VfxKillStyle;

typedef struct {
    float bloom;    /* spreading ink, 0..1 */
    float burst;    /* 0 before the burst, then 0..1 */
    float figure_a; /* opacity of the slain figure */
    float darken;   /* 0..1 towards solid ink */
    float tremble;  /* px */
} VfxBossDeathPose;

typedef struct {
    float x, y, vx, vy;
    float radius;
} VfxThreat;

typedef struct {
    int32_t index;
    float eta;    /* seconds until it reaches the shrine */
    float urgent; /* 0..1 */
} VfxUrgent;

typedef struct {
    float x, y, w, h; /* centre and full size */
} VfxBox;

bool vfx_event_bypasses_fx_budget(GameEventType type);
bool vfx_enemy_intro_shown_in(RunPhase phase);
int32_t vfx_rank_top_two(const VfxSealRank *seals, int32_t n, int32_t out[2]);
void vfx_thunderburst_throttle_update(VfxThunderburstThrottle *st, float dt);
VfxThunderburstFx vfx_thunderburst_throttle_consume(VfxThunderburstThrottle *st);
VfxBossCue vfx_boss_cue(const GameState *g);
VfxShrineBar vfx_shrine_bar_style(int32_t hp, int32_t max_hp, float hit_t, float time_s,
                                  bool reduce_flash);
float vfx_bottom_dock_y(float strip_w, float strip_h, int32_t relic_count, bool has_showcase_badge);
float vfx_hint_strip_alpha(float remaining_t);
float vfx_enemy_intro_alpha(float elapsed_t);
float vfx_boss_banner_alpha(float remaining_t);
void vfx_shake_reset(VfxShakePool *pool);
void vfx_shake_add(VfxShakePool *pool, float amp, float dur);
void vfx_shake_step(VfxShakePool *pool, float dt, float *out_amp, float *out_t, float *out_mag);

float vfx_ease_out(float u);
float vfx_ease_in(float u);
float vfx_ease_in_out(float u);
/* Overshoots 1 by about 10% before settling. */
float vfx_ease_out_back(float u);
/* 0 -> 1 over the first `attack` share of u, then back to 0 at u = 1. */
float vfx_pulse(float u, float attack);

/* Share of the frame time that sparks and strokes advance by: impacts hold them for a moment. */
float vfx_time_scale(float hitstop_t, float hold_t);

void vfx_punch_add(VfxPunch *p, float x, float y, float amp, float dur);
void vfx_punch_step(VfxPunch *p, float dt);
float vfx_punch_zoom(const VfxPunch *p, float shake_scale, bool reduce_flash);

VfxEnsoStyle vfx_enso_style(int32_t captured);
VfxKillStyle vfx_kill_style(int32_t chain, int32_t kills_in_window);
bool vfx_chain_callout_at(int32_t chain);
VfxBossDeathPose vfx_boss_death_pose(float t);
/* Lub-dub strength 0..1 of a shrine in danger; 0 while it is healthy. */
float vfx_heartbeat(float time_s, int32_t hp, int32_t max_hp, bool reduce_flash);
/* Opacity share left to decorative effects once many threats are on screen. */
float vfx_crowd_dim(int32_t threats);

/* Closed loop of VFX_ENSO_LOOP_PTS points around the centroid. Falls back to a hand-drawn circle
 * when the recorded stroke (oldest first) holds no loop that encloses it. */
bool vfx_enso_loop(const GameVec2 *path, int32_t n, float cx, float cy, float radius, uint32_t seed,
                   GameVec2 out[VFX_ENSO_LOOP_PTS]);
bool vfx_point_in_loop(const GameVec2 *loop, int32_t n, float x, float y);

/* The few shots or charging foes that will reach the shrine first, soonest first. */
int32_t vfx_rank_urgent(const VfxThreat *threats, int32_t n, float shrine_x, float shrine_y,
                        float shrine_r, VfxUrgent out[VFX_MAX_URGENT]);

/* Nearest free spot above or below for a callout, on screen and off the boxes already taken. Stays
 * put when nothing nearby is free. */
void vfx_place_callout(VfxBox *box, const VfxBox *taken, int32_t taken_n);

/* Tall side banner (formation, omen): 0..1 reveal of the k-th of n glyphs, and overall opacity. */
float vfx_tall_banner_alpha(float elapsed_t);
float vfx_tall_banner_glyph(float elapsed_t, int32_t k, int32_t n);

#endif
