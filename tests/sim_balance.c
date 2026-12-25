/* Balance harness: plays full runs with three simulated players and prints the evidence used for
 * tuning. The players act on a delayed view of the world with a hand of limited speed and
 * precision. Their parameters describe people and must not be adjusted to reach a target; the one
 * check on them is that a beginner is no worse than the blind `circle` reference. */

/* Usage: build/release/sim_balance            27 runs, about a minute on 6 threads
 *        ... --seeds 16                       the full table of docs/tasks/phase7-overhaul.md §8
 *        ... --skill expert --rank 5          one player at a 位階
 *        ... --skill circle                   what a blind lap around the shrine still survives
 *        ... --waves 4 --skill novice         Act 1 only; --omen N forces one 凶兆 */

#include "core.h"
#include "enemies/enemy_defs.h"
#include "fluid.h"
#include "game.h"
#include "player/player_skills.h"
#include "roguelike/rewards.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SNAP_CAP 64
#define SEEN_PROJ_CAP 96
#define SEEN_ENEMY_CAP 64
#define SEEN_ORB_CAP 64
#define SEEN_MARK_CAP 12
#define PLAN_PTS 24
#define HANDLED_CAP 12
#define WAVES_PER_ACT (GAME_BOSS_WAVE_INDEX + 1)
#define RUN_WAVES (GAME_MAIN_ACT_COUNT * WAVES_PER_ACT)
#define MAX_RUN_TICKS (60 * 60 * 30)
#define CHOICE_SECONDS 6.0
#define MAX_HITS 64
#define CHAIN_BINS 7

typedef enum {
    SKILL_NOVICE = 0,
    SKILL_AVERAGE,
    SKILL_EXPERT,
    SKILL_CIRCLE, /* reference, not a person: laps the shrine without looking at anything */
    SKILL_LEVELS
} SkillLevel;

typedef struct {
    const char *name;
    float reaction_s;     /* age of the view of the world this player acts on */
    float decide_s;       /* minimum time between two changes of mind */
    float aim_sigma_px;   /* error of every intended point */
    float move_speed;     /* px/s of a pointer jump */
    float stroke_speed;   /* px/s of a deliberate stroke */
    float lead;           /* share of a target's motion the player compensates for */
    int32_t attention;    /* threats tracked at once */
    float notice_tti_s;   /* how far ahead an incoming shot is acted on */
    float p_gale;         /* chance to reach for the skill when it fits the situation */
    float p_cyclone;      /* same, for a crowded moment */
    float p_counter;      /* recognises a boss vortex as a cyclone counter */
    float p_wall_slam;    /* chases grounded or heavy targets into walls */
    float p_core;         /* cuts feather cores */
    float p_rod;          /* inks a sky strike above the shrine */
    float p_attack;       /* spends spare ink on enemies while nothing is incoming */
    float aim_return;     /* how much of a swipe goes toward a target instead of across the shot */
    float p_guard;        /* scribbles a screen of ink instead of answering shots one by one */
    float rest_at;        /* ink share that sends the player into a rest */
    float resume_at;      /* ink share that ends the rest */
    float spare_at;       /* ink share above which ink is spent on anything but defence */
    float heavy_range_px; /* starts taking a slow heavy apart from this far out */
    bool careful_paint;   /* lifts the brush while repositioning */
    bool wants_just;      /* lets shots into the 見切り ring first */
    bool wants_enso;      /* seals clusters with loops */
    float p_omen;         /* takes a hardship when the shrine is healthy */
    float omen_min_hp;    /* shrine share below which only calm is picked */
    float build_focus;    /* weight of synergy over a random card */
    float repair_below;   /* shrine share that makes repair beat a card */
} PlayerModel;

static const PlayerModel k_models[SKILL_LEVELS] = {
    [SKILL_NOVICE] =
        {
            .name = "novice",
            .reaction_s = 0.45f,
            .decide_s = 0.30f,
            .aim_sigma_px = 30.0f,
            .move_speed = 1500.0f,
            .stroke_speed = 1200.0f,
            .lead = 0.60f,
            .attention = 2,
            .notice_tti_s = 1.30f,
            .p_gale = 0.08f,
            .p_cyclone = 0.10f,
            .p_counter = 0.05f,
            .p_wall_slam = 0.05f,
            .p_core = 0.10f,
            .p_rod = 0.10f,
            .p_attack = 0.12f,
            .aim_return = 0.25f,
            .p_guard = 0.92f,
            .rest_at = 0.08f,
            .resume_at = 0.30f,
            .spare_at = 0.40f,
            .heavy_range_px = 0.0f,
            .careful_paint = false,
            .wants_just = false,
            .wants_enso = false,
            .p_omen = 0.10f,
            .omen_min_hp = 0.70f,
            .build_focus = 0.0f,
            .repair_below = 0.40f,
        },
    [SKILL_AVERAGE] =
        {
            .name = "average",
            .reaction_s = 0.25f,
            .decide_s = 0.18f,
            .aim_sigma_px = 16.0f,
            .move_speed = 2200.0f,
            .stroke_speed = 1500.0f,
            .lead = 0.85f,
            .attention = 4,
            .notice_tti_s = 1.50f,
            .p_gale = 0.55f,
            .p_cyclone = 0.60f,
            .p_counter = 0.55f,
            .p_wall_slam = 0.50f,
            .p_core = 0.55f,
            .p_rod = 0.55f,
            .p_attack = 0.70f,
            .aim_return = 0.70f,
            .p_guard = 0.55f,
            .rest_at = 0.22f,
            .resume_at = 0.50f,
            .spare_at = 0.60f,
            .heavy_range_px = 240.0f,
            .careful_paint = true,
            .wants_just = false,
            .wants_enso = false,
            .p_omen = 0.40f,
            .omen_min_hp = 0.60f,
            .build_focus = 0.55f,
            .repair_below = 0.45f,
        },
    [SKILL_EXPERT] =
        {
            .name = "expert",
            .reaction_s = 0.12f,
            .decide_s = 0.10f,
            .aim_sigma_px = 8.0f,
            .move_speed = 3200.0f,
            .stroke_speed = 2200.0f,
            .lead = 0.97f,
            .attention = 7,
            .notice_tti_s = 1.40f,
            .p_gale = 0.85f,
            .p_cyclone = 0.85f,
            .p_counter = 0.95f,
            .p_wall_slam = 0.90f,
            .p_core = 0.90f,
            .p_rod = 0.95f,
            .p_attack = 0.85f,
            .aim_return = 1.20f,
            .p_guard = 0.45f,
            .rest_at = 0.30f,
            .resume_at = 0.60f,
            .spare_at = 0.60f,
            .heavy_range_px = 340.0f,
            .careful_paint = true,
            .wants_just = true,
            .wants_enso = true,
            .p_omen = 0.70f,
            .omen_min_hp = 0.50f,
            .build_focus = 0.90f,
            .repair_below = 0.35f,
        },
    [SKILL_CIRCLE] =
        {
            .name = "circle",
            .stroke_speed = 1200.0f,
            .rest_at = 0.08f,
            .resume_at = 0.35f,
            .repair_below = 0.40f,
        },
};

typedef struct {
    EntityId id;
    ProjKind kind;
    float x, y, vx, vy;
    bool lit;
} SeenProj;

typedef struct {
    EntityId id;
    EnemyDefId def;
    float x, y, vx, vy;
    float windup;
    int32_t ai_state;
    float window;
    float target_x, target_y;
    bool boss_break;
    bool targetable;
} SeenEnemy;

typedef struct {
    EntityId id;
    float x, y;
    int32_t kind;
} SeenMark;

typedef struct {
    int32_t proj_n, enemy_n, orb_n, mark_n;
    SeenProj proj[SEEN_PROJ_CAP];
    SeenEnemy enemy[SEEN_ENEMY_CAP];
    GameVec2 orb[SEEN_ORB_CAP];
    SeenMark mark[SEEN_MARK_CAP];
    bool vortex, coil;
    float vortex_x, vortex_y;
    bool dark;
} Snapshot;

typedef enum { CAST_NONE = 0, CAST_GALE, CAST_CYCLONE_CW, CAST_CYCLONE_CCW } CastKind;

typedef enum { PLAN_IDLE = 0, PLAN_REST, PLAN_ATTACK, PLAN_ENSO, PLAN_GUARD, PLAN_DEFEND } PlanKind;

typedef struct {
    PlanKind kind;
    GameVec2 pts[PLAN_PTS];
    int32_t n, i;
    int32_t paint_from;
    float speed;
    CastKind cast;
    GameVec2 bias;
} Plan;

typedef struct {
    EntityId id;
    uint64_t until;
} Handled;

typedef struct {
    const PlayerModel *m;
    uint64_t rng;
    Snapshot *snaps;
    int32_t snap_head, snap_count;
    Plan plan;
    float x, y, vx, vy;
    float think_cd;
    bool resting;
    Handled handled[HANDLED_CAP];
    int32_t handled_head;
    float enso_cd;
    int32_t enso_tries, enso_hits;
    int32_t ring_deflects, just_hits;
    uint32_t judged_serial;
    bool reroll_done;
} Bot;

typedef enum {
    CAUSE_ARROW = 0,
    CAUSE_FIREBALL,
    CAUSE_STORM_ORB,
    CAUSE_SICKLE,
    CAUSE_BOUNCE_ORB,
    CAUSE_OFUDA,
    CAUSE_STRIKE,
    CAUSE_CONTACT_BASE,
    CAUSE_UNKNOWN = CAUSE_CONTACT_BASE + ENEMY_DEF_COUNT,
    CAUSE_COUNT
} HitCause;

typedef struct {
    int16_t cause;
    int16_t wave;
    float warning_s;
    int16_t threats;
    int16_t dmg;
} HitRecord;

typedef struct {
    bool entered, cleared;
    float seconds;
    int32_t damage;
    int32_t formations;
    float phase_seconds[3];
    int32_t max_threats;
    float busy_seconds; /* time with three or more shots or lunges due within a second */
    float calm_seconds; /* time with nothing due within two seconds */
    float dry_seconds;  /* time with a dry brush */
    float ink_sum;      /* ink share integrated over time */
} WaveRecord;

