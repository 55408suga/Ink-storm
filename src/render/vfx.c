#include "ink_prims.h"
#include "render_internal.h"
#include "sprites.h"
#include "vfx_internal.h"
#include "vfx_rules.h"

#include "core.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const float k_vfx_two_pi = 6.28318530718f;

void vfx_add_shake(RenderState *r, float amp, float dur)
{
    vfx_shake_add(&r->shake_pool, amp, dur);
    vfx_shake_step(&r->shake_pool, 0.0f, &r->shake_amp, &r->shake_t, &r->shake_mag);
}

void vfx_add_flash(RenderState *r, float dur)
{
    /* Rate limit full-screen flashes to <= 3 per second (art-direction §9.7) */
    int recent = 0;
    for (int i = 0; i < r->flash_count; ++i) {
        if (r->vfx_time - r->flash_times[i] < 1.0f) {
            r->flash_times[recent++] = r->flash_times[i];
        }
    }
    r->flash_count = recent;
    if (r->flash_count >= 3) {
        return;
    }
    r->flash_times[r->flash_count++] = r->vfx_time;
    if (dur > r->flash_t) {
        r->flash_t = dur;
    }
}

static void push_spark(RenderState *r, VfxSpark s)
{
    r->sparks[r->spark_cursor] = s;
    r->spark_cursor = (r->spark_cursor + 1) % RENDER_MAX_SPARKS;
}

void vfx_spawn_burst(RenderState *r, float x, float y, float dx, float dy, int count, float speed,
                     float size, float life, PaletteId pal, bool add_wash)
{
    const float base_ang = (dx != 0.0f || dy != 0.0f) ? atan2f(dy, dx) : 0.0f;
    const float spread = (dx != 0.0f || dy != 0.0f) ? 0.65f : k_vfx_two_pi;
    if (add_wash) {
        push_spark(r, (VfxSpark){
                          .active = true,
                          .x = x,
                          .y = y,
                          .vx = dx * 18.0f,
                          .vy = dy * 18.0f,
                          .size = size * 2.2f,
                          .age = 0.0f,
                          .life = life,
                          .color_id = (int32_t)pal,
                          .seed = (uint32_t)(ink_rng_next(&r->vfx_rng) & 0xffffffffu),
                          .is_wash = true,
                      });
    }
    for (int i = 0; i < count; ++i) {
        const float ang = base_ang + (ink_rng_f01(&r->vfx_rng) - 0.5f) * spread * 2.0f;
        const float sp = speed * (0.45f + 0.85f * ink_rng_f01(&r->vfx_rng));
        push_spark(r, (VfxSpark){
                          .active = true,
                          .x = x,
                          .y = y,
                          .vx = cosf(ang) * sp,
                          .vy = sinf(ang) * sp,
                          .size = size * (0.6f + 0.7f * ink_rng_f01(&r->vfx_rng)),
                          .age = 0.0f,
                          .life = life * (0.65f + 0.45f * ink_rng_f01(&r->vfx_rng)),
                          .color_id = (int32_t)pal,
                          .seed = (uint32_t)(ink_rng_next(&r->vfx_rng) & 0xffffffffu),
                          .is_wash = false,
                      });
    }
}

void vfx_spawn_flecks(RenderState *r, float x, float y, int count, float speed, float life)
{
    for (int i = 0; i < count; ++i) {
        const float ang = ink_rng_f01(&r->vfx_rng) * k_vfx_two_pi;
        const float sp = speed * (0.35f + 0.85f * ink_rng_f01(&r->vfx_rng));
        push_spark(r, (VfxSpark){
                          .active = true,
                          .x = x,
                          .y = y,
                          .vx = cosf(ang) * sp,
                          .vy = sinf(ang) * sp - speed * 0.25f,
                          .size = 2.4f + 3.0f * ink_rng_f01(&r->vfx_rng),
                          .life = life * (0.7f + 0.5f * ink_rng_f01(&r->vfx_rng)),
                          .color_id = (int32_t)((i & 1) != 0 ? PAL_KIN_HOT : PAL_KIN),
                          .seed = (uint32_t)(ink_rng_next(&r->vfx_rng) & 0xffffffffu),
                          .look = (int32_t)VFX_SPARK_FLECK,
                          .grav = 170.0f,
                      });
    }
}

void vfx_spawn_embers(RenderState *r, float x, float y, float spread, int count, float life)
{
    for (int i = 0; i < count; ++i) {
        const float ang = ink_rng_f01(&r->vfx_rng) * k_vfx_two_pi;
        const float d = spread * sqrtf(ink_rng_f01(&r->vfx_rng));
        push_spark(r, (VfxSpark){
                          .active = true,
                          .x = x + cosf(ang) * d,
                          .y = y + sinf(ang) * d,
                          .vx = cosf(ang) * 26.0f,
                          .vy = -40.0f - 70.0f * ink_rng_f01(&r->vfx_rng),
                          .size = 3.0f + 3.4f * ink_rng_f01(&r->vfx_rng),
                          .life = life * (0.6f + 0.6f * ink_rng_f01(&r->vfx_rng)),
                          .color_id = (int32_t)((i % 3) == 0 ? PAL_SHU : PAL_SHU_HOT),
                          .seed = (uint32_t)(ink_rng_next(&r->vfx_rng) & 0xffffffffu),
                          .look = (int32_t)VFX_SPARK_EMBER,
                          .grav = -60.0f,
                      });
    }
}

/* These two reactions fire several times a second in a strong build, and a name repeated that often
 * only covers the fight; their fire, seals and bursts still answer every trigger. */
#define BLAZING_CALLOUT_GAP_S 6.0f
#define CATACLYSM_CALLOUT_GAP_S 3.0f

void vfx_push_bolt(RenderState *r, float x1, float y1, float x2, float y2, float life)
{
    r->bolts[r->bolt_cursor] = (VfxBolt){
        .active = true,
        .x1 = x1,
        .y1 = y1,
        .x2 = x2,
        .y2 = y2,
        .age = 0.0f,
        .life = life,
        .seed = (uint32_t)(ink_rng_next(&r->vfx_rng) & 0xffffffffu),
    };
    r->bolt_cursor = (r->bolt_cursor + 1) % RENDER_MAX_BOLTS;
}

static void push_seal(RenderState *r, TextId glyph, float x, float y, float size, SealStyle style,
                      SealPriority priority, float life)
{
    r->seals[r->seal_cursor] = (VfxSeal){
        .active = true,
        .glyph = glyph,
        .x = x,
        .y = y,
        .size = size,
        .style = (int32_t)style,
        .priority = (int32_t)priority,
        .age = 0.0f,
        .life = life,
    };
    r->seal_cursor = (r->seal_cursor + 1) % RENDER_MAX_SEALS;
}

