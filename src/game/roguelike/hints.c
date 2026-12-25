#include "roguelike/hints.h"

#include "core.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

static const float k_enso_hint_cluster_px = 110.0f;
static const int32_t k_just_hint_deflects = 4;

static bool hint_already_triggered(const GameState *g, HintId id)
{
    return (g->internal.triggered_hints_mask & (UINT32_C(1) << (uint32_t)id)) != 0;
}

static void trigger_hint_once(GameState *g, HintId id, float x, float y)
{
    const uint32_t bit = UINT32_C(1) << (uint32_t)id;
    if ((g->internal.triggered_hints_mask & bit) != 0) {
        return;
    }
    g->internal.triggered_hints_mask |= bit;
    (void)game_push_event(g, (GameEvent){
                                 .type = EV_HINT_TRIGGER,
                                 .x = x,
                                 .y = y,
                                 .value = (int32_t)id,
                                 .flags = 0,
                             });
}

/* 鹿威し waits until ink first reaches a spout or Wave 2, so it never competes with the opening
 * controls hint. 鳥居 waits for a returned shot, the only thing a gate reacts to. */
static void check_stage_mechanism_hints(GameState *g)
{
    const bool want_spout = !hint_already_triggered(g, HINT_SHISHIODOSHI);
    const bool want_torii = !hint_already_triggered(g, HINT_TORII);
    if (!want_spout && !want_torii) {
        return;
    }
    const GimmickComp *spout = NULL;
    const TransformComp *spout_tr = NULL;
    const TransformComp *gate_tr = NULL;
    bool returned_shot = false;
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        const GimmickComp *gim = game_gimmick(g, id);
        const ProjComp *proj = game_proj(g, id);
        if (gim != NULL && gim->kind == (int32_t)GIMMICK_SHISHIODOSHI &&
            (spout == NULL || gim->param_a > spout->param_a)) {
            spout = gim;
            spout_tr = game_transform(g, id);
        } else if (gim != NULL && gim->kind == (int32_t)GIMMICK_TORII_GATE) {
            gate_tr = game_transform(g, id);
        }
        returned_shot = returned_shot || (proj != NULL && proj->deflected);
    }
    if (want_spout && spout_tr != NULL &&
        (spout->param_a >= 0.12f || (g->run.wave_index >= 1 && g->phase_t >= 3.0f))) {
        trigger_hint_once(g, HINT_SHISHIODOSHI, spout_tr->x, spout_tr->y);
    }
    if (want_torii && gate_tr != NULL && returned_shot) {
        trigger_hint_once(g, HINT_TORII, gate_tr->x, gate_tr->y);
    }
}

/* Three or more foes that one ordinary loop could take in, away from the first wave's basics. */
static void check_enso_hint(GameState *g)
{
    if (hint_already_triggered(g, HINT_ENSO) || (g->run.act_index == 0 && g->run.wave_index == 0)) {
        return;
    }
    GameVec2 foes[32];
    int32_t n = 0;
    const int32_t cap = (int32_t)(sizeof foes / sizeof foes[0]);
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw && n < cap; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index != ECS_INVALID_INDEX && game_enemy_is_targetable(g, id)) {
            const TransformComp *tr = game_transform(g, id);
            foes[n++] = (GameVec2){tr->x, tr->y};
        }
    }
    for (int32_t i = 0; i < n; ++i) {
        int32_t near = 0;
        float mx = 0.0f;
        float my = 0.0f;
        for (int32_t j = 0; j < n; ++j) {
            if (hypotf(foes[j].x - foes[i].x, foes[j].y - foes[i].y) <= k_enso_hint_cluster_px) {
                ++near;
                mx += foes[j].x;
                my += foes[j].y;
            }
        }
        if (near >= 3) {
            trigger_hint_once(g, HINT_ENSO, mx / (float)near, my / (float)near);
            return;
        }
    }
}

static void check_just_deflect_hint(GameState *g, float sx, float sy)
{
    const RunStats *stats = &g->run.stats;
    if (hint_already_triggered(g, HINT_JUST_DEFLECT) ||
        stats->deflects - stats->just_deflects < k_just_hint_deflects) {
        return;
    }
    const uint32_t hw = g->ecs.high_water;
    for (uint32_t i = 0; i < hw; ++i) {
        const EntityId id = ecs_entity_at(&g->ecs, i);
        if (id.index == ECS_INVALID_INDEX) {
            continue;
        }
        const ProjComp *proj = game_proj(g, id);
        const TransformComp *tr = game_transform(g, id);
        if (proj != NULL && tr != NULL && !proj->deflected && !tr->dissolving &&
            hypotf(tr->x - sx, tr->y - sy) <= GAME_JUST_RING_PX) {
            trigger_hint_once(g, HINT_JUST_DEFLECT, tr->x, tr->y);
            return;
        }
    }
}

