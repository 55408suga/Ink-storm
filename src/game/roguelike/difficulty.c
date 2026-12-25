#include "roguelike/difficulty.h"

#include "roguelike/upgrades.h"

#include <stddef.h>

DifficultyMods difficulty_neutral(void)
{
    return (DifficultyMods){
        .proj_speed_mul = 1.0f,
        .attack_cd_mul = 1.0f,
        .enemy_hp_mul = 1.0f,
        .boss_hp_mul = 1.0f,
        .boss_cd_mul = 1.0f,
        .spawn_interval_mul = 1.0f,
        .quota_mul = 1.0f,
        .ink_regen_mul = 1.0f,
        .score_mul = 1.0f,
        .crystal_mul = 1.0f,
        .min_elite_act = 1,
    };
}

DifficultyMods difficulty_for_rank(int32_t rank)
{
    DifficultyMods d = difficulty_neutral();
    if (rank >= 1) {
        d.proj_speed_mul *= 1.20f;
    }
    if (rank >= 2) {
        d.boss_hp_mul *= 1.20f;
    }
    if (rank >= 3) {
        d.min_elite_act = 0;
    }
    if (rank >= 4) {
        d.ink_regen_mul *= 0.75f;
    }
    if (rank >= 5) {
        d.shrine_hp_add -= 3;
    }
    if (rank >= 6) {
        /* Faster attacks alone would only hand a good player more shots to return. */
        d.attack_cd_mul *= 0.80f;
        d.proj_speed_mul *= 1.10f;
    }
    if (rank >= 7) {
        d.max_alive_add += 3;
        d.spawn_interval_mul *= 0.72f;
    }
    if (rank >= 8) {
        d.enemy_hp_mul *= 1.35f;
    }
    if (rank >= 9) {
        d.boss_cd_mul *= 0.75f;
        d.boss_hp_mul *= 1.25f;
    }
    if (rank >= 10) {
        d.calm_disabled = true;
        d.clear_heal_off = true;
    }
    const float steps = (float)(rank < 0 ? 0 : (rank > META_MAX_RANK ? META_MAX_RANK : rank));
    d.score_mul += 0.10f * steps;
    d.crystal_mul += 0.10f * steps;
    return d;
}

/* How hard the main campaign leans on the player, wave by wave. Early waves put fewer and slower
 * shots in the air instead of fewer foes: what kills a foe is a returned shot, so a thinner field
 * would make a wave longer rather than easier. */
typedef struct {
    float attack_cd_mul;
    float proj_speed_mul;
} StagePressure;

static const StagePressure k_stage_pressure[GAME_MAIN_ACT_COUNT][GAME_BOSS_WAVE_INDEX + 1] = {
    {{1.80f, 0.82f}, {2.00f, 0.80f}, {1.95f, 0.84f}, {1.50f, 0.90f}},
    {{1.35f, 0.95f}, {1.30f, 0.97f}, {1.25f, 1.00f}, {1.00f, 1.03f}},
    {{1.20f, 1.00f}, {1.15f, 1.00f}, {1.10f, 1.00f}, {0.85f, 1.08f}},
};

/* Bosses pace their own attacks, so the ramp above only reaches their escorts. Warnings keep their
 * full length; what shrinks is the pause between two attacks. */
static const float k_stage_boss_cd[GAME_MAIN_ACT_COUNT] = {1.00f, 0.90f, 0.72f};

void difficulty_apply_stage(DifficultyMods *d, int32_t act_index, int32_t wave_index)
{
    if (d == NULL || act_index < 0 || act_index >= GAME_MAIN_ACT_COUNT || wave_index < 0 ||
        wave_index > GAME_BOSS_WAVE_INDEX) {
        return;
    }
    d->attack_cd_mul *= k_stage_pressure[act_index][wave_index].attack_cd_mul;
    d->proj_speed_mul *= k_stage_pressure[act_index][wave_index].proj_speed_mul;
    if (wave_index == GAME_BOSS_WAVE_INDEX) {
        d->boss_cd_mul *= k_stage_boss_cd[act_index];
    }
}

void difficulty_apply_omen(DifficultyMods *d, OmenId omen)
{
    if (d == NULL) {
        return;
    }
    switch (omen) {
    case OMEN_NIGHT_PARADE:
        d->quota_mul *= 1.5f;
        d->spawn_interval_mul *= 0.75f;
        d->max_alive_add += 2;
        break;
    case OMEN_WILD_WIND:
        d->ambient_wind = true;
        break;
    case OMEN_DRY_INK:
        d->ink_regen_mul *= 0.5f;
        break;
    case OMEN_ELITE_HUNT:
        d->elite_prob_add += 0.40f;
        d->min_elite_act = 0;
        break;
    case OMEN_BLOOD_MOON:
        d->attack_cd_mul *= 0.75f;
        d->proj_speed_mul *= 1.12f;
        break;
    case OMEN_CALM:
    case OMEN_DARKNESS: /* only takes away sight, which the renderer owns */
    case OMEN_COUNT:
    default:
        break;
    }
}

void difficulty_recompute(GameState *g)
{
    if (g == NULL) {
        return;
    }
    const DifficultyMods before = g->internal.diff;
    DifficultyMods next = difficulty_for_rank(g->config.rank);
    difficulty_apply_stage(&next, g->run.act_index, g->run.wave_index);
    difficulty_apply_omen(&next, g->run.omen);
    g->internal.diff = next;
    /* Ink regeneration and shrine HP are folded into the run modifiers. */
    if (before.ink_regen_mul != next.ink_regen_mul || before.shrine_hp_add != next.shrine_hp_add) {
        roguelike_recompute_modifiers(g);
    }
}