typedef struct {
    int32_t skill, brush, rank;
    uint64_t seed;
    bool cleared, timed_out;
    int32_t acts_cleared;
    int32_t last_wave;
    int32_t death_cause;
    double ticks_s, choice_s;
    int32_t max_chain;
    int32_t chain_ends[CHAIN_BINS];
    double surge_s, play_s;
    int32_t score, kills;
    int32_t deflects, just, enso;
    int32_t flawless;
    int32_t omens[OMEN_COUNT], omen_dmg[OMEN_COUNT];
    int32_t hit_n;
    HitRecord hits[MAX_HITS];
    WaveRecord waves[RUN_WAVES];
} RunRecord;

typedef struct {
    int32_t brush_only, skill_only;
    int32_t seeds, threads, rank;
    uint64_t seed_base;
    bool autoplay, verbose;
    OmenId force_omen; /* OMEN_COUNT lets the player choose */
    int32_t mercy;
    int32_t max_waves; /* stop a run after this many waves; 0 plays it out */
} Options;

typedef struct {
    RunRecord *runs;
    int32_t count;
    int32_t next;
    pthread_mutex_t lock;
    Options opt;
} JobPool;

/* ------------------------------------------------------------------ helpers */

static float rnd(Bot *b) { return ink_rng_f01(&b->rng); }

static float gauss(Bot *b)
{
    const float u = fmaxf(1e-6f, rnd(b));
    const float v = rnd(b);
    return sqrtf(-2.0f * logf(u)) * cosf(6.2831853f * v);
}

static bool same_id(EntityId a, EntityId b) { return a.index == b.index && a.gen == b.gen; }

static GameVec2 unit(float x, float y)
{
    const float d = hypotf(x, y);
    return d > 1e-5f ? (GameVec2){x / d, y / d} : (GameVec2){1.0f, 0.0f};
}

static GameVec2 clamp_point(float x, float y)
{
    return (GameVec2){ink_clampf(x, 40.0f, (float)INK_SCREEN_W - 40.0f),
                      ink_clampf(y, 70.0f, (float)INK_SCREEN_H - 40.0f)};
}

static bool is_shot_lunge(const SeenEnemy *e)
{
    return (e->def == ENEMY_SHADOW_DASHER && e->ai_state != 0) ||
           (e->def == ENEMY_STONE_ONI && (e->ai_state == 2 || e->ai_state == 3)) ||
           (e->def == ENEMY_IRON_DIVER && (e->ai_state == 1 || e->ai_state == 2));
}

static bool is_slow_heavy(EnemyDefId def)
{
    return def == ENEMY_DARUMA || def == ENEMY_STONE_ONI || def == ENEMY_IRON_DIVER;
}

static bool walks_to_shrine(EnemyDefId def)
{
    switch (def) {
    case ENEMY_UMBRELLA:
    case ENEMY_SHADOW_DASHER:
    case ENEMY_STONE_ONI:
    case ENEMY_INK_LEECH:
    case ENEMY_IRON_DIVER:
    case ENEMY_HITODAMA:
    case ENEMY_HOROKU:
    case ENEMY_DARUMA:
        return true;
    default:
        return false;
    }
}

/* ------------------------------------------------------------------ perception */

static void take_snapshot(const GameState *g, Snapshot *s)
{
    memset(s, 0, sizeof *s);
    s->vortex = g->internal.boss_vortex_t > 0.0f;
    s->vortex_x = g->internal.boss_vortex_x;
    s->vortex_y = g->internal.boss_vortex_y;
    s->coil = g->internal.ryu_coil_t > 0.0f;
    s->dark = g->run.omen == OMEN_DARKNESS;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const TransformComp *tr = game_transform(g, id);
        if (id.index == ECS_INVALID_INDEX || tr == NULL || tr->dissolving) {
            continue;
        }
        const VelocityComp *vel = game_velocity(g, id);
        const ProjComp *p = game_proj(g, id);
        const EnemyComp *en = game_enemy(g, id);
        const GimmickComp *gim = game_gimmick(g, id);
        if (p != NULL && vel != NULL) {
            if (!p->deflected && s->proj_n < SEEN_PROJ_CAP) {
                s->proj[s->proj_n++] = (SeenProj){
                    .id = id,
                    .kind = p->kind,
                    .x = tr->x,
                    .y = tr->y,
                    .vx = vel->vx,
                    .vy = vel->vy,
                    .lit = p->burning || p->kind == PROJ_FIREBALL || p->kind == PROJ_STORM_ORB ||
                           p->kind == PROJ_BOUNCE_ORB,
                };
            }
        } else if (en != NULL && vel != NULL) {
            if (s->enemy_n < SEEN_ENEMY_CAP) {
                const BossComp *bc = game_boss(g, id);
                s->enemy[s->enemy_n++] = (SeenEnemy){
                    .id = id,
                    .def = en->def_id,
                    .x = tr->x,
                    .y = tr->y,
                    .vx = vel->vx,
                    .vy = vel->vy,
                    .windup = en->windup,
                    .ai_state = en->ai_state,
                    .window = en->fire_cd,
                    .target_x = en->target_x,
                    .target_y = en->target_y,
                    .boss_break = bc != NULL && bc->break_t > 0.0f,
                    .targetable = game_enemy_is_targetable(g, id),
                };
            }
        } else if (game_orb(g, id) != NULL) {
            if (s->orb_n < SEEN_ORB_CAP) {
                s->orb[s->orb_n++] = (GameVec2){tr->x, tr->y};
            }
        } else if (gim != NULL && s->mark_n < SEEN_MARK_CAP &&
                   (gim->kind == (int32_t)GIMMICK_LIGHTNING_STRIKE ||
                    gim->kind == (int32_t)GIMMICK_TENGU_FEATHER)) {
            s->mark[s->mark_n++] = (SeenMark){.id = id, .x = tr->x, .y = tr->y, .kind = gim->kind};
        }
    }
}

static const Snapshot *delayed_view(const Bot *b, int32_t *out_lag)
{
    int32_t lag = (int32_t)(b->m->reaction_s * (float)INK_TICK_HZ + 0.5f);
    if (lag > b->snap_count - 1) {
        lag = b->snap_count - 1;
    }
    *out_lag = lag;
    return &b->snaps[(b->snap_head - lag + SNAP_CAP) % SNAP_CAP];
}

static bool visible_in_dark(const Bot *b, const SeenProj *p, float cx, float cy)
{
    return p->lit || hypotf(p->x - cx, p->y - cy) < 250.0f ||
           hypotf(p->x - b->x, p->y - b->y) < 170.0f;
}

/* ------------------------------------------------------------------ planning */

typedef struct {
    EntityId id;
    float tti;
    GameVec2 at; /* believed position right now */
    float vx, vy;
    bool is_enemy;
    bool lunge;
    EnemyDefId def;
    ProjKind kind;
} Threat;

static bool is_handled(const Bot *b, EntityId id, uint64_t now)
{
    for (int32_t i = 0; i < HANDLED_CAP; ++i) {
        if (b->handled[i].until > now && same_id(b->handled[i].id, id)) {
            return true;
        }
    }
    return false;
}

static void remember_handled(Bot *b, EntityId id, uint64_t now, float extra_s)
{
    const float s = b->m->reaction_s + extra_s;
    b->handled[b->handled_head] =
        (Handled){.id = id, .until = now + (uint64_t)(s * (float)INK_TICK_HZ)};
    b->handled_head = (b->handled_head + 1) % HANDLED_CAP;
}

static int32_t collect_threats(const Bot *b, const Snapshot *s, float lag_s, uint64_t now, float cx,
                               float cy, Threat *out, int32_t cap)
{
    int32_t n = 0;
    for (int32_t i = 0; i < s->proj_n && n < cap; ++i) {
        const SeenProj *p = &s->proj[i];
        if (is_handled(b, p->id, now) || (s->dark && !visible_in_dark(b, p, cx, cy))) {
            continue;
        }
        const float px = p->x + p->vx * lag_s * b->m->lead;
        const float py = p->y + p->vy * lag_s * b->m->lead;
        const float dx = cx - px;
        const float dy = cy - py;
        const float d = hypotf(dx, dy);
        const float sp = fmaxf(60.0f, hypotf(p->vx, p->vy));
        const float toward = (p->vx * dx + p->vy * dy) / (sp * fmaxf(d, 1.0f));
        const float miss = fabsf(p->vx * dy - p->vy * dx) / sp;
        const bool homing = p->kind == PROJ_HOMING_OFUDA;
        if (!homing && (toward <= 0.0f || miss > 70.0f)) {
            continue;
        }
        const float tti = fmaxf(0.0f, d - 32.0f) / sp;
        if (tti > b->m->notice_tti_s) {
            continue;
        }
        out[n++] = (Threat){
            .id = p->id, .tti = tti, .at = {px, py}, .vx = p->vx, .vy = p->vy, .kind = p->kind};
    }
    for (int32_t i = 0; i < s->enemy_n && n < cap; ++i) {
        const SeenEnemy *e = &s->enemy[i];
        if (!walks_to_shrine(e->def) || is_handled(b, e->id, now)) {
            continue;
        }
        const float px = e->x + e->vx * lag_s * b->m->lead;
        const float py = e->y + e->vy * lag_s * b->m->lead;
        const float d = hypotf(cx - px, cy - py);
        const bool lunge = is_shot_lunge(e);
        const float sp = lunge ? 300.0f : fmaxf(60.0f, hypotf(e->vx, e->vy));
        const float tti = fmaxf(0.0f, d - 46.0f) / sp;
        /* A slow giant is worth answering long before it arrives, but only by a skill. */
        const bool early = is_slow_heavy(e->def) && d < b->m->heavy_range_px;
        if (tti > (lunge ? b->m->notice_tti_s : 1.9f) && !early) {
            continue;
        }
        out[n++] = (Threat){.id = e->id,
                            .tti = tti,
                            .at = {px, py},
                            .vx = e->vx,
                            .vy = e->vy,
                            .is_enemy = true,
                            .lunge = lunge,
                            .def = e->def};
    }
    for (int32_t i = 1; i < n; ++i) {
        const Threat key = out[i];
        int32_t j = i - 1;
        while (j >= 0 && out[j].tti > key.tti) {
            out[j + 1] = out[j];
            --j;
        }
        out[j + 1] = key;
    }
    return n;
}

/* Most of the error is shared by the whole gesture; the hand itself draws a smooth line. */
static void plan_begin(Bot *b, PlanKind kind, float speed)
{
    const float err = b->m->aim_sigma_px;
    b->plan = (Plan){.kind = kind, .speed = speed, .bias = {gauss(b) * err, gauss(b) * err}};
}