void hints_check_tick(GameState *g)
{
    if (g == NULL || g->phase != RUN_PHASE_PLAYING) {
        return;
    }

    const float sx = g->shrine_count > 0 ? g->shrines[0].x : (float)INK_SCREEN_W * 0.5f;
    const float sy = g->shrine_count > 0 ? g->shrines[0].y : (float)INK_SCREEN_H * 0.5f;

    if (!hint_already_triggered(g, HINT_STROKE) && g->run.act_index == 0 &&
        g->run.wave_index == 0) {
        trigger_hint_once(g, HINT_STROKE, sx, sy);
    }

    const bool need_fireball = !hint_already_triggered(g, HINT_CYCLONE_FIREBALL);
    const bool need_umbrella = !hint_already_triggered(g, HINT_GALE_UMBRELLA);
    if (need_fireball || need_umbrella) {
        const uint32_t hw = g->ecs.high_water;
        for (uint32_t i = 0; i < hw; ++i) {
            const EntityId id = ecs_entity_at(&g->ecs, i);
            if (id.index == ECS_INVALID_INDEX) {
                continue;
            }
            const TransformComp *tr = game_transform(g, id);
            if (tr == NULL || tr->dissolving) {
                continue;
            }
            if (!hint_already_triggered(g, HINT_CYCLONE_FIREBALL)) {
                const ProjComp *proj = game_proj(g, id);
                if (proj != NULL && !proj->deflected && proj->kind == PROJ_FIREBALL) {
                    trigger_hint_once(g, HINT_CYCLONE_FIREBALL, tr->x, tr->y);
                }
            }
            if (!hint_already_triggered(g, HINT_GALE_UMBRELLA)) {
                const EnemyComp *en = game_enemy(g, id);
                if (en != NULL && en->def_id == ENEMY_UMBRELLA) {
                    trigger_hint_once(g, HINT_GALE_UMBRELLA, tr->x, tr->y);
                }
            }
            if (hint_already_triggered(g, HINT_CYCLONE_FIREBALL) &&
                hint_already_triggered(g, HINT_GALE_UMBRELLA)) {
                break;
            }
        }
    }

    if (!hint_already_triggered(g, HINT_INK_REGEN) && g->player.ink < 20.0f) {
        trigger_hint_once(g, HINT_INK_REGEN, g->player.cursor_x, g->player.cursor_y);
    }

    check_enso_hint(g);
    check_just_deflect_hint(g, sx, sy);

    const int32_t ev_n = g->event_count;
    for (int32_t i = 0; i < ev_n; ++i) {
        const GameEvent *ev = &g->events[i];
        switch (ev->type) {
        case EV_IGNITE:
            trigger_hint_once(g, HINT_REACT_BLAZING, ev->x, ev->y);
            break;
        case EV_STORM_ZAP:
            if ((ev->flags & EVF_STORM_FLUID_TEMPEST) != 0u) {
                trigger_hint_once(g, HINT_REACT_TEMPEST, ev->x2, ev->y2);
            }
            break;
        case EV_THUNDERBURST:
            trigger_hint_once(g, HINT_REACT_THUNDERBURST, ev->x, ev->y);
            break;
        case EV_CATACLYSM:
            trigger_hint_once(g, HINT_REACT_CATACLYSM, ev->x, ev->y);
            break;
        case EV_TREASURE:
            if (ev->value == (int32_t)TREASURE_EV_APPEAR) {
                trigger_hint_once(g, HINT_TREASURE, ev->x, ev->y);
            }
            break;
        default:
            break;
        }
    }
    check_stage_mechanism_hints(g);
}

void hints_check_offer(GameState *g)
{
    if (g == NULL) {
        return;
    }
    const RewardOffer *offer = &g->run.reward;
    if (offer->kind == REWARD_KIND_OMEN) {
        trigger_hint_once(g, HINT_OMEN, 0.0f, 0.0f);
    } else if (offer->kind == REWARD_KIND_UPGRADE && offer->choice_is_ougi[0]) {
        trigger_hint_once(g, HINT_OUGI, 0.0f, 0.0f);
    }
}
