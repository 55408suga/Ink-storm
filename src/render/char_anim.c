#include "draw_entities_internal.h"
#include "render_internal.h"
#include "vfx_internal.h"

#include "core.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* The simulation only holds the current state, so entrances, recoils and hit reactions are found
 * here by comparing each foe with what it was on the previous tick. */

static const float k_settled = 1000.0f;

static float finite_or_zero(float v) { return isfinite(v) ? v : 0.0f; }

static Vector2 unit_or(float x, float y, Vector2 fallback)
{
    const float len = hypotf(x, y);
    return (isfinite(len) && len > 1e-3f) ? (Vector2){x / len, y / len} : fallback;
}

static Vector2 away_from_shrine(const GameState *g, float x, float y)
{
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    return unit_or(x - sx, y - sy, (Vector2){0.0f, -1.0f});
}

static bool is_shooter(EnemyDefId id)
{
    return id == ENEMY_ARCHER || id == ENEMY_LANTERN_FIRE || id == ENEMY_LANTERN_STORM ||
           id == ENEMY_OFUDA_FOX || id == ENEMY_KAMAITACHI;
}

static bool is_ryu(EnemyDefId id) { return id == ENEMY_BOSS_RYU || id == ENEMY_BOSS_RYU_ORB; }

static bool is_dashing(const EnemyComp *en, const VelocityComp *vel, const StatusComp *st)
{
    switch (en->def_id) {
    case ENEMY_SHADOW_DASHER:
    case ENEMY_BOSS_NUE:
        return en->ai_state == 2;
    case ENEMY_STONE_ONI:
        return en->ai_state == 3;
    default:
        return st != NULL && st->knockback_t > 0.0f && vel != NULL &&
               hypotf(vel->vx, vel->vy) > 180.0f;
    }
}

void char_anim_reset(RenderState *r)
{
    memset(r->anim, 0, sizeof r->anim);
    memset(r->ghosts, 0, sizeof r->ghosts);
    r->ghost_cursor = 0;
    r->anim_primed = false;
}

const CharAnim *char_anim_get(const RenderState *r, EntityId id)
{
    if (r == NULL || id.index >= ECS_MAX_ENTITIES) {
        return NULL;
    }
    const CharAnim *a = &r->anim[id.index];
    return (a->live && a->gen == id.gen) ? a : NULL;
}

static const CharAnim *find_slain(const RenderState *r, const GameState *g, const GameEvent *ev,
                                  uint32_t *index)
{
    const CharAnim *best = NULL;
    float best_d = 70.0f * 70.0f;
    for (uint32_t i = 0; i < ECS_MAX_ENTITIES; ++i) {
        const CharAnim *a = &r->anim[i];
        if (!a->live || a->def_id != (EnemyDefId)ev->value ||
            (g->ecs.alive[i] && g->ecs.gen[i] == a->gen && !g->ecs.pending_destroy[i])) {
            continue;
        }
        const float dx = a->tr.x - ev->x;
        const float dy = a->tr.y - ev->y;
        const float d = dx * dx + dy * dy;
        if (d < best_d) {
            best_d = d;
            best = a;
            *index = i;
        }
    }
    return best;
}

void char_anim_on_event(RenderState *r, const GameState *g, const GameEvent *ev)
{
    if (ev->type != EV_KILL || ev->value == (int32_t)ENEMY_BOSS_RYU) {
        return;
    }
    uint32_t index = 0;
    const CharAnim *a = find_slain(r, g, ev, &index);
    if (a == NULL) {
        return;
    }
    static const float k_life[SPR_WEIGHT_COUNT] = {0.46f, 0.54f, 0.78f, VFX_BOSS_DEATH_SECONDS};
    const Vector2 dir = unit_or(ev->x2, ev->y2, away_from_shrine(g, ev->x, ev->y));
    VfxGhost *ghost = &r->ghosts[r->ghost_cursor];
    r->ghost_cursor = (r->ghost_cursor + 1) % RENDER_MAX_GHOSTS;
    *ghost = (VfxGhost){
        .active = true,
        .pinned = (ev->flags & EVF_ENSO) != 0u,
        .boss = game_is_boss_enemy((EnemyDefId)ev->value),
        .def_id = (EnemyDefId)ev->value,
        .tr = a->tr,
        .vel = a->vel,
        .en = a->en,
        .dx = dir.x,
        .dy = dir.y,
        .life = k_life[a->weight],
        .seed = render_entity_seed((EntityId){.index = index, .gen = a->gen}, 0u, 0u),
    };
    ghost->tr.x = ev->x;
    ghost->tr.y = ev->y;
    const SpriteFrameEntry *entry = &r->sprite_frame.ent[index];
    if (entry->valid && entry->gen == a->gen && entry->plan.def != NULL) {
        ghost->painted = true;
        ghost->plan = entry->plan;
        ghost->plan.xf.x += ev->x - a->tr.x;
        ghost->plan.xf.y += ev->y - a->tr.y;
    }
    r->anim[index].live = false;
}

