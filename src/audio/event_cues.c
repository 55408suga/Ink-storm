#include "event_cues.h"

#include "game.h"
#include "synth_voices.h"

#include <stddef.h>

/* Pitch ratios for voices tuned at their own base: bell 660 Hz, bamboo 735 Hz. */
#define BELL_D5 0.890f
#define BELL_G5 1.188f
#define BELL_A5 1.333f
#define BELL_D6 1.780f
#define BELL_G6 2.376f
#define BELL_A6 2.667f
#define BELL_D7 3.560f
#define WOOD_G4 0.533f
#define WOOD_A4 0.599f
#define WOOD_D5 0.799f
/* 拍子木: the same wood struck short and high */
#define WOOD_CLAPPER 2.600f

#define JUST_COMBO_SAMPLES ((uint64_t)AUDIO_SAMPLE_RATE * 3u / 2u)
#define ORB_COMBO_SAMPLES ((uint64_t)AUDIO_SAMPLE_RATE * 9u / 10u)

typedef struct {
    AudioVoiceKind kind;
    uint16_t delay_ms;
    float freq;
    float param;
} CueNote;

#define PLAY(audio, at, notes)                                                                     \
    play_notes((audio), (at), (notes), sizeof(notes) / sizeof((notes)[0]))

static void play_notes(AudioState *audio, uint64_t at, const CueNote *notes, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        audio_voice_spawn(audio, notes[i].kind,
                          at + (uint64_t)notes[i].delay_ms * AUDIO_SAMPLE_RATE / 1000u,
                          notes[i].freq, notes[i].param);
    }
}

float audio_chain_note(int32_t chain)
{
    static const uint8_t k_phrase[10] = {5, 6, 7, 6, 4, 3, 4, 5, 6, 7};
    if (chain < 2) {
        return k_yo_scale[0];
    }
    return chain <= 9 ? k_yo_scale[chain - 2] : k_yo_scale[k_phrase[chain % 10]];
}

static uint8_t combo_step(uint8_t *step, uint64_t *until, uint64_t now, uint64_t window,
                          uint8_t count)
{
    *step = now < *until ? (uint8_t)((*step + 1u) % count) : 0u;
    *until = now + window;
    return *step;
}

float audio_next_orb_pitch(AudioState *audio, uint64_t at_sample)
{
    static const float k_ratio[8] = {1.0f, 1.122f, 1.335f, 1.498f, 1.682f, 2.0f, 1.682f, 1.498f};
    return k_ratio[combo_step(&audio->orb_step, &audio->orb_until_sample, at_sample,
                              ORB_COMBO_SAMPLES, 8u)];
}

static void cue_deflect(AudioState *audio, const GameEvent *ev, uint64_t at, AudioCueTick *tick)
{
    if ((ev->flags & EVF_DEFLECT_JUST) != 0u) {
        if (tick->just_played) {
            return;
        }
        tick->just_played = true;
        static const float k_bell[4] = {BELL_D6, BELL_G6, BELL_A6, BELL_D7};
        const uint8_t step =
            combo_step(&audio->just_step, &audio->just_until_sample, at, JUST_COMBO_SAMPLES, 4u);
        const CueNote notes[] = {
            {AUDIO_VOICE_DEFLECT_BAMBOO, 0, 0.0f, WOOD_CLAPPER},
            {AUDIO_VOICE_WARD_BELL, 5, 0.0f, k_bell[step]},
        };
        PLAY(audio, at, notes);
        return;
    }
    if (!tick->deflect_played) {
        tick->deflect_played = true;
        audio_voice_spawn(audio, AUDIO_VOICE_DEFLECT_BAMBOO, at, 735.0f, 0.0f);
    }
}

static void cue_enso(AudioState *audio, int32_t captured, uint64_t at)
{
    static const CueNote k_small[] = {
        {AUDIO_VOICE_KILL_TAIKO, 0, 136.0f, 0.0f},
        {AUDIO_VOICE_WARD_BELL, 15, 0.0f, BELL_D6},
    };
    static const CueNote k_big[] = {
        {AUDIO_VOICE_SLAM_TAIKO, 0, 79.0f, 0.0f},
        {AUDIO_VOICE_SURGE_KOTO, 40, 392.0f, 0.0f},
    };
    static const CueNote k_grand[] = {
        {AUDIO_VOICE_BOSS_TAIKO, 0, 67.0f, 0.0f},
        {AUDIO_VOICE_WARD_BELL, 110, 0.0f, BELL_D5},
        {AUDIO_VOICE_WARD_BELL, 200, 0.0f, BELL_A5},
    };
    PLAY(audio, at, k_small);
    if (captured >= 3) {
        PLAY(audio, at, k_big);
    }
    if (captured >= 6) {
        PLAY(audio, at, k_grand);
    }
}

