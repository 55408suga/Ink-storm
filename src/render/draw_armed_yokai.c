#include "core.h"
#include "enemies/enemy_defs.h"
#include "part_rig.h"
#include "yokai_parts.h"
#include "yokai_pose.h"

#include <math.h>

/* 影走りと鉄鬼。どちらも構えと着地点が読めないと避けようがないので、予告は体の姿勢と
 * 地面の印の両方に出す */

static const float k_armed_pi = 3.14159265359f;
static const float k_armed_two_pi = 6.28318530718f;

static float clamp01(float v) { return isfinite(v) ? ink_clampf(v, 0.0f, 1.0f) : 0.0f; }

static float smooth(float a, float b, float v)
{
    const float u = clamp01((v - a) / (b - a));
    return u * u * (3.0f - 2.0f * u);
}

static float mix(float a, float b, float u) { return a + (b - a) * u; }

/* ---- 影走り ---- */

typedef enum { DASHER_WEAVE = 0, DASHER_COIL, DASHER_DASH } DasherState;

#define DASHER_REACH_PX 20.3f

static bool dasher_is(const YokaiCtx *c, DasherState s) { return c->en->ai_state == (int32_t)s; }

static float dasher_coil(const YokaiCtx *c)
{
    return dasher_is(c, DASHER_COIL) ? clamp01(c->en->windup) : 0.0f;
}

/* 突進の終わり際だけ 1 から 0 */
static float dasher_settle(const YokaiCtx *c)
{
    return dasher_is(c, DASHER_WEAVE) ? 1.0f - smooth(0.0f, 0.18f, yokai_state_age(c)) : 0.0f;
}

static Vector2 dasher_dir(const YokaiCtx *c)
{
    if (dasher_is(c, DASHER_WEAVE) && c->speed >= 20.0f) {
        return (Vector2){c->vx / c->speed, c->vy / c->speed};
    }
    return (Vector2){cosf(c->tr->facing), sinf(c->tr->facing)};
}

/* 左を向く体は左右を裏返して描くので、傾きは裏返した後の残りの角度になる */
static float dasher_tilt(const YokaiCtx *c)
{
    const float a = c->turn < 0.0f ? c->tr->facing - k_armed_pi : c->tr->facing;
    return atan2f(sinf(a), cosf(a));
}

