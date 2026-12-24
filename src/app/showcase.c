#include "showcase.h"

#include "core.h"
#include "demo.h"
#include "enemies/boss_break.h"
#include "enemies/enemy_defs.h"
#include "paths.h"
#include "raylib.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

enum {
    SHOWCASE_DATE = 20260601,
    SHOWCASE_REWARD_SUBS = 7,
    SHOWCASE_LOBBY_SUBS = 2 + GUIDE_SLIDE_COUNT + 2,
    SHOWCASE_RESULT_SUBS = 3,
    SHOWCASE_OVERHAUL_PAGE = 7,
    SHOWCASE_OVERHAUL_SUBS = 7
};

static int showcase_mkdir(const char *path)
{
#ifdef _WIN32
    return _mkdir(path);
#else
    return mkdir(path, 0755);
#endif
}

static void paint_fluid_blob(FluidState *f, int ch, float cx, float cy, float rx, float ry,
                             float peak)
{
    if (rx <= 0.1f || ry <= 0.1f) {
        return;
    }
    float *chan = fluid_channel_mut(f, ch);
    if (chan == NULL) {
        return;
    }
    for (int y = 1; y < FLUID_H - 1; ++y) {
        for (int x = 1; x < FLUID_W - 1; ++x) {
            const float dx = ((float)x - cx) / rx;
            const float dy = ((float)y - cy) / ry;
            const float d2 = dx * dx + dy * dy;
            if (d2 < 1.0f) {
                const float falloff = 1.0f - d2;
                const float v = peak * falloff * (0.75f + 0.25f * falloff);
                if (v > chan[y * FLUID_W + x]) {
                    chan[y * FLUID_W + x] = v;
                }
            }
        }
    }
    fluid_end_mut_borrow(f);
}

static void populate_demo_meta(MetaState *m)
{
    meta_init_default(m);
    m->ink_crystals = 420;
    m->upgrade_lv[META_UPG_SHRINE_HP] = 2;
    m->upgrade_lv[META_UPG_INK_MAX] = 1;
    m->upgrade_lv[META_UPG_REROLLS] = 1;
    m->upgrade_lv[META_UPG_INK_REGEN] = 1;
    m->unlocked_relic_mask = (UINT64_C(1) << 0) | (UINT64_C(1) << 2);
    m->best_act = 5;
    m->best_score = 48250;
    m->runs_played = 12;
    m->clears = 3;
    m->rank_cleared = 3;
    m->rank_selected = 2;
    m->brush_best_score[BRUSH_STYLE_HEAVY] = 48250;
    m->brush_best_score[BRUSH_STYLE_EMBER] = 21400;
    m->brush_rank_cleared[BRUSH_STYLE_HEAVY] = 3;
    m->goals_done_mask = 0x3fu | (1u << META_GOAL_DARUMA) | (1u << META_GOAL_OUGI_FIRST);
    m->goal_value[META_GOAL_KILLS] = 812;
    m->goal_value[META_GOAL_CHAIN] = 17;
    m->goal_value[META_GOAL_ENSO_FIVE] = 4;
    m->goal_value[META_GOAL_JUST_RUN] = 7;
    m->yokai_mask = 0x67ffu;
    m->ougi_mask = 0x9u;
    m->omen_mask = 0x16u;
    m->daily_date = SHOWCASE_DATE;
    m->daily_best = 18600;
    m->daily_tries = 2;
    m->daily_days = 4;
}

static void spawn_showcase_gimmick(GameState *g, int32_t kind, int32_t elem_kind, float x, float y,
                                   float rad, float timer)
{
    const EntityId gid = game_spawn_entity(g, COMP_TRANSFORM | COMP_GIMMICK);
    TransformComp *tr = game_transform_mut(g, gid);
    GimmickComp *gm = game_gimmick_mut(g, gid);
    if (tr != NULL) {
        tr->x = x;
        tr->y = y;
        tr->radius = rad;
    }
    if (gm != NULL) {
        gm->kind = kind;
        gm->elem_kind = elem_kind;
        gm->timer = timer;
    }
}

static void populate_p2_entities_showcase(GameState *g, RenderState *r, UiView *ui)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(2026));
    game_init(g, &cfg);
    g->phase = RUN_PHASE_PLAYING;
    g->phase_t = 5.0f;
    g->run.act_index = 3; /* Act 4 (Endless Loop 1): Act 1 scenery + 20 gold sunago flecks */
    g->run.endless_loop = 1;
    g->run.wave_index = GAME_BOSS_WAVE_INDEX;
    g->run.score = 42900;
    g->run.chain = 6;
    g->run.chain_t = 2.4f;
    g->player.ink = 98.0f;
    g->player.ink_max = GAME_BASE_INK_MAX;
    g->player.surge_t = 2.5f;
    g->player.cursor_x = 128.0f;
    g->player.cursor_y = 148.0f;
    g->player.cyclone_cd = 0.0f;
    g->player.cyclone_cd_total = 20.0f;
    g->player.gale_max_charges = 2;
    g->player.gale_charges = 1;
    g->player.gale_cd = 0.35f;
    g->player.gale_cd_total = 0.70f;
    if (ui != NULL) {
        ui->cursor_scale = 125;
    }

    g->shrine_count = 1;
    g->shrines[0].x = 112.0f;
    g->shrines[0].y = 336.0f;
    g->shrines[0].hp = 9;
    g->shrines[0].max_hp = 11;

    /* Ofuda Fox: idle + windup with orbiting talismans */
    const EntityId fox1 = game_debug_spawn_enemy(g, ENEMY_OFUDA_FOX, 236.0f, 152.0f);
    if (game_health_mut(g, fox1) != NULL) {
        game_health_mut(g, fox1)->flash_t = 0.0f;
    }
    const EntityId fox2 = game_debug_spawn_enemy(g, ENEMY_OFUDA_FOX, 356.0f, 152.0f);
    if (game_enemy_mut(g, fox2) != NULL) {
        game_enemy_mut(g, fox2)->windup = 0.85f;
    }
    if (game_health_mut(g, fox2) != NULL) {
        game_health_mut(g, fox2)->flash_t = 0.0f;
    }

    /* Ally shielded by Ofuda Barrier (StatusComp.barrier_t > 0) */
    const EntityId shielded = game_debug_spawn_enemy(g, ENEMY_STONE_ONI, 296.0f, 274.0f);
    if (game_status_mut(g, shielded) != NULL) {
        game_status_mut(g, shielded)->barrier_t = 3.6f;
    }
    if (game_health_mut(g, shielded) != NULL) {
        game_health_mut(g, shielded)->flash_t = 0.0f;
    }

    /* Homing Ofuda projectiles: clean + flying over fire blob (crimson scorched edge) */
    const EntityId of1 =
        game_debug_spawn_projectile(g, PROJ_HOMING_OFUDA, 238.0f, 412.0f, 140.0f, -24.0f);
    ProjComp *op1 = game_proj_mut(g, of1);
    if (op1 != NULL) {
        op1->trail_n = 8;
        for (int t = 0; t < 8; ++t) {
            op1->trail[t] = (GameVec2){238.0f - (float)(7 - t) * 7.0f, 412.0f + (float)(7 - t)};
        }
    }
    const EntityId of2 =
        game_debug_spawn_projectile(g, PROJ_HOMING_OFUDA, 404.0f, 412.0f, 140.0f, 0.0f);
    ProjComp *op2 = game_proj_mut(g, of2);
    if (op2 != NULL) {
        op2->trail_n = 8;
        for (int t = 0; t < 8; ++t) {
            op2->trail[t] = (GameVec2){404.0f - (float)(7 - t) * 7.0f, 412.0f};
        }
    }

    /* Multi-part Ippitsu-Ryu with 64-pt RyuBodyState.trail, 2 live orbs + 1 broken orb */
    const EntityId ryu = game_debug_spawn_enemy(g, ENEMY_BOSS_RYU, 540.0f, 210.0f);
    for (int k = 0; k < GAME_RYU_ORB_COUNT; ++k) {
        const EntityId auto_orb = g->ryu_body.orb_ids[k];
        if (auto_orb.index != ECS_INVALID_INDEX && ecs_is_alive(&g->ecs, auto_orb)) {
            ecs_destroy(&g->ecs, auto_orb);
        }
        g->ryu_body.orb_ids[k] = (EntityId){ECS_INVALID_INDEX, 0};
    }
    ecs_flush_destroy(&g->ecs);
    BossComp *rbc = game_boss_mut(g, ryu);
    HealthComp *rhp = game_health_mut(g, ryu);
    if (rbc != NULL) {
        rbc->phase_idx = 0;
        rbc->part_id = 0;
    }
    if (rhp != NULL) {
        rhp->hp = 900;
        rhp->max_hp = 900;
        rhp->flash_t = 0.0f;
    }

    g->run.boss_id = ryu;
    g->ryu_body.head_id = ryu;
    g->ryu_body.orb_broken_mask = 0x2u; /* Middle Storm Orb shattered -> dry-brush fracture */
    g->ryu_body.active_orb_slot = 0;
    g->ryu_body.trail_count = 64;
    g->ryu_body.trail_head = 63;
    for (int k = 0; k < 64; ++k) {
        /* k=0 is oldest tail, k=63 is head */
        const float u = 1.0f - (float)k / 63.0f;
        const float tx = 540.0f + u * 610.0f;
        const float ty = 210.0f + sinf(u * 5.6f) * 96.0f + u * 130.0f;
        g->ryu_body.trail[k] = (GameVec2){tx, ty};
    }

    /* Independent Dragon Orbs: Fire (head, telegraphing) & Wind (tail); Storm broken */
    const GameVec2 p_fire = g->ryu_body.trail[63];
    const GameVec2 p_storm = g->ryu_body.trail[32];
    const GameVec2 p_wind = g->ryu_body.trail[0];
    const EntityId orb_fire = game_debug_spawn_enemy(g, ENEMY_BOSS_RYU_ORB, p_fire.x, p_fire.y);
    const EntityId orb_wind = game_debug_spawn_enemy(g, ENEMY_BOSS_RYU_ORB, p_wind.x, p_wind.y);
    if (game_boss_mut(g, orb_fire) != NULL) {
        game_boss_mut(g, orb_fire)->part_id = 0;
        game_boss_mut(g, orb_fire)->parent_id = ryu;
        game_boss_mut(g, orb_fire)->telegraph = 0.85f;
    }
    if (game_health_mut(g, orb_fire) != NULL) {
        game_health_mut(g, orb_fire)->flash_t = 0.0f;
    }
    if (game_boss_mut(g, orb_wind) != NULL) {
        game_boss_mut(g, orb_wind)->part_id = 2;
        game_boss_mut(g, orb_wind)->parent_id = ryu;
        game_boss_mut(g, orb_wind)->telegraph = 0.0f;
    }
    if (game_health_mut(g, orb_wind) != NULL) {
        game_health_mut(g, orb_wind)->flash_t = 0.0f;
    }
    g->ryu_body.orb_ids[0] = orb_fire;
    g->ryu_body.orb_ids[1] = (EntityId){ECS_INVALID_INDEX, 0};
    g->ryu_body.orb_ids[2] = orb_wind;

    fluid_reset(&g->fluid);
    paint_fluid_blob(&g->fluid, 1, 50.5f, 51.5f, 10.0f, 6.0f, 1.05f); /* Fire under 2nd ofuda */
    paint_fluid_blob(&g->fluid, 0, 26.0f, 64.0f, 18.0f, 5.0f, 1.15f);
    fluid_sanitize_channels(&g->fluid);

    if (r != NULL) {
        g->event_count = 0;
        game_push_event(
            g, (GameEvent){.type = EV_BOSS_PART_BREAK, .x = p_storm.x, .y = p_storm.y, .value = 1});
        render_consume_events(r, g);
        render_update_vfx(r, g, 0.14f);
        g->event_count = 0;
    }
}

