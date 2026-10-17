/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef MRTK_PLAT_NET_H
#define MRTK_PLAT_NET_H

#include "net_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The invalid handle is (socket_t)-1 on both systems, including Windows
 * INVALID_SOCKET. These types and headers are internal, never public ABI. */
#define PLAT_CONNECT_FAILED (-1)
#define PLAT_CONNECT_IN_PROGRESS 0
#define PLAT_CONNECT_DONE 1

/**
 * @brief Create a socket, initializing Winsock on Windows first.
 * @param[in] domain Address family.
 * @param[in] type Socket type.
 * @param[in] protocol Protocol, or zero for the default.
 * @return Socket handle, or (socket_t)-1 with plat_sock_error() available.
 * @note Windows initialization is thread-safe and retries after failure. Its
 *       successful process reference is retained until process exit.
 */
socket_t plat_sock_open(int domain, int type, int protocol);

/**
 * @brief Close a socket.
 * @param[in] sock Socket handle.
 * @return Zero on success, -1 on failure with plat_sock_error() available.
 */
int plat_sock_close(socket_t sock);

/**
 * @brief Read the calling thread's error from its last failed socket call.
 * @return POSIX errno or Windows WSAGetLastError(), including an initialization
 *         failure returned by WSAStartup. Error numbers differ between systems.
 */
int plat_sock_error(void);

/**
 * @brief Make blocking receives and sends wait without a time limit.
 * @param[in] sock Socket handle.
 * @return Zero on success, -1 on failure with plat_sock_error() available.
 * @note Sets receive then send timeout, stopping at the first failure.
 */
int plat_sock_disable_timeouts(socket_t sock);

/**
 * @brief Allow a server port to be bound while earlier connections close.
 * @param[in] sock Socket handle.
 * @return Zero on success, -1 on failure with plat_sock_error() available.
 * @note POSIX enables SO_REUSEADDR. Windows does nothing and returns zero:
 *       its SO_REUSEADDR allows another process to bind the same port.
 */
int plat_sock_reuse_addr(socket_t sock);

/**
 * @brief Start or continue a connection without blocking.
 * @param[in] sock Newly opened socket on the first call, then reused while pending.
 * @param[in] addr Peer address, unchanged while the attempt is pending.
 * @param[in] len Address length in bytes.
 * @return PLAT_CONNECT_FAILED (-1), PLAT_CONNECT_IN_PROGRESS (0), or
 *         PLAT_CONNECT_DONE (1). On failure, plat_sock_error() is available.
 * @note Starting an attempt leaves the socket non-blocking. Windows polls
 *       completion before connect; a failure racing that poll can be reported
 *       one attempt later.
 * @note POSIX deliberately preserves the existing select-only completion
 *       check: a refusal after the first call can be reported as done, with
 *       failure on the first receive or send. Windows reports refusal as failed.
 */
int plat_sock_connect_nb(socket_t sock, const struct sockaddr* addr, socklen_t len);

#ifdef __cplusplus
}
#endif

#endif /* MRTK_PLAT_NET_H */
