#include "sumi_canvas.h"

#include "core.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { SUMI_PATH_MAX = 512, SUMI_SUBROWS = 4, SUMI_CROSS_MAX = 64, SUMI_ROWS_MAX = 512 };

static const float k_sumi_two_pi = 6.28318530718f;

typedef struct {
    float r, g, b;
} SumiRgb;

static SumiRgb rgb_of(PaletteId id)
{
    const Color c = pal_color(id);
    return (SumiRgb){(float)c.r / 255.0f, (float)c.g / 255.0f, (float)c.b / 255.0f};
}

static SumiRgb rgb_mix(SumiRgb a, SumiRgb b, float t)
{
    return (SumiRgb){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

static float smooth01(float t)
{
    const float u = ink_clampf(t, 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}

static float hash01(uint32_t seed, uint32_t idx)
{
    uint32_t h = seed * 0x9e3779b1u ^ (idx + 0x7f4a7c15u) * 0x85ebca6bu;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    h *= 0x297a2d39u;
    h ^= h >> 15;
    return (float)(h >> 8) * (1.0f / 16777216.0f);
}

static float wander(uint32_t seed, float x)
{
    const float f = floorf(x);
    const uint32_t i = (uint32_t)(int32_t)f;
    const float u = smooth01(x - f);
    const float a = hash01(seed, i);
    const float b = hash01(seed, i + 1u);
    return (a + (b - a) * u) * 2.0f - 1.0f;
}

size_t sumi_canvas_floats(int w, int h)
{
    if (w <= 0 || h <= 0) {
        return 0;
    }
    return (size_t)w * (size_t)h * 7u;
}

void sumi_canvas_grain_init(float *grain)
{
    memset(grain, 0, (size_t)SUMI_GRAIN_PX * SUMI_GRAIN_PX * sizeof *grain);
    float amp = 0.5f;
    for (int period = 8; period <= 64; period *= 2) {
        const int cell = SUMI_GRAIN_PX / period;
        for (int y = 0; y < SUMI_GRAIN_PX; ++y) {
            const int gy = y / cell;
            const float fy = smooth01((float)(y % cell) / (float)cell);
            const uint32_t row0 = (uint32_t)(gy * period);
            const uint32_t row1 = (uint32_t)(((gy + 1) % period) * period);
            for (int x = 0; x < SUMI_GRAIN_PX; ++x) {
                const int gx = x / cell;
                const float fx = smooth01((float)(x % cell) / (float)cell);
                const uint32_t c0 = (uint32_t)gx;
                const uint32_t c1 = (uint32_t)((gx + 1) % period);
                const uint32_t s = 911u + (uint32_t)period;
                const float a = hash01(s, row0 + c0) * (1.0f - fx) + hash01(s, row0 + c1) * fx;
                const float b = hash01(s, row1 + c0) * (1.0f - fx) + hash01(s, row1 + c1) * fx;
                grain[y * SUMI_GRAIN_PX + x] += amp * (a + (b - a) * fy);
            }
        }
        amp *= 0.5f;
    }
}

/* おおむね 0..1、平均 0.47 */
static float grain_at(const SumiCanvas *c, float x, float y)
{
    const float fx = floorf(x);
    const float fy = floorf(y);
    const int x0 = (int)fx & (SUMI_GRAIN_PX - 1);
    const int y0 = (int)fy & (SUMI_GRAIN_PX - 1);
    const int x1 = (x0 + 1) & (SUMI_GRAIN_PX - 1);
    const int y1 = (y0 + 1) & (SUMI_GRAIN_PX - 1);
    const float u = x - fx;
    const float v = y - fy;
    const float *g = c->grain;
    const float a = g[y0 * SUMI_GRAIN_PX + x0] * (1.0f - u) + g[y0 * SUMI_GRAIN_PX + x1] * u;
    const float b = g[y1 * SUMI_GRAIN_PX + x0] * (1.0f - u) + g[y1 * SUMI_GRAIN_PX + x1] * u;
    return a + (b - a) * v;
}

bool sumi_canvas_begin(SumiCanvas *c, float *mem, size_t mem_floats, int w, int h, float scale,
                       float ox, float oy, uint32_t seed)
{
    const size_t need = sumi_canvas_floats(w, h);
    if (c == NULL || mem == NULL || need == 0 || mem_floats < need || scale <= 0.0f ||
        h > SUMI_ROWS_MAX) {
        return false;
    }
    float *grain = c->grain;
    const size_t n = (size_t)w * (size_t)h;
    memset(mem, 0, need * sizeof *mem);
    *c = (SumiCanvas){.w = w,
                      .h = h,
                      .scale = scale,
                      .ox = ox,
                      .oy = oy,
                      .rgba = mem,
                      .clip = mem + n * 4u,
                      .inset = mem + n * 5u,
                      .cov = mem + n * 6u,
                      .grain = grain,
                      .seed = seed};
    return grain != NULL;
}

static Vector2 to_canvas(const SumiCanvas *c, Vector2 p)
{
    return (Vector2){(p.x - c->ox) * c->scale, (p.y - c->oy) * c->scale};
}

static Vector2 catmull(Vector2 p0, Vector2 p1, Vector2 p2, Vector2 p3, float t)
{
    const float t2 = t * t;
    const float t3 = t2 * t;
    const float a = -0.5f * t3 + t2 - 0.5f * t;
    const float b = 1.5f * t3 - 2.5f * t2 + 1.0f;
    const float d = -1.5f * t3 + 2.0f * t2 + 0.5f * t;
    const float e = 0.5f * t3 - 0.5f * t2;
    return (Vector2){a * p0.x + b * p1.x + d * p2.x + e * p3.x,
                     a * p0.y + b * p1.y + d * p2.y + e * p3.y};
}

/* 画布座標へ写して折れ線にする。閉じた形では始点を末尾に繰り返す */
static int flatten(const SumiCanvas *c, const Vector2 *pts, int n, bool closed, bool curve,
                   Vector2 out[SUMI_PATH_MAX])
{
    if (n < 2) {
        return 0;
    }
    const int segs = closed ? n : n - 1;
    int count = 0;
    for (int s = 0; s < segs; ++s) {
        const Vector2 p1 = to_canvas(c, pts[s]);
        const Vector2 p2 = to_canvas(c, pts[(s + 1) % n]);
        const Vector2 p0 = to_canvas(c, pts[closed ? (s + n - 1) % n : (s > 0 ? s - 1 : 0)]);
        const Vector2 p3 = to_canvas(c, pts[closed ? (s + 2) % n : (s + 2 < n ? s + 2 : n - 1)]);
        int steps = curve ? (int)(hypotf(p2.x - p1.x, p2.y - p1.y) / 5.0f) + 2 : 1;
        const int room = (SUMI_PATH_MAX - 1 - count) / (segs - s);
        steps = steps > room ? room : steps;
        for (int k = 0; k < steps; ++k) {
            const float t = (float)k / (float)steps;
            out[count++] = curve ? catmull(p0, p1, p2, p3, t) : p1;
        }
    }
    out[count++] = to_canvas(c, closed ? pts[0] : pts[n - 1]);
    return count;
}

static int box_clamp(int v, int hi) { return v < 0 ? 0 : (v > hi ? hi : v); }

/* 縁からの距離を 2 回の走査で近似する。墨溜まりは数 px の幅なので厳密さは要らない */
static void measure_inset(SumiCanvas *c)
{
    const SumiBox b = c->box;
    const float far = 1e4f;
    const float diag = 1.41421356f;
    for (int y = b.y0; y < b.y1; ++y) {
        for (int x = b.x0; x < b.x1; ++x) {
            const size_t i = (size_t)y * (size_t)c->w + (size_t)x;
            if (c->clip[i] < 0.5f) {
                c->inset[i] = 0.0f;
                continue;
            }
            float d = far;
            if (x > b.x0 && y > b.y0) {
                d = fminf(d, c->inset[i - (size_t)c->w - 1u] + diag);
            }
            d = fminf(d, x > b.x0 ? c->inset[i - 1u] + 1.0f : 1.0f);
            d = fminf(d, y > b.y0 ? c->inset[i - (size_t)c->w] + 1.0f : 1.0f);
            if (y > b.y0 && x + 1 < b.x1) {
                d = fminf(d, c->inset[i - (size_t)c->w + 1u] + diag);
            }
            c->inset[i] = d;
        }
    }
    for (int y = b.y1 - 1; y >= b.y0; --y) {
        for (int x = b.x1 - 1; x >= b.x0; --x) {
            const size_t i = (size_t)y * (size_t)c->w + (size_t)x;
            float d = c->inset[i];
            if (d <= 0.0f) {
                continue;
            }
            d = fminf(d, x + 1 < b.x1 ? c->inset[i + 1u] + 1.0f : 1.0f);
            d = fminf(d, y + 1 < b.y1 ? c->inset[i + (size_t)c->w] + 1.0f : 1.0f);
            if (x + 1 < b.x1 && y + 1 < b.y1) {
                d = fminf(d, c->inset[i + (size_t)c->w + 1u] + diag);
            }
            if (x > b.x0 && y + 1 < b.y1) {
                d = fminf(d, c->inset[i + (size_t)c->w - 1u] + diag);
            }
            c->inset[i] = d;
        }
    }
    const float inv = 1.0f / c->scale;
    for (int y = b.y0; y < b.y1; ++y) {
        for (int x = b.x0; x < b.x1; ++x) {
            c->inset[(size_t)y * (size_t)c->w + (size_t)x] *= inv;
        }
    }
}

static void rasterize_shape(SumiCanvas *c, const Vector2 *path, int n)
{
    memset(c->clip, 0, (size_t)c->w * (size_t)c->h * sizeof *c->clip);
    c->box = (SumiBox){0, 0, 0, 0};
    if (n < 3) {
        return;
    }
    float min_x = path[0].x;
    float max_x = path[0].x;
    float min_y = path[0].y;
    float max_y = path[0].y;
    for (int i = 1; i < n; ++i) {
        min_x = fminf(min_x, path[i].x);
        max_x = fmaxf(max_x, path[i].x);
        min_y = fminf(min_y, path[i].y);
        max_y = fmaxf(max_y, path[i].y);
    }
    c->box =
        (SumiBox){box_clamp((int)floorf(min_x) - 1, c->w), box_clamp((int)floorf(min_y) - 1, c->h),
                  box_clamp((int)ceilf(max_x) + 2, c->w), box_clamp((int)ceilf(max_y) + 2, c->h)};
    for (int y = c->box.y0; y < c->box.y1; ++y) {
        float *row = c->clip + (size_t)y * (size_t)c->w;
        for (int sub = 0; sub < SUMI_SUBROWS; ++sub) {
            const float sy = (float)y + ((float)sub + 0.5f) / (float)SUMI_SUBROWS;
            float cross[SUMI_CROSS_MAX];
            int m = 0;
            for (int i = 0; i + 1 < n && m < SUMI_CROSS_MAX; ++i) {
                const Vector2 a = path[i];
                const Vector2 b = path[i + 1];
                if ((a.y <= sy) == (b.y <= sy)) {
                    continue;
                }
                const float x = a.x + (sy - a.y) / (b.y - a.y) * (b.x - a.x);
                int k = m++;
                while (k > 0 && cross[k - 1] > x) {
                    cross[k] = cross[k - 1];
                    --k;
                }
                cross[k] = x;
            }
            for (int k = 0; k + 1 < m; k += 2) {
                const float xa = fmaxf(cross[k], 0.0f);
                const float xb = fminf(cross[k + 1], (float)c->w);
                for (int x = (int)xa; x < c->w && (float)x < xb; ++x) {
                    const float l = fmaxf(xa, (float)x);
                    const float r = fminf(xb, (float)x + 1.0f);
                    if (r > l) {
                        row[x] += (r - l) / (float)SUMI_SUBROWS;
                    }
                }
            }
        }
    }
    measure_inset(c);
}

void sumi_shape(SumiCanvas *c, const Vector2 *pts, int n)
{
    Vector2 path[SUMI_PATH_MAX];
    rasterize_shape(c, path, flatten(c, pts, n, true, true, path));
}

void sumi_shape_poly(SumiCanvas *c, const Vector2 *pts, int n)
{
    Vector2 path[SUMI_PATH_MAX];
    rasterize_shape(c, path, flatten(c, pts, n, true, false, path));
}

void sumi_shape_ellipse(SumiCanvas *c, float cx, float cy, float rx, float ry, float rot)
{
    Vector2 pts[16];
    const float cr = cosf(rot);
    const float sr = sinf(rot);
    for (int i = 0; i < 16; ++i) {
        const float a = k_sumi_two_pi * (float)i / 16.0f;
        const float x = cosf(a) * rx;
        const float y = sinf(a) * ry;
        pts[i] = (Vector2){cx + x * cr - y * sr, cy + x * sr + y * cr};
    }
    sumi_shape(c, pts, 16);
}

/* 顔料へ墨を重ねた色。胡粉の上では墨の五彩を順に通す */
static SumiRgb tone(PaletteId pigment, float d)
{
    d = ink_clampf(d, 0.0f, 1.0f);
    if (pigment != PAL_GOFUN) {
        const SumiRgb base = rgb_of(pigment);
        const SumiRgb deep = rgb_mix(base, rgb_of(PAL_SUMI_SCORCH), 0.72f);
        return d < 0.6f ? rgb_mix(base, deep, d / 0.6f)
                        : rgb_mix(deep, rgb_of(PAL_SUMI_SCORCH), (d - 0.6f) / 0.4f);
    }
    static const PaletteId stops[6] = {PAL_GOFUN,      PAL_SUMI_CLEAR, PAL_SUMI_LIGHT,
                                       PAL_SUMI_HEAVY, PAL_SUMI_DARK,  PAL_SUMI_SCORCH};
    static const float at[6] = {0.0f, 0.24f, 0.50f, 0.74f, 0.90f, 1.0f};
    int k = 0;
    while (k < 4 && d > at[k + 1]) {
        ++k;
    }
    return rgb_mix(rgb_of(stops[k]), rgb_of(stops[k + 1]), (d - at[k]) / (at[k + 1] - at[k]));
}

static void blend_over(float *px, SumiRgb col, float a)
{
    const float keep = 1.0f - a;
    px[0] = col.r * a + px[0] * keep;
    px[1] = col.g * a + px[1] * keep;
    px[2] = col.b * a + px[2] * keep;
    px[3] = a + px[3] * keep;
}

void sumi_fill(SumiCanvas *c, SumiWash wash)
{
    const SumiBox b = c->box;
    if (b.x1 <= b.x0 || b.y1 <= b.y0) {
        return;
    }
    /* 色の補間を画素ごとに繰り返さないための段階表。256 段なら 8bit の階調を失わない */
    SumiRgb ramp[256];
    for (int i = 0; i < 256; ++i) {
        ramp[i] = tone(wash.pigment, (float)i / 255.0f);
    }
    const float ex = (float)(b.x1 - b.x0);
    const float ey = (float)(b.y1 - b.y0);
    const float cell = 1.0f / c->scale;
    const float ofs = hash01(c->seed, 5u) * (float)SUMI_GRAIN_PX;
    ++c->seed;
    for (int y = b.y0; y < b.y1; ++y) {
        for (int x = b.x0; x < b.x1; ++x) {
            const size_t i = (size_t)y * (size_t)c->w + (size_t)x;
            const float cover = ink_clampf(c->clip[i], 0.0f, 1.0f);
            if (cover <= 0.004f) {
                continue;
            }
            const float ux = (float)x * cell;
            const float uy = (float)y * cell;
            const float side = ((float)(x - b.x0) / ex) * 0.55f + ((float)(y - b.y0) / ey) * 0.75f;
            const float blotch = grain_at(c, ux * 1.7f + ofs, uy * 1.7f + ofs * 0.7f) - 0.47f;
            const float fibre = grain_at(c, ux * 9.0f + ofs, uy * 7.0f) - 0.47f;
            const float rim = expf(-c->inset[i] * 0.62f);
            const float d = wash.ink + wash.shade * smooth01((side - 0.36f) / 0.80f) +
                            wash.pool * rim + wash.mottle * (blotch * 1.7f + fibre * 0.5f);
            const int k = (int)(ink_clampf(d, 0.0f, 1.0f) * 255.0f);
            blend_over(c->rgba + i * 4u, ramp[k], cover * wash.alpha);
        }
    }
}

static void soft_spot(SumiCanvas *c, float cx, float cy, float rx, float ry, float rot,
                      float amount, bool lift)
{
    if (rx <= 0.0f || ry <= 0.0f) {
        return;
    }
    const Vector2 ctr = to_canvas(c, (Vector2){cx, cy});
    const float reach = fmaxf(rx, ry) * c->scale;
    const SumiBox b = {box_clamp((int)(ctr.x - reach), c->w), box_clamp((int)(ctr.y - reach), c->h),
                       box_clamp((int)(ctr.x + reach) + 1, c->w),
                       box_clamp((int)(ctr.y + reach) + 1, c->h)};
    const float cr = cosf(rot);
    const float sr = sinf(rot);
    const SumiRgb white = rgb_of(PAL_GOFUN);
    const float ofs = hash01(c->seed, 6u) * (float)SUMI_GRAIN_PX;
    ++c->seed;
    for (int y = b.y0; y < b.y1; ++y) {
        for (int x = b.x0; x < b.x1; ++x) {
            const size_t i = (size_t)y * (size_t)c->w + (size_t)x;
            float *px = c->rgba + i * 4u;
            const float cover = ink_clampf(c->clip[i], 0.0f, 1.0f);
            if (cover <= 0.004f || px[3] <= 0.004f) {
                continue;
            }
            const float dx = ((float)x + 0.5f - ctr.x) / c->scale;
            const float dy = ((float)y + 0.5f - ctr.y) / c->scale;
            const float lx = (dx * cr + dy * sr) / rx;
            const float ly = (-dx * sr + dy * cr) / ry;
            const float n = grain_at(c, dx * 3.1f + ofs, dy * 3.1f) - 0.47f;
            const float fall = smooth01(1.0f - sqrtf(lx * lx + ly * ly) + n * 0.45f);
            const float a = fall * amount * cover;
            if (a <= 0.002f) {
                continue;
            }
            if (lift) {
                px[0] += (white.r * px[3] - px[0]) * a;
                px[1] += (white.g * px[3] - px[1]) * a;
                px[2] += (white.b * px[3] - px[2]) * a;
            } else {
                const float keep = 1.0f - 0.90f * a;
                px[0] *= keep;
                px[1] *= keep;
                px[2] *= keep;
            }
        }
    }
}

void sumi_glaze(SumiCanvas *c, float cx, float cy, float rx, float ry, float rot, float amount)
{
    soft_spot(c, cx, cy, rx, ry, rot, amount, false);
}

void sumi_lift(SumiCanvas *c, float cx, float cy, float rx, float ry, float rot, float amount)
{
    soft_spot(c, cx, cy, rx, ry, rot, amount, true);
}

void sumi_erase(SumiCanvas *c, float amount)
{
    const SumiBox b = c->box;
    for (int y = b.y0; y < b.y1; ++y) {
        for (int x = b.x0; x < b.x1; ++x) {
            const size_t i = (size_t)y * (size_t)c->w + (size_t)x;
            const float keep = 1.0f - ink_clampf(c->clip[i], 0.0f, 1.0f) * amount;
            for (int k = 0; k < 4; ++k) {
                c->rgba[i * 4u + (size_t)k] *= keep;
            }
        }
    }
}

/* 1 筆が触れた行ごとの範囲。長い斜めの筆でも、外接する四角の全面を走査しない */
typedef struct {
    int y0, y1;
    int x0[SUMI_ROWS_MAX];
    int x1[SUMI_ROWS_MAX];
} SumiRows;

typedef struct {
    const float *width; /* 各点の半幅 texel */
    const float *flow;  /* 各点の不透明度 */
    float dry;
    uint32_t seed;
} SumiTrack;

/* 筆 1 本を cov へ描き込む。区間が重なっても濃くならないよう最大値を取る */
static void track_cover(SumiCanvas *c, const Vector2 *path, int n, const SumiTrack *tk,
                        SumiRows *used)
{
    used->y0 = c->h;
    used->y1 = 0;
    float run = 0.0f;
    float total = 1e-3f;
    for (int i = 0; i + 1 < n; ++i) {
        total += hypotf(path[i + 1].x - path[i].x, path[i + 1].y - path[i].y);
    }
    const float ofs = hash01(tk->seed, 9u) * (float)SUMI_GRAIN_PX;
    for (int i = 0; i + 1 < n; ++i) {
        const Vector2 a = path[i];
        const Vector2 b = path[i + 1];
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float len2 = dx * dx + dy * dy;
        const float len = sqrtf(len2);
        const float reach = fmaxf(tk->width[i], tk->width[i + 1]) + 1.0f;
        const SumiBox s = {box_clamp((int)floorf(fminf(a.x, b.x) - reach), c->w),
                           box_clamp((int)floorf(fminf(a.y, b.y) - reach), c->h),
                           box_clamp((int)ceilf(fmaxf(a.x, b.x) + reach) + 1, c->w),
                           box_clamp((int)ceilf(fmaxf(a.y, b.y) + reach) + 1, c->h)};
        if (s.x1 <= s.x0) {
            run += len;
            continue;
        }
        for (int y = s.y0; y < s.y1; ++y) {
            while (y < used->y0 || y >= used->y1) {
                const int fresh =
                    used->y1 <= used->y0 ? y : (y < used->y0 ? used->y0 - 1 : used->y1);
                used->x0[fresh] = c->w;
                used->x1[fresh] = 0;
                used->y0 = used->y1 <= used->y0 || fresh < used->y0 ? fresh : used->y0;
                used->y1 = fresh + 1 > used->y1 ? fresh + 1 : used->y1;
            }
            used->x0[y] = s.x0 < used->x0[y] ? s.x0 : used->x0[y];
            used->x1[y] = s.x1 > used->x1[y] ? s.x1 : used->x1[y];
            for (int x = s.x0; x < s.x1; ++x) {
                const float px = (float)x + 0.5f - a.x;
                const float py = (float)y + 0.5f - a.y;
                const float t =
                    len2 > 1e-6f ? ink_clampf((px * dx + py * dy) / len2, 0.0f, 1.0f) : 0.0f;
                const float ex = px - dx * t;
                const float ey = py - dy * t;
                const float hw = tk->width[i] + (tk->width[i + 1] - tk->width[i]) * t;
                const float e2 = ex * ex + ey * ey;
                if (e2 >= (hw + 0.5f) * (hw + 0.5f)) {
                    continue;
                }
                float a01 = hw > 0.5f && e2 <= (hw - 0.5f) * (hw - 0.5f)
                                ? 1.0f
                                : ink_clampf(hw - sqrtf(e2) + 0.5f, 0.0f, 1.0f);
                a01 *= tk->flow[i] + (tk->flow[i + 1] - tk->flow[i]) * t;
                if (tk->dry > 0.0f) {
                    /* 毛の筋: 進む向きには長く、横切る向きには細かい粒でかすれさせる */
                    const float across = len > 1e-3f ? (px * dy - py * dx) / len : 0.0f;
                    const float along = run + len * t;
                    const float hair = grain_at(c, along * 0.11f + ofs, across * 1.4f + ofs * 0.3f);
                    /* 入りでは墨が足り、払いへ向かって涸れる */
                    const float dry = tk->dry * smooth01((along / total - 0.12f) / 0.55f);
                    const float bite = smooth01((hair - 0.30f - 0.32f * dry) * 5.0f + 0.5f);
                    a01 *= 1.0f - dry * (1.0f - bite);
                }
                float *cv = c->cov + (size_t)y * (size_t)c->w + (size_t)x;
                *cv = fmaxf(*cv, a01);
            }
        }
        run += len;
    }
}

static void lay_cover(SumiCanvas *c, const SumiRows *used, PaletteId pal, float alpha, bool clip)
{
    const SumiRgb col = rgb_of(pal);
    for (int y = used->y0; y < used->y1; ++y) {
        for (int x = used->x0[y]; x < used->x1[y]; ++x) {
            const size_t i = (size_t)y * (size_t)c->w + (size_t)x;
            if (c->cov[i] <= 0.0f) {
                continue;
            }
            float a = c->cov[i] * alpha;
            c->cov[i] = 0.0f;
            if (clip) {
                a *= ink_clampf(c->clip[i], 0.0f, 1.0f);
            }
            if (a > 0.003f) {
                blend_over(c->rgba + i * 4u, col, a);
            }
        }
    }
}

void sumi_stroke(SumiCanvas *c, const Vector2 *pts, int n, SumiBrush b)
{
    Vector2 path[SUMI_PATH_MAX];
    float width[SUMI_PATH_MAX];
    float flow[SUMI_PATH_MAX];
    const int m = flatten(c, pts, n, false, true, path);
    if (m < 2 || b.alpha <= 0.0f || b.w <= 0.0f) {
        return;
    }
    const uint32_t seed = c->seed++;
    for (int i = 0; i < m; ++i) {
        const float t = (float)i / (float)(m - 1);
        float w = 1.0f + 0.13f * wander(seed, t * 9.0f);
        if (b.entry > 0.001f && t < b.entry) {
            const float u = t / b.entry;
            w *= 0.22f + 0.78f * u * (2.0f - u);
        }
        if (b.exit > 0.001f && t > 1.0f - b.exit) {
            const float u = (1.0f - t) / b.exit;
            w *= 0.10f + 0.90f * powf(u, 0.8f);
        }
        width[i] = fmaxf(0.5f * b.w * w * c->scale, 0.42f);
        flow[i] = 1.0f;
        path[i].x += 0.22f * c->scale * wander(seed + 31u, t * 7.0f);
        path[i].y += 0.22f * c->scale * wander(seed + 47u, t * 7.0f);
    }
    const SumiTrack tk = {.width = width, .flow = flow, .dry = b.dry, .seed = seed};
    SumiRows used;
    track_cover(c, path, m, &tk, &used);
    lay_cover(c, &used, b.pal, b.alpha, b.clip);
}

void sumi_line(SumiCanvas *c, float x0, float y0, float x1, float y1, SumiBrush b)
{
    const Vector2 pts[2] = {{x0, y0}, {x1, y1}};
    sumi_stroke(c, pts, 2, b);
}

void sumi_contour(SumiCanvas *c, const Vector2 *pts, int n, bool closed, bool smooth, float w,
                  float alpha)
{
    Vector2 path[SUMI_PATH_MAX];
    float width[SUMI_PATH_MAX];
    float flow[SUMI_PATH_MAX];
    const int m = flatten(c, pts, n, closed, smooth, path);
    if (m < 3) {
        return;
    }
    const uint32_t seed = c->seed++;
    float area = 0.0f;
    for (int i = 0; i + 1 < m; ++i) {
        area += path[i].x * path[i + 1].y - path[i + 1].x * path[i].y;
    }
    const float outward = area >= 0.0f ? 1.0f : -1.0f;
    const float gap = 0.12f + 0.20f * hash01(seed, 3u);
    for (int i = 0; i < m; ++i) {
        const Vector2 a = path[i > 0 ? i - 1 : (closed ? m - 2 : 0)];
        const Vector2 b = path[i + 1 < m ? i + 1 : (closed ? 1 : m - 1)];
        const float tx = b.x - a.x;
        const float ty = b.y - a.y;
        const float tl = fmaxf(hypotf(tx, ty), 1e-3f);
        const float facing = outward * (ty * 0.62f - tx * 0.78f) / tl;
        const float t = (float)i / (float)(m - 1);
        float press = 0.52f + 0.48f * smooth01(facing * 0.6f + 0.45f);
        press *= 1.0f + 0.20f * wander(seed, t * 13.0f);
        /* 光の当たる側で一か所だけ筆を浮かせる。面が開いて見えないよう線は切らない */
        const float lift = smooth01(1.0f - fabsf(t - gap) / 0.05f);
        if (!closed) {
            press *= smooth01(t * 7.0f + 0.15f) * smooth01((1.0f - t) * 4.0f + 0.12f);
        }
        width[i] = fmaxf(0.5f * w * press * (1.0f - 0.45f * lift) * c->scale, 0.42f);
        flow[i] = 1.0f - 0.55f * lift;
    }
    const SumiTrack tk = {.width = width, .flow = flow, .dry = 0.10f, .seed = seed};
    SumiRows used;
    track_cover(c, path, m, &tk, &used);
    lay_cover(c, &used, PAL_SUMI_SCORCH, alpha, false);
}

void sumi_blob(SumiCanvas *c, float cx, float cy, float rx, float ry, float rot, PaletteId pal,
               float alpha, float softness)
{
    if (rx <= 0.0f || ry <= 0.0f) {
        return;
    }
    const Vector2 ctr = to_canvas(c, (Vector2){cx, cy});
    const float reach = fmaxf(rx, ry) * c->scale + 1.0f;
    const SumiBox b = {box_clamp((int)(ctr.x - reach), c->w), box_clamp((int)(ctr.y - reach), c->h),
                       box_clamp((int)(ctr.x + reach) + 1, c->w),
                       box_clamp((int)(ctr.y + reach) + 1, c->h)};
    const float cr = cosf(rot);
    const float sr = sinf(rot);
    const SumiRgb col = rgb_of(pal);
    const float edge = fmaxf(softness, 1.0f / (fminf(rx, ry) * c->scale));
    for (int y = b.y0; y < b.y1; ++y) {
        for (int x = b.x0; x < b.x1; ++x) {
            const float dx = ((float)x + 0.5f - ctr.x) / c->scale;
            const float dy = ((float)y + 0.5f - ctr.y) / c->scale;
            const float lx = (dx * cr + dy * sr) / rx;
            const float ly = (-dx * sr + dy * cr) / ry;
            const float a = alpha * smooth01((1.0f - sqrtf(lx * lx + ly * ly)) / edge);
            if (a > 0.003f) {
                blend_over(c->rgba + ((size_t)y * (size_t)c->w + (size_t)x) * 4u, col, a);
            }
        }
    }
}

void sumi_canvas_export(const SumiCanvas *c, PaletteId bleed, unsigned char *out)
{
    const Color fill = pal_color(bleed);
    const size_t n = (size_t)c->w * (size_t)c->h;
    for (size_t i = 0; i < n; ++i) {
        const float *px = c->rgba + i * 4u;
        unsigned char *o = out + i * 4u;
        const float a = ink_clampf(px[3], 0.0f, 1.0f);
        if (a < 0.02f) {
            o[0] = fill.r;
            o[1] = fill.g;
            o[2] = fill.b;
            o[3] = 0;
            continue;
        }
        for (int k = 0; k < 3; ++k) {
            o[k] = (unsigned char)(ink_clampf(px[k] / a, 0.0f, 1.0f) * 255.0f + 0.5f);
        }
        o[3] = (unsigned char)(a * 255.0f + 0.5f);
    }
}
