#include "core.h"
#include "draw_entities_internal.h"
#include "ink_prims.h"
#include "render_internal.h"
#include "rlgl.h"
#include "sprite_rules.h"
#include "yokai_parts.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static const float k_yokai_pi = 3.14159265359f;
static const float k_yokai_two_pi = 6.28318530718f;

static float clamp01(float v) { return isfinite(v) ? ink_clampf(v, 0.0f, 1.0f) : 0.0f; }

static float smooth(float a, float b, float v)
{
    const float u = clamp01((v - a) / (b - a));
    return u * u * (3.0f - 2.0f * u);
}

static float wrap_pi(float a)
{
    const float w = fmodf(a + k_yokai_pi, k_yokai_two_pi);
    return isfinite(w) ? (w < 0.0f ? w + k_yokai_pi : w - k_yokai_pi) : 0.0f;
}

/* ---- シミュレーション状態の読み取り口 ----
 * 妖の状態の意味はここだけで解釈する。挙動側の持ち方が変わったら、この節の 1 行を直せば済む */

/* 人魂: 地面から湧く間は ai_state 2 で、windup が 0 から 1 へ満ちる */
static float soul_presence(const EnemyComp *en)
{
    return en->ai_state == 2 ? clamp01(en->windup) : 1.0f;
}

typedef enum { FUSE_UNLIT = 0, FUSE_LIT, FUSE_WET, FUSE_CHAINED } FuseState;

/* 焙烙小僧: ai_state は 0 火なし・1 点火・2 湿って消えた・3 誘爆待ち。windup は爆発までの 0..1 */
static FuseState horoku_fuse_state(const EnemyComp *en)
{
    if (en->ai_state == 2 || en->ai_state == 3) {
        return (FuseState)en->ai_state;
    }
    return en->ai_state == 1 || en->windup > 0.001f ? FUSE_LIT : FUSE_UNLIT;
}
static float horoku_fuse(const EnemyComp *en) { return clamp01(en->windup); }

typedef enum {
    TANUKI_POSE_IDLE = 0,
    TANUKI_POSE_RUN,
    TANUKI_POSE_DIZZY,
    TANUKI_POSE_VANISH
} TanukiPose;

/* 宝狸: ai_state は 0 嗅ぎ回る・1 走る・2 目回し・3 消える間際。shot_count は拾った墨玉の数、
 * phase は残り寿命のティック。windup は走り出しの溜めと、消えるまでの 0..1 を兼ねる */
static TanukiPose tanuki_pose(const EnemyComp *en)
{
    return en->ai_state >= 0 && en->ai_state <= 3 ? (TanukiPose)en->ai_state : TANUKI_POSE_RUN;
}
static float tanuki_fat(const EnemyComp *en) { return clamp01((float)en->shot_count / 9.0f); }
static float tanuki_panic(const EnemyComp *en) { return smooth(170.0f, 110.0f, (float)en->phase); }

/* 達磨: 残りの段は ai_state 3..0 */
static int daruma_layers(const EnemyComp *en)
{
    return en->ai_state < 0 ? 0 : (en->ai_state > 3 ? 3 : (int)en->ai_state);
}

/* 雲外鏡: absorbed_ink > 0 の間は曇り、fire_cd は裏返って回る残り 0.7 秒、windup は跳ね返しの光。
 * 鏡面は transform.facing を中心に左右 60 度 */
static float mirror_fog(const EnemyComp *en) { return smooth(0.0f, 0.35f, en->absorbed_ink); }
static float mirror_spin(const EnemyComp *en) { return clamp01(en->fire_cd / 0.7f); }
static float mirror_flash(const EnemyComp *en) { return clamp01(en->windup); }

typedef enum { WALL_BURROWED = 0, WALL_RISING, WALL_STANDING, WALL_SINKING } WallPose;

/* 塗壁: ai_state は 0 潜行・1 予兆・2 壁・3 沈下。windup は予兆で 0 から 1、沈下で 1 から 0。
 * 壁の中心は target_x/y、charge_shots が 0 でなければ横長（9x5 セル） */
static WallPose wall_pose(const EnemyComp *en)
{
    return en->ai_state >= 0 && en->ai_state <= 3 ? (WallPose)en->ai_state : WALL_STANDING;
}
static bool wall_is_wide(const EnemyComp *en) { return en->charge_shots != 0; }
static Vector2 wall_centre(const TransformComp *tr, const EnemyComp *en)
{
    const bool placed = isfinite(en->target_x) && isfinite(en->target_y) &&
                        (en->target_x != 0.0f || en->target_y != 0.0f);
    return placed ? (Vector2){en->target_x, en->target_y} : (Vector2){tr->x, tr->y};
}

/* ---- 部品の配置 ---- */

typedef struct {
    float xx, xy, yx, yy, tx, ty;
} Aff;

typedef struct {
    YokaiPartId id;
    Aff m;
    Color tint;
    float top; /* 上端からこの割合だけを見せる。1 なら全体 */
} RigPart;

enum { RIG_CAP = 40, SPINE_N = 7 };

typedef struct {
    RigPart part[RIG_CAP];
    int n;
} Rig;

typedef struct {
    RenderState *r;
    const GameState *g;
    EntityId id;
    const TransformComp *tr;
    const EnemyComp *en;
    const StatusComp *st;
    YokaiMemo *memo;
    float t;
    float phase;
    float k;     /* 当たり判定の大きさに合わせた倍率 */
    float alpha; /* 被弾・墨還りを含む濃さ */
    float hit;   /* 被弾直後 1 → 0 */
    float gone;  /* 墨還り 0 → 1 */
    float turn;  /* 左右の向き。裏返しの途中は 0 をまたぐ */
    float speed;
    float vx, vy;
    uint32_t seed;
    int act;
} YokaiCtx;

static Aff aff(float x, float y, float rot, float sx, float sy)
{
    const float c = cosf(rot);
    const float s = sinf(rot);
    return (Aff){c * sx, s * sx, -s * sy, c * sy, x, y};
}

static Aff aff_mul(Aff a, Aff b)
{
    return (Aff){a.xx * b.xx + a.yx * b.xy,        a.xy * b.xx + a.yy * b.xy,
                 a.xx * b.yx + a.yx * b.yy,        a.xy * b.yx + a.yy * b.yy,
                 a.xx * b.tx + a.yx * b.ty + a.tx, a.xy * b.tx + a.yy * b.ty + a.ty};
}

static Vector2 aff_point(Aff m, float x, float y)
{
    return (Vector2){m.xx * x + m.yx * y + m.tx, m.xy * x + m.yy * y + m.ty};
}

static Color ink_alpha(float a)
{
    Color c = pal_white();
    c.a = (unsigned char)(clamp01(a) * 255.0f + 0.5f);
    return c;
}

static void rig_add(Rig *rig, YokaiPartId id, Aff m, Color tint)
{
    if (rig->n < RIG_CAP && tint.a > 0) {
        rig->part[rig->n++] = (RigPart){.id = id, .m = m, .tint = tint, .top = 1.0f};
    }
}

/* grow は縁取りを四方へ広げる px */
static void emit_part(RenderState *r, const RigPart *p, bool halo, float grow, Color tint)
{
    const YokaiPartCell *cell = &r->yokai.cells[p->id];
    const float w = cell->x1 - cell->x0;
    const float h = cell->y1 - cell->y0;
    const float gx = grow / fmaxf(hypotf(p->m.xx, p->m.xy), 0.05f);
    const float gy = grow / fmaxf(hypotf(p->m.yx, p->m.yy), 0.05f);
    const float shown = clamp01(p->top);
    const Vector2 v[4] = {
        aff_point(p->m, cell->x0 - gx, cell->y0 - gy),
        aff_point(p->m, cell->x0 - gx, cell->y0 + h * shown + gy),
        aff_point(p->m, cell->x0 + w + gx, cell->y0 + h * shown + gy),
        aff_point(p->m, cell->x0 + w + gx, cell->y0 - gy),
    };
    const float iu = 1.0f / (float)YOKAI_ATLAS_W;
    const float iv = 1.0f / (float)YOKAI_ATLAS_H;
    const float u0 = (float)(halo ? cell->hx : cell->tx) * iu;
    const float v0 = (float)(halo ? cell->hy : cell->ty) * iv;
    const float u1 = u0 + (float)(halo ? cell->hw : cell->tw) * iu;
    const float v1 = v0 + (float)(halo ? cell->hh : cell->th) * iv * shown;
    const float u[4] = {u0, u0, u1, u1};
    const float tv[4] = {v0, v1, v1, v0};
    const bool mirrored = p->m.xx * p->m.yy - p->m.xy * p->m.yx < 0.0f;
    rlColor4ub(tint.r, tint.g, tint.b, tint.a);
    for (int i = 0; i < 4; ++i) {
        const int k = mirrored ? 3 - i : i;
        rlTexCoord2f(u[k], tv[k]);
        rlVertex2f(v[k].x, v[k].y);
    }
    r->metrics.prim_verts += 4;
}

