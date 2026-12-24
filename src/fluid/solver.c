#include "fluid.h"

#include <float.h>
#include <math.h>
#include <string.h>
#ifdef __SSE2__
#include <emmintrin.h>
#endif
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <time.h>
#endif

static const float k_fast_field_limit = 1e15f;
static const float k_fast_eps_limit = 1e10f;
static const float k_fast_dt_limit = 1e5f;
static const float k_dye_flush_eps = 1e-6f;

static inline float clamp(float value, float low, float high)
{
    return value < low ? low : (value > high ? high : value);
}

static inline float dye_flush_floor(float max_dye)
{
    return fmaxf(FLT_MIN, fminf(k_dye_flush_eps, max_dye * 1e-4f));
}

static inline float clamp_flush_dye(float value, float floor_eps, float high)
{
    if (value < floor_eps) {
        return 0.0f;
    }
    return value > high ? high : value;
}

static float limit_magnitude(double value, float limit)
{
    return value < -limit ? -limit : (value > limit ? limit : (float)value);
}

typedef struct {
    int base;
    float w00, w10, w01, w11;
} Stencil;

static inline Stencil bilinear(float x, float y)
{
    int x0 = (int)x, y0 = (int)y;
    float dx = x - x0, dy = y - y0;
    return (Stencil){x0 + FLUID_W * y0, (1 - dx) * (1 - dy), dx * (1 - dy), (1 - dx) * dy, dx * dy};
}

static inline float interpolate_safe(const float *field, Stencil s)
{
    const float *p = field + s.base;
    /* Sum in double so rounded weights cannot overflow a field near FLT_MAX. */
    return limit_magnitude((double)s.w00 * p[0] + (double)s.w10 * p[1] +
                               (double)s.w01 * p[FLUID_W] + (double)s.w11 * p[FLUID_W + 1],
                           FLT_MAX);
}

static inline float interpolate_fast(const float *restrict field, Stencil s)
{
    const float *p = field + s.base;
    return s.w00 * p[0] + s.w10 * p[1] + s.w01 * p[FLUID_W] + s.w11 * p[FLUID_W + 1];
}

/* True when no solid cell lies between cell (x, y) and the four cells sampled at (x0, y0). A trace
 * across such a box can neither hit a wall nor lose a sample, so it equals plain bilinear. */
static inline bool open_box(const uint8_t *solid, int x, int y, int x0, int y0)
{
    const int left = x < x0 ? x : x0;
    const int right = x > x0 + 1 ? x : x0 + 1;
    const int top = y < y0 ? y : y0;
    const int bottom = y > y0 + 1 ? y : y0 + 1;
    if (right - left > 7 || bottom - top > 7) {
        return false; /* only extreme configurations get here; tracing is cheaper than the scan */
    }
    uint8_t blocked = 0;
    for (int row = top; row <= bottom; ++row) {
        for (int col = left; col <= right; ++col) {
            blocked |= solid[col + FLUID_W * row];
        }
    }
    return blocked == 0;
}

#ifdef __SSE2__
/* The hot loops below run four cells at a time and leave the row tail to the scalar loop, which is
 * also the whole path on other targets. Both must keep the same operations in the same order: the
 * field hash has to match bit for bit. AVX2 dispatch was tried and gained nothing measurable. */
static inline __m128 clamp4(__m128 value, __m128 low, __m128 high)
{
    return _mm_min_ps(_mm_max_ps(value, low), high);
}

static inline __m128 abs4(__m128 value) { return _mm_andnot_ps(_mm_set1_ps(-0.0f), value); }

static inline __m128 select4(__m128 mask, __m128 yes, __m128 no)
{
    return _mm_or_ps(_mm_and_ps(mask, yes), _mm_andnot_ps(mask, no));
}

static inline bool all_zero4(const uint8_t *flags)
{
    uint32_t word;
    memcpy(&word, flags, sizeof word);
    return word == 0;
}

static inline __m128 open_mask4(const uint8_t *solid)
{
    const __m128i zero = _mm_setzero_si128();
    int32_t word;
    memcpy(&word, solid, sizeof word);
    const __m128i wide = _mm_unpacklo_epi16(_mm_unpacklo_epi8(_mm_cvtsi32_si128(word), zero), zero);
    return _mm_castsi128_ps(_mm_cmpeq_epi32(wide, zero));
}

static inline float max_lane4(__m128 value)
{
    float lane[4];
    _mm_storeu_ps(lane, value);
    const float a = lane[0] > lane[1] ? lane[0] : lane[1];
    const float b = lane[2] > lane[3] ? lane[2] : lane[3];
    return a > b ? a : b;
}

typedef struct {
    int32_t base[4];
    __m128 w00, w10, w01, w11;
} Stencil4;

