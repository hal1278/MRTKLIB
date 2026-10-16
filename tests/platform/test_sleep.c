/* SPDX-License-Identifier: BSD-2-Clause */
#include <stdint.h>
#include <stdio.h>

#include "plat_time.h"

int main(void) {
    uint32_t start = plat_tickget();
    plat_sleepms(50);
    uint32_t elapsed = plat_tickget() - start;
    if (elapsed < 30 || elapsed >= 1000) {
        fprintf(stderr, "50 ms sleep took %u ms\n", (unsigned)elapsed);
        return 1;
    }
    const int immediate[] = {0, -10};
    for (unsigned i = 0; i < sizeof(immediate) / sizeof(immediate[0]); i++) {
        start = plat_tickget();
        plat_sleepms(immediate[i]);
        elapsed = plat_tickget() - start;
        if (elapsed >= 50) {
            fprintf(stderr, "%d ms sleep took %u ms\n", immediate[i], (unsigned)elapsed);
            return 1;
        }
    }
    return 0;
}
