/* SPDX-License-Identifier: BSD-2-Clause */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "plat_compat.h"

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "expected a temporary directory path\n");
        return 1;
    }
    size_t size = strlen(argv[1]) + sizeof("/missing/child");
    char* missing = malloc(size);
    if (!missing) {
        perror("allocate path");
        return 1;
    }
    snprintf(missing, size, "%s/missing/child", argv[1]);
    rmdir(missing);
    rmdir(argv[1]);
    if (plat_mkdir(argv[1]) != 0) {
        perror("create test directory");
        free(missing);
        return 1;
    }
    int failed = 0;
    errno = 0;
    if (plat_mkdir(argv[1]) != -1 || errno != EEXIST) {
        fprintf(stderr, "existing directory did not fail with EEXIST\n");
        failed = 1;
    }
    if (plat_mkdir(missing) != -1) {
        fprintf(stderr, "directory under missing parent did not fail\n");
        failed = 1;
        rmdir(missing);
    }
    if (rmdir(argv[1]) != 0) {
        perror("remove test directory");
        failed = 1;
    }
    free(missing);
    return failed;
}
