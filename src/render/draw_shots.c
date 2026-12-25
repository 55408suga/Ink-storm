#include "core.h"
#include "part_rig.h"
#include "render_internal.h"

#include <math.h>
#include <stddef.h>

static const float k_shot_pi = 3.14159265359f;

static float prop_time(const GameState *g)
{
    return (float)(g->ticks % UINT64_C(216000)) / (float)INK_TICK_HZ;
}

static void draw_stone(RenderState *r, const GameState *g, Vector2 pos, Vector2 dir, uint32_t key,
                       int act)
{
    const float t = prop_time(g);
    for (int i = -1; i <= 1; i += 2) {
        const Vector2 n = {-dir.y * 5.0f * (float)i, dir.x * 5.0f * (float)i};
        const Vector2 streak[2] = {{pos.x + n.x, pos.y + n.y},
                                   {pos.x - dir.x * 34.0f + n.x, pos.y - dir.y * 34.0f + n.y}};
        rig_draw_brush(r, YP_BRUSH_DRY, streak, 2, 3.0f, PAL_SUMI_HEAVY, 0.62f);
    }
    Rig rig = {.n = 0};
    const float spin =
        t * (9.0f + (float)(key % 5u)) * ((key & 1u) != 0u ? 1.0f : -1.0f) + (float)(key % 7u);
    const float size = 0.95f + 0.05f * (float)(key % 6u);
    rig_add(&rig, YP_STONE, aff(pos.x, pos.y, spin, size, size), pal_white());
    rig_draw_halo(r, &rig, 3.0f, pal_color_alpha(PAL_KIN, 0.95f));
    rig_draw_halo(r, &rig, 0.0f, rig_halo_color(act, 1.0f));
    rig_draw(r, &rig, key, act);
}

typedef struct {
    float open; /* 1 で振り上げ、-1 で打ち下ろし */
    float sweep;
} WingBeat;

/* 翼が真横を向く瞬間は線にしか見えない。そこを 1 フレームで跳び越え、上下どちらかの広い翼を
 * 常に見せる。打ち下ろしは速く、振り上げは遅い */
static WingBeat wing_beat(float turns)
{
    const float u = turns - floorf(turns);
    const float s =
        u < 0.42f ? cosf(k_shot_pi * u / 0.42f) : -cosf(k_shot_pi * (u - 0.42f) / 0.58f);
    const float spread = 0.62f + 0.38f * fabsf(s);
    return (WingBeat){.open = s < 0.0f ? -0.86f * spread : spread,
                      .sweep = -0.62f * (1.0f - fabsf(s))};
}

static void draw_firebird(RenderState *r, const GameState *g, Vector2 pos, Vector2 dir,
                          uint32_t key, int act)
{
    const float t = prop_time(g) + (float)(key % 97u) * 0.13f;
    const float a = atan2f(dir.y, dir.x);
    const float flip = dir.x < 0.0f ? -1.0f : 1.0f;
    const float turns = t * 2.6f;
    const WingBeat hand = wing_beat(turns);
    const WingBeat far = wing_beat(turns - 0.07f); /* 奥の翼を遅らせ、羽ばたきに奥行きを出す */
    const Aff body = aff(pos.x, pos.y + 4.0f * hand.open, a, 1.45f, 1.45f * flip);
    Rig rig = {.n = 0};
    rig_add(&rig, YP_SOFT, aff(pos.x, pos.y, 0.0f, 3.6f, 3.6f), pal_color_alpha(PAL_SHU, 0.40f));
    rig_add(&rig, YP_SOFT, aff(pos.x + dir.x * 4.0f, pos.y + dir.y * 4.0f, 0.0f, 2.0f, 2.0f),
            pal_color_alpha(PAL_SHU_HOT, 0.60f));
    rig_add(&rig, YP_BIRD_WING,
            aff_mul(body, aff(7.0f, -2.0f, 0.34f + far.sweep * (far.open < 0.0f ? -1.0f : 1.0f),
                              0.94f, 0.94f * far.open)),
            pal_lerp(PAL_GOFUN, PAL_SUMI_CLEAR, 0.55f, 1.0f));
    rig_add(&rig, YP_BIRD_TAIL,
            aff_mul(body, aff(-9.0f, 0.4f, 0.14f * sinf(t * 11.0f), 1.0f, 1.0f)), pal_white());
    /* 打ち下ろした翼は体の手前を通る */
    const Aff near_wing = aff_mul(
        body, aff(0.0f, 0.0f, hand.sweep * (hand.open < 0.0f ? -1.0f : 1.0f), 1.0f, hand.open));
    rig_add(&rig, YP_BIRD, body, pal_white());
    rig_add(&rig, YP_BIRD_WING, near_wing, pal_white());
    rig_draw_halo(r, &rig, 0.0f, rig_halo_color(act, 0.95f));
    rig_draw(r, &rig, key, act);
}

