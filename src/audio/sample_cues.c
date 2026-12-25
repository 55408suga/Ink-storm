#include "sample_cues.h"

#include "core.h"
#include "game.h"
#include "roguelike/waves.h"
#include "synth_voices.h"

#include <math.h>

#define MS(ms) ((uint64_t)(ms) * AUDIO_SAMPLE_RATE / 1000u)

bool audio_set_sample_bank(AudioState *audio, const int16_t *pcm, size_t frames)
{
    if (audio == NULL) {
        return false;
    }
    /* Queued offsets belong to this exact bank, even if the next one is also valid. */
    int kept = 0;
    for (int i = 0; i < audio->pending_count; ++i) {
        const AudioPendingVoice p =
            audio->pending[(audio->pending_head + i) % AUDIO_PENDING_VOICE_CAP];
        if (p.kind != AUDIO_VOICE_SAMPLE) {
            audio->pending[(audio->pending_head + kept++) % AUDIO_PENDING_VOICE_CAP] = p;
        }
    }
    audio->pending_count = kept;
    for (int i = 0; i < AUDIO_MAX_VOICES; ++i) {
        if (audio->voices[i].kind == AUDIO_VOICE_SAMPLE) {
            audio->voices[i].active = false;
        }
    }
    audio->cues = (AudioCueState){0};
    audio->bank_pcm = frames == AUDIO_BANK_FRAMES ? pcm : NULL;
    return audio->bank_pcm != NULL;
}

static void play(AudioState *a, AudioSampleId id, uint64_t at, unsigned gap_ms)
{
    if (at >= a->cues.next[id]) {
        audio_sample_spawn(a, id, at, 1, 1);
        a->cues.next[id] = at + MS(gap_ms);
    }
}

static void pitched(AudioState *a, uint64_t at, AudioSampleId low, int note)
{
    /* Low and high recordings are a fifth apart, so neither needs a stretch over five semitones. */
    static const float yo[] = {1, 1.122462f, 1.334840f, 1.498307f, 1.681793f, 2};
    static const float in[] = {1, 1.059463f, 1.334840f, 1.498307f, 1.587401f, 2};
    const float ratio = (a->bgm == BGM_BOSS ? in : yo)[note];
    if (note < 2) {
        audio_sample_spawn(a, low, at, ratio, 1);
    } else {
        audio_sample_spawn(a, (AudioSampleId)(low + 1), at, ratio / 1.498307f, 1);
    }
}

static void cue_kill(AudioState *a, uint64_t at, int32_t chain)
{
    if (at < a->cues.next_kill) {
        return;
    }
    a->cues.next_kill = at + MS(47);
    audio_sample_spawn(a, SFX_KILL, at, 1, chain >= 2 ? .77f : 1);
    if (chain < 2) {
        return;
    }
    static const uint8_t phrase[20] = {5, 0, 1, 2, 3, 5, 1, 2, 3, 4, 5, 2, 1, 2, 3, 5, 3, 4, 2, 3};
    pitched(a, at, (chain / 10) % 2 == 0 ? SFX_KOTO_LOW : SFX_SHAMISEN_LOW, phrase[chain % 20]);
    if (chain % 5 == 0) {
        audio_sample_spawn(a, SFX_HARMONIC, at, 1, .28f);
    }
}

static void orb(AudioState *a, uint64_t at)
{
    static const uint8_t steps[] = {0, 1, 2, 3, 5, 2, 3, 4, 5, 3};
    if (at < a->cues.next_orb) {
        return;
    }
    a->cues.next_orb = at + MS(42);
    a->orb_step = at < a->orb_until_sample ? (uint8_t)((a->orb_step + 1u) % sizeof steps) : 0;
    a->orb_until_sample = at + MS(900);
    pitched(a, at, SFX_ORB_LOW, steps[a->orb_step]);
}

