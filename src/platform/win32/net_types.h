/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef MRTK_WIN32_NET_TYPES_H
#define MRTK_WIN32_NET_TYPES_H

/* Avoid the older Winsock declarations and min/max macros in shared code. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

typedef SOCKET socket_t;

#endif /* MRTK_WIN32_NET_TYPES_H */
