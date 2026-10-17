/* SPDX-License-Identifier: BSD-2-Clause */
/* Windows: plat_sock_disable_timeouts() leaves zero receive and send timeouts
 * (read back as DWORD milliseconds after setting one second first), and
 * plat_sock_reuse_addr() leaves SO_REUSEADDR off, because on Windows that
 * option lets another process bind the same port. */
#include "net_test_support.h"

int main(void) {
    socket_t sock = tcp_socket();
    DWORD timeout = 1000;
    CHECK(setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout)) == 0);
    CHECK(setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char*)&timeout, sizeof(timeout)) == 0);
    CHECK(plat_sock_disable_timeouts(sock) == 0);
    int options[] = {SO_RCVTIMEO, SO_SNDTIMEO};
    for (int i = 0; i < 2; i++) {
        socklen_t len = sizeof(timeout);
        CHECK(getsockopt(sock, SOL_SOCKET, options[i], (char*)&timeout, &len) == 0);
        CHECK(len == sizeof(timeout) && timeout == 0);
    }
    DWORD reuse = 1;
    socklen_t len = sizeof(reuse);
    CHECK(getsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (char*)&reuse, &len) == 0);
    CHECK(reuse == 0);
    CHECK(plat_sock_reuse_addr(sock) == 0);
    CHECK(getsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (char*)&reuse, &len) == 0);
    CHECK(reuse == 0);
    CHECK(plat_sock_close(sock) == 0);
    return 0;
}
