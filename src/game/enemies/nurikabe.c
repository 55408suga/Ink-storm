#include "combat/damage.h"
#include "core.h"
#include "enemies/enemy_defs.h"

#include <math.h>
#include <stddef.h>

#define WALL_STATE_BURROW 0
#define WALL_STATE_TELEGRAPH 1
#define WALL_STATE_RAISED 2
#define WALL_STATE_SINK 3

#define WALL_THIN_CELLS 5
#define WALL_LONG_CELLS 9
#define WALL_GAP_CELLS 6 /* 48px between solids keeps every passage walkable */

#define WALL_BURROW_MIN_S 1.4f
#define WALL_BURROW_MAX_S 3.2f
#define WALL_TELEGRAPH_S 1.0f
#define WALL_RAISED_S 7.0f
#define WALL_SINK_S 0.45f
#define WALL_RETRY_S 0.4f

#define WALL_BURROW_SPEED 150.0f
#define WALL_BURROW_FLOW 0.45f
#define WALL_BURROW_REACH_PX 28.0f
#define WALL_SHRINE_CLEAR_PX 120.0f
#define WALL_SHOT_MARGIN_PX 16.0f

#define WALL_SHOT_MUL 0.6f
#define WALL_WEAK_MUL 1.5f
#define WALL_RISE_FIRE 0.36f
#define WALL_RISE_STORM 0.25f
#define WALL_RISE_TRAP_DMG 30

typedef struct {
    int32_t x, y, w, h;
} CellRect;

static float half_w_px(const EnemyComp *en)
{
    return (en->charge_shots != 0 ? (float)WALL_LONG_CELLS : (float)WALL_THIN_CELLS) * 0.5f *
           FLUID_CELL_PX;
}

static float half_h_px(const EnemyComp *en)
{
    return (en->charge_shots != 0 ? (float)WALL_THIN_CELLS : (float)WALL_LONG_CELLS) * 0.5f *
           FLUID_CELL_PX;
}

static bool is_raised(const EnemyComp *en)
{
    return en != NULL && en->def_id == ENEMY_NURIKABE && en->ai_state == WALL_STATE_RAISED;
}

bool nurikabe_is_buried(const EnemyComp *en)
{
    return en != NULL && en->def_id == ENEMY_NURIKABE && en->ai_state != WALL_STATE_RAISED;
}

static void push_wall_event(GameState *g, const EnemyComp *en, WallEvent kind)
{
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_WALL,
                                 .x = en->target_x,
                                 .y = en->target_y,
                                 .x2 = half_w_px(en),
                                 .y2 = half_h_px(en),
                                 .value = (int32_t)kind,
                                 .flags = 0,
                             });
}

/* --- Solid cells -------------------------------------------------------------------------- */

static void set_rect_solid(GameState *g, CellRect r, bool solid)
{
    fluid_set_solid_rect(&g->fluid, (float)r.x * FLUID_CELL_PX, (float)r.y * FLUID_CELL_PX,
                         (float)r.w * FLUID_CELL_PX, (float)r.h * FLUID_CELL_PX, solid);
}

static void lower_slot(GameState *g, RaisedWall *slot)
{
    if (slot->cells_w > 0) {
        set_rect_solid(g, (CellRect){slot->cell_x, slot->cell_y, slot->cells_w, slot->cells_h},
                       false);
    }
    *slot = (RaisedWall){0};
}

static void lower_wall_of(GameState *g, EntityId id)
{
    for (int i = 0; i < GAME_MAX_RAISED_WALLS; ++i) {
        RaisedWall *slot = &g->internal.raised_walls[i];
        if (slot->cells_w > 0 && slot->owner.index == id.index && slot->owner.gen == id.gen) {
            lower_slot(g, slot);
        }
    }
}

void nurikabe_lower_all_walls(GameState *g)
{
    if (g == NULL) {
        return;
    }
    for (int i = 0; i < GAME_MAX_RAISED_WALLS; ++i) {
        lower_slot(g, &g->internal.raised_walls[i]);
    }
}

void nurikabe_reconcile_walls(GameState *g)
{
    if (g == NULL) {
        return;
    }
    for (int i = 0; i < GAME_MAX_RAISED_WALLS; ++i) {
        RaisedWall *slot = &g->internal.raised_walls[i];
        if (slot->cells_w <= 0) {
            continue;
        }
        const TransformComp *tr = game_transform(g, slot->owner);
        if (tr == NULL || tr->dissolving || !is_raised(game_enemy(g, slot->owner))) {
            lower_slot(g, slot);
        }
    }
}

