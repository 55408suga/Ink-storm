#include "frame_clock.h"

#include "core.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>

enum { MAX_DISPLAY_HZ = 240, MAX_TICKS_PER_FRAME = 15 };

static const double k_max_frame_dt = 0.25;
/* A frame counts as one refresh until it is this far off, because the pacer makes up any delay
 * shorter than that with the frames right after it. A narrower band would answer the same delay
 * twice: a double tick now and an empty frame during the catch-up. */
static const double k_slip_band = 0.9;
/* Bleeds off a constant rate mismatch of up to about 1 % (59.94 Hz against 60) instead of letting
 * it build up into a periodic double tick. */
static const double k_slip_keep = 63.0 / 64.0;
static const double k_phase_eps = 1e-6;

int frame_display_hz(int monitor_hz)
{
    if (monitor_hz <= INK_TICK_HZ + 2) {
        return INK_TICK_HZ;
    }
    return monitor_hz > MAX_DISPLAY_HZ ? MAX_DISPLAY_HZ : monitor_hz;
}

void frame_clock_init(FrameClock *c, int display_hz)
{
    if (c != NULL) {
        c->display_hz = display_hz > 0 ? (double)display_hz : (double)INK_TICK_HZ;
        frame_clock_reset(c);
    }
}

void frame_clock_reset(FrameClock *c)
{
    if (c != NULL) {
        c->slip = 0.0;
        c->lead = 0.0;
    }
}

int frame_clock_advance(FrameClock *c, double frame_dt)
{
    if (c == NULL || !isfinite(frame_dt) || frame_dt < 0.0) {
        return 0;
    }
    const double dt = frame_dt > k_max_frame_dt ? k_max_frame_dt : frame_dt;
    const double elapsed = c->slip + dt * c->display_hz;
    const double refreshes =
        fabs(elapsed - 1.0) <= k_slip_band ? 1.0 : fmax(floor(elapsed + 0.5), 0.0);
    c->slip = (elapsed - refreshes) * k_slip_keep;

    c->lead -= refreshes * (double)INK_TICK_HZ / c->display_hz;
    int ticks = 0;
    while (c->lead < -k_phase_eps && ticks < MAX_TICKS_PER_FRAME) {
        c->lead += 1.0;
        ++ticks;
    }
    if (c->lead < k_phase_eps) {
        c->lead = 0.0;
    }
    return ticks;
}

float frame_clock_alpha(const FrameClock *c) { return c != NULL ? (float)(1.0 - c->lead) : 1.0f; }

void frame_pacer_init(FramePacer *p, int display_hz)
{
    if (p != NULL) {
        p->period_s = 1.0 / (display_hz > 0 ? (double)display_hz : (double)INK_TICK_HZ);
        p->due_s = 0.0;
    }
}

int frame_pacer_target_fps(FramePacer *p, double frame_start_s)
{
    if (p == NULL) {
        return INK_TICK_HZ;
    }
    const double next = p->due_s + p->period_s;
    /* Once a whole period is lost, rushing frames out to regain it would only add judder. */
    const double late = frame_start_s + p->period_s - next;
    const bool on_grid =
        late > -p->period_s * (1.0 - k_slip_band) && late < p->period_s * k_slip_band;
    p->due_s = on_grid ? next : frame_start_s + p->period_s;
    const double fps = 1.0 / (p->due_s - frame_start_s);
    return fps < 1000.0 ? (int)(fps + 0.5) : 1000;
}