/* False when a wall may block one of the four paths and trace_walls has to decide. */
static inline bool backtrace4(const uint8_t *solid, const uint8_t *near_wall, int x, int y,
                              __m128 u, __m128 v, float dt, Stencil4 *out)
{
    const __m128 step = _mm_set1_ps(dt);
    const __m128 low = _mm_set1_ps(0.5f);
    const __m128 cx = _mm_add_ps(_mm_set1_ps((float)x), _mm_setr_ps(0.0f, 1.0f, 2.0f, 3.0f));
    const __m128 cy = _mm_set1_ps((float)y);
    const __m128 ex = clamp4(_mm_sub_ps(cx, _mm_mul_ps(step, u)), low, _mm_set1_ps(FLUID_W - 1.5f));
    const __m128 ey = clamp4(_mm_sub_ps(cy, _mm_mul_ps(step, v)), low, _mm_set1_ps(FLUID_H - 1.5f));
    const __m128 rx = _mm_sub_ps(ex, cx);
    const __m128 ry = _mm_sub_ps(ey, cy);
    const __m128 distance2 = _mm_add_ps(_mm_mul_ps(rx, rx), _mm_mul_ps(ry, ry));
    const __m128i x0 = _mm_cvttps_epi32(ex);
    const __m128i y0 = _mm_cvttps_epi32(ey);
    const bool short_steps = _mm_movemask_ps(_mm_cmple_ps(distance2, _mm_set1_ps(4.0f))) == 0xf;
    if (!short_steps || !all_zero4(near_wall + x + FLUID_W * y)) {
        int32_t col[4];
        int32_t row[4];
        _mm_storeu_si128((__m128i *)(void *)col, x0);
        _mm_storeu_si128((__m128i *)(void *)row, y0);
        for (int k = 0; k < 4; ++k) {
            if (!open_box(solid, x + k, y, col[k], row[k])) {
                return false;
            }
        }
    }
    const __m128 one = _mm_set1_ps(1.0f);
    const __m128 dx = _mm_sub_ps(ex, _mm_cvtepi32_ps(x0));
    const __m128 dy = _mm_sub_ps(ey, _mm_cvtepi32_ps(y0));
    const __m128 ox = _mm_sub_ps(one, dx);
    const __m128 oy = _mm_sub_ps(one, dy);
    /* Row numbers fit in 16 bits, so madd is the 32-bit multiply that SSE2 itself lacks. */
    _mm_storeu_si128((__m128i *)(void *)out->base,
                     _mm_add_epi32(x0, _mm_madd_epi16(y0, _mm_set1_epi32(FLUID_W))));
    out->w00 = _mm_mul_ps(ox, oy);
    out->w10 = _mm_mul_ps(dx, oy);
    out->w01 = _mm_mul_ps(ox, dy);
    out->w11 = _mm_mul_ps(dx, dy);
    return true;
}

static inline __m128 load_pairs(const float *a, const float *b)
{
    return _mm_castsi128_ps(_mm_unpacklo_epi64(_mm_loadl_epi64((const __m128i *)(const void *)a),
                                               _mm_loadl_epi64((const __m128i *)(const void *)b)));
}

static inline __m128 interpolate4(const float *restrict field, const Stencil4 *s)
{
    const float *p0 = field + s->base[0];
    const float *p1 = field + s->base[1];
    const float *p2 = field + s->base[2];
    const float *p3 = field + s->base[3];
    const __m128 top01 = load_pairs(p0, p1);
    const __m128 top23 = load_pairs(p2, p3);
    const __m128 bot01 = load_pairs(p0 + FLUID_W, p1 + FLUID_W);
    const __m128 bot23 = load_pairs(p2 + FLUID_W, p3 + FLUID_W);
    const __m128 v00 = _mm_shuffle_ps(top01, top23, _MM_SHUFFLE(2, 0, 2, 0));
    const __m128 v10 = _mm_shuffle_ps(top01, top23, _MM_SHUFFLE(3, 1, 3, 1));
    const __m128 v01 = _mm_shuffle_ps(bot01, bot23, _MM_SHUFFLE(2, 0, 2, 0));
    const __m128 v11 = _mm_shuffle_ps(bot01, bot23, _MM_SHUFFLE(3, 1, 3, 1));
    const __m128 top = _mm_add_ps(_mm_mul_ps(s->w00, v00), _mm_mul_ps(s->w10, v10));
    return _mm_add_ps(_mm_add_ps(top, _mm_mul_ps(s->w01, v01)), _mm_mul_ps(s->w11, v11));
}
#endif

void fluid_sample(const FluidState *f, float px, float py, float *out_u, float *out_v,
                  float *out_dye)
{
    if (!f) {
        return;
    }
    bool valid = isfinite(px) && isfinite(py);
    Stencil s = {0};
    if (valid) {
        s = bilinear(clamp(px / FLUID_CELL_PX - 0.5f, 0.5f, FLUID_W - 1.5f),
                     clamp(py / FLUID_CELL_PX - 0.5f, 0.5f, FLUID_H - 1.5f));
    }
    if (out_u) {
        *out_u = valid ? interpolate_safe(f->u, s) : 0;
    }
    if (out_v) {
        *out_v = valid ? interpolate_safe(f->v, s) : 0;
    }
    if (out_dye) {
        for (int ch = 0; ch < FLUID_MAX_CHANNELS; ++ch) {
            out_dye[ch] =
                valid && ch < f->cfg.active_channels ? interpolate_safe(f->dye[ch], s) : 0;
        }
    }
}

/* Rebuild cached geometry tables only when solid obstacles change. */
static void prepare_geometry(const uint8_t *restrict solid, float *restrict inv_neighbors,
                             float inv_rb[2][FLUID_N / 2], uint8_t *restrict near_wall)
{
    enum { RB_W = FLUID_W / 2 };
    static const float reciprocal[] = {0, 1, 0.5f, 1.0f / 3.0f, 0.25f};
    memset(inv_neighbors, 0, sizeof(float) * FLUID_N);
    memset(inv_rb, 0, sizeof(float) * FLUID_N);
    for (int y = 1; y < FLUID_H - 1; ++y) {
        int row = y * FLUID_W;
        int rb_row = y * RB_W;
        for (int x = 1; x < FLUID_W - 1; ++x) {
            int i = row + x;
            int count = (solid[i - 1] == 0) + (solid[i + 1] == 0) + (solid[i - FLUID_W] == 0) +
                        (solid[i + FLUID_W] == 0);
            float inv = solid[i] ? 0.0f : reciprocal[count];
            inv_neighbors[i] = inv;
            inv_rb[(x + y) & 1][rb_row + (x >> 1)] = inv;
        }
    }

    memset(near_wall, 0, sizeof(uint8_t) * FLUID_N);
    for (int y = 0; y < FLUID_H; ++y) {
        for (int x = 0; x < FLUID_W; ++x) {
            if (solid[x + FLUID_W * y]) {
                int left = x >= 3 ? x - 3 : 0;
                int right = x + 3 < FLUID_W ? x + 3 : FLUID_W - 1;
                for (int row = y >= 3 ? y - 3 : 0; row <= y + 3 && row < FLUID_H; ++row) {
                    memset(near_wall + left + FLUID_W * row, 1, (size_t)(right - left + 1));
                }
            }
        }
    }
}

