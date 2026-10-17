/* SPDX-License-Identifier: BSD-2-Clause */
#include "stdio_test_support.h"

int main(int argc, char** argv) {
    int fds[2], saved, output[2], saved_output;
    char bytes[32] = {0};
    uint32_t start;
    CHECK(argc == 2);
    saved = test_dup(0);
    CHECK(saved >= 0);
    CHECK(test_pipe(fds) == 0);
    redirect_fd(fds[0], 0);
    if (!strcmp(argv[1], "pipe")) {
        CHECK(test_write(fds[1], "pipe data", 9) == 9);
        CHECK(plat_stdin_read(bytes, sizeof(bytes)) == 9);
        CHECK(!memcmp(bytes, "pipe data", 9));
    } else if (!strcmp(argv[1], "empty")) {
        start = plat_tickget();
        for (int i = 0; i < 10; i++) CHECK(plat_stdin_read(bytes, sizeof(bytes)) == 0);
        CHECK((uint32_t)(plat_tickget() - start) < 1000);
    } else if (!strcmp(argv[1], "eof")) {
        CHECK(test_write(fds[1], "data", 4) == 4);
        CHECK(test_close(fds[1]) == 0);
        fds[1] = -1;
        CHECK(plat_stdin_read(bytes, 2) == 2 && !memcmp(bytes, "da", 2));
        CHECK(plat_stdin_read(bytes, 2) == 2 && !memcmp(bytes, "ta", 2));
        CHECK(plat_stdin_read(bytes, sizeof(bytes)) == -1);
    } else if (!strcmp(argv[1], "invalid")) {
        CHECK(test_close(0) == 0);
        CHECK(plat_stdin_read(bytes, sizeof(bytes)) == -1);
    } else if (!strcmp(argv[1], "zero")) {
        CHECK(plat_stdin_read(NULL, 0) == 0);
        CHECK(plat_stdin_read(NULL, -1) == 0);
        CHECK(test_close(0) == 0);
        CHECK(plat_stdin_read(NULL, 0) == 0);
    } else if (!strcmp(argv[1], "binary")) {
        const char input[] =
            "a\r\nb\x1a"
            "c\n";
        saved_output = test_dup(1);
        CHECK(saved_output >= 0 && test_pipe(output) == 0);
        CHECK(fflush(stdout) == 0);
        redirect_fd(output[1], 1);
        test_text_mode();
        plat_stdio_binary();
        CHECK(test_write(fds[1], input, sizeof(input) - 1) == sizeof(input) - 1);
        CHECK(test_close(fds[1]) == 0);
        fds[1] = -1;
        CHECK(fread(bytes, 1, sizeof(input) - 1, stdin) == sizeof(input) - 1);
        CHECK(!memcmp(bytes, input, sizeof(input) - 1));
        CHECK(fwrite("x\n", 1, 2, stdout) == 2 && fflush(stdout) == 0);
        redirect_fd(saved_output, 1);
        CHECK(test_read(output[0], bytes, sizeof(bytes)) == 2 && !memcmp(bytes, "x\n", 2));
        CHECK(test_close(output[0]) == 0);
    } else if (!strcmp(argv[1], "disk")) {
        FILE* file = fopen("platform_stdin_disk.bin", "w+b");
        CHECK(file && fwrite("disk", 1, 4, file) == 4 && fflush(file) == 0);
        rewind(file);
        CHECK(test_dup2(test_fileno(file), 0) >= 0);
        CHECK(plat_stdin_read(bytes, sizeof(bytes)) == 4 && !memcmp(bytes, "disk", 4));
        CHECK(plat_stdin_read(bytes, sizeof(bytes)) == -1);
        CHECK(fclose(file) == 0);
    } else {
        CHECK(0);
    }
    if (fds[1] >= 0) CHECK(test_close(fds[1]) == 0);
    redirect_fd(saved, 0);
    if (!strcmp(argv[1], "disk")) CHECK(remove("platform_stdin_disk.bin") == 0);
    printf("standard input %s: passed\n", argv[1]);
    return 0;
}