static void cue_treasure(AudioState *audio, int32_t what, uint64_t at)
{
    static const CueNote k_appear[] = {
        {AUDIO_VOICE_KILL_TAIKO, 0, 136.0f, 0.0f},
        {AUDIO_VOICE_KILL_TAIKO, 130, 136.0f, 0.0f},
        {AUDIO_VOICE_KILL_TAIKO, 195, 136.0f, 0.0f},
        {AUDIO_VOICE_DEFLECT_BAMBOO, 260, 0.0f, WOOD_D5},
    };
    static const CueNote k_caught[] = {
        {AUDIO_VOICE_REWARD_PICK, 0, 385.0f, 0.0f},  {AUDIO_VOICE_PART_BREAK, 0, 900.0f, 0.0f},
        {AUDIO_VOICE_PART_BREAK, 70, 860.0f, 0.0f},  {AUDIO_VOICE_PART_BREAK, 125, 885.0f, 0.0f},
        {AUDIO_VOICE_SURGE_KOTO, 60, 392.0f, 0.0f},  {AUDIO_VOICE_WARD_BELL, 280, 0.0f, BELL_D6},
        {AUDIO_VOICE_WARD_BELL, 400, 0.0f, BELL_A6},
    };
    static const CueNote k_escaped[] = {
        {AUDIO_VOICE_KILL_TAIKO, 0, 136.0f, 0.0f},
        {AUDIO_VOICE_KILL_TAIKO, 65, 136.0f, 0.0f},
        {AUDIO_VOICE_KILL_TAIKO, 120, 136.0f, 0.0f},
        {AUDIO_VOICE_REWARD_REROLL, 120, 0.0f, 0.0f},
    };
    if (what == TREASURE_EV_APPEAR) {
        PLAY(audio, at, k_appear);
    } else if (what == TREASURE_EV_CAUGHT) {
        PLAY(audio, at, k_caught);
    } else if (what == TREASURE_EV_ESCAPED) {
        PLAY(audio, at, k_escaped);
    }
}

static void cue_formation(AudioState *audio, int32_t formation, uint64_t at)
{
    static const CueNote k_call[] = {
        {AUDIO_VOICE_BOSS_TAIKO, 0, 67.0f, 0.0f},
        {AUDIO_VOICE_SLAM_TAIKO, 240, 79.0f, 0.0f},
    };
    static const CueNote k_sign[FORMATION_COUNT][3] = {
        [FORMATION_ARROW_WALL] = {{AUDIO_VOICE_DEFLECT_BAMBOO, 420, 0.0f, WOOD_CLAPPER},
                                  {AUDIO_VOICE_DEFLECT_BAMBOO, 500, 0.0f, WOOD_CLAPPER},
                                  {AUDIO_VOICE_DEFLECT_BAMBOO, 580, 0.0f, WOOD_CLAPPER}},
        [FORMATION_PINCER] = {{AUDIO_VOICE_KILL_TAIKO, 420, 136.0f, 0.0f},
                              {AUDIO_VOICE_SLAM_TAIKO, 580, 79.0f, 0.0f},
                              {AUDIO_VOICE_NONE, 0, 0.0f, 0.0f}},
        [FORMATION_SPIRIT_RIVER] = {{AUDIO_VOICE_PURIFY, 400, 662.0f, 0.0f},
                                    {AUDIO_VOICE_WARD_BELL, 620, 0.0f, BELL_D5},
                                    {AUDIO_VOICE_NONE, 0, 0.0f, 0.0f}},
        [FORMATION_DARUMA_MARCH] = {{AUDIO_VOICE_DEFLECT_BAMBOO, 420, 0.0f, WOOD_G4},
                                    {AUDIO_VOICE_DEFLECT_BAMBOO, 580, 0.0f, WOOD_G4},
                                    {AUDIO_VOICE_DEFLECT_BAMBOO, 740, 0.0f, WOOD_G4}},
        [FORMATION_CHARGE] = {{AUDIO_VOICE_KILL_TAIKO, 420, 136.0f, 0.0f},
                              {AUDIO_VOICE_KILL_TAIKO, 490, 136.0f, 0.0f},
                              {AUDIO_VOICE_KILL_TAIKO, 550, 136.0f, 0.0f}},
        [FORMATION_ELEMENT_RING] = {{AUDIO_VOICE_WARD_BELL, 420, 0.0f, BELL_G5},
                                    {AUDIO_VOICE_WARD_BELL, 540, 0.0f, BELL_A5},
                                    {AUDIO_VOICE_NONE, 0, 0.0f, 0.0f}},
    };
    if (formation <= FORMATION_NONE || formation >= FORMATION_COUNT) {
        return;
    }
    audio_voice_spawn_scaled(audio, k_call[0].kind, at, k_call[0].freq, k_call[0].param, 1, true);
    play_notes(audio, at, &k_call[1], 1);
    PLAY(audio, at, k_sign[formation]);
}

