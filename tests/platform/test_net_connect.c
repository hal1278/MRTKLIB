/* SPDX-License-Identifier: BSD-2-Clause */
/* plat_sock_connect_nb() contract for a reachable peer: the first call
 * returns done or in progress, calling again after completion still returns
 * done, and the socket is non-blocking afterwards (a receive with no data
 * returns -1 at once; a blocking receive would hit the ctest timeout). */
#include "net_test_support.h"

int main(void) {
    struct sockaddr_in addr;
    socket_t listener = bound_loopback(&addr), sock = tcp_socket();
    CHECK(listen(listener, 5) == 0);
    uint32_t start = plat_tickget();
    int result = plat_sock_connect_nb(sock, (struct sockaddr*)&addr, sizeof(addr));
    CHECK(result == PLAT_CONNECT_DONE || result == PLAT_CONNECT_IN_PROGRESS);
    /* Call again even if the first call already completed. */
    result = plat_sock_connect_nb(sock, (struct sockaddr*)&addr, sizeof(addr));
    CHECK(finish_connect(sock, &addr, result, start) == PLAT_CONNECT_DONE);
    socket_t peer = accept(listener, NULL, NULL);
    CHECK(peer != (socket_t)-1);
    char byte;
    /* The ctest timeout guards against a blocking receive with no data. */
    CHECK(recv(sock, &byte, 1, 0) == -1);
    CHECK(plat_sock_error() != 0);
    CHECK(plat_sock_close(peer) == 0);
    CHECK(plat_sock_close(sock) == 0);
    CHECK(plat_sock_close(listener) == 0);
    return 0;
}
