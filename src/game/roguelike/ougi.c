#include "roguelike/ougi.h"

#include <stddef.h>

bool roguelike_grant_ougi(GameState *g, OugiId id)
{
    if (g == NULL || (unsigned)id >= (unsigned)OUGI_COUNT || game_has_ougi(g, id)) {
        return false;
    }
    g->run.ougi_mask |= UINT32_C(1) << (unsigned)id;
    roguelike_recompute_modifiers(g);
    return true;
}

void ougi_apply_modifiers(const GameState *g, RunModifiers *mods)
{
    (void)g;
    (void)mods;
}

void ougi_on_cyclone(GameState *g, float x, float y)
{
    (void)g;
    (void)x;
    (void)y;
}

void ougi_on_kill(GameState *g, EntityId victim, float x, float y, uint32_t dmg_flags)
{
    (void)g;
    (void)victim;
    (void)x;
    (void)y;
    (void)dmg_flags;
}

void ougi_on_reaction(GameState *g, ReactionKind kind, float x, float y, float intensity)
{
    (void)g;
    (void)kind;
    (void)x;
    (void)y;
    (void)intensity;
}

void ougi_on_tick(GameState *g, float dt)
{
    (void)g;
    (void)dt;
}