static void on_fired(RenderState *r, CharAnim *a)
{
    a->recoil_t = 0.0f;
    a->aim_dx = cosf(finite_or_zero(a->tr.facing));
    a->aim_dy = sinf(finite_or_zero(a->tr.facing));
    if (is_shooter(a->def_id)) {
        VfxStroke *s =
            vfx_push_stroke(r, VFX_STROKE_MUZZLE, a->tr.x + a->aim_dx * a->tr.radius,
                            a->tr.y + a->aim_dy * a->tr.radius, a->aim_dx, a->aim_dy, 26.0f, 0.18f);
        s->pal =
            a->def_id == ENEMY_LANTERN_FIRE
                ? (int32_t)PAL_SHU
                : (a->def_id == ENEMY_LANTERN_STORM ? (int32_t)PAL_AO : (int32_t)PAL_SUMI_HEAVY);
    }
}

static void on_landed(RenderState *r, CharAnim *a)
{
    a->land_t = 0.0f;
    const bool heavy = a->weight >= SPR_WEIGHT_HEAVY;
    vfx_push_stroke(r, VFX_STROKE_LANDING, a->tr.x, a->tr.y + a->tr.radius * 1.1f, 1.0f, 0.0f,
                    a->tr.radius * (heavy ? 1.8f : 1.1f), heavy ? 0.60f : 0.32f)
        ->pal = heavy ? (int32_t)PAL_SUMI_DARK : (int32_t)PAL_SUMI_LIGHT;
    if (heavy) {
        vfx_spawn_burst(r, a->tr.x, a->tr.y + a->tr.radius, 0.0f, 0.0f, 9, 190.0f, 6.0f, 0.38f,
                        PAL_SUMI_DARK, false);
        vfx_punch_add(&r->punch, a->tr.x, a->tr.y, 0.014f, 0.22f);
        vfx_add_shake(r, 3.0f, 0.12f);
    }
}

static void track_foe(RenderState *r, const GameState *g, EntityId id, const TransformComp *tr,
                      const EnemyComp *en, float dt)
{
    CharAnim *a = &r->anim[id.index];
    const VelocityComp *vel = game_velocity(g, id);
    const HealthComp *hp = game_health(g, id);
    const StatusComp *st = game_status(g, id);
    const BossComp *boss = game_boss(g, id);
    const float charge = ink_clampf(
        finite_or_zero(boss != NULL && !is_ryu(en->def_id) ? boss->telegraph : en->windup), 0.0f,
        1.0f);
    const float hop = en->def_id == ENEMY_UMBRELLA ? sprite_umbrella_hop(en->phase) : 0.0f;

    if (!a->live || a->gen != id.gen) {
        *a = (CharAnim){.gen = id.gen,
                        .live = true,
                        .def_id = en->def_id,
                        .weight = sprite_weight(en->def_id),
                        .hp = hp != NULL ? hp->hp : 0,
                        .age = r->anim_primed ? 0.0f : k_settled,
                        .hit_t = k_settled,
                        .recoil_t = k_settled,
                        .land_t = k_settled,
                        .charge = charge,
                        .hop = hop};
    } else {
        a->age += dt;
        a->hit_t += dt;
        a->recoil_t += dt;
        a->land_t += dt;

        const int32_t lost = hp != NULL ? a->hp - hp->hp : 0;
        if (lost > 0 && hp->max_hp > 0) {
            const float amp = ink_clampf((float)lost / (0.14f * (float)hp->max_hp), 0.25f, 1.0f);
            /* Burning ticks every frame; only a fresh or a harder blow restarts the reaction. */
            if (a->hit_t > 0.20f || amp > a->hit_amp + 0.2f) {
                const Vector2 out = away_from_shrine(g, tr->x, tr->y);
                const bool flung = vel != NULL && st != NULL && st->knockback_t > 0.0f;
                const Vector2 dir = flung ? unit_or(vel->vx, vel->vy, out) : out;
                a->hit_t = 0.0f;
                a->hit_amp = amp;
                a->hit_dx = dir.x;
                a->hit_dy = dir.y;
            }
        }
        const bool interrupted = st != NULL && (st->stun_t > 0.0f || st->knockback_t > 0.0f);
        a->tr = *tr;
        if (a->charge > 0.75f && charge < 0.25f && !interrupted) {
            on_fired(r, a);
        }
        const bool touched_down =
            (a->hop > 0.12f && hop <= 0.12f && hop < a->hop) ||
            (en->def_id == ENEMY_IRON_DIVER && a->en.ai_state == 2 && en->ai_state == 3);
        if (touched_down && !interrupted) {
            on_landed(r, a);
        }
    }
    a->hp = hp != NULL ? hp->hp : 0;
    a->charge = charge;
    a->hop = hop;
    a->tr = *tr;
    a->en = *en;
    a->vel = vel != NULL ? *vel : (VelocityComp){0};

    if (is_dashing(en, vel, st)) {
        a->trail_t -= dt;
        if (a->trail_n == 0 || a->trail_t <= 0.0f) {
            for (int k = RENDER_TRAIL_STEPS - 1; k > 0; --k) {
                a->trail[k] = a->trail[k - 1];
            }
            a->trail[0] = (GameVec2){tr->x, tr->y};
            a->trail_n = a->trail_n < RENDER_TRAIL_STEPS ? a->trail_n + 1 : RENDER_TRAIL_STEPS;
            a->trail_t = 0.045f;
        }
    } else if (a->trail_n > 0) {
        a->trail_t -= dt;
        if (a->trail_t <= 0.0f) {
            --a->trail_n;
            a->trail_t = 0.045f;
        }
    }
}