static void draw_trail(RenderState *r, const ProjComp *pr)
{
    Vector2 pts[PROJ_TRAIL_LEN];
    const int n = pr->trail_n < PROJ_TRAIL_LEN ? pr->trail_n : PROJ_TRAIL_LEN;
    if (n < 2) {
        return;
    }
    /* 軌跡は古い順に並ぶ。筆線は弾の側から入って払う */
    for (int i = 0; i < n; ++i) {
        pts[i] = (Vector2){pr->trail[n - 1 - i].x, pr->trail[n - 1 - i].y};
    }
    PaletteId pal = PAL_SUMI_HEAVY;
    PaletteId core = PAL_SUMI_LIGHT;
    float w = 4.2f;
    if (pr->burning || (pr->kind == PROJ_FIREBALL && !pr->deflected)) {
        pal = PAL_SHU;
        core = PAL_SHU_HOT;
        w = 7.5f;
    } else if (pr->electrified || pr->kind == PROJ_STORM_ORB || pr->kind == PROJ_BOUNCE_ORB) {
        pal = PAL_AO;
        core = PAL_AO_HOT;
        w = 6.5f;
    } else if (pr->deflected) {
        pal = PAL_KIN;
        core = PAL_KIN_HOT;
        w = 7.0f;
    }
    rig_draw_brush(r, YP_BRUSH_DRY, pts, n, w, pal, 0.85f);
    if (pal != PAL_SUMI_HEAVY) {
        rig_draw_brush(r, YP_BRUSH, pts, n, w * 0.42f, core, 0.92f);
    }
}

/* 返し弾の印。体より先に敷き、体の紙抜きで中央を空ける */
static void draw_aura(RenderState *r, const GameState *g, const ProjComp *pr, Vector2 pos,
                      Vector2 dir, float radius, int act)
{
    if (!pr->deflected) {
        return;
    }
    const float t = prop_time(g);
    Rig rig = {.n = 0};
    if (pr->just) {
        /* 見切り: 白い芯の通った槍。普通の返し弾より細く長く鋭い */
        const Vector2 lance[3] = {{pos.x + dir.x * 46.0f, pos.y + dir.y * 46.0f},
                                  {pos.x - dir.x * 20.0f, pos.y - dir.y * 20.0f},
                                  {pos.x - dir.x * 84.0f, pos.y - dir.y * 84.0f}};
        rig_draw_brush(r, YP_BRUSH_ARC, lance, 3, 12.0f, PAL_KIN, 0.95f);
        rig_draw_brush(r, YP_BRUSH_ARC, lance, 3, 5.0f, PAL_GOFUN, 1.0f);
        for (int s = -1; s <= 1; s += 2) {
            const Vector2 n = {-dir.y * (float)s, dir.x * (float)s};
            const Vector2 fin[3] = {
                {pos.x + dir.x * 24.0f, pos.y + dir.y * 24.0f},
                {pos.x + dir.x * 6.0f + n.x * 11.0f, pos.y + dir.y * 6.0f + n.y * 11.0f},
                {pos.x - dir.x * 26.0f + n.x * 15.0f, pos.y - dir.y * 26.0f + n.y * 15.0f}};
            rig_draw_brush(r, YP_BRUSH, fin, 3, 3.6f, PAL_KIN, 0.95f);
        }
    }
    if (pr->blessed) {
        /* 神域の加護: 金の後光と、弾を回る二枚の紙垂 */
        rig_add(&rig, YP_SOFT, aff(pos.x, pos.y, 0.0f, 2.4f, 2.4f),
                pal_color_alpha(PAL_KIN_HOT, 0.75f));
        const float k = (radius + 13.0f) / 32.0f;
        for (int i = 0; i < 2; ++i) {
            const float a = t * 5.5f + (float)i * k_shot_pi;
            rig_add(&rig, YP_CRESCENT, aff(pos.x, pos.y, a, k, k), pal_color_alpha(PAL_KIN, 1.0f));
            const float s = a + 1.57f;
            rig_add(&rig, YP_SHIDE,
                    aff(pos.x + cosf(s) * (radius + 11.0f), pos.y + sinf(s) * (radius + 11.0f),
                        s - 1.2f, 0.78f, 0.78f),
                    pal_white());
        }
    } else if (pr->seal_power > 0.0f) {
        /* 円相で返した弾は、欠けた小さな円相を帯びる */
        const float k = (radius + 11.0f) / 32.0f;
        rig_add(&rig, YP_CRESCENT, aff(pos.x, pos.y, t * 7.0f, k, k),
                pal_color_alpha(PAL_SUMI_DARK, 0.90f));
        rig_add(&rig, YP_CRESCENT, aff(pos.x, pos.y, t * 7.0f + 2.2f, k, k),
                pal_color_alpha(PAL_SUMI_DARK, 0.90f));
    }
    rig_draw(r, &rig, 0u, act);
}

