/* SPDX-License-Identifier: BSD-2-Clause */
/* POSIX: plat_sock_disable_timeouts() leaves zero receive and send timeouts
 * (read back as struct timeval after setting one second first), and
 * plat_sock_reuse_addr() sets SO_REUSEADDR. */
#include "net_test_support.h"

int main(void) {
    socket_t sock = tcp_socket();
    struct timeval timeout = {1, 0};
    CHECK(setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0);
    CHECK(setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == 0);
    CHECK(plat_sock_disable_timeouts(sock) == 0);
    int options[] = {SO_RCVTIMEO, SO_SNDTIMEO};
    for (int i = 0; i < 2; i++) {
        socklen_t len = sizeof(timeout);
        CHECK(getsockopt(sock, SOL_SOCKET, options[i], &timeout, &len) == 0);
        CHECK(len == sizeof(timeout) && timeout.tv_sec == 0 && timeout.tv_usec == 0);
    }
    CHECK(plat_sock_reuse_addr(sock) == 0);
    int reuse = 0;
    socklen_t len = sizeof(reuse);
    CHECK(getsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, &len) == 0);
    CHECK(reuse != 0);
    CHECK(plat_sock_close(sock) == 0);
    return 0;
}