static void blast(AudioState *a, uint64_t at)
{
    AudioCueState *c = &a->cues;
    /* Coincident pots get a short roll, never a backlog of late explosions. */
    if (c->next_blast > at + MS(151)) {
        return;
    }
    const uint64_t onset = c->next_blast > at ? c->next_blast : at;
    const bool rolling = at < c->next_blast + MS(260) && c->next_blast != 0;
    audio_sample_spawn(a, (AudioSampleId)(SFX_BLAST_1 + c->blast), onset, 1, rolling ? .74f : 1);
    c->next_blast = onset + MS(rolling ? 58 : 91);
    c->blast = (uint8_t)((c->blast + 1u) % 3u);
}

bool audio_sample_event(AudioState *a, const GameEvent *ev, int32_t chain, uint64_t at)
{
    static const AudioSampleId arts[OUGI_COUNT] = {
        [OUGI_PHOENIX_DANCE] = SFX_PHOENIX,   [OUGI_SCORCHED_EARTH] = SFX_SCORCHED,
        [OUGI_RAIJIN_CALL] = SFX_RAIJIN,      [OUGI_STORM_EYE] = SFX_STORM_EYE,
        [OUGI_TENGU_HAIL] = SFX_HAIL,         [OUGI_WALKING_TYPHOON] = SFX_TYPHOON,
        [OUGI_SELFLESS_STATE] = SFX_SELFLESS, [OUGI_INK_DRAGON] = SFX_DRAGON};
    static const AudioSampleId formations[FORMATION_COUNT] = {
        [FORMATION_ARROW_WALL] = SFX_FORMATION_ARROWS,
        [FORMATION_PINCER] = SFX_FORMATION_PINCER,
        [FORMATION_SPIRIT_RIVER] = SFX_FORMATION_RIVER,
        [FORMATION_DARUMA_MARCH] = SFX_FORMATION_MARCH,
        [FORMATION_CHARGE] = SFX_FORMATION_CHARGE,
        [FORMATION_ELEMENT_RING] = SFX_FORMATION_RING};
    const int32_t v = ev->value;
    switch (ev->type) {
    case EV_KILL:
        cue_kill(a, at, chain);
        break;
    case EV_ORB_PICKUP:
        orb(a, at);
        break;
    case EV_DEFLECT:
        if ((ev->flags & EVF_DEFLECT_JUST) != 0u) {
            if (at >= a->cues.next[SFX_JUST_D]) {
                a->just_step = at < a->just_until_sample ? (uint8_t)((a->just_step + 1u) % 4u) : 0;
                a->just_until_sample = at + MS(1500);
                audio_sample_spawn(a, (AudioSampleId)(SFX_JUST_D + a->just_step), at, 1, 1);
                a->cues.next[SFX_JUST_D] = at + MS(1);
            }
        } else {
            play(a, SFX_DEFLECT, at, 32);
        }
        break;
    case EV_SLAM:
        play(a, SFX_SLAM, at, 78);
        break;
    case EV_IGNITE:
        play(a, SFX_IGNITE, at, 105);
        break;
    case EV_ENSO:
        play(a, v >= 6 ? SFX_ENSO_GRAND : v >= 3 ? SFX_ENSO_BIG : SFX_ENSO, at, 100);
        break;
    case EV_BLAST:
        blast(a, at);
        break;
    case EV_ENEMY_GUARD:
        if (v != ENEMY_MIRROR && v != ENEMY_NURIKABE) {
            return false;
        }
        play(a, v == ENEMY_MIRROR ? SFX_MIRROR : SFX_WALL_GUARD, at, 135);
        break;
    case EV_WALL:
        if (v >= WALL_EV_TELEGRAPH && v <= WALL_EV_CRUMBLE) {
            play(a, (AudioSampleId)(SFX_WALL_WARN + v), at, 100);
        }
        break;
    case EV_LAYER_POP:
        play(a, v <= 0 ? SFX_DARUMA_D : v == 1 ? SFX_DARUMA_A : SFX_DARUMA_G, at, 42);
        break;
    case EV_TREASURE:
        if (v >= TREASURE_EV_APPEAR && v <= TREASURE_EV_ESCAPED) {
            play(a, (AudioSampleId)(SFX_TANUKI + v), at, 250);
        }
        break;
    case EV_TORII_BLESS:
        play(a, SFX_TORII, at, 168);
        break;
    case EV_SHISHIODOSHI:
        play(a, SFX_SHISHIODOSHI, at, 86);
        break;
    case EV_PILLAR_TRINITY:
        play(a, v == GIMMICK_ELEM_FIRE ? SFX_TRINITY_FIRE : SFX_TRINITY_STORM, at, 250);
        break;
    case EV_FORMATION:
        if (v > FORMATION_NONE && v < FORMATION_COUNT) {
            play(a, formations[v], at, 300);
        }
        break;
    case EV_OMEN_PICK:
        play(a, v == OMEN_CALM ? SFX_CALM : SFX_TRIAL, at, 200);
        break;
    case EV_OUGI:
        if (v >= 0 && v < OUGI_COUNT) {
            const bool frequent =
                v == OUGI_PHOENIX_DANCE || v == OUGI_SCORCHED_EARTH || v == OUGI_TENGU_HAIL;
            play(a, arts[v], at, frequent ? 236 : 610);
        }
        break;
    case EV_REWARD_PICK:
        if ((ev->flags & EVF_REWARD_OUGI) != 0u) {
            play(a, SFX_OUGI_CARD, at, 200);
        } else if ((ev->flags & EVF_REWARD_GOLD) != 0u) {
            play(a, SFX_GOLD, at, 150);
        } else {
            return false;
        }
        break;
    default:
        return false;
    }
    return true;
}