static bool atlas_begin(RenderState *r, int quads)
{
    if (r->yokai.atlas.id == 0 || quads <= 0) {
        return false;
    }
    rlCheckRenderBatchLimit(quads * 4);
    rlSetTexture(r->yokai.atlas.id);
    rlBegin(RL_QUADS);
    rlNormal3f(0.0f, 0.0f, 1.0f);
    return true;
}

static void atlas_end(void)
{
    rlEnd();
    rlSetTexture(0);
}

/* アトラスのない環境では、同じ関節に外形だけを筆で描く */
static void draw_rig_plain(RenderState *r, const Rig *rig, uint32_t seed, int act)
{
    Vector2 pts[32];
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < rig->n; ++i) {
            const RigPart *p = &rig->part[i];
            const YokaiPartShape sh = yokai_part_shape(p->id);
            if (sh.pts == NULL || sh.n > 32 || p->top < 0.5f) {
                continue;
            }
            for (int k = 0; k < sh.n; ++k) {
                pts[k] = aff_point(p->m, sh.pts[k].x, sh.pts[k].y);
            }
            const float a = (float)p->tint.a / 255.0f;
            if (pass == 0) {
                if (a > 0.5f) {
                    ink_knockout(r, pts, sh.n, 3.0f, act);
                }
                continue;
            }
            ink_fill_poly(r, pts, sh.n, pal_color_alpha(sh.fill, sh.alpha * a));
            ink_outline_tone(r, pts, sh.n, true, 2.8f, (Vector2){0.6f, 0.8f},
                             (InkTone){.color = PAL_SUMI_SCORCH, .alpha = 0.95f * a},
                             seed + (uint32_t)i * 7u);
        }
    }
    for (int i = 0; i < rig->n; ++i) {
        const RigPart *p = &rig->part[i];
        const float a = (float)p->tint.a / 255.0f;
        float ex = 5.0f;
        float ey = 0.0f;
        PaletteId pal = PAL_SUMI_SCORCH;
        switch (p->id) {
        case YP_SOUL_FACE:
            ex = 2.8f;
            break;
        case YP_POT_FACE_RUN:
        case YP_POT_FACE_PANIC:
        case YP_POT_FACE_OUT:
            ey = -16.0f;
            pal = PAL_GOFUN;
            break;
        case YP_TANUKI_HEAD:
            ey = -11.0f;
            break;
        case YP_DARUMA_HEAD:
            ey = -25.0f;
            ex = 7.0f;
            pal = PAL_GOFUN;
            break;
        case YP_MIRROR_FACE:
            ex = 6.6f;
            break;
        case YP_WALL_EYES:
            ex = 8.4f;
            break;
        default:
            continue;
        }
        render_draw_eye_brush(r, aff_point(p->m, -ex, ey), 3.4f, pal, a);
        render_draw_eye_brush(r, aff_point(p->m, ex, ey), 3.4f, pal, a);
    }
}

static void draw_rig(RenderState *r, const Rig *rig, uint32_t seed, int act)
{
    if (atlas_begin(r, rig->n)) {
        for (int i = 0; i < rig->n; ++i) {
            emit_part(r, &rig->part[i], false, 0.0f, rig->part[i].tint);
        }
        atlas_end();
    } else {
        draw_rig_plain(r, rig, seed, act);
    }
}

static Color halo_color(int act, float a)
{
    Color c = ink_knockout_color(act);
    c.a = (unsigned char)((float)c.a * clamp01(a) + 0.5f);
    return c;
}

static void draw_rig_halo(RenderState *r, const Rig *rig, float grow, Color tint)
{
    if (!atlas_begin(r, rig->n)) {
        return;
    }
    for (int i = 0; i < rig->n; ++i) {
        const RigPart *p = &rig->part[i];
        if (r->yokai.cells[p->id].hw > 0 && p->tint.a > 96) {
            emit_part(r, p, true, grow, tint);
        }
    }
    atlas_end();
}

/* 絵を背骨に沿って曲げる帯。spine は頭（x1 側）から尾（x0 側）へ、half は支点から上下への幅 */
static void draw_strip(RenderState *r, YokaiPartId id, bool halo, const Vector2 *spine, int n,
                       float width, Color tint, float tail_alpha)
{
    if (n < 2 || !atlas_begin(r, n)) {
        return;
    }
    const YokaiPartCell *cell = &r->yokai.cells[id];
    const float iu = 1.0f / (float)YOKAI_ATLAS_W;
    const float iv = 1.0f / (float)YOKAI_ATLAS_H;
    const float u0 = (float)(halo ? cell->hx : cell->tx) * iu;
    const float uw = (float)(halo ? cell->hw : cell->tw) * iu;
    const float v0 = (float)(halo ? cell->hy : cell->ty) * iv;
    const float v1 = v0 + (float)(halo ? cell->hh : cell->th) * iv;
    Vector2 top_prev = {0};
    Vector2 bot_prev = {0};
    float u_prev = 0.0f;
    float a_prev = 1.0f;
    for (int i = 0; i < n; ++i) {
        const Vector2 a = spine[i > 0 ? i - 1 : 0];
        const Vector2 b = spine[i + 1 < n ? i + 1 : n - 1];
        const float dx = a.x - b.x;
        const float dy = a.y - b.y;
        const float len = fmaxf(hypotf(dx, dy), 1e-3f);
        const Vector2 up = {dy / len * width, -dx / len * width};
        const float s = (float)i / (float)(n - 1);
        const Vector2 top = {spine[i].x - up.x * cell->y0, spine[i].y - up.y * cell->y0};
        const Vector2 bot = {spine[i].x - up.x * cell->y1, spine[i].y - up.y * cell->y1};
        const float u = u0 + uw * (1.0f - s);
        const float fade = 1.0f + (tail_alpha - 1.0f) * s;
        if (i > 0) {
            const Vector2 q[4] = {top, bot, bot_prev, top_prev};
            const float qu[4] = {u, u, u_prev, u_prev};
            const float qv[4] = {v0, v1, v1, v0};
            const float qa[4] = {fade, fade, a_prev, a_prev};
            for (int k = 0; k < 4; ++k) {
                rlColor4ub(tint.r, tint.g, tint.b, (unsigned char)((float)tint.a * qa[k]));
                rlTexCoord2f(qu[k], qv[k]);
                rlVertex2f(q[k].x, q[k].y);
            }
            r->metrics.prim_verts += 4;
        }
        top_prev = top;
        bot_prev = bot;
        u_prev = u;
        a_prev = fade;
    }
    atlas_end();
}

static void add_shadow(Rig *rig, float x, float y, float w, float a)
{
    rig_add(rig, YP_SOFT, aff(x, y, 0.0f, w / 15.0f, w * 0.30f / 15.0f),
            pal_color_alpha(PAL_SUMI_HEAVY, a));
}

/* 目を回している印。墨の上でも紙の上でも読めるよう、胡粉の渦に墨の渦を重ねる */
static void add_stun(Rig *rig, const YokaiCtx *c, float y, float half)
{
    if (c->st == NULL || c->st->stun_t <= 0.0f || c->gone > 0.0f) {
        return;
    }
    const float a = clamp01(c->st->stun_t / 0.2f) * c->alpha;
    for (int i = 0; i < 3; ++i) {
        const float o = c->t * 4.2f + (float)i * k_yokai_two_pi / 3.0f;
        const float x = c->tr->x + cosf(o) * half;
        const float yy = y + sinf(o) * half * 0.30f;
        rig_add(rig, YP_SOFT, aff(x, yy, 0.0f, 0.52f, 0.52f),
                pal_color_alpha(PAL_GOFUN, 0.95f * a));
        rig_add(rig, YP_SWIRL, aff(x, yy, c->t * 6.0f, 0.85f, 0.85f),
                pal_color_alpha(PAL_SUMI_SCORCH, a));
    }
}

/* 立ち姿の根元。被弾の潰れと小さなふるえを含む */
static Aff body_root(const YokaiCtx *c, float dx, float dy, float lean, float sx, float sy)
{
    const SpriteBoil boil = sprite_boil(c->seed, 56.0f);
    const float shake = c->hit * 2.2f * sinf((float)c->g->ticks * 2.4f);
    const float sq = c->hit * c->hit;
    const float swell = 1.0f + 0.10f * c->gone;
    return aff(c->tr->x + dx + boil.dx + shake, c->tr->y + dy + boil.dy + 4.0f * c->gone,
               lean + boil.rot, c->turn * c->k * sx * (1.0f + 0.13f * sq) * swell,
               c->k * sy * (1.0f - 0.15f * sq) * swell);
}

