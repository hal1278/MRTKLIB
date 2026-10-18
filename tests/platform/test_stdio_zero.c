/* SPDX-License-Identifier: BSD-2-Clause */
#include "stdio_test_support.h"

int main(void) {
    int fds[2], saved;
    saved = test_dup(0);
    CHECK(saved >= 0 && test_pipe(fds) == 0);
    redirect_fd(fds[0], 0);
    CHECK(plat_stdin_read(NULL, 0) == 0);
    CHECK(plat_stdin_read(NULL, -1) == 0);
    CHECK(test_close(0) == 0);
    CHECK(plat_stdin_read(NULL, 0) == 0);
    CHECK(test_close(fds[1]) == 0);
    redirect_fd(saved, 0);
    puts("zero-length standard input read: passed");
    return 0;
}
