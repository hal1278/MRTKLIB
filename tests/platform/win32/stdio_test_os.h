/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef MRTK_STDIO_TEST_OS_H
#define MRTK_STDIO_TEST_OS_H
#include <fcntl.h>
#include <io.h>

#include "test_support.h"

#define test_pipe(fds) _pipe(fds, 4096, _O_BINARY)
#define test_dup(fd) _dup(fd)
#define test_dup2(fd, target) _dup2(fd, target)
#define test_close(fd) _close(fd)
#define test_read(fd, buf, size) _read(fd, buf, size)
#define test_write(fd, buf, size) _write(fd, buf, size)
#define test_fileno(fp) _fileno(fp)
static inline void test_text_mode(void) {
    CHECK(_setmode(0, _O_TEXT) >= 0);
    CHECK(_setmode(1, _O_TEXT) >= 0);
}
#endif /* MRTK_STDIO_TEST_OS_H */
