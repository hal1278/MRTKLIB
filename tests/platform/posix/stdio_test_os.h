/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef MRTK_STDIO_TEST_OS_H
#define MRTK_STDIO_TEST_OS_H
#include <unistd.h>
#define test_pipe(fds) pipe(fds)
#define test_dup(fd) dup(fd)
#define test_dup2(fd, target) dup2(fd, target)
#define test_close(fd) close(fd)
#define test_read(fd, buf, size) read(fd, buf, size)
#define test_write(fd, buf, size) write(fd, buf, size)
#define test_fileno(fp) fileno(fp)
static inline void test_text_mode(void) {}
#endif /* MRTK_STDIO_TEST_OS_H */
