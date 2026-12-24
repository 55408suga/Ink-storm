#include "ink_prims.h"
#include "render_internal.h"
#include "vfx_internal.h"
#include "vfx_rules.h"

#include "core.h"

#include <math.h>

void vfx_ougi_consume(RenderState *r, const GameState *g, const GameEvent *ev)
{
    (void)g;
    if (ev->value < 0 || ev->value >= OUGI_COUNT || r->ougi_callout_cd[ev->value] > 0.0f) {
        return;
    }
    r->ougi_callout_cd[ev->value] = 5.0f;
    vfx_push_callout(r, text_ougi_name((OugiId)ev->value), 0, ev->x, ev->y - 48.0f, PAL_KIN, true,
                     1.20f);
}

void vfx_ougi_update(RenderState *r, const GameState *g, VfxScene *s)
{
    (void)r;
    (void)g;
    (void)s;
}

void vfx_ougi_draw(RenderState *r, const GameState *g, const VfxScene *s, bool ground)
{
    (void)r;
    (void)g;
    (void)s;
    (void)ground;
}