static RaisedWall *free_slot(GameState *g)
{
    for (int i = 0; i < GAME_MAX_RAISED_WALLS; ++i) {
        if (g->internal.raised_walls[i].cells_w <= 0) {
            return &g->internal.raised_walls[i];
        }
    }
    return NULL;
}

/* --- Choosing a spot ---------------------------------------------------------------------- */

static CellRect rect_at(float cx, float cy, bool wide)
{
    const int32_t w = wide ? WALL_LONG_CELLS : WALL_THIN_CELLS;
    const int32_t h = wide ? WALL_THIN_CELLS : WALL_LONG_CELLS;
    return (CellRect){
        .x = (int32_t)floorf(cx / FLUID_CELL_PX) - w / 2,
        .y = (int32_t)floorf(cy / FLUID_CELL_PX) - h / 2,
        .w = w,
        .h = h,
    };
}

static float rect_mid_x(CellRect r) { return ((float)r.x + 0.5f * (float)r.w) * FLUID_CELL_PX; }

static float rect_mid_y(CellRect r) { return ((float)r.y + 0.5f * (float)r.h) * FLUID_CELL_PX; }

static float rect_dist(CellRect r, float x, float y)
{
    const float dx = fabsf(x - rect_mid_x(r)) - 0.5f * (float)r.w * FLUID_CELL_PX;
    const float dy = fabsf(y - rect_mid_y(r)) - 0.5f * (float)r.h * FLUID_CELL_PX;
    return hypotf(fmaxf(dx, 0.0f), fmaxf(dy, 0.0f));
}

/* Walkers are confined to [46, W-46] x [76, H-52], so the gap is measured from those lines. */
static bool rect_in_arena(CellRect r)
{
    const float gap = (float)WALL_GAP_CELLS * FLUID_CELL_PX;
    return (float)r.x * FLUID_CELL_PX >= 46.0f + gap &&
           (float)(r.x + r.w) * FLUID_CELL_PX <= (float)INK_SCREEN_W - 46.0f - gap &&
           (float)r.y * FLUID_CELL_PX >= 76.0f + gap &&
           (float)(r.y + r.h) * FLUID_CELL_PX <= (float)INK_SCREEN_H - 52.0f - gap;
}

static bool rect_near_solid(const FluidState *f, CellRect r)
{
    const uint8_t *solid = fluid_solid_const(f);
    for (int32_t y = r.y - WALL_GAP_CELLS; y < r.y + r.h + WALL_GAP_CELLS; ++y) {
        for (int32_t x = r.x - WALL_GAP_CELLS; x < r.x + r.w + WALL_GAP_CELLS; ++x) {
            if (x < 0 || x >= FLUID_W || y < 0 || y >= FLUID_H || solid[y * FLUID_W + x] != 0) {
                return true;
            }
        }
    }
    return false;
}

static bool blocks_rise(const GameState *g, EntityId other, CellRect r)
{
    const TransformComp *otr = game_transform(g, other);
    if (otr == NULL || otr->dissolving) {
        return false;
    }
    const GimmickComp *gim = game_gimmick(g, other);
    if (gim != NULL) {
        return gim->kind != (int32_t)GIMMICK_KAMAITACHI_VORTEX &&
               gim->kind != (int32_t)GIMMICK_DARUMA_LAYER &&
               rect_dist(r, otr->x, otr->y) < otr->radius + 16.0f;
    }
    const EnemyComp *oen = game_enemy(g, other);
    const VelocityComp *ovel = game_velocity(g, other);
    if (oen == NULL || ovel == NULL) {
        return false;
    }
    if (oen->def_id == ENEMY_NURIKABE) {
        return oen->ai_state == WALL_STATE_TELEGRAPH &&
               rect_dist(r, oen->target_x, oen->target_y) <
                   (float)(WALL_GAP_CELLS + WALL_LONG_CELLS) * FLUID_CELL_PX;
    }
    const bool rooted = ovel->mass_tier == MASS_TURRET || ovel->mass_tier == MASS_BOSS;
    return rooted && rect_dist(r, otr->x, otr->y) < otr->radius;
}

