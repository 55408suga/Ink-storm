#ifndef INK_LOAD_JOBS_H
#define INK_LOAD_JOBS_H

#include <stdint.h>

/* 起動時の読み込みを別スレッドで進める。job(ctx, index) は互いに独立で、GL を呼ばないこと */
typedef void (*LoadJobFn)(void *ctx, int32_t index);
typedef struct LoadJobs LoadJobs;

/* 失敗時は NULL。その場合は呼び出し側が直列に実行する */
LoadJobs *load_jobs_start(LoadJobFn job, void *ctx, int32_t count);
/* 残りの仕事を呼び出しスレッドでも進め、すべて終わるまで待ってから解放する */
void load_jobs_finish(LoadJobs *jobs);

#endif