void yokai_pose_dasher(const YokaiCtx *c, Rig *rig)
{
    const bool dash = dasher_is(c, DASHER_DASH);
    const float coil = dasher_coil(c);
    const float settle = dasher_settle(c);
    const float prone = dash ? 1.0f : fmaxf(smooth(0.0f, 0.45f, coil), settle);
    const Vector2 dir = dasher_dir(c);
    const float pace = ink_clampf(c->speed / 165.0f, 0.0f, 1.0f) * (1.0f - prone);
    const float gait = c->t * 17.0f + c->phase;
    const float hop = fabsf(sinf(gait)) * 3.4f * pace;
    const float lean = 0.10f * c->turn + 0.26f * ink_clampf(c->vx / 165.0f, -1.0f, 1.0f);
    const float back = coil * DASHER_REACH_PX * 0.26f * c->k;
    const float shiver = coil > 0.55f ? 0.9f * sinf((float)c->g->ticks * 2.7f) * coil : 0.0f;
    const float along = dash ? 1.20f : 1.0f - 0.18f * coil;
    const float girth = dash ? 0.86f : 1.0f + 0.12f * coil;
    const Color tint = rig_alpha(c->alpha);
    const Color far = pal_lerp(PAL_GOFUN, PAL_SUMI_CLEAR, 0.45f, c->alpha);

    rig_add_shadow(rig, c->tr->x, c->tr->y + 18.0f * c->k, (17.0f - hop) * c->k,
                   0.30f * c->alpha * c->ground);
    const Aff root = yokai_body_root(c, -dir.x * back - dir.y * shiver,
                                     -dir.y * back + dir.x * shiver + (1.0f - hop) * c->k,
                                     mix(lean, dasher_tilt(c), prone), along, girth);

    /* 走りは後ろ手、構えで後ろ上へ引き絞り、突進で頭上を越えて前へ突き出す */
    const float thrust = smooth(0.0f, 0.07f, yokai_state_age(c));
    const float run_arm = 2.62f + 0.16f * sinf(gait);
    const float draw_arm = mix(run_arm, 3.72f, smooth(0.0f, 0.6f, coil));
    const float arm =
        dash ? mix(3.72f, k_armed_two_pi, thrust) : draw_arm - settle * (run_arm - 0.2f);
    const float swing = sinf(gait) * 1.05f * pace;
    const float kick = 1.18f + 0.16f * sinf(c->t * 31.0f);
    const float leg_a = mix(swing, dash ? kick : 0.95f, prone);
    const float leg_b = mix(-swing, dash ? kick + 0.30f : -0.75f, prone);
    rig_add(rig, YP_SHADE_ARM, aff_mul(root, aff(5.0f, -6.0f, arm - 0.30f, 0.92f, 0.92f)), far);
    rig_add(rig, YP_SHADE_LEG, aff_mul(root, aff(4.0f, 4.0f, leg_b, 0.96f, 0.96f)), far);
    rig_add(rig, YP_SHADE_LEG, aff_mul(root, aff(-3.0f, 4.6f, leg_a, 1.0f, 1.0f)), tint);
    const float flare = 1.0f + 0.07f * sinf(gait * 0.5f + 0.8f) * pace;
    rig_add(rig, YP_SHADE_CLOAK, aff_mul(root, aff(0.0f, 0.0f, 0.0f, flare, 1.0f)), tint);
    const float nod = 0.10f * sinf(gait * 2.0f - 0.8f) * pace + 0.16f * coil + 0.30f * c->hit;
    const Aff head = aff_mul(root, aff(8.0f, -8.0f, nod, 1.0f, 1.0f));
    rig_add(rig, YP_SHADE_HEAD, head, tint);
    const float lit = dash ? 1.0f : smooth(0.05f, 0.45f, coil);
    if (lit > 0.01f) {
        rig_add(rig, YP_SHADE_EYES, head, rig_alpha(lit * c->alpha));
    }
    const Aff near_arm = aff_mul(root, aff(-3.0f, -4.4f, arm, 1.0f, 1.0f));
    rig_add(rig, YP_SHADE_ARM, near_arm, tint);
    if (coil > 0.6f) {
        const float glint = smooth(0.6f, 1.0f, coil);
        rig_add(rig, YP_SPARK,
                aff_mul(near_arm, aff(31.0f, 0.4f, c->t * 5.0f, 0.75f * glint, 0.75f * glint)),
                pal_color_alpha(PAL_GOFUN, c->alpha));
    }
}

static void draw_scarf(const YokaiCtx *c, const Rig *rig)
{
    enum { SCARF_N = 5 };
    const Aff *head = NULL;
    for (int i = 0; i < rig->n; ++i) {
        if (rig->part[i].id == YP_SHADE_HEAD) {
            head = &rig->part[i].m;
        }
    }
    if (head == NULL) {
        return;
    }
    const bool dash = dasher_is(c, DASHER_DASH);
    const float coil = dasher_coil(c);
    const Vector2 dir = dasher_dir(c);
    const float len = (dash ? 84.0f : 40.0f + 14.0f * clamp01(c->speed / 165.0f)) * c->k;
    const float droop = dash ? 0.0f : 0.40f * (1.0f - clamp01(c->speed / 220.0f));
    for (int s = 0; s < 2; ++s) {
        Vector2 pts[SCARF_N];
        for (int i = 0; i < SCARF_N; ++i) {
            const float u = (float)i / (float)(SCARF_N - 1);
            const float wave =
                sinf(c->t * (dash ? 26.0f : 11.0f) - u * 4.2f + c->phase + (float)s * 0.9f) *
                (dash ? 4.0f : 6.5f) * u;
            const float out = u * len * (s == 0 ? 1.0f : 0.74f);
            const float side = wave + (float)(2 * s - 1) * 3.4f * u;
            const Vector2 neck = aff_point(*head, -4.0f, 0.4f);
            pts[i] = (Vector2){neck.x - dir.x * out - dir.y * side,
                               neck.y - dir.y * out + dir.x * side + droop * out};
        }
        rig_draw_brush(c->r, YP_BRUSH, pts, SCARF_N, 8.0f * c->k, PAL_SUMI_SCORCH, c->alpha);
        rig_draw_brush(c->r, YP_BRUSH, pts, SCARF_N, 5.4f * c->k,
                       coil > 0.05f || dash ? PAL_SHU_HOT : PAL_SHU, c->alpha);
    }
}