static void populate_entities_and_projectiles(GameState *g, RenderState *r, bool heavy_ink_60pct)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(2026));
    game_init(g, &cfg);
    g->phase = RUN_PHASE_PLAYING;
    g->phase_t = 5.0f;
    g->run.act_index = heavy_ink_60pct ? 2 : 1; /* Show Act 2 torii+rocks on P1, Act 3 on P2 */
    g->run.wave_index = 1;
    g->run.wave_kills = 6;
    g->run.wave_quota = 12;
    g->run.score = 24850;
    g->run.chain = 5;
    g->run.chain_t = 2.2f;
    g->run.relics[0] = RELIC_VERMILION_INKSTONE;
    g->run.relics[1] = RELIC_THUNDER_DRUM;
    g->run.relic_count = 2;
    g->player.ink = 91.0f;
    g->player.ink_max = GAME_BASE_INK_MAX;
    g->player.surge_t = 2.4f;
    g->player.cursor_x = 120.0f;
    g->player.cursor_y = 148.0f;
    g->player.cyclone_cd = heavy_ink_60pct ? 8.4f : 0.0f;
    g->player.cyclone_ccw_cd = heavy_ink_60pct ? 8.4f : 0.0f;
    g->player.cyclone_cd_total = 20.0f;
    g->player.gale_cd = 0.45f;
    g->player.gale_cd_total = 1.0f;

    /* Shrine on left-center */
    g->shrine_count = 1;
    g->shrines[0].x = 112.0f;
    g->shrines[0].y = 326.0f;
    g->shrines[0].hp = heavy_ink_60pct ? 3 : 9;
    g->shrines[0].max_hp = 11;

    /* All 9 regular enemy types + 4 elite mutations; P2 freezes the charged-attack telegraphs */
    static const EnemyDefId regulars[9] = {
        ENEMY_ARCHER,    ENEMY_LANTERN_FIRE,  ENEMY_LANTERN_STORM,
        ENEMY_UMBRELLA,  ENEMY_KAMAITACHI,    ENEMY_STONE_ONI,
        ENEMY_INK_LEECH, ENEMY_SHADOW_DASHER, ENEMY_IRON_DIVER,
    };
    static const uint32_t elite_masks[9] = {
        0u,
        ELITE_FIREPROOF,
        ELITE_STORMPROOF,
        ELITE_RIGID,
        0u,
        ELITE_RIGID | ELITE_INK_REPEL,
        0u,
        0u,
        0u,
    };
    for (int i = 0; i < 9; ++i) {
        const float x = (i == 8) ? 544.0f : (200.0f + (float)(i % 4) * 90.0f);
        const float y = (i < 4) ? 136.0f : 238.0f;
        const EntityId id = game_debug_spawn_enemy(g, regulars[i], x, y);
        TransformComp *tr = game_transform_mut(g, id);
        EnemyComp *en = game_enemy_mut(g, id);
        HealthComp *hp = game_health_mut(g, id);
        StatusComp *st = game_status_mut(g, id);
        if (tr != NULL) {
            tr->facing = 0.25f;
        }
        if (hp != NULL) {
            hp->flash_t = 0.0f;
        }
        if (en != NULL) {
            if (elite_masks[i] != 0u) {
                en->is_elite = true;
                en->elite_flags = elite_masks[i];
            }
            if (i == 6) {
                en->absorbed_ink = 1.4f;
            }
            if (heavy_ink_60pct && tr != NULL) {
                tr->facing = atan2f(g->shrines[0].y - tr->y, g->shrines[0].x - tr->x);
                if (i == 0 || i == 1 || i == 4) {
                    en->charge_shots = 3;
                    en->windup = 0.75f;
                } else if (i == 5) {
                    en->ai_state = 2;
                    en->windup = 0.6f;
                } else if (i == 7) {
                    en->ai_state = 1;
                    en->windup = 0.7f;
                } else if (i == 8) {
                    en->ai_state = 1;
                    en->windup = 0.75f;
                    en->target_x = 468.0f;
                    en->target_y = 326.0f;
                }
            }
        }
        if (st != NULL) {
            if (i == 0) {
                st->ink_mark_t = 2.0f;
            } else if (i == 1) {
                st->burn_acc = 0.3f;
            } else if (i == 2) {
                st->charge_t = 1.5f;
            }
        }
    }

    /* All 3 Act Bosses: O-Tengu (stagger/break), Nue (grounded ring + gold eyes), Ryu (P1 ward) */
    const EntityId tengu = game_debug_spawn_enemy(g, ENEMY_BOSS_TENGU, 648.0f, 156.0f);
    BossComp *tbc = game_boss_mut(g, tengu);
    if (tbc != NULL) {
        tbc->telegraph = heavy_ink_60pct ? 0.0f : 0.6f;
        tbc->gale_dx = 0.0f;
        tbc->gale_dy = 1.0f;
        if (heavy_ink_60pct) {
            tbc->break_t = 2.0f;
            tbc->break_kind = (int32_t)BOSS_BREAK_STANCE;
        } else {
            tbc->stagger = 0.7f * boss_break_threshold(g);
        }
    }
    if (game_health_mut(g, tengu) != NULL) {
        game_health_mut(g, tengu)->flash_t = 0.0f;
    }

    const EntityId nue = game_debug_spawn_enemy(g, ENEMY_BOSS_NUE, 845.0f, 162.0f);
    EnemyComp *nen = game_enemy_mut(g, nue);
    BossComp *nbc = game_boss_mut(g, nue);
    if (nen != NULL) {
        nen->ai_state = 1;
        nen->fire_cd = 1.4f;
    }
    if (nbc != NULL) {
        nbc->window_total = 2.2f;
    }
    if (game_health_mut(g, nue) != NULL) {
        game_health_mut(g, nue)->flash_t = 0.0f;
    }

    const EntityId ryu = game_debug_spawn_enemy(g, ENEMY_BOSS_RYU, 1020.0f, 178.0f);
    BossComp *rbc = game_boss_mut(g, ryu);
    if (rbc != NULL) {
        rbc->part_id = 0;
        rbc->phase_idx = 0;
    }
    if (game_health_mut(g, ryu) != NULL) {
        game_health_mut(g, ryu)->flash_t = 0.0f;
    }
    /* Space Ryu's 3 auto-spawned Dragon Orbs along its short showcase tail and clear spawn flash.
     */
    static const GameVec2 k_p1_orb_pos[GAME_RYU_ORB_COUNT] = {
        {1060.0f, 178.0f},
        {1116.0f, 190.0f},
        {1172.0f, 178.0f},
    };
    g->ryu_body.trail_count = 32;
    g->ryu_body.trail_head = 31;
    for (int k = 0; k < 32; ++k) {
        const float u = 1.0f - (float)k / 31.0f;
        g->ryu_body.trail[k] =
            (GameVec2){1020.0f + u * 152.0f, 178.0f + sinf(u * 3.14159265f) * 14.0f};
    }
    for (int k = 0; k < GAME_RYU_ORB_COUNT; ++k) {
        const EntityId oid = g->ryu_body.orb_ids[k];
        TransformComp *otr = game_transform_mut(g, oid);
        if (otr != NULL) {
            otr->x = k_p1_orb_pos[k].x;
            otr->y = k_p1_orb_pos[k].y;
        }
        HealthComp *ohp = game_health_mut(g, oid);
        if (ohp != NULL) {
            ohp->flash_t = 0.0f;
        }
    }

    /* Spirit pillars (Fire & Storm lit) + Lightning strike telegraph */
    spawn_showcase_gimmick(g, GIMMICK_SPIRIT_PILLAR, GIMMICK_ELEM_FIRE, 240.0f, 442.0f, 16.0f,
                           4.2f);
    spawn_showcase_gimmick(g, GIMMICK_SPIRIT_PILLAR, GIMMICK_ELEM_STORM, 326.0f, 442.0f, 16.0f,
                           4.8f);
    spawn_showcase_gimmick(g, GIMMICK_LIGHTNING_STRIKE, GIMMICK_ELEM_NONE, 424.0f, 442.0f, 32.0f,
                           0.6f);

    g->run.boss_id = (EntityId){ECS_INVALID_INDEX, 0};
    fluid_reset(&g->fluid);

    /* All 5 P1 Projectile kinds */
    static const ProjKind kinds[5] = {
        PROJ_ARROW, PROJ_FIREBALL, PROJ_STORM_ORB, PROJ_WIND_SICKLE, PROJ_BOUNCE_ORB,
    };
    for (int k = 0; k < 5; ++k) {
        const float px = 600.0f + (float)k * 124.0f;
        const float py = 356.0f + (float)(k % 2) * 58.0f;
        const EntityId pid = game_debug_spawn_projectile(g, kinds[k], px, py, 220.0f, 0.0f);
        ProjComp *pr = game_proj_mut(g, pid);
        if (pr != NULL) {
            pr->deflected = (k >= 1);
            pr->burning = (k == 1);
            pr->electrified = (k == 2 || k == 4);
            pr->trail_n = 10;
            for (int t = 0; t < 10; ++t) {
                pr->trail[t] =
                    (GameVec2){px - (float)(9 - t) * 7.5f, py + (float)((t % 2) * 2 - 1) * 1.5f};
            }
        }
    }

    game_debug_spawn_orb(g, 204.0f, 342.0f);
    game_debug_spawn_orb(g, 246.0f, 342.0f);
    game_debug_spawn_orb(g, 288.0f, 342.0f);

    if (heavy_ink_60pct) {
        /* Page 2: 60% dense ink canvas + all 4 elemental reactions snapshot */
        float *ink = fluid_channel_mut(&g->fluid, 0);
        if (ink != NULL) {
            for (int y = 9; y < 74; ++y) {
                for (int x = 8; x < 148; ++x) {
                    ink[y * FLUID_W + x] = 1.20f;
                }
            }
            fluid_end_mut_borrow(&g->fluid);
        }
        paint_fluid_blob(&g->fluid, 1, 48.0f, 64.0f, 20.0f, 9.0f, 1.00f);
        paint_fluid_blob(&g->fluid, 2, 114.0f, 64.0f, 20.0f, 9.0f, 1.00f);

        if (r != NULL) {
            g->event_count = 0;
            game_push_event(g, (GameEvent){.type = EV_IGNITE, .x = 340.0f, .y = 510.0f});
            game_push_event(
                g, (GameEvent){
                       .type = EV_STORM_ZAP, .x = 540.0f, .y = 490.0f, .x2 = 660.0f, .y2 = 540.0f});
            game_push_event(
                g, (GameEvent){.type = EV_THUNDERBURST, .x = 760.0f, .y = 510.0f, .x2 = 76.0f});
            game_push_event(
                g, (GameEvent){.type = EV_CATACLYSM, .x = 1040.0f, .y = 510.0f, .x2 = 96.0f});
            render_consume_events(r, g);
            render_update_vfx(r, g, 0.14f);
            g->event_count = 0;
        }
    } else {
        paint_fluid_blob(&g->fluid, 0, 26.0f, 64.0f, 18.0f, 5.0f, 1.15f);
        paint_fluid_blob(&g->fluid, 1, 72.0f, 64.0f, 18.0f, 5.0f, 1.05f);
        paint_fluid_blob(&g->fluid, 2, 118.0f, 64.0f, 18.0f, 5.0f, 1.05f);
    }
    fluid_sanitize_channels(&g->fluid);
}