static void plan_add(Bot *b, float x, float y)
{
    if (b->plan.n < PLAN_PTS) {
        const float err = 0.3f * b->m->aim_sigma_px;
        b->plan.pts[b->plan.n++] =
            clamp_point(x + b->plan.bias.x + gauss(b) * err, y + b->plan.bias.y + gauss(b) * err);
    }
}

static bool can_gale(const Bot *b, const GameState *g)
{
    (void)b;
    return g->player.gale_charges > 0 &&
           g->player.ink >= player_skills_next_tick_gale_cost(g) + 1.0f;
}

static bool can_cyclone(const GameState *g)
{
    return g->player.cyclone_cd <= 0.0f &&
           g->player.ink >= player_skills_next_tick_cyclone_cost(g) + 1.0f;
}

static void set_paint_start(Bot *b, const GameVec2 *start)
{
    const bool near_start = hypotf(start->x - b->x, start->y - b->y) < 60.0f;
    b->plan.paint_from = (b->m->careful_paint && !near_start) ? 1 : 0;
}

static GameVec2 nearest_foe_dir(const Snapshot *s, GameVec2 from, GameVec2 fallback)
{
    float best = 620.0f;
    GameVec2 dir = fallback;
    for (int32_t i = 0; i < s->enemy_n; ++i) {
        const float d = hypotf(s->enemy[i].x - from.x, s->enemy[i].y - from.y);
        if (s->enemy[i].targetable && d < best && d > 40.0f) {
            best = d;
            dir = unit(s->enemy[i].x - from.x, s->enemy[i].y - from.y);
        }
    }
    return dir;
}

/* One swipe through the shots that arrive together: across their path, and the more practised the
 * player, the more toward somebody the shot could hit. */
static void plan_deflect(Bot *b, const Snapshot *s, const Threat *th, int32_t n, uint64_t now)
{
    const Threat *t = &th[0];
    const GameVec2 u = unit(t->vx, t->vy);
    const float reach_s = hypotf(t->at.x - b->x, t->at.y - b->y) / b->m->move_speed + 0.05f;
    const float ahead = fminf(reach_s, fmaxf(0.0f, t->tti - 0.12f)) * b->m->lead;
    const float ix = t->at.x + t->vx * ahead;
    const float iy = t->at.y + t->vy * ahead;
    const GameVec2 foe = nearest_foe_dir(s, (GameVec2){ix, iy}, (GameVec2){-u.x, -u.y});
    GameVec2 perp = {-u.y, u.x};
    if (perp.x * foe.x + perp.y * foe.y < 0.0f ||
        (b->m->aim_return < 0.5f && perp.x * (ix - b->x) + perp.y * (iy - b->y) < 0.0f)) {
        perp = (GameVec2){-perp.x, -perp.y};
    }
    const GameVec2 dir = unit(perp.x + foe.x * b->m->aim_return, perp.y + foe.y * b->m->aim_return);
    float lo = -70.0f;
    float hi = 80.0f;
    remember_handled(b, t->id, now, 0.10f);
    for (int32_t i = 1; i < n; ++i) {
        if (th[i].is_enemy || fabsf(th[i].tti - t->tti) > 0.45f) {
            continue;
        }
        const float ox = th[i].at.x + th[i].vx * ahead - ix;
        const float oy = th[i].at.y + th[i].vy * ahead - iy;
        const float along = ox * dir.x + oy * dir.y;
        const float depth = ox * dir.y - oy * dir.x;
        if (fabsf(along) < 170.0f && fabsf(depth) < 60.0f) {
            lo = fminf(lo, along - 55.0f);
            hi = fmaxf(hi, along + 65.0f);
            remember_handled(b, th[i].id, now, 0.10f);
        }
    }
    plan_begin(b, PLAN_DEFEND, b->m->stroke_speed);
    plan_add(b, ix + dir.x * lo, iy + dir.y * lo);
    plan_add(b, ix + dir.x * hi, iy + dir.y * hi);
    set_paint_start(b, &b->plan.pts[0]);
}

/* Scribbles a screen of ink around the shrine: what people do with the button held down once shots
 * come faster than they can be answered one by one. Practised players only cover the threatened
 * side; beginners simply keep circling. */
static void plan_guard(Bot *b, const Threat *th, int32_t n, float cx, float cy)
{
    const float mid =
        n > 0 ? atan2f(th[0].at.y - cy, th[0].at.x - cx) : atan2f(b->y - cy, b->x - cx);
    float lo = -0.45f;
    float hi = 0.45f;
    for (int32_t i = 1; i < n; ++i) {
        const float a = atan2f(th[i].at.y - cy, th[i].at.x - cx) - mid;
        const float d = atan2f(sinf(a), cosf(a));
        lo = fminf(lo, d - 0.35f);
        hi = fmaxf(hi, d + 0.35f);
    }
    const float here = atan2f(b->y - cy, b->x - cx) - mid;
    const float at = atan2f(sinf(here), cosf(here));
    plan_begin(b, PLAN_GUARD, b->m->stroke_speed);
    if (!b->m->careful_paint || hi - lo > 2.4f) {
        /* Around the shrine. Nobody who keeps circling changes direction every lap, and a circle
         * around something this visible misses its centre by far less than a jab at a moving shot.
         */
        const float dir = 1.0f;
        b->plan.bias = (GameVec2){0.4f * b->plan.bias.x, 0.4f * b->plan.bias.y};
        for (int32_t k = 1; k <= 14; ++k) {
            const float a = mid + at + dir * 0.45f * (float)k;
            plan_add(b, cx + cosf(a) * 130.0f, cy + sinf(a) * 130.0f);
        }
    } else {
        const bool from_lo = fabsf(at - lo) <= fabsf(at - hi);
        const float a0 = from_lo ? lo : hi;
        const float a1 = from_lo ? hi : lo;
        const int32_t steps = (int32_t)ink_clampf(ceilf((hi - lo) / 0.45f), 2.0f, 6.0f);
        for (int32_t pass = 0; pass < 2; ++pass) {
            const float r = pass == 0 ? 140.0f : 118.0f;
            for (int32_t k = pass; k <= steps; ++k) {
                const float t = (float)k / (float)steps;
                const float a = mid + (pass == 0 ? a0 + (a1 - a0) * t : a1 + (a0 - a1) * t);
                plan_add(b, cx + cosf(a) * r, cy + sinf(a) * r);
            }
        }
    }
    set_paint_start(b, &b->plan.pts[0]);
}

/* Gets between the shrine and the enemy and shoves outward, with a Gale when available. */
static void plan_repel(Bot *b, const GameState *g, const Threat *t, uint64_t now, float cx,
                       float cy)
{
    const float reach_s = hypotf(t->at.x - b->x, t->at.y - b->y) / b->m->move_speed + 0.05f;
    const float px = t->at.x + t->vx * reach_s * b->m->lead;
    const float py = t->at.y + t->vy * reach_s * b->m->lead;
    const GameVec2 out = unit(px - cx, py - cy);
    remember_handled(b, t->id, now, 0.15f);
    const bool heavy = t->def == ENEMY_STONE_ONI || t->def == ENEMY_IRON_DIVER ||
                       t->def == ENEMY_DARUMA || t->def == ENEMY_INK_LEECH;
    const float p = heavy ? fmaxf(b->m->p_wall_slam, b->m->p_gale) : b->m->p_gale;
    if (can_gale(b, g) && rnd(b) < p) {
        plan_begin(b, PLAN_DEFEND, b->m->stroke_speed);
        plan_add(b, px - out.x * 105.0f, py - out.y * 105.0f);
        plan_add(b, px - out.x * 45.0f, py - out.y * 45.0f);
        b->plan.paint_from = 2;
        b->plan.cast = CAST_GALE;
        return;
    }
    plan_begin(b, PLAN_DEFEND, b->m->stroke_speed);
    plan_add(b, px - out.x * 65.0f, py - out.y * 65.0f);
    plan_add(b, px + out.x * 105.0f, py + out.y * 105.0f);
    set_paint_start(b, &b->plan.pts[0]);
}

static void plan_cyclone(Bot *b, float x, float y, CastKind spin, PlanKind kind)
{
    plan_begin(b, kind, b->m->move_speed);
    plan_add(b, x, y);
    b->plan.paint_from = 1;
    b->plan.cast = spin;
}

static void plan_circle(Bot *b, float x, float y, float rad)
{
    plan_begin(b, PLAN_ENSO, b->m->stroke_speed);
    const float a0 = atan2f(b->y - y, b->x - x);
    const int32_t steps = 14;
    for (int32_t k = 0; k <= steps + 1; ++k) {
        const float a = a0 + 6.2831853f * (float)k / (float)steps;
        plan_add(b, x + cosf(a) * rad, y + sinf(a) * rad);
    }
    set_paint_start(b, &b->plan.pts[0]);
}

static bool try_enso(Bot *b, const GameState *g, const Snapshot *s, float cx, float cy)
{
    if (!b->m->wants_enso || b->enso_cd > 0.0f || g->enso.cd > 0.0f || g->player.ink < 45.0f ||
        (b->enso_tries >= 4 && b->enso_hits == 0)) {
        return false;
    }
    float best = 2.5f;
    GameVec2 at = {0};
    float rad = 0.0f;
    for (int32_t i = 0; i < s->enemy_n; ++i) {
        const float ox = s->enemy[i].x;
        const float oy = s->enemy[i].y;
        float sx = 0.0f;
        float sy = 0.0f;
        float n = 0.0f;
        float far = 0.0f;
        for (int32_t j = 0; j < s->enemy_n; ++j) {
            if (hypotf(s->enemy[j].x - ox, s->enemy[j].y - oy) < 130.0f) {
                sx += s->enemy[j].x;
                sy += s->enemy[j].y;
                n += 1.0f;
            }
        }
        for (int32_t j = 0; j < s->proj_n; ++j) {
            if (hypotf(s->proj[j].x - ox, s->proj[j].y - oy) < 110.0f) {
                sx += s->proj[j].x;
                sy += s->proj[j].y;
                n += 1.0f;
            }
        }
        if (n <= best) {
            continue;
        }
        sx /= n;
        sy /= n;
        for (int32_t j = 0; j < s->enemy_n; ++j) {
            const float d = hypotf(s->enemy[j].x - sx, s->enemy[j].y - sy);
            if (d < 130.0f) {
                far = fmaxf(far, d);
            }
        }
        best = n;
        at = (GameVec2){sx, sy};
        rad = ink_clampf(far + 42.0f, 60.0f, 150.0f);
    }
    if (best <= 2.5f || hypotf(at.x - cx, at.y - cy) < 90.0f) {
        return false;
    }
    plan_circle(b, at.x, at.y, rad);
    b->enso_cd = 3.0f;
    ++b->enso_tries;
    return true;
}

