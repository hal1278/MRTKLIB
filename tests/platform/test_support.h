/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef MRTK_PLATFORM_TEST_SUPPORT_H
#define MRTK_PLATFORM_TEST_SUPPORT_H

#include <stdio.h>
#include <stdlib.h>

#define CHECK(expression)                                                    \
    do {                                                                     \
        if (!(expression)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
            exit(1);                                                         \
        }                                                                    \
    } while (0)

#endif /* MRTK_PLATFORM_TEST_SUPPORT_H */
