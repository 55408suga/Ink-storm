#include "vfx_rules.h"

#include "core.h"
#include "enemies/boss_break.h"
#include "sprite_rules.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* Milestones bypass the major-effect budget: a busy screen must never swallow the moment that
 * tells the player the wave or act is won, or that the boss has arrived. */
bool vfx_event_bypasses_fx_budget(GameEventType type)
{
    return type == EV_WAVE_CLEAR || type == EV_ACT_CLEAR || type == EV_BOSS_ENTER;
}

/* The intro strip is hidden during the purification, so its timer must not run there either, or
 * an intro queued near the end of a wave would expire unseen. */
bool vfx_enemy_intro_shown_in(RunPhase phase) { return phase == RUN_PHASE_PLAYING; }

/* Only two seals fit on screen at once; higher priority wins, then the newest (smallest age),
 * instead of whichever happened to sit at the lowest array slot. */
int32_t vfx_rank_top_two(const VfxSealRank *seals, int32_t n, int32_t out[2])
{
    out[0] = -1;
    out[1] = -1;
    if (seals == NULL) {
        return 0;
    }
    for (int32_t i = 0; i < n; ++i) {
        const VfxSealRank *s = &seals[i];
        if (!s->active) {
            continue;
        }
        for (int32_t slot = 0; slot < 2; ++slot) {
            const VfxSealRank *cur = out[slot] >= 0 ? &seals[out[slot]] : NULL;
            const bool better = cur == NULL || s->priority > cur->priority ||
                                (s->priority == cur->priority && s->age < cur->age);
            if (better) {
                if (slot == 0) {
                    out[1] = out[0];
                }
                out[slot] = i;
                break;
            }
        }
    }
    return (out[0] >= 0 ? 1 : 0) + (out[1] >= 0 ? 1 : 0);
}

void vfx_thunderburst_throttle_update(VfxThunderburstThrottle *st, float dt)
{
    if (st == NULL || !isfinite(dt) || dt <= 0.0f) {
        return;
    }
    st->fx_cd = fmaxf(0.0f, st->fx_cd - dt);
    st->shake_cd = fmaxf(0.0f, st->shake_cd - dt);
    st->streak_t = fmaxf(0.0f, st->streak_t - dt);
    st->callout_cd = fmaxf(0.0f, st->callout_cd - dt);
}

/* Bursts chained by a sweeping brush keep a small spark each, but the enso, callout and shake
 * stay spaced out, and shakes inside a streak stay soft until the sweep pauses: a full shake per
 * burst blurs the screen and the stacked callouts hide the field. */
VfxThunderburstFx vfx_thunderburst_throttle_consume(VfxThunderburstThrottle *st)
{
    if (st == NULL) {
        return (VfxThunderburstFx){
            .full_burst = true, .show_callout = true, .shake_amp = 4.2f, .shake_dur = 0.16f};
    }
    VfxThunderburstFx out = {0};
    if (st->fx_cd <= 0.0f) {
        out.full_burst = true;
        st->fx_cd = 0.42f;
    }
    if (st->callout_cd <= 0.0f) {
        out.show_callout = true;
        st->callout_cd = 1.40f;
    }
    if (st->shake_cd <= 0.0f) {
        const bool in_streak = st->streak_t > 0.0f;
        out.shake_amp = in_streak ? 2.0f : 4.2f;
        out.shake_dur = in_streak ? 0.10f : 0.16f;
        st->shake_cd = 0.65f;
    }
    st->streak_t = 1.40f;
    return out;
}

static bool has_active_gimmick(const GameState *g, GimmickKind kind)
{
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX || !ecs_has_mask(&g->ecs, id, COMP_GIMMICK)) {
            continue;
        }
        const GimmickComp *gim = game_gimmick(g, id);
        if (gim != NULL && gim->kind == (int32_t)kind) {
            return true;
        }
    }
    return false;
}