void char_anim_update(RenderState *r, const GameState *g, float dt, float fx_dt)
{
    int32_t threats = 0;
    const uint32_t hw = g->ecs.high_water < ECS_MAX_ENTITIES ? g->ecs.high_water : ECS_MAX_ENTITIES;
    for (uint32_t i = 0; i < ECS_MAX_ENTITIES; ++i) {
        const EntityId id = {.index = i, .gen = i < hw ? g->ecs.gen[i] : 0u};
        const bool alive = i < hw && g->ecs.alive[i] != 0u;
        const TransformComp *tr = alive ? game_transform(g, id) : NULL;
        const EnemyComp *en = alive ? game_enemy(g, id) : NULL;
        if (tr == NULL || en == NULL) {
            r->anim[i].live = false;
            const ProjComp *pr = alive ? game_proj(g, id) : NULL;
            threats += (pr != NULL && !pr->deflected) ? 1 : 0;
            continue;
        }
        if (tr->dissolving) {
            continue;
        }
        ++threats;
        track_foe(r, g, id, tr, en, dt);
    }
    r->threat_count = threats;
    r->anim_primed = true;

    for (int i = 0; i < RENDER_MAX_GHOSTS; ++i) {
        VfxGhost *ghost = &r->ghosts[i];
        if (ghost->active) {
            ghost->age += ghost->boss ? dt : fx_dt;
            ghost->active = ghost->age < ghost->life;
        }
    }
}

SpritePose char_anim_pose(const RenderState *r, const GameState *g, EntityId id)
{
    SpritePose p = sprite_pose_identity();
    const CharAnim *a = char_anim_get(r, id);
    if (a == NULL || g == NULL) {
        return p;
    }
    const float time_s = (float)((double)g->ticks / INK_TICK_HZ);
    if (!is_ryu(a->def_id)) {
        p = sprite_pose_mul(p, sprite_pose_spawn(a->age, a->weight));
        p = sprite_pose_mul(p, sprite_pose_anticipate(a->charge, cosf(finite_or_zero(a->tr.facing)),
                                                      sinf(finite_or_zero(a->tr.facing)), time_s,
                                                      a->weight));
        p = sprite_pose_mul(p, sprite_pose_recoil(a->recoil_t, a->aim_dx, a->aim_dy, a->weight));
        p = sprite_pose_mul(p, sprite_pose_land(a->land_t, a->weight));
    }
    p = sprite_pose_mul(
        p,
        sprite_pose_scale(sprite_pose_hit(a->hit_t, a->hit_dx, a->hit_dy, a->weight), a->hit_amp));
    const StatusComp *st = game_status(g, id);
    if (st != NULL) {
        p = sprite_pose_mul(p, sprite_pose_stun(finite_or_zero(st->stun_t), time_s, a->weight));
    }
    const bool intruder = (a->en.elite_flags & ENEMY_FLAG_INTRUDER_BOSS) != 0u;
    const float phase_t = r->boss_phase_t[intruder ? 1 : 0];
    if (phase_t > 0.0f && game_is_boss_enemy(a->def_id)) {
        p = sprite_pose_mul(p, sprite_pose_phase(SPRITE_PHASE_SECONDS - phase_t));
    }
    return p;
}
