/* SPDX-License-Identifier: BSD-2-Clause */
#include <stdint.h>
#include <stdio.h>

#include "plat_time.h"

int main(void) {
    uint32_t start = plat_tickget(), previous = start, current;
    do {
        plat_sleepms(1);
        current = plat_tickget();
        if ((uint32_t)(current - previous) > UINT32_C(0x80000000)) {
            fprintf(stderr, "tick moved backwards\n");
            return 1;
        }
        previous = current;
    } while ((uint32_t)(current - start) < 200);

    start = plat_tickget();
    if ((uint32_t)(start - previous) > UINT32_C(0x80000000)) {
        fprintf(stderr, "tick moved backwards\n");
        return 1;
    }
    plat_sleepms(100);
    uint32_t elapsed = plat_tickget() - start;
    if (elapsed == 0 || elapsed > UINT32_C(0x80000000)) {
        fprintf(stderr, "tick did not advance after sleep: %u ms\n", (unsigned)elapsed);
        return 1;
    }
    return 0;
}