static void confine_fast(FluidState *f, float dt)
{
    float *restrict u = f->u;
    float *restrict v = f->v;
    float *restrict curl_arr = f->curl;
    const uint8_t *restrict solid = f->solid;

    float peak = 0.0f;
    for (int y = 1; y < FLUID_H - 1; ++y) {
        int row = y * FLUID_W;
        int x = 1;
#ifdef __SSE2__
        __m128 peak4 = _mm_set1_ps(peak);
        for (; x + 4 <= FLUID_W - 1; x += 4) {
            const int i = row + x;
            const __m128 dv = _mm_sub_ps(_mm_loadu_ps(v + i + 1), _mm_loadu_ps(v + i - 1));
            const __m128 du =
                _mm_sub_ps(_mm_loadu_ps(u + i + FLUID_W), _mm_loadu_ps(u + i - FLUID_W));
            const __m128 c = _mm_and_ps(open_mask4(solid + i),
                                        _mm_mul_ps(_mm_set1_ps(0.5f), _mm_sub_ps(dv, du)));
            _mm_storeu_ps(curl_arr + i, c);
            peak4 = _mm_max_ps(abs4(c), peak4);
        }
        peak = max_lane4(peak4);
#endif
        for (; x < FLUID_W - 1; ++x) {
            int i = row + x;
            if (!solid[i]) {
                float c = 0.5f * ((v[i + 1] - v[i - 1]) - (u[i + FLUID_W] - u[i - FLUID_W]));
                curl_arr[i] = c;
                float ac = fabsf(c);
                if (ac > peak) {
                    peak = ac;
                }
            } else {
                curl_arr[i] = 0.0f;
            }
        }
    }
    f->stats.max_vort = peak;
    const float thresh = f->cfg.vorticity_thresh;
    const float eps = f->cfg.vorticity_eps;
    if (peak < thresh || eps == 0.0f) {
        return;
    }
    const float limit = f->cfg.max_vel;
    const float eps_dt = eps * dt;
    for (int y = 1; y < FLUID_H - 1; ++y) {
        int row = y * FLUID_W;
        int x = 1;
#ifdef __SSE2__
        const __m128 half = _mm_set1_ps(0.5f);
        const __m128 high = _mm_set1_ps(limit);
        const __m128 low = _mm_set1_ps(-limit);
        for (; x + 4 <= FLUID_W - 1; x += 4) {
            const int i = row + x;
            const __m128 c = _mm_loadu_ps(curl_arr + i);
            const __m128 active = _mm_and_ps(_mm_cmpneq_ps(c, _mm_setzero_ps()),
                                             _mm_cmpge_ps(abs4(c), _mm_set1_ps(thresh)));
            if (_mm_movemask_ps(active) == 0) {
                continue;
            }
            const __m128 gx = _mm_mul_ps(half, _mm_sub_ps(abs4(_mm_loadu_ps(curl_arr + i + 1)),
                                                          abs4(_mm_loadu_ps(curl_arr + i - 1))));
            const __m128 gy =
                _mm_mul_ps(half, _mm_sub_ps(abs4(_mm_loadu_ps(curl_arr + i + FLUID_W)),
                                            abs4(_mm_loadu_ps(curl_arr + i - FLUID_W))));
            const __m128 len =
                _mm_add_ps(_mm_sqrt_ps(_mm_add_ps(_mm_mul_ps(gx, gx), _mm_mul_ps(gy, gy))),
                           _mm_set1_ps(1e-4f));
            const __m128 force = _mm_div_ps(_mm_mul_ps(_mm_set1_ps(eps_dt), c), len);
            const __m128 u_old = _mm_loadu_ps(u + i);
            const __m128 v_old = _mm_loadu_ps(v + i);
            const __m128 u_new = clamp4(_mm_add_ps(u_old, _mm_mul_ps(gy, force)), low, high);
            const __m128 v_new = clamp4(_mm_sub_ps(v_old, _mm_mul_ps(gx, force)), low, high);
            _mm_storeu_ps(u + i, select4(active, u_new, u_old));
            _mm_storeu_ps(v + i, select4(active, v_new, v_old));
        }
#endif
        for (; x < FLUID_W - 1; ++x) {
            int i = row + x;
            float c = curl_arr[i];
            if (c != 0.0f && fabsf(c) >= thresh) {
                float gx = 0.5f * (fabsf(curl_arr[i + 1]) - fabsf(curl_arr[i - 1]));
                float gy = 0.5f * (fabsf(curl_arr[i + FLUID_W]) - fabsf(curl_arr[i - FLUID_W]));
                float len = sqrtf(gx * gx + gy * gy) + 1e-4f;
                float force = eps_dt * c / len;
                u[i] = clamp(u[i] + gy * force, -limit, limit);
                v[i] = clamp(v[i] - gx * force, -limit, limit);
            }
        }
    }
}

