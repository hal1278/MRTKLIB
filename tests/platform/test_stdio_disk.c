/* SPDX-License-Identifier: BSD-2-Clause */
#include <string.h>

#include "stdio_test_support.h"

int main(void) {
    int saved = test_dup(0);
    char bytes[32] = {0};
    FILE* file = fopen("platform_stdin_disk.bin", "w+b");
    CHECK(saved >= 0 && file);
    CHECK(fwrite("disk", 1, 4, file) == 4 && fflush(file) == 0);
    rewind(file);
    CHECK(test_dup2(test_fileno(file), 0) >= 0);
    CHECK(plat_stdin_read(bytes, sizeof(bytes)) == 4 && !memcmp(bytes, "disk", 4));
    CHECK(plat_stdin_read(bytes, sizeof(bytes)) == -1);
    CHECK(fclose(file) == 0);
    redirect_fd(saved, 0);
    CHECK(remove("platform_stdin_disk.bin") == 0);
    puts("disk standard input: passed");
    return 0;
}
