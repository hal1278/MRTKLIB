/* SPDX-License-Identifier: BSD-2-Clause */
/* plat_tickget() contract: a millisecond tick that never goes backwards and
 * advances while the process sleeps. Differences are unsigned 32-bit, so the
 * wrap is handled; a step backwards shows as a difference above 2^31. Only
 * consecutive readings are compared: a clock that steps back and recovers
 * between two readings is not detected. */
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