VfxBossCue vfx_boss_cue(const GameState *g)
{
    if (g == NULL || g->phase != RUN_PHASE_PLAYING) {
        return VFX_BOSS_CUE_NONE;
    }
    if (g->run.wave_index == GAME_BOSS_WAVE_INDEX) {
        const EntityId bid = g->run.boss_id;
        if (bid.index == ECS_INVALID_INDEX || !ecs_is_alive(&g->ecs, bid)) {
            return VFX_BOSS_CUE_NONE;
        }
        const EnemyComp *en = game_enemy(g, bid);
        const BossComp *boss = game_boss(g, bid);
        const HealthComp *hp = game_health(g, bid);
        if (en == NULL || boss == NULL || hp == NULL || hp->hp <= 0) {
            return VFX_BOSS_CUE_NONE;
        }
        if (boss->break_t > 0.0f) {
            if (en->def_id == ENEMY_BOSS_RYU && boss->break_kind == (int32_t)BOSS_BREAK_FLINCH) {
                return VFX_BOSS_CUE_RYU_FLINCH;
            }
            return VFX_BOSS_CUE_BREAK;
        }
        if (g->internal.boss_vortex_t > 0.0f || g->internal.ryu_coil_t > 0.0f) {
            return VFX_BOSS_CUE_VORTEX_CLASH;
        }
        if (has_active_gimmick(g, GIMMICK_TENGU_FEATHER)) {
            return VFX_BOSS_CUE_TENGU_FEATHER;
        }
        if (has_active_gimmick(g, GIMMICK_LIGHTNING_STRIKE)) {
            return VFX_BOSS_CUE_RYU_LIGHTNING_ROD;
        }
        if (en->def_id == ENEMY_BOSS_TENGU) {
            return boss->phase_idx >= 1 ? VFX_BOSS_CUE_TENGU_P2 : VFX_BOSS_CUE_TENGU_P1;
        }
        if (en->def_id == ENEMY_BOSS_NUE) {
            return en->ai_state == 1 ? VFX_BOSS_CUE_NUE_GROUNDED : VFX_BOSS_CUE_NUE_MOVING;
        }
        if (en->def_id == ENEMY_BOSS_RYU) {
            if (boss->phase_idx >= 2) {
                return VFX_BOSS_CUE_RYU_P3;
            }
            return boss->phase_idx == 1 ? VFX_BOSS_CUE_RYU_P2 : VFX_BOSS_CUE_RYU_P1;
        }
        return VFX_BOSS_CUE_NONE;
    }

    const EntityId ibid = g->internal.intruder_boss_id;
    if (ibid.index == ECS_INVALID_INDEX || !ecs_is_alive(&g->ecs, ibid)) {
        return VFX_BOSS_CUE_NONE;
    }
    const EnemyComp *ien = game_enemy(g, ibid);
    const BossComp *iboss = game_boss(g, ibid);
    const HealthComp *ihp = game_health(g, ibid);
    if (ien == NULL || iboss == NULL || ihp == NULL || ihp->hp <= 0) {
        return VFX_BOSS_CUE_NONE;
    }
    if (iboss->break_t > 0.0f) {
        return VFX_BOSS_CUE_BREAK;
    }
    if (g->internal.boss_vortex_t > 0.0f || g->internal.ryu_coil_t > 0.0f) {
        return VFX_BOSS_CUE_VORTEX_CLASH;
    }
    if (has_active_gimmick(g, GIMMICK_TENGU_FEATHER)) {
        return VFX_BOSS_CUE_TENGU_FEATHER;
    }
    if (has_active_gimmick(g, GIMMICK_LIGHTNING_STRIKE)) {
        return VFX_BOSS_CUE_RYU_LIGHTNING_ROD;
    }
    if (ien->def_id == ENEMY_BOSS_NUE && ien->ai_state == 1) {
        return VFX_BOSS_CUE_NUE_GROUNDED;
    }
    return VFX_BOSS_CUE_NONE;
}

VfxShrineBar vfx_shrine_bar_style(int32_t hp, int32_t max_hp, float hit_t, float time_s,
                                  bool reduce_flash)
{
    if (hp <= 0 || max_hp <= 0) {
        return (VfxShrineBar){.visible = false, .alpha = 0.0f, .scale = 1.0f, .alert = false};
    }
    const float safe_hit = (isfinite(hit_t) && hit_t > 0.0f) ? hit_t : 0.0f;
    const float safe_t = isfinite(time_s) ? time_s : 0.0f;
    const bool alert = hp <= 3;

    if (safe_hit > 0.0f) {
        const float u = ink_clampf(safe_hit / 0.45f, 0.0f, 1.0f);
        return (VfxShrineBar){
            .visible = true,
            .alpha = 0.95f,
            .scale = reduce_flash ? 1.0f : (1.0f + 0.25f * u),
            .alert = alert,
        };
    }
    if (alert) {
        static const float k_two_pi = 6.2831853f;
        const float wave = 0.5f + 0.5f * sinf(k_two_pi * 2.2f * safe_t);
        const float amp = reduce_flash ? 0.08f : 0.20f;
        return (VfxShrineBar){
            .visible = true,
            .alpha = 0.80f + amp * wave,
            .scale = reduce_flash ? 1.0f : (1.0f + 0.04f * wave),
            .alert = true,
        };
    }
    return (VfxShrineBar){
        .visible = true,
        .alpha = hp < max_hp ? 0.80f : 0.50f,
        .scale = 1.0f,
        .alert = false,
    };
}

