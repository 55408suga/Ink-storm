#ifndef INK_APP_FRAME_CLOCK_H
#define INK_APP_FRAME_CLOCK_H

/* 描画 1 回ぶんの経過時間を固定 60 Hz のティック数へ変える */
typedef struct {
    double display_hz; /* 描画の目標周期 */
    double slip;       /* 描画周期の数へ丸めた余り（周期単位） */
    double lead;       /* 最新のティックが表示時刻より進んでいる量（ティック単位、[0, 1)） */
} FrameClock;

/* 描画の開始時刻を等間隔の格子に載せる */
typedef struct {
    double period_s;
    double due_s;
} FramePacer;

/* モニタの周波数から描画の目標周期を決める。60 Hz 前後はティックと同じ 60 にそろえる */
int frame_display_hz(int monitor_hz);

void frame_clock_init(FrameClock *c, int display_hz);
void frame_clock_reset(FrameClock *c); /* 余りだけを捨てる。display_hz は保つ */
int frame_clock_advance(FrameClock *c, double frame_dt);
/* 1 つ前のティックから最新のティックまでの補間係数 (0, 1]。60 Hz では常に 1 */
float frame_clock_alpha(const FrameClock *c);

void frame_pacer_init(FramePacer *p, int display_hz);
/* frame_start_s に始めた描画の次を格子どおりに始めるための SetTargetFPS の値 */
int frame_pacer_target_fps(FramePacer *p, double frame_start_s);

#endif
