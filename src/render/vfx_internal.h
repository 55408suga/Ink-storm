#ifndef INK_RENDER_VFX_INTERNAL_H
#define INK_RENDER_VFX_INTERNAL_H

#include "render_internal.h"

/* Parts shared by the effect files: vfx.c owns the pools, vfx_draw.c draws the pooled strokes,
 * vfx_scene.c and vfx_ougi.c hold the staged moments, char_anim.c remembers the figures. */

void vfx_add_shake(RenderState *r, float amp, float dur);
void vfx_add_flash(RenderState *r, float dur);
/* No direction (0, 0) throws the drops all around. */
void vfx_spawn_burst(RenderState *r, float x, float y, float dx, float dy, int count, float speed,
                     float size, float life, PaletteId pal, bool add_wash);
void vfx_spawn_flecks(RenderState *r, float x, float y, int count, float speed, float life);
void vfx_spawn_embers(RenderState *r, float x, float y, float spread, int count, float life);
VfxStroke *vfx_push_stroke(RenderState *r, VfxStrokeKind kind, float x, float y, float dx, float dy,
                           float radius, float life);
/* Directional ink: flung flicks, drops and a soaked patch, scaled together by reach. */
void vfx_spawn_splash(RenderState *r, float x, float y, float dx, float dy, float reach, int flicks,
                      int drops, PaletteId pal);
void vfx_push_bolt(RenderState *r, float x1, float y1, float x2, float y2, float life);
void vfx_push_callout(RenderState *r, TextId text_id, int32_t count_arg, float x, float y,
                      PaletteId color, bool large, float life);
VfxScene *vfx_push_scene(RenderState *r, VfxSceneKind kind, float x, float y, float radius,
                         float life);
void vfx_push_pin(RenderState *r, EntityId id, float x, float y, float size, float life);

/* Tapered brush flick from a to b, bowed by bend x length. */
void vfx_flick(RenderState *r, Vector2 a, Vector2 b, float bend, float w, InkTone tone, float dry,
               uint32_t seed, float reveal);
/* Blade-like line that thins to nothing at both ends. */
void vfx_lens(RenderState *r, Vector2 a, Vector2 b, float w, InkTone tone, uint32_t seed);
float vfx_seed_f01(uint32_t seed, uint32_t k);
/* Rays of a burst worth drawing right now: a crowded field gets by with fewer. */
int vfx_ray_count(const RenderState *r, int n);
/* 稲妻: the same tapered stroke with its corners kept sharp. */
void vfx_zigzag(RenderState *r, const Vector2 *pts, int n, float w, InkTone tone, uint32_t seed);
/* Thrown stroke: heavy where it leaves the source, a point where it lands. */
void vfx_ray(RenderState *r, Vector2 a, Vector2 b, float w, InkTone tone, float dry, uint32_t seed);
/* 潑墨: one flung blot with uneven spikes. bias 0 throws it all around, 1 along dir; grow 0..1
 * shoots the spikes out of the body. */
typedef struct {
    float rad;
    Vector2 dir;
    float bias;
    int spikes;
    float grow;
    uint32_t seed;
} VfxSplat;
void vfx_splat(RenderState *r, Vector2 c, const VfxSplat *sp, PaletteId pal, float alpha);
/* Bloom with no edge at all */
void vfx_soft(RenderState *r, Vector2 c, float rx, float ry, PaletteId pal, float alpha);
/* A loop laid down by a loaded brush: bristles that swell, thin and dry out separately. */
void vfx_brush_loop(RenderState *r, const Vector2 *pts, int n, Vector2 centre, float w,
                    PaletteId pal, float alpha, float dry, uint32_t seed, float reveal);

bool vfx_scene_consume(RenderState *r, const GameState *g, const GameEvent *ev);
void vfx_scene_update(RenderState *r, const GameState *g, float dt, float fx_dt);
void vfx_scene_draw(RenderState *r, const GameState *g, const VfxScene *s, bool ground);
bool vfx_scene_is_major(const VfxScene *s);
/* Counts a big scene against the limit on screen. False when there was no room and the scene was
 * switched off; its words, sparks and camera still play. */
bool vfx_reserve_major(RenderState *r, VfxScene *s);
void vfx_scene_draw_pins(RenderState *r, const GameState *g);

void vfx_ougi_consume(RenderState *r, const GameState *g, const GameEvent *ev);
void vfx_ougi_update(RenderState *r, const GameState *g, VfxScene *s);
void vfx_ougi_draw(RenderState *r, const GameState *g, const VfxScene *s, bool ground);

/* Embers, ink wake and live cyclones left by what an art set loose */
void vfx_ougi_track(RenderState *r, const GameState *g);
void vfx_ougi_draw_cyclones(RenderState *r, const GameState *g);

void render_draw_tall_banner(RenderState *r);
void render_draw_reward_ceremony(RenderState *r);

void char_anim_reset(RenderState *r);
void char_anim_on_event(RenderState *r, const GameState *g, const GameEvent *ev);
void char_anim_update(RenderState *r, const GameState *g, float dt, float fx_dt);
/* Everything the figure is doing right now, folded into one pose. */
SpritePose char_anim_pose(const RenderState *r, const GameState *g, EntityId id);
const CharAnim *char_anim_get(const RenderState *r, EntityId id);

#endif
