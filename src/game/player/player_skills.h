#ifndef INK_GAME_PLAYER_SKILLS_H
#define INK_GAME_PLAYER_SKILLS_H

#include "game.h"

#define PLAYER_STROKE_BASE_COST 0.10f
#define PLAYER_STROKE_DIST_COST 0.017f
#define PLAYER_INK_REGEN_SLOW 15.0f
#define PLAYER_INK_REGEN_FAST 26.0f
#define PLAYER_INK_REGEN_DELAY_S 0.32f
#define PLAYER_CYCLONE_BASE_COST 38.0f
#define PLAYER_CYCLONE_REGEN_PAUSE_S 0.45f
#define PLAYER_CYCLONE_BASE_CD_S 20.0f
#define PLAYER_CYCLONE_BASE_DURATION_S 0.72f
#define PLAYER_CYCLONE_QUILL_CD_S 16.0f
#define PLAYER_CYCLONE_PAIR_WINDOW_S 1.5f
#define PLAYER_CYCLONE_BASE_RAD_CELLS 15.5f
#define PLAYER_CYCLONE_SUSTAIN_RAD_CELLS 13.0f
#define PLAYER_CYCLONE_ORB_PULL_PX 220.0f
#define PLAYER_MAELSTROM_PULL_RAD_PX 140.0f
#define PLAYER_VORTEX_CLASH_RADIUS_PX 165.0f
#define PLAYER_VORTEX_CLASH_REFUND 24.0f
#define PLAYER_VORTEX_CLASH_CD_CAP_S 4.0f

typedef struct {
    float px, py;
    float x, y;
    float vx, vy;
    float rad;
    float fire_amt;
} EmberTrailSegment;

void player_skills_step(GameState *g, const BrushInput *valid_in);
GameVec2 player_skills_stroke_force(double mdx, double mdy, float force_scale, float max_vel);
void player_skills_emit_ember_trail(GameState *g, float *dist_acc, float interval,
                                    EmberTrailSegment seg);
void player_skills_refill_sandbox_ink(GameState *g);
float player_skills_surge_cost_mul(const GameState *g);
float player_skills_cyclone_cost(const GameState *g);
float player_skills_gale_cost(const GameState *g);
float player_skills_next_tick_cyclone_cost(const GameState *g);
float player_skills_next_tick_gale_cost(const GameState *g);
void player_skills_cast_free_gale(GameState *g, float origin_x, float origin_y, float dir_x,
                                  float dir_y);

#endif