static void populate_reward_page(GameState *g, int subpage)
{
    populate_entities_and_projectiles(g, NULL, false);
    g->phase = RUN_PHASE_REWARD;
    g->run.rerolls_left = 2;
    g->run.reward.serial = (uint32_t)(subpage + 1);
    g->run.upgrades[0] = (OwnedUpgrade){.id = UPG_CHARGED_SEAL, .level = 1};
    g->run.upgrades[1] = (OwnedUpgrade){.id = UPG_GREAT_VORTEX, .level = 2};
    g->run.upgrade_count = 2;

    if (subpage == 0) {
        g->run.reward.kind = REWARD_KIND_UPGRADE;
        g->run.reward.choice_count = 3;
        g->run.reward.choice_ids[0] = UPG_LINGERING_EMBERS;
        g->run.reward.choice_next_level[0] = 1;
        g->run.reward.choice_ids[1] = UPG_STORM_BRUSH;
        g->run.reward.choice_next_level[1] = 2;
        g->run.reward.choice_ids[2] = UPG_DOUBLE_GALE;
        g->run.reward.choice_next_level[2] = 3;
        g->run.reward.repair_available = true;
        g->run.reward.repair_amount = 1;
        g->run.reward.crystal_reward = 0;
    } else if (subpage == 1) {
        g->run.reward.kind = REWARD_KIND_RELIC;
        g->run.reward.choice_count = 3;
        g->run.reward.choice_ids[0] = RELIC_VERMILION_INKSTONE;
        g->run.reward.choice_ids[1] = RELIC_THUNDER_DRUM;
        g->run.reward.choice_ids[2] = RELIC_PACT_OF_FIRE;
        g->run.reward.repair_available = false;
        g->run.reward.repair_amount = 0;
        g->run.reward.crystal_reward = 0;
    } else if (subpage == 2) {
        g->run.reward.kind = REWARD_KIND_RELIC;
        g->run.reward.choice_count = 3;
        g->run.reward.choice_ids[0] = RELIC_SEAL_OF_TRINITY;
        g->run.reward.choice_ids[1] = RELIC_INKSTORM_SECRET;
        g->run.reward.choice_ids[2] = RELIC_NIGHT_PARADE_SCROLL;
        g->run.reward.repair_available = false;
        g->run.reward.repair_amount = 0;
        g->run.reward.crystal_reward = 0;
    } else if (subpage == 3) {
        g->run.reward.kind = REWARD_KIND_RELIC;
        g->run.reward.choice_count = 3;
        g->run.reward.choice_ids[0] = RELIC_THUNDERFIRE_GEM;
        g->run.reward.choice_ids[1] = RELIC_ONI_TILE;
        g->run.reward.choice_ids[2] = RELIC_ENDLESS_BRUSH;
        g->run.reward.repair_available = false;
        g->run.reward.repair_amount = 0;
        g->run.reward.crystal_reward = 0;
    } else if (subpage == 5) {
        g->run.reward.kind = REWARD_KIND_OMEN;
        g->run.reward.choice_count = 3;
        g->run.reward.choice_ids[0] = OMEN_CALM;
        g->run.reward.choice_ids[1] = OMEN_BLOOD_MOON;
        g->run.reward.choice_ids[2] = OMEN_NIGHT_PARADE;
    } else if (subpage == 6) {
        g->run.upgrades[0] = (OwnedUpgrade){.id = UPG_INFERNO, .level = 2};
        g->run.upgrades[1] = (OwnedUpgrade){.id = UPG_PHOENIX_ARROW, .level = 2};
        g->run.upgrades[2] = (OwnedUpgrade){.id = UPG_CHAIN_LIGHTNING, .level = 1};
        g->run.upgrade_count = 3;
        g->run.extra_picks = 1;
        g->run.reward.kind = REWARD_KIND_UPGRADE;
        g->run.reward.choice_count = 3;
        g->run.reward.choice_ids[0] = OUGI_PHOENIX_DANCE;
        g->run.reward.choice_is_ougi[0] = true;
        g->run.reward.choice_ids[1] = UPG_GREAT_VORTEX;
        g->run.reward.choice_next_level[1] = 2;
        g->run.reward.choice_gold[1] = true;
        g->run.reward.choice_ids[2] = UPG_SWIFT_THUNDER;
        g->run.reward.choice_next_level[2] = 1;
        g->run.reward.repair_available = true;
        g->run.reward.repair_amount = 1;
    } else {
        g->run.reward.kind = REWARD_KIND_FALLBACK;
        g->run.reward.choice_count = 0;
        g->run.reward.repair_available = true;
        g->run.reward.repair_amount = 3;
        g->run.reward.crystal_reward = 30;
    }
}