static bool plan_attack(Bot *b, const GameState *g, const Snapshot *s, float cx, float cy)
{
    const PlayerModel *m = b->m;
    /* Heavy or grounded targets standing near a wall. */
    if (can_gale(b, g) && rnd(b) < m->p_wall_slam) {
        const SeenEnemy *best = NULL;
        float best_d = 1e9f;
        for (int32_t i = 0; i < s->enemy_n; ++i) {
            const SeenEnemy *e = &s->enemy[i];
            const bool nue = e->def == ENEMY_BOSS_NUE && e->ai_state == 1 && e->window > 0.55f;
            const bool pushable = e->def == ENEMY_KAMAITACHI || e->def == ENEMY_OFUDA_FOX ||
                                  e->def == ENEMY_MIRROR || e->def == ENEMY_INK_LEECH ||
                                  e->def == ENEMY_UMBRELLA || e->def == ENEMY_SHADOW_DASHER ||
                                  e->def == ENEMY_DARUMA || e->def == ENEMY_TANUKI;
            const float d = hypotf(e->x - b->x, e->y - b->y) - (nue ? 600.0f : 0.0f);
            if ((nue || pushable) && d < best_d) {
                best_d = d;
                best = e;
            }
        }
        if (best != NULL) {
            const GameVec2 out = unit(best->x - cx, best->y - cy);
            plan_begin(b, PLAN_ATTACK, m->stroke_speed);
            plan_add(b, best->x - out.x * 110.0f, best->y - out.y * 110.0f);
            plan_add(b, best->x - out.x * 50.0f, best->y - out.y * 50.0f);
            b->plan.paint_from = 2;
            b->plan.cast = CAST_GALE;
            return true;
        }
    }
    if (rnd(b) >= m->p_attack) {
        plan_guard(b, NULL, 0, cx, cy);
        return true;
    }
    if (s->enemy_n == 0) {
        return false;
    }
    /* Ink a nearby enemy so marks and reactions have something to work with. */
    const SeenEnemy *pick = NULL;
    float best = 1e9f;
    for (int32_t i = 0; i < s->enemy_n; ++i) {
        const SeenEnemy *e = &s->enemy[i];
        if (!e->targetable) {
            continue;
        }
        const float d = hypotf(e->x - b->x, e->y - b->y) * (0.6f + 0.8f * rnd(b)) -
                        (e->boss_break ? 500.0f : 0.0f);
        if (d < best) {
            best = d;
            pick = e;
        }
    }
    if (pick == NULL) {
        return false;
    }
    const GameVec2 out = unit(pick->x - cx, pick->y - cy);
    plan_begin(b, PLAN_ATTACK, m->stroke_speed);
    plan_add(b, pick->x - out.x * 80.0f - out.y * 30.0f, pick->y - out.y * 80.0f + out.x * 30.0f);
    plan_add(b, pick->x + out.x * 50.0f + out.y * 30.0f, pick->y + out.y * 50.0f - out.x * 30.0f);
    set_paint_start(b, &b->plan.pts[0]);
    return true;
}

static void plan_rest(Bot *b, const Snapshot *s, float cx, float cy)
{
    plan_begin(b, PLAN_REST, b->m->move_speed * 0.6f);
    /* A dry beginner stays home; the others know which orbs they can reach in time. */
    float best = b->m->careful_paint ? 520.0f : 260.0f;
    GameVec2 to = {b->x, b->y};
    bool found = false;
    for (int32_t i = 0; i < s->orb_n; ++i) {
        const float d = hypotf(s->orb[i].x - b->x, s->orb[i].y - b->y);
        if (d < best) {
            best = d;
            to = s->orb[i];
            found = true;
        }
    }
    if (!found) {
        const GameVec2 off = unit(b->x - cx, b->y - cy);
        to = (GameVec2){cx + off.x * 120.0f, cy + off.y * 120.0f};
    }
    plan_add(b, to.x, to.y);
    b->plan.paint_from = PLAN_PTS;
}

static int32_t ring_crowd(const Threat *th, int32_t n, float cx, float cy, GameVec2 *out)
{
    int32_t crowd = 0;
    float sx = 0.0f;
    float sy = 0.0f;
    for (int32_t i = 0; i < n; ++i) {
        const float d = hypotf(th[i].at.x - cx, th[i].at.y - cy);
        if (d < 300.0f && !th[i].is_enemy) {
            sx += th[i].at.x;
            sy += th[i].at.y;
            ++crowd;
        }
    }
    if (crowd > 0) {
        *out = (GameVec2){cx * 0.35f + 0.65f * sx / (float)crowd,
                          cy * 0.35f + 0.65f * sy / (float)crowd};
    }
    return crowd;
}

static void think(Bot *b, const GameState *g)
{
    const PlayerModel *m = b->m;
    int32_t lag = 0;
    const Snapshot *s = delayed_view(b, &lag);
    const float lag_s = (float)lag * INK_FIXED_DT;
    const float cx = g->shrines[0].x;
    const float cy = g->shrines[0].y;
    const uint64_t now = g->ticks;

    Threat all[SEEN_PROJ_CAP + SEEN_ENEMY_CAP];
    int32_t n = collect_threats(b, s, lag_s, now, cx, cy, all, SEEN_PROJ_CAP + SEEN_ENEMY_CAP);
    if (n > m->attention) {
        n = m->attention;
    }

    const float share = g->player.ink / fmaxf(1.0f, g->player.ink_max);
    if (share < m->rest_at) {
        b->resting = true;
    } else if (share >= m->resume_at) {
        b->resting = false;
    }
    /* Nothing comes out of an empty brush, so everyone lifts it and lets the inkstone refill. */
    if (g->player.ink < 10.0f || (b->resting && (n == 0 || !m->careful_paint))) {
        if (b->plan.kind != PLAN_REST || b->plan.i >= b->plan.n) {
            plan_rest(b, s, cx, cy);
        }
        return;
    }

    const bool defending = b->plan.kind == PLAN_DEFEND && b->plan.i < b->plan.n;
    if (defending) {
        return;
    }

    if ((s->vortex || s->coil) && can_cyclone(g) && rnd(b) < m->p_counter) {
        plan_cyclone(b, s->vortex ? s->vortex_x : cx, s->vortex ? s->vortex_y : cy, CAST_CYCLONE_CW,
                     PLAN_DEFEND);
        return;
    }
    for (int32_t i = 0; i < s->mark_n; ++i) {
        const SeenMark *mk = &s->mark[i];
        if (is_handled(b, mk->id, now)) {
            continue;
        }
        const bool strike = mk->kind == (int32_t)GIMMICK_LIGHTNING_STRIKE;
        if (strike && hypotf(mk->x - cx, mk->y - cy) > 40.0f) {
            continue;
        }
        remember_handled(b, mk->id, now, 0.8f);
        if (rnd(b) >= (strike ? m->p_rod : m->p_core)) {
            continue;
        }
        plan_begin(b, PLAN_DEFEND, m->stroke_speed);
        plan_add(b, mk->x - 45.0f, mk->y - 10.0f);
        plan_add(b, mk->x + 45.0f, mk->y + 10.0f);
        plan_add(b, mk->x - 20.0f, mk->y + 18.0f);
        set_paint_start(b, &b->plan.pts[0]);
        return;
    }

    if (n > 0) {
        GameVec2 at = {cx, cy};
        const int32_t crowd = ring_crowd(all, n, cx, cy, &at);
        if (crowd >= (m->attention >= 7 ? 4 : 3) && can_cyclone(g) && rnd(b) < m->p_cyclone) {
            for (int32_t i = 0; i < n; ++i) {
                remember_handled(b, all[i].id, now, 0.35f);
            }
            plan_cyclone(b, at.x, at.y, CAST_CYCLONE_CW, PLAN_DEFEND);
            return;
        }
        if (all[0].is_enemy &&
            !(is_slow_heavy(all[0].def) && all[0].tti > 1.9f && !can_gale(b, g))) {
            plan_repel(b, g, &all[0], now, cx, cy);
            return;
        }
        if (all[0].is_enemy) {
            n = 0;
        }
    }
    if (n > 0) {
        if (b->plan.kind == PLAN_GUARD && b->plan.i < b->plan.n) {
            return;
        }
        const bool wants_guard = n >= (m->careful_paint ? 2 : 1) && rnd(b) < m->p_guard;
        if (wants_guard) {
            plan_guard(b, all, n, cx, cy);
            return;
        }
        const float d = hypotf(all[0].at.x - cx, all[0].at.y - cy);
        const bool just_pays = b->ring_deflects < 6 || b->just_hits > 0;
        if (m->wants_just && just_pays && n <= 2 && d > GAME_JUST_RING_PX - 8.0f) {
            /* Hover beside the lane and wait for the shot to enter the ring. */
            const GameVec2 in = unit(all[0].at.x - cx, all[0].at.y - cy);
            plan_begin(b, PLAN_IDLE, m->move_speed);
            plan_add(b, cx + in.x * 105.0f - in.y * 70.0f, cy + in.y * 105.0f + in.x * 70.0f);
            b->plan.paint_from = PLAN_PTS;
            return;
        }
        if (n >= 3 && can_gale(b, g) && rnd(b) < m->p_gale * 0.45f) {
            const GameVec2 in = unit(all[0].at.x - cx, all[0].at.y - cy);
            plan_begin(b, PLAN_DEFEND, m->stroke_speed);
            plan_add(b, cx + in.x * 20.0f, cy + in.y * 20.0f);
            plan_add(b, cx + in.x * 70.0f, cy + in.y * 70.0f);
            b->plan.paint_from = 2;
            b->plan.cast = CAST_GALE;
            for (int32_t i = 0; i < n; ++i) {
                remember_handled(b, all[i].id, now, 0.20f);
            }
            return;
        }
        plan_deflect(b, s, all, n, now);
        return;
    }

    const bool busy =
        b->plan.kind != PLAN_REST && b->plan.kind != PLAN_IDLE && b->plan.i < b->plan.n;
    if (busy) {
        return;
    }
    if (b->resting) {
        plan_rest(b, s, cx, cy);
        return;
    }
    if (try_enso(b, g, s, cx, cy)) {
        return;
    }
    if (share < m->spare_at) {
        plan_rest(b, s, cx, cy);
        return;
    }
    if (!plan_attack(b, g, s, cx, cy)) {
        plan_rest(b, s, cx, cy);
    }
}