static void push_callout_ex(RenderState *r, TextId text_id, int32_t count_arg, float x, float y,
                            PaletteId color, bool large, float life, bool is_break,
                            bool break_is_intruder)
{
    r->callouts[r->callout_cursor] = (VfxCallout){
        .active = true,
        .text_id = text_id,
        .count_arg = count_arg,
        .x = x,
        .y = y,
        .age = 0.0f,
        .life = life,
        .color_id = (int32_t)color,
        .large = large,
        .is_break_callout = is_break,
        .break_is_intruder = break_is_intruder,
    };
    r->callout_cursor = (r->callout_cursor + 1) % RENDER_MAX_CALLOUTS;
}

void vfx_push_callout(RenderState *r, TextId text_id, int32_t count_arg, float x, float y,
                      PaletteId color, bool large, float life)
{
    push_callout_ex(r, text_id, count_arg, x, y, color, large, life, false, false);
}

static void expire_break_callouts(RenderState *r, bool intruder)
{
    for (int i = 0; i < RENDER_MAX_CALLOUTS; ++i) {
        VfxCallout *c = &r->callouts[i];
        if (c->active && c->is_break_callout && c->break_is_intruder == intruder) {
            const float target = fmaxf(0.0f, c->life - 0.12f);
            if (c->age < target) {
                c->age = target;
            }
        }
    }
}

VfxStroke *vfx_push_stroke(RenderState *r, VfxStrokeKind kind, float x, float y, float dx, float dy,
                           float radius, float life)
{
    VfxStroke *s = &r->strokes[r->stroke_cursor];
    *s = (VfxStroke){
        .active = true,
        .kind = (int32_t)kind,
        .style = -1,
        .x = x,
        .y = y,
        .dx = dx,
        .dy = dy,
        .radius = radius,
        .spin = 1.0f,
        .age = 0.0f,
        .life = life,
        .seed = (uint32_t)(ink_rng_next(&r->vfx_rng) & 0xffffffffu),
        .pal = (int32_t)PAL_SUMI_DARK,
        .width = 1.0f,
    };
    r->stroke_cursor = (r->stroke_cursor + 1) % RENDER_MAX_STROKES;
    return s;
}

void vfx_spawn_splash(RenderState *r, float x, float y, float dx, float dy, float reach, int flicks,
                      int drops, PaletteId pal)
{
    VfxStroke *stain =
        vfx_push_stroke(r, VFX_STROKE_STAIN, x, y, dx, dy, reach * 0.42f, 0.62f + reach * 0.003f);
    stain->pal = (int32_t)pal;
    VfxStroke *splash = vfx_push_stroke(r, VFX_STROKE_SPLASH, x, y, dx, dy, reach, 0.42f);
    splash->pal = (int32_t)pal;
    splash->count = flicks;
    splash->width = 0.8f + reach * 0.004f;
    vfx_spawn_burst(r, x, y, dx, dy, drops, 130.0f + reach * 1.9f, 4.5f + reach * 0.035f, 0.52f,
                    pal, false);
}

VfxScene *vfx_push_scene(RenderState *r, VfxSceneKind kind, float x, float y, float radius,
                         float life)
{
    VfxScene *s = &r->scenes[r->scene_cursor];
    *s = (VfxScene){
        .active = true,
        .kind = (int32_t)kind,
        .x = x,
        .y = y,
        .radius = radius,
        .life = life,
        .seed = (uint32_t)(ink_rng_next(&r->vfx_rng) & 0xffffffffu),
    };
    r->scene_cursor = (r->scene_cursor + 1) % RENDER_MAX_SCENES;
    return s;
}

void vfx_push_pin(RenderState *r, EntityId id, float x, float y, float size, float life)
{
    r->pins[r->pin_cursor] = (VfxPin){
        .active = true,
        .id = id,
        .x = x,
        .y = y,
        .size = size,
        .life = life,
        .seed = (uint32_t)(ink_rng_next(&r->vfx_rng) & 0xffffffffu),
    };
    r->pin_cursor = (r->pin_cursor + 1) % RENDER_MAX_PINS;
}

static void push_pull(RenderState *r, float x, float y)
{
    const float a = ink_rng_f01(&r->vfx_rng) * k_vfx_two_pi;
    r->pulls[r->pull_cursor] = (VfxPull){
        .active = true,
        .x = x,
        .y = y,
        .vx = cosf(a) * 190.0f,
        .vy = sinf(a) * 190.0f,
        .life = 0.34f,
        .seed = (uint32_t)(ink_rng_next(&r->vfx_rng) & 0xffffffffu),
    };
    r->pull_cursor = (r->pull_cursor + 1) % RENDER_MAX_PULLS;
}

static bool fx_budget_allows(const RenderState *r, GameEventType type)
{
    return vfx_event_bypasses_fx_budget(type) || r->major_fx_active < VFX_MAX_MAJOR;
}

static void start_clear_banner(RenderState *r, TextId text)
{
    r->clear_banner_t = 1.0f;
    r->clear_banner_text = text;
}

static void enqueue_intro(RenderState *r, EnemyDefId def_id)
{
    if ((unsigned)def_id >= (unsigned)ENEMY_DEF_COUNT) {
        return;
    }
    if (r->intro_count >= RENDER_MAX_INTRO_QUEUE) {
        r->intro_head = (r->intro_head + 1) % RENDER_MAX_INTRO_QUEUE;
        r->intro_count--;
    }
    const int tail = (r->intro_head + r->intro_count) % RENDER_MAX_INTRO_QUEUE;
    r->intro_queue[tail] = def_id;
    r->intro_count++;
}