static void confine_safe(FluidState *f, float dt)
{
    memset(f->curl, 0, sizeof f->curl);
    float peak = 0;
    for (int y = 1; y < FLUID_H - 1; ++y) {
        for (int x = 1; x < FLUID_W - 1; ++x) {
            int i = x + y * FLUID_W;
            if (!f->solid[i]) {
                f->curl[i] =
                    limit_magnitude(0.5 * (((double)f->v[i + 1] - f->v[i - 1]) -
                                           ((double)f->u[i + FLUID_W] - f->u[i - FLUID_W])),
                                    FLT_MAX);
                if (fabsf(f->curl[i]) > peak) {
                    peak = fabsf(f->curl[i]);
                }
            }
        }
    }
    f->stats.max_vort = peak;
    if (peak < f->cfg.vorticity_thresh || f->cfg.vorticity_eps == 0) {
        return;
    }
    float limit = f->cfg.max_vel;
    for (int y = 1; y < FLUID_H - 1; ++y) {
        for (int x = 1; x < FLUID_W - 1; ++x) {
            int i = x + y * FLUID_W;
            float curl = f->curl[i];
            if (curl != 0 && fabsf(curl) >= f->cfg.vorticity_thresh) {
                double gx = 0.5 * (fabsf(f->curl[i + 1]) - fabsf(f->curl[i - 1]));
                double gy = 0.5 * (fabsf(f->curl[i + FLUID_W]) - fabsf(f->curl[i - FLUID_W]));
                double len = sqrt(gx * gx + gy * gy) + 1e-4;
                double force = (double)f->cfg.vorticity_eps * curl * dt / len;
                f->u[i] = limit_magnitude(f->u[i] + gy * force, limit);
                f->v[i] = limit_magnitude(f->v[i] - gx * force, limit);
            }
        }
    }
}

