/* SPDX-License-Identifier: BSD-2-Clause */
#include "plat_net.h"

static INIT_ONCE winsock_once = INIT_ONCE_STATIC_INIT;
static _Thread_local int initialization_error;

static BOOL CALLBACK start_winsock(PINIT_ONCE once, PVOID parameter, PVOID* context) {
    WSADATA data;
    int* error = parameter;
    (void)once;
    (void)context;
    /* WSAStartup returns its error directly, without setting the last error:
     * https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-wsastartup */
    *error = WSAStartup(MAKEWORD(2, 2), &data);
    return *error == 0;
}

socket_t plat_sock_open(int domain, int type, int protocol) {
    int error = 0;
    initialization_error = 0;
    /* A failed callback permits a later caller to retry; success is published
     * to all waiting threads:
     * https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-initonceexecuteonce */
    if (!InitOnceExecuteOnce(&winsock_once, start_winsock, &error, NULL)) {
        initialization_error = error;
        return (socket_t)-1;
    }
    /* Keep our process reference: shutdown does not yet join download and
     * monitor workers. Final cleanup cancels every thread's socket operations;
     * retaining a reference also survives another library's cleanup:
     * https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-wsacleanup */
    return socket(domain, type, protocol);
}

int plat_sock_close(socket_t sock) {
    initialization_error = 0;
    return closesocket(sock);
}

int plat_sock_error(void) { return initialization_error ? initialization_error : WSAGetLastError(); }

int plat_sock_disable_timeouts(socket_t sock) {
    /* Zero DWORD milliseconds means no time limit for blocking calls:
     * https://learn.microsoft.com/en-us/windows/win32/winsock/sol-socket-socket-options */
    DWORD timeout = 0;
    initialization_error = 0;
    if (setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout)) == SOCKET_ERROR ||
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char*)&timeout, sizeof(timeout)) == SOCKET_ERROR) {
        return -1;
    }
    return 0;
}

int plat_sock_reuse_addr(socket_t sock) {
    /* Windows reuse permits another process to bind this port; leave it off:
     * https://learn.microsoft.com/en-us/windows/win32/winsock/using-so-reuseaddr-and-so-exclusiveaddruse */
    (void)sock;
    initialization_error = 0;
    return 0;
}

static int poll_connect(socket_t sock) {
    struct timeval tv = {0};
    fd_set ws, es;
    int error;
    FD_ZERO(&ws);
    FD_SET(sock, &ws);
    es = ws;
    /* nfds is ignored; write means success, exception means failed connect:
     * https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-select */
    if (select(0, NULL, &ws, &es, &tv) == SOCKET_ERROR) return PLAT_CONNECT_FAILED;
    if (FD_ISSET(sock, &ws)) return PLAT_CONNECT_DONE;
    if (FD_ISSET(sock, &es)) {
        int size = sizeof(error);
        if (getsockopt(sock, SOL_SOCKET, SO_ERROR, (char*)&error, &size) == SOCKET_ERROR) return PLAT_CONNECT_FAILED;
        /* SO_ERROR and the thread's last error are separate values:
         * https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-wsasetlasterror */
        WSASetLastError(error);
        return PLAT_CONNECT_FAILED;
    }
    return PLAT_CONNECT_IN_PROGRESS;
}

int plat_sock_connect_nb(socket_t sock, const struct sockaddr* addr, socklen_t len) {
    u_long nonblocking = 1;
    initialization_error = 0;
    /* Poll before connect: a call after a failed attempt starts a new attempt,
     * so repeated connect calls can hide the completed failure. If failure
     * races this poll and the call below, it is reported one attempt later.
     * The API advises against repeated connect calls to detect completion:
     * https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-connect */
    int result = poll_connect(sock);
    if (result != PLAT_CONNECT_IN_PROGRESS) return result;
    /* A nonzero FIONBIO value enables non-blocking mode:
     * https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-ioctlsocket */
    if (ioctlsocket(sock, FIONBIO, &nonblocking) == SOCKET_ERROR) return PLAT_CONNECT_FAILED;
    if (connect(sock, addr, len) == 0) return PLAT_CONNECT_DONE;
    int error = WSAGetLastError();
    if (error == WSAEISCONN) return PLAT_CONNECT_DONE;
    /* Pending calls may return any of these errors; see connect above. */
    if (error != WSAEWOULDBLOCK && error != WSAEALREADY && error != WSAEINVAL) return PLAT_CONNECT_FAILED;
    return poll_connect(sock);
}
