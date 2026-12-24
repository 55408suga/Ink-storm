#include "render_rules.h"

#include <math.h>
#include <stddef.h>
#ifdef __SSE2__
#include <emmintrin.h>
#endif

enum { POLYLINE_MIN_STEPS = 2, POLYLINE_MAX_STEPS = 24 };

int render_polyline_segment_steps(float seg_len)
{
    const float d = isfinite(seg_len) && seg_len > 0.0f ? seg_len : 0.0f;
    const int n = (int)ceilf(fminf(d, 4.0f * (float)POLYLINE_MAX_STEPS) / 4.0f);
    return n < POLYLINE_MIN_STEPS ? POLYLINE_MIN_STEPS : n;
}

static float clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

static float smooth(float lo, float hi, float x)
{
    const float t = clamp01((x - lo) / (hi - lo));
    return t * t * (3.0f - 2.0f * t);
}

static RenderRgba mix(RenderRgba a, RenderRgba b, float t)
{
    const float u = clamp01(t);
    return (RenderRgba){a.r + (b.r - a.r) * u, a.g + (b.g - a.g) * u, a.b + (b.b - a.b) * u,
                        a.a + (b.a - a.a) * u};
}

BgKey render_bg_key(bool combat_world, int32_t act_index)
{
    if (!combat_world) {
        return (BgKey){.kind = BG_LOBBY, .act_index = 0};
    }
    return (BgKey){.kind = BG_ACT, .act_index = act_index >= 0 ? act_index : 0};
}

bool render_bg_key_equal(BgKey a, BgKey b)
{
    return a.kind == b.kind && a.act_index == b.act_index;
}

bool render_fluid_use_gpu(bool post_enabled, unsigned int fluid_shader_id,
                          unsigned int paper_tex_id)
{
    return post_enabled && fluid_shader_id != 0u && paper_tex_id != 0u;
}

static unsigned char encode_density(float value, float max_dye)
{
    if (!(value > 0.0f)) {
        return 0u;
    }
    /* Divide instead of multiplying by 1 / max_dye: a tiny max_dye makes the reciprocal infinite.
     */
    const float ratio = value / max_dye;
    const float n = isfinite(ratio) ? clamp01(ratio) : 1.0f;
    return (unsigned char)(sqrtf(n) * 255.0f + 0.5f);
}

#ifdef __SSE2__
/* Same operations as encode_density, which SSE2 rounds identically. */
static __m128i encode_density4(const float *value, float max_dye)
{
    const __m128 v = _mm_loadu_ps(value);
    const __m128 ratio = _mm_min_ps(_mm_div_ps(v, _mm_set1_ps(max_dye)), _mm_set1_ps(1.0f));
    const __m128 texel =
        _mm_add_ps(_mm_mul_ps(_mm_sqrt_ps(ratio), _mm_set1_ps(255.0f)), _mm_set1_ps(0.5f));
    const __m128 visible = _mm_cmpgt_ps(v, _mm_setzero_ps());
    return _mm_and_si128(_mm_cvttps_epi32(texel), _mm_castps_si128(visible));
}

static int solid_texel(uint8_t solid) { return solid != 0u ? (int)0xff000000u : 0; }
#endif