static void project_fast(FluidState *f)
{
    enum { RB_W = FLUID_W / 2, RB_N = FLUID_N / 2 };
    float *restrict u = f->u;
    float *restrict v = f->v;
    float *restrict div = f->div;
    float *restrict p = f->p;
    const float *restrict inv_red = f->inv_rb[0];
    const float *restrict inv_blk = f->inv_rb[1];
    const uint8_t *restrict solid = f->solid;
    const uint8_t *restrict near_wall = f->near_wall;

    float *restrict div_red = f->rb_div[0];
    float *restrict div_blk = f->rb_div[1];
    float *restrict p_red = f->rb_p[0];
    float *restrict p_blk = f->rb_p[1];
    memset(p_red, 0, sizeof(float) * RB_N);
    memset(p_blk, 0, sizeof(float) * RB_N);

    for (int y = 1; y < FLUID_H - 1; ++y) {
        const int row = y * FLUID_W;
        const int rb_row = y * RB_W;
        float *restrict div_row = div + row;
        div_row[0] = 0.0f;
        div_row[FLUID_W - 1] = 0.0f;
        int x = 1;
#ifdef __SSE2__
        for (; x + 4 <= FLUID_W - 1; x += 4) {
            const int i = row + x;
            const __m128 du = _mm_sub_ps(_mm_loadu_ps(u + i + 1), _mm_loadu_ps(u + i - 1));
            const __m128 dv =
                _mm_sub_ps(_mm_loadu_ps(v + i + FLUID_W), _mm_loadu_ps(v + i - FLUID_W));
            _mm_storeu_ps(div_row + x,
                          _mm_and_ps(open_mask4(solid + i),
                                     _mm_mul_ps(_mm_set1_ps(-0.5f), _mm_add_ps(du, dv))));
        }
#endif
        for (; x < FLUID_W - 1; ++x) {
            const int i = row + x;
            div_row[x] = solid[i]
                             ? 0.0f
                             : -0.5f * ((u[i + 1] - u[i - 1]) + (v[i + FLUID_W] - v[i - FLUID_W]));
        }
        float *restrict even = ((y & 1) == 0 ? div_red : div_blk) + rb_row;
        float *restrict odd = ((y & 1) == 0 ? div_blk : div_red) + rb_row;
        for (int k = 0; k < RB_W; ++k) {
            even[k] = div_row[2 * k];
            odd[k] = div_row[2 * k + 1];
        }
    }

    const int iters = f->cfg.project_iters;
    if (iters == 0) {
        memset(p, 0, sizeof f->p);
        return;
    }

    /* Compact Red-Black Gauss-Seidel: unit-stride contiguous loops with zero loop-carried dep. */
    for (int iter = 0; iter < iters; ++iter) {
        for (int y = 1; y < FLUID_H - 1; ++y) {
            const int rb_row = y * RB_W;
            const float *restrict dr = div_red + rb_row;
            const float *restrict ir = inv_red + rb_row;
            float *restrict pr = p_red + rb_row;
            const float *restrict pb = p_blk + rb_row;
            const float *restrict pb_up = pb - RB_W;
            const float *restrict pb_dn = pb + RB_W;
            if ((y & 1) == 0) {
                for (int k = 1; k < RB_W; ++k) {
                    pr[k] = (dr[k] + pb[k - 1] + pb[k] + pb_up[k] + pb_dn[k]) * ir[k];
                }
            } else {
                for (int k = 0; k < RB_W - 1; ++k) {
                    pr[k] = (dr[k] + pb[k] + pb[k + 1] + pb_up[k] + pb_dn[k]) * ir[k];
                }
            }
        }
        for (int y = 1; y < FLUID_H - 1; ++y) {
            const int rb_row = y * RB_W;
            const float *restrict db = div_blk + rb_row;
            const float *restrict ib = inv_blk + rb_row;
            float *restrict pb = p_blk + rb_row;
            const float *restrict pr = p_red + rb_row;
            const float *restrict pr_up = pr - RB_W;
            const float *restrict pr_dn = pr + RB_W;
            if ((y & 1) == 0) {
                for (int k = 0; k < RB_W - 1; ++k) {
                    pb[k] = (db[k] + pr[k] + pr[k + 1] + pr_up[k] + pr_dn[k]) * ib[k];
                }
            } else {
                for (int k = 1; k < RB_W; ++k) {
                    pb[k] = (db[k] + pr[k - 1] + pr[k] + pr_up[k] + pr_dn[k]) * ib[k];
                }
            }
        }
    }

    /* Scatter Red/Black pressures back to f->p (borders stay 0). */
    memset(p, 0, sizeof(float) * FLUID_W);
    memset(p + (FLUID_H - 1) * FLUID_W, 0, sizeof(float) * FLUID_W);
    for (int y = 1; y < FLUID_H - 1; ++y) {
        const int rb_row = y * RB_W;
        const float *restrict even = ((y & 1) == 0 ? p_red : p_blk) + rb_row;
        const float *restrict odd = ((y & 1) == 0 ? p_blk : p_red) + rb_row;
        float *restrict p_row = p + y * FLUID_W;
        for (int k = 0; k < RB_W; ++k) {
            p_row[2 * k] = even[k];
            p_row[2 * k + 1] = odd[k];
        }
    }

    const float limit = f->cfg.max_vel;
    for (int y = 1; y < FLUID_H - 1; ++y) {
        int row = y * FLUID_W;
        int x = 1;
#ifdef __SSE2__
        const __m128 half = _mm_set1_ps(0.5f);
        const __m128 high = _mm_set1_ps(limit);
        const __m128 low = _mm_set1_ps(-limit);
        for (; x + 4 <= FLUID_W - 1; x += 4) {
            const int i = row + x;
            const __m128 u_old = _mm_loadu_ps(u + i);
            const __m128 v_old = _mm_loadu_ps(v + i);
            __m128 right = _mm_loadu_ps(p + i + 1);
            __m128 left = _mm_loadu_ps(p + i - 1);
            __m128 down = _mm_loadu_ps(p + i + FLUID_W);
            __m128 up = _mm_loadu_ps(p + i - FLUID_W);
            const bool open = all_zero4(near_wall + i);
            if (!open) {
                const __m128 here = _mm_loadu_ps(p + i);
                right = select4(open_mask4(solid + i + 1), right, here);
                left = select4(open_mask4(solid + i - 1), left, here);
                down = select4(open_mask4(solid + i + FLUID_W), down, here);
                up = select4(open_mask4(solid + i - FLUID_W), up, here);
            }
            __m128 u_new =
                clamp4(_mm_sub_ps(u_old, _mm_mul_ps(half, _mm_sub_ps(right, left))), low, high);
            __m128 v_new =
                clamp4(_mm_sub_ps(v_old, _mm_mul_ps(half, _mm_sub_ps(down, up))), low, high);
            if (!open) {
                const __m128 mask = open_mask4(solid + i);
                u_new = select4(mask, u_new, u_old);
                v_new = select4(mask, v_new, v_old);
            }
            _mm_storeu_ps(u + i, u_new);
            _mm_storeu_ps(v + i, v_new);
        }
#endif
        for (; x < FLUID_W - 1; ++x) {
            int i = row + x;
            if (!near_wall[i]) {
                u[i] = clamp(u[i] - 0.5f * (p[i + 1] - p[i - 1]), -limit, limit);
                v[i] = clamp(v[i] - 0.5f * (p[i + FLUID_W] - p[i - FLUID_W]), -limit, limit);
            } else if (!solid[i]) {
                float pi = p[i];
                float pr_v = solid[i + 1] ? pi : p[i + 1];
                float pl_v = solid[i - 1] ? pi : p[i - 1];
                float pd_v = solid[i + FLUID_W] ? pi : p[i + FLUID_W];
                float pu_v = solid[i - FLUID_W] ? pi : p[i - FLUID_W];
                u[i] = clamp(u[i] - 0.5f * (pr_v - pl_v), -limit, limit);
                v[i] = clamp(v[i] - 0.5f * (pd_v - pu_v), -limit, limit);
            }
        }
    }
}

static void project_safe(FluidState *f)
{
    const float *inv_neighbors = f->inv_neighbors;
    memset(f->p, 0, sizeof f->p);
    /* Reserve headroom for 64 pressure sweeps even with a very large velocity limit. */
    float scale = f->cfg.project_iters > 0 && f->cfg.max_vel > FLT_MAX / 1024 ? 1.0f / 1024 : 1;
    for (int y = 1; y < FLUID_H - 1; ++y) {
        for (int x = 1; x < FLUID_W - 1; ++x) {
            int i = x + y * FLUID_W;
            f->div[i] = f->solid[i]
                            ? 0
                            : limit_magnitude(-0.5 * scale *
                                                  (((double)f->u[i + 1] - f->u[i - 1]) +
                                                   ((double)f->v[i + FLUID_W] - f->v[i - FLUID_W])),
                                              FLT_MAX);
        }
    }
    if (f->cfg.project_iters == 0) {
        return;
    }
    float *p = f->p;
    for (int iter = 0; iter < f->cfg.project_iters; ++iter) {
        for (int y = 1; y < FLUID_H - 1; ++y) {
            float left = 0;
            for (int x = 1; x < FLUID_W - 1; ++x) {
                int i = x + y * FLUID_W;
                /* Solid pressure stays zero. Add the loop-carried (left) neighbor last. */
                left = (f->div[i] + p[i + 1] + p[i - FLUID_W] + p[i + FLUID_W] + left) *
                       inv_neighbors[i];
                p[i] = left;
            }
        }
    }

    float limit = f->cfg.max_vel;
    for (int y = 1; y < FLUID_H - 1; ++y) {
        for (int x = 1; x < FLUID_W - 1; ++x) {
            int i = x + y * FLUID_W;
            if (!f->solid[i]) {
                float pr = f->solid[i + 1] ? p[i] : p[i + 1];
                float pl = f->solid[i - 1] ? p[i] : p[i - 1];
                float pd = f->solid[i + FLUID_W] ? p[i] : p[i + FLUID_W];
                float pu = f->solid[i - FLUID_W] ? p[i] : p[i - FLUID_W];
                f->u[i] = limit_magnitude(f->u[i] - (0.5 / scale) * ((double)pr - pl), limit);
                f->v[i] = limit_magnitude(f->v[i] - (0.5 / scale) * ((double)pd - pu), limit);
            }
        }
    }
    if (scale != 1) {
        for (int i = 0; i < FLUID_N; ++i) {
            f->div[i] = limit_magnitude((double)f->div[i] / scale, FLT_MAX);
            p[i] = limit_magnitude((double)p[i] / scale, FLT_MAX);
        }
    }
}