void render_reset_vfx(RenderState *r, uint64_t seed)
{
    if (r == NULL) {
        return;
    }
    r->vfx_rng = seed ^ UINT64_C(0x9e3779b97f4a7c15);
    if (r->vfx_rng == 0) {
        r->vfx_rng = 1;
    }
    r->vfx_time = 0.0f;
    r->rain_phase_x = 0.0f;
    r->rain_phase_y = 0.0f;
    render_invalidate_fluid_cache(r);
    r->guide_cache.valid = false;
    vfx_shake_reset(&r->shake_pool);
    r->shake_t = 0.0f;
    r->shake_amp = 0.0f;
    r->shake_mag = 0.0f;
    r->flash_t = 0.0f;
    r->flash_count = 0;
    memset(&r->thunderburst_fx, 0, sizeof r->thunderburst_fx);
    r->feather_callout_cd = 0.0f;
    r->lightning_rod_callout_cd = 0.0f;
    r->blazing_callout_cd = 0.0f;
    r->cataclysm_callout_cd = 0.0f;
    r->boss_banner_t = 0.0f;
    r->clear_banner_t = 0.0f;
    r->clear_banner_text = TEXT_NONE;
    r->gameover_drip_t = 0.0f;
    r->gameover_drip_active = false;
    r->victory_scroll_t = 0.0f;
    r->reward_anim_t = 0.0f;
    r->reward_reroll_t = 0.0f;
    r->last_reward_serial = 0;
    for (int i = 0; i < SKILL_COUNT; ++i) {
        r->skill_deny_t[i] = 0.0f;
    }
    r->shrine_flicker_t = 0.0f;
    r->major_fx_active = 0;
    r->wind_telegraph_t = 0.0f;
    r->wind_telegraph_dir = 0;
    r->ryu_trail_n = 0;
    r->ryu_trail_id = (EntityId){ECS_INVALID_INDEX, 0};
    r->ryu_awaken_t = 0.0f;
    r->ryu_ward_flash_t = 0.0f;
    r->prev_nue_id = (EntityId){ECS_INVALID_INDEX, 0};
    memset(r->prev_proj_bounces, 0, sizeof r->prev_proj_bounces);
    memset(r->prev_proj_gen, 0, sizeof r->prev_proj_gen);
    memset(r->sprite_face, 0, sizeof r->sprite_face);
    memset(r->sprite_turn_tick, 0, sizeof r->sprite_turn_tick);
    memset(r->sprite_face_gen, 0, sizeof r->sprite_face_gen);
    memset(&r->ryu_snap, 0, sizeof r->ryu_snap);
    r->sprite_frame.built = false;
    r->intro_head = 0;
    r->intro_count = 0;
    r->intro_t = 0.0f;

    memset(r->sparks, 0, sizeof r->sparks);
    memset(r->bolts, 0, sizeof r->bolts);
    memset(r->seals, 0, sizeof r->seals);
    memset(r->callouts, 0, sizeof r->callouts);
    memset(r->strokes, 0, sizeof r->strokes);
    memset(r->cracks, 0, sizeof r->cracks);
    memset(r->scenes, 0, sizeof r->scenes);
    memset(r->pins, 0, sizeof r->pins);
    memset(r->pulls, 0, sizeof r->pulls);
    r->scene_cursor = 0;
    r->pin_cursor = 0;
    r->pull_cursor = 0;
    r->punch = (VfxPunch){0};
    r->fx_hold_t = 0.0f;
    r->just_callout_cd = 0.0f;
    r->guard_callout_cd = 0.0f;
    r->blast_callout_cd = 0.0f;
    r->blast_chain_t = 0.0f;
    r->layer_callout_cd = 0.0f;
    r->torii_callout_cd = 0.0f;
    memset(r->ougi_callout_cd, 0, sizeof r->ougi_callout_cd);
    r->recent_kills = 0;
    r->recent_kill_t = 0.0f;
    r->threat_count = 0;
    r->shrine_kick_t = 0.0f;
    r->act_clear_pending = false;
    r->act_clear_wait_t = 0.0f;
    r->tall_banner_text = TEXT_NONE;
    r->tall_banner_t = 0.0f;
    r->tall_banner_omen = -1;
    r->reward_fx_t = 0.0f;
    r->reward_fx_ougi = -1;
    r->brush_gulp_t = 0.0f;
    r->enso_path_n = 0;
    memset(r->boss_phase_t, 0, sizeof r->boss_phase_t);
    char_anim_reset(r);
    r->spark_cursor = 0;
    r->bolt_cursor = 0;
    r->seal_cursor = 0;
    r->callout_cursor = 0;
    r->stroke_cursor = 0;
    r->crack_cursor = 0;
}

/* An intruder may fall just before the act boss; the act is only over once the last one bursts. */
static float boss_burst_wait(const RenderState *r)
{
    float wait = 0.0f;
    for (int i = 0; i < RENDER_MAX_SCENES; ++i) {
        const VfxScene *s = &r->scenes[i];
        if (s->active && s->kind == (int32_t)VFX_SCENE_BOSS_DEATH) {
            wait = fmaxf(wait, VFX_BOSS_DEATH_BURST_SECONDS - s->age);
        }
    }
    return wait;
}

static void show_act_clear(RenderState *r)
{
    r->act_clear_pending = false;
    (void)vfx_push_stroke(r, VFX_STROKE_ACT_WIPE, 0.0f, (float)INK_SCREEN_H * 0.5f, 1.0f, 0.0f,
                          (float)INK_SCREEN_W, 1.50f);
    (void)vfx_push_stroke(r, VFX_STROKE_PURIFY_RING, r->act_clear_x, r->act_clear_y, 0.0f, 0.0f,
                          1100.0f, 1.0f);
    push_seal(r, TEXT_SEAL_SLAY, (float)INK_SCREEN_W * 0.5f + 205.0f, 301.0f, 70.0f, SEAL_HAKUBUN,
              SEAL_PRIO_MILESTONE, 1.0f);
    start_clear_banner(r, TEXT_CALLOUT_ACT_CLEAR);
}

static void consume_kill(RenderState *r, const GameState *g, const GameEvent *ev)
{
    const EnemyDefId def = (EnemyDefId)ev->value;
    if (def == ENEMY_BOSS_RYU) {
        render_sprite_on_ryu_kill(r);
    }
    char_anim_on_event(r, g, ev);
    if (def == ENEMY_BOSS_RYU_ORB) {
        return;
    }
    if (game_is_boss_enemy(def)) {
        vfx_push_scene(r, VFX_SCENE_BOSS_DEATH, ev->x, ev->y, 150.0f, VFX_BOSS_DEATH_SECONDS)
            ->value = (int32_t)def;
        vfx_punch_add(&r->punch, ev->x, ev->y, 0.030f, 0.80f);
        return;
    }

    if ((ev->flags & EVF_ENSO) != 0u) {
        vfx_push_pin(r, (EntityId){ECS_INVALID_INDEX, 0}, ev->x, ev->y, 20.0f, 0.50f);
        vfx_push_stroke(r, VFX_STROKE_STAIN, ev->x, ev->y, ev->x2, ev->y2, 26.0f, 0.70f)->pal =
            (int32_t)PAL_SUMI_DARK;
        return;
    }
    r->recent_kills = r->recent_kill_t > 0.0f ? r->recent_kills + 1 : 1;
    r->recent_kill_t = 0.16f;
    const VfxKillStyle ks = vfx_kill_style(g->run.chain, r->recent_kills);
    if (def == ENEMY_HITODAMA) {
        /* Souls fall by the dozen: each one is a wisp, and only the tally pushes the camera. */
        vfx_spawn_splash(r, ev->x, ev->y, ev->x2, ev->y2, 40.0f + 10.0f * ks.energy, 2, 3,
                         PAL_SUMI_LIGHT);
        vfx_spawn_burst(r, ev->x, ev->y, 0.0f, -1.0f, 2, 90.0f, 4.0f, 0.45f, PAL_AO_HOT, false);
        vfx_punch_add(&r->punch, ev->x, ev->y, 0.7f * ks.punch, 0.24f);
        if (vfx_chain_callout_at(g->run.chain)) {
            vfx_push_callout(r, TEXT_CALLOUT_CHAIN, g->run.chain, ev->x, ev->y - 30.0f, PAL_KIN,
                             g->run.chain >= 10, 0.95f);
        }
        return;
    }
    const bool heavy = sprite_weight(def) >= SPR_WEIGHT_HEAVY;
    vfx_spawn_splash(r, ev->x, ev->y, ev->x2, ev->y2, ks.reach * (heavy ? 1.35f : 1.0f), ks.flicks,
                     ks.drops, PAL_SUMI_DARK);
    if ((ev->flags & DMG_FIRE) != 0u) {
        vfx_spawn_embers(r, ev->x, ev->y, 16.0f, 5, 0.70f);
    } else if ((ev->flags & DMG_STORM) != 0u) {
        vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 4, 240.0f, 4.6f, 0.24f, PAL_AO_HOT, false);
    }
    if (ks.gold) {
        vfx_spawn_flecks(r, ev->x, ev->y, 2 + (int)(ks.energy * 4.0f), 170.0f, 0.62f);
    }
    if (ks.punch > 0.0f || heavy) {
        vfx_punch_add(&r->punch, ev->x, ev->y, fmaxf(ks.punch, heavy ? 0.016f : 0.0f), 0.26f);
    }
    if ((ev->flags & DMG_SLAM) != 0) {
        vfx_push_callout(r, TEXT_CALLOUT_SLAM, 0, ev->x, ev->y - 24.0f, PAL_SHU, false, 0.80f);
    } else if (vfx_chain_callout_at(g->run.chain)) {
        vfx_push_callout(r, TEXT_CALLOUT_CHAIN, g->run.chain, ev->x, ev->y - 30.0f, PAL_KIN,
                         g->run.chain >= 10, 0.95f);
    }
}

