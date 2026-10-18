/* SPDX-License-Identifier: BSD-2-Clause */
#include <string.h>

#include "stdio_test_support.h"

int main(void) {
    int fds[2], saved, output[2], saved_output;
    char bytes[32] = {0};
    const char input[] =
        "a\r\nb\x1a"
        "c\n";
    saved = test_dup(0);
    CHECK(saved >= 0 && test_pipe(fds) == 0);
    redirect_fd(fds[0], 0);
    saved_output = test_dup(1);
    CHECK(saved_output >= 0 && test_pipe(output) == 0);
    CHECK(fflush(stdout) == 0);
    redirect_fd(output[1], 1);
    test_text_mode();
    plat_stdio_binary();
    CHECK(test_write(fds[1], input, sizeof(input) - 1) == sizeof(input) - 1);
    CHECK(test_close(fds[1]) == 0);
    CHECK(fread(bytes, 1, sizeof(input) - 1, stdin) == sizeof(input) - 1);
    CHECK(!memcmp(bytes, input, sizeof(input) - 1));
    CHECK(fwrite("x\n", 1, 2, stdout) == 2 && fflush(stdout) == 0);
    redirect_fd(saved_output, 1);
    CHECK(test_read(output[0], bytes, sizeof(bytes)) == 2 && !memcmp(bytes, "x\n", 2));
    CHECK(test_close(output[0]) == 0);
    redirect_fd(saved, 0);
    puts("binary standard input and output: passed");
    return 0;
}
