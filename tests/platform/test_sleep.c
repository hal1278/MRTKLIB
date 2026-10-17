/* SPDX-License-Identifier: BSD-2-Clause */
/* plat_sleepms() contract: a positive request sleeps about that long, zero or
 * a negative value returns at once. The lower bound allows for the Windows
 * timer resolution (about 15.6 ms by default). The upper bounds are checked on
 * the shortest of five attempts so that a descheduled process does not fail;
 * very heavy load can still exceed them, and an implementation that returns
 * at once would pass only if every attempt were delayed past the lower bound. */
#include <stdint.h>
#include <stdio.h>

#include "plat_time.h"

int main(void) {
    uint32_t minimum = UINT32_MAX;
    for (int attempt = 0; attempt < 5; attempt++) {
        uint32_t start = plat_tickget();
        plat_sleepms(50);
        uint32_t elapsed = plat_tickget() - start;
        /* Allow the Windows timer resolution of about 15.6 ms. */
        if (elapsed < 30) {
            fprintf(stderr, "50 ms sleep took %u ms\n", (unsigned)elapsed);
            return 1;
        }
        if (elapsed < minimum) {
            minimum = elapsed;
        }
    }
    if (minimum >= 1000) { /* Load tolerance. */
        fprintf(stderr, "shortest 50 ms sleep took %u ms\n", (unsigned)minimum);
        return 1;
    }
    const int immediate[] = {0, -10};
    for (unsigned i = 0; i < sizeof(immediate) / sizeof(immediate[0]); i++) {
        minimum = UINT32_MAX;
        for (int attempt = 0; attempt < 5; attempt++) {
            uint32_t start = plat_tickget();
            plat_sleepms(immediate[i]);
            uint32_t elapsed = plat_tickget() - start;
            if (elapsed < minimum) {
                minimum = elapsed;
            }
        }
        if (minimum >= 50) { /* Load tolerance. */
            fprintf(stderr, "shortest %d ms sleep took %u ms\n", immediate[i], (unsigned)minimum);
            return 1;
        }
    }
    return 0;
}
