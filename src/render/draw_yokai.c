#include "core.h"
#include "draw_entities_internal.h"
#include "enemies/enemy_defs.h"
#include "ink_prims.h"
#include "part_rig.h"
#include "render_internal.h"
#include "sprite_rules.h"
#include "vfx_internal.h"
#include "yokai_parts.h"
#include "yokai_pose.h"

#include <math.h>
#include <stddef.h>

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
 * 妖の状態の意味はここだけで解釈する。挙動側の持ち方が変わったら、この節だけを直す */

static float soul_presence(const EnemyComp *en)
{
    return en->ai_state == HITODAMA_EMERGE ? clamp01(en->windup) : 1.0f;
}

/* windup は導火線の燃えた割合。誘爆待ちでは 1 */
static float horoku_fuse(const EnemyComp *en) { return clamp01(en->windup); }
static bool horoku_burning(const EnemyComp *en)
{
    return en->ai_state == HOROKU_LIT || en->ai_state == HOROKU_CHAINED;
}

/* 半径は拾った墨玉の数だけ育つので、腹の張りにだけ個数を使う */
static float tanuki_fat(const EnemyComp *en) { return clamp01((float)en->shot_count / 9.0f); }

/* fire_cd は裏返って回る残り秒数、windup は跳ね返した光。どちらも 1 から 0 */
static float mirror_fog(const EnemyComp *en) { return smooth(0.0f, 0.35f, en->absorbed_ink); }
static float mirror_spin(const EnemyComp *en) { return clamp01(en->fire_cd / 0.7f); }
static float mirror_flash(const EnemyComp *en) { return clamp01(en->windup); }

typedef enum { WALL_BURROWED = 0, WALL_RISING, WALL_STANDING, WALL_SINKING } WallPose;

/* windup は予兆で 0 から 1、沈下で 1 から 0。charge_shots が 0 でなければ横長（9x5 セル） */
static WallPose wall_pose(const EnemyComp *en)
{
    return en->ai_state >= 0 && en->ai_state <= 3 ? (WallPose)en->ai_state : WALL_STANDING;
}
static bool wall_is_wide(const EnemyComp *en) { return en->charge_shots != 0; }
static Vector2 wall_centre(const EnemyComp *en) { return (Vector2){en->target_x, en->target_y}; }

/* ---- 共通の文脈 ---- */

enum { SOUL_SPINE_N = 7 };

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

Aff yokai_body_root(const YokaiCtx *c, float dx, float dy, float lean, float sx, float sy)
{
    const SpriteBoil boil = sprite_boil(c->seed, 56.0f);
    const float shake = c->knock * 2.2f * sinf((float)c->g->ticks * 2.4f);
    const float sq = c->knock * c->knock;
    const float swell = 1.0f + 0.10f * c->gone;
    return aff(c->tr->x + dx + boil.dx + shake, c->tr->y + dy + boil.dy + 4.0f * c->gone,
               lean + boil.rot, c->turn * c->k * sx * (1.0f + 0.13f * sq) * swell,
               c->k * sy * (1.0f - 0.15f * sq) * swell);
}

float yokai_state_age(const YokaiCtx *c)
{
    return c->memo->state_tick == 0u
               ? 60.0f
               : (float)((uint32_t)c->g->ticks - c->memo->state_tick) / (float)INK_TICK_HZ;
}

/* ---- 人魂 ---- */

static int soul_spine(const YokaiCtx *c, Vector2 out[SOUL_SPINE_N], float *width)
{
    const YokaiPartCell *cell = &c->r->yokai.cells[YP_SOUL];
    const float here = soul_presence(c->en);
    const float len = (cell->x1 - cell->x0) * c->k * (0.55f + 0.45f * here);
    const float bend = ink_clampf(wrap_pi(c->memo->heading - c->tr->facing), -1.5f, 1.5f);
    const float step = len / (float)(SOUL_SPINE_N - 1);
    const float fwd = c->tr->facing;
    Vector2 p = {c->tr->x + c->pose.dx + cosf(fwd) * cell->x1 * c->k,
                 c->tr->y + c->pose.dy + sinf(fwd) * cell->x1 * c->k};
    for (int i = 0; i < SOUL_SPINE_N; ++i) {
        out[i] = p;
        const float s = (float)i / (float)(SOUL_SPINE_N - 1);
        const float lash = sinf(c->t * 7.5f - s * 5.2f + c->phase) * 0.50f * s;
        const float a = fwd + bend * s * 1.1f + lash;
        p.x -= cosf(a) * step;
        p.y -= sinf(a) * step;
    }
    const float breathe = 1.0f + 0.07f * sinf(c->t * 5.0f + c->phase * 2.0f);
    *width =
        c->k * breathe * (0.4f + 0.6f * here) * (1.0f + 0.35f * c->hit) * (1.0f - 0.7f * c->gone);
    return SOUL_SPINE_N;
}

