#include "player/enso.h"

#include <stddef.h>
#include <string.h>

void enso_reset(GameState *g)
{
    if (g != NULL) {
        memset(&g->enso, 0, sizeof g->enso);
    }
}

void enso_step(GameState *g, float px, float py, float x, float y, bool painting)
{
    (void)g;
    (void)px;
    (void)py;
    (void)x;
    (void)y;
    (void)painting;
}