/* Exact 2D grid DDA on the slow near-wall backtrace path (cell (cx, cy) spans
 * [cx - 0.5, cx + 0.5) x [cy - 0.5, cy + 0.5)). Clips to the last reachable fluid coordinate on
 * solid contact with a conservative corner tie rule, then discards solid interpolation taps. */
static Stencil trace_walls(const uint8_t *solid, int x, int y, float ex, float ey)
{
    const float dx = ex - (float)x;
    const float dy = ey - (float)y;
    const int step_x = dx > 0.0f ? 1 : (dx < 0.0f ? -1 : 0);
    const int step_y = dy > 0.0f ? 1 : (dy < 0.0f ? -1 : 0);

    float qx = ex;
    float qy = ey;
    int cx = x;
    int cy = y;
    if (step_x != 0 || step_y != 0) {
        const float t_delta_x = step_x != 0 ? fabsf(1.0f / dx) : FLT_MAX;
        const float t_delta_y = step_y != 0 ? fabsf(1.0f / dy) : FLT_MAX;
        float t_max_x = step_x != 0 ? 0.5f * t_delta_x : FLT_MAX;
        float t_max_y = step_y != 0 ? 0.5f * t_delta_y : FLT_MAX;
        bool hit = false;
        float t_hit = 1.0f;

        for (int iter = 0; iter < FLUID_W + FLUID_H; ++iter) {
            const float t_next = t_max_x < t_max_y ? t_max_x : t_max_y;
            if (t_next > 1.0f) {
                break;
            }
            if (fabsf(t_max_x - t_max_y) <= 1e-6f) {
                const int nx = cx + step_x;
                const int ny = cy + step_y;
                const bool bx = nx < 0 || nx >= FLUID_W || solid[nx + FLUID_W * cy] != 0;
                const bool by = ny < 0 || ny >= FLUID_H || solid[cx + FLUID_W * ny] != 0;
                const bool bd = nx < 0 || nx >= FLUID_W || ny < 0 || ny >= FLUID_H ||
                                solid[nx + FLUID_W * ny] != 0;
                if (bx || by || bd) {
                    hit = true;
                    t_hit = t_next;
                    break;
                }
                cx = nx;
                cy = ny;
                t_max_x += t_delta_x;
                t_max_y += t_delta_y;
            } else if (t_max_x < t_max_y) {
                const int nx = cx + step_x;
                if (nx < 0 || nx >= FLUID_W || solid[nx + FLUID_W * cy] != 0) {
                    hit = true;
                    t_hit = t_max_x;
                    break;
                }
                cx = nx;
                t_max_x += t_delta_x;
            } else {
                const int ny = cy + step_y;
                if (ny < 0 || ny >= FLUID_H || solid[cx + FLUID_W * ny] != 0) {
                    hit = true;
                    t_hit = t_max_y;
                    break;
                }
                cy = ny;
                t_max_y += t_delta_y;
            }
        }
        if (hit) {
            const float t_safe = t_hit > 1e-4f ? t_hit - 1e-4f : 0.0f;
            qx = clamp((float)x + dx * t_safe, (float)cx - 0.5f, (float)cx + 0.5f);
            qy = clamp((float)y + dy * t_safe, (float)cy - 0.5f, (float)cy + 0.5f);
            qx = clamp(qx, 0.5f, FLUID_W - 1.5f);
            qy = clamp(qy, 0.5f, FLUID_H - 1.5f);
        }
    }

    Stencil s = bilinear(qx, qy);
    const uint8_t *mask = solid + s.base;
    const bool s00 = mask[0] != 0;
    const bool s10 = mask[1] != 0;
    const bool s01 = mask[FLUID_W] != 0;
    const bool s11 = mask[FLUID_W + 1] != 0;
    if (s00 || s10 || s01 || s11) {
        if (s00) {
            s.w00 = 0;
        }
        if (s10) {
            s.w10 = 0;
        }
        if (s01) {
            s.w01 = 0;
        }
        if (s11) {
            s.w11 = 0;
        }
        /* Match the DDA's conservative corner rule: never blend across a blocked diagonal corner
         * (either a single pillar corner or a two-solid diagonal pinch) from reachable cell
         * (cx, cy). */
        const int x0 = (int)qx;
        const int y0 = (int)qy;
        if (cx == x0 && cy == y0) {
            if (s10 || s01) {
                s.w11 = 0;
            }
        } else if (cx == x0 + 1 && cy == y0) {
            if (s00 || s11) {
                s.w01 = 0;
            }
        } else if (cx == x0 && cy == y0 + 1) {
            if (s00 || s11) {
                s.w10 = 0;
            }
        } else if (cx == x0 + 1 && cy == y0 + 1) {
            if (s10 || s01) {
                s.w00 = 0;
            }
        }
        const float sum = s.w00 + s.w10 + s.w01 + s.w11;
        if (sum > 0.0f) {
            const float inv_sum = 1.0f / sum;
            s.w00 *= inv_sum;
            s.w10 *= inv_sum;
            s.w01 *= inv_sum;
            s.w11 *= inv_sum;
        } else {
            s = (Stencil){x + FLUID_W * y, 1.0f, 0.0f, 0.0f, 0.0f};
        }
    }
    return s;
}