static void consume_shrine_hit(RenderState *r, const GameEvent *ev)
{
    if ((ev->flags & EVF_SHRINE_BLOCKED) != 0) {
        (void)vfx_push_stroke(r, VFX_STROKE_WARD, ev->x, ev->y, ev->x2, ev->y2, 46.0f, 0.45f);
        vfx_spawn_burst(r, ev->x + ev->x2 * 34.0f, ev->y + ev->y2 * 34.0f, ev->x2, ev->y2, 6,
                        120.0f, 5.0f, 0.30f, PAL_KIN_HOT, false);
        return;
    }
    r->shrine_flicker_t = 0.45f;
    r->shrine_kick_t = 0.42f;
    r->shrine_kick_dx = -ev->x2;
    r->shrine_kick_dy = -ev->y2;
    r->cracks[r->crack_cursor] = (VfxCrack){
        .active = true,
        .x = ev->x,
        .y = ev->y,
        .dx = ev->x2,
        .dy = ev->y2,
        .age = 0.0f,
        .life = 0.45f,
        .seed = (uint32_t)(ink_rng_next(&r->vfx_rng) & 0xffffffffu),
    };
    r->crack_cursor = (r->crack_cursor + 1) % RENDER_MAX_CRACKS;
    (void)vfx_push_stroke(r, VFX_STROKE_SHRINE_HIT, ev->x, ev->y, ev->x2, ev->y2, 74.0f, 0.85f);
    vfx_spawn_burst(r, ev->x + ev->x2 * 40.0f, ev->y + ev->y2 * 40.0f, ev->x2, ev->y2, 8, 230.0f,
                    7.0f, 0.42f, PAL_SUMI_SCORCH, false);
    vfx_add_shake(r, 6.0f, 0.22f);
    vfx_punch_add(&r->punch, ev->x, ev->y, 0.018f, 0.30f);
    vfx_add_flash(r, 0.05f);
}