static void draw_dash_blur(const YokaiCtx *c, const Rig *rig, Vector2 dir)
{
    Rig body = {.n = 0};
    for (int i = 0; i < rig->n; ++i) {
        if (rig->part[i].id == YP_SHADE_CLOAK || rig->part[i].id == YP_SHADE_HEAD) {
            rig_add(&body, rig->part[i].id, rig->part[i].m, rig->part[i].tint);
        }
    }
    const float fresh = smooth(0.0f, 0.10f, yokai_state_age(c));
    for (int k = 3; k >= 1; --k) {
        const float back = DASHER_REACH_PX * 1.15f * c->k * (float)k * fresh;
        Rig past = body;
        for (int i = 0; i < past.n; ++i) {
            past.part[i].m.tx -= dir.x * back;
            past.part[i].m.ty -= dir.y * back;
        }
        rig_draw_halo(c->r, &past, 0.0f,
                      pal_color_alpha(PAL_SUMI_HEAVY, (0.46f - 0.11f * (float)k) * c->alpha));
    }
    for (int k = -1; k <= 1; ++k) {
        const float off = (float)k * 9.0f * c->k;
        const float reach = (92.0f - 20.0f * fabsf((float)k)) * c->k * fresh;
        const Vector2 streak[2] = {
            {c->tr->x - dir.x * 12.0f - dir.y * off, c->tr->y - dir.y * 12.0f + dir.x * off},
            {c->tr->x - dir.x * reach - dir.y * off, c->tr->y - dir.y * reach + dir.x * off}};
        rig_draw_brush(c->r, YP_BRUSH_DRY, streak, 2, 7.0f, PAL_GOFUN, 0.40f * c->alpha);
        rig_draw_brush(c->r, YP_BRUSH_DRY, streak, 2, 5.0f, PAL_SUMI_DARK, 0.72f * c->alpha);
    }
}

static void add_warn_line(const YokaiCtx *c, Rig *rig, Vector2 from, Vector2 to, float w,
                          Color tint)
{
    const float pitch = 19.0f;
    const float len = hypotf(to.x - from.x, to.y - from.y);
    if (len < 4.0f) {
        return;
    }
    const Vector2 u = {(to.x - from.x) / len, (to.y - from.y) / len};
    const float flow = fmodf(c->t * 62.0f, pitch);
    const int n = (int)ceilf(len / pitch) + 1;
    for (int i = 0; i < n; ++i) {
        const float s0 = fmaxf(0.0f, flow + pitch * (float)(i - 1));
        const float s1 = fminf(len, flow + pitch * (float)(i - 1) + 13.0f);
        if (s1 - s0 > 2.0f) {
            rig_add_dash(rig, (Vector2){from.x + u.x * s0, from.y + u.y * s0},
                         (Vector2){from.x + u.x * s1, from.y + u.y * s1}, w, tint);
        }
    }
}

/* 朱は濃い墨の上で沈むので、必ず胡粉の縁を敷く */
static void draw_warn_line(const YokaiCtx *c, const Rig *line, float a)
{
    rig_draw_halo(c->r, line, 0.0f, pal_color_alpha(PAL_GOFUN, 0.85f * a));
    rig_draw(c->r, line, c->seed, c->act);
}

