/* SPDX-License-Identifier: BSD-2-Clause */
#include "stdio_test_support.h"

int main(void) {
    int saved = test_dup(0);
    char bytes[32];
    CHECK(saved >= 0 && test_close(0) == 0);
    CHECK(plat_stdin_read(bytes, sizeof(bytes)) == -1);
    redirect_fd(saved, 0);
    puts("invalid standard input: passed");
    return 0;
}