void render_consume_events(RenderState *r, const GameState *g)
{
    if (r == NULL || g == NULL) {
        return;
    }
    const int32_t count = g->event_count > GAME_MAX_EVENTS ? GAME_MAX_EVENTS : g->event_count;
    for (int32_t i = 0; i < count; ++i) {
        const GameEvent *ev = &g->events[i];
        r->events_seen++;

        switch (ev->type) {
        case EV_KILL:
            consume_kill(r, g, ev);
            break;
        case EV_DEFLECT:
            if ((ev->flags & EVF_ENSO) != 0u) {
                /* The seal already answered for everything inside it. */
                (void)vfx_push_stroke(r, VFX_STROKE_DEFLECT, ev->x, ev->y, ev->x2, ev->y2, 18.0f,
                                      0.24f);
                break;
            }
            if ((ev->flags & EVF_DEFLECT_JUST) != 0u) {
                (void)vfx_scene_consume(r, g, ev);
                break;
            }
            (void)vfx_push_stroke(r, VFX_STROKE_DEFLECT, ev->x, ev->y, ev->x2, ev->y2, 24.0f,
                                  0.20f);
            vfx_spawn_burst(r, ev->x, ev->y, ev->x2, ev->y2, 3, 170.0f, 4.6f, 0.22f, PAL_KIN,
                            false);
            if ((ev->flags & EVF_DEFLECT_FEATHER) != 0u) {
                vfx_spawn_burst(r, ev->x, ev->y, ev->x2, ev->y2, 10, 220.0f, 8.5f, 0.42f, PAL_SHU,
                                true);
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 6, 170.0f, 6.0f, 0.34f, PAL_KIN_HOT,
                                false);
                if (r->feather_callout_cd <= 0.0f) {
                    vfx_push_callout(r, TEXT_CALLOUT_FEATHER_COUNTER, 0, ev->x, ev->y - 30.0f,
                                     PAL_KIN, false, 1.00f);
                    r->feather_callout_cd = 0.20f;
                }
            }
            break;
        case EV_SLAM: {
            const bool heavy = sprite_weight((EnemyDefId)ev->value) >= SPR_WEIGHT_HEAVY;
            VfxStroke *slam = vfx_push_stroke(r, VFX_STROKE_SLAM, ev->x, ev->y, ev->x2, ev->y2,
                                              heavy ? 104.0f : 84.0f, 0.40f);
            slam->count = (ev->flags & EVF_SLAM_WALL) != 0u ? 1 : 0;
            vfx_spawn_splash(r, ev->x, ev->y, ev->x2, ev->y2, heavy ? 118.0f : 92.0f, 5, 9,
                             PAL_SUMI_SCORCH);
            vfx_add_shake(r, heavy ? 6.0f : 4.5f, 0.16f);
            vfx_punch_add(&r->punch, ev->x, ev->y, heavy ? 0.028f : 0.020f, 0.24f);
            break;
        }
        case EV_IGNITE:
            vfx_spawn_burst(r, ev->x, ev->y, 0.0f, -1.0f, 10, 110.0f, 8.0f, 0.65f, PAL_SHU_HOT,
                            false);
            if (r->blazing_callout_cd <= 0.0f) {
                vfx_push_callout(r, TEXT_CALLOUT_BLAZING, 0, ev->x, ev->y - 18.0f, PAL_SHU, true,
                                 1.25f);
                r->blazing_callout_cd = BLAZING_CALLOUT_GAP_S;
            }
            break;
        case EV_STORM_ZAP:
            vfx_push_bolt(r, ev->x, ev->y, ev->x2, ev->y2,
                          (ev->flags & EVF_ENSO) != 0u ? 0.34f : 0.22f);
            if ((ev->flags & EVF_STORM_LIGHTNING_ROD) != 0u) {
                vfx_push_bolt(r, ev->x, ev->y, ev->x2, ev->y2, 0.34f);
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, -1.0f, 8, 175.0f, 7.0f, 0.36f, PAL_AO_HOT,
                                false);
                vfx_spawn_burst(r, ev->x2, ev->y2, 0.0f, 0.0f, 10, 210.0f, 8.0f, 0.40f, PAL_KIN_HOT,
                                false);
                if (r->lightning_rod_callout_cd <= 0.0f) {
                    vfx_push_callout(r, TEXT_CALLOUT_LIGHTNING_ROD, 0, ev->x, ev->y - 32.0f,
                                     PAL_KIN, false, 1.05f);
                    r->lightning_rod_callout_cd = 0.25f;
                }
            }
            break;
        case EV_THUNDERBURST: {
            const VfxThunderburstFx fx = vfx_thunderburst_throttle_consume(&r->thunderburst_fx);
            if (fx.full_burst) {
                if (fx_budget_allows(r, ev->type)) {
                    (void)vfx_push_stroke(r, VFX_STROKE_THUNDERBURST, ev->x, ev->y, 0.0f, 0.0f,
                                          ev->x2 > 10.0f ? ev->x2 : 72.0f, 0.40f);
                    r->major_fx_active++;
                }
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 9, 250.0f, 10.0f, 0.42f, PAL_SHU,
                                true);
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 9, 260.0f, 9.0f, 0.40f, PAL_AO_HOT,
                                false);
            } else {
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 3, 185.0f, 6.5f, 0.26f, PAL_SHU,
                                false);
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 3, 195.0f, 6.0f, 0.24f, PAL_AO_HOT,
                                false);
            }
            if (fx.show_callout) {
                vfx_push_callout(r, TEXT_CALLOUT_THUNDERBURST, 0, ev->x, ev->y - 46.0f, PAL_SHU,
                                 false, 0.95f);
            }
            if (fx.shake_amp > 0.0f && fx.shake_dur > 0.0f) {
                vfx_add_shake(r, fx.shake_amp, fx.shake_dur);
            }
            break;
        }
        case EV_CATACLYSM:
            if (fx_budget_allows(r, ev->type)) {
                (void)vfx_push_stroke(r, VFX_STROKE_CATACLYSM, ev->x, ev->y, 0.0f, 0.0f,
                                      ev->x2 > 10.0f ? ev->x2 : 96.0f, 0.60f);
                r->major_fx_active++;
            }
            push_seal(r, TEXT_SEAL_SANGEN, ink_clampf(ev->x + 62.0f, 60.0f, INK_SCREEN_W - 60.0f),
                      ink_clampf(ev->y + 58.0f, 120.0f, INK_SCREEN_H - 60.0f), 50.0f, SEAL_HAKUBUN,
                      SEAL_PRIO_REACTION, 0.60f);
            vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 14, 290.0f, 10.0f, 0.60f, PAL_KIN_HOT,
                            true);
            vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 8, 220.0f, 8.0f, 0.50f, PAL_SHU, false);
            vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 8, 240.0f, 8.0f, 0.50f, PAL_AO_HOT, false);
            if (r->cataclysm_callout_cd <= 0.0f) {
                vfx_push_callout(r, TEXT_CALLOUT_CATACLYSM, 0, ev->x, ev->y - 64.0f, PAL_KIN, true,
                                 1.35f);
                r->cataclysm_callout_cd = CATACLYSM_CALLOUT_GAP_S;
            }
            vfx_add_shake(r, 9.0f, 0.34f);
            vfx_punch_add(&r->punch, ev->x, ev->y, 0.032f, 0.40f);
            vfx_spawn_flecks(r, ev->x, ev->y, 12, 260.0f, 0.85f);
            vfx_add_flash(r, 0.05f);
            break;
        case EV_WIND_TELEGRAPH:
            r->wind_telegraph_t = 1.5f;
            r->wind_telegraph_dir = ev->value;
            break;
        case EV_CYCLONE: {
            VfxStroke *swirl = vfx_push_stroke(r, VFX_STROKE_CYCLONE, ev->x, ev->y, 0.0f, 0.0f,
                                               ev->value > 0 ? (float)ev->value : 110.0f, 0.72f);
            swirl->style = (int32_t)g->config.brush_style;
            swirl->spin = (ev->flags & EVF_CYCLONE_CCW) != 0 ? -1.0f : 1.0f;
            vfx_punch_add(&r->punch, ev->x, ev->y, 0.012f, 0.30f);
            break;
        }
        case EV_GALE:
            vfx_push_stroke(r, VFX_STROKE_GALE, ev->x, ev->y, ev->x2, ev->y2, 240.0f, 0.36f)
                ->style = (int32_t)g->config.brush_style;
            break;
        case EV_ORB_PICKUP:
            push_pull(r, ev->x, ev->y);
            break;
        case EV_SHRINE_HIT:
            consume_shrine_hit(r, ev);
            break;
        case EV_SURGE_START:
            vfx_push_callout(r, TEXT_CALLOUT_SURGE, 0, ev->x, ev->y - 34.0f, PAL_KIN, false, 0.95f);
            vfx_spawn_flecks(r, ev->x, ev->y, 9, 190.0f, 0.60f);
            r->brush_gulp_t = 0.24f;
            break;
        case EV_BOSS_ENTER:
            if (fx_budget_allows(r, ev->type)) {
                r->boss_banner_t = RENDER_BOSS_BANNER_SECONDS;
                r->boss_banner_id = (EnemyDefId)ev->value;
                r->boss_banner_intruder = (ev->flags & EVF_BOSS_INTRUDER) != 0u;
            }
            if ((ev->flags & EVF_BOSS_INTRUDER) != 0u) {
                vfx_push_callout(r, TEXT_CALLOUT_BOSS_INTRUDER, 0, ev->x, ev->y - 44.0f, PAL_SHU,
                                 true, 1.35f);
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 14, 240.0f, 9.5f, 0.55f, PAL_SHU,
                                true);
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 8, 190.0f, 7.0f, 0.45f, PAL_KIN_HOT,
                                false);
                vfx_add_shake(r, 7.0f, 0.28f);
            } else {
                vfx_add_shake(r, 5.0f, 0.24f);
            }
            vfx_punch_add(&r->punch, ev->x, ev->y, 0.022f, 0.55f);
            break;
        case EV_BOSS_PHASE: {
            const bool is_intruder = (ev->flags & EVF_BOSS_INTRUDER) != 0u;
            expire_break_callouts(r, is_intruder);
            const EnemyComp *ben = game_enemy(g, g->run.boss_id);
            if (!is_intruder && ben != NULL && ben->def_id == ENEMY_BOSS_RYU) {
                r->ryu_awaken_t = 1.5f;
            }
            r->boss_phase_t[is_intruder ? 1 : 0] = SPRITE_PHASE_SECONDS;
            if (fx_budget_allows(r, ev->type)) {
                vfx_push_scene(r, VFX_SCENE_BOSS_PHASE, ev->x, ev->y, 130.0f, 1.50f)->value =
                    is_intruder ? 1 : 0;
                r->major_fx_active++;
            }
            vfx_add_shake(r, 7.0f, 0.30f);
            break;
        }
        case EV_BOSS_PART_BREAK: {
            const PaletteId pal =
                (ev->value == 0) ? PAL_SHU : ((ev->value == 1) ? PAL_AO : PAL_GOFUN);
            const PaletteId hot =
                (ev->value == 0) ? PAL_SHU_HOT : ((ev->value == 1) ? PAL_AO_HOT : PAL_SUMI_LIGHT);
            vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 14, 240.0f, 10.5f, 0.55f, pal, true);
            vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 8, 190.0f, 7.5f, 0.42f, hot, false);
            (void)vfx_push_stroke(r, VFX_STROKE_ORB_BREAK, ev->x, ev->y, (float)ev->value, 0.0f,
                                  52.0f, 0.48f);
            vfx_add_shake(r, 5.0f, 0.20f);
            vfx_punch_add(&r->punch, ev->x, ev->y, 0.022f, 0.30f);
            break;
        }
        case EV_BOSS_BREAK: {
            const bool is_intruder = (ev->flags & EVF_BOSS_INTRUDER) != 0u;
            if (ev->value == (int32_t)BOSS_BREAK_EV_START) {
                push_callout_ex(r, TEXT_CALLOUT_BOSS_BREAK, 0, ev->x, ev->y - 44.0f, PAL_KIN, true,
                                1.25f, true, is_intruder);
                push_seal(r, TEXT_SEAL_BREAK,
                          ink_clampf(ev->x + 54.0f, 90.0f, (float)INK_SCREEN_W - 90.0f),
                          ink_clampf(ev->y - 10.0f, 110.0f, (float)INK_SCREEN_H - 90.0f), 58.0f,
                          SEAL_HAKUBUN, SEAL_PRIO_REACTION, 0.80f);
                (void)vfx_push_stroke(r, VFX_STROKE_BREAK_RING, ev->x, ev->y, 0.0f, 0.0f, 92.0f,
                                      0.48f);
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 16, 250.0f, 9.5f, 0.55f, PAL_KIN_HOT,
                                true);
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 10, 180.0f, 6.5f, 0.45f, PAL_KIN,
                                false);
                vfx_spawn_flecks(r, ev->x, ev->y, 14, 280.0f, 0.90f);
                vfx_add_shake(r, 6.0f, 0.22f);
                vfx_punch_add(&r->punch, ev->x, ev->y, 0.034f, 0.42f);
            } else if (ev->value == (int32_t)BOSS_BREAK_EV_END) {
                expire_break_callouts(r, is_intruder);
            } else if (ev->value == (int32_t)BOSS_BREAK_EV_EXTEND) {
                (void)vfx_push_stroke(r, VFX_STROKE_BREAK_RING, ev->x, ev->y, 1.0f, 0.0f, 64.0f,
                                      0.38f);
                vfx_push_callout(r, TEXT_CALLOUT_THUNDER_PIN, 0, ev->x, ev->y - 44.0f, PAL_AO,
                                 false, 0.95f);
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 8, 160.0f, 6.5f, 0.36f, PAL_AO_HOT,
                                false);
            } else if (ev->value == (int32_t)BOSS_BREAK_EV_FLINCH) {
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 10, 190.0f, 7.5f, 0.40f, PAL_KIN_HOT,
                                false);
            } else if (ev->value == (int32_t)BOSS_BREAK_EV_COUNTER) {
                (void)vfx_push_stroke(r, VFX_STROKE_COUNTER, ev->x, ev->y, 0.0f, 0.0f, 136.0f,
                                      0.56f);
                vfx_push_callout(r, TEXT_CALLOUT_VORTEX_COUNTER, 0, ev->x, ev->y - 48.0f, PAL_KIN,
                                 true, 1.25f);
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 16, 280.0f, 9.5f, 0.52f, PAL_KIN_HOT,
                                true);
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 10, 220.0f, 8.0f, 0.45f, PAL_SHU,
                                false);
                vfx_add_shake(r, 7.5f, 0.28f);
                vfx_punch_add(&r->punch, ev->x, ev->y, 0.030f, 0.38f);
                vfx_add_flash(r, 0.04f);
            }
            break;
        }
        case EV_BOSS_WARD:
            r->ryu_ward_flash_t = 0.25f;
            vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 6, 130.0f, 5.5f, 0.25f, PAL_SUMI_DARK,
                            false);
            break;
        case EV_WAVE_CLEAR:
            if (!fx_budget_allows(r, ev->type)) {
                break;
            }
            (void)vfx_push_stroke(r, VFX_STROKE_PURIFY_RING, ev->x, ev->y, 0.0f, 0.0f, 900.0f,
                                  0.90f);
            push_seal(r, TEXT_SEAL_PURIFY, (float)INK_SCREEN_W * 0.5f + 205.0f, 301.0f, 62.0f,
                      SEAL_HAKUBUN, SEAL_PRIO_MILESTONE, 1.0f);
            vfx_spawn_burst(r, ev->x, ev->y, 0.0f, 0.0f, 12, 260.0f, 8.0f, 0.55f, PAL_GOFUN, true);
            vfx_spawn_flecks(r, ev->x, ev->y, 22, 420.0f, 1.10f);
            vfx_punch_add(&r->punch, ev->x, ev->y, 0.026f, 0.60f);
            start_clear_banner(r, TEXT_CALLOUT_WAVE_CLEAR);
            break;
        case EV_ACT_CLEAR:
            if (!fx_budget_allows(r, ev->type)) {
                break;
            }
            r->act_clear_x = ev->x;
            r->act_clear_y = ev->y;
            r->act_clear_wait_t = boss_burst_wait(r);
            r->act_clear_pending = true;
            if (r->act_clear_wait_t <= 0.0f) {
                show_act_clear(r);
            }
            break;
        case EV_PURIFY: {
            float dx = ev->x - ev->x2;
            float dy = ev->y - ev->y2;
            const float d = sqrtf(dx * dx + dy * dy);
            dx = d > 1e-3f ? dx / d : 0.0f;
            dy = d > 1e-3f ? dy / d : -1.0f;
            if (g->phase == RUN_PHASE_PLAYING) {
                /* A soul led home in the middle of a fight: a sigh, not a celebration. */
                vfx_spawn_burst(r, ev->x, ev->y, 0.0f, -1.0f, 3, 80.0f, 4.5f, 0.55f, PAL_GOFUN,
                                false);
                break;
            }
            vfx_spawn_burst(r, ev->x, ev->y, dx, dy, 6, 150.0f, 7.5f, 0.70f, PAL_GOFUN, true);
            vfx_spawn_burst(r, ev->x, ev->y, 0.0f, -1.0f, 4, 110.0f, 4.0f, 0.55f, PAL_KIN_HOT,
                            false);
            break;
        }
        case EV_REWARD_PICK:
            push_seal(r, TEXT_SEAL_DONE, (float)INK_SCREEN_W * 0.5f, (float)INK_SCREEN_H * 0.52f,
                      62.0f, SEAL_HAKUBUN, SEAL_PRIO_STAMP, 0.60f);
            if ((ev->flags & (EVF_REWARD_OUGI | EVF_REWARD_GOLD)) != 0u) {
                r->reward_fx_ougi = (ev->flags & EVF_REWARD_OUGI) != 0u ? ev->value : -1;
                r->reward_fx_t = r->reward_fx_ougi >= 0 ? 1.60f : 0.90f;
            }
            break;
        case EV_REWARD_REROLL:
            r->reward_reroll_t = 0.40f;
            break;
        case EV_ENEMY_INTRO:
            enqueue_intro(r, (EnemyDefId)ev->value);
            break;
        case EV_SKILL_DENIED:
            if (ev->value >= 0 && ev->value < SKILL_COUNT) {
                r->skill_deny_t[ev->value] = 0.30f;
            }
            break;
        case EV_GAME_OVER:
            r->gameover_drip_active = true;
            r->gameover_drip_t = 0.0f;
            break;
        case EV_VICTORY:
            r->victory_scroll_t = 0.0f;
            break;
        default:
            (void)vfx_scene_consume(r, g, ev);
            break;
        }
    }
}