static void cue_ougi(AudioState *audio, int32_t ougi, uint64_t at)
{
    /* The shared crest: two claps and a koto D. Arts that fire many times a wave go without it. */
    static const CueNote k_crest[] = {
        {AUDIO_VOICE_DEFLECT_BAMBOO, 0, 0.0f, WOOD_CLAPPER},
        {AUDIO_VOICE_DEFLECT_BAMBOO, 110, 0.0f, WOOD_CLAPPER},
        {AUDIO_VOICE_CHAIN_KOTO, 150, 293.66f, 0.0f},
        {AUDIO_VOICE_CHAIN_KOTO, 230, 587.33f, 0.0f},
    };
    static const CueNote k_phoenix[] = {{AUDIO_VOICE_CHAIN_KOTO, 0, 659.25f, 0.0f},
                                        {AUDIO_VOICE_CHAIN_KOTO, 60, 783.99f, 0.0f}};
    static const CueNote k_scorched[] = {{AUDIO_VOICE_IGNITE_FLAME, 0, 285.0f, 0.0f}};
    static const CueNote k_hail[] = {{AUDIO_VOICE_DEFLECT_BAMBOO, 0, 0.0f, WOOD_D5},
                                     {AUDIO_VOICE_DEFLECT_BAMBOO, 45, 0.0f, WOOD_A4}};
    static const CueNote k_raijin[] = {{AUDIO_VOICE_BOSS_TAIKO, 160, 67.0f, 0.0f},
                                       {AUDIO_VOICE_SLAM_TAIKO, 290, 79.0f, 0.0f}};
    static const CueNote k_storm_eye[] = {{AUDIO_VOICE_PURIFY, 120, 662.0f, 0.0f}};
    static const CueNote k_typhoon[] = {{AUDIO_VOICE_PURIFY, 160, 662.0f, 0.0f},
                                        {AUDIO_VOICE_SLAM_TAIKO, 160, 79.0f, 0.0f}};
    static const CueNote k_selfless[] = {{AUDIO_VOICE_WARD_BELL, 0, 0.0f, BELL_D5},
                                         {AUDIO_VOICE_WARD_BELL, 260, 0.0f, BELL_D6}};
    static const CueNote k_dragon[] = {{AUDIO_VOICE_BOSS_TAIKO, 160, 67.0f, 0.0f},
                                       {AUDIO_VOICE_SLAM_TAIKO, 330, 79.0f, 0.0f},
                                       {AUDIO_VOICE_SLAM_TAIKO, 450, 79.0f, 0.0f},
                                       {AUDIO_VOICE_BOSS_TAIKO, 560, 67.0f, 0.0f}};
    switch ((OugiId)ougi) {
    case OUGI_PHOENIX_DANCE:
        PLAY(audio, at, k_phoenix);
        break;
    case OUGI_SCORCHED_EARTH:
        PLAY(audio, at, k_scorched);
        break;
    case OUGI_TENGU_HAIL:
        PLAY(audio, at, k_hail);
        break;
    case OUGI_RAIJIN_CALL:
        PLAY(audio, at, k_crest);
        PLAY(audio, at, k_raijin);
        break;
    case OUGI_STORM_EYE:
        PLAY(audio, at, k_crest);
        PLAY(audio, at, k_storm_eye);
        break;
    case OUGI_WALKING_TYPHOON:
        PLAY(audio, at, k_crest);
        PLAY(audio, at, k_typhoon);
        break;
    case OUGI_SELFLESS_STATE:
        PLAY(audio, at, k_selfless);
        break;
    case OUGI_INK_DRAGON:
        PLAY(audio, at, k_crest);
        PLAY(audio, at, k_dragon);
        break;
    case OUGI_COUNT:
    default:
        break;
    }
}

