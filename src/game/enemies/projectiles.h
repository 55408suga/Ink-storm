#ifndef INK_GAME_PROJECTILES_H
#define INK_GAME_PROJECTILES_H

#include "game.h"

#define JUST_SHOT_DMG_MUL 2.0f
#define JUST_SHOT_SPEED_MUL 1.35f
#define JUST_INK_REWARD 6.0f
#define JUST_CHAIN_GRACE_S 0.6f
#define BLESSED_SHOT_DMG_MUL 1.6f
/* Bosses take half of every bonus and at most this much per hit, before marks and breaks. */
#define RETURNED_SHOT_BOSS_BONUS_SHARE 0.5f
#define RETURNED_SHOT_BOSS_CAP 60.0f

typedef enum {
    DEFLECT_BY_PLAYER = 0, /* a stroke or an aimed Gale: may become a 見切り */
    DEFLECT_BY_FIELD,      /* leftover ink, a Cyclone, or a relic's free Gale */
    DEFLECT_BY_ENSO
} DeflectSource;

EntityId projectiles_spawn(GameState *g, ProjKind kind, float x, float y, float vx, float vy);
EntityId projectiles_spawn_dir(GameState *g, ProjKind kind, float x, float y, float dx, float dy,
                               float speed);
/* Turns a hostile shot friendly along its current velocity: flags, stats, rewards and EV_DEFLECT.
 * Does nothing for a shot that is already deflected. */
void projectiles_mark_deflected(GameState *g, EntityId id, DeflectSource source);
/* Pays the 見切り reward once when a light rusher is knocked back inside the ring. */
void projectiles_try_rusher_parry(GameState *g, EntityId id);
int32_t projectiles_returned_damage(const ProjComp *proj, EnemyDefId target);
void projectiles_step(GameState *g);

#endif