/* Compute top-Y for a bottom-centered explanation strip, lifting above the bottom-left Brush
 * Badge (or showcase page badge) and bottom-right Owned Relics whenever horizontal clearance
 * would be violated. */
float vfx_bottom_dock_y(float strip_w, float strip_h, int32_t relic_count, bool has_showcase_badge)
{
    const float safe_w = (isfinite(strip_w) && strip_w > 0.0f) ? strip_w : 0.0f;
    const float safe_h = (isfinite(strip_h) && strip_h > 0.0f) ? strip_h : 0.0f;
    const float cx = (float)INK_SCREEN_W * 0.5f;
    const float strip_left = cx - safe_w * 0.5f;
    const float strip_right = cx + safe_w * 0.5f;
    const int32_t shown_relics = relic_count < 0 ? 0 : (relic_count > 6 ? 6 : relic_count);
    const float left_limit = has_showcase_badge ? 218.0f : 214.0f;
    const bool hits_left = strip_left < left_limit;
    const float relic_limit = (float)INK_SCREEN_W - 18.0f - (float)shown_relics * 120.0f - 6.0f;
    const bool hits_right = shown_relics > 0 && strip_right > relic_limit;
    const float dock_bottom =
        (hits_left || hits_right) ? ((float)INK_SCREEN_H - 56.0f) : ((float)INK_SCREEN_H - 18.0f);
    return dock_bottom - safe_h;
}

/* First-time hint counts down from 4.0s to 0.0s: 0.25s fade-in, 3.35s solid, 0.40s fade-out. */
float vfx_hint_strip_alpha(float remaining_t)
{
    if (!isfinite(remaining_t) || remaining_t <= 0.0f) {
        return 0.0f;
    }
    const float fade_in_start = VFX_HINT_SHOW_SECONDS - 0.25f;
    if (remaining_t > fade_in_start) {
        return ink_clampf((VFX_HINT_SHOW_SECONDS - remaining_t) / 0.25f, 0.0f, 1.0f);
    }
    if (remaining_t < 0.40f) {
        return ink_clampf(remaining_t / 0.40f, 0.0f, 1.0f);
    }
    return 1.0f;
}

/* Enemy intro advances from 0.0s to 3.5s: 0.25s fade-in, 2.85s solid, 0.40s fade-out. */
float vfx_enemy_intro_alpha(float elapsed_t)
{
    if (!isfinite(elapsed_t) || elapsed_t <= 0.0f || elapsed_t >= VFX_ENEMY_INTRO_SECONDS) {
        return 0.0f;
    }
    if (elapsed_t < 0.25f) {
        return ink_clampf(elapsed_t / 0.25f, 0.0f, 1.0f);
    }
    const float fade_out_start = VFX_ENEMY_INTRO_SECONDS - 0.40f;
    if (elapsed_t > fade_out_start) {
        return ink_clampf((VFX_ENEMY_INTRO_SECONDS - elapsed_t) / 0.40f, 0.0f, 1.0f);
    }
    return 1.0f;
}

/* Boss entrance banner counts down from 2.2s to 0.0s: 0.20s fade-in, 1.60s solid, 0.40s fade-out.
 */
float vfx_boss_banner_alpha(float remaining_t)
{
    if (!isfinite(remaining_t) || remaining_t <= 0.0f) {
        return 0.0f;
    }
    const float fade_in_start = VFX_BOSS_BANNER_SECONDS - 0.20f;
    if (remaining_t > fade_in_start) {
        return ink_clampf((VFX_BOSS_BANNER_SECONDS - remaining_t) / 0.20f, 0.0f, 1.0f);
    }
    if (remaining_t < 0.40f) {
        return ink_clampf(remaining_t / 0.40f, 0.0f, 1.0f);
    }
    return 1.0f;
}

