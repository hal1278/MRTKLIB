/* SPDX-License-Identifier: BSD-2-Clause */
/* Windows: a connection to a closed loopback port ends as failed with
 * WSAECONNREFUSED. Windows retries the connection for about 2 s before
 * reporting it; the test prints the elapsed time and whether the first two
 * calls were still in progress. The port is taken from a socket that is
 * closed just before, so another process could claim it in between
 * (unlikely). */
#include "net_test_support.h"

int main(void) {
    struct sockaddr_in addr;
    socket_t reservation = bound_loopback(&addr);
    CHECK(plat_sock_close(reservation) == 0);
    socket_t sock = tcp_socket();
    uint32_t start = plat_tickget();
    int result = plat_sock_connect_nb(sock, (struct sockaddr*)&addr, sizeof(addr));
    CHECK(result == PLAT_CONNECT_FAILED || result == PLAT_CONNECT_IN_PROGRESS);
    int pending = result == PLAT_CONNECT_IN_PROGRESS;
    int second_pending = 0;
    if (pending) {
        result = plat_sock_connect_nb(sock, (struct sockaddr*)&addr, sizeof(addr));
        second_pending = result == PLAT_CONNECT_IN_PROGRESS;
    }
    result = finish_connect(sock, &addr, result, start);
    CHECK(result == PLAT_CONNECT_FAILED);
    int error = plat_sock_error();
    printf("refused connection: first call pending=%d second call pending=%d error=%d elapsed=%u ms\n", pending,
           second_pending, error, (unsigned)(plat_tickget() - start));
    CHECK(error == WSAECONNREFUSED);
    CHECK(plat_sock_close(sock) == 0);
    return 0;
}