void audio_cue_snapshot(AudioTickState *st, const GameState *game)
{
    if (game->phase != RUN_PHASE_PLAYING) {
        return;
    }
    st->chain = game->run.chain;
    FormationSlot first;
    st->formation = waves_formation_slot(game, 0, &first);
    st->low_hp = game->shrine_count > 0 && game->shrines[0].hp > 0 && game->shrines[0].hp <= 2;
    for (uint32_t i = 0; i < game->ecs.high_water; ++i) {
        const EntityId id = ecs_entity_at(&game->ecs, i);
        const EnemyComp *en = game_enemy(game, id);
        if (en == NULL || (en->def_id != ENEMY_HOROKU && en->def_id != ENEMY_HITODAMA)) {
            continue;
        }
        const TransformComp *tr = game_transform(game, id);
        if (tr == NULL || tr->dissolving) {
            continue;
        }
        if (en->def_id == ENEMY_HITODAMA) {
            st->spirits = true;
        } else if (en->windup > st->fuse) {
            st->fuse = fminf(1, en->windup);
        }
    }
}

void audio_cue_tick(AudioState *a, const AudioTickState *st)
{
    AudioCueState *c = &a->cues;
    const uint64_t now = a->samples_rendered;
    if (st->lobby || a->paused) {
        return;
    }
    if (st->warning || (st->fuse > 0 && c->next_fuse == 0)) {
        c->warning_until = now + MS(300);
    }
    c->low_hp = st->low_hp;
    /* The chain can outlive the entire breather after a formation. Fade from its
     * last member until the next kill, without consulting the private wave clock. */
    if (c->formation && !st->formation) {
        c->resting_chain = st->chain;
    } else if (st->formation || c->resting_chain != st->chain) {
        c->resting_chain = 0;
    }
    c->formation = st->formation;
    const int chain = c->resting_chain > 0 ? 0 : st->chain;
    c->drum = chain >= 8 ? 1 : fmaxf(0, c->drum - 1.0f / 120);
    c->kane = chain >= 16 ? 1 : fmaxf(0, c->kane - 1.0f / 120);
    if (st->low_hp && now >= c->next_heartbeat) {
        if (a->bank_pcm != NULL) {
            audio_sample_spawn(a, SFX_HEARTBEAT, now, 1, 1);
        } else {
            audio_voice_spawn_scaled(a, AUDIO_VOICE_SLAM_TAIKO, now, 79, 0, .22f, false);
            audio_voice_spawn_scaled(a, AUDIO_VOICE_KILL_TAIKO, now + MS(184), 136, 0, .15f, false);
        }
        c->next_heartbeat = now + MS(1200);
    }
    if (!st->low_hp) {
        c->next_heartbeat = 0;
    }
    if (st->spirits && now >= c->next_spirits) {
        if (a->bank_pcm != NULL) {
            audio_sample_spawn(a, SFX_SPIRITS, now, 1, 1);
        } else {
            audio_voice_spawn_scaled(a, AUDIO_VOICE_WIND_HOWL, now, 218, 0, .09f, false);
        }
        c->next_spirits = now + MS(980);
    }
    if (st->fuse <= 0) {
        c->next_fuse = 0;
    } else if (now >= c->next_fuse) {
        const float rate = .86f + .36f * st->fuse;
        if (a->bank_pcm != NULL) {
            audio_sample_spawn(a, SFX_FUSE, now, rate, .71f);
        } else {
            audio_voice_spawn_scaled(a, AUDIO_VOICE_IGNITE_FLAME, now, 285, 0, .14f, true);
        }
        c->next_fuse = now + MS(177 - 137 * st->fuse + 25 * ink_rng_f01(&a->ambience_rng));
    }
}

