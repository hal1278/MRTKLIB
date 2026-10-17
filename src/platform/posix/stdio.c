/* SPDX-License-Identifier: BSD-2-Clause */
#include <errno.h>
#include <sys/select.h>
#include <unistd.h>

#include "plat_stdio.h"

int plat_stdin_read(void* buff, int nmax) {
    struct timeval tv = {0};
    fd_set rs;
    int nr;

    if (nmax <= 0) {
        return 0;
    }
    FD_ZERO(&rs);
    FD_SET(0, &rs);
    nr = select(1, &rs, NULL, NULL, &tv);
    if (nr < 0) {
        return errno == EINTR ? 0 : -1;
    }
    if (!nr) {
        return 0;
    }
    if ((nr = (int)read(0, buff, nmax)) < 0) {
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? 0 : -1;
    }
    return nr > 0 ? nr : -1;
}

void plat_stdio_binary(void) {}