/* ---- 人魂 ---- */

static int soul_spine(const YokaiCtx *c, Vector2 out[SPINE_N], float *width)
{
    const YokaiPartCell *cell = &c->r->yokai.cells[YP_SOUL];
    const float here = soul_presence(c->en);
    const float len = (cell->x1 - cell->x0) * c->k * (0.55f + 0.45f * here);
    const float bend = ink_clampf(wrap_pi(c->memo->heading - c->tr->facing), -1.5f, 1.5f);
    const float step = len / (float)(SPINE_N - 1);
    const float fwd = c->tr->facing;
    Vector2 p = {c->tr->x + cosf(fwd) * cell->x1 * c->k, c->tr->y + sinf(fwd) * cell->x1 * c->k};
    for (int i = 0; i < SPINE_N; ++i) {
        out[i] = p;
        const float s = (float)i / (float)(SPINE_N - 1);
        const float lash = sinf(c->t * 7.5f - s * 5.2f + c->phase) * 0.50f * s;
        const float a = fwd + bend * s * 1.1f + lash;
        p.x -= cosf(a) * step;
        p.y -= sinf(a) * step;
    }
    const float breathe = 1.0f + 0.07f * sinf(c->t * 5.0f + c->phase * 2.0f);
    *width =
        c->k * breathe * (0.4f + 0.6f * here) * (1.0f + 0.35f * c->hit) * (1.0f - 0.7f * c->gone);
    return SPINE_N;
}

static void draw_soul_halo(const YokaiCtx *c, float grow, Color tint)
{
    Vector2 spine[SPINE_N];
    float width = 1.0f;
    const int n = soul_spine(c, spine, &width);
    draw_strip(c->r, YP_SOUL, true, spine, n, width * (1.0f + grow / 16.0f), tint, 0.45f);
}

static void draw_soul(const YokaiCtx *c)
{
    Vector2 spine[SPINE_N];
    float width = 1.0f;
    const int n = soul_spine(c, spine, &width);
    const float a = c->alpha * soul_presence(c->en);
    const Vector2 head = {c->tr->x, c->tr->y};
    if (c->r->yokai.atlas.id == 0) {
        const Rig plain = {.part = {{.id = YP_SOUL,
                                     .m = aff(head.x, head.y, c->tr->facing, c->k, c->k),
                                     .tint = ink_alpha(a),
                                     .top = 1.0f},
                                    {.id = YP_SOUL_FACE,
                                     .m = aff(head.x, head.y, 0.0f, c->turn, 1.0f),
                                     .tint = ink_alpha(a),
                                     .top = 1.0f}},
                           .n = 2};
        draw_rig_plain(c->r, &plain, c->seed, c->act);
        return;
    }
    draw_strip(c->r, YP_SOUL, false, spine, n, width, ink_alpha(a), 0.50f);
    Rig rig = {.n = 0};
    const float glow = 0.80f + 0.20f * sinf(c->t * 6.3f + c->phase);
    rig_add(&rig, YP_SOFT, aff(head.x, head.y, 0.0f, 0.95f * c->k, 0.95f * c->k),
            pal_color_alpha(PAL_GOFUN, 0.70f * glow * a));
    const float tilt =
        ink_clampf(sinf(c->tr->facing) * 0.45f, -0.45f, 0.45f) * (c->turn < 0.0f ? -1.0f : 1.0f);
    rig_add(&rig, YP_SOUL_FACE,
            aff(head.x + cosf(c->tr->facing) * 2.4f * c->k,
                head.y + sinf(c->tr->facing) * 1.4f * c->k, tilt, c->turn * c->k,
                c->k * (1.0f - 0.3f * c->hit)),
            ink_alpha(a));
    draw_rig(c->r, &rig, c->seed, c->act);
}

/* ---- 焙烙小僧 ---- */

typedef struct {
    float burn;  /* 0..1 */
    float beat;  /* 脈打ち 0..1。爆発が近いほど速い */
    float panic; /* 0..1 */
} HorokuMood;

static HorokuMood horoku_mood(const YokaiCtx *c)
{
    const float w = horoku_fuse(c->en);
    const bool chained = horoku_fuse_state(c->en) == FUSE_CHAINED;
    /* 位相を windup の積分にすると、時間の揺らぎやヒットストップでも脈が飛ばない */
    const float turns = chained ? c->t * 11.0f : 4.0f * w + 9.0f * w * w * w;
    return (HorokuMood){.burn = w,
                        .beat = 0.5f - 0.5f * cosf(k_yokai_two_pi * turns),
                        .panic = smooth(0.50f, 0.68f, w)};
}

static Vector2 pose_horoku(const YokaiCtx *c, Rig *rig)
{
    const FuseState fuse = horoku_fuse_state(c->en);
    const HorokuMood mood = horoku_mood(c);
    const bool wet = fuse == FUSE_WET;
    const float pace = ink_clampf(c->speed / 90.0f, 0.0f, 1.6f);
    const float rate = 9.0f + 5.0f * pace + 6.0f * mood.panic;
    const float gait = c->t * rate + c->phase;
    const float stride = clamp01(pace) * (wet ? 0.55f : 1.0f);
    const float hop = fabsf(sinf(gait)) * 3.6f * stride;
    const float lean = c->turn * (0.05f + 0.13f * stride);
    const Color tint = ink_alpha(c->alpha);

    add_shadow(rig, c->tr->x, c->tr->y + 21.0f * c->k, (17.0f - hop) * c->k, 0.30f * c->alpha);
    const Aff root = body_root(c, 0.0f, (9.0f - hop) * c->k, lean, 1.0f, 1.0f);
    const float swing = sinf(gait) * 0.95f * stride;
    const float up = 1.9f + 0.45f * sinf(c->t * 21.0f);
    const float arm_a = (0.5f + swing) * (1.0f - mood.panic) - up * mood.panic;
    const float arm_b = (-0.4f - swing) * (1.0f - mood.panic) + up * mood.panic;
    rig_add(rig, YP_POT_ARM, aff_mul(root, aff(4.4f, -9.0f, wet ? -0.15f : arm_a, 0.95f, 0.95f)),
            tint);
    rig_add(rig, YP_POT_LEG, aff_mul(root, aff(2.6f, 1.0f, -swing, 0.98f, 0.98f)), tint);
    rig_add(rig, YP_POT_LEG, aff_mul(root, aff(-3.0f, 1.0f, swing, 1.0f, 1.0f)), tint);
    rig_add(rig, YP_POT_BODY, aff_mul(root, aff(0.0f, 0.0f, 0.0f, 1.0f, 1.0f)), tint);
    rig_add(rig, YP_POT_ARM, aff_mul(root, aff(-5.0f, -9.0f, wet ? 0.15f : arm_b, 1.0f, 1.0f)),
            tint);

    /* 頭は体より半拍遅れて揺れ、火が回るほど膨らむ */
    const float swell = 1.0f + 0.10f * mood.burn + 0.15f * mood.burn * mood.beat;
    const float nod = 0.09f * sinf(gait * 2.0f - 0.9f) * stride + (wet ? 0.16f : 0.0f);
    const Aff head =
        aff_mul(root, aff(0.8f, -9.6f, nod, swell, swell * (1.0f + 0.05f * mood.beat)));
    Color clay = tint;
    if (wet) {
        clay = pal_lerp(PAL_SUMI_CLEAR, PAL_GOFUN, 0.35f, c->alpha);
    }
    rig_add(rig, YP_POT, head, clay);
    if (fuse != FUSE_WET && mood.burn > 0.3f) {
        const float heat = smooth(0.35f, 0.95f, mood.burn) * (0.55f + 0.45f * mood.beat);
        rig_add(rig, YP_SOFT, aff_mul(head, aff(0.0f, -15.0f, 0.0f, 1.05f, 1.05f)),
                pal_color_alpha(PAL_SHU, 0.55f * heat * c->alpha));
        rig_add(rig, YP_POT_HOT, head, ink_alpha(heat * c->alpha));
    }
    const YokaiPartId face =
        wet ? YP_POT_FACE_OUT : (mood.panic > 0.5f ? YP_POT_FACE_PANIC : YP_POT_FACE_RUN);
    rig_add(rig, face, head, tint);
    return aff_point(head, 0.0f, -35.0f);
}