void render_fluid_encode_field(const FluidState *f, unsigned char *rgba)
{
    if (f == NULL || rgba == NULL) {
        return;
    }
    const float *ink = fluid_channel_const(f, 0);
    const float *fire = fluid_channel_const(f, 1);
    const float *storm = fluid_channel_const(f, 2);
    const uint8_t *solid = fluid_solid_const(f);
    const float max_dye = isfinite(f->cfg.max_dye) && f->cfg.max_dye > 0.0f ? f->cfg.max_dye : 1.0f;
    int i = 0;
#ifdef __SSE2__
    /* sqrtf keeps errno, which stops the compiler from vectorizing the scalar loop below. */
    for (; i + 4 <= FLUID_N; i += 4) {
        const __m128i r = encode_density4(ink + i, max_dye);
        const __m128i g = _mm_slli_epi32(encode_density4(fire + i, max_dye), 8);
        const __m128i b = _mm_slli_epi32(encode_density4(storm + i, max_dye), 16);
        const __m128i a = _mm_setr_epi32(solid_texel(solid[i]), solid_texel(solid[i + 1]),
                                         solid_texel(solid[i + 2]), solid_texel(solid[i + 3]));
        _mm_storeu_si128((__m128i *)(void *)(rgba + (size_t)i * 4u),
                         _mm_or_si128(_mm_or_si128(r, g), _mm_or_si128(b, a)));
    }
#endif
    for (; i < FLUID_N; ++i) {
        unsigned char *px = rgba + (size_t)i * 4u;
        px[0] = encode_density(ink[i], max_dye);
        px[1] = encode_density(fire[i], max_dye);
        px[2] = encode_density(storm[i], max_dye);
        px[3] = solid[i] != 0u ? 255u : 0u;
    }
}

float render_fluid_decode_channel(unsigned char texel, float max_dye)
{
    const float n = (float)texel / 255.0f;
    return n * n * max_dye;
}

RenderRgba render_fluid_ink_curve(const RenderFluidPalette *pal, float ink, float grad)
{
    if (pal == NULL || !(ink >= 0.05f)) {
        return (RenderRgba){1.0f, 1.0f, 1.0f, 0.0f};
    }
    const float pale = smooth(0.05f, 0.25f, ink);
    const float heavy = smooth(0.25f, 0.50f, ink);
    const float dense = smooth(0.25f, 0.80f, ink);
    RenderRgba tone = mix(pal->sumi_clear, pal->sumi_light, pale);
    tone = mix(tone, pal->sumi_heavy, heavy);
    tone = mix(tone, pal->sumi_dark, smooth(0.50f, 0.72f, ink));
    tone = mix(tone, pal->sumi_scorch, smooth(0.72f, 0.80f, ink));

    /* Pooling stops where the tone reaches sumi_heavy, so mixing towards it only ever darkens. */
    const float pool =
        smooth(0.02f, 0.45f, (isfinite(grad) ? grad : 0.0f) * 0.55f) * (1.0f - heavy);
    tone = mix(tone, pal->sumi_heavy, pool * 0.60f);
    tone.a = 0.15f + 0.30f * pale + 0.47f * dense + 0.28f * pool;
    return tone;
}

RenderRgba render_fluid_cpu_ink(const RenderFluidPalette *pal, float ink, float grad)
{
    const RenderRgba t = render_fluid_ink_curve(pal, ink, grad);
    return (RenderRgba){1.0f + (t.r - 1.0f) * t.a, 1.0f + (t.g - 1.0f) * t.a,
                        1.0f + (t.b - 1.0f) * t.a, 1.0f};
}

RenderRgba render_fluid_cpu_elem(const RenderFluidPalette *pal, float fire, float storm)
{
    const RenderRgba clear = {0.0f, 0.0f, 0.0f, 0.0f};
    if (pal == NULL) {
        return clear;
    }
    const float f = isfinite(fire) ? fmaxf(fire, 0.0f) : 0.0f;
    const float s = isfinite(storm) ? fmaxf(storm, 0.0f) : 0.0f;
    const float af = smooth(0.05f, 0.50f, f) * 0.88f;
    const float as = smooth(0.05f, 0.46f, s) * 0.88f;
    const float sum = af + as;
    if (sum <= 1e-4f) {
        return clear;
    }
    const RenderRgba fire_c = mix(pal->shu, pal->shu_hot, smooth(0.32f, 0.95f, f));
    const RenderRgba storm_c = mix(pal->ao, pal->ao_hot, smooth(0.30f, 0.90f, s));
    RenderRgba c = mix(storm_c, fire_c, af / sum);
    /* Where fire and storm overlap the glow turns gold instead of one hiding the other. */
    const float gold = smooth(0.0f, 0.55f, fminf(af, as)) * 0.75f;
    c = mix(c, pal->kin_hot, gold);
    const float a = 1.0f - (1.0f - af) * (1.0f - as);
    return (RenderRgba){c.r * a, c.g * a, c.b * a, a};
}

