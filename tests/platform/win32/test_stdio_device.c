/* SPDX-License-Identifier: BSD-2-Clause */
#include "stdio_test_support.h"

int main(void) {
    char byte;
    int saved = _dup(0), null_device = _open("NUL", _O_RDONLY | _O_BINARY);
    CHECK(saved >= 0 && null_device >= 0);
    redirect_fd(null_device, 0);
    CHECK(plat_stdin_read(&byte, 1) == -1);
    redirect_fd(saved, 0);
    puts("NUL standard input: EOF");
    return 0;
}