static void dress_horoku(const YokaiCtx *c, Vector2 mouth)
{
    const FuseState fuse = horoku_fuse_state(c->en);
    const HorokuMood mood = horoku_mood(c);
    /* 導火線は走る向きと逆へなびき、燃えた分だけ短くなる */
    const float len = 25.0f * c->k * (1.0f - 0.80f * mood.burn);
    const float drag = -c->turn * (0.35f + 0.40f * clamp01(c->speed / 110.0f));
    const float sway = 0.22f * sinf(c->t * 8.0f + c->phase);
    Vector2 cord[5];
    Vector2 p = mouth;
    for (int i = 0; i < 5; ++i) {
        cord[4 - i] = p;
        const float s = (float)(i + 1) / 5.0f;
        const float a = -1.45f + (drag * 1.9f + sway) * s;
        p.x += cosf(a) * len / 4.0f;
        p.y += sinf(a) * len / 4.0f;
    }
    const Vector2 tip = cord[0];
    Rig rig = {.n = 0};
    if (c->r->yokai.atlas.id != 0) {
        draw_strip(c->r, YP_FUSE, false, cord, 5, c->k * 0.95f, ink_alpha(c->alpha), 1.0f);
    } else {
        ink_stroke(c->r, cord, 5,
                   (BrushProfile){.w_max = 3.0f,
                                  .w_min_ratio = 0.35f,
                                  .entry = 0.1f,
                                  .exit = 0.1f,
                                  .dry = 0.0f,
                                  .seed = c->seed},
                   (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.95f * c->alpha}, 1.0f);
    }
    if (fuse == FUSE_LIT || fuse == FUSE_CHAINED) {
        const uint32_t jitter = render_entity_seed(c->id, 31u, c->g->ticks / 3u);
        const float flick = (float)(jitter & 0xffu) / 255.0f;
        const float size = 0.62f + 0.42f * mood.burn + 0.22f * flick;
        rig_add(&rig, YP_SOFT, aff(tip.x, tip.y, 0.0f, size * 1.25f, size * 1.25f),
                pal_color_alpha(PAL_SHU_HOT, 0.62f * c->alpha));
        rig_add(&rig, YP_SPARK, aff(tip.x, tip.y, flick * 6.0f, size * 1.12f, size * 1.12f),
                pal_color_alpha(PAL_SHU, c->alpha));
        rig_add(&rig, YP_SPARK, aff(tip.x, tip.y, flick * 6.0f + 0.4f, size * 0.72f, size * 0.72f),
                pal_color_alpha(PAL_KIN_HOT, c->alpha));
        if (c->r->yokai.atlas.id == 0) {
            ink_teardrop(c->r, tip, (Vector2){0.0f, -1.0f}, 9.0f, 6.0f,
                         pal_color_alpha(PAL_SHU_HOT, c->alpha));
        }
    } else if (fuse == FUSE_WET) {
        for (int i = 0; i < 3; ++i) {
            const float u = fmodf(c->t * 0.55f + (float)i / 3.0f + c->phase, 1.0f);
            const float s = 0.30f + 0.55f * u;
            rig_add(&rig, YP_PUFF,
                    aff(tip.x + sinf(u * 5.0f + (float)i) * 4.0f - c->turn * 6.0f * u,
                        tip.y - 22.0f * u, u * 1.4f, s, s),
                    pal_color_alpha(PAL_SUMI_LIGHT, 0.75f * (1.0f - u) * c->alpha));
        }
        for (int i = 0; i < 2; ++i) {
            const float u = fmodf(c->t * 0.9f + (float)i * 0.5f, 1.0f);
            rig_add(&rig, YP_DROP,
                    aff(mouth.x + (i == 0 ? -13.0f : 12.0f) * c->k,
                        mouth.y + (16.0f + 22.0f * u * u) * c->k, 0.0f, 0.9f, 0.9f),
                    pal_color_alpha(PAL_SUMI_HEAVY, (1.0f - u) * c->alpha));
        }
    }
    draw_rig(c->r, &rig, c->seed, c->act);
}

/* ---- 宝狸 ---- */

static void pose_tanuki(const YokaiCtx *c, Rig *rig)
{
    const TanukiPose pose = tanuki_pose(c->en);
    const float fat = tanuki_fat(c->en);
    const float w = clamp01(c->en->windup);
    const float panic = tanuki_panic(c->en);
    const bool run = pose == TANUKI_POSE_RUN;
    const bool dizzy = pose == TANUKI_POSE_DIZZY;
    const float ready = pose == TANUKI_POSE_IDLE ? w : 0.0f;
    const float gait = c->t * (run ? 19.0f : 6.0f) + c->phase;
    const float stride = run ? 1.0f : 0.18f;
    const float hop = run ? fabsf(sinf(gait)) * 5.5f : 0.0f;
    const float breath = 0.018f * sinf(c->t * 4.0f + c->phase);
    const float dizzy_sway = dizzy ? sinf(c->t * 5.2f) : 0.0f;
    const float lean = c->turn * (run ? 0.17f : -0.10f * ready) + 0.12f * dizzy_sway;
    const float vanish = pose == TANUKI_POSE_VANISH ? w : 0.0f;
    /* 消える前は一度縮んでから跳ね上がる */
    const float pop =
        1.0f - 0.16f * smooth(0.0f, 0.5f, vanish) + 0.30f * smooth(0.6f, 1.0f, vanish);
    const float blink_rate = 3.0f + 3.0f * panic;
    const float blink = panic > 0.0f || vanish > 0.0f
                            ? 0.5f + 0.5f * cosf(k_yokai_two_pi * blink_rate * c->t)
                            : 1.0f;
    const float a =
        c->alpha * (1.0f - 0.48f * panic * (1.0f - blink)) * (1.0f - smooth(0.7f, 1.0f, vanish));
    const Color tint = ink_alpha(a);

    add_shadow(rig, c->tr->x, c->tr->y + 21.0f * c->k, (24.0f - hop) * c->k, 0.30f * a);
    const Aff root = body_root(c, 0.0f, (4.0f - hop + 3.0f * ready) * c->k, lean,
                               pop * (1.0f + 0.09f * ready + (run ? 0.03f : 0.0f)),
                               pop * (1.0f - 0.13f * ready + breath));
    const float leg = sinf(gait) * 0.85f * stride;
    const float tail =
        0.25f + (run ? 0.20f : 0.0f) + 0.20f * sinf(gait * 0.5f - 0.8f) - 0.35f * dizzy_sway;
    rig_add(rig, YP_TANUKI_TAIL, aff_mul(root, aff(-13.0f - 3.0f * fat, 5.0f, tail, 1.0f, 1.0f)),
            tint);
    rig_add(rig, YP_TANUKI_LEG, aff_mul(root, aff(8.0f, 7.6f, dizzy ? -1.1f : -leg, 1.0f, 1.0f)),
            tint);
    rig_add(rig, YP_TANUKI_LEG, aff_mul(root, aff(-6.4f, 8.0f, dizzy ? -1.3f : leg, 1.05f, 1.05f)),
            tint);
    const float belly_x = 1.0f + 0.20f * fat;
    const float belly_y = (1.0f + 0.10f * fat) * (1.0f + 0.03f * sinf(gait * 2.0f - 1.0f) * stride);
    rig_add(rig, YP_TANUKI_BODY, aff_mul(root, aff(0.0f, 0.0f, 0.0f, belly_x, belly_y)), tint);
    const float jog = run ? 2.4f * sinf(gait * 2.0f - 1.5f) : 0.0f;
    rig_add(rig, YP_BUNDLE,
            aff_mul(root, aff(-15.0f - 3.0f * fat, -14.0f + jog, -0.16f + 0.05f * jog,
                              1.0f + 0.12f * fat, 1.0f + 0.12f * fat)),
            tint);
    const float sniff = pose == TANUKI_POSE_IDLE ? sinf(c->t * 3.1f + c->phase) : 0.0f;
    const float nod = (run ? 0.07f * sinf(gait * 2.0f - 0.7f) : 0.10f * sniff) +
                      0.22f * dizzy_sway + 0.05f * panic * sinf(c->t * 31.0f);
    const Aff head = aff_mul(
        root, aff(8.0f + 1.5f * sniff, -17.5f + 0.5f * jog + 2.0f * ready, nod, 1.0f, 1.0f));
    rig_add(rig, YP_TANUKI_ARM,
            aff_mul(root, aff(6.0f, -13.0f, run ? 1.9f + 0.10f * jog : 1.7f, 1.0f, 1.0f)), tint);
    rig_add(rig, YP_TANUKI_HEAD, head, tint);
    if (dizzy) {
        static const Vector2 eye[2] = {{-1.6f, -10.2f}, {9.0f, -11.6f}};
        for (int i = 0; i < 2; ++i) {
            rig_add(rig, YP_SOFT, aff_mul(head, aff(eye[i].x, eye[i].y, 0.0f, 0.42f, 0.42f)),
                    pal_color_alpha(PAL_GOFUN, a));
            rig_add(rig, YP_SWIRL,
                    aff_mul(head, aff(eye[i].x, eye[i].y, c->t * 8.0f, 0.62f, 0.62f)),
                    pal_color_alpha(PAL_SUMI_SCORCH, a));
        }
    }
    const float flutter = 0.18f * sinf(c->t * 12.0f + c->phase) + (run ? -0.35f : 0.0f);
    rig_add(rig, YP_LEAF, aff_mul(head, aff(-3.0f, -24.0f, -0.45f + flutter, 1.0f, 1.0f)), tint);

    if (panic > 0.05f && c->gone <= 0.0f) {
        for (int i = 0; i < 3; ++i) {
            const float u = fmodf(c->t * 1.7f + (float)i / 3.0f, 1.0f);
            const float dir = i == 1 ? 1.0f : -1.0f;
            const Vector2 at = aff_point(head, 2.0f + dir * (10.0f + 13.0f * u),
                                         -22.0f - 12.0f * u + 20.0f * u * u);
            rig_add(rig, YP_DROP, aff(at.x, at.y, dir * c->turn * 0.7f, 1.25f, 1.25f),
                    ink_alpha(panic * (1.0f - u * u) * c->alpha));
        }
    }
    if (vanish > 0.0f) {
        for (int i = 0; i < 6; ++i) {
            const float o = (float)i * k_yokai_two_pi / 6.0f + 0.4f;
            const float d = (6.0f + 26.0f * smooth(0.35f, 1.0f, vanish)) * c->k;
            const float s = 0.4f + 1.4f * smooth(0.3f, 1.0f, vanish);
            rig_add(rig, YP_PUFF,
                    aff(c->tr->x + cosf(o) * d, c->tr->y + sinf(o) * d * 0.7f - 4.0f, o, s, s),
                    pal_color_alpha(i & 1 ? PAL_SUMI_CLEAR : PAL_GOFUN,
                                    0.9f * smooth(0.15f, 0.5f, vanish) * c->alpha));
        }
    }
}