static float shake_slot_mag(float amp, float t)
{
    if (amp <= 0.0f || t <= 0.0f) {
        return 0.0f;
    }
    return amp * ink_clampf(t * 5.0f, 0.0f, 1.0f);
}

void vfx_shake_reset(VfxShakePool *pool)
{
    if (pool == NULL) {
        return;
    }
    memset(pool, 0, sizeof *pool);
}

void vfx_shake_add(VfxShakePool *pool, float amp, float dur)
{
    if (pool == NULL || !isfinite(amp) || !isfinite(dur) || amp <= 0.0f || dur <= 0.0f) {
        return;
    }
    int32_t target = -1;
    float lowest_mag = 0.0f;
    for (int32_t i = 0; i < VFX_MAX_SHAKES; ++i) {
        if (pool->slots[i].t <= 0.0f || pool->slots[i].amp <= 0.0f) {
            target = i;
            break;
        }
        const float mag = shake_slot_mag(pool->slots[i].amp, pool->slots[i].t);
        if (target < 0 || mag < lowest_mag) {
            target = i;
            lowest_mag = mag;
        }
    }
    if (target >= 0) {
        pool->slots[target].amp = amp;
        pool->slots[target].t = dur;
    }
}

void vfx_shake_step(VfxShakePool *pool, float dt, float *out_amp, float *out_t, float *out_mag)
{
    float max_amp = 0.0f;
    float max_t = 0.0f;
    float max_mag = 0.0f;
    if (pool != NULL) {
        const float step_dt = (isfinite(dt) && dt > 0.0f) ? dt : 0.0f;
        for (int32_t i = 0; i < VFX_MAX_SHAKES; ++i) {
            VfxShakeSlot *s = &pool->slots[i];
            if (s->t <= 0.0f || s->amp <= 0.0f) {
                s->amp = 0.0f;
                s->t = 0.0f;
                continue;
            }
            s->t = fmaxf(0.0f, s->t - step_dt);
            if (s->t <= 0.0f) {
                s->amp = 0.0f;
                continue;
            }
            const float mag = shake_slot_mag(s->amp, s->t);
            if (s->amp > max_amp) {
                max_amp = s->amp;
            }
            if (s->t > max_t) {
                max_t = s->t;
            }
            if (mag > max_mag) {
                max_mag = mag;
            }
        }
    }
    if (out_amp != NULL) {
        *out_amp = max_amp;
    }
    if (out_t != NULL) {
        *out_t = max_t;
    }
    if (out_mag != NULL) {
        *out_mag = max_mag;
    }
}

static float finite01(float u) { return isfinite(u) ? ink_clampf(u, 0.0f, 1.0f) : 0.0f; }

float vfx_ease_out(float u)
{
    const float v = 1.0f - finite01(u);
    return 1.0f - v * v * v;
}

float vfx_ease_in(float u)
{
    const float v = finite01(u);
    return v * v * v;
}

float vfx_ease_in_out(float u)
{
    const float v = finite01(u);
    return v * v * (3.0f - 2.0f * v);
}

float vfx_ease_out_back(float u)
{
    const float c = 1.70158f;
    const float v = finite01(u) - 1.0f;
    return 1.0f + (c + 1.0f) * v * v * v + c * v * v;
}

float vfx_pulse(float u, float attack)
{
    const float v = finite01(u);
    const float a = ink_clampf(isfinite(attack) ? attack : 0.0f, 0.001f, 0.999f);
    if (v < a) {
        return vfx_ease_out(v / a);
    }
    const float d = (1.0f - v) / (1.0f - a);
    return d * d;
}

float vfx_time_scale(float hitstop_t, float hold_t)
{
    if (isfinite(hold_t) && hold_t > 0.0f) {
        return 0.12f;
    }
    return (isfinite(hitstop_t) && hitstop_t > 0.0f) ? 0.30f : 1.0f;
}

static const float k_punch_attack = 0.16f;

static float punch_value(const VfxPunch *p)
{
    if (p == NULL || p->dur <= 0.0f || p->t >= p->dur) {
        return 0.0f;
    }
    return p->amp * vfx_pulse(p->t / p->dur, k_punch_attack);
}