/* ------------------------------------------------------------------ hand */

static void steer_hand(Bot *b, float tx, float ty, float speed, bool flick)
{
    const float dx = tx - b->x;
    const float dy = ty - b->y;
    const float d = hypotf(dx, dy);
    /* A stroke is flicked through its end point; only a reposition brakes to land on it. */
    const float want = flick ? speed : fminf(speed, d * 14.0f);
    const GameVec2 dir = unit(dx, dy);
    float ax = dir.x * want - b->vx;
    float ay = dir.y * want - b->vy;
    /* A hand reaches its top speed in roughly 80 ms. */
    const float cap = speed / 0.08f * INK_FIXED_DT;
    const float al = hypotf(ax, ay);
    if (al > cap) {
        ax *= cap / al;
        ay *= cap / al;
    }
    b->vx += ax;
    b->vy += ay;
    b->x = ink_clampf(b->x + b->vx * INK_FIXED_DT, 8.0f, (float)INK_SCREEN_W - 8.0f);
    b->y = ink_clampf(b->y + b->vy * INK_FIXED_DT, 8.0f, (float)INK_SCREEN_H - 8.0f);
}

static BrushInput lap_shrine(Bot *b, const GameState *g, BrushInput in)
{
    const float r = 130.0f;
    const float a = g->phase_t * b->m->stroke_speed / r;
    const float share = g->player.ink / fmaxf(1.0f, g->player.ink_max);
    if (share < b->m->rest_at) {
        b->resting = true;
    } else if (share >= b->m->resume_at) {
        b->resting = false;
    }
    b->x = g->shrines[0].x + cosf(a) * r;
    b->y = g->shrines[0].y + sinf(a) * r;
    in.mx = b->x;
    in.my = b->y;
    in.paint = !b->resting;
    return in;
}

static BrushInput act(Bot *b, const GameState *g)
{
    BrushInput in = {.pmx = b->x, .pmy = b->y, .mx = b->x, .my = b->y};
    if (g->phase != RUN_PHASE_PLAYING) {
        b->vx = 0.0f;
        b->vy = 0.0f;
        b->plan = (Plan){0};
        b->think_cd = 0.0f;
        return in;
    }
    if (b->m == &k_models[SKILL_CIRCLE]) {
        return lap_shrine(b, g, in);
    }
    b->enso_cd = fmaxf(0.0f, b->enso_cd - INK_FIXED_DT);
    b->think_cd -= INK_FIXED_DT;
    if (b->think_cd <= 0.0f) {
        b->think_cd = b->m->decide_s;
        think(b, g);
    }
    Plan *p = &b->plan;
    if (p->i >= p->n) {
        /* A finished stroke flows into the next one instead of waiting out the decision timer. */
        b->think_cd = fminf(b->think_cd, 0.05f);
        b->vx *= 0.7f;
        b->vy *= 0.7f;
        return in;
    }
    const GameVec2 to = p->pts[p->i];
    /* With plenty of ink nobody lifts the brush between two strokes. */
    const bool flowing =
        p->kind >= PLAN_ATTACK && p->cast == CAST_NONE && g->player.ink > 0.6f * g->player.ink_max;
    const bool painting = flowing || p->i >= p->paint_from;
    const bool last = p->i == p->n - 1;
    const bool flick = p->i > 0 && (painting || p->cast == CAST_GALE);
    steer_hand(b, to.x, to.y, painting || p->cast == CAST_GALE ? p->speed : b->m->move_speed,
               flick);
    in.mx = b->x;
    in.my = b->y;
    in.paint = painting;
    const float d = hypotf(to.x - b->x, to.y - b->y);
    if (d < (last && !flick ? 22.0f : 34.0f)) {
        ++p->i;
        if (p->i >= p->n && p->cast != CAST_NONE) {
            in.gale = p->cast == CAST_GALE;
            in.cyclone = p->cast == CAST_CYCLONE_CW || p->cast == CAST_CYCLONE_CCW;
            in.cyclone_ccw = p->cast == CAST_CYCLONE_CCW;
            in.paint = false;
        }
    }
    return in;
}

/* ------------------------------------------------------------------ build choices */

static float card_score(const Bot *b, const GameState *g, UpgradeId id)
{
    float sc = game_is_recommended_axis(g->config.brush_style, game_upgrade_axis(id)) ? 1.0f : 0.0f;
    sc += 0.9f * (float)game_upgrade_level(g, id);
    int32_t axis_owned = 0;
    for (int32_t i = 0; i < g->run.upgrade_count; ++i) {
        axis_owned += game_upgrade_axis(g->run.upgrades[i].id) == game_upgrade_axis(id) ? 1 : 0;
    }
    sc += 0.35f * (float)axis_owned;
    for (int32_t o = 0; o < (int32_t)OUGI_COUNT; ++o) {
        UpgradeId parts[2];
        if (!game_ougi_recipe((OugiId)o, parts) || game_has_ougi(g, (OugiId)o)) {
            continue;
        }
        for (int32_t k = 0; k < 2; ++k) {
            if (parts[k] == id && game_upgrade_level(g, id) < GAME_OUGI_RECIPE_LEVEL &&
                game_upgrade_level(g, parts[1 - k]) > 0) {
                sc += 1.2f;
            }
        }
    }
    if (id == UPG_SHRINE_WARD || id == UPG_BARRIER) {
        const float hp = (float)g->shrines[0].hp / (float)g->shrines[0].max_hp;
        sc += hp < 0.6f ? 1.6f : 0.4f;
    }
    (void)b;
    return sc;
}

static GameCommand choose(Bot *b, const GameState *g)
{
    const RewardOffer *r = &g->run.reward;
    const PlayerModel *m = b->m;
    const float hp = (float)g->shrines[0].hp / (float)g->shrines[0].max_hp;
    if (r->kind == REWARD_KIND_OMEN) {
        int32_t pick = 0;
        if (r->choice_count > 1 && hp >= m->omen_min_hp && rnd(b) < m->p_omen) {
            pick = 1 + (int32_t)(rnd(b) * (float)(r->choice_count - 1));
        }
        return (GameCommand){.type = CMD_PICK_REWARD, .arg = pick};
    }
    if (r->kind == REWARD_KIND_FALLBACK) {
        if (hp < 1.0f || r->crystal_reward <= 0) {
            return (GameCommand){.type = CMD_REPAIR_SHRINE};
        }
        return (GameCommand){.type = CMD_PICK_ENDLESS_CRYSTAL};
    }
    if (r->repair_available && hp < m->repair_below) {
        return (GameCommand){.type = CMD_REPAIR_SHRINE};
    }
    if (r->choice_count <= 0) {
        return (GameCommand){.type = CMD_REPAIR_SHRINE};
    }
    int32_t best = (int32_t)(rnd(b) * (float)r->choice_count);
    if (best >= r->choice_count) {
        best = r->choice_count - 1;
    }
    if (r->kind == REWARD_KIND_UPGRADE && rnd(b) < m->build_focus) {
        float top = -1.0f;
        for (int32_t i = 0; i < r->choice_count; ++i) {
            const float sc = r->choice_is_ougi[i] ? 9.0f
                                                  : card_score(b, g, (UpgradeId)r->choice_ids[i]) +
                                                        (r->choice_gold[i] ? 2.5f : 0.0f);
            if (sc > top) {
                top = sc;
                best = i;
            }
        }
        if (top < 1.0f && !b->reroll_done && rewards_can_reroll(g)) {
            b->reroll_done = true;
            return (GameCommand){.type = CMD_REROLL_REWARD};
        }
    }
    b->reroll_done = false;
    return (GameCommand){.type = CMD_PICK_REWARD, .arg = best};
}

/* ------------------------------------------------------------------ telemetry */

typedef struct {
    EntityId id;
    uint64_t first_tick;
    uint64_t tell_tick;           /* start of the current wind-up or lunge, 0 when none */
    uint64_t aim_from, aim_until; /* last stretch in which the enemy visibly aimed a shot */
    float lead_s;                 /* for a shot: how long its shooter had been aiming it */
} Track;

typedef struct {
    EntityId id;
    int16_t cause;
    float x, y;
    float warning_s;
} HitCandidate;

static bool visibly_aiming(const GameState *g, EntityId id, const EnemyComp *en)
{
    const BossComp *bc = game_boss(g, id);
    return en->windup > 0.0f || (bc != NULL && (bc->telegraph > 0.0f || bc->volley_t > 0.0f));
}

static float aim_lead_s(const GameState *g, const Track tracks[ECS_MAX_ENTITIES], float x, float y)
{
    float best = 70.0f;
    float lead = 0.0f;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const TransformComp *tr = game_transform(g, id);
        if (id.index == ECS_INVALID_INDEX || tr == NULL || game_enemy(g, id) == NULL ||
            !same_id(tracks[i].id, id) || tracks[i].aim_until + 40u < g->ticks) {
            continue;
        }
        const float d = hypotf(tr->x - x, tr->y - y);
        if (d < best) {
            best = d;
            lead = (float)(tracks[i].aim_until - tracks[i].aim_from) * INK_FIXED_DT;
        }
    }
    return lead;
}

static void track_entities(const GameState *g, Track tracks[ECS_MAX_ENTITIES])
{
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        Track *t = &tracks[i];
        const bool fresh = !same_id(t->id, id);
        if (fresh) {
            *t = (Track){.id = id, .first_tick = g->ticks};
        }
        const EnemyComp *en = game_enemy(g, id);
        if (en == NULL) {
            const TransformComp *tr = game_transform(g, id);
            if (fresh && tr != NULL && game_proj(g, id) != NULL) {
                t->lead_s = aim_lead_s(g, tracks, tr->x, tr->y);
            }
            continue;
        }
        const SeenEnemy e = {.def = en->def_id, .ai_state = en->ai_state};
        if (!is_shot_lunge(&e)) {
            t->tell_tick = 0;
        } else if (t->tell_tick == 0) {
            t->tell_tick = g->ticks;
        }
        if (visibly_aiming(g, id, en)) {
            t->aim_from = t->aim_until + 2u < g->ticks ? g->ticks : t->aim_from;
            t->aim_until = g->ticks;
        }
    }
}

