/* SPDX-License-Identifier: BSD-2-Clause */
#include <windows.h>

#include "plat_time.h"

uint32_t plat_tickget(void) {
    LARGE_INTEGER counter, frequency;
    QueryPerformanceCounter(&counter);
    QueryPerformanceFrequency(&frequency);
    uint64_t q = (uint64_t)counter.QuadPart;
    uint64_t f = (uint64_t)frequency.QuadPart;
    return (uint32_t)(q / f * 1000 + q % f * 1000 / f);
}

void plat_sleepms(int ms) {
    if (ms > 0) {
        Sleep((DWORD)ms);
    }
}
