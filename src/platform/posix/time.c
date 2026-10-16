/* SPDX-License-Identifier: BSD-2-Clause */
#include <stddef.h>
#include <sys/time.h>
#include <time.h>

#include "plat_time.h"

uint32_t plat_tickget(void) {
    struct timespec tp = {0};
    struct timeval tv = {0};

#ifdef CLOCK_MONOTONIC_RAW
    /* linux kernel > 2.6.28 */
    if (!clock_gettime(CLOCK_MONOTONIC_RAW, &tp)) {
        return tp.tv_sec * 1000u + tp.tv_nsec / 1000000u;
    } else {
        gettimeofday(&tv, NULL);
        return tv.tv_sec * 1000u + tv.tv_usec / 1000u;
    }
#else
    gettimeofday(&tv, NULL);
    return tv.tv_sec * 1000u + tv.tv_usec / 1000u;
#endif
}

void plat_sleepms(int ms) {
    struct timespec ts;
    if (ms <= 0) {
        return;
    }
    ts.tv_sec = (time_t)(ms / 1000);
    ts.tv_nsec = (long)(ms % 1000 * 1000000);
    nanosleep(&ts, NULL);
}
