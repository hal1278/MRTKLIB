/* SPDX-License-Identifier: BSD-2-Clause */
#include <stdint.h>
#include <stdio.h>

#include "plat_time.h"

int main(void) {
    uint32_t start = plat_tickget(), previous = start, current;
    do {
        current = plat_tickget();
        if ((uint32_t)(current - previous) >= 1000) {
            fprintf(stderr, "tick moved backwards or jumped by at least 1000 ms\n");
            return 1;
        }
        previous = current;
    } while ((uint32_t)(current - start) < 200);

    start = plat_tickget();
    plat_sleepms(100);
    uint32_t elapsed = plat_tickget() - start;
    if (elapsed == 0 || elapsed >= 1000) {
        fprintf(stderr, "tick did not advance within bounds after sleep: %u ms\n", (unsigned)elapsed);
        return 1;
    }
    return 0;
}
