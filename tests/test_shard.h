#ifndef INK_TEST_SHARD_H
#define INK_TEST_SHARD_H

#include "unity.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

/* CTest splits the slow suites with INK_TEST_SHARD="i/n" so they run side by side. Every test
 * belongs to exactly one shard; without the variable the binary runs them all. */
static bool ink_test_in_shard(void)
{
    static int next_index = 0;
    const int index = next_index++;
    const char *spec = getenv("INK_TEST_SHARD");
    if (spec == NULL || spec[0] == '\0') {
        return true;
    }
    int shard = 0;
    int count = 0;
    if (sscanf(spec, "%d/%d", &shard, &count) != 2 || count <= 0 || shard < 0 || shard >= count) {
        (void)fprintf(stderr, "invalid INK_TEST_SHARD '%s'\n", spec);
        exit(EXIT_FAILURE);
    }
    return index % count == shard;
}

#undef RUN_TEST
#define RUN_TEST(func)                                                                             \
    do {                                                                                           \
        if (ink_test_in_shard()) {                                                                 \
            UnityDefaultTestRun((func), #func, __LINE__);                                          \
        }                                                                                          \
    } while (0)

#endif