static void cue_trinity(AudioState *audio, int32_t elem, uint64_t at)
{
    static const CueNote k_bells[] = {
        {AUDIO_VOICE_WARD_BELL, 0, 0.0f, BELL_D5},
        {AUDIO_VOICE_WARD_BELL, 70, 0.0f, BELL_G5},
        {AUDIO_VOICE_WARD_BELL, 140, 0.0f, BELL_A5},
        {AUDIO_VOICE_BOSS_TAIKO, 210, 67.0f, 0.0f},
    };
    PLAY(audio, at, k_bells);
    const CueNote burst = {elem == (int32_t)GIMMICK_ELEM_FIRE ? AUDIO_VOICE_IGNITE_FLAME
                                                              : AUDIO_VOICE_STORM_ZAP,
                           210, elem == (int32_t)GIMMICK_ELEM_FIRE ? 285.0f : 1320.0f, 0.0f};
    play_notes(audio, at, &burst, 1u);
}

static bool cue_reward(AudioState *audio, uint32_t flags, uint64_t at)
{
    static const CueNote k_ougi[] = {
        {AUDIO_VOICE_DEFLECT_BAMBOO, 0, 0.0f, WOOD_CLAPPER},
        {AUDIO_VOICE_DEFLECT_BAMBOO, 130, 0.0f, WOOD_CLAPPER},
        {AUDIO_VOICE_DEFLECT_BAMBOO, 225, 0.0f, WOOD_CLAPPER},
        {AUDIO_VOICE_DEFLECT_BAMBOO, 290, 0.0f, WOOD_CLAPPER},
        {AUDIO_VOICE_BOSS_TAIKO, 360, 67.0f, 0.0f},
        {AUDIO_VOICE_SURGE_KOTO, 380, 392.0f, 0.0f},
        {AUDIO_VOICE_WARD_BELL, 470, 0.0f, BELL_D6},
    };
    static const CueNote k_gold[] = {
        {AUDIO_VOICE_REWARD_PICK, 0, 385.0f, 0.0f},
        {AUDIO_VOICE_PART_BREAK, 40, 900.0f, 0.0f},
        {AUDIO_VOICE_WARD_BELL, 110, 0.0f, BELL_A6},
    };
    if ((flags & EVF_REWARD_OUGI) != 0u) {
        PLAY(audio, at, k_ougi);
        return true;
    }
    if ((flags & EVF_REWARD_GOLD) != 0u) {
        PLAY(audio, at, k_gold);
        return true;
    }
    return false;
}

static void cue_guard(AudioState *audio, int32_t def_id, uint64_t at)
{
    static const CueNote k_mirror[] = {{AUDIO_VOICE_WARD_TAP, 0, 900.0f, 1.0f},
                                       {AUDIO_VOICE_PART_BREAK, 0, 740.0f, 0.0f}};
    static const CueNote k_dull[] = {{AUDIO_VOICE_WARD_TAP, 0, 900.0f, 0.4f}};
    if (def_id == (int32_t)ENEMY_MIRROR) {
        PLAY(audio, at, k_mirror);
    } else {
        PLAY(audio, at, k_dull);
    }
}

static void cue_wall(AudioState *audio, int32_t what, uint64_t at)
{
    static const CueNote k_warn[] = {{AUDIO_VOICE_DEFLECT_BAMBOO, 0, 0.0f, WOOD_G4},
                                     {AUDIO_VOICE_DEFLECT_BAMBOO, 180, 0.0f, WOOD_G4}};
    static const CueNote k_rise[] = {{AUDIO_VOICE_SLAM_TAIKO, 0, 79.0f, 0.0f}};
    static const CueNote k_crumble[] = {{AUDIO_VOICE_PART_BREAK, 0, 740.0f, 0.0f},
                                        {AUDIO_VOICE_SLAM_TAIKO, 30, 79.0f, 0.0f}};
    if (what == WALL_EV_TELEGRAPH) {
        audio_voice_spawn_scaled(audio, k_warn[0].kind, at, k_warn[0].freq, k_warn[0].param, 1,
                                 true);
        play_notes(audio, at, &k_warn[1], 1);
    } else if (what == WALL_EV_RISE) {
        PLAY(audio, at, k_rise);
    } else if (what == WALL_EV_SINK) {
        audio_voice_spawn(audio, AUDIO_VOICE_REWARD_REROLL, at, 0, 0);
    } else if (what == WALL_EV_CRUMBLE) {
        PLAY(audio, at, k_crumble);
    }
}