/* ---- 達磨 ---- */

#define DARUMA_STEP_PX 14.6f

/* 段が抜けた後の落下。落ちて潰れ、小さく弾んで止まる */
static void daruma_fall(const YokaiCtx *c, float *lift, float *squash)
{
    *lift = 0.0f;
    *squash = 0.0f;
    if (c->memo->pop_tick == 0u) {
        return;
    }
    const float e = (float)((uint32_t)c->g->ticks - c->memo->pop_tick) / (float)INK_TICK_HZ;
    const float hang = 0.07f;
    const float land = 0.21f;
    if (e < hang) {
        *lift = DARUMA_STEP_PX;
    } else if (e < land) {
        const float u = (e - hang) / (land - hang);
        *lift = DARUMA_STEP_PX * (1.0f - u * u);
    } else if (e < 0.75f) {
        const float b = e - land;
        const float fade = expf(-b * 8.0f);
        *squash = 0.26f * fade * cosf(b * 26.0f);
        *lift = 5.0f * fade * fabsf(sinf(b * 13.0f));
    }
}

static YokaiPartId daruma_slot_part(int slot)
{
    static const YokaiPartId part[3] = {YP_DARUMA_LAYER_C, YP_DARUMA_LAYER_B, YP_DARUMA_LAYER_A};
    return part[slot < 0 ? 0 : (slot > 2 ? 2 : slot)];
}

static void pose_daruma(const YokaiCtx *c, Rig *rig)
{
    const int n = daruma_layers(c->en);
    float lift = 0.0f;
    float squash = 0.0f;
    daruma_fall(c, &lift, &squash);
    const float pace = clamp01(c->speed / 60.0f);
    const float step = c->t * (n > 0 ? 5.6f : 10.0f) + c->phase;
    const float waddle = sinf(step) * pace;
    const float hop = fabsf(cosf(step)) * (n > 0 ? 2.0f : 5.0f) * pace;
    const float stunned = c->st != NULL && c->st->stun_t > 0.0f ? 1.0f : 0.0f;
    const Color tint = ink_alpha(c->alpha);
    add_shadow(rig, c->tr->x, c->tr->y + 23.0f * c->k, 27.0f * c->k, 0.32f * c->alpha);

    const float amp = 0.8f * pace + 4.6f * c->hit + 1.6f * stunned + 9.0f * fabsf(squash);
    const float base_y = 23.0f - hop;
    const Aff root = body_root(c, 0.0f, base_y * c->k, 0.045f * waddle, 1.0f, 1.0f);
    const float top_sx = 1.0f + 0.9f * squash;
    const float top_sy = 1.0f - squash;
    float y = 0.0f;
    float x = 0.0f;
    for (int i = 0; i < n; ++i) {
        /* 下の段から順に遅れて揺れるので、積み木が崩れかけて見える */
        x = amp * sinf(c->t * 17.0f - (float)i * 1.1f) * (float)i * 0.45f;
        const float tilt = 0.028f * amp * sinf(c->t * 15.0f - (float)i * 1.3f);
        const float raise = i == 0 ? lift : lift * (1.0f + 0.12f * (float)i);
        const float sy = i == 0 ? top_sy : 1.0f - 0.5f * squash;
        const float sx = i == 0 ? top_sx : 1.0f + 0.4f * squash;
        rig_add(rig, daruma_slot_part(n - 1 - i), aff_mul(root, aff(x, y - raise, tilt, sx, sy)),
                tint);
        y -= DARUMA_STEP_PX * sy;
    }
    const float hx = amp * sinf(c->t * 17.0f - (float)n * 1.1f) * (float)n * 0.45f;
    /* 顔だけになると、起き上がり小法師のように大きく揺れる */
    const float roll = n > 0 ? 0.05f * amp * sinf(c->t * 13.0f - (float)n * 1.2f)
                             : 0.24f * waddle + 0.06f * amp * sinf(c->t * 13.0f);
    rig_add(rig, YP_DARUMA_HEAD,
            aff_mul(root, aff(hx, y - lift * (1.0f + 0.12f * (float)n), roll,
                              n > 0 ? 1.0f + 0.4f * squash : top_sx,
                              n > 0 ? 1.0f - 0.5f * squash : top_sy)),
            tint);
}

void render_draw_daruma_layer(RenderState *r, Vector2 at, Vector2 dir, int slot, float spin,
                              int act_index, float alpha)
{
    if (r == NULL || alpha <= 0.0f) {
        return;
    }
    const float a = clamp01(alpha);
    const float dl = hypotf(dir.x, dir.y);
    const Vector2 d = dl > 1e-3f ? (Vector2){dir.x / dl, dir.y / dl} : (Vector2){1.0f, 0.0f};
    for (int i = -1; i <= 1; ++i) {
        const Vector2 n = {-d.y * (float)i * 10.0f, d.x * (float)i * 10.0f};
        const Vector2 line[2] = {{at.x - d.x * 20.0f + n.x, at.y - d.y * 20.0f + n.y},
                                 {at.x - d.x * (i == 0 ? 74.0f : 54.0f) + n.x,
                                  at.y - d.y * (i == 0 ? 74.0f : 54.0f) + n.y}};
        ink_stroke(r, line, 2,
                   (BrushProfile){.w_max = i == 0 ? 6.0f : 3.6f,
                                  .w_min_ratio = 0.2f,
                                  .entry = 0.1f,
                                  .exit = 0.45f,
                                  .dry = 0.6f,
                                  .seed = 77u + (uint32_t)(i + 1)},
                   (InkTone){.color = PAL_SUMI_DARK, .alpha = 0.62f * a}, 1.0f);
    }
    /* 部品の支点は底にあるので、宙で回すときは厚みの中ほどへ移す */
    Rig rig = {.n = 0};
    const Aff m = aff_mul(aff(at.x, at.y, spin, 1.0f, 1.0f), aff(0.0f, 7.0f, 0.0f, 1.0f, 1.0f));
    rig_add(&rig, daruma_slot_part(slot), m, ink_alpha(a));
    draw_rig_halo(r, &rig, 0.0f, halo_color(act_index, a));
    draw_rig(r, &rig, 77u, act_index);
}

/* ---- 雲外鏡 ---- */