void yokai_draw_dasher_under(const YokaiCtx *c, const Rig *rig)
{
    const Vector2 dir = dasher_dir(c);
    const float coil = dasher_coil(c);
    if (c->gone <= 0.0f && dasher_is(c, DASHER_DASH)) {
        draw_dash_blur(c, rig, dir);
    }
    if (c->gone <= 0.0f && coil > 0.02f) {
        const float from = DASHER_REACH_PX * 1.45f * c->k;
        const float lane = DASHER_REACH_PX * c->k * (2.2f + 4.8f * coil);
        const Vector2 a = {c->tr->x + dir.x * from, c->tr->y + dir.y * from};
        const Vector2 b = {a.x + dir.x * lane, a.y + dir.y * lane};
        const float strength = (0.45f + 0.55f * coil) * c->alpha;
        const Color tint = pal_color_alpha(PAL_SHU, strength);
        const float barb = 8.0f + 5.0f * coil;
        const float w = 3.4f + 2.2f * coil;
        const Vector2 tip = {b.x + dir.x * 8.0f, b.y + dir.y * 8.0f};
        Rig line = {.n = 0};
        add_warn_line(c, &line, a, b, w, tint);
        for (int s = -1; s <= 1; s += 2) {
            const Vector2 tail = {tip.x - (dir.x + dir.y * (float)s) * barb,
                                  tip.y - (dir.y - dir.x * (float)s) * barb};
            rig_add_dash(&line, tip, tail, w + 0.8f, tint);
        }
        draw_warn_line(c, &line, strength);
    }
    draw_scarf(c, rig);
}

/* ---- 鉄鬼 ---- */

typedef enum { DIVER_MARCH = 0, DIVER_CROUCH, DIVER_AIRBORNE, DIVER_PLANTED } DiverState;

#define DIVER_REACH_PX 26.0f
#define DIVER_AIR_S 0.42f

static bool diver_is(const YokaiCtx *c, DiverState s) { return c->en->ai_state == (int32_t)s; }

static float diver_ready(const YokaiCtx *c)
{
    return diver_is(c, DIVER_CROUCH) ? clamp01(c->en->windup) : 0.0f;
}

static float diver_flight(const YokaiCtx *c)
{
    return diver_is(c, DIVER_AIRBORNE) ? clamp01(1.0f - c->en->fire_cd / DIVER_AIR_S) : 0.0f;
}

static float diver_kneel(const YokaiCtx *c)
{
    return diver_is(c, DIVER_PLANTED) ? 1.0f - 0.55f * smooth(0.35f, 0.90f, yokai_state_age(c))
                                      : 0.0f;
}

static void add_diver_dust(const YokaiCtx *c, Rig *rig, float strength, float spread)
{
    for (int i = 0; i < 6; ++i) {
        const float s = (i & 1) ? 1.0f : -1.0f;
        const float u = fmodf(c->t * 1.9f + (float)i * 0.29f, 1.0f);
        const float size = (0.35f + 0.60f * u) * (0.6f + 0.5f * strength);
        rig_add(rig, YP_PUFF,
                aff(c->tr->x + s * (15.0f + spread * u + 4.0f * (float)(i / 2)) * c->k,
                    c->tr->y + (24.0f - 9.0f * u) * c->k, u * 1.6f + (float)i, size, size * 0.8f),
                pal_color_alpha(i % 3 == 0 ? PAL_SUMI_LIGHT : PAL_SUMI_CLEAR,
                                0.80f * strength * (1.0f - u) * c->alpha));
    }
}