static inline Stencil backtrace(const uint8_t *solid, bool near_wall, int x, int y, float u,
                                float v, float dt)
{
    float ex = clamp((float)x - dt * u, 0.5f, FLUID_W - 1.5f);
    float ey = clamp((float)y - dt * v, 0.5f, FLUID_H - 1.5f);
    float dx = ex - (float)x, dy = ey - (float)y;
    float distance2 = dx * dx + dy * dy;
    if ((!near_wall && distance2 <= 4.0f) || open_box(solid, x, y, (int)ex, (int)ey)) {
        return bilinear(ex, ey);
    }
    return trace_walls(solid, x, y, ex, ey);
}

static void advect_velocity_fast(FluidState *f, float dt)
{
    memcpy(f->u0, f->u, sizeof f->u);
    memcpy(f->v0, f->v, sizeof f->v);

    float *restrict u = f->u;
    float *restrict v = f->v;
    const float *restrict u0 = f->u0;
    const float *restrict v0 = f->v0;
    const uint8_t *restrict solid = f->solid;
    const uint8_t *restrict near_wall = f->near_wall;
    const float limit = f->cfg.max_vel;
    const float damp = f->cfg.vel_damp;

    for (int y = 1; y < FLUID_H - 1; ++y) {
        int row = y * FLUID_W;
        int x = 1;
        while (x < FLUID_W - 1) {
            int end = x + 1;
#ifdef __SSE2__
            Stencil4 s4;
            if (x + 4 <= FLUID_W - 1) {
                const int i = row + x;
                if (backtrace4(solid, near_wall, x, y, _mm_loadu_ps(u0 + i), _mm_loadu_ps(v0 + i),
                               dt, &s4)) {
                    const __m128 damp4 = _mm_set1_ps(damp);
                    const __m128 high = _mm_set1_ps(limit);
                    const __m128 low = _mm_set1_ps(-limit);
                    _mm_storeu_ps(u + i,
                                  clamp4(_mm_mul_ps(interpolate4(u0, &s4), damp4), low, high));
                    _mm_storeu_ps(v + i,
                                  clamp4(_mm_mul_ps(interpolate4(v0, &s4), damp4), low, high));
                    x += 4;
                    continue;
                }
                end = x + 4;
            }
#endif
            for (; x < end; ++x) {
                const int i = row + x;
                if (!solid[i]) {
                    Stencil s = backtrace(solid, near_wall[i] != 0, x, y, u0[i], v0[i], dt);
                    u[i] = clamp(interpolate_fast(u0, s) * damp, -limit, limit);
                    v[i] = clamp(interpolate_fast(v0, s) * damp, -limit, limit);
                }
            }
        }
    }
}

static void advect_velocity_safe(FluidState *f, float dt)
{
    memcpy(f->u0, f->u, sizeof f->u);
    memcpy(f->v0, f->v, sizeof f->v);
    const uint8_t *near_wall = f->near_wall;
    float limit = f->cfg.max_vel;
    for (int y = 1; y < FLUID_H - 1; ++y) {
        for (int x = 1; x < FLUID_W - 1; ++x) {
            int i = x + y * FLUID_W;
            if (!f->solid[i]) {
                Stencil s = backtrace(f->solid, near_wall[i] != 0, x, y, f->u0[i], f->v0[i], dt);
                f->u[i] = clamp(interpolate_safe(f->u0, s) * f->cfg.vel_damp, -limit, limit);
                f->v[i] = clamp(interpolate_safe(f->v0, s) * f->cfg.vel_damp, -limit, limit);
            }
        }
    }
}

