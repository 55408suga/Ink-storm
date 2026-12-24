#include "load_jobs.h"

/* raylib.h is kept out of this file: its names collide with windows.h. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#endif
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

enum { LOAD_WORKERS = 3 };

#ifdef _WIN32
typedef HANDLE LoadThread;
#else
typedef pthread_t LoadThread;
#endif

struct LoadJobs {
    LoadJobFn job;
    void *ctx;
    int32_t count;
    atomic_int next;
    int32_t thread_n;
    LoadThread threads[LOAD_WORKERS];
};

static void run_remaining(LoadJobs *jobs)
{
    for (;;) {
        const int index = atomic_fetch_add(&jobs->next, 1);
        if (index >= jobs->count) {
            return;
        }
        jobs->job(jobs->ctx, index);
    }
}

#ifdef _WIN32
static DWORD WINAPI worker_main(LPVOID arg)
{
    run_remaining(arg);
    return 0;
}

static bool start_worker(LoadThread *thread, LoadJobs *jobs)
{
    *thread = CreateThread(NULL, 0, worker_main, jobs, 0, NULL);
    return *thread != NULL;
}

static void join_worker(LoadThread thread)
{
    (void)WaitForSingleObject(thread, INFINITE);
    (void)CloseHandle(thread);
}
#else
static void *worker_main(void *arg)
{
    run_remaining(arg);
    return NULL;
}

static bool start_worker(LoadThread *thread, LoadJobs *jobs)
{
    return pthread_create(thread, NULL, worker_main, jobs) == 0;
}

static void join_worker(LoadThread thread) { (void)pthread_join(thread, NULL); }
#endif

LoadJobs *load_jobs_start(LoadJobFn job, void *ctx, int32_t count)
{
    LoadJobs *jobs = malloc(sizeof *jobs);
    if (jobs == NULL) {
        return NULL;
    }
    jobs->job = job;
    jobs->ctx = ctx;
    jobs->count = count;
    jobs->thread_n = 0;
    atomic_init(&jobs->next, 0);
    while (jobs->thread_n < LOAD_WORKERS && start_worker(&jobs->threads[jobs->thread_n], jobs)) {
        ++jobs->thread_n;
    }
    return jobs;
}

void load_jobs_finish(LoadJobs *jobs)
{
    if (jobs == NULL) {
        return;
    }
    run_remaining(jobs);
    for (int32_t i = 0; i < jobs->thread_n; ++i) {
        join_worker(jobs->threads[i]);
    }
    free(jobs);
}
