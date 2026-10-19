/* SPDX-License-Identifier: BSD-2-Clause */
#include <string.h>

#include "stdio_test_support.h"

int main(void) {
    int fds[2], saved;
    char bytes[32] = {0};
    saved = test_dup(0);
    CHECK(saved >= 0 && test_pipe(fds) == 0);
    redirect_fd(fds[0], 0);
    CHECK(test_write(fds[1], "data", 4) == 4);
    CHECK(test_close(fds[1]) == 0);
    CHECK(plat_stdin_read(bytes, 2) == 2 && !memcmp(bytes, "da", 2));
    CHECK(plat_stdin_read(bytes, 2) == 2 && !memcmp(bytes, "ta", 2));
    CHECK(plat_stdin_read(bytes, sizeof(bytes)) == -1);
    redirect_fd(saved, 0);
    puts("standard input pipe EOF: passed");
    return 0;
}