static float usable_length(float len) { return isfinite(len) && len > 0.0f ? len : 0.0f; }

static int plan_by_arc_length(const float *seg_len, int segs, int budget, RenderPolySample *out)
{
    double total = 0.0;
    for (int s = 0; s < segs; ++s) {
        total += usable_length(seg_len[s]);
    }
    if (!(total > 0.0)) {
        for (int k = 0; k < budget; ++k) {
            out[k] = (RenderPolySample){(int32_t)(((long long)k * segs) / budget), 0.0f};
        }
        return budget;
    }
    int s = 0;
    double seg_start = 0.0;
    for (int k = 0; k < budget; ++k) {
        const double target = total * (double)k / (double)budget;
        while (s < segs - 1 && seg_start + usable_length(seg_len[s]) <= target) {
            seg_start += usable_length(seg_len[s]);
            ++s;
        }
        const double len = usable_length(seg_len[s]);
        const double t = len > 0.0 ? (target - seg_start) / len : 0.0;
        out[k] = (RenderPolySample){(int32_t)s, (float)(t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t))};
    }
    return budget;
}

int render_polyline_plan(const float *seg_len, int segs, int cap, RenderPolySample *out)
{
    if (seg_len == NULL || out == NULL || segs <= 0 || cap < 2) {
        return 0;
    }
    const int budget = cap - 1;
    if (segs >= budget) {
        return plan_by_arc_length(seg_len, segs, budget, out);
    }
    int total = 0;
    for (int s = 0; s < segs; ++s) {
        total += render_polyline_segment_steps(seg_len[s]);
    }
    /* Every segment keeps its start sample; any spare budget is shared in proportion to demand. */
    const int spare = budget - segs;
    const int demand = total - segs;
    int n = 0;
    for (int s = 0; s < segs; ++s) {
        int steps = render_polyline_segment_steps(seg_len[s]);
        if (total > budget) {
            steps = 1 + (int)(((long long)(steps - 1) * spare) / demand);
        }
        for (int k = 0; k < steps; ++k) {
            out[n++] = (RenderPolySample){(int32_t)s, (float)k / (float)steps};
        }
    }
    return n;
}

void render_rain_advance(float *phase_x, float *phase_y, float dt)
{
    if (phase_x == NULL || phase_y == NULL || !isfinite(dt) || dt <= 0.0f) {
        return;
    }
    float px = isfinite(*phase_x) ? *phase_x : 0.0f;
    float py = isfinite(*phase_y) ? *phase_y : 0.0f;
    px = fmodf(px + dt * 60.0f * 0.45f, RENDER_RAIN_PERIOD_X);
    py = fmodf(py + dt * 60.0f, RENDER_RAIN_PERIOD_Y);
    if (px < 0.0f) {
        px += RENDER_RAIN_PERIOD_X;
    }
    if (py < 0.0f) {
        py += RENDER_RAIN_PERIOD_Y;
    }
    *phase_x = px;
    *phase_y = py;
}

void render_rain_streak_pos(int streak_idx, float phase_x, float phase_y, float *out_x,
                            float *out_y)
{
    if (out_x == NULL || out_y == NULL) {
        return;
    }
    const float bx = fmodf((float)streak_idx * 88.0f + phase_x, RENDER_RAIN_PERIOD_X) - 30.0f;
    const float by = fmodf((float)(streak_idx * 137 % 720) + phase_y, RENDER_RAIN_PERIOD_Y) - 40.0f;
    *out_x = bx;
    *out_y = by;
}