bool audio_cue_event(AudioState *audio, const struct GameState *game, int32_t event_index,
                     uint64_t at_sample, AudioCueTick *tick)
{
    static const CueNote k_blast[] = {{AUDIO_VOICE_PART_BREAK, 0, 780.0f, 0.0f},
                                      {AUDIO_VOICE_SLAM_TAIKO, 0, 79.0f, 0.0f},
                                      {AUDIO_VOICE_IGNITE_FLAME, 12, 285.0f, 0.0f}};
    static const CueNote k_torii[] = {{AUDIO_VOICE_WARD_BELL, 0, 0.0f, BELL_D6},
                                      {AUDIO_VOICE_WARD_BELL, 14, 0.0f, BELL_G6},
                                      {AUDIO_VOICE_WARD_BELL, 30, 0.0f, BELL_A6}};
    static const CueNote k_spout[] = {{AUDIO_VOICE_ORB_DROP, 0, 490.0f, 0.75f},
                                      {AUDIO_VOICE_DEFLECT_BAMBOO, 70, 0.0f, 0.571f},
                                      {AUDIO_VOICE_WARD_TAP, 70, 900.0f, 0.3f},
                                      {AUDIO_VOICE_PURIFY, 130, 662.0f, 0.0f}};
    static const CueNote k_calm[] = {{AUDIO_VOICE_ORB_DROP, 0, 490.0f, 1.0f},
                                     {AUDIO_VOICE_ORB_DROP, 170, 490.0f, 1.335f}};
    static const CueNote k_omen[] = {{AUDIO_VOICE_BOSS_TAIKO, 0, 67.0f, 0.0f},
                                     {AUDIO_VOICE_WARD_TAP, 60, 900.0f, 0.8f}};
    const GameEvent *ev = &game->events[event_index];
    switch (ev->type) {
    case EV_DEFLECT:
        cue_deflect(audio, ev, at_sample, tick);
        return true;
    case EV_ENSO:
        cue_enso(audio, ev->value, at_sample);
        return true;
    case EV_BLAST:
        if (!tick->blast_played) {
            tick->blast_played = true;
            PLAY(audio, at_sample, k_blast);
        }
        return true;
    case EV_ENEMY_GUARD:
        if (!tick->guard_played) {
            tick->guard_played = true;
            cue_guard(audio, ev->value, at_sample);
        }
        return true;
    case EV_LAYER_POP: {
        static const float k_wood[3] = {WOOD_D5, WOOD_A4, WOOD_G4};
        const int32_t left = ev->value < 0 ? 0 : (ev->value > 2 ? 2 : ev->value);
        const CueNote notes[] = {{AUDIO_VOICE_DEFLECT_BAMBOO, 0, 0.0f, k_wood[left]},
                                 {AUDIO_VOICE_KILL_TAIKO, 0, 136.0f, 0.0f}};
        PLAY(audio, at_sample, notes);
        return true;
    }
    case EV_TREASURE:
        cue_treasure(audio, ev->value, at_sample);
        return true;
    case EV_TORII_BLESS:
        PLAY(audio, at_sample, k_torii);
        return true;
    case EV_SHISHIODOSHI:
        PLAY(audio, at_sample, k_spout);
        return true;
    case EV_PILLAR_TRINITY:
        cue_trinity(audio, ev->value, at_sample);
        return true;
    case EV_FORMATION:
        cue_formation(audio, ev->value, at_sample);
        return true;
    case EV_OMEN_PICK:
        if (ev->value == (int32_t)OMEN_CALM) {
            PLAY(audio, at_sample, k_calm);
        } else {
            PLAY(audio, at_sample, k_omen);
        }
        return true;
    case EV_OUGI:
        cue_ougi(audio, ev->value, at_sample);
        return true;
    case EV_WALL:
        cue_wall(audio, ev->value, at_sample);
        return true;
    case EV_REWARD_PICK:
        return cue_reward(audio, ev->flags, at_sample);
    default:
        return false;
    }
}