static void pose_mirror(const YokaiCtx *c, Rig *rig)
{
    const float fog = mirror_fog(c->en);
    const float spin = mirror_spin(c->en);
    const float flash = mirror_flash(c->en);
    const float face_a = c->tr->facing;
    const float dx = cosf(face_a);
    const float dy = sinf(face_a);
    const float bob = 2.6f * sinf(c->t * 2.3f + c->phase);
    const Color tint = ink_alpha(c->alpha);
    const float cx = c->tr->x;
    const float cy = c->tr->y + bob;

    rig_add(rig, YP_CLOUD,
            aff(cx - 5.0f + 3.0f * sinf(c->t * 1.3f + c->phase), cy + 28.0f * c->k, 0.0f,
                0.95f * c->k, 0.9f * c->k),
            ink_alpha(0.92f * c->alpha));
    /* 柄は鏡面の反対側。下向きのときも影が右下に落ちるよう上下を返す */
    const float flip = dx < 0.0f ? -1.0f : 1.0f;
    const float sway = 0.07f * sinf(c->t * 3.1f + c->phase);
    rig_add(rig, YP_MIRROR_HANDLE, aff(cx, cy, face_a + sway, c->k, c->k * flip), tint);

    const float turn_a = spin * spin * 3.0f * k_yokai_pi;
    const float open = spin > 0.0f ? cosf(turn_a) : 1.0f;
    const float width = fmaxf(fabsf(open), 0.10f) * (1.0f + 0.10f * c->hit);
    const Aff disc = aff(cx, cy, 0.04f * sinf(c->t * 1.7f) + 0.10f * c->hit, c->k * width,
                         c->k * (1.0f - 0.07f * c->hit));
    if (open < 0.0f) {
        /* 縁取りの区画は表と共通なので、紙抜きのために表も下へ敷く */
        rig_add(rig, YP_MIRROR_DISC, disc, tint);
        rig_add(rig, YP_MIRROR_BACK, disc, tint);
        return;
    }
    rig_add(rig, YP_MIRROR_DISC, disc, tint);
    const float blink = fmodf(c->t * 0.31f + c->phase, 1.0f) > 0.965f ? 0.15f : 1.0f;
    const Aff look =
        aff_mul(disc, aff(dx * 3.4f, dy * 2.6f, dx * 0.05f, (dx < 0.0f ? -0.94f : 0.94f),
                          0.96f * blink * (1.0f - 0.35f * c->hit)));
    rig_add(rig, YP_MIRROR_FACE, look, ink_alpha(c->alpha * (1.0f - fog)));
    if (fog > 0.01f) {
        rig_add(rig, YP_MIRROR_FOG, disc, ink_alpha(fog * c->alpha));
        rig_add(rig, YP_POT_FACE_OUT, aff_mul(disc, aff(-1.8f, 12.0f, 0.0f, 1.0f, 1.0f)),
                ink_alpha(0.70f * fog * c->alpha));
    }
    const float guard = (1.0f - fog) * (spin > 0.0f ? 0.0f : 1.0f) * c->alpha;
    if (guard > 0.01f) {
        /* 跳ね返す側の弧。背から射れば通ることを、柄と対にして読ませる */
        const float push = 1.0f + 0.16f * flash;
        const Aff arc = aff(cx, cy, face_a, c->k * push, c->k * push);
        rig_add(rig, YP_CRESCENT, aff_mul(arc, aff(0.9f, 0.9f, 0.0f, 1.0f, 1.0f)),
                pal_color_alpha(PAL_SUMI_DARK, 0.75f * guard));
        rig_add(rig, YP_CRESCENT, arc,
                pal_lerp(PAL_KIN_HOT, PAL_GOFUN, 0.25f + 0.75f * flash, 0.98f * guard));
        const float slide = 0.80f * sinf(c->t * 1.9f + c->phase);
        const Vector2 at = {cx + cosf(face_a + slide) * 32.5f * c->k * push,
                            cy + sinf(face_a + slide) * 32.5f * c->k * push};
        const float g = (0.62f + 0.9f * flash) * (0.85f + 0.15f * sinf(c->t * 9.0f));
        rig_add(rig, YP_SOFT, aff(at.x, at.y, 0.0f, 0.75f * g, 0.75f * g),
                pal_color_alpha(PAL_KIN_HOT, 0.75f * guard));
        rig_add(rig, YP_SPARK, aff(at.x, at.y, 0.3f, 0.72f * g, 0.72f * g),
                pal_color_alpha(PAL_GOFUN, guard));
    }
}

/* ---- 塗壁 ---- */

static void add_wall_block(const YokaiCtx *c, Rig *rig, float shown, float sx, float sy)
{
    const bool wide = wall_is_wide(c->en);
    const YokaiPartId block = wide ? YP_WALL_WIDE : YP_WALL_TALL;
    const YokaiPartCell *cell = &c->r->yokai.cells[block];
    const Vector2 ctr = wall_centre(c->tr, c->en);
    const float half_h = wide ? 20.0f : 36.0f;
    const float margin = cell->y1 - half_h;
    const float body_h = 2.0f * half_h;
    const float cut = clamp01(shown);
    /* 沈んだ分は下端を切り落とし、足元の線を地面に留める */
    const float drop = body_h * (1.0f - cut);
    const Aff root = body_root(c, ctr.x - c->tr->x, ctr.y - c->tr->y + half_h, 0.0f, sx, sy);
    /* 壁は裏返らないので、向きの反転と大きさの倍率を打ち消す */
    const float un = 1.0f / (c->k * c->k);
    const Aff m = aff_mul(root, aff(0.0f, 0.0f, 0.0f, un * c->turn * c->k, un * c->k));
    const Aff placed = aff_mul(m, aff(0.0f, -half_h + drop, 0.0f, 1.0f, 1.0f));
    const float full = cell->y1 - cell->y0;
    const float top = cut >= 1.0f ? 1.0f : (full - margin - drop) / full;
    const Color tint = ink_alpha(c->alpha);
    rig_add(rig, block, placed, tint);
    if (rig->n > 0) {
        rig->part[rig->n - 1].top = top;
    }
    const HealthComp *hp = game_health(c->g, c->id);
    const float worn =
        hp != NULL && hp->max_hp > 0 ? 1.0f - (float)hp->hp / (float)hp->max_hp : 0.0f;
    if (cut >= 1.0f && worn > 0.05f) {
        /* ひびは上から順に走らせ、残り体力の目安にする */
        rig_add(rig, wide ? YP_WALL_WIDE_CRACK : YP_WALL_TALL_CRACK, placed, tint);
        rig->part[rig->n - 1].top = smooth(0.0f, 0.85f, worn) * 0.86f + 0.14f;
    }
    if (cut > 0.55f) {
        const ShrineState *sh = c->g->shrine_count > 0 ? &c->g->shrines[0] : NULL;
        const float lx = sh != NULL ? ink_clampf((sh->x - ctr.x) / 200.0f, -1.0f, 1.0f) : 0.0f;
        const float ly = sh != NULL ? ink_clampf((sh->y - ctr.y) / 200.0f, -1.0f, 1.0f) : 0.0f;
        const bool shut = fmodf(c->t * 0.27f + c->phase, 1.0f) > 0.96f || c->hit > 0.35f;
        rig_add(rig, YP_WALL_EYES,
                aff_mul(placed, aff(lx * 2.4f, (wide ? -3.0f : -12.0f) + ly * 1.6f, 0.0f, 1.0f,
                                    shut ? 0.28f : 1.0f)),
                tint);
    }
}

static void add_wall_dust(const YokaiCtx *c, Rig *rig, float strength)
{
    const Vector2 ctr = wall_centre(c->tr, c->en);
    const float hw = wall_is_wide(c->en) ? 36.0f : 20.0f;
    const float base = ctr.y + (wall_is_wide(c->en) ? 20.0f : 36.0f);
    for (int i = 0; i < 6; ++i) {
        const float s = (float)i / 5.0f * 2.0f - 1.0f;
        const float u = fmodf(c->t * 2.1f + (float)i * 0.37f, 1.0f);
        const float size = (0.45f + 0.65f * u) * (0.6f + 0.6f * strength);
        rig_add(rig, YP_PUFF,
                aff(ctr.x + s * (hw + 7.0f + 9.0f * u), base - 5.0f * u, u + (float)i, size,
                    size * 0.8f),
                pal_color_alpha(i & 1 ? PAL_SUMI_LIGHT : PAL_SUMI_CLEAR,
                                0.80f * strength * (1.0f - u) * c->alpha));
    }
}

static float wall_state_age(const YokaiCtx *c)
{
    return (float)((uint32_t)c->g->ticks - c->memo->state_tick) / (float)INK_TICK_HZ;
}

