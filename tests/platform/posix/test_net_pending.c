/* SPDX-License-Identifier: BSD-2-Clause */
/* POSIX: a connection can stay in progress over two calls. Loopback has no
 * slow peer, so the test fills the accept queue of a listener (backlog 1,
 * never accepted); Linux then drops further connection requests instead of
 * refusing them (macOS is expected to do the same; this is not tested). Up
 * to 64 clients are tried, 10 ms apart. Linux refuses instead when
 * tcp_abort_on_overflow is set, so the test is skipped there. */
#include "net_test_support.h"

int main(void) {
    /* Linux can reset overflowed connections instead of dropping their SYNs. */
    FILE* setting = fopen("/proc/sys/net/ipv4/tcp_abort_on_overflow", "r");
    if (setting) {
        int abort_on_overflow;
        CHECK(fscanf(setting, "%d", &abort_on_overflow) == 1);
        CHECK(fclose(setting) == 0);
        if (abort_on_overflow) {
            puts("SKIP pending connection: tcp_abort_on_overflow is enabled");
            return 77;
        }
    }
    struct sockaddr_in addr;
    socket_t listener = bound_loopback(&addr), clients[64];
    int count = 0, found = 0;
    CHECK(listen(listener, 1) == 0);
    /* Retain completed clients without accepting them to fill the queue. */
    while (count < 64 && !found) {
        socket_t sock = clients[count++] = tcp_socket();
        int result = plat_sock_connect_nb(sock, (struct sockaddr*)&addr, sizeof(addr));
        CHECK(result == PLAT_CONNECT_DONE || result == PLAT_CONNECT_IN_PROGRESS);
        plat_sleepms(10);
        if (result == PLAT_CONNECT_IN_PROGRESS) {
            result = plat_sock_connect_nb(sock, (struct sockaddr*)&addr, sizeof(addr));
            CHECK(result == PLAT_CONNECT_DONE || result == PLAT_CONNECT_IN_PROGRESS);
            found = result == PLAT_CONNECT_IN_PROGRESS;
        }
    }
    CHECK(found);
    for (int i = 0; i < count; i++) CHECK(plat_sock_close(clients[i]) == 0);
    CHECK(plat_sock_close(listener) == 0);
    return 0;
}