static void populate_lobby_or_brush_page(GameState *g, UiView *ui, int subpage)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(2026));
    game_init(g, &cfg);
    fluid_reset(&g->fluid);
    paint_fluid_blob(&g->fluid, 0, 108.0f, 44.0f, 26.0f, 18.0f, 0.95f);
    paint_fluid_blob(&g->fluid, 0, 128.0f, 56.0f, 20.0f, 14.0f, 0.85f);
    fluid_sanitize_channels(&g->fluid);
    populate_demo_meta(&ui->meta_view);
    ui->showcase_subpage = subpage % SHOWCASE_LOBBY_SUBS;
    ui->daily_today = SHOWCASE_DATE;
    ui->goals_cursor = META_GOAL_YOKAI_ALL;
    ui->guide_page = ui->showcase_subpage >= 2 ? (ui->showcase_subpage - 2) : 0;
    ui->lobby_cursor = 0;
    ui->selected_brush = BRUSH_STYLE_EMBER;
}

static void populate_shop_pause_or_settings_page(GameState *g, UiView *ui, int subpage)
{
    populate_entities_and_projectiles(g, NULL, false);
    populate_demo_meta(&ui->meta_view);
    ui->showcase_subpage = subpage % 3;
    ui->shop_cursor = 0;
    g->run.upgrades[0] = (OwnedUpgrade){.id = UPG_EMBER_TIP, .level = 2};
    g->run.upgrades[1] = (OwnedUpgrade){.id = UPG_FLAME_GALE, .level = 3};
    g->run.upgrades[2] = (OwnedUpgrade){.id = UPG_CHAIN_LIGHTNING, .level = 2};
    g->run.upgrades[3] = (OwnedUpgrade){.id = UPG_DOUBLE_GALE, .level = 3};
    g->run.upgrade_count = 4;
    g->run.relics[0] = RELIC_VERMILION_INKSTONE;
    g->run.relics[1] = RELIC_SEAL_OF_TRINITY;
    g->run.relic_count = 2;
    ui->paused = (ui->showcase_subpage == 1);
    ui->pause_cursor = 0;
    ui->pause_confirm = PAUSE_CONFIRM_NONE;
    ui->settings_cursor = 6;
    ui->settings_notice_kind = ui->showcase_subpage == 2 ? 1 : 0;
    ui->settings_notice_t = ui->showcase_subpage == 2 ? 1.5f : 0.0f;
}

static void populate_result_page(GameState *g, UiView *ui, int subpage)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(0x1a2b3c4d5e6f7788));
    game_init(g, &cfg);
    ui->showcase_subpage = subpage % SHOWCASE_RESULT_SUBS;
    MetaState before;
    populate_demo_meta(&before);
    g->run.upgrades[0] = (OwnedUpgrade){.id = UPG_EMBER_TIP, .level = 3};
    g->run.upgrades[1] = (OwnedUpgrade){.id = UPG_WILDFIRE, .level = 2};
    g->run.upgrades[2] = (OwnedUpgrade){.id = UPG_FLAME_GALE, .level = 2};
    g->run.upgrades[3] = (OwnedUpgrade){.id = UPG_CHAIN_LIGHTNING, .level = 3};
    g->run.upgrades[4] = (OwnedUpgrade){.id = UPG_STORM_BRUSH, .level = 2};
    g->run.upgrades[5] = (OwnedUpgrade){.id = UPG_DOUBLE_GALE, .level = 3};
    g->run.upgrades[6] = (OwnedUpgrade){.id = UPG_LASTING_SURGE, .level = 2};
    g->run.upgrades[7] = (OwnedUpgrade){.id = UPG_INKSTONE_BLESSING, .level = 2};
    g->run.upgrade_count = 8;

    if (ui->showcase_subpage == 0) {
        /* Main campaign Victory: deferred settlement preview + 3 buttons ("Enter Endless") */
        g->phase = RUN_PHASE_VICTORY;
        g->run.act_index = 2;
        g->run.wave_index = GAME_BOSS_WAVE_INDEX;
        g->run.acts_cleared = 3;
        g->run.endless_loop = 0;
        g->run.run_settled = false;
        g->run.score = 64820;
        g->run.kills = 118;
        g->run.max_chain = 14;
        g->run.ignitions = 15;
        g->run.storm_zaps = 24;
        g->run.thunderbursts = 6;
        g->run.cataclysms = 3;
        g->run.relics[0] = RELIC_VERMILION_INKSTONE;
        g->run.relics[1] = RELIC_SEAL_OF_TRINITY;
        g->run.relic_count = 2;
        const MetaRunResult res = game_run_result(g);
        ui->settled = false;
        ui->settle_preview = true;
        ui->settle = meta_preview_settlement(&before, &res, &ui->result_meta);
        ui->crystals_after = ui->result_meta.ink_crystals;
    } else if (ui->showcase_subpage == 2) {
        /* Early defeat: fulfilled vows, the three nearest ones and the way back into play */
        g->phase = RUN_PHASE_GAME_OVER;
        g->run.act_index = 1;
        g->run.wave_index = 2;
        g->run.acts_cleared = 1;
        g->run.run_settled = true;
        g->run.score = 31220;
        g->run.kills = 96;
        g->run.max_chain = 18;
        g->run.stats.enso_count = 6;
        g->run.stats.enso_best_capture = 5;
        g->run.stats.just_deflects = 9;
        g->run.stats.flawless_waves = 4;
        const MetaRunResult res = game_run_result(g);
        ui->settled = true;
        ui->settle_preview = false;
        ui->settle = meta_preview_settlement(&before, &res, &ui->result_meta);
        ui->crystals_after = ui->result_meta.ink_crystals;
    } else {
        /* Endless run Defeat: Loop 1 Act 5 + Endless & Night Parade Scroll bonus rows */
        g->phase = RUN_PHASE_GAME_OVER;
        g->run.act_index = 4;
        g->run.wave_index = 1;
        g->run.acts_cleared = 3;
        g->run.endless_loop = 1;
        g->run.endless_acts_cleared = 2;
        g->run.bonus_crystals = 40;
        g->run.run_settled = true;
        g->run.score = 128450;
        g->run.kills = 246;
        g->run.max_chain = 18;
        g->run.ignitions = 31;
        g->run.storm_zaps = 48;
        g->run.thunderbursts = 14;
        g->run.cataclysms = 7;
        g->run.relics[0] = RELIC_VERMILION_INKSTONE;
        g->run.relics[1] = RELIC_SEAL_OF_TRINITY;
        g->run.relics[2] = RELIC_NIGHT_PARADE_SCROLL;
        g->run.relic_count = 3;
        const MetaRunResult res = game_run_result(g);
        ui->settled = true;
        ui->settle_preview = false;
        ui->settle = meta_preview_settlement(&before, &res, &ui->result_meta);
        ui->crystals_after = ui->result_meta.ink_crystals;
    }
}

/* ---- Page 7: overhaul yokai and stage props ---- */

typedef struct {
    EnemyDefId def;
    float x, y;
    int32_t ai_state;
    float windup;
    int32_t shots;
    float absorbed;
    float fire_cd;
    float facing;
    float speed;
    float flash_t;
    float stun_t;
    uint32_t elite;
    float hp_frac;
    float dissolve_t;
} YokaiPose;

static float showcase_cycle(const GameState *g, float period_s, float offset)
{
    const float t = (float)(g->ticks % UINT64_C(36000)) / (float)INK_TICK_HZ;
    return fmodf(t / period_s + offset, 1.0f);
}

static EntityId spawn_pose(GameState *g, const YokaiPose *p)
{
    const EntityId id = game_debug_spawn_enemy(g, p->def, p->x, p->y);
    TransformComp *tr = game_transform_mut(g, id);
    VelocityComp *vel = game_velocity_mut(g, id);
    EnemyComp *en = game_enemy_mut(g, id);
    HealthComp *hp = game_health_mut(g, id);
    StatusComp *st = game_status_mut(g, id);
    if (tr == NULL || vel == NULL || en == NULL || hp == NULL || st == NULL) {
        return id;
    }
    tr->facing = p->facing;
    tr->dissolving = p->dissolve_t > 0.0f;
    tr->dissolve_t = p->dissolve_t;
    vel->vx = cosf(p->facing) * p->speed;
    vel->vy = sinf(p->facing) * p->speed;
    en->ai_state = p->ai_state;
    en->windup = p->windup;
    en->shot_count = p->shots;
    en->absorbed_ink = p->absorbed;
    en->fire_cd = p->fire_cd;
    en->is_elite = p->elite != 0u;
    en->elite_flags = p->elite;
    hp->flash_t = p->flash_t;
    if (p->hp_frac > 0.0f) {
        hp->hp = (int32_t)((float)hp->max_hp * p->hp_frac);
    }
    st->stun_t = p->stun_t;
    return id;
}

static void spawn_soul_river(GameState *g, float x, float y, int count, float spacing)
{
    const float drift = showcase_cycle(g, 6.0f, 0.0f) * 6.2832f;
    /* 先頭から湧くので、後ろの頭が前の尾へ重なる */
    for (int i = count - 1; i >= 0; --i) {
        const float a = (float)i * 0.62f + drift;
        const YokaiPose soul = {.def = ENEMY_HITODAMA,
                                .x = x + (float)i * spacing,
                                .y = y + sinf(a) * 16.0f,
                                .windup = 1.0f,
                                .facing = atan2f(cosf(a) * 16.0f * 0.62f, spacing),
                                .speed = 88.0f};
        (void)spawn_pose(g, &soul);
    }
}