static void pose_wall(const YokaiCtx *c, Rig *rig)
{
    const float w = clamp01(c->en->windup);
    switch (wall_pose(c->en)) {
    case WALL_BURROWED: {
        /* 土の下を進む影。盛り上がりの上に目だけを覗かせる */
        const float x = c->tr->x;
        const float y = c->tr->y;
        const float throb = 1.0f + 0.06f * sinf(c->t * 7.0f + c->phase);
        rig_add(rig, YP_SOFT, aff(x, y + 4.0f, 0.0f, 3.1f * throb, 1.45f * throb),
                pal_color_alpha(PAL_SUMI_DARK, 0.62f * c->alpha));
        rig_add(rig, YP_SOFT, aff(x, y + 2.0f, 0.0f, 2.0f * throb, 0.90f * throb),
                pal_color_alpha(PAL_SUMI_SCORCH, 0.80f * c->alpha));
        for (int i = 0; i < 4; ++i) {
            const float u = fmodf(c->t * 1.3f + (float)i * 0.25f, 1.0f);
            const float back = 14.0f + 30.0f * u;
            const float side = (i & 1) ? 7.0f : -7.0f;
            const float fx = cosf(c->tr->facing);
            const float fy = sinf(c->tr->facing);
            rig_add(rig, YP_PUFF,
                    aff(x - fx * back - fy * side, y - fy * back * 0.8f + fx * side + 6.0f,
                        u * 2.0f, 0.5f + 0.4f * u, 0.35f + 0.3f * u),
                    pal_color_alpha(PAL_SUMI_LIGHT, 0.55f * (1.0f - u) * c->alpha));
        }
        const bool shut = fmodf(c->t * 0.45f + c->phase, 1.0f) > 0.90f;
        rig_add(rig, YP_WALL_EYES,
                aff(x + 3.0f * cosf(c->tr->facing), y - 1.0f + 2.0f * sinf(c->tr->facing), 0.0f,
                    0.86f, shut ? 0.18f : 0.74f),
                ink_alpha(0.95f * c->alpha));
        break;
    }
    case WALL_RISING: {
        const Vector2 ctr = wall_centre(c->tr, c->en);
        const float hw = wall_is_wide(c->en) ? 36.0f : 20.0f;
        const float hh = wall_is_wide(c->en) ? 20.0f : 36.0f;
        rig_add(rig, YP_SOFT, aff(ctr.x, ctr.y, 0.0f, hw / 11.0f, hh / 11.0f),
                pal_color_alpha(PAL_SUMI_DARK, (0.25f + 0.40f * w) * c->alpha));
        add_wall_dust(c, rig, 0.35f + 0.65f * w);
        const float peek = 0.10f + 0.16f * w * w + 0.02f * sinf(c->t * 40.0f) * w;
        add_wall_block(c, rig, peek, 1.0f, 1.0f);
        break;
    }
    case WALL_STANDING: {
        const float age = wall_state_age(c);
        const float up = c->memo->state_tick == 0u ? 1.0f : smooth(0.0f, 0.11f, age);
        const float spring = c->memo->state_tick == 0u
                                 ? 0.0f
                                 : 0.14f * expf(-age * 11.0f) * cosf(age * 32.0f - 1.2f);
        add_shadow(rig, wall_centre(c->tr, c->en).x + 4.0f,
                   wall_centre(c->tr, c->en).y + (wall_is_wide(c->en) ? 21.0f : 37.0f),
                   wall_is_wide(c->en) ? 46.0f : 30.0f, 0.40f * c->alpha);
        add_wall_block(c, rig, 0.3f + 0.7f * up, 1.0f - spring * 0.6f, 1.0f + spring);
        if (c->memo->state_tick != 0u && age < 0.45f) {
            add_wall_dust(c, rig, 1.0f - age / 0.45f);
        }
        break;
    }
    case WALL_SINKING:
    default:
        add_wall_block(c, rig, w, 1.0f, 1.0f);
        add_wall_dust(c, rig, 0.8f);
        break;
    }
}

/* 予兆: 実際に固まる範囲を、警告の破線で四辺から閉じていく */
static void dress_wall(const YokaiCtx *c)
{
    if (wall_pose(c->en) != WALL_RISING || c->gone > 0.0f) {
        return;
    }
    const float w = clamp01(c->en->windup);
    const Vector2 ctr = wall_centre(c->tr, c->en);
    const float hw = (wall_is_wide(c->en) ? 36.0f : 20.0f) + 3.0f;
    const float hh = (wall_is_wide(c->en) ? 20.0f : 36.0f) + 3.0f;
    const Vector2 corner[4] = {{ctr.x - hw, ctr.y - hh},
                               {ctr.x + hw, ctr.y - hh},
                               {ctr.x + hw, ctr.y + hh},
                               {ctr.x - hw, ctr.y + hh}};
    const float reach = 0.24f + 0.26f * smooth(0.0f, 0.75f, w);
    const InkTone tone = {.color = w > 0.75f ? PAL_SHU_HOT : PAL_SHU,
                          .alpha = (0.55f + 0.40f * w) * c->alpha};
    for (int i = 0; i < 4; ++i) {
        const Vector2 a = corner[i];
        const Vector2 b = corner[(i + 1) % 4];
        const Vector2 p = {a.x + (b.x - a.x) * reach, a.y + (b.y - a.y) * reach};
        const Vector2 q = {b.x + (a.x - b.x) * reach, b.y + (a.y - b.y) * reach};
        ink_dashed_stroke(c->r, a, p, 9.0f, 5.0f, 2.2f + 1.6f * w, tone,
                          c->seed + (uint32_t)i * 41u);
        ink_dashed_stroke(c->r, b, q, 9.0f, 5.0f, 2.2f + 1.6f * w, tone,
                          c->seed + 20u + (uint32_t)i * 41u);
    }
}

/* ---- 共通の段取り ---- */

static bool is_overhaul_yokai(const EnemyComp *en)
{
    return en != NULL && en->def_id >= ENEMY_HITODAMA && en->def_id <= ENEMY_NURIKABE;
}

static void step_memo(YokaiMemo *m, const GameState *g, EntityId id, const TransformComp *tr,
                      const EnemyComp *en)
{
    const uint32_t now = (uint32_t)g->ticks;
    const int layers = en->def_id == ENEMY_DARUMA ? daruma_layers(en) : 0;
    const float want = isfinite(tr->facing) ? tr->facing : 0.0f;
    if (m->gen != id.gen || m->face == 0 || g->ticks < m->tick) {
        *m = (YokaiMemo){.gen = id.gen,
                         .tick = g->ticks,
                         .face = sprite_face_update(0, cosf(want)),
                         .turn_tick = now - 64u,
                         .heading = want,
                         .layers = layers,
                         .state = en->ai_state};
        return;
    }
    const int8_t face = sprite_face_update(m->face, cosf(want));
    if (face != m->face) {
        m->face = face;
        m->turn_tick = now;
    }
    if (layers < m->layers) {
        m->pop_tick = now;
    }
    m->layers = layers;
    if (en->ai_state != m->state) {
        m->state = en->ai_state;
        m->state_tick = now;
    }
    const uint64_t dt = g->ticks - m->tick;
    const float gain = 1.0f - expf(-4.5f * (float)(dt > 30u ? 30u : dt) * INK_FIXED_DT);
    m->heading = wrap_pi(m->heading + wrap_pi(want - m->heading) * gain);
    m->tick = g->ticks;
}

static bool open_ctx(RenderState *r, const GameState *g, EntityId id, uint32_t seed, int act,
                     float alpha, YokaiCtx *c)
{
    static const float k_nominal[6] = {11.0f, 16.0f, 19.0f, 24.0f, 21.0f, 34.0f};
    if (r == NULL || g == NULL || id.index >= ECS_MAX_ENTITIES) {
        return false;
    }
    const TransformComp *tr = game_transform(g, id);
    const EnemyComp *en = game_enemy(g, id);
    if (tr == NULL || !is_overhaul_yokai(en) || !isfinite(tr->x) || !isfinite(tr->y)) {
        return false;
    }
    const HealthComp *hp = game_health(g, id);
    const VelocityComp *vel = game_velocity(g, id);
    YokaiMemo *memo = &r->yokai.memo[id.index];
    step_memo(memo, g, id, tr, en);
    const float radius = isfinite(tr->radius) && tr->radius > 4.0f
                             ? tr->radius
                             : k_nominal[en->def_id - ENEMY_HITODAMA];
    *c = (YokaiCtx){.r = r,
                    .g = g,
                    .id = id,
                    .tr = tr,
                    .en = en,
                    .st = game_status(g, id),
                    .memo = memo,
                    .t = (float)(g->ticks % UINT64_C(216000)) / (float)INK_TICK_HZ,
                    .phase = (float)(render_entity_seed(id, 5u, 0u) & 0xffffu) *
                             (k_yokai_two_pi / 65536.0f),
                    .k = ink_clampf(radius / k_nominal[en->def_id - ENEMY_HITODAMA], 0.5f, 2.2f),
                    .hit = hp != NULL ? clamp01(hp->flash_t / 0.45f) : 0.0f,
                    .gone = tr->dissolving ? clamp01(tr->dissolve_t / 0.6f) : 0.0f,
                    .turn = sprite_turn_sx(memo->face, (uint32_t)g->ticks - memo->turn_tick),
                    .vx = vel != NULL && isfinite(vel->vx) ? vel->vx : 0.0f,
                    .vy = vel != NULL && isfinite(vel->vy) ? vel->vy : 0.0f,
                    .seed = seed,
                    .act = act};
    c->speed = hypotf(c->vx, c->vy);
    c->alpha = clamp01(alpha) * (1.0f - 0.40f * c->hit * c->hit) * powf(1.0f - c->gone, 1.6f);
    return true;
}

