/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef MRTK_STDIO_TEST_SUPPORT_H
#define MRTK_STDIO_TEST_SUPPORT_H
#include "plat_stdio.h"
#include "stdio_test_os.h"
#include "test_support.h"

static inline void redirect_fd(int fd, int destination) {
    if (fd != destination) {
        CHECK(test_dup2(fd, destination) >= 0);
        CHECK(test_close(fd) == 0);
    }
    clearerr(destination == 0 ? stdin : stdout);
}
#endif /* MRTK_STDIO_TEST_SUPPORT_H */