/* A weaker push never cuts a stronger one short, and a stronger one picks up from where the camera
 * already is: the same focus, rising from the present zoom. Restarting from zero at a new focus
 * would throw the whole field a dozen pixels sideways. */
void vfx_punch_add(VfxPunch *p, float x, float y, float amp, float dur)
{
    if (p == NULL || !isfinite(x) || !isfinite(y) || !isfinite(amp) || !isfinite(dur) ||
        amp <= 0.0f || dur <= 0.0f) {
        return;
    }
    const float capped = fminf(amp, VFX_MAX_PUNCH_ZOOM);
    if (p->t < p->dur && p->amp > capped) {
        return;
    }
    const float now = punch_value(p);
    VfxPunch next = {.x = x, .y = y, .amp = capped, .t = 0.0f, .dur = dur};
    if (now > 0.0005f) {
        next.x = p->x;
        next.y = p->y;
        next.t = k_punch_attack * dur * (1.0f - cbrtf(1.0f - finite01(now / capped)));
    }
    *p = next;
}

void vfx_punch_step(VfxPunch *p, float dt)
{
    if (p == NULL || !isfinite(dt) || dt <= 0.0f || p->t >= p->dur) {
        return;
    }
    p->t = fminf(p->dur, p->t + dt);
}

float vfx_punch_zoom(const VfxPunch *p, float shake_scale, bool reduce_flash)
{
    const float scale = ink_clampf(isfinite(shake_scale) ? shake_scale : 0.0f, 0.0f, 1.0f);
    return 1.0f + punch_value(p) * scale * (reduce_flash ? 0.4f : 1.0f);
}

VfxEnsoStyle vfx_enso_style(int32_t captured)
{
    if (captured >= 6) {
        return (VfxEnsoStyle){.tier = 3,
                              .stroke_w = 30.0f,
                              .wash_a = 0.78f,
                              .life = 1.05f,
                              .punch = 0.038f,
                              .punch_dur = 0.46f,
                              .shake = 7.0f,
                              .shake_dur = 0.26f,
                              .callout_size = 52.0f,
                              .flash = true};
    }
    if (captured >= 3) {
        return (VfxEnsoStyle){.tier = 2,
                              .stroke_w = 24.0f,
                              .wash_a = 0.62f,
                              .life = 0.90f,
                              .punch = 0.026f,
                              .punch_dur = 0.36f,
                              .shake = 4.5f,
                              .shake_dur = 0.20f,
                              .callout_size = 44.0f};
    }
    if (captured == 2) {
        return (VfxEnsoStyle){.tier = 1,
                              .stroke_w = 19.0f,
                              .wash_a = 0.46f,
                              .life = 0.74f,
                              .punch = 0.014f,
                              .punch_dur = 0.26f,
                              .shake = 2.0f,
                              .shake_dur = 0.12f,
                              .callout_size = 34.0f};
    }
    return (VfxEnsoStyle){
        .tier = 0, .stroke_w = 15.0f, .wash_a = 0.30f, .life = 0.62f, .callout_size = 28.0f};
}

VfxKillStyle vfx_kill_style(int32_t chain, int32_t kills_in_window)
{
    const int32_t steps = chain < 1 ? 0 : (chain > VFX_CHAIN_CAP ? VFX_CHAIN_CAP : chain) - 1;
    const float e = (float)steps / (float)(VFX_CHAIN_CAP - 1);
    const int32_t multi = kills_in_window < 1 ? 1 : (kills_in_window > 5 ? 5 : kills_in_window);
    return (VfxKillStyle){
        .energy = e,
        .flicks = 3 + (int32_t)(e * 3.0f + 0.5f),
        .drops = 6 + (int32_t)(e * 7.0f + 0.5f),
        .reach = 66.0f + 44.0f * e,
        .punch = multi >= 2 ? 0.007f * (float)multi : 0.0f,
        .gold = chain >= 5,
    };
}

/* The HUD already counts every kill, so the field only marks the milestones. */
bool vfx_chain_callout_at(int32_t chain)
{
    return chain == 3 || chain == 5 || (chain >= 10 && chain % 10 == 0);
}

/* Ink creeps out of the figure, everything holds for a breath, then it bursts. The hold is what
 * makes the burst land, so nothing may move between bloom and burst. */