static void draw_soul_halo(const YokaiCtx *c, float grow, Color tint)
{
    Vector2 spine[SOUL_SPINE_N];
    float width = 1.0f;
    const int n = soul_spine(c, spine, &width);
    rig_draw_band(c->r, &(RigBand){.id = YP_SOUL,
                                   .halo = true,
                                   .spine = spine,
                                   .n = n,
                                   .width = width * (1.0f + grow / 16.0f),
                                   .tint = tint,
                                   .tail_alpha = 0.45f});
}

static void draw_soul(const YokaiCtx *c)
{
    Vector2 spine[SOUL_SPINE_N];
    float width = 1.0f;
    const int n = soul_spine(c, spine, &width);
    const float a = c->alpha * soul_presence(c->en);
    const Vector2 head = {c->tr->x + c->pose.dx, c->tr->y + c->pose.dy};
    if (c->r->yokai.atlas.id == 0) {
        const Rig plain = {.part = {{.id = YP_SOUL,
                                     .m = aff(head.x, head.y, c->tr->facing, c->k, c->k),
                                     .tint = rig_alpha(a),
                                     .top = 1.0f},
                                    {.id = YP_SOUL_FACE,
                                     .m = aff(head.x, head.y, 0.0f, c->turn, 1.0f),
                                     .tint = rig_alpha(a),
                                     .top = 1.0f}},
                           .n = 2};
        rig_draw_plain(c->r, &plain, c->seed, c->act);
        return;
    }
    rig_draw_band(c->r, &(RigBand){.id = YP_SOUL,
                                   .halo = false,
                                   .spine = spine,
                                   .n = n,
                                   .width = width,
                                   .tint = rig_alpha(a),
                                   .tail_alpha = 0.50f});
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
            rig_alpha(a));
    rig_draw(c->r, &rig, c->seed, c->act);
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
    const bool chained = c->en->ai_state == HOROKU_CHAINED;
    /* 位相を windup の積分にすると、時間の揺らぎやヒットストップでも脈が飛ばない */
    const float turns = chained ? c->t * 11.0f : 4.0f * w + 9.0f * w * w * w;
    return (HorokuMood){.burn = w,
                        .beat = 0.5f - 0.5f * cosf(k_yokai_two_pi * turns),
                        .panic = smooth(0.50f, 0.68f, w)};
}

static Vector2 pose_horoku(const YokaiCtx *c, Rig *rig)
{
    const HorokuMood mood = horoku_mood(c);
    const bool wet = c->en->ai_state == HOROKU_WET;
    const float pace = ink_clampf(c->speed / 90.0f, 0.0f, 1.6f);
    const float rate = 9.0f + 5.0f * pace + 6.0f * mood.panic;
    const float gait = c->t * rate + c->phase;
    const float stride = clamp01(pace) * (wet ? 0.55f : 1.0f);
    const float hop = fabsf(sinf(gait)) * 3.6f * stride;
    const float lean = c->turn * (0.05f + 0.13f * stride);
    const Color tint = rig_alpha(c->alpha);

    rig_add_shadow(rig, c->tr->x, c->tr->y + 21.0f * c->k, (17.0f - hop) * c->k,
                   0.30f * c->alpha * c->ground);
    const Aff root = yokai_body_root(c, 0.0f, (9.0f - hop) * c->k, lean, 1.0f, 1.0f);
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
    if (!wet && mood.burn > 0.3f) {
        const float heat = smooth(0.35f, 0.95f, mood.burn) * (0.55f + 0.45f * mood.beat);
        rig_add(rig, YP_SOFT, aff_mul(head, aff(0.0f, -15.0f, 0.0f, 1.05f, 1.05f)),
                pal_color_alpha(PAL_SHU, 0.55f * heat * c->alpha));
        rig_add(rig, YP_POT_HOT, head, rig_alpha(heat * c->alpha));
    }
    const bool aghast = mood.panic > 0.5f || c->hit > 0.2f;
    const YokaiPartId face = wet ? YP_POT_FACE_OUT : (aghast ? YP_POT_FACE_PANIC : YP_POT_FACE_RUN);
    rig_add(rig, face, head, tint);
    return aff_point(head, 0.0f, -35.0f);
}