static void add_body(Rig *rig, const GameState *g, const ProjComp *pr, Vector2 pos, Vector2 dir,
                     float k, uint32_t key)
{
    const float t = prop_time(g) + (float)(key % 89u) * 0.17f;
    const float a = atan2f(dir.y, dir.x);
    const float flip = dir.x < 0.0f ? -1.0f : 1.0f;
    switch (pr->kind) {
    case PROJ_FIREBALL: {
        const float lick = 0.09f * sinf(t * 27.0f);
        rig_add(rig, YP_SHOT_FIRE,
                aff(pos.x, pos.y, a, k * (1.0f + lick), k * flip * (1.0f - lick)), pal_white());
        break;
    }
    case PROJ_STORM_ORB:
    case PROJ_BOUNCE_ORB: {
        const float throb = 1.0f + 0.07f * sinf(t * 19.0f);
        const float turn = pr->kind == PROJ_BOUNCE_ORB ? t * 6.5f : floorf(t * 10.0f) * 1.3f;
        rig_add(rig, YP_SHOT_ORB, aff(pos.x, pos.y, turn, k * throb, k * throb), pal_white());
        if (pr->kind == PROJ_BOUNCE_ORB) {
            rig_add(rig, YP_CRESCENT, aff(pos.x, pos.y, -t * 5.0f, 0.42f * k, 0.42f * k),
                    pal_color_alpha(PAL_AO, 0.95f));
        }
        break;
    }
    case PROJ_WIND_SICKLE:
        rig_add(rig, YP_SHOT_SICKLE, aff(pos.x, pos.y, a + 0.10f * sinf(t * 23.0f), k, k * flip),
                pal_white());
        break;
    case PROJ_HOMING_OFUDA:
        /* 紙なので、進みながら表裏へひらめく */
        rig_add(rig, YP_SHOT_OFUDA,
                aff(pos.x, pos.y, a + 0.12f * sinf(t * 9.0f), k,
                    k * flip * (0.80f + 0.22f * sinf(t * 13.0f))),
                pal_white());
        break;
    case PROJ_ARROW:
    default:
        rig_add(rig, YP_SHOT_ARROW, aff(pos.x, pos.y, a + 0.02f * sinf(t * 40.0f), k, k * flip),
                pal_white());
        break;
    }
}

static bool is_scorched(const GameState *g, const ProjComp *pr, Vector2 pos)
{
    if (pr->burning || pr->kind != PROJ_HOMING_OFUDA) {
        return pr->burning;
    }
    float dye[FLUID_MAX_CHANNELS] = {0.0f};
    fluid_sample(&g->fluid, pos.x, pos.y, NULL, NULL, dye);
    return dye[1] > 0.15f;
}

bool render_draw_shot(RenderState *r, const GameState *g, EntityId id, Vector2 pos, Vector2 dir,
                      float radius, int act_index)
{
    const ProjComp *pr = game_proj(g, id);
    if (r == NULL || pr == NULL) {
        return false;
    }
    const uint32_t key = id.index * 31u + id.gen * 7u;
    if (pr->look == PROJ_LOOK_FIREBIRD) {
        draw_firebird(r, g, pos, dir, key, act_index);
        return true;
    }
    if (pr->look == PROJ_LOOK_STONE) {
        draw_stone(r, g, pos, dir, key, act_index);
        return true;
    }
    if (r->yokai.atlas.id == 0) {
        draw_aura(r, g, pr, pos, dir, radius, act_index);
        return false;
    }
    draw_trail(r, pr);
    draw_aura(r, g, pr, pos, dir, radius, act_index);

    Rig glow = {.n = 0};
    const bool scorched = is_scorched(g, pr, pos);
    if (scorched || (pr->kind == PROJ_FIREBALL)) {
        rig_add(&glow, YP_SOFT, aff(pos.x, pos.y, 0.0f, 1.9f, 1.9f),
                pal_color_alpha(PAL_SHU_HOT, scorched ? 0.70f : 0.42f));
    }
    if (pr->electrified) {
        rig_add(&glow, YP_SOFT, aff(pos.x, pos.y, 0.0f, 1.9f, 1.9f),
                pal_color_alpha(PAL_AO_HOT, 0.72f));
    }
    rig_draw(r, &glow, key, act_index);

    Rig rig = {.n = 0};
    add_body(&rig, g, pr, pos, dir, ink_clampf(radius / 7.6f, 0.75f, 1.8f), key);
    if (pr->deflected) {
        rig_draw_halo(r, &rig, 3.2f, pal_color_alpha(PAL_KIN, 0.96f));
    }
    rig_draw_halo(r, &rig, 0.0f, rig_halo_color(act_index, 1.0f));
    if (scorched && pr->kind != PROJ_FIREBALL) {
        const float a = atan2f(dir.y, dir.x);
        const float lick = 0.62f + 0.10f * sinf(prop_time(g) * 25.0f + (float)key);
        rig_add(&rig, YP_SHOT_FIRE, aff(pos.x + dir.x * 7.0f, pos.y + dir.y * 7.0f, a, lick, lick),
                rig_alpha(0.92f));
    }
    if (pr->electrified && pr->kind != PROJ_STORM_ORB && pr->kind != PROJ_BOUNCE_ORB) {
        const float turn = floorf(prop_time(g) * 14.0f) * 1.7f;
        rig_add(&rig, YP_SPARK, aff(pos.x + dir.x * 8.0f, pos.y + dir.y * 8.0f, turn, 0.95f, 0.95f),
                pal_color_alpha(PAL_AO_HOT, 0.98f));
    }
    rig_draw(r, &rig, key, act_index);
    return true;
}