static void spawn_yokai_lineup(GameState *g)
{
    spawn_soul_river(g, 60.0f, 72.0f, 11, 25.0f);
    const float pulse = showcase_cycle(g, 1.0f, 0.0f);
    const float hit = fmaxf(0.0f, 0.45f - pulse);
    const float fuse = showcase_cycle(g, 3.0f, 0.0f);
    const float drop = 1.0f - fminf(1.0f, pulse * 4.0f);
    const float gone = fminf(0.59f, 0.01f + pulse * 0.6f);
    const float west = 3.14159265f;
    const YokaiPose poses[] = {
        {.def = ENEMY_HITODAMA, .x = 400, .y = 72, .ai_state = HITODAMA_EMERGE, .windup = pulse},
        {.def = ENEMY_HITODAMA, .x = 470, .y = 72, .windup = 1, .facing = west, .speed = 88},
        {.def = ENEMY_HITODAMA, .x = 530, .y = 72, .windup = 1, .facing = -1.4f, .stun_t = 1},
        {.def = ENEMY_HITODAMA, .x = 590, .y = 72, .windup = 1, .facing = west, .flash_t = hit},
        {.def = ENEMY_HITODAMA, .x = 650, .y = 72, .windup = 1, .elite = ELITE_FIREPROOF},
        {.def = ENEMY_HITODAMA, .x = 710, .y = 72, .windup = 1, .dissolve_t = gone},

        {.def = ENEMY_HOROKU, .x = 60, .y = 176, .speed = 90},
        {.def = ENEMY_HOROKU,
         .x = 150,
         .y = 176,
         .ai_state = HOROKU_LIT,
         .windup = fuse,
         .speed = 128},
        {.def = ENEMY_HOROKU,
         .x = 240,
         .y = 176,
         .ai_state = HOROKU_LIT,
         .windup = 0.45f,
         .facing = west,
         .speed = 128},
        {.def = ENEMY_HOROKU,
         .x = 330,
         .y = 176,
         .ai_state = HOROKU_LIT,
         .windup = 0.92f,
         .speed = 128},
        {.def = ENEMY_HOROKU,
         .x = 420,
         .y = 176,
         .ai_state = HOROKU_WET,
         .windup = 0.4f,
         .absorbed = 1,
         .speed = 30},
        {.def = ENEMY_HOROKU, .x = 510, .y = 176, .ai_state = HOROKU_CHAINED, .windup = 1},
        {.def = ENEMY_HOROKU,
         .x = 600,
         .y = 176,
         .ai_state = HOROKU_LIT,
         .windup = 0.2f,
         .stun_t = 1},
        {.def = ENEMY_HOROKU,
         .x = 690,
         .y = 176,
         .ai_state = HOROKU_LIT,
         .windup = 0.3f,
         .flash_t = hit},
        {.def = ENEMY_HOROKU,
         .x = 780,
         .y = 176,
         .ai_state = HOROKU_LIT,
         .windup = 0.5f,
         .elite = ELITE_RIGID,
         .speed = 100},
        {.def = ENEMY_HOROKU, .x = 870, .y = 176, .windup = 0.5f, .dissolve_t = gone},

        {.def = ENEMY_TANUKI, .x = 70, .y = 296, .windup = pulse, .facing = 0.2f},
        {.def = ENEMY_TANUKI, .x = 190, .y = 296, .ai_state = TANUKI_DASH, .speed = 390},
        {.def = ENEMY_TANUKI,
         .x = 320,
         .y = 296,
         .ai_state = TANUKI_DASH,
         .shots = 9,
         .facing = west,
         .speed = 300},
        {.def = ENEMY_TANUKI,
         .x = 450,
         .y = 296,
         .ai_state = TANUKI_DASH,
         .shots = 4,
         .speed = 400,
         .absorbed = -1},
        {.def = ENEMY_TANUKI, .x = 570, .y = 296, .ai_state = TANUKI_DIZZY, .shots = 2},
        {.def = ENEMY_TANUKI,
         .x = 690,
         .y = 296,
         .ai_state = TANUKI_VANISH,
         .windup = pulse,
         .shots = 2,
         .absorbed = -2},
        {.def = ENEMY_TANUKI, .x = 800, .y = 296, .flash_t = hit, .facing = west},
        {.def = ENEMY_TANUKI,
         .x = 910,
         .y = 296,
         .ai_state = TANUKI_DASH,
         .speed = 380,
         .elite = ELITE_STORMPROOF},

        {.def = ENEMY_DARUMA, .x = 70, .y = 446, .ai_state = 3, .speed = 48},
        {.def = ENEMY_DARUMA, .x = 180, .y = 446, .ai_state = 2, .windup = drop, .speed = 56},
        {.def = ENEMY_DARUMA, .x = 290, .y = 446, .ai_state = 1, .facing = west, .speed = 66},
        {.def = ENEMY_DARUMA, .x = 400, .y = 446, .ai_state = 0, .speed = 118},
        {.def = ENEMY_DARUMA, .x = 510, .y = 446, .ai_state = 3, .flash_t = hit},
        {.def = ENEMY_DARUMA, .x = 620, .y = 446, .ai_state = 2, .stun_t = 1},
        {.def = ENEMY_DARUMA,
         .x = 730,
         .y = 446,
         .ai_state = 2,
         .elite = ELITE_RIGID | ELITE_FIREPROOF,
         .speed = 48},

        {.def = ENEMY_MIRROR, .x = 80, .y = 566, .ai_state = 1, .facing = 0},
        {.def = ENEMY_MIRROR, .x = 210, .y = 566, .ai_state = 1, .facing = west},
        {.def = ENEMY_MIRROR,
         .x = 330,
         .y = 566,
         .ai_state = 1,
         .facing = 1.3f,
         .windup = 1.0f - pulse},
        {.def = ENEMY_MIRROR, .x = 450, .y = 566, .ai_state = 1, .facing = -2.4f, .absorbed = 3.0f},
        {.def = ENEMY_MIRROR,
         .x = 580,
         .y = 566,
         .ai_state = 1,
         .facing = pulse * 9.0f,
         .fire_cd = 0.7f * (1.0f - pulse)},
        {.def = ENEMY_MIRROR, .x = 710, .y = 566, .ai_state = 1, .facing = 0.4f, .flash_t = hit},
        {.def = ENEMY_MIRROR,
         .x = 840,
         .y = 566,
         .ai_state = 1,
         .facing = -0.8f,
         .elite = ELITE_STORMPROOF,
         .stun_t = 1},

        {.def = ENEMY_NURIKABE, .x = 850, .y = 446, .ai_state = 0, .facing = 0.3f, .speed = 150},
        {.def = ENEMY_NURIKABE, .x = 960, .y = 440, .ai_state = 1, .windup = pulse},
        {.def = ENEMY_NURIKABE, .x = 1040, .y = 440, .ai_state = 2, .fire_cd = 5, .hp_frac = 1},
        {.def = ENEMY_NURIKABE,
         .x = 1120,
         .y = 440,
         .ai_state = 2,
         .fire_cd = 5,
         .hp_frac = 0.55f,
         .flash_t = hit},
        {.def = ENEMY_NURIKABE, .x = 1200, .y = 440, .ai_state = 2, .fire_cd = 5, .hp_frac = 0.15f},
        {.def = ENEMY_NURIKABE,
         .x = 970,
         .y = 560,
         .ai_state = 2,
         .fire_cd = 5,
         .hp_frac = 0.5f,
         .shots = -1},
        {.def = ENEMY_NURIKABE, .x = 1070, .y = 560, .ai_state = 1, .windup = 0.8f, .shots = -1},
        {.def = ENEMY_NURIKABE,
         .x = 1200,
         .y = 560,
         .ai_state = 3,
         .windup = 1.0f - pulse,
         .elite = ELITE_RIGID},
    };
    for (size_t i = 0; i < sizeof poses / sizeof poses[0]; ++i) {
        const EntityId id = spawn_pose(g, &poses[i]);
        EnemyComp *en = game_enemy_mut(g, id);
        TransformComp *tr = game_transform_mut(g, id);
        if (en == NULL || tr == NULL) {
            continue;
        }
        if (en->def_id == ENEMY_TANUKI) {
            en->phase = poses[i].absorbed < 0.0f ? (poses[i].absorbed < -1.5f ? 20 : 90) : 400;
            en->absorbed_ink = 0.0f;
            tr->radius += fminf(14.0f, 1.5f * (float)en->shot_count);
        } else if (en->def_id == ENEMY_NURIKABE) {
            en->charge_shots = poses[i].shots < 0 ? 1 : 0;
            en->shot_count = 0;
            en->target_x = poses[i].x;
            en->target_y = poses[i].y;
        }
    }
    static const EnemyDefId neighbours[5] = {ENEMY_ARCHER, ENEMY_LANTERN_FIRE, ENEMY_UMBRELLA,
                                             ENEMY_STONE_ONI, ENEMY_OFUDA_FOX};
    for (int i = 0; i < 5; ++i) {
        const YokaiPose p = {.def = neighbours[i],
                             .x = 1010.0f + (float)(i % 3) * 95.0f,
                             .y = i < 3 ? 176.0f : 296.0f,
                             .facing = west};
        (void)spawn_pose(g, &p);
    }
}

typedef struct {
    int32_t kind, elem_kind;
    float x, y, radius, facing;
    float timer, param_a, param_b;
} PropPose;