bool render_fluid_cache_matches(const FluidUploadCache *cache, const FluidState *f, bool gpu_path)
{
    if (cache == NULL || f == NULL || !cache->valid || fluid_has_open_mut_borrow(f)) {
        return false;
    }
    return cache->field_ptr == f && cache->steps == f->steps &&
           cache->mutation_rev == f->mutation_rev && cache->solid_rev == f->solid_rev &&
           cache->pristine == fluid_is_pristine(f) && cache->dims_key == RENDER_FLUID_DIMS_KEY &&
           cache->max_dye == f->cfg.max_dye && cache->gpu_path == gpu_path;
}

bool render_skill_pip_ready(bool charge_ready, float ink, float cost)
{
    return charge_ready && isfinite(ink) && isfinite(cost) && ink >= cost;
}

RenderViewport render_viewport_fit(int target_w, int target_h)
{
    const float lw = (float)INK_SCREEN_W;
    const float lh = (float)INK_SCREEN_H;
    if (target_w <= 0 || target_h <= 0) {
        return (RenderViewport){.x = 0.0f, .y = 0.0f, .w = lw, .h = lh, .scale = 1.0f};
    }
    const float tw = (float)target_w;
    const float th = (float)target_h;
    const float sx = tw / lw;
    const float sy = th / lh;
    const float scale = sx < sy ? sx : sy;
    const float w = lw * scale;
    const float h = lh * scale;
    return (RenderViewport){
        .x = (tw - w) * 0.5f,
        .y = (th - h) * 0.5f,
        .w = w,
        .h = h,
        .scale = scale,
    };
}

void render_window_to_logical(RenderViewport vp, float win_x, float win_y, float *out_x,
                              float *out_y)
{
    float lx = 0.0f;
    float ly = 0.0f;
    if (isfinite(vp.scale) && vp.scale > 1e-6f && isfinite(vp.x) && isfinite(vp.y) &&
        isfinite(win_x) && isfinite(win_y)) {
        lx = (win_x - vp.x) / vp.scale;
        ly = (win_y - vp.y) / vp.scale;
    }
    if (out_x != NULL) {
        *out_x = lx;
    }
    if (out_y != NULL) {
        *out_y = ly;
    }
}

static int clamp_i(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

RenderScissor render_scissor_from_logical(RenderViewport vp, float lx, float ly, float lw, float lh,
                                          int target_w, int target_h)
{
    if (target_w <= 0 || target_h <= 0 || !isfinite(vp.scale) || vp.scale <= 1e-6f ||
        !isfinite(vp.x) || !isfinite(vp.y) || !isfinite(lx) || !isfinite(ly) || !isfinite(lw) ||
        !isfinite(lh) || lw <= 0.0f || lh <= 0.0f) {
        return (RenderScissor){0, 0, 0, 0};
    }
    const float x0_l = fmaxf(0.0f, lx);
    const float y0_l = fmaxf(0.0f, ly);
    const float x1_l = fminf((float)INK_SCREEN_W, lx + lw);
    const float y1_l = fminf((float)INK_SCREEN_H, ly + lh);
    if (x1_l <= x0_l || y1_l <= y0_l) {
        return (RenderScissor){0, 0, 0, 0};
    }
    const int sx0 = clamp_i((int)floorf(vp.x + x0_l * vp.scale), 0, target_w);
    const int sy0 = clamp_i((int)floorf(vp.y + y0_l * vp.scale), 0, target_h);
    const int sx1 = clamp_i((int)ceilf(vp.x + x1_l * vp.scale), 0, target_w);
    const int sy1 = clamp_i((int)ceilf(vp.y + y1_l * vp.scale), 0, target_h);
    return (RenderScissor){
        .x = sx0,
        .y = sy0,
        .w = sx1 > sx0 ? sx1 - sx0 : 0,
        .h = sy1 > sy0 ? sy1 - sy0 : 0,
    };
}
