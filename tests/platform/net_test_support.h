/* SPDX-License-Identifier: BSD-2-Clause */
/* Helpers for the socket contract tests. finish_connect() calls the connect
 * function again every 10 ms, as the stream code does once per server cycle,
 * and fails after 10 s: a loopback connection completes at once and Windows
 * reports a refused loopback connection after about 2 s (it retries the
 * connection first), so 10 s leaves a wide margin under load. The ctest
 * timeout of these tests (15 s) is above that bound. */
#ifndef MRTK_NET_TEST_SUPPORT_H
#define MRTK_NET_TEST_SUPPORT_H

#include <stdio.h>
#include <stdlib.h>

#include "plat_net.h"
#include "plat_time.h"

#define CHECK(expression)                                                                                         \
    do {                                                                                                          \
        if (!(expression)) {                                                                                      \
            fprintf(stderr, "%s:%d: %s (socket error=%d)\n", __FILE__, __LINE__, #expression, plat_sock_error()); \
            exit(1);                                                                                              \
        }                                                                                                         \
    } while (0)

static inline socket_t tcp_socket(void) {
    socket_t sock = plat_sock_open(AF_INET, SOCK_STREAM, 0);
    CHECK(sock != (socket_t)-1);
    return sock;
}

static inline socket_t bound_loopback(struct sockaddr_in* addr) {
    socket_t sock = tcp_socket();
    socklen_t len = sizeof(*addr);
    *addr = (struct sockaddr_in){0};
    addr->sin_family = AF_INET;
    addr->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(bind(sock, (struct sockaddr*)addr, sizeof(*addr)) == 0);
    CHECK(getsockname(sock, (struct sockaddr*)addr, &len) == 0);
    CHECK(addr->sin_port != 0);
    return sock;
}

static inline int finish_connect(socket_t sock, const struct sockaddr_in* addr, int result, uint32_t start) {
    while (result == PLAT_CONNECT_IN_PROGRESS) {
        CHECK((uint32_t)(plat_tickget() - start) < 10000);
        plat_sleepms(10);
        result = plat_sock_connect_nb(sock, (const struct sockaddr*)addr, sizeof(*addr));
    }
    return result;
}

#endif /* MRTK_NET_TEST_SUPPORT_H */