static void spawn_prop(GameState *g, const PropPose *p)
{
    const EntityId id = game_spawn_entity(g, COMP_TRANSFORM | COMP_GIMMICK);
    TransformComp *tr = game_transform_mut(g, id);
    GimmickComp *gim = game_gimmick_mut(g, id);
    if (tr == NULL || gim == NULL) {
        return;
    }
    tr->x = p->x;
    tr->y = p->y;
    tr->radius = p->radius;
    tr->facing = p->facing;
    gim->kind = p->kind;
    gim->elem_kind = p->elem_kind;
    gim->timer = p->timer;
    gim->param_a = p->param_a;
    gim->param_b = p->param_b;
}

typedef enum { SHOT_HOSTILE = 0, SHOT_RETURNED, SHOT_JUST, SHOT_BLESSED, SHOT_SEALED } ShotPose;

static void spawn_shot(GameState *g, ProjKind kind, float x, float y, float ang, ShotPose pose,
                       ProjLook look)
{
    const float vx = cosf(ang) * 240.0f;
    const float vy = sinf(ang) * 240.0f;
    ProjComp *pr = game_proj_mut(g, game_debug_spawn_projectile(g, kind, x, y, vx, vy));
    if (pr == NULL) {
        return;
    }
    pr->deflected = pose != SHOT_HOSTILE;
    pr->just = pose == SHOT_JUST;
    pr->blessed = pose == SHOT_BLESSED;
    pr->seal_power = pose == SHOT_SEALED ? 1.0f : 0.0f;
    pr->look = look;
    pr->burning = look == PROJ_LOOK_FIREBIRD;
    pr->trail_n = 10;
    for (int t = 0; t < 10; ++t) {
        const float back = (float)(9 - t) * 4.0f / 240.0f;
        pr->trail[t] = (GameVec2){x - vx * back, y - vy * back};
    }
}

static void draw_enso_path(GameState *g, float cx, float cy, float radius, float turn,
                           int32_t caught)
{
    EnsoState *e = &g->enso;
    e->head = 0;
    e->count = 28;
    for (int32_t i = 0; i < e->count; ++i) {
        const float a = -0.6f + turn * (float)i / (float)(e->count - 1);
        const float rr = radius * (1.0f + 0.06f * sinf(a * 3.0f));
        e->pts[i] = (GameVec2){cx + cosf(a) * rr, cy + sinf(a) * rr * 0.86f};
    }
    e->closable = true;
    e->close_x = e->pts[0].x;
    e->close_y = e->pts[0].y;
    e->preview_count = caught;
    g->player.cursor_x = e->pts[e->count - 1].x;
    g->player.cursor_y = e->pts[e->count - 1].y;
    g->player.painting = true;
}

/* 影走りと鉄鬼の全状態。下段は状態の印を大きさの違う体へ重ねる */
static void spawn_armed_yokai(GameState *g)
{
    const float pulse = showcase_cycle(g, 1.0f, 0.0f);
    const float hit = fmaxf(0.0f, 0.45f - pulse);
    const float gone = fminf(0.59f, 0.01f + pulse * 0.6f);
    const float west = 3.14159265f;
    const YokaiPose poses[] = {
        {.def = ENEMY_SHADOW_DASHER, .x = 60, .y = 90, .speed = 165},
        {.def = ENEMY_SHADOW_DASHER, .x = 140, .y = 90, .facing = west, .speed = 165},
        {.def = ENEMY_SHADOW_DASHER, .x = 220, .y = 90, .facing = -1.2f, .speed = 150},
        {.def = ENEMY_SHADOW_DASHER, .x = 300, .y = 90, .flash_t = hit},
        {.def = ENEMY_SHADOW_DASHER, .x = 380, .y = 90, .stun_t = 1},
        {.def = ENEMY_SHADOW_DASHER, .x = 460, .y = 90, .elite = ELITE_FIREPROOF, .speed = 165},
        {.def = ENEMY_SHADOW_DASHER, .x = 540, .y = 90, .dissolve_t = gone},
        {.def = ENEMY_SHADOW_DASHER, .x = 640, .y = 90, .ai_state = 1, .windup = pulse},
        {.def = ENEMY_SHADOW_DASHER,
         .x = 1080,
         .y = 90,
         .ai_state = 1,
         .windup = 1,
         .facing = west},
        {.def = ENEMY_SHADOW_DASHER, .x = 1220, .y = 90, .ai_state = 2, .speed = 420},
        {.def = ENEMY_SHADOW_DASHER, .x = 120, .y = 210, .ai_state = 1, .windup = 0.3f},
        {.def = ENEMY_SHADOW_DASHER,
         .x = 400,
         .y = 190,
         .ai_state = 1,
         .windup = 0.8f,
         .facing = 2.5f},
        {.def = ENEMY_SHADOW_DASHER,
         .x = 560,
         .y = 210,
         .ai_state = 2,
         .facing = 0.6f,
         .speed = 420},
        {.def = ENEMY_SHADOW_DASHER,
         .x = 700,
         .y = 200,
         .ai_state = 2,
         .facing = -2.4f,
         .speed = 420},
        {.def = ENEMY_SHADOW_DASHER,
         .x = 900,
         .y = 210,
         .ai_state = 2,
         .facing = west,
         .speed = 420,
         .elite = ELITE_STORMPROOF},

        {.def = ENEMY_IRON_DIVER, .x = 70, .y = 350, .speed = 68},
        {.def = ENEMY_IRON_DIVER, .x = 170, .y = 350, .facing = west, .speed = 68},
        {.def = ENEMY_IRON_DIVER, .x = 270, .y = 350, .flash_t = hit},
        {.def = ENEMY_IRON_DIVER, .x = 370, .y = 350, .absorbed = 2, .speed = 60},
        {.def = ENEMY_IRON_DIVER, .x = 470, .y = 350, .absorbed = 2, .stun_t = 1},
        {.def = ENEMY_IRON_DIVER, .x = 570, .y = 350, .ai_state = 3, .fire_cd = 0.6f},
        {.def = ENEMY_IRON_DIVER, .x = 670, .y = 350, .elite = ELITE_RIGID, .speed = 68},
        {.def = ENEMY_IRON_DIVER, .x = 770, .y = 350, .dissolve_t = gone},
        {.def = ENEMY_IRON_DIVER, .x = 880, .y = 340, .ai_state = 1, .windup = pulse},
        {.def = ENEMY_IRON_DIVER, .x = 100, .y = 500, .ai_state = 1, .windup = 1},
        {.def = ENEMY_IRON_DIVER, .x = 400, .y = 500, .ai_state = 2, .fire_cd = 0.30f},
        {.def = ENEMY_IRON_DIVER,
         .x = 700,
         .y = 500,
         .ai_state = 2,
         .fire_cd = 0.42f * (1.0f - pulse)},
    };
    for (size_t i = 0; i < sizeof poses / sizeof poses[0]; ++i) {
        EnemyComp *en = game_enemy_mut(g, spawn_pose(g, &poses[i]));
        if (en != NULL) {
            en->target_x = poses[i].x + 170.0f;
            en->target_y = poses[i].y + 20.0f;
        }
    }
    static const EnemyDefId bearer[4] = {ENEMY_SHADOW_DASHER, ENEMY_IRON_DIVER, ENEMY_ARCHER,
                                         ENEMY_HOROKU};
    for (int i = 0; i < 16; ++i) {
        const YokaiPose p = {
            .def = bearer[i / 4], .x = 60.0f + (float)i * 66.0f, .y = 640.0f, .facing = 0.2f};
        StatusComp *st = game_status_mut(g, spawn_pose(g, &p));
        if (st != NULL) {
            st->ink_mark_t = i % 4 == 0 ? 1.0f : 0.0f;
            st->burn_acc = i % 4 == 1 ? 0.5f : 0.0f;
            st->charge_t = i % 4 == 2 ? 1.0f : 0.0f;
            st->barrier_t = i % 4 == 3 ? 1.0f : 0.0f;
        }
    }
}

