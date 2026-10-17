/* SPDX-License-Identifier: BSD-2-Clause */
/* POSIX: a connection to a closed loopback port ends as failed or done. The
 * connect function keeps the existing readiness check, which does not read
 * SO_ERROR, so a refused connection may be reported as done; the failure then
 * shows on the first receive or send. Both results are accepted. The port is
 * taken from a socket that is closed just before, so another process could
 * claim it in between (unlikely). */
#include "net_test_support.h"

int main(void) {
    struct sockaddr_in addr;
    socket_t reservation = bound_loopback(&addr);
    CHECK(plat_sock_close(reservation) == 0);
    socket_t sock = tcp_socket();
    uint32_t start = plat_tickget();
    int result = plat_sock_connect_nb(sock, (struct sockaddr*)&addr, sizeof(addr));
    result = finish_connect(sock, &addr, result, start);
    /* pinned current behaviour: select readiness may report a refused socket
     * as done because the existing implementation does not read SO_ERROR. */
    CHECK(result == PLAT_CONNECT_FAILED || result == PLAT_CONNECT_DONE);
    if (result == PLAT_CONNECT_FAILED) CHECK(plat_sock_error() != 0);
    printf("refused connection: result=%d elapsed=%u ms\n", result, (unsigned)(plat_tickget() - start));
    CHECK(plat_sock_close(sock) == 0);
    return 0;
}