void yokai_pose_diver(const YokaiCtx *c, Rig *rig)
{
    const float unit = 0.80f;
    const bool air = diver_is(c, DIVER_AIRBORNE);
    const bool broken = iron_diver_is_armor_broken(c->en);
    const float ready = diver_ready(c);
    const float flight = diver_flight(c);
    const float kneel = diver_kneel(c);
    const float crouch = fmaxf(smooth(0.0f, 0.85f, ready), 0.85f * kneel);
    const float lift = iron_diver_visual_lift_px(c->en);
    const float pace = diver_is(c, DIVER_MARCH) ? clamp01(c->speed / 60.0f) : 0.0f;
    const float gait = c->t * 6.2f + c->phase;
    const float rock = 0.055f * sinf(gait) * pace;
    const float breath = 0.014f * sinf(c->t * 2.6f + c->phase);
    const float shiver = ready > 0.6f ? 0.9f * sinf((float)c->g->ticks * 2.9f) * ready : 0.0f;
    const float stretch = air ? 0.10f * sinf(k_armed_pi * flight) : 0.0f;
    const float slam = smooth(0.62f, 0.95f, flight);
    const float heading = cosf(c->tr->facing);
    const Color tint = rig_alpha(c->alpha);

    if (!air) {
        rig_add_shadow(rig, c->tr->x, c->tr->y + 25.0f * c->k, 31.0f * c->k,
                       0.36f * c->alpha * c->ground);
    } else {
        const float s = 1.0f - 0.35f * sinf(k_armed_pi * flight);
        rig_add(rig, YP_SOFT, aff(c->tr->x, c->tr->y + 10.0f * c->k, 0.0f, 2.3f * s, 1.05f * s),
                pal_color_alpha(PAL_SUMI_SCORCH, 0.62f * c->alpha));
    }

    /* 正面を向いた体なので裏返さない。向きは頭と目を寄せて示す */
    YokaiCtx front = *c;
    front.turn = 1.0f;
    const float sway = broken ? 0.05f * sinf(c->t * 4.3f + c->phase) : 0.0f;
    const Aff root = yokai_body_root(&front, shiver, 26.0f * c->k - lift,
                                     rock + sway + (air ? 0.24f * heading * (1.0f - slam) : 0.0f),
                                     unit * (1.0f + 0.08f * crouch - 0.5f * stretch),
                                     unit * (1.0f - 0.07f * crouch + stretch + breath));
    const float sink = 7.0f * crouch - (air ? 3.0f : 0.0f);

    for (int i = 0; i < 2; ++i) {
        const float s = i == 0 ? -1.0f : 1.0f;
        const float step = fmaxf(0.0f, s * sinf(gait)) * 5.0f * pace;
        const float bend = air ? 0.55f * (1.0f - slam) : 0.30f * crouch;
        rig_add(rig, YP_IRON_LEG,
                aff_mul(root, aff(s * (9.5f + 3.0f * crouch), -16.0f + sink * 0.55f - step,
                                  s * bend * (air ? 1.0f : -1.0f), s,
                                  1.0f - 0.24f * crouch - (air ? 0.12f : 0.0f))),
                tint);
    }
    /* 構えで後ろへ引き、宙で振りかぶり、着地で地へ叩きつける */
    const float raise = air ? mix(2.55f, 0.30f, slam) : 0.22f + 0.75f * ready + 0.10f * kneel;
    const float brace = air || kneel > 0.0f ? 0.0f : 0.16f * sinf(gait) * pace;
    for (int i = 0; i < 2; ++i) {
        const float s = i == 0 ? -1.0f : 1.0f;
        rig_add(rig, YP_IRON_ARM,
                aff_mul(root, aff(s * 18.0f, -42.0f + sink, -s * raise + brace, s, 1.0f)), tint);
    }
    const Aff body = aff_mul(root, aff(0.0f, -32.0f + sink, 0.0f, 1.0f, 1.0f));
    rig_add(rig, broken ? YP_IRON_BODY_BROKEN : YP_IRON_BODY, body, tint);
    if (!broken) {
        const float clank = 0.05f * sinf(gait * 2.0f - 0.6f) * pace;
        const float flare = 0.16f + 0.26f * ready + (air ? 0.75f * (1.0f - slam) : 0.0f) + clank;
        for (int i = 0; i < 2; ++i) {
            const float s = i == 0 ? -1.0f : 1.0f;
            rig_add(rig, YP_IRON_PLATE,
                    aff_mul(root, aff(s * 21.0f, -46.0f + sink, -s * flare, s, 1.0f)), tint);
        }
    }
    const float bow = 4.0f * ready + 6.0f * kneel;
    const float nod = 0.9f * sinf(gait * 2.0f - 0.9f) * pace;
    const Aff helm = aff_mul(
        root, aff(2.6f * c->turn, -43.0f + sink + bow + nod,
                  -rock * 0.6f + 0.05f * c->turn * (ready + kneel) + (broken ? 0.11f : 0.0f), 1.0f,
                  1.0f));
    rig_add(rig, broken ? YP_IRON_HELM_BROKEN : YP_IRON_HELM, helm, tint);
    const float fury = air ? 1.0f : ready;
    const float open = (1.0f + 0.30f * fury) * (c->hit > 0.35f ? 0.35f : 1.0f);
    rig_add(
        rig, YP_IRON_EYES,
        aff_mul(helm, aff(1.4f * c->turn, -10.6f * (1.0f - open), 0.0f, 1.0f + 0.16f * fury, open)),
        rig_alpha((0.72f + 0.28f * fury) * c->alpha));

    if (ready > 0.05f) {
        add_diver_dust(c, rig, ready, 12.0f);
    } else if (kneel > 0.0f && yokai_state_age(c) < 0.55f) {
        add_diver_dust(c, rig, 1.0f - yokai_state_age(c) / 0.55f, 34.0f);
    }
}