float audio_music_gain(const AudioState *a)
{
    if (a == NULL) {
        return 1.0f;
    }
    const bool warning = a->samples_rendered < a->cues.warning_until;
    return (warning ? .7079458f : 1) * (a->cues.low_hp ? .7943282f : 1);
}

void audio_set_bgm_position(AudioState *a, BgmTrack track, float seconds)
{
    if (a == NULL) {
        return;
    }
    AudioCueState *c = &a->cues;
    const bool pending = c->beat_track == track;
    c->beat_track = BGM_NONE;
    if (a->paused || (track != BGM_BATTLE && track != BGM_BOSS) || !isfinite(seconds) ||
        seconds < 0 || seconds > 16) {
        return;
    }
    const int period = track == BGM_BOSS ? 19600 : 22050;
    const int frame = (int)(seconds * AUDIO_SAMPLE_RATE + .5f);
    const int until = (period + period / 2 - frame % period) % period;
    /* The device cursor is refreshed each pump. Never free-run on a stale position. */
    if (pending && until > period - (int)MS(30)) {
        /* The music cursor just crossed an offbeat before the SE callback could render it. */
        c->beat_track = track;
        c->beat_at = a->samples_rendered;
    } else if (until <= (int)MS(100)) {
        c->beat_track = track;
        c->beat_at = a->samples_rendered + (uint64_t)until;
    }
}

void audio_cue_beat(AudioState *a)
{
    AudioCueState *c = &a->cues;
    const uint64_t now = a->samples_rendered;
    if (c->beat_track == BGM_NONE || c->beat_at > now) {
        return;
    }
    const BgmTrack track = c->beat_track;
    c->beat_track = BGM_NONE;
    if (track != a->active_bgm || a->paused || now < c->beat_after || c->drum <= .001f) {
        return;
    }
    c->beat_after = now + MS(260);
    if (a->bank_pcm != NULL) {
        audio_sample_spawn(a, SFX_OFFBEAT, now, 1, c->drum);
        if (c->kane > .001f) {
            audio_sample_spawn(a, SFX_PULSE_KANE, now, 1, c->kane);
        }
    } else {
        audio_voice_spawn_scaled(a, AUDIO_VOICE_KILL_TAIKO, now, 136, 0, c->drum * .08f, false);
        if (c->kane > .001f) {
            audio_voice_spawn_scaled(a, AUDIO_VOICE_WARD_BELL, now, 660, 1.333f, c->kane * .08f,
                                     false);
        }
    }
}