static bool spot_is_clear(const GameState *g, EntityId self, CellRect r)
{
    if (!rect_in_arena(r) || rect_near_solid(&g->fluid, r)) {
        return false;
    }
    if (g->shrine_count > 0 &&
        rect_dist(r, g->shrines[0].x, g->shrines[0].y) < WALL_SHRINE_CLEAR_PX) {
        return false;
    }
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId other = ecs_entity_at(&g->ecs, i);
        if (other.index != ECS_INVALID_INDEX && other.index != self.index &&
            blocks_rise(g, other, r)) {
            return false;
        }
    }
    return true;
}

/* The broad side always faces the shrine, which is where flow, shots and walkers cross it. */
static bool lies_wide(const GameState *g, float x, float y)
{
    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;
    return fabsf(y - sy) > fabsf(x - sx);
}

static bool find_spot(const GameState *g, EntityId self, float x, float y, CellRect *out,
                      bool *out_wide)
{
    static const float k_rings[6] = {0.0f, 32.0f, 64.0f, 96.0f, 136.0f, 184.0f};
    for (int ring = 0; ring < 6; ++ring) {
        const int steps = ring == 0 ? 1 : 12;
        for (int a = 0; a < steps; ++a) {
            const float ang = (float)a * 6.2831853f / 12.0f;
            const float cx = x + cosf(ang) * k_rings[ring];
            const float cy = y + sinf(ang) * k_rings[ring];
            const bool wide = lies_wide(g, cx, cy);
            const CellRect r = rect_at(cx, cy, wide);
            if (spot_is_clear(g, self, r)) {
                *out = r;
                *out_wide = wide;
                return true;
            }
        }
    }
    return false;
}

/* --- Rising and sinking ------------------------------------------------------------------- */

static void push_out(TransformComp *tr, VelocityComp *vel, CellRect r, float margin)
{
    const float hw = 0.5f * (float)r.w * FLUID_CELL_PX + margin;
    const float hh = 0.5f * (float)r.h * FLUID_CELL_PX + margin;
    const float dx = tr->x - rect_mid_x(r);
    const float dy = tr->y - rect_mid_y(r);
    if (fabsf(dx) >= hw || fabsf(dy) >= hh) {
        return;
    }
    if (hw - fabsf(dx) <= hh - fabsf(dy)) {
        const float side = dx >= 0.0f ? 1.0f : -1.0f;
        tr->x = rect_mid_x(r) + side * hw;
        if (vel != NULL) {
            vel->vx = side * fmaxf(fabsf(vel->vx), 90.0f);
        }
    } else {
        const float side = dy >= 0.0f ? 1.0f : -1.0f;
        tr->y = rect_mid_y(r) + side * hh;
        if (vel != NULL) {
            vel->vy = side * fmaxf(fabsf(vel->vy), 90.0f);
        }
    }
}

static void shove_loose_bodies(GameState *g, EntityId self, CellRect r)
{
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId other = ecs_entity_at(&g->ecs, i);
        if (other.index == ECS_INVALID_INDEX || other.index == self.index) {
            continue;
        }
        TransformComp *otr = game_transform_mut(g, other);
        if (otr == NULL || otr->dissolving) {
            continue;
        }
        const EnemyComp *oen = game_enemy(g, other);
        if (oen != NULL) {
            if (!nurikabe_is_buried(oen) && !iron_diver_is_airborne(oen)) {
                push_out(otr, game_velocity_mut(g, other), r, 12.0f);
            }
        } else if (ecs_has_mask(&g->ecs, other, COMP_INK_ORB)) {
            push_out(otr, game_velocity_mut(g, other), r, 10.0f);
        } else if (ecs_has_mask(&g->ecs, other, COMP_PROJ)) {
            push_out(otr, NULL, r, 6.0f);
        }
    }
}

typedef struct {
    float ink, fire, storm;
} DyePeaks;

