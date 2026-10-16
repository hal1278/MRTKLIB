/* SPDX-License-Identifier: BSD-2-Clause */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plat_compat.h"

int main(void) {
    /* POSIX putenv retains this storage; keep it alive until process exit. */
    static char variable[] = "MRTK_PLATFORM_TEST_ENV=present";
    const char* name = "MRTK_PLATFORM_TEST_ENV";
    if (putenv(variable) != 0 || !getenv(name) || strcmp(getenv(name), "present") != 0) {
        fprintf(stderr, "could not set test environment variable\n");
        return 1;
    }
    if (plat_unsetenv(name) != 0 || getenv(name) != NULL) {
        fprintf(stderr, "environment variable was not removed\n");
        return 1;
    }
    if (plat_unsetenv(name) != 0) {
        fprintf(stderr, "removing absent environment variable failed\n");
        return 1;
    }
    return 0;
}
