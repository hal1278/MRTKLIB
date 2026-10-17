/* SPDX-License-Identifier: BSD-2-Clause */
/* plat_sock_open() works as the first socket call of a process, with no
 * other initialization (on Windows it initializes Winsock itself). */
#include "net_test_support.h"

int main(void) {
    /* The first socket call must work without external initialization. */
    socket_t tcp = tcp_socket();
    socket_t udp = plat_sock_open(AF_INET, SOCK_DGRAM, 0);
    CHECK(udp != (socket_t)-1);
    CHECK(plat_sock_close(tcp) == 0);
    CHECK(plat_sock_close(udp) == 0);
    return 0;
}