static void spawn_brush_flavor(RenderState *r, const GameState *g)
{
    if (!g->player.painting || g->player.dry || g->player.stroke_speed <= 80.0f) {
        return;
    }
    const float cx = g->player.cursor_x;
    const float cy = g->player.cursor_y;
    const float ax = g->player.aim_x;
    const float ay = g->player.aim_y;
    const uint64_t t = g->ticks;
    switch (g->config.brush_style) {
    case BRUSH_STYLE_EMBER:
        if (t % 3u == 0u) {
            vfx_spawn_burst(r, cx, cy, 0.0f, -1.0f, 2, 70.0f, 4.8f, 0.34f, PAL_SHU_HOT, false);
            vfx_spawn_burst(r, cx - ax * 10.0f, cy - ay * 10.0f, -ax, -ay, 1, 40.0f, 3.2f, 0.42f,
                            PAL_KIN_HOT, false);
        }
        break;
    case BRUSH_STYLE_QUILL:
        if (t % 4u == 0u) {
            vfx_spawn_burst(r, cx, cy, 0.0f, 0.0f, 1, 80.0f, 3.0f, 0.20f, PAL_AO_HOT, false);
        }
        if (t % 10u == 0u) {
            const float a = ink_rng_f01(&r->vfx_rng) * k_vfx_two_pi;
            vfx_push_bolt(r, cx, cy, cx + cosf(a) * 22.0f, cy + sinf(a) * 22.0f, 0.12f);
        }
        break;
    case BRUSH_STYLE_HEAVY:
    default:
        if (t % 3u == 0u) {
            vfx_spawn_burst(r, cx, cy, -ax, -ay, 2, 60.0f, 6.5f, 0.40f, PAL_SUMI_DARK, false);
        }
        if (t % 12u == 0u) {
            vfx_push_stroke(r, VFX_STROKE_RIPPLE, cx, cy, ax, ay, 30.0f, 0.35f)->style =
                (int32_t)BRUSH_STYLE_HEAVY;
        }
        break;
    }
}