VfxBossDeathPose vfx_boss_death_pose(float t)
{
    const float s = (isfinite(t) && t > 0.0f) ? t : 0.0f;
    const float bloom_end = VFX_BOSS_DEATH_BURST_SECONDS - 0.13f;
    VfxBossDeathPose p = {.figure_a = 1.0f};
    p.bloom = vfx_ease_in_out(s / bloom_end);
    p.darken = 0.92f * p.bloom;
    p.tremble = s < bloom_end ? 2.6f * (1.0f - p.bloom) : 0.0f;
    if (s >= VFX_BOSS_DEATH_BURST_SECONDS) {
        const float u = s - VFX_BOSS_DEATH_BURST_SECONDS;
        p.burst = finite01(u / (VFX_BOSS_DEATH_SECONDS - VFX_BOSS_DEATH_BURST_SECONDS));
        p.figure_a = 1.0f - finite01(u / 0.16f);
    }
    return p;
}

float vfx_heartbeat(float time_s, int32_t hp, int32_t max_hp, bool reduce_flash)
{
    if (hp <= 0 || max_hp <= 0 || hp > 3 || !isfinite(time_s)) {
        return 0.0f;
    }
    const float hz = hp == 1 ? 1.7f : (hp == 2 ? 1.3f : 1.0f);
    const float ph = time_s * hz - floorf(time_s * hz);
    const float lub = (ph - 0.10f) / 0.055f;
    const float dub = (ph - 0.32f) / 0.065f;
    const float beat = expf(-lub * lub) + 0.62f * expf(-dub * dub);
    return finite01(beat) * (reduce_flash ? 0.45f : 1.0f);
}

float vfx_crowd_dim(int32_t threats)
{
    const float u = ((float)threats - 10.0f) / 16.0f;
    return 1.0f - 0.45f * finite01(u);
}

static float dist2(float ax, float ay, float bx, float by)
{
    return (ax - bx) * (ax - bx) + (ay - by) * (ay - by);
}

bool vfx_point_in_loop(const GameVec2 *loop, int32_t n, float x, float y)
{
    if (loop == NULL || n < 3) {
        return false;
    }
    bool inside = false;
    for (int32_t i = 0, j = n - 1; i < n; j = i++) {
        const GameVec2 a = loop[i];
        const GameVec2 b = loop[j];
        if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x) {
            inside = !inside;
        }
    }
    return inside;
}

static void hand_drawn_circle(float cx, float cy, float radius, uint32_t seed,
                              GameVec2 out[VFX_ENSO_LOOP_PTS])
{
    const float r = (isfinite(radius) && radius > 24.0f) ? fminf(radius, 340.0f) : 72.0f;
    const float start = (float)(seed % 628u) * 0.01f;
    const float wob = (float)((seed >> 10) % 628u) * 0.01f;
    for (int32_t i = 0; i < VFX_ENSO_LOOP_PTS; ++i) {
        const float a = start + 6.2831853f * (float)i / (float)VFX_ENSO_LOOP_PTS;
        const float rr = r * (1.0f + 0.05f * sinf(2.0f * a + wob) + 0.03f * sinf(3.0f * a - wob));
        out[i] = (GameVec2){cx + cosf(a) * rr, cy + sinf(a) * rr};
    }
}

bool vfx_enso_loop(const GameVec2 *path, int32_t n, float cx, float cy, float radius, uint32_t seed,
                   GameVec2 out[VFX_ENSO_LOOP_PTS])
{
    if (out == NULL) {
        return false;
    }
    if (path != NULL && n >= 8) {
        const GameVec2 tip = path[n - 1];
        float arc = 0.0f;
        int32_t start = -1;
        float best = 60.0f * 60.0f;
        for (int32_t i = n - 2; i >= 0; --i) {
            arc += sqrtf(dist2(path[i].x, path[i].y, path[i + 1].x, path[i + 1].y));
            const float d = dist2(path[i].x, path[i].y, tip.x, tip.y);
            if (arc > 200.0f && d < best) {
                best = d;
                start = i;
            }
        }
        if (start >= 0 && vfx_point_in_loop(path + start, n - start, cx, cy) &&
            sprite_resample_polyline(path + start, n - start, out, VFX_ENSO_LOOP_PTS) ==
                VFX_ENSO_LOOP_PTS) {
            return true;
        }
    }
    hand_drawn_circle(isfinite(cx) ? cx : 0.0f, isfinite(cy) ? cy : 0.0f, radius, seed, out);
    return false;
}