static int32_t collect_hit_candidates(const GameState *g, const Track tracks[ECS_MAX_ENTITIES],
                                      HitCandidate *out, int32_t cap)
{
    int32_t n = 0;
    const float cx = g->shrines[0].x;
    const float cy = g->shrines[0].y;
    for (uint32_t i = 0; i < g->ecs.high_water && n < cap; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const TransformComp *tr = game_transform(g, id);
        if (id.index == ECS_INVALID_INDEX || tr == NULL || tr->dissolving ||
            hypotf(tr->x - cx, tr->y - cy) > 120.0f) {
            continue;
        }
        const ProjComp *p = game_proj(g, id);
        const EnemyComp *en = game_enemy(g, id);
        const GimmickComp *gim = game_gimmick(g, id);
        HitCandidate c = {.id = id, .x = tr->x, .y = tr->y, .cause = -1};
        if (p != NULL && !p->deflected) {
            c.cause = (int16_t)p->kind;
            c.warning_s = p->age + tracks[i].lead_s;
        } else if (en != NULL) {
            const Track *t = &tracks[i];
            const uint64_t from = t->tell_tick != 0 ? t->tell_tick : t->first_tick;
            c.cause = (int16_t)(CAUSE_CONTACT_BASE + (int32_t)en->def_id);
            c.warning_s = (float)(g->ticks - from) * INK_FIXED_DT;
        } else if (gim != NULL && gim->kind == (int32_t)GIMMICK_LIGHTNING_STRIKE) {
            c.cause = CAUSE_STRIKE;
            c.warning_s = 0.8f - gim->timer;
        }
        if (c.cause >= 0) {
            out[n++] = c;
        }
    }
    return n;
}

static int32_t count_due_threats(const GameState *g, float within_s)
{
    int32_t n = 0;
    const float cx = g->shrines[0].x;
    const float cy = g->shrines[0].y;
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const TransformComp *tr = game_transform(g, id);
        const VelocityComp *vel = game_velocity(g, id);
        if (id.index == ECS_INVALID_INDEX || tr == NULL || vel == NULL || tr->dissolving) {
            continue;
        }
        const ProjComp *p = game_proj(g, id);
        const EnemyComp *en = game_enemy(g, id);
        const float dx = cx - tr->x;
        const float dy = cy - tr->y;
        const float d = hypotf(dx, dy);
        if (p != NULL && !p->deflected) {
            const float sp = fmaxf(1.0f, hypotf(vel->vx, vel->vy));
            const float miss = fabsf(vel->vx * dy - vel->vy * dx) / sp;
            if (vel->vx * dx + vel->vy * dy > 0.0f && miss < 40.0f && (d - 32.0f) / sp < within_s) {
                ++n;
            }
        } else if (en != NULL && walks_to_shrine(en->def_id)) {
            const float sp = fmaxf(40.0f, hypotf(vel->vx, vel->vy));
            if ((d - 42.0f) / sp < within_s) {
                ++n;
            }
        }
    }
    return n;
}

static int32_t chain_bin(int32_t chain)
{
    static const int32_t k_edges[CHAIN_BINS - 1] = {5, 10, 20, 30, 45, 60};
    for (int32_t i = 0; i < CHAIN_BINS - 1; ++i) {
        if (chain < k_edges[i]) {
            return i;
        }
    }
    return CHAIN_BINS - 1;
}

static int32_t boss_phase_now(const GameState *g)
{
    const BossComp *bc = game_boss(g, g->run.boss_id);
    return bc != NULL ? (bc->phase_idx < 0 ? 0 : (bc->phase_idx > 2 ? 2 : bc->phase_idx)) : 0;
}

static void play_run(RunRecord *rec, const Options *opt)
{
    RunConfig cfg = meta_run_config_preset((BrushStyleId)rec->brush, rec->seed);
    cfg.rank = rec->rank;
    cfg.mercy_hp = opt->mercy;
    GameState *g = game_create(&cfg);
    Bot *b = calloc(1, sizeof *b);
    Track *tracks = calloc(ECS_MAX_ENTITIES, sizeof *tracks);
    Snapshot *snaps = calloc(SNAP_CAP, sizeof *snaps);
    if (g == NULL || b == NULL || tracks == NULL || snaps == NULL) {
        (void)fprintf(stderr, "out of memory\n");
        exit(EXIT_FAILURE);
    }
    b->m = &k_models[rec->skill];
    b->rng = rec->seed * UINT64_C(0x9E3779B97F4A7C15) + (uint64_t)rec->skill + 17u;
    b->snaps = snaps;
    b->x = g->shrines[0].x + 60.0f;
    b->y = g->shrines[0].y;
    rec->death_cause = -1;

    int32_t prev_chain = 0;
    int32_t prev_hp = g->shrines[0].hp;
    int64_t guard = 0;
    while (g->phase != RUN_PHASE_GAME_OVER && g->phase != RUN_PHASE_VICTORY) {
        if (opt->max_waves > 0 && g->phase == RUN_PHASE_REWARD &&
            g->run.act_index * WAVES_PER_ACT + g->run.wave_index + 1 >= opt->max_waves) {
            break;
        }
        if (++guard > MAX_RUN_TICKS) {
            rec->timed_out = true;
            break;
        }
        GameCommand cmd = {.type = CMD_NONE, .arg = 0};
        if (g->phase == RUN_PHASE_REWARD) {
            cmd = opt->autoplay ? game_autoplay_command(g) : choose(b, g);
            if (opt->force_omen != OMEN_COUNT && g->run.reward.kind == REWARD_KIND_OMEN) {
                g->run.reward.choice_ids[0] = (int32_t)opt->force_omen;
                cmd = (GameCommand){.type = CMD_PICK_REWARD, .arg = 0};
            }
            if (b->judged_serial != g->run.reward.serial) {
                b->judged_serial = g->run.reward.serial;
                rec->choice_s += CHOICE_SECONDS;
            }
        }
        const bool playing = g->phase == RUN_PHASE_PLAYING;
        if (playing) {
            b->snap_head = (b->snap_head + 1) % SNAP_CAP;
            b->snap_count = b->snap_count < SNAP_CAP ? b->snap_count + 1 : SNAP_CAP;
            take_snapshot(g, &snaps[b->snap_head]);
            track_entities(g, tracks);
        } else {
            b->snap_count = 0;
        }
        const BrushInput in = opt->autoplay ? game_autoplay_input(g) : act(b, g);
        if (!playing) {
            b->snap_count = 0;
        }

        const int32_t wave = g->run.act_index * WAVES_PER_ACT + g->run.wave_index;
        WaveRecord *wr = wave >= 0 && wave < RUN_WAVES ? &rec->waves[wave] : NULL;
        HitCandidate cands[48];
        int32_t cand_n = 0;
        if (playing && wr != NULL) {
            cand_n = collect_hit_candidates(g, tracks, cands, 48);
            wr->entered = true;
            rec->last_wave = wave;
            wr->seconds += INK_FIXED_DT;
            if (g->run.wave_index == GAME_BOSS_WAVE_INDEX) {
                wr->phase_seconds[boss_phase_now(g)] += INK_FIXED_DT;
            }
            const int32_t due = count_due_threats(g, 1.0f);
            wr->max_threats = due > wr->max_threats ? due : wr->max_threats;
            wr->busy_seconds += due >= 3 ? INK_FIXED_DT : 0.0f;
            wr->calm_seconds += count_due_threats(g, 2.0f) == 0 ? INK_FIXED_DT : 0.0f;
            wr->dry_seconds += g->player.dry ? INK_FIXED_DT : 0.0f;
            wr->ink_sum += INK_FIXED_DT * g->player.ink / fmaxf(1.0f, g->player.ink_max);
            rec->play_s += INK_FIXED_DT;
            rec->surge_s += g->player.surge_t > 0.0f ? INK_FIXED_DT : 0.0;
        }
        const OmenId omen_before = g->run.omen;

        game_step(g, &in, &cmd);

        for (int32_t i = 0; i < g->event_count; ++i) {
            const GameEvent *ev = &g->events[i];
            if (ev->type == EV_FORMATION && wr != NULL) {
                ++wr->formations;
            } else if (ev->type == EV_ENSO) {
                ++b->enso_hits;
                ++rec->enso;
            } else if (ev->type == EV_DEFLECT) {
                ++rec->deflects;
                if ((ev->flags & EVF_DEFLECT_JUST) != 0u) {
                    ++b->just_hits;
                    ++rec->just;
                }
                if (hypotf(ev->x - g->shrines[0].x, ev->y - g->shrines[0].y) < GAME_JUST_RING_PX) {
                    ++b->ring_deflects;
                }
            } else if (ev->type == EV_OMEN_PICK && (unsigned)ev->value < (unsigned)OMEN_COUNT) {
                ++rec->omens[ev->value];
            } else if ((ev->type == EV_WAVE_CLEAR || ev->type == EV_ACT_CLEAR) && wr != NULL) {
                wr->cleared = true;
            } else if (ev->type == EV_SHRINE_HIT && (ev->flags & EVF_SHRINE_BLOCKED) == 0u &&
                       wr != NULL) {
                int32_t best = -1;
                float best_err = 1e9f;
                for (int32_t c = 0; c < cand_n; ++c) {
                    const GameVec2 dir =
                        unit(cands[c].x - g->shrines[0].x, cands[c].y - g->shrines[0].y);
                    const float err =
                        hypotf(dir.x - ev->x2, dir.y - ev->y2) * 60.0f +
                        hypotf(cands[c].x - g->shrines[0].x, cands[c].y - g->shrines[0].y);
                    if (err < best_err) {
                        best_err = err;
                        best = c;
                    }
                }
                const int32_t dmg = prev_hp - ev->value;
                const int16_t cause = best >= 0 ? cands[best].cause : (int16_t)CAUSE_UNKNOWN;
                wr->damage += dmg;
                rec->omen_dmg[omen_before] += dmg;
                rec->death_cause = cause;
                if (rec->hit_n < MAX_HITS) {
                    rec->hits[rec->hit_n++] = (HitRecord){
                        .cause = cause,
                        .wave = (int16_t)wave,
                        .warning_s = best >= 0 ? cands[best].warning_s : 0.0f,
                        .threats = (int16_t)count_due_threats(g, 1.0f),
                        .dmg = (int16_t)dmg,
                    };
                }
                prev_hp = ev->value;
            }
        }
        prev_hp = g->shrines[0].hp;
        if (g->run.chain < prev_chain && prev_chain >= 2) {
            ++rec->chain_ends[chain_bin(prev_chain)];
        }
        prev_chain = g->run.chain;
    }
    if (prev_chain >= 2) {
        ++rec->chain_ends[chain_bin(prev_chain)];
    }
    rec->cleared = g->phase == RUN_PHASE_VICTORY;
    rec->acts_cleared = g->run.acts_cleared;
    rec->ticks_s = (double)g->ticks * (double)INK_FIXED_DT;
    rec->max_chain = g->run.max_chain;
    rec->score = g->run.score;
    rec->kills = g->run.kills;
    rec->flawless = g->run.stats.flawless_waves;
    /* Runs stopped by --waves or by the clock still carry the cause of their last hit. */
    if (g->shrine_count > 0 && g->shrines[0].hp > 0) {
        rec->death_cause = -1;
    }
    free(snaps);
    free(tracks);
    free(b);
    game_destroy(g);
}

