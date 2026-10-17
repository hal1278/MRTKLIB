/* SPDX-License-Identifier: BSD-2-Clause */
/* A connection that both systems document to fail at once (an IPv6 address
 * for an IPv4 socket) returns failed with a nonzero error. */
#include "net_test_support.h"

int main(void) {
    socket_t sock = tcp_socket();
    struct sockaddr_in6 addr = {0};
    addr.sin6_family = AF_INET6;
    /* IPv6 addresses are invalid for an IPv4 socket: EAFNOSUPPORT / WSAEAFNOSUPPORT.
     * https://pubs.opengroup.org/onlinepubs/009695399/functions/connect.html
     * https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-connect */
    CHECK(plat_sock_connect_nb(sock, (struct sockaddr*)&addr, sizeof(addr)) == PLAT_CONNECT_FAILED);
    CHECK(plat_sock_error() != 0);
    CHECK(plat_sock_close(sock) == 0);
    return 0;
}