static DyePeaks peaks_in(const GameState *g, CellRect r, int32_t skirt)
{
    const uint8_t *solid = fluid_solid_const(&g->fluid);
    const float *ink = fluid_channel_const(&g->fluid, 0);
    const float *fire = fluid_channel_const(&g->fluid, 1);
    const float *storm = fluid_channel_const(&g->fluid, 2);
    DyePeaks out = {0};
    for (int32_t y = r.y - skirt; y < r.y + r.h + skirt; ++y) {
        for (int32_t x = r.x - skirt; x < r.x + r.w + skirt; ++x) {
            if (x < 1 || x > FLUID_W - 2 || y < 1 || y > FLUID_H - 2) {
                continue;
            }
            const int32_t i = y * FLUID_W + x;
            if (solid[i] != 0) {
                continue;
            }
            out.ink = isfinite(ink[i]) ? fmaxf(out.ink, ink[i]) : out.ink;
            out.fire = isfinite(fire[i]) ? fmaxf(out.fire, fire[i]) : out.fire;
            out.storm = isfinite(storm[i]) ? fmaxf(out.storm, storm[i]) : out.storm;
        }
    }
    return out;
}

static CellRect own_rect(const EnemyComp *en)
{
    return rect_at(en->target_x, en->target_y, en->charge_shots != 0);
}

static void go_burrow(const GameState *g, EnemyComp *en, float extra_s)
{
    en->ai_state = WALL_STATE_BURROW;
    en->windup = 0.0f;
    en->fire_cd =
        fmaxf(WALL_BURROW_MIN_S, WALL_BURROW_MAX_S * enemy_endless_attack_cd_mul(g)) + extra_s;
    en->absorbed_ink = 0.0f;
}

static void rise(GameState *g, EntityId id, TransformComp *tr, EnemyComp *en)
{
    const CellRect r = own_rect(en);
    RaisedWall *slot = free_slot(g);
    if (slot == NULL || !spot_is_clear(g, id, r)) {
        go_burrow(g, en, WALL_RETRY_S);
        return;
    }
    const DyePeaks under = peaks_in(g, r, 0);
    shove_loose_bodies(g, id, r);
    fluid_add_radial_impulse(&g->fluid, en->target_x, en->target_y, 9.0f, 26.0f);
    set_rect_solid(g, r, true);
    *slot = (RaisedWall){.owner = id, .cell_x = r.x, .cell_y = r.y, .cells_w = r.w, .cells_h = r.h};
    tr->x = en->target_x;
    tr->y = en->target_y;
    en->ai_state = WALL_STATE_RAISED;
    en->fire_cd = WALL_RAISED_S;
    enemy_finish_attack(en);
    /* enemy_finish_attack clears charge_shots, which holds the orientation here. */
    en->charge_shots = r.w > r.h ? 1 : 0;
    push_wall_event(g, en, WALL_EV_RISE);

    const uint32_t elem = (under.fire > WALL_RISE_FIRE ? DMG_FIRE : 0u) |
                          (under.storm > WALL_RISE_STORM ? DMG_STORM : 0u);
    if (elem != 0u) {
        (void)combat_apply_damage(g, id, WALL_RISE_TRAP_DMG, elem | DMG_REACTION, 0.0f, 0.0f);
    }
}

