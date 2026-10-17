/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef MRTK_STDIO_TEST_SUPPORT_H
#define MRTK_STDIO_TEST_SUPPORT_H
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plat_stdio.h"
#include "plat_time.h"

#define CHECK(expression)                                                    \
    do {                                                                     \
        if (!(expression)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
            exit(1);                                                         \
        }                                                                    \
    } while (0)

#include "stdio_test_os.h"

static inline void redirect_fd(int fd, int destination) {
    if (fd != destination) {
        CHECK(test_dup2(fd, destination) >= 0);
        CHECK(test_close(fd) == 0);
    }
    clearerr(destination == 0 ? stdin : stdout);
}
#endif /* MRTK_STDIO_TEST_SUPPORT_H */