static void track_ryu_and_bounces(RenderState *r, const GameState *g)
{
    /* Track Ippitsu-Ryu head trail ring buffer (24 points) & Nue dash trail */
    const EnemyComp *ben = game_enemy(g, g->run.boss_id);
    const TransformComp *btr = game_transform(g, g->run.boss_id);
    if (ben != NULL && btr != NULL && ben->def_id == ENEMY_BOSS_RYU) {
        if (r->ryu_trail_id.index != g->run.boss_id.index ||
            r->ryu_trail_id.gen != g->run.boss_id.gen) {
            r->ryu_trail_id = g->run.boss_id;
            r->ryu_trail_n = 1;
            r->ryu_trail[0] = (Vector2){btr->x, btr->y};
        } else {
            const float dx = btr->x - r->ryu_trail[0].x;
            const float dy = btr->y - r->ryu_trail[0].y;
            if (dx * dx + dy * dy >= 16.0f || r->ryu_trail_n < 4) {
                const int n = r->ryu_trail_n < RENDER_RYU_TRAIL_LEN ? r->ryu_trail_n + 1
                                                                    : RENDER_RYU_TRAIL_LEN;
                for (int i = n - 1; i > 0; --i) {
                    r->ryu_trail[i] = r->ryu_trail[i - 1];
                }
                r->ryu_trail[0] = (Vector2){btr->x, btr->y};
                r->ryu_trail_n = n;
            }
        }
    } else {
        r->ryu_trail_n = 0;
        r->ryu_trail_id = (EntityId){ECS_INVALID_INDEX, 0};
    }

    if (ben != NULL && btr != NULL && ben->def_id == ENEMY_BOSS_NUE) {
        if (r->prev_nue_id.index == g->run.boss_id.index &&
            r->prev_nue_id.gen == g->run.boss_id.gen) {
            const float dx = btr->x - r->prev_nue_pos.x;
            const float dy = btr->y - r->prev_nue_pos.y;
            if (dx * dx + dy * dy > 400.0f) {
                (void)vfx_push_stroke(r, VFX_STROKE_NUE_TRAIL, r->prev_nue_pos.x, r->prev_nue_pos.y,
                                      btr->x, btr->y, 12.0f, 0.50f);
            }
        }
        r->prev_nue_id = g->run.boss_id;
        r->prev_nue_pos = (Vector2){btr->x, btr->y};
    } else {
        r->prev_nue_id = (EntityId){ECS_INVALID_INDEX, 0};
    }

    /* Detect bounce-orb ricochet and emit mini broken enso */
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        if (!g->ecs.alive[i]) {
            r->prev_proj_gen[i] = 0;
            continue;
        }
        const EntityId id = {.index = i, .gen = g->ecs.gen[i]};
        const ProjComp *pr = game_proj(g, id);
        const TransformComp *tr = game_transform(g, id);
        if (pr == NULL || tr == NULL || pr->kind != PROJ_BOUNCE_ORB) {
            r->prev_proj_gen[i] = 0;
            continue;
        }
        if (r->prev_proj_gen[i] == id.gen && pr->bounces_left < r->prev_proj_bounces[i]) {
            (void)vfx_push_stroke(r, VFX_STROKE_BOUNCE, tr->x, tr->y, 0.0f, 0.0f, 22.0f, 0.30f);
        }
        r->prev_proj_gen[i] = id.gen;
        r->prev_proj_bounces[i] = pr->bounces_left;
    }

    spawn_brush_flavor(r, g);
}