void yokai_draw_diver_under(const YokaiCtx *c)
{
    const bool air = diver_is(c, DIVER_AIRBORNE);
    if (c->gone > 0.0f || (!air && !diver_is(c, DIVER_CROUCH)) || !isfinite(c->en->target_x) ||
        !isfinite(c->en->target_y)) {
        return;
    }
    const float rad = 22.0f * c->k;
    const float cue = air ? 1.0f : diver_ready(c);
    const Vector2 target = {c->en->target_x, c->en->target_y};
    const PaletteId pal = air ? PAL_SHU_HOT : PAL_SHU;
    const float outer = rad * (air ? 1.25f : 2.25f - 1.05f * cue);
    Rig pool = {.n = 0};
    rig_add(&pool, YP_SOFT,
            aff(target.x, target.y, 0.0f, outer * 1.15f / 15.0f, outer * 1.15f / 15.0f),
            pal_color_alpha(PAL_SHU, (0.10f + 0.34f * cue) * c->alpha));
    rig_draw(c->r, &pool, c->seed, c->act);
    const float strength = (0.45f + 0.50f * cue) * c->alpha;
    Rig line = {.n = 0};
    add_warn_line(c, &line, (Vector2){c->tr->x, c->tr->y}, target, 3.2f + 1.6f * cue,
                  pal_color_alpha(pal, strength));
    draw_warn_line(c, &line, strength);
    const float spin = c->t * (air ? 5.0f : 1.4f);
    rig_draw_ring(c->r, target, outer, spin, 6.0f + 3.0f * cue, PAL_GOFUN, 0.75f * c->alpha);
    rig_draw_ring(c->r, target, outer, spin, 3.4f + 2.8f * cue, pal,
                  (0.50f + 0.48f * cue) * c->alpha);
    rig_draw_ring(c->r, target, rad * 0.65f, -spin, 2.4f + 1.8f * cue, PAL_KIN,
                  (0.45f + 0.50f * cue) * c->alpha);
}

void yokai_draw_diver_over(const YokaiCtx *c)
{
    if (c->gone > 0.0f || c->ground <= 0.0f) {
        return;
    }
    const Vector2 at = {c->tr->x, c->tr->y - iron_diver_visual_lift_px(c->en) - 2.0f};
    const float radius = DIVER_REACH_PX * 1.32f * c->k;
    if (iron_diver_is_armor_broken(c->en)) {
        for (int k = 0; k < 3; ++k) {
            const float a0 = c->t * 3.2f + (float)k * (k_armed_two_pi / 3.0f);
            rig_draw_brush_arc(c->r, at, radius, a0, a0 + 1.25f, 7.2f, PAL_SUMI_DARK,
                               0.80f * c->alpha);
            rig_draw_brush_arc(c->r, at, radius, a0, a0 + 1.25f, 4.6f, PAL_KIN_HOT, c->alpha);
        }
    } else if (diver_is(c, DIVER_PLANTED)) {
        /* 突風で装甲を砕ける間だけ閉じた金の輪を出す */
        rig_draw_ring(c->r, at, radius, -1.2f, 7.0f, PAL_SUMI_DARK, 0.70f * c->alpha);
        rig_draw_ring(c->r, at, radius, -1.2f, 4.4f, PAL_KIN_HOT, c->alpha);
    } else {
        for (int s = 0; s < 2; ++s) {
            const float mid = (float)s * k_armed_pi;
            rig_draw_brush_arc(c->r, at, radius, mid - 0.80f, mid + 0.80f, 6.2f, PAL_GOFUN,
                               0.50f * c->alpha);
            rig_draw_brush_arc(c->r, at, radius, mid - 0.78f, mid + 0.78f, 4.4f, PAL_SUMI_DARK,
                               0.86f * c->alpha);
        }
    }
}