static void *worker(void *arg)
{
    JobPool *pool = arg;
    for (;;) {
        (void)pthread_mutex_lock(&pool->lock);
        const int32_t i = pool->next++;
        (void)pthread_mutex_unlock(&pool->lock);
        if (i >= pool->count) {
            return NULL;
        }
        play_run(&pool->runs[i], &pool->opt);
    }
}

/* ------------------------------------------------------------------ report */

static const char *const k_enemy_names[ENEMY_DEF_COUNT] = {
    [ENEMY_ARCHER] = "archer",         [ENEMY_LANTERN_FIRE] = "lantern_fire",
    [ENEMY_UMBRELLA] = "umbrella",     [ENEMY_BOSS_TENGU] = "tengu",
    [ENEMY_LANTERN_STORM] = "l_storm", [ENEMY_KAMAITACHI] = "kamaitachi",
    [ENEMY_STONE_ONI] = "stone_oni",   [ENEMY_INK_LEECH] = "ink_leech",
    [ENEMY_BOSS_NUE] = "nue",          [ENEMY_BOSS_RYU] = "ryu",
    [ENEMY_OFUDA_FOX] = "ofuda_fox",   [ENEMY_BOSS_RYU_ORB] = "ryu_orb",
    [ENEMY_SHADOW_DASHER] = "dasher",  [ENEMY_IRON_DIVER] = "iron_diver",
    [ENEMY_HITODAMA] = "hitodama",     [ENEMY_HOROKU] = "horoku",
    [ENEMY_TANUKI] = "tanuki",         [ENEMY_DARUMA] = "daruma",
    [ENEMY_MIRROR] = "mirror",         [ENEMY_NURIKABE] = "nurikabe",
};

static const char *cause_name(int32_t cause)
{
    static const char *const k_proj[CAUSE_CONTACT_BASE] = {
        "arrow", "fireball", "storm_orb", "sickle", "bounce_orb", "ofuda", "sky_strike",
    };
    if (cause < 0) {
        return "-";
    }
    if (cause < CAUSE_CONTACT_BASE) {
        return k_proj[cause];
    }
    if (cause < CAUSE_UNKNOWN) {
        return k_enemy_names[cause - CAUSE_CONTACT_BASE];
    }
    return "unknown";
}

static int cmp_float(const void *a, const void *b)
{
    const float l = *(const float *)a;
    const float r = *(const float *)b;
    return (l > r) - (l < r);
}

static float pct(float *v, int32_t n, float q)
{
    if (n <= 0) {
        return 0.0f;
    }
    qsort(v, (size_t)n, sizeof *v, cmp_float);
    int32_t i = (int32_t)(q * (float)(n - 1) + 0.5f);
    return v[i < 0 ? 0 : (i >= n ? n - 1 : i)];
}

static void print_rate(const char *label, int32_t k, int32_t n)
{
    if (n <= 0) {
        printf("  %-22s -\n", label);
        return;
    }
    const double z = 1.96;
    const double p = (double)k / (double)n;
    const double den = 1.0 + z * z / (double)n;
    const double mid = (p + z * z / (2.0 * (double)n)) / den;
    const double half =
        z * sqrt(p * (1.0 - p) / (double)n + z * z / (4.0 * (double)n * (double)n)) / den;
    printf("  %-22s %3d/%-3d = %5.1f%%   95%% CI [%4.1f, %5.1f]\n", label, k, n, 100.0 * p,
           100.0 * fmax(0.0, mid - half), 100.0 * fmin(1.0, mid + half));
}

static void report_skill(const RunRecord *runs, int32_t count, int32_t skill, float *buf)
{
    int32_t n = 0;
    int32_t clears = 0;
    int32_t act[GAME_MAIN_ACT_COUNT] = {0};
    int32_t brush_n[BRUSH_STYLE_COUNT] = {0};
    int32_t brush_c[BRUSH_STYLE_COUNT] = {0};
    int32_t brush_a1[BRUSH_STYLE_COUNT] = {0};
    int32_t timeouts = 0;
    double surge = 0.0;
    double play = 0.0;
    int32_t chain_ends[CHAIN_BINS] = {0};
    int32_t cause_deaths[CAUSE_COUNT] = {0};
    int32_t cause_dmg[CAUSE_COUNT] = {0};
    int32_t omens[OMEN_COUNT] = {0};
    int32_t omen_dmg[OMEN_COUNT] = {0};
    int32_t just = 0;
    int32_t enso = 0;
    int32_t deflects = 0;
    for (int32_t i = 0; i < count; ++i) {
        const RunRecord *r = &runs[i];
        if (r->skill != skill) {
            continue;
        }
        ++n;
        clears += r->cleared ? 1 : 0;
        timeouts += r->timed_out ? 1 : 0;
        for (int32_t a = 0; a < GAME_MAIN_ACT_COUNT; ++a) {
            act[a] += r->acts_cleared > a ? 1 : 0;
        }
        ++brush_n[r->brush];
        brush_c[r->brush] += r->cleared ? 1 : 0;
        brush_a1[r->brush] += r->acts_cleared > 0 ? 1 : 0;
        surge += r->surge_s;
        play += r->play_s;
        for (int32_t k = 0; k < CHAIN_BINS; ++k) {
            chain_ends[k] += r->chain_ends[k];
        }
        if (r->death_cause >= 0) {
            ++cause_deaths[r->death_cause];
        }
        for (int32_t h = 0; h < r->hit_n; ++h) {
            cause_dmg[r->hits[h].cause] += r->hits[h].dmg;
        }
        for (int32_t o = 0; o < (int32_t)OMEN_COUNT; ++o) {
            omens[o] += r->omens[o];
            omen_dmg[o] += r->omen_dmg[o];
        }
        just += r->just;
        enso += r->enso;
        deflects += r->deflects;
    }
    if (n == 0) {
        return;
    }
    printf("\n=== %s (n=%d) ===\n", k_models[skill].name, n);
    print_rate("act 1 cleared", act[0], n);
    print_rate("act 2 cleared", act[1], n);
    print_rate("run cleared", clears, n);
    printf("  by brush (act1/clear):");
    for (int32_t s = 0; s < (int32_t)BRUSH_STYLE_COUNT; ++s) {
        printf("  %s %d/%d of %d", s == 0 ? "heavy" : (s == 1 ? "ember" : "quill"), brush_a1[s],
               brush_c[s], brush_n[s]);
    }
    printf("\n");
    if (timeouts > 0) {
        printf("  !! %d run(s) hit the time limit\n", timeouts);
    }

    int32_t k = 0;
    int32_t c = 0;
    float *with_choice = buf + count;
    for (int32_t i = 0; i < count; ++i) {
        if (runs[i].skill == skill && runs[i].cleared) {
            buf[k++] = (float)(runs[i].ticks_s / 60.0);
            with_choice[c++] = (float)((runs[i].ticks_s + runs[i].choice_s) / 60.0);
        }
    }
    if (k > 0) {
        printf("  cleared run length     p10 %.1f  median %.1f  p90 %.1f min (with %.0fs per "
               "choice: median %.1f)\n",
               (double)pct(buf, k, 0.1f), (double)pct(buf, k, 0.5f), (double)pct(buf, k, 0.9f),
               CHOICE_SECONDS, (double)pct(with_choice, c, 0.5f));
    }
    k = 0;
    for (int32_t i = 0; i < count; ++i) {
        if (runs[i].skill == skill) {
            buf[k++] = (float)runs[i].max_chain;
        }
    }
    printf("  max chain              p25 %.0f  median %.0f  p75 %.0f  max %.0f\n",
           (double)pct(buf, k, 0.25f), (double)pct(buf, k, 0.5f), (double)pct(buf, k, 0.75f),
           (double)pct(buf, k, 1.0f));
    /* How often one run reaches the per-run targets of the goal list. */
    int32_t goal_chain = 0;
    int32_t goal_just = 0;
    int32_t goal_flawless = 0;
    for (int32_t i = 0; i < count; ++i) {
        if (runs[i].skill == skill) {
            goal_chain += runs[i].max_chain >= 20 ? 1 : 0;
            goal_just += runs[i].just >= 12 ? 1 : 0;
            goal_flawless += runs[i].flawless >= 4 ? 1 : 0;
        }
    }
    printf(
        "  runs reaching          chain 20: %d%%  12 just deflects: %d%%  4 unhurt waves: %d%%\n",
        100 * goal_chain / n, 100 * goal_just / n, 100 * goal_flawless / n);
    printf("  chains ended at        2-4:%d 5-9:%d 10-19:%d 20-29:%d 30-44:%d 45-59:%d 60+:%d\n",
           chain_ends[0], chain_ends[1], chain_ends[2], chain_ends[3], chain_ends[4], chain_ends[5],
           chain_ends[6]);
    printf("  surge uptime           %.0f%%\n", play > 0.0 ? 100.0 * surge / play : 0.0);
    printf("  per run                deflects %.0f  just %.1f  enso %.1f\n",
           (double)deflects / (double)n, (double)just / (double)n, (double)enso / (double)n);

    printf("  wave   entered cleared |  time s (p25/med/p75) | dmg/entry  flawless | form | busy%% "
           "calm%% | peak threats p50/p95 | ink%% dry%%\n");
    for (int32_t w = 0; w < RUN_WAVES; ++w) {
        int32_t entered = 0;
        int32_t cleared = 0;
        int32_t dmg = 0;
        int32_t flawless = 0;
        int32_t forms = 0;
        double busy = 0.0;
        double calm = 0.0;
        double secs = 0.0;
        double dry = 0.0;
        double ink = 0.0;
        double ph[3] = {0};
        int32_t tn = 0;
        float *peaks = buf + count;
        for (int32_t i = 0; i < count; ++i) {
            const WaveRecord *wr = &runs[i].waves[w];
            if (runs[i].skill != skill || !wr->entered) {
                continue;
            }
            peaks[entered] = (float)wr->max_threats;
            ++entered;
            dmg += wr->damage;
            forms += wr->formations;
            busy += (double)wr->busy_seconds;
            calm += (double)wr->calm_seconds;
            secs += (double)wr->seconds;
            dry += (double)wr->dry_seconds;
            ink += (double)wr->ink_sum;
            if (wr->cleared) {
                buf[tn++] = wr->seconds;
                ++cleared;
                flawless += wr->damage == 0 ? 1 : 0;
                for (int32_t p = 0; p < 3; ++p) {
                    ph[p] += (double)wr->phase_seconds[p];
                }
            }
        }
        if (entered == 0) {
            continue;
        }
        const bool boss = w % WAVES_PER_ACT == GAME_BOSS_WAVE_INDEX;
        printf(
            "  %d-%-4s %5d  %5d   |  %5.1f %5.1f %5.1f     |  %5.2f     %3d%%    | %4.1f | %4.0f  "
            "%4.0f  |  %.0f/%.0f",
            w / WAVES_PER_ACT + 1, boss ? "BOSS" : (const char *[]){"1", "2", "3"}[w % 4], entered,
            cleared, (double)pct(buf, tn, 0.25f), (double)pct(buf, tn, 0.5f),
            (double)pct(buf, tn, 0.75f), (double)dmg / (double)entered,
            cleared > 0 ? 100 * flawless / cleared : 0, (double)forms / (double)entered,
            secs > 0.0 ? 100.0 * busy / secs : 0.0, secs > 0.0 ? 100.0 * calm / secs : 0.0,
            (double)pct(peaks, entered, 0.5f), (double)pct(peaks, entered, 0.95f));
        printf("  |  %3.0f %3.0f", secs > 0.0 ? 100.0 * ink / secs : 0.0,
               secs > 0.0 ? 100.0 * dry / secs : 0.0);
        if (boss && cleared > 0) {
            printf("  phases %.0f/%.0f/%.0f s", ph[0] / cleared, ph[1] / cleared, ph[2] / cleared);
        }
        printf("\n");
    }

    printf("  damage by cause        ");
    for (int32_t q = 0; q < CAUSE_COUNT; ++q) {
        if (cause_dmg[q] > 0) {
            printf("%s %.2f  ", cause_name(q), (double)cause_dmg[q] / (double)n);
        }
    }
    printf("(per run)\n  deaths by cause        ");
    for (int32_t q = 0; q < CAUSE_COUNT; ++q) {
        if (cause_deaths[q] > 0) {
            printf("%s %d  ", cause_name(q), cause_deaths[q]);
        }
    }
    printf("\n");
    bool any_omen = false;
    for (int32_t o = 0; o < (int32_t)OMEN_COUNT; ++o) {
        any_omen = any_omen || omens[o] > 0;
    }
    if (any_omen) {
        static const char *const k_omen[OMEN_COUNT] = {"calm",    "parade", "dark", "wind",
                                                       "dry_ink", "elite",  "blood"};
        printf("  omens (taken, dmg each)");
        for (int32_t o = 0; o < (int32_t)OMEN_COUNT; ++o) {
            if (omens[o] > 0) {
                printf(" %s %d x%.2f ", k_omen[o], omens[o],
                       o == 0 ? 0.0 : (double)omen_dmg[o] / (double)omens[o]);
            }
        }
        printf("\n");
    }
}