static void spawn_act1_props(GameState *g)
{
    const float u = showcase_cycle(g, 6.0f, 0.0f);
    const float tip = u < 0.25f ? GIMMICK_SHISHI_TIP_S - u * 6.0f : 0.0f;
    const float back = u >= 0.25f ? 5.0f - (u - 0.25f) * 6.0f : 0.0f;
    const float pour = tip > 0.0f ? fmaxf(0.0f, fminf(1.0f, 1.0f - (1.3f - tip) / 1.1f)) : 0.0f;
    const float left = 0.24f - 3.14159265f;
    const PropPose props[] = {
        {GIMMICK_SHISHIODOSHI, 0, 90, 150, 30, -0.24f, 0, 0, 0},
        {GIMMICK_SHISHIODOSHI, 0, 200, 150, 30, -0.24f, 0, 0.5f, 0},
        {GIMMICK_SHISHIODOSHI, 0, 310, 150, 30, -0.24f, 0, 0.94f, 0},
        {GIMMICK_SHISHIODOSHI, 0, 420, 150, 30, -0.24f, 1.0f, 0.7f, 5},
        {GIMMICK_SHISHIODOSHI, 0, 640, 150, 30, left, tip, pour, tip > 0.0f ? 5.0f : back},
        {GIMMICK_SHISHIODOSHI, 0, 760, 150, 30, left, 0, 0, 3},
        {GIMMICK_DARUMA_LAYER, 0, 900, 100, 18, 0, 1, 2, 2},
        {GIMMICK_DARUMA_LAYER, GIMMICK_ELEM_FIRE, 1060, 100, 18, 0.4f, 1, 1, 2},
        {GIMMICK_DARUMA_LAYER, GIMMICK_ELEM_STORM, 1200, 100, 18, 3.5f, 1, 0, 2},
        {GIMMICK_INK_DRAGON, 0, 700, 620, 60, 0, 1, 460.0f + showcase_cycle(g, 2.0f, 0.0f) * 560.0f,
         0},
    };
    for (size_t i = 0; i < sizeof props / sizeof props[0]; ++i) {
        spawn_prop(g, &props[i]);
    }
    /* 見切りの輪: 遠い弾・掛かる弾・内側の弾 */
    static const float shot[4][2] = {
        {230.0f, -2.6f}, {165.0f, -1.0f}, {118.0f, 0.5f}, {196.0f, 2.2f}};
    for (int i = 0; i < 4; ++i) {
        const float a = shot[i][1];
        spawn_shot(g, i == 1 ? PROJ_FIREBALL : PROJ_ARROW, g->shrines[0].x + cosf(a) * shot[i][0],
                   g->shrines[0].y + sinf(a) * shot[i][0], a + 3.14159265f, SHOT_HOSTILE,
                   PROJ_LOOK_SHOT);
    }
    draw_enso_path(g, 1000.0f, 360.0f, 92.0f, 5.35f, 4);
    static const EnemyDefId ringed[4] = {ENEMY_HOROKU, ENEMY_ARCHER, ENEMY_HITODAMA,
                                         ENEMY_UMBRELLA};
    for (int i = 0; i < 4; ++i) {
        const float a = (float)i * 1.57f + 0.5f;
        const YokaiPose p = {.def = ringed[i],
                             .x = 1000.0f + cosf(a) * 42.0f,
                             .y = 360.0f + sinf(a) * 38.0f,
                             .facing = 3.1f};
        (void)spawn_pose(g, &p);
    }
    for (int i = 0; i < 4; ++i) {
        spawn_shot(g, PROJ_ARROW, 830.0f + (float)i * 48.0f, 230.0f - (float)(i % 2) * 34.0f,
                   -0.4f - (float)i * 0.6f, SHOT_RETURNED, PROJ_LOOK_STONE);
    }
    spawn_shot(g, PROJ_FIREBALL, 1130.0f, 210.0f, 0.2f, SHOT_RETURNED, PROJ_LOOK_FIREBIRD);
    spawn_shot(g, PROJ_FIREBALL, 1210.0f, 260.0f, 2.7f, SHOT_RETURNED, PROJ_LOOK_FIREBIRD);
}

static void spawn_act2_props(GameState *g)
{
    const float glow = GIMMICK_TORII_GLOW_S * (1.0f - showcase_cycle(g, 1.2f, 0.0f));
    const PropPose left = {GIMMICK_TORII_GATE, 0, 384, 360, 32, 0, 0, 0, 0};
    const PropPose right = {GIMMICK_TORII_GATE, 0, 896, 360, 32, 0, glow, 0, 0};
    spawn_prop(g, &left);
    spawn_prop(g, &right);
    static const ProjKind kinds[5] = {PROJ_ARROW, PROJ_FIREBALL, PROJ_STORM_ORB, PROJ_WIND_SICKLE,
                                      PROJ_HOMING_OFUDA};
    for (int k = 0; k < 5; ++k) {
        for (int p = SHOT_HOSTILE; p <= SHOT_SEALED; ++p) {
            spawn_shot(g, kinds[k], 520.0f + (float)p * 76.0f, 110.0f + (float)k * 44.0f, 0.0f,
                       (ShotPose)p, PROJ_LOOK_SHOT);
        }
    }
    spawn_shot(g, PROJ_ARROW, 540.0f, 372.0f, 3.10f, SHOT_JUST, PROJ_LOOK_SHOT);
}

static void spawn_act3_props(GameState *g)
{
    const PropPose props[] = {
        {GIMMICK_SPIRIT_PILLAR, GIMMICK_ELEM_FIRE, 640, 130, 16, 0, 4, 0, 0},
        {GIMMICK_SPIRIT_PILLAR, GIMMICK_ELEM_FIRE, 441, 475, 16, 0, 5, 0, 0},
        {GIMMICK_SPIRIT_PILLAR, GIMMICK_ELEM_FIRE, 839, 475, 16, 0, 3, 0, 0},
        {GIMMICK_SPIRIT_PILLAR, GIMMICK_ELEM_STORM, 1000, 180, 16, 0, 4, 0, 0},
        {GIMMICK_SPIRIT_PILLAR, GIMMICK_ELEM_STORM, 1180, 420, 16, 0, 4, 0, 0},
        {GIMMICK_SPIRIT_PILLAR, 0, 150, 200, 16, 0, 0, 0,
         3.0f * (1.0f - showcase_cycle(g, 3.0f, 0.0f))},
        {GIMMICK_INK_DRAGON, 0, 330, 330, 60, 1.1f, 1,
         460.0f + showcase_cycle(g, 2.0f, 0.0f) * 560.0f, 2.5f},
    };
    for (size_t i = 0; i < sizeof props / sizeof props[0]; ++i) {
        spawn_prop(g, &props[i]);
    }
}

static void flood_ink(GameState *g)
{
    float *ink = fluid_channel_mut(&g->fluid, 0);
    if (ink == NULL) {
        return;
    }
    for (int y = 2; y < FLUID_H - 2; ++y) {
        for (int x = 2; x < FLUID_W - 2; ++x) {
            ink[y * FLUID_W + x] = 1.2f;
        }
    }
    fluid_end_mut_borrow(&g->fluid);
}

/* 0: every yokai pose, 1: the same under heavy ink, 2..4: props of acts 1..3, 5: 宵闇.
 * Every pose is a pure function of the tick, so rebuilding the page each frame animates it while
 * the entity ids, and with them the renderer's per-entity memory, stay the same. */
static void populate_overhaul_page(GameState *g, UiView *ui, int subpage)
{
    const RunConfig cfg = meta_run_config_preset(BRUSH_STYLE_HEAVY, UINT64_C(2026));
    const uint64_t ticks = g->ticks;
    const int sub = subpage % SHOWCASE_OVERHAUL_SUBS;
    static const int32_t k_act[SHOWCASE_OVERHAUL_SUBS] = {0, 2, 0, 1, 2, 0, 1};
    game_init(g, &cfg);
    g->ticks = ticks;
    g->phase = RUN_PHASE_PLAYING;
    g->phase_t = 5.0f;
    ui->showcase_subpage = sub;
    g->run.act_index = k_act[sub];
    g->shrine_count = 1;
    g->shrines[0].x = sub <= 1 || sub == 6 ? 1130.0f : (sub == 2 ? 330.0f : 640.0f);
    g->shrines[0].y = sub <= 1 || sub == 6 ? 640.0f : (sub == 2 ? 400.0f : 360.0f);
    g->player.cursor_x = 1240.0f;
    g->player.cursor_y = 90.0f;
    fluid_reset(&g->fluid);
    if (sub <= 1) {
        spawn_yokai_lineup(g);
    } else if (sub == 2) {
        spawn_act1_props(g);
    } else if (sub == 3) {
        spawn_act2_props(g);
    } else if (sub == 4) {
        spawn_act3_props(g);
    } else if (sub == 6) {
        spawn_armed_yokai(g);
    } else {
        g->run.omen = OMEN_DARKNESS;
        g->player.cursor_x = 930.0f;
        g->player.cursor_y = 220.0f;
        spawn_yokai_lineup(g);
        for (int i = 0; i < 6; ++i) {
            const float a = (float)i * 1.05f + 0.3f;
            spawn_shot(g, (ProjKind)(i % 3), 640.0f + cosf(a) * 230.0f, 360.0f + sinf(a) * 200.0f,
                       a + 3.14159265f, SHOT_HOSTILE, PROJ_LOOK_SHOT);
        }
        paint_fluid_blob(&g->fluid, 0, 40.0f, 44.0f, 24.0f, 9.0f, 1.15f);
        paint_fluid_blob(&g->fluid, 1, 120.0f, 30.0f, 12.0f, 6.0f, 1.0f);
        paint_fluid_blob(&g->fluid, 2, 26.0f, 82.0f, 14.0f, 6.0f, 1.0f);
    }
    if (sub == 1) {
        flood_ink(g);
    }
    fluid_sanitize_channels(&g->fluid);
}

static void setup_page(GameState *g, RenderState *r, UiView *ui, int page, int subpage)
{
    ui->showcase_page = page;
    ui->showcase_subpage = subpage;
    ui->settled = false;
    ui->settle_preview = false;
    ui->paused = false;
    ui->cursor_scale = 100;
    ui->settings_notice_t = 0.0f;
    ui->settings_notice_kind = 0;
    ui->hover_choice = UI_HOVER_NONE;
    render_reset_vfx(r, UINT64_C(2026));

    if (page == 1) {
        ui->showcase_subpage = subpage % 2;
        if (ui->showcase_subpage == 0) {
            populate_entities_and_projectiles(g, r, false);
        } else {
            populate_p2_entities_showcase(g, r, ui);
        }
    } else if (page == 2) {
        ui->showcase_subpage = 0;
        populate_entities_and_projectiles(g, r, true);
    } else if (page == 3) {
        ui->showcase_subpage = subpage % SHOWCASE_REWARD_SUBS;
        populate_reward_page(g, ui->showcase_subpage);
        r->reward_anim_t = 1.0f;
    } else if (page == 4) {
        populate_lobby_or_brush_page(g, ui, subpage);
    } else if (page == 5) {
        populate_shop_pause_or_settings_page(g, ui, subpage);
    } else if (page == 6) {
        populate_result_page(g, ui, subpage);
        r->victory_scroll_t = 1.0f;
    } else {
        populate_overhaul_page(g, ui, subpage);
    }
    r->props.veil_fade = g->run.omen == OMEN_DARKNESS ? 1.0f : 0.0f;
}