static void advect_scalars_fast(FluidState *f, float dt)
{
    const int channels = f->cfg.active_channels;
    memcpy(f->dye0, f->dye, (size_t)channels * sizeof f->dye[0]);

    const float *restrict u = f->u;
    const float *restrict v = f->v;
    const uint8_t *restrict solid = f->solid;
    const uint8_t *restrict near_wall = f->near_wall;
    const float max_dye = f->cfg.max_dye;
    const float dye_floor = dye_flush_floor(max_dye);

    float max_speed2 = 0.0f;
    float peak[FLUID_MAX_CHANNELS] = {0};
    for (int y = 1; y < FLUID_H - 1; ++y) {
        int row = y * FLUID_W;
        int x = 1;
        while (x < FLUID_W - 1) {
            int end = x + 1;
#ifdef __SSE2__
            Stencil4 s4;
            if (x + 4 <= FLUID_W - 1) {
                const int i = row + x;
                const __m128 u4 = _mm_loadu_ps(u + i);
                const __m128 v4 = _mm_loadu_ps(v + i);
                if (backtrace4(solid, near_wall, x, y, u4, v4, dt, &s4)) {
                    const __m128 speed2 = _mm_add_ps(_mm_mul_ps(u4, u4), _mm_mul_ps(v4, v4));
                    max_speed2 = max_lane4(_mm_max_ps(speed2, _mm_set1_ps(max_speed2)));
                    for (int ch = 0; ch < channels; ++ch) {
                        const __m128 dye = _mm_mul_ps(interpolate4(f->dye0[ch], &s4),
                                                      _mm_set1_ps(f->cfg.dye_damp[ch]));
                        const __m128 kept = _mm_andnot_ps(_mm_cmplt_ps(dye, _mm_set1_ps(dye_floor)),
                                                          _mm_min_ps(dye, _mm_set1_ps(max_dye)));
                        _mm_storeu_ps(f->dye[ch] + i, kept);
                        peak[ch] = max_lane4(_mm_max_ps(kept, _mm_set1_ps(peak[ch])));
                    }
                    x += 4;
                    continue;
                }
                end = x + 4;
            }
#endif
            for (; x < end; ++x) {
                const int i = row + x;
                if (solid[i]) {
                    continue;
                }
                float ui = u[i];
                float vi = v[i];
                float sp2 = ui * ui + vi * vi;
                if (sp2 > max_speed2) {
                    max_speed2 = sp2;
                }
                Stencil s = backtrace(solid, near_wall[i] != 0, x, y, ui, vi, dt);
                for (int ch = 0; ch < channels; ++ch) {
                    float dye = clamp_flush_dye(
                        interpolate_fast(f->dye0[ch], s) * f->cfg.dye_damp[ch], dye_floor, max_dye);
                    f->dye[ch][i] = dye;
                    if (dye > peak[ch]) {
                        peak[ch] = dye;
                    }
                }
            }
        }
    }
    for (int ch = 0; ch < channels; ++ch) {
        f->stats.max_dye[ch] = peak[ch];
    }
    f->stats.max_vel = sqrtf(max_speed2);
}

static void advect_scalars_safe(FluidState *f, float dt)
{
    int channels = f->cfg.active_channels;
    memcpy(f->dye0, f->dye, (size_t)channels * sizeof f->dye[0]);
    const uint8_t *near_wall = f->near_wall;
    const float dye_floor = dye_flush_floor(f->cfg.max_dye);
    double max_speed2 = 0;
    for (int y = 1; y < FLUID_H - 1; ++y) {
        for (int x = 1; x < FLUID_W - 1; ++x) {
            int i = x + y * FLUID_W;
            if (f->solid[i]) {
                continue;
            }
            double speed2 = (double)f->u[i] * f->u[i] + (double)f->v[i] * f->v[i];
            if (speed2 > max_speed2) {
                max_speed2 = speed2;
            }
            if (channels > 0) {
                Stencil s = backtrace(f->solid, near_wall[i] != 0, x, y, f->u[i], f->v[i], dt);
                for (int ch = 0; ch < channels; ++ch) {
                    float dye =
                        clamp_flush_dye(interpolate_safe(f->dye0[ch], s) * f->cfg.dye_damp[ch],
                                        dye_floor, f->cfg.max_dye);
                    f->dye[ch][i] = dye;
                    if (dye > f->stats.max_dye[ch]) {
                        f->stats.max_dye[ch] = dye;
                    }
                }
            }
        }
    }
    f->stats.max_vel = limit_magnitude(sqrt(max_speed2), FLT_MAX);
}

typedef struct {
#ifdef _WIN32
    LARGE_INTEGER t;
#else
    struct timespec t;
#endif
} FluidClock;

static FluidClock fluid_clock_now(void)
{
    FluidClock c;
#ifdef _WIN32
    if (!QueryPerformanceCounter(&c.t)) {
        c.t.QuadPart = 0;
    }
#else
    clock_gettime(CLOCK_MONOTONIC, &c.t);
#endif
    return c;
}

static double fluid_clock_elapsed_ms(FluidClock start, FluidClock end)
{
#ifdef _WIN32
    LARGE_INTEGER freq;
    if (!QueryPerformanceFrequency(&freq) || freq.QuadPart <= 0) {
        return 0.0;
    }
    return (double)(end.t.QuadPart - start.t.QuadPart) * 1000.0 / (double)freq.QuadPart;
#else
    return (double)(end.t.tv_sec - start.t.tv_sec) * 1000.0 +
           (double)(end.t.tv_nsec - start.t.tv_nsec) * 1e-6;
#endif
}

void fluid_step(FluidState *f, float dt)
{
    if (!f || !isfinite(dt) || dt <= 0) {
        return;
    }
    const FluidClock start = fluid_clock_now();
    if (!f->geometry_valid) {
        prepare_geometry(f->solid, f->inv_neighbors, f->inv_rb, f->near_wall);
        f->geometry_valid = 1;
    }
    f->stats = (FluidStats){0};

    const bool fast_vel = f->cfg.max_vel <= k_fast_field_limit &&
                          f->cfg.vorticity_eps <= k_fast_eps_limit && dt <= k_fast_dt_limit;
    const bool fast_dye = f->cfg.max_dye <= k_fast_field_limit;

    if (fast_vel) {
        confine_fast(f, dt);
        project_fast(f);
        advect_velocity_fast(f, dt);
        project_fast(f);
    } else {
        confine_safe(f, dt);
        project_safe(f);
        advect_velocity_safe(f, dt);
        project_safe(f);
    }

    if (fast_vel && fast_dye) {
        advect_scalars_fast(f, dt);
    } else {
        advect_scalars_safe(f, dt);
    }

    ++f->steps;
    f->mut_borrow_depth = 0;
    ++f->mutation_rev;
    const FluidClock end = fluid_clock_now();
    f->stats.solve_ms = fluid_clock_elapsed_ms(start, end);
}