static void step_burrow(GameState *g, EntityId id, TransformComp *tr, VelocityComp *vel,
                        EnemyComp *en)
{
    float fu = 0.0f;
    float fv = 0.0f;
    float dye[FLUID_MAX_CHANNELS] = {0};
    fluid_sample(&g->fluid, tr->x, tr->y, &fu, &fv, dye);
    const bool inked =
        (en->elite_flags & ELITE_INK_REPEL) == 0u && isfinite(dye[0]) && dye[0] > 0.28f;
    const float slow = inked ? 0.66f : 1.0f;

    /* It comes for the brush, so the player decides where the wall will stand. */
    const float gx = ink_clampf(g->player.cursor_x, 100.0f, (float)INK_SCREEN_W - 100.0f) - tr->x;
    const float gy = ink_clampf(g->player.cursor_y, 130.0f, (float)INK_SCREEN_H - 110.0f) - tr->y;
    const float gd = hypotf(gx, gy);
    const float sp =
        gd > 1e-3f
            ? fminf(WALL_BURROW_SPEED * slow * enemy_endless_move_speed_mul(g), gd * 4.0f) / gd
            : 0.0f;
    vel->vx += (gx * sp - vel->vx) * 5.0f * INK_FIXED_DT;
    vel->vy += (gy * sp - vel->vy) * 5.0f * INK_FIXED_DT;
    const float mx = vel->vx + fu * FLUID_CELL_PX * WALL_BURROW_FLOW;
    const float my = vel->vy + fv * FLUID_CELL_PX * WALL_BURROW_FLOW;
    tr->x = ink_clampf(tr->x + mx * INK_FIXED_DT, 60.0f, (float)INK_SCREEN_W - 60.0f);
    tr->y = ink_clampf(tr->y + my * INK_FIXED_DT, 90.0f, (float)INK_SCREEN_H - 66.0f);
    if (hypotf(vel->vx, vel->vy) > 5.0f) {
        tr->facing = atan2f(vel->vy, vel->vx);
    }
    if (g->ticks % UINT64_C(8) == 0u) {
        fluid_add_radial_impulse(&g->fluid, tr->x, tr->y, 4.0f, 5.0f);
    }

    en->absorbed_ink += INK_FIXED_DT;
    en->fire_cd -= INK_FIXED_DT * slow;
    const bool arrived = en->absorbed_ink >= WALL_BURROW_MIN_S && gd < WALL_BURROW_REACH_PX;
    if (en->fire_cd > 0.0f && !arrived) {
        return;
    }
    CellRect r;
    bool wide = false;
    if (free_slot(g) == NULL || !find_spot(g, id, tr->x, tr->y, &r, &wide)) {
        en->fire_cd = WALL_RETRY_S;
        return;
    }
    en->ai_state = WALL_STATE_TELEGRAPH;
    en->fire_cd = WALL_TELEGRAPH_S;
    en->windup = 0.0f;
    en->target_x = rect_mid_x(r);
    en->target_y = rect_mid_y(r);
    en->charge_shots = wide ? 1 : 0;
    vel->vx = 0.0f;
    vel->vy = 0.0f;
    push_wall_event(g, en, WALL_EV_TELEGRAPH);
}

static void step_telegraph(GameState *g, EntityId id, TransformComp *tr, EnemyComp *en)
{
    tr->x += (en->target_x - tr->x) * 0.18f;
    tr->y += (en->target_y - tr->y) * 0.18f;
    en->fire_cd -= INK_FIXED_DT;
    en->windup = ink_clampf(1.0f - en->fire_cd / WALL_TELEGRAPH_S, 0.0f, 1.0f);
    if (en->fire_cd <= 1e-4f) {
        rise(g, id, tr, en);
    }
}

/* The body cells are solid and hold no dye, so the wall reads the ink, fire and storm that touch
 * its faces instead of the empty centre the shared status pass samples. */
static void soak_faces(GameState *g, EntityId id, const EnemyComp *en)
{
    StatusComp *st = game_status_mut(g, id);
    if (st == NULL) {
        return;
    }
    const DyePeaks face = peaks_in(g, own_rect(en), 1);
    if (face.ink > 0.28f && (en->elite_flags & ELITE_INK_REPEL) == 0u) {
        st->ink_mark_t = g->internal.mods.ink_mark_duration;
    }
    if (face.storm > 0.25f) {
        st->charge_t = 2.0f;
    }
    if (face.fire > 0.42f) {
        /* The shared pass drains burn_acc at half speed on every tick it sees no fire. */
        st->burn_acc += INK_FIXED_DT * 1.5f;
        if (st->burn_acc + 1e-4f >= 0.36f) {
            st->burn_acc = 0.0f;
            (void)combat_apply_damage_f(g, id, g->internal.mods.burn_base_dmg,
                                        DMG_FIRE | DMG_REACTION, 0.0f, 0.0f);
        }
    }
}

static void step_raised(GameState *g, EntityId id, EnemyComp *en)
{
    const StatusComp *st = game_status(g, id);
    soak_faces(g, id, en);
    if (!ecs_is_alive(&g->ecs, id) || (st != NULL && st->stun_t > 0.0f)) {
        return;
    }
    en->fire_cd -= INK_FIXED_DT;
    if (en->fire_cd <= 1e-4f) {
        lower_wall_of(g, id);
        en->ai_state = WALL_STATE_SINK;
        en->fire_cd = WALL_SINK_S;
        push_wall_event(g, en, WALL_EV_SINK);
    }
}

void nurikabe_spawn(GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || en == NULL) {
        return;
    }
    en->phase = (int32_t)(ink_rng_f01(&g->rng) * 6283.0f);
    en->target_x = tr->x;
    en->target_y = tr->y;
    go_burrow(g, en, 0.0f);
}