static void dress_horoku(const YokaiCtx *c, Vector2 mouth)
{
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
        rig_draw_band(c->r, &(RigBand){.id = YP_FUSE,
                                       .halo = false,
                                       .spine = cord,
                                       .n = 5,
                                       .width = c->k * 0.95f,
                                       .tint = rig_alpha(c->alpha),
                                       .tail_alpha = 1.0f});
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
    if (horoku_burning(c->en)) {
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
    } else if (c->en->ai_state == HOROKU_WET) {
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
    rig_draw(c->r, &rig, c->seed, c->act);
}

/* ---- 宝狸 ---- */

/* 部品ごとに薄めると重なりが透けて見える。消えかけの明滅は、先に敷いた紙の影だけを残して表す */
static bool tanuki_blinks_out(const YokaiCtx *c)
{
    if (c->en->def_id != ENEMY_TANUKI || !tanuki_is_panicking(c->en) || c->gone > 0.0f ||
        c->en->ai_state == TANUKI_VANISH) {
        return false;
    }
    const float left = clamp01((float)c->en->phase / 150.0f);
    const float period = 0.18f + 0.26f * left;
    return fmodf(c->t, period) < 0.075f;
}

static void pose_tanuki(const YokaiCtx *c, Rig *rig)
{
    const int32_t pose = c->en->ai_state;
    const float fat = tanuki_fat(c->en);
    const float w = clamp01(c->en->windup);
    const float panic = tanuki_is_panicking(c->en) ? 1.0f : 0.0f;
    const bool run = pose == TANUKI_DASH;
    const bool dizzy = pose == TANUKI_DIZZY;
    const float ready = pose == TANUKI_SNIFF ? w : 0.0f;
    const float gait = c->t * (run ? 19.0f : 6.0f) + c->phase;
    const float stride = run ? 1.0f : 0.18f;
    const float hop = run ? fabsf(sinf(gait)) * 5.5f : 0.0f;
    const float breath = 0.018f * sinf(c->t * 4.0f + c->phase);
    const float dizzy_sway = dizzy ? sinf(c->t * 5.2f) : 0.0f;
    const float lean = c->turn * (run ? 0.17f : -0.10f * ready) + 0.12f * dizzy_sway;
    const float vanish = pose == TANUKI_VANISH ? w : 0.0f;
    /* 消える前は一度縮んでから跳ね上がる */
    const float pop =
        1.0f - 0.16f * smooth(0.0f, 0.5f, vanish) + 0.30f * smooth(0.6f, 1.0f, vanish);
    const float a = c->alpha * (1.0f - smooth(0.7f, 1.0f, vanish));
    const Color tint = rig_alpha(a);

    rig_add_shadow(rig, c->tr->x, c->tr->y + 21.0f * c->k, (24.0f - hop) * c->k,
                   0.30f * a * c->ground);
    const Aff root = yokai_body_root(c, 0.0f, (4.0f - hop + 3.0f * ready) * c->k, lean,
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
    const float sniff = pose == TANUKI_SNIFF ? sinf(c->t * 3.1f + c->phase) : 0.0f;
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
        for (int i = 0; i < 4; ++i) {
            const float u = fmodf(c->t * 1.9f + (float)i * 0.25f, 1.0f);
            const float dir = (i & 1) ? 1.0f : -1.0f;
            const float out = 21.0f + 15.0f * u;
            const Vector2 at = aff_point(head, 2.0f + dir * out, -20.0f - 9.0f * u + 26.0f * u * u);
            rig_add(rig, YP_DROP, aff(at.x, at.y, dir * c->turn * (0.5f + 0.8f * u), 1.05f, 1.05f),
                    rig_alpha(panic * smooth(0.0f, 0.15f, u) * (1.0f - u * u) * c->alpha));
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
    const float w = clamp01(c->en->windup);
    if (w <= 0.0f && c->memo->pop_tick == 0u) {
        return;
    }
    /* windup は落ち切る 0.24 秒で 0 になる。その先の弾みは抜けた時刻から続ける */
    const float e = w > 0.0f
                        ? (1.0f - w) * 0.24f
                        : (float)((uint32_t)c->g->ticks - c->memo->pop_tick) / (float)INK_TICK_HZ;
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
    const int n = daruma_layers_left(c->en);
    float lift = 0.0f;
    float squash = 0.0f;
    daruma_fall(c, &lift, &squash);
    const float pace = clamp01(c->speed / 60.0f);
    const float step = c->t * (n > 0 ? 5.6f : 10.0f) + c->phase;
    const float waddle = sinf(step) * pace;
    const float hop = fabsf(cosf(step)) * (n > 0 ? 2.0f : 5.0f) * pace;
    const float stunned = c->st != NULL && c->st->stun_t > 0.0f ? 1.0f : 0.0f;
    const Color tint = rig_alpha(c->alpha);
    rig_add_shadow(rig, c->tr->x, c->tr->y + 23.0f * c->k, 27.0f * c->k,
                   0.32f * c->alpha * c->ground);

    const float amp = 0.8f * pace + 4.6f * c->hit + 1.6f * stunned + 9.0f * fabsf(squash);
    const float base_y = 23.0f - hop;
    const Aff root = yokai_body_root(c, 0.0f, base_y * c->k, 0.045f * waddle, 1.0f, 1.0f);
    const float top_sx = 1.0f + 0.9f * squash;
    const float top_sy = 1.0f - squash;
    float y = 0.0f;
    for (int i = 0; i < n; ++i) {
        /* 下の段から順に遅れて揺れるので、積み木が崩れかけて見える */
        const float x = amp * sinf(c->t * 17.0f - (float)i * 1.1f) * (float)i * 0.45f;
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
        rig_draw_brush(r, YP_BRUSH_DRY, line, 2, i == 0 ? 7.0f : 4.2f, PAL_SUMI_DARK, 0.70f * a);
    }
    /* 部品の支点は底にあるので、宙で回すときは厚みの中ほどへ移す */
    Rig rig = {.n = 0};
    const Aff m = aff_mul(aff(at.x, at.y, spin, 1.0f, 1.0f), aff(0.0f, 7.0f, 0.0f, 1.0f, 1.0f));
    rig_add(&rig, daruma_slot_part(slot), m, rig_alpha(a));
    rig_draw_halo(r, &rig, 0.0f, rig_halo_color(act_index, a));
    rig_draw(r, &rig, 77u, act_index);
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
    const Color tint = rig_alpha(c->alpha);
    const float cx = c->tr->x;
    const float cy = c->tr->y + bob;

    rig_add(rig, YP_CLOUD,
            aff(cx - 5.0f + 3.0f * sinf(c->t * 1.3f + c->phase), cy + 28.0f * c->k, 0.0f,
                0.95f * c->k, 0.9f * c->k),
            rig_alpha(0.92f * c->alpha));
    /* 柄は鏡面の反対側。下向きのときも影が右下に落ちるよう上下を返す */
    const float open = spin > 0.0f ? cosf(spin * spin * 3.0f * k_yokai_pi) : 1.0f;
    const float edge = fmaxf(fabsf(open), 0.10f);
    const float flip = dx < 0.0f ? -1.0f : 1.0f;
    const float sway = 0.07f * sinf(c->t * 3.1f + c->phase);
    rig_add(
        rig, YP_MIRROR_HANDLE,
        aff_mul(aff(cx, cy, 0.0f, edge, 1.0f), aff(0.0f, 0.0f, face_a + sway, c->k, c->k * flip)),
        tint);

    const float width = edge * (1.0f + 0.10f * c->hit);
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
    rig_add(rig, YP_MIRROR_FACE, look, rig_alpha(c->alpha * (1.0f - fog)));
    if (fog > 0.01f) {
        rig_add(rig, YP_MIRROR_FOG, disc, rig_alpha(fog * c->alpha));
        rig_add(rig, YP_POT_FACE_OUT, aff_mul(disc, aff(-1.8f, 12.0f, 0.0f, 1.0f, 1.0f)),
                rig_alpha(0.70f * fog * c->alpha));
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
    const Vector2 ctr = wall_centre(c->en);
    const float half_h = wide ? 20.0f : 36.0f;
    const float margin = cell->y1 - half_h;
    const float body_h = 2.0f * half_h;
    const float cut = clamp01(shown);
    /* 沈んだ分は下端を切り落とし、足元の線を地面に留める */
    const float drop = body_h * (1.0f - cut);
    const Aff root = yokai_body_root(c, ctr.x - c->tr->x, ctr.y - c->tr->y + half_h, 0.0f, sx, sy);
    /* 壁は裏返らないので、向きの反転と大きさの倍率を打ち消す */
    const float un = 1.0f / (c->k * c->k);
    const Aff m = aff_mul(root, aff(0.0f, 0.0f, 0.0f, un * c->turn * c->k, un * c->k));
    const Aff placed = aff_mul(m, aff(0.0f, -half_h + drop, 0.0f, 1.0f, 1.0f));
    const float full = cell->y1 - cell->y0;
    const float top = cut >= 1.0f ? 1.0f : (full - margin - drop) / full;
    const Color tint = rig_alpha(c->alpha);
    rig_add(rig, block, placed, tint);
    if (rig->n > 0) {
        rig->part[rig->n - 1].top = top;
    }
    const HealthComp *hp = c->hp;
    const float worn =
        hp != NULL && hp->max_hp > 0 ? 1.0f - (float)hp->hp / (float)hp->max_hp : 0.0f;
    const YokaiPartId crack = wide ? YP_WALL_WIDE_CRACK : YP_WALL_TALL_CRACK;
    if (cut >= 1.0f) {
        /* 半分までは 1 本の割れが濃くなり、そこから裏返した 2 本目が重なる */
        rig_add(rig, crack, placed, rig_alpha(c->alpha * smooth(0.04f, 0.40f, worn)));
        rig_add(rig, crack, aff_mul(placed, aff(0.0f, 0.0f, 0.0f, -1.0f, -1.0f)),
                rig_alpha(c->alpha * smooth(0.50f, 0.85f, worn)));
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
    const Vector2 ctr = wall_centre(c->en);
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

static void pose_wall(const YokaiCtx *c, Rig *rig)
{
    const float w = clamp01(c->en->windup);
    switch (wall_pose(c->en)) {
    case WALL_BURROWED: {
        /* 土の下を進む影。盛り上がりの上に目だけを覗かせる */
        const float x = c->tr->x;
        const float y = c->tr->y;
        const float throb = 1.0f + 0.06f * sinf(c->t * 7.0f + c->phase);
        /* 濃い墨の下を進む間も追えるよう、盛り上がった紙の縁を影より外へ敷く */
        rig_add(rig, YP_SOFT, aff(x, y + 3.0f, 0.0f, 3.9f * throb, 2.1f * throb),
                pal_color_alpha(PAL_GOFUN, 0.80f * c->alpha));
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
                rig_alpha(0.95f * c->alpha));
        break;
    }
    case WALL_RISING: {
        const Vector2 ctr = wall_centre(c->en);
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
        const float age = yokai_state_age(c);
        const float up = c->memo->state_tick == 0u ? 1.0f : smooth(0.0f, 0.11f, age);
        const float spring = c->memo->state_tick == 0u
                                 ? 0.0f
                                 : 0.14f * expf(-age * 11.0f) * cosf(age * 32.0f - 1.2f);
        rig_add_shadow(rig, wall_centre(c->en).x + 4.0f,
                       wall_centre(c->en).y + (wall_is_wide(c->en) ? 21.0f : 37.0f),
                       wall_is_wide(c->en) ? 46.0f : 30.0f, 0.40f * c->alpha * c->ground);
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
    const Vector2 ctr = wall_centre(c->en);
    const float hw = (wall_is_wide(c->en) ? 36.0f : 20.0f) + 3.0f;
    const float hh = (wall_is_wide(c->en) ? 20.0f : 36.0f) + 3.0f;
    const Vector2 corner[4] = {{ctr.x - hw, ctr.y - hh},
                               {ctr.x + hw, ctr.y - hh},
                               {ctr.x + hw, ctr.y + hh},
                               {ctr.x - hw, ctr.y + hh}};
    const float reach = 0.24f + 0.26f * smooth(0.0f, 0.75f, w);
    const float a = (0.60f + 0.40f * w) * c->alpha;
    const Color tint = pal_color_alpha(w > 0.75f ? PAL_SHU_HOT : PAL_SHU, a);
    const float thick = 2.6f + 1.4f * w;
    Rig frame = {.n = 0};
    for (int i = 0; i < 4; ++i) {
        const Vector2 from = corner[i];
        const Vector2 to = corner[(i + 1) % 4];
        const float len = hypotf(to.x - from.x, to.y - from.y);
        const Vector2 u = {(to.x - from.x) / len, (to.y - from.y) / len};
        const int dashes = (int)ceilf(reach * len / 13.0f);
        for (int k = 0; k < dashes; ++k) {
            const float at = 13.0f * (float)k;
            const float end = fminf(at + 9.0f, reach * len);
            rig_add_dash(&frame, (Vector2){from.x + u.x * at, from.y + u.y * at},
                         (Vector2){from.x + u.x * end, from.y + u.y * end}, thick, tint);
            rig_add_dash(&frame, (Vector2){to.x - u.x * at, to.y - u.y * at},
                         (Vector2){to.x - u.x * end, to.y - u.y * end}, thick, tint);
        }
    }
    rig_draw_halo(c->r, &frame, 0.0f, pal_color_alpha(PAL_GOFUN, 0.70f * a));
    rig_draw(c->r, &frame, c->seed, c->act);
}

/* ---- 共通の段取り ---- */

typedef struct {
    float radius; /* 絵を描いたときの当たり判定。0 なら部品で描かない妖 */
    float foot;
} YokaiFrame;

static YokaiFrame yokai_frame(const EnemyComp *en)
{
    static const YokaiFrame k_frame[ENEMY_DEF_COUNT] = {
        [ENEMY_SHADOW_DASHER] = {14.0f, 17.0f}, [ENEMY_IRON_DIVER] = {22.0f, 26.0f},
        [ENEMY_HITODAMA] = {11.0f, 21.0f},      [ENEMY_HOROKU] = {16.0f, 21.0f},
        [ENEMY_TANUKI] = {19.0f, 21.0f},        [ENEMY_DARUMA] = {24.0f, 21.0f},
        [ENEMY_MIRROR] = {21.0f, 21.0f},        [ENEMY_NURIKABE] = {34.0f, 21.0f},
    };
    return en != NULL && en->def_id >= 0 && en->def_id < ENEMY_DEF_COUNT ? k_frame[en->def_id]
                                                                         : (YokaiFrame){0};
}

/* 描く相手。生きている妖と、倒れた瞬間の写し（VfxGhost）の両方を同じ姿で描くための口 */
typedef struct {
    EntityId id;
    const TransformComp *tr;
    const EnemyComp *en;
    const VelocityComp *vel;
    const StatusComp *st;
    const HealthComp *hp;
    const CharAnim *anim;
    YokaiMemo *memo;
} YokaiSubject;

static void step_memo(YokaiMemo *m, const GameState *g, EntityId id, const TransformComp *tr,
                      const EnemyComp *en)
{
    const uint32_t now = (uint32_t)g->ticks;
    const int layers = en->def_id == ENEMY_DARUMA ? daruma_layers_left(en) : 0;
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

/* 宝狸の当たり判定は墨玉で 1.7 倍まで育つ。絵まで同じ比で伸ばすとボスの大きさになる */
static float body_scale(const EnemyComp *en, float ratio)
{
    const float grown = en->def_id == ENEMY_TANUKI ? 1.0f + (ratio - 1.0f) * 0.55f : ratio;
    return ink_clampf(grown, 0.5f, 2.2f);
}

static bool open_subject(RenderState *r, const GameState *g, const YokaiSubject *who, uint32_t seed,
                         int act, float alpha, YokaiCtx *c)
{
    const TransformComp *tr = who->tr;
    const EnemyComp *en = who->en;
    const YokaiFrame frame = yokai_frame(en);
    if (tr == NULL || frame.radius <= 0.0f || !isfinite(tr->x) || !isfinite(tr->y)) {
        return false;
    }
    step_memo(who->memo, g, who->id, tr, en);
    const float radius = isfinite(tr->radius) && tr->radius > 4.0f ? tr->radius : frame.radius;
    const VelocityComp still = {0};
    const VelocityComp *vel = who->vel != NULL ? who->vel : &still;
    *c = (YokaiCtx){.r = r,
                    .g = g,
                    .id = who->id,
                    .tr = tr,
                    .en = en,
                    .st = who->st,
                    .hp = who->hp,
                    .memo = who->memo,
                    .t = (float)(g->ticks % UINT64_C(216000)) / (float)INK_TICK_HZ,
                    .phase = (float)(render_entity_seed(who->id, 5u, 0u) & 0xffffu) *
                             (k_yokai_two_pi / 65536.0f),
                    .k = body_scale(en, radius / frame.radius),
                    .foot = frame.foot,
                    .ground = 1.0f,
                    .hit = who->hp != NULL ? clamp01(who->hp->flash_t / 0.45f) : 0.0f,
                    .gone = tr->dissolving ? clamp01(tr->dissolve_t / 0.6f) : 0.0f,
                    .turn =
                        sprite_turn_sx(who->memo->face, (uint32_t)g->ticks - who->memo->turn_tick),
                    .vx = isfinite(vel->vx) ? vel->vx : 0.0f,
                    .vy = isfinite(vel->vy) ? vel->vy : 0.0f,
                    .seed = seed,
                    .act = act};
    c->pose = sprite_pose_identity();
    const CharAnim *anim = who->anim;
    /* 塗壁は地面と一体で、人魂は湧く動きを挙動側が持つので、共通の出現を重ねない */
    const bool rooted = en->def_id == ENEMY_NURIKABE;
    if (anim != NULL) {
        c->pose = sprite_pose_scale(
            sprite_pose_hit(anim->hit_t, anim->hit_dx, anim->hit_dy, anim->weight),
            anim->hit_amp * (rooted ? 0.35f : 1.0f));
        if (!rooted && en->def_id != ENEMY_HITODAMA) {
            c->pose = sprite_pose_mul(c->pose, sprite_pose_spawn(anim->age, anim->weight));
        }
        if (en->def_id == ENEMY_IRON_DIVER) {
            c->pose = sprite_pose_mul(c->pose, sprite_pose_land(anim->land_t, anim->weight));
        }
        if (!rooted && c->st != NULL && isfinite(c->st->stun_t)) {
            c->pose = sprite_pose_mul(c->pose, sprite_pose_stun(c->st->stun_t, c->t, anim->weight));
        }
        /* 燃えている間は flash_t が点きっぱなしになる。表情は新しい一打の直後だけ変える */
        c->hit = anim->hit_amp * clamp01(1.0f - anim->hit_t / 0.25f);
    } else {
        c->knock = c->hit;
    }
    c->speed = hypotf(c->vx, c->vy);
    const bool one_piece = en->def_id == ENEMY_HITODAMA || en->def_id == ENEMY_NURIKABE;
    c->alpha = clamp01(alpha) * (one_piece ? 1.0f - 0.40f * c->hit * c->hit : 1.0f) *
               powf(1.0f - c->gone, 1.6f) * clamp01(c->pose.alpha);
    return true;
}

static bool open_ctx(RenderState *r, const GameState *g, EntityId id, uint32_t seed, int act,
                     float alpha, YokaiCtx *c)
{
    if (r == NULL || g == NULL || id.index >= ECS_MAX_ENTITIES) {
        return false;
    }
    const YokaiSubject who = {.id = id,
                              .tr = game_transform(g, id),
                              .en = game_enemy(g, id),
                              .vel = game_velocity(g, id),
                              .st = game_status(g, id),
                              .hp = game_health(g, id),
                              .anim = char_anim_get(r, id),
                              .memo = &r->yokai.memo[id.index]};
    return open_subject(r, g, &who, seed, act, alpha, c);
}

static Aff shared_pose(const YokaiCtx *c)
{
    const float x = c->tr->x;
    const float y = c->tr->y + c->foot * c->k;
    return aff_mul(aff(x + c->pose.dx, y + c->pose.dy, c->pose.rot, c->pose.sx, c->pose.sy),
                   aff(-x, -y, 0.0f, 1.0f, 1.0f));
}

static Vector2 pose_rig(const YokaiCtx *c, Rig *rig)
{
    Vector2 mouth = {c->tr->x, c->tr->y};
    switch (c->en->def_id) {
    case ENEMY_SHADOW_DASHER:
        yokai_pose_dasher(c, rig);
        add_stun(rig, c, c->tr->y - 30.0f * c->k, 15.0f);
        break;
    case ENEMY_IRON_DIVER:
        yokai_pose_diver(c, rig);
        add_stun(rig, c, c->tr->y - 46.0f * c->k, 22.0f);
        break;
    case ENEMY_HOROKU:
        mouth = pose_horoku(c, rig);
        add_stun(rig, c, c->tr->y - 40.0f * c->k, 17.0f);
        break;
    case ENEMY_TANUKI:
        pose_tanuki(c, rig);
        if (c->en->ai_state == TANUKI_DIZZY && c->st != NULL && c->st->stun_t <= 0.0f) {
            break;
        }
        add_stun(rig, c, c->tr->y - 46.0f * c->k, 17.0f);
        break;
    case ENEMY_DARUMA:
        pose_daruma(c, rig);
        add_stun(rig, c,
                 c->tr->y - (28.0f + (float)daruma_layers_left(c->en) * DARUMA_STEP_PX) * c->k,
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
    if (!sprite_pose_is_identity(&c->pose)) {
        const Aff shared = shared_pose(c);
        for (int i = 0; i < rig->n; ++i) {
            rig->part[i].m = aff_mul(shared, rig->part[i].m);
        }
        mouth = aff_point(shared, mouth.x, mouth.y);
    }
    return mouth;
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
                rig_draw_halo(r, &rig, grow, rim);
            }
        }
        if (soul) {
            draw_soul_halo(&c, 0.0f, rig_halo_color(act_index, halo_a * soul_presence(c.en)));
        } else {
            rig_draw_halo(r, &rig, 0.0f, rig_halo_color(act_index, halo_a));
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
        rig_draw_brush(c->r, YP_BRUSH_DRY, pts, 3, 4.0f, PAL_SUMI_HEAVY, (1.0f - u) * 0.8f);
    }
}

TransformComp render_yokai_status_body(const GameState *g, EntityId id)
{
    const TransformComp *tr = game_transform(g, id);
    const EnemyComp *en = game_enemy(g, id);
    if (tr == NULL || en == NULL) {
        return (TransformComp){0};
    }
    TransformComp body = *tr;
    switch (en->def_id) {
    case ENEMY_SHADOW_DASHER:
        body.radius *= 1.3f;
        break;
    case ENEMY_IRON_DIVER:
        body.y -= 4.0f + iron_diver_visual_lift_px(en);
        body.radius *= 1.45f; /* 装甲を示す弧の外へ印を逃がす */
        break;
    case ENEMY_HOROKU:
        body.y -= 9.0f;
        body.radius *= 1.75f;
        break;
    case ENEMY_TANUKI:
        body.y -= 8.0f;
        body.radius *= 1.5f;
        break;
    case ENEMY_DARUMA:
        body.y -= 0.5f * DARUMA_STEP_PX * (float)daruma_layers_left(en);
        body.radius += 2.0f + 0.5f * DARUMA_STEP_PX * (float)daruma_layers_left(en);
        break;
    case ENEMY_MIRROR:
        body.radius *= 1.35f;
        break;
    case ENEMY_NURIKABE:
        if (wall_pose(en) != WALL_BURROWED) {
            body.x = wall_centre(en).x;
            body.y = wall_centre(en).y;
        }
        body.radius *= 1.2f;
        break;
    default:
        break;
    }
    return body;
}

static void draw_body(const YokaiCtx *c, const Rig *rig, Vector2 mouth)
{
    if (c->en->def_id == ENEMY_NURIKABE) {
        dress_wall(c);
    } else if (c->en->def_id == ENEMY_SHADOW_DASHER) {
        yokai_draw_dasher_under(c, rig);
    } else if (c->en->def_id == ENEMY_IRON_DIVER) {
        yokai_draw_diver_under(c);
    }
    if (!tanuki_blinks_out(c)) {
        rig_draw(c->r, rig, c->seed, c->act);
    }
    if (c->en->def_id == ENEMY_HOROKU) {
        dress_horoku(c, mouth);
    } else if (c->en->def_id == ENEMY_IRON_DIVER) {
        yokai_draw_diver_over(c);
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
    } else if (r->yokai.atlas.id == 0) {
        /* 精鋭の縁は部品の輪郭で敷くので、絵がないときは筆の輪で代える */
        const TransformComp body = render_yokai_status_body(g, id);
        render_draw_elite_rim(r, &body, c.en, seed);
    }
    if (c.en->def_id == ENEMY_HITODAMA) {
        draw_soul(&c);
        return true;
    }
    Rig rig = {.n = 0};
    const Vector2 mouth = pose_rig(&c, &rig);
    draw_body(&c, &rig, mouth);
    return true;
}

/* 倒れた姿。シミュレーションは討たれたティックで実体を消すので、写しを飛ばしながら墨に染める */
bool render_draw_yokai_ghost(RenderState *r, const GameState *g, const VfxGhost *ghost,
                             int act_index)
{
    static const float k_slide[SPR_WEIGHT_COUNT] = {58.0f, 38.0f, 15.0f, 0.0f};
    static const float k_spin[SPR_WEIGHT_COUNT] = {1.05f, 0.55f, 0.30f, 0.0f};
    if (r == NULL || g == NULL || ghost == NULL || !ghost->active || ghost->life <= 0.0f) {
        return false;
    }
    YokaiMemo memo = {0};
    const float lift = iron_diver_visual_lift_px(&ghost->en);
    EnemyComp en = ghost->en;
    en.def_id = ghost->def_id;
    if (en.def_id == ENEMY_SHADOW_DASHER || en.def_id == ENEMY_IRON_DIVER) {
        en.ai_state = 0; /* 討った後まで突進や着地の予告を残さない */
        en.windup = 0.0f;
    }
    const YokaiSubject who = {.id = {.index = ghost->seed & 0xffu, .gen = 1u},
                              .tr = &ghost->tr,
                              .en = &en,
                              .vel = &ghost->vel,
                              .memo = &memo};
    YokaiCtx c;
    if (!open_subject(r, g, &who, ghost->seed, act_index, 1.0f, &c)) {
        return false;
    }
    const SpriteWeight w = sprite_weight(ghost->def_id);
    const float hold = ghost->pinned ? 0.14f : 0.0f;
    const float u = clamp01((ghost->age - hold) / fmaxf(ghost->life - hold, 0.05f));
    const float go = 1.0f - (1.0f - u) * (1.0f - u) * (1.0f - u);
    const float slide = (ghost->pinned ? 0.35f : 1.0f) * k_slide[w] * go;
    const float arc = w == SPR_WEIGHT_LIGHT ? -16.0f * sinf(k_yokai_pi * u) : 9.0f * go * go;
    c.pose = (SpritePose){.dx = ghost->dx * slide,
                          .dy = ghost->dy * slide + arc - lift * (1.0f - u * u),
                          .rot = (ghost->dx < 0.0f ? -1.0f : 1.0f) * k_spin[w] * go,
                          .sx = 1.0f + 0.12f * go,
                          .sy = 1.0f - 0.18f * go,
                          .alpha = 1.0f};
    c.ground = 0.0f;
    c.hit = 1.0f - u;
    /* 部品ごとに薄めると重なりが透ける。先に全体を墨一色へ染めてから消す */
    const float soak = smooth(0.0f, 0.55f, u);
    const float fade = 1.0f - smooth(0.55f, 1.0f, u);
    if (ghost->def_id == ENEMY_HITODAMA) {
        c.alpha = fade * (1.0f - 0.5f * soak);
        draw_soul(&c);
        return true;
    }
    Rig rig = {.n = 0};
    (void)pose_rig(&c, &rig);
    const Color ink = pal_color(PAL_SUMI_DARK);
    for (int i = 0; i < rig.n; ++i) {
        Color *tint = &rig.part[i].tint;
        tint->r = (unsigned char)((float)tint->r * (1.0f + ((float)ink.r / 255.0f - 1.0f) * soak));
        tint->g = (unsigned char)((float)tint->g * (1.0f + ((float)ink.g / 255.0f - 1.0f) * soak));
        tint->b = (unsigned char)((float)tint->b * (1.0f + ((float)ink.b / 255.0f - 1.0f) * soak));
        tint->a = (unsigned char)((float)tint->a * fade);
    }
    rig_draw_halo(r, &rig, 0.0f, rig_halo_color(act_index, 1.0f - soak));
    rig_draw(r, &rig, ghost->seed, act_index);
    return true;
}