static Vector2 pose_rig(const YokaiCtx *c, Rig *rig)
{
    Vector2 mouth = {c->tr->x, c->tr->y};
    switch (c->en->def_id) {
    case ENEMY_HOROKU:
        mouth = pose_horoku(c, rig);
        add_stun(rig, c, c->tr->y - 40.0f * c->k, 17.0f);
        break;
    case ENEMY_TANUKI:
        pose_tanuki(c, rig);
        if (tanuki_pose(c->en) == TANUKI_POSE_DIZZY && c->st != NULL && c->st->stun_t <= 0.0f) {
            break;
        }
        add_stun(rig, c, c->tr->y - 46.0f * c->k, 17.0f);
        break;
    case ENEMY_DARUMA:
        pose_daruma(c, rig);
        add_stun(rig, c, c->tr->y - (28.0f + (float)daruma_layers(c->en) * DARUMA_STEP_PX) * c->k,
                 19.0f);
        break;
    case ENEMY_MIRROR:
        pose_mirror(c, rig);
        add_stun(rig, c, c->tr->y - 32.0f * c->k, 18.0f);
        break;
    case ENEMY_NURIKABE:
        pose_wall(c, rig);
        break;
    default:
        break;
    }
    return mouth;
}

void render_yokai_init(RenderState *r, const RenderOptions *opt)
{
    if (r == NULL) {
        return;
    }
    YokaiBank *bank = &r->yokai;
    memset(bank, 0, sizeof *bank);
    const double t0 = GetTime();
    if (!yokai_parts_layout(bank->cells)) {
        TraceLog(LOG_WARNING, "INKSTORM: yokai atlas layout overflow; drawing plain strokes");
        return;
    }
    if (opt != NULL && (opt->fault_mask & RENDER_FAULT_SPRITES) != 0u) {
        return;
    }
    unsigned char *px = calloc(1, (size_t)YOKAI_ATLAS_W * YOKAI_ATLAS_H * 4u);
    if (px != NULL && yokai_parts_paint(bank->cells, px)) {
        const Image img = {.data = px,
                           .width = YOKAI_ATLAS_W,
                           .height = YOKAI_ATLAS_H,
                           .mipmaps = 1,
                           .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        bank->atlas = LoadTextureFromImage(img);
    }
    free(px);
    if (bank->atlas.id == 0) {
        TraceLog(LOG_WARNING, "INKSTORM: yokai atlas unavailable; drawing plain strokes");
        return;
    }
    GenTextureMipmaps(&bank->atlas);
    SetTextureFilter(bank->atlas, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(bank->atlas, TEXTURE_WRAP_CLAMP);
    bank->paint_ms = (GetTime() - t0) * 1000.0;
    TraceLog(LOG_INFO, "INKSTORM: yokai parts %d painted (%.1f ms)", (int)YP_COUNT, bank->paint_ms);
}

void render_yokai_close(RenderState *r)
{
    if (r == NULL) {
        return;
    }
    if (r->yokai.atlas.id != 0) {
        UnloadTexture(r->yokai.atlas);
    }
    memset(&r->yokai, 0, sizeof r->yokai);
}

/* 隣の妖の縁取りが体に食い込まないよう、全員の縁を体より先に敷く */
void render_draw_yokai_halos(RenderState *r, const GameState *g, int act_index)
{
    if (r == NULL || g == NULL || r->yokai.atlas.id == 0) {
        return;
    }
    for (uint32_t i = 0; i < g->ecs.high_water; ++i) {
        if (!g->ecs.alive[i]) {
            continue;
        }
        const EntityId id = {.index = i, .gen = g->ecs.gen[i]};
        YokaiCtx c;
        if (!open_ctx(r, g, id, render_entity_seed(id, 3u, g->ticks / 6u), act_index, 1.0f, &c)) {
            continue;
        }
        Rig rig = {.n = 0};
        (void)pose_rig(&c, &rig);
        PaletteId pals[4];
        const int rims = c.gone > 0.0f ? 0 : render_elite_palettes(c.en, pals);
        const float halo_a = powf(1.0f - c.gone, 0.7f);
        const bool soul = c.en->def_id == ENEMY_HITODAMA;
        for (int k = rims - 1; k >= 0; --k) {
            const Color rim = pal_color_alpha(pals[k], 0.94f);
            const float grow = 4.0f + 2.0f * (float)k;
            if (soul) {
                draw_soul_halo(&c, grow, rim);
            } else {
                draw_rig_halo(r, &rig, grow, rim);
            }
        }
        if (soul) {
            draw_soul_halo(&c, 0.0f, halo_color(act_index, halo_a * soul_presence(c.en)));
        } else {
            draw_rig_halo(r, &rig, 0.0f, halo_color(act_index, halo_a));
        }
    }
}

static void draw_return_to_ink(const YokaiCtx *c)
{
    const float u = c->gone;
    const float rad = c->tr->radius * (1.0f + 0.55f * u);
    ink_wash(c->r, (Vector2){c->tr->x, c->tr->y}, rad, rad * 0.86f, u * 0.6f,
             (InkTone){.color = PAL_SUMI_HEAVY, .alpha = (1.0f - u) * 0.72f},
             c->en->def_id == ENEMY_HITODAMA ? 1 : 2, c->seed);
    const int wisps = c->en->def_id == ENEMY_HITODAMA ? 1 : 3;
    const uint32_t h = render_entity_seed(c->id, 7u, 0u);
    for (int k = 0; k < wisps; ++k) {
        const float ang = wisps == 1 ? -1.5f
                                     : (float)((h >> (k * 8)) & 0xffu) * (k_yokai_two_pi / 256.0f) +
                                           (float)k * (k_yokai_two_pi / 3.0f);
        const Vector2 d = {cosf(ang), sinf(ang)};
        const float r0 = c->tr->radius * 0.8f;
        const float r1 = c->tr->radius * 0.7f;
        const Vector2 pts[3] = {
            {c->tr->x + d.x * r0, c->tr->y + d.y * r0},
            {c->tr->x + d.x * (r0 + r1) - d.y * r1 * 0.36f,
             c->tr->y + d.y * (r0 + r1) + d.x * r1 * 0.36f},
            {c->tr->x + d.x * (r0 + 2.0f * r1), c->tr->y + d.y * (r0 + 2.0f * r1)},
        };
        ink_stroke(c->r, pts, 3,
                   (BrushProfile){.w_max = 3.2f,
                                  .w_min_ratio = 0.2f,
                                  .entry = 0.1f,
                                  .exit = 0.5f,
                                  .dry = 0.5f,
                                  .seed = c->seed + 300u + (uint32_t)k},
                   (InkTone){.color = PAL_SUMI_HEAVY, .alpha = (1.0f - u) * 0.8f}, u);
    }
}

bool render_draw_yokai(RenderState *r, const GameState *g, EntityId id, uint32_t seed,
                       int act_index, float alpha)
{
    YokaiCtx c;
    if (!open_ctx(r, g, id, seed, act_index, alpha, &c)) {
        return false;
    }
    if (c.tr->dissolving) {
        draw_return_to_ink(&c);
    }
    if (c.en->def_id == ENEMY_HITODAMA) {
        draw_soul(&c);
        return true;
    }
    Rig rig = {.n = 0};
    const Vector2 mouth = pose_rig(&c, &rig);
    if (c.en->def_id == ENEMY_NURIKABE) {
        dress_wall(&c);
    }
    draw_rig(r, &rig, seed, act_index);
    if (c.en->def_id == ENEMY_HOROKU) {
        dress_horoku(&c, mouth);
    }
    return true;
}