void nurikabe_step(GameState *g, EntityId id)
{
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    if (tr == NULL || vel == NULL || en == NULL) {
        return;
    }
    switch (en->ai_state) {
    case WALL_STATE_TELEGRAPH:
        step_telegraph(g, id, tr, en);
        break;
    case WALL_STATE_RAISED:
        step_raised(g, id, en);
        break;
    case WALL_STATE_SINK:
        en->fire_cd -= INK_FIXED_DT;
        en->windup = ink_clampf(en->fire_cd / WALL_SINK_S, 0.0f, 1.0f);
        if (en->fire_cd <= 1e-4f) {
            go_burrow(g, en, 0.0f);
        }
        break;
    default:
        step_burrow(g, id, tr, vel, en);
        break;
    }
}

/* --- Being hit ---------------------------------------------------------------------------- */

static bool shot_is_blunted(uint32_t dmg_flags)
{
    return (dmg_flags & DMG_DEFLECTED) != 0u && (dmg_flags & (DMG_FIRE | DMG_STORM)) == 0u;
}

float nurikabe_damage_mul(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky)
{
    (void)g;
    (void)id;
    (void)kx;
    (void)ky;
    return shot_is_blunted(dmg_flags) ? WALL_SHOT_MUL : WALL_WEAK_MUL;
}

void nurikabe_on_damaged(GameState *g, EntityId id, int32_t dealt, uint32_t dmg_flags, float kx,
                         float ky)
{
    (void)dealt;
    const TransformComp *tr = game_transform(g, id);
    const EnemyComp *en = game_enemy(g, id);
    const float k = hypotf(kx, ky);
    if (tr == NULL || en == NULL || !shot_is_blunted(dmg_flags) || k < 1e-3f) {
        return;
    }
    const float ox = -kx / k;
    const float oy = -ky / k;
    const float reach = fabsf(ox) > fabsf(oy) ? half_w_px(en) : half_h_px(en);
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_ENEMY_GUARD,
                                 .x = tr->x + ox * reach,
                                 .y = tr->y + oy * reach,
                                 .x2 = ox,
                                 .y2 = oy,
                                 .value = (int32_t)ENEMY_NURIKABE,
                                 .flags = 0,
                             });
}

void nurikabe_on_death(GameState *g, EntityId id, uint32_t dmg_flags, float kx, float ky)
{
    (void)dmg_flags;
    (void)kx;
    (void)ky;
    const EnemyComp *en = game_enemy(g, id);
    lower_wall_of(g, id);
    if (is_raised(en)) {
        push_wall_event(g, en, WALL_EV_CRUMBLE);
    }
}

float nurikabe_homing_weight(const GameState *g, EntityId id, EntityId proj_id)
{
    (void)g;
    (void)id;
    (void)proj_id;
    /* Homing prefers anything else within twice the distance; a wall that swallowed every returned
     * shot would punish players who never aimed at it. */
    return 4.0f;
}

bool nurikabe_shot_touches(const GameState *g, EntityId id, float x, float y)
{
    const EnemyComp *en = game_enemy(g, id);
    if (!is_raised(en)) {
        return false;
    }
    /* Wider than one tick of travel at the fastest shot speed, because a shot that reaches the
     * solid cells first is removed as a wall hit without dealing damage. */
    return fabsf(x - en->target_x) < half_w_px(en) + WALL_SHOT_MARGIN_PX &&
           fabsf(y - en->target_y) < half_h_px(en) + WALL_SHOT_MARGIN_PX;
}

bool nurikabe_strike_cell(GameState *g, int cell_x, int cell_y, float dmg, float kx, float ky)
{
    if (g == NULL) {
        return false;
    }
    for (int i = 0; i < GAME_MAX_RAISED_WALLS; ++i) {
        const RaisedWall slot = g->internal.raised_walls[i];
        if (slot.cells_w > 0 && cell_x >= slot.cell_x && cell_x < slot.cell_x + slot.cells_w &&
            cell_y >= slot.cell_y && cell_y < slot.cell_y + slot.cells_h) {
            (void)combat_apply_damage_f(g, slot.owner, dmg, DMG_PHYSICAL, kx, ky);
            return true;
        }
    }
    return false;
}