static void save_showcase_screenshot(int page, int subpage)
{
    if (showcase_mkdir("build") != 0 && errno != EEXIST) {
        TraceLog(LOG_WARNING, "INKSTORM: failed to create build/ for screenshot");
        return;
    }
    if (showcase_mkdir("build/snaps") != 0 && errno != EEXIST) {
        TraceLog(LOG_WARNING, "INKSTORM: failed to create build/snaps/ for screenshot");
        return;
    }
    char path[128];
    if (subpage == 0) {
        snprintf(path, sizeof path, "build/snaps/showcase_p%d.png", page);
    } else {
        snprintf(path, sizeof path, "build/snaps/showcase_p%d_s%d.png", page, subpage);
    }
    Image img = LoadImageFromScreen();
    if (img.data != NULL) {
        if (ExportImage(img, path)) {
            TraceLog(LOG_INFO, "INKSTORM: saved showcase screenshot %s", path);
        } else {
            TraceLog(LOG_WARNING, "INKSTORM: failed to save screenshot %s", path);
        }
        UnloadImage(img);
    }
}

static int run_showcase_snap_mode(GameState *game, RenderState *render, UiView *ui,
                                  const char *snap_dir)
{
    enum { SNAPS = 20 };
    static const int k_snap_page[SNAPS] = {1, 1, 2, 3, 5, 6, 4, 3, 3, 4,
                                           4, 4, 6, 7, 7, 7, 7, 7, 7, 7};
    static const int k_snap_sub[SNAPS] = {0,
                                          1,
                                          0,
                                          0,
                                          2,
                                          0,
                                          2 + GUIDE_SLIDE_COUNT - 1,
                                          5,
                                          6,
                                          1,
                                          2 + GUIDE_SLIDE_COUNT,
                                          3 + GUIDE_SLIDE_COUNT,
                                          2,
                                          0,
                                          1,
                                          2,
                                          3,
                                          4,
                                          5,
                                          6};

    RenderTexture2D target = LoadRenderTexture(INK_SCREEN_W, INK_SCREEN_H);
    if (!render_texture_usable(target) || target.id == render->scene.id ||
        target.id == render->bg_cache.id) {
        fputs("INKSTORM: failed to create offscreen render texture for showcase --snap\n", stderr);
        if (target.id != 0) {
            UnloadRenderTexture(target);
        }
        return EXIT_FAILURE;
    }

    bool ok = true;
    for (int i = 0; i < SNAPS && ok; ++i) {
        setup_page(game, render, ui, k_snap_page[i], k_snap_sub[i]);
        game->ticks++;
        render->vfx_time += INK_FIXED_DT;
        ok = app_snap_capture(render, game, ui, target, snap_dir, i + 1);
    }

    UnloadRenderTexture(target);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}

int app_run_showcase(GameState *game, RenderState *render, const CliOptions *opts,
                     uint32_t fault_mask)
{
    const bool snap_mode = (opts->snap_dir != NULL);
    if (snap_mode && !app_snap_ensure_dir(opts->snap_dir)) {
        return EXIT_FAILURE;
    }

    if (snap_mode || opts->smoke_frames > 0) {
        SetConfigFlags(FLAG_WINDOW_HIDDEN);
    } else {
        SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    }
    InitWindow(INK_SCREEN_W, INK_SCREEN_H, "INKSTORM - Showcase");
    if (!IsWindowReady()) {
        return EXIT_FAILURE;
    }
    if (!snap_mode && opts->smoke_frames == 0) {
        SetWindowMinSize(640, 360);
    }
    SetTargetFPS(INK_TICK_HZ);

    char font_path[PATH_MAX];
    char title_font_path[PATH_MAX];
    const bool has_font =
        app_resolve_asset_path("fonts/ui_mincho.ttf", font_path, sizeof font_path);
    const bool has_title_font =
        app_resolve_asset_path("fonts/title_brush.ttf", title_font_path, sizeof title_font_path);
    char sprite_dir[PATH_MAX];
    const bool has_sprites = app_resolve_asset_path("sprites", sprite_dir, sizeof sprite_dir);
    const RenderOptions render_opts = {
        .use_post = opts->use_post,
        .fault_mask = fault_mask,
        .font_path = has_font ? font_path : NULL,
        .title_font_path = has_title_font ? title_font_path : NULL,
        .sprite_dir = has_sprites ? sprite_dir : NULL,
    };
    render_init(render, &render_opts);

    UiView ui = {
        .scene = UI_SCENE_SHOWCASE,
        .hover_choice = UI_HOVER_NONE,
        .shake_scale = 100,
        .cursor_scale = 100,
        .showcase_page = 1,
        .showcase_subpage = 0,
    };

    if (snap_mode) {
        const int status = run_showcase_snap_mode(game, render, &ui, opts->snap_dir);
        render_close(render);
        CloseWindow();
        return status;
    }

    int page = 1;
    int subpage = 0;
    setup_page(game, render, &ui, page, subpage);

    int frame_idx = 0;
    int remaining = opts->smoke_frames;
    while (remaining > 0 || !WindowShouldClose()) {
        int next_page = page;
        int next_sub = subpage;

        if (remaining > 0) {
            /* Automatically sweep all 7 pages, reward variants, Lobby, Guide, goals, daily & Result
             * during --smoke-frames (18 slots every 2 frames = 36 frames per full cycle). */
            enum { SLOTS = 18 };
            static const struct {
                int page, sub;
            } k_sweep[SLOTS] = {
                {1, 0},
                {1, 1},
                {2, 0},
                {3, 0},
                {3, 2},
                {3, 4},
                {4, 0},
                {4, 2},
                {4, 2 + GUIDE_SLIDE_COUNT - 1},
                {5, 2},
                {6, 0},
                {6, 1},
                {3, 5},
                {3, 6},
                {4, 2 + GUIDE_SLIDE_COUNT},
                {4, 3 + GUIDE_SLIDE_COUNT},
                {SHOWCASE_OVERHAUL_PAGE, 0},
                {SHOWCASE_OVERHAUL_PAGE, 2},
            };
            const int slot = (frame_idx / 2) % SLOTS;
            next_page = k_sweep[slot].page;
            next_sub = k_sweep[slot].sub;
        } else {
            if (IsKeyPressed(KEY_ONE)) {
                next_page = 1;
                next_sub = 0;
            } else if (IsKeyPressed(KEY_TWO)) {
                next_page = 2;
                next_sub = 0;
            } else if (IsKeyPressed(KEY_THREE)) {
                next_page = 3;
                next_sub = 0;
            } else if (IsKeyPressed(KEY_FOUR)) {
                next_page = 4;
                next_sub = 0;
            } else if (IsKeyPressed(KEY_FIVE)) {
                next_page = 5;
                next_sub = 0;
            } else if (IsKeyPressed(KEY_SIX)) {
                next_page = 6;
                next_sub = 0;
            } else if (IsKeyPressed(KEY_SEVEN)) {
                next_page = SHOWCASE_OVERHAUL_PAGE;
                next_sub = 0;
            } else if (IsKeyPressed(KEY_RIGHT)) {
                next_page = page < SHOWCASE_OVERHAUL_PAGE ? page + 1 : 1;
                next_sub = 0;
            } else if (IsKeyPressed(KEY_LEFT)) {
                next_page = page > 1 ? page - 1 : SHOWCASE_OVERHAUL_PAGE;
                next_sub = 0;
            }
            if (IsKeyPressed(KEY_TAB)) {
                if (page == 1) {
                    next_sub = (subpage + 1) % 2;
                } else if (page == 6) {
                    next_sub = (subpage + 1) % SHOWCASE_RESULT_SUBS;
                } else if (page == 3) {
                    next_sub = (subpage + 1) % SHOWCASE_REWARD_SUBS;
                } else if (page == 4) {
                    next_sub = (subpage + 1) % SHOWCASE_LOBBY_SUBS;
                } else if (page == 5) {
                    next_sub = (subpage + 1) % 3;
                } else if (page == SHOWCASE_OVERHAUL_PAGE) {
                    next_sub = (subpage + 1) % SHOWCASE_OVERHAUL_SUBS;
                }
            }
            if (IsKeyPressed(KEY_F1)) {
                ui.xray = !ui.xray;
            }
            if (IsKeyPressed(KEY_F11) ||
                ((IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT)) &&
                 (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)))) {
                if (IsWindowFullscreen()) {
                    ToggleFullscreen();
                } else {
                    ToggleBorderlessWindowed();
                }
            }
        }

        if (next_page != page || next_sub != subpage) {
            page = next_page;
            subpage = next_sub;
            setup_page(game, render, &ui, page, subpage);
        } else if (page == SHOWCASE_OVERHAUL_PAGE) {
            populate_overhaul_page(game, &ui, subpage);
        }

        game->ticks++;
        render->vfx_time += INK_FIXED_DT;
        render_draw(render, game, &ui);
        frame_idx++;

        if (remaining == 0 && IsKeyPressed(KEY_F12)) {
            save_showcase_screenshot(page, subpage);
        }
        if (remaining > 0 && --remaining == 0) {
            break;
        }
    }

    render_close(render);
    CloseWindow();
    return EXIT_SUCCESS;
}
