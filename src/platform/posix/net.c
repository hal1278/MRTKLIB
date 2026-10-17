/* SPDX-License-Identifier: BSD-2-Clause */
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#include "plat_net.h"

socket_t plat_sock_open(int domain, int type, int protocol) { return socket(domain, type, protocol); }

int plat_sock_close(socket_t sock) { return close(sock); }

int plat_sock_error(void) { return errno; }

int plat_sock_disable_timeouts(socket_t sock) {
    struct timeval tv = {0};
    if (setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv)) == -1 ||
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof(tv)) == -1) {
        return -1;
    }
    return 0;
}

int plat_sock_reuse_addr(socket_t sock) {
    int opt = 1;
    return setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
}

int plat_sock_connect_nb(socket_t sock, const struct sockaddr* addr, socklen_t len) {
    struct timeval tv = {0};
    fd_set rs, ws;
    int err, flag;

    flag = fcntl(sock, F_GETFL, 0);
    fcntl(sock, F_SETFL, flag | O_NONBLOCK);
    if (connect(sock, addr, len) == -1) {
        err = plat_sock_error();
        if (err != EISCONN && err != EINPROGRESS && err != EALREADY) {
            return -1;
        }
        FD_ZERO(&rs);
        FD_SET(sock, &rs);
        ws = rs;
        if (select(sock + 1, &rs, &ws, NULL, &tv) == 0) {
            return 0;
        }
    }
    return 1;
}