/* Every hit must have been readable: how long its source was in view before it landed. */
static void report_fairness(const RunRecord *runs, int32_t count, int32_t skill, float *buf)
{
    printf(
        "\n--- fairness: %s (seconds the source of each hit was visible: aiming plus flight) ---\n",
        k_models[skill].name);
    for (int32_t q = 0; q < CAUSE_COUNT; ++q) {
        int32_t n = 0;
        int32_t crowded = 0;
        for (int32_t i = 0; i < count; ++i) {
            if (runs[i].skill != skill) {
                continue;
            }
            for (int32_t h = 0; h < runs[i].hit_n; ++h) {
                if (runs[i].hits[h].cause == q) {
                    buf[n++] = runs[i].hits[h].warning_s;
                    crowded += runs[i].hits[h].threats >= 4 ? 1 : 0;
                }
            }
        }
        if (n > 0) {
            printf("  %-12s n=%-4d min %.2f  p05 %.2f  median %.2f   with 4+ other threats: %d\n",
                   cause_name(q), n, (double)pct(buf, n, 0.0f), (double)pct(buf, n, 0.05f),
                   (double)pct(buf, n, 0.5f), crowded);
        }
    }
}

static int32_t arg_i32(const char *text)
{
    char *end = NULL;
    const long v = strtol(text, &end, 10);
    if (end == text || *end != '\0') {
        (void)fprintf(stderr, "invalid number '%s'\n", text);
        exit(EXIT_FAILURE);
    }
    return (int32_t)v;
}

int main(int argc, char **argv)
{
    Options opt = {.brush_only = -1,
                   .skill_only = -1,
                   .seeds = 3,
                   .threads = 6,
                   .seed_base = 1000,
                   .force_omen = OMEN_COUNT};
    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        const bool has_val = i + 1 < argc;
        if (strcmp(a, "--autoplay") == 0) {
            opt.autoplay = true;
        } else if (strcmp(a, "--verbose") == 0) {
            opt.verbose = true;
        } else if (strcmp(a, "--seeds") == 0 && has_val) {
            opt.seeds = arg_i32(argv[++i]);
        } else if (strcmp(a, "--threads") == 0 && has_val) {
            opt.threads = arg_i32(argv[++i]);
        } else if (strcmp(a, "--waves") == 0 && has_val) {
            opt.max_waves = arg_i32(argv[++i]);
        } else if (strcmp(a, "--mercy") == 0 && has_val) {
            opt.mercy = arg_i32(argv[++i]);
        } else if (strcmp(a, "--rank") == 0 && has_val) {
            opt.rank = arg_i32(argv[++i]);
        } else if (strcmp(a, "--seed-base") == 0 && has_val) {
            opt.seed_base = (uint64_t)arg_i32(argv[++i]);
        } else if (strcmp(a, "--brush") == 0 && has_val) {
            opt.brush_only = arg_i32(argv[++i]);
        } else if (strcmp(a, "--omen") == 0 && has_val) {
            opt.force_omen = (OmenId)arg_i32(argv[++i]);
        } else if (strcmp(a, "--skill") == 0 && has_val) {
            ++i;
            for (int32_t s = 0; s < (int32_t)SKILL_LEVELS; ++s) {
                if (strcmp(argv[i], k_models[s].name) == 0) {
                    opt.skill_only = s;
                }
            }
        } else {
            (void)fprintf(
                stderr,
                "usage: %s [--seeds N] [--threads N] [--skill novice|average|expert|circle]\n"
                "          [--brush 0..2] [--rank 0..10] [--omen ID] [--seed-base N]\n"
                "          [--waves N] [--mercy 0..3]"
                "          [--autoplay] [--verbose]\n",
                argv[0]);
            return EXIT_FAILURE;
        }
    }
    if (opt.autoplay) {
        opt.skill_only = SKILL_AVERAGE;
    }
    if (opt.seeds < 1 || opt.threads < 1 || opt.threads > 64 ||
        (unsigned)opt.force_omen > (unsigned)OMEN_COUNT) {
        (void)fprintf(stderr, "option out of range\n");
        return EXIT_FAILURE;
    }

    const int32_t cap = opt.seeds * (int32_t)SKILL_LEVELS * (int32_t)BRUSH_STYLE_COUNT;
    RunRecord *runs = calloc((size_t)cap, sizeof *runs);
    float *buf = calloc((size_t)cap * MAX_HITS, sizeof *buf);
    pthread_t *threads = calloc((size_t)opt.threads, sizeof *threads);
    if (runs == NULL || buf == NULL || threads == NULL) {
        (void)fprintf(stderr, "out of memory\n");
        return EXIT_FAILURE;
    }
    int32_t n = 0;
    /* Strongest players first: their runs are the longest, which keeps the pool balanced. */
    for (int32_t s = (int32_t)SKILL_LEVELS - 1; s >= 0; --s) {
        for (int32_t k = 0; k < opt.seeds; ++k) {
            for (int32_t br = 0; br < (int32_t)BRUSH_STYLE_COUNT; ++br) {
                if ((opt.skill_only < 0 && s == (int32_t)SKILL_CIRCLE) ||
                    (opt.skill_only >= 0 && s != opt.skill_only) ||
                    (opt.brush_only >= 0 && br != opt.brush_only)) {
                    continue;
                }
                runs[n++] = (RunRecord){.skill = s,
                                        .brush = br,
                                        .rank = opt.rank,
                                        .seed = opt.seed_base + (uint64_t)k * 7919u};
            }
        }
    }
    JobPool pool = {.runs = runs, .count = n, .opt = opt};
    (void)pthread_mutex_init(&pool.lock, NULL);
    for (int32_t t = 0; t < opt.threads; ++t) {
        if (pthread_create(&threads[t], NULL, worker, &pool) != 0) {
            (void)fprintf(stderr, "could not start a worker\n");
            return EXIT_FAILURE;
        }
    }
    for (int32_t t = 0; t < opt.threads; ++t) {
        (void)pthread_join(threads[t], NULL);
    }
    (void)pthread_mutex_destroy(&pool.lock);

    printf("sim_balance: %d runs, rank %d, seeds %llu + k*7919%s\n", n, opt.rank,
           (unsigned long long)opt.seed_base, opt.autoplay ? ", game_autoplay_input" : "");
    for (int32_t s = 0; s < (int32_t)SKILL_LEVELS; ++s) {
        if (opt.skill_only >= 0 && s != opt.skill_only) {
            continue;
        }
        report_skill(runs, n, s, buf);
        report_fairness(runs, n, s, buf);
    }
    if (opt.verbose) {
        printf("\nskill,brush,seed,cleared,last_wave,seconds,max_chain,score,kills,death\n");
        for (int32_t i = 0; i < n; ++i) {
            const RunRecord *r = &runs[i];
            printf("%s,%d,%llu,%d,%d-%d,%.0f,%d,%d,%d,%s\n", k_models[r->skill].name, r->brush,
                   (unsigned long long)r->seed, r->cleared ? 1 : 0,
                   r->last_wave / WAVES_PER_ACT + 1, r->last_wave % WAVES_PER_ACT + 1, r->ticks_s,
                   r->max_chain, r->score, r->kills, cause_name(r->death_cause));
        }
    }
    free(threads);
    free(buf);
    free(runs);
    return EXIT_SUCCESS;
}