void render_update_vfx(RenderState *r, const GameState *g, float dt)
{
    if (r == NULL || g == NULL || dt <= 0.0f) {
        return;
    }
    r->vfx_time += dt;
    render_rain_advance(&r->rain_phase_x, &r->rain_phase_y, dt);

    const float fx_dt = dt * vfx_time_scale(g->hitstop_t, r->fx_hold_t);
    r->fx_step = fx_dt;
    vfx_shake_step(&r->shake_pool, dt, &r->shake_amp, &r->shake_t, &r->shake_mag);
    vfx_punch_step(&r->punch, dt);
    vfx_thunderburst_throttle_update(&r->thunderburst_fx, dt);
    float *const timers[] = {
        &r->flash_t,
        &r->feather_callout_cd,
        &r->lightning_rod_callout_cd,
        &r->shrine_flicker_t,
        &r->shrine_kick_t,
        &r->wind_telegraph_t,
        &r->ryu_awaken_t,
        &r->ryu_ward_flash_t,
        &r->fx_hold_t,
        &r->just_callout_cd,
        &r->guard_callout_cd,
        &r->blast_callout_cd,
        &r->layer_callout_cd,
        &r->torii_callout_cd,
        &r->recent_kill_t,
        &r->boss_banner_t,
        &r->clear_banner_t,
        &r->reward_reroll_t,
        &r->blast_chain_t,
        &r->reward_fx_t,
        &r->brush_gulp_t,
        &r->boss_phase_t[0],
        &r->boss_phase_t[1],
        &r->blazing_callout_cd,
        &r->cataclysm_callout_cd,
    };
    for (size_t i = 0; i < sizeof timers / sizeof timers[0]; ++i) {
        *timers[i] = fmaxf(0.0f, *timers[i] - dt);
    }
    for (int i = 0; i < OUGI_COUNT; ++i) {
        r->ougi_callout_cd[i] = fmaxf(0.0f, r->ougi_callout_cd[i] - dt);
    }
    if (r->act_clear_pending) {
        r->act_clear_wait_t -= dt;
        if (r->act_clear_wait_t <= 0.0f) {
            show_act_clear(r);
        }
    }
    if (r->tall_banner_text != TEXT_NONE) {
        r->tall_banner_t += dt;
        if (r->tall_banner_t >= VFX_TALL_BANNER_SECONDS) {
            r->tall_banner_text = TEXT_NONE;
        }
    }
    for (int s = 0; s < SKILL_COUNT; ++s) {
        if (r->skill_deny_t[s] > 0.0f) {
            r->skill_deny_t[s] = fmaxf(0.0f, r->skill_deny_t[s] - dt);
        }
    }
    if (r->gameover_drip_active) {
        r->gameover_drip_t = fminf(1.5f, r->gameover_drip_t + dt);
    }
    if (g->phase == RUN_PHASE_VICTORY || g->phase == RUN_PHASE_GAME_OVER) {
        r->victory_scroll_t = fminf(1.0f, r->victory_scroll_t + dt * 1.6f);
    } else {
        r->victory_scroll_t = 0.0f;
    }

    if (g->phase == RUN_PHASE_REWARD) {
        if (r->last_reward_serial != g->run.reward.serial) {
            r->last_reward_serial = g->run.reward.serial;
            r->reward_anim_t = 0.0f;
        }
        r->reward_anim_t = fminf(1.0f, r->reward_anim_t + dt * 2.5f);
    } else {
        r->reward_anim_t = 0.0f;
    }

    if (r->intro_count > 0 && r->boss_banner_t <= 0.0f && vfx_enemy_intro_shown_in(g->phase)) {
        r->intro_t += dt;
        if (r->intro_t >= RENDER_ENEMY_INTRO_SECONDS) {
            r->intro_head = (r->intro_head + 1) % RENDER_MAX_INTRO_QUEUE;
            r->intro_count--;
            r->intro_t = 0.0f;
        }
    }

    track_ryu_and_bounces(r, g);
    render_sprite_tick(r, g, dt);
    char_anim_update(r, g, dt, fx_dt);
    vfx_scene_update(r, g, dt, fx_dt);
    vfx_ougi_track(r, g);

    for (int i = 0; i < RENDER_MAX_SPARKS; ++i) {
        VfxSpark *p = &r->sparks[i];
        if (!p->active) {
            continue;
        }
        p->age += fx_dt;
        if (p->age >= p->life) {
            p->active = false;
            continue;
        }
        p->x += p->vx * fx_dt;
        p->y += p->vy * fx_dt;
        const float drag = 1.0f - 0.06f * (fx_dt / INK_FIXED_DT);
        p->vx *= fmaxf(0.0f, drag);
        p->vy = p->vy * fmaxf(0.0f, drag) + p->grav * fx_dt;
    }

    for (int i = 0; i < RENDER_MAX_PULLS; ++i) {
        VfxPull *p = &r->pulls[i];
        if (!p->active) {
            continue;
        }
        p->age += dt;
        const float px = p->x;
        const float py = p->y;
        const float pull = vfx_ease_in(p->age / p->life);
        p->x += p->vx * dt * (1.0f - pull);
        p->y += p->vy * dt * (1.0f - pull);
        p->x += (g->player.cursor_x - p->x) * pull;
        p->y += (g->player.cursor_y - p->y) * pull;
        p->vx = (p->x - px) / dt;
        p->vy = (p->y - py) / dt;
        if (p->age >= p->life) {
            p->active = false;
            r->brush_gulp_t = 0.24f;
        }
    }

    int major = r->boss_banner_t > 0.0f ? 1 : 0;
    for (int i = 0; i < RENDER_MAX_BOLTS; ++i) {
        if (r->bolts[i].active) {
            r->bolts[i].age += fx_dt;
            if (r->bolts[i].age >= r->bolts[i].life) {
                r->bolts[i].active = false;
            }
        }
    }
    for (int i = 0; i < RENDER_MAX_SEALS; ++i) {
        if (r->seals[i].active) {
            r->seals[i].age += dt;
            if (r->seals[i].age >= r->seals[i].life) {
                r->seals[i].active = false;
            }
        }
    }
    for (int i = 0; i < RENDER_MAX_CALLOUTS; ++i) {
        if (r->callouts[i].active) {
            r->callouts[i].age += dt;
            r->callouts[i].y -= 18.0f * dt;
            if (r->callouts[i].age >= r->callouts[i].life) {
                r->callouts[i].active = false;
            }
        }
    }
    for (int i = 0; i < RENDER_MAX_STROKES; ++i) {
        if (r->strokes[i].active) {
            r->strokes[i].age += fx_dt;
            if (r->strokes[i].age >= r->strokes[i].life) {
                r->strokes[i].active = false;
            } else if (r->strokes[i].kind == (int32_t)VFX_STROKE_ACT_WIPE ||
                       r->strokes[i].kind == (int32_t)VFX_STROKE_BOSS_BURST ||
                       r->strokes[i].kind == (int32_t)VFX_STROKE_THUNDERBURST ||
                       r->strokes[i].kind == (int32_t)VFX_STROKE_CATACLYSM) {
                major++;
            }
        }
    }
    for (int i = 0; i < RENDER_MAX_CRACKS; ++i) {
        if (r->cracks[i].active) {
            r->cracks[i].age += dt;
            if (r->cracks[i].age >= r->cracks[i].life) {
                r->cracks[i].active = false;
            }
        }
    }
    for (int i = 0; i < RENDER_MAX_SCENES; ++i) {
        major += (r->scenes[i].active && vfx_scene_is_major(&r->scenes[i])) ? 1 : 0;
    }
    r->major_fx_active = major;
}