int32_t vfx_rank_urgent(const VfxThreat *threats, int32_t n, float shrine_x, float shrine_y,
                        float shrine_r, VfxUrgent out[VFX_MAX_URGENT])
{
    int32_t count = 0;
    for (int32_t i = 0; threats != NULL && out != NULL && i < n; ++i) {
        const VfxThreat *t = &threats[i];
        const float dx = shrine_x - t->x;
        const float dy = shrine_y - t->y;
        const float dist = sqrtf(dx * dx + dy * dy);
        const float speed = sqrtf(t->vx * t->vx + t->vy * t->vy);
        if (!isfinite(dist) || !isfinite(speed) || speed < 20.0f || dist < 1.0f) {
            continue;
        }
        const float along = (dx * t->vx + dy * t->vy) / speed;
        const float miss2 = dist * dist - along * along;
        const float reach = shrine_r + t->radius + 10.0f;
        if (along <= 0.0f || miss2 > reach * reach) {
            continue;
        }
        const float eta = fmaxf(0.0f, dist - shrine_r - t->radius) / speed;
        if (eta > VFX_URGENT_SECONDS) {
            continue;
        }
        int32_t at = count;
        while (at > 0 && out[at - 1].eta > eta) {
            --at;
        }
        if (at >= VFX_MAX_URGENT) {
            continue;
        }
        const int32_t last = count < VFX_MAX_URGENT ? count : VFX_MAX_URGENT - 1;
        for (int32_t k = last; k > at; --k) {
            out[k] = out[k - 1];
        }
        out[at] = (VfxUrgent){
            .index = i, .eta = eta, .urgent = 1.0f - finite01(eta / VFX_URGENT_SECONDS)};
        count = count < VFX_MAX_URGENT ? count + 1 : count;
    }
    return count;
}

static bool boxes_overlap(const VfxBox *a, const VfxBox *b)
{
    return fabsf(a->x - b->x) * 2.0f < a->w + b->w && fabsf(a->y - b->y) * 2.0f < a->h + b->h;
}

static void clamp_box_to_field(VfxBox *box)
{
    const float hw = box->w * 0.5f;
    const float hh = box->h * 0.5f;
    box->x = ink_clampf(box->x, 8.0f + hw, (float)INK_SCREEN_W - 8.0f - hw);
    box->y = ink_clampf(box->y, 78.0f + hh, (float)INK_SCREEN_H - 8.0f - hh);
}

void vfx_place_callout(VfxBox *box, const VfxBox *taken, int32_t taken_n)
{
    if (box == NULL) {
        return;
    }
    clamp_box_to_field(box);
    if (taken == NULL || taken_n <= 0) {
        return;
    }
    enum { STEPS = 13 };
    const float step = 0.5f * box->h;
    /* Up first: words above a blow keep clear of what falls towards the shrine from it. */
    for (int32_t k = 0; k < STEPS * 2; ++k) {
        VfxBox at = *box;
        at.y += step * (float)((k + 1) / 2) * ((k & 1) != 0 ? -1.0f : 1.0f);
        clamp_box_to_field(&at);
        bool blocked = false;
        for (int32_t i = 0; i < taken_n && !blocked; ++i) {
            blocked = boxes_overlap(&at, &taken[i]);
        }
        if (!blocked) {
            *box = at;
            return;
        }
    }
}

float vfx_tall_banner_alpha(float elapsed_t)
{
    if (!isfinite(elapsed_t) || elapsed_t <= 0.0f || elapsed_t >= VFX_TALL_BANNER_SECONDS) {
        return 0.0f;
    }
    const float in = finite01(elapsed_t / 0.12f);
    const float out = finite01((VFX_TALL_BANNER_SECONDS - elapsed_t) / 0.45f);
    return fminf(in, out);
}

/* Glyphs land one after another like brush strokes, all inside the first 0.45 s. */
float vfx_tall_banner_glyph(float elapsed_t, int32_t k, int32_t n)
{
    if (!isfinite(elapsed_t) || n <= 0 || k < 0 || k >= n) {
        return 0.0f;
    }
    const float step = 0.30f / (float)n;
    return vfx_ease_out((elapsed_t - 0.10f - step * (float)k) / 0.15f);
}
