#include "roguelike/omens.h"

#include <stddef.h>

bool omens_offer_due(const GameState *g, int32_t next_wave_index)
{
    (void)g;
    (void)next_wave_index;
    return false;
}

void omens_generate_offer(GameState *g) { (void)g; }

bool omens_pick(GameState *g, int32_t choice_index)
{
    (void)g;
    (void)choice_index;
    return false;
}

void omens_on_wave_clear(GameState *g)
{
    if (g != NULL) {
        g->run.omen = OMEN_CALM;
    }
}
