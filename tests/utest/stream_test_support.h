/* POSIX peers and deadline polling for the public stream characterization tests. */
#ifndef STREAM_TEST_SUPPORT_H
#define STREAM_TEST_SUPPORT_H

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <regex.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "mrtklib/rtklib.h"

#define CHECK(expression)                                                                      \
    do {                                                                                       \
        if (!(expression)) {                                                                   \
            fprintf(stderr, "%s:%d: %s (errno=%d)\n", __FILE__, __LINE__, #expression, errno); \
            exit(1);                                                                           \
        }                                                                                      \
    } while (0)

static inline double now_ms(void) {
    struct timespec t;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &t) == 0);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1000000.0;
}

static inline void poll_pause(double deadline) {
    struct timespec t = {0, 10000000};
    CHECK(now_ms() < deadline);
    nanosleep(&t, NULL);
}

static inline void nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL);
    CHECK(flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0);
}

static inline struct sockaddr_in loopback(int port) {
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    return addr;
}

static inline int bound_socket(int type, int* port) {
    int fd = socket(AF_INET, type, 0);
    struct sockaddr_in addr = loopback(*port);
    socklen_t size = sizeof(addr);
    CHECK(fd >= 0);
    CHECK(bind(fd, (struct sockaddr*)&addr, sizeof(addr)) == 0);
    CHECK(getsockname(fd, (struct sockaddr*)&addr, &size) == 0);
    *port = ntohs(addr.sin_port);
    nonblocking(fd);
    return fd;
}

static inline int free_port(int type) {
    int port = 0, fd = bound_socket(type, &port);
    close(fd);
    return port;
}

static inline void matches(const char* text, const char* pattern) {
    regex_t regex;
    CHECK(regcomp(&regex, pattern, REG_EXTENDED | REG_NOSUB) == 0);
    if (regexec(&regex, text, 0, NULL, 0) != 0) {
        fprintf(stderr, "message '%s' does not match '%s'\n", text, pattern);
        regfree(&regex);
        exit(1);
    }
    regfree(&regex);
}

static inline void status(stream_t* stream, int expected, const char* message) {
    char text[MAXSTRMSG];
    int actual = strstat(stream, text);
    if (actual != expected || strcmp(text, message)) {
        fprintf(stderr, "expected state=%d message='%s', got state=%d message='%s'\n", expected, message, actual, text);
    }
    CHECK(actual == expected);
    CHECK(strcmp(text, message) == 0);
}

/* pinned current behaviour: a fresh stream has tact=0; the signed activity
 * check can mark it active when tickget's high bit is set (also on macOS's
 * wall-clock fallback). Do not assume a particular uptime or wall-clock phase. */
static inline int initial_connected_state(void) { return (int)tickget() <= 200 ? 3 : 2; }

static inline void stream_bytes(stream_t* stream, const void* expected, int length) {
    uint8_t bytes[256];
    int total = 0, n;
    double end = now_ms() + 5000;
    CHECK(length <= (int)sizeof(bytes));
    while (total < length) {
        n = strread(stream, bytes + total, length - total);
        CHECK(n >= 0 && n <= length - total);
        total += n;
        if (total < length) poll_pause(end);
    }
    CHECK(memcmp(bytes, expected, length) == 0);
}

static inline void fd_bytes(int fd, const void* expected, int length) {
    uint8_t bytes[256];
    int total = 0;
    ssize_t n;
    double end = now_ms() + 5000;
    CHECK(length <= (int)sizeof(bytes));
    while (total < length) {
        n = read(fd, bytes + total, length - total);
        CHECK(n > 0 || (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)));
        if (n > 0) total += (int)n;
        if (total < length) poll_pause(end);
    }
    CHECK(memcmp(bytes, expected, length) == 0);
}

static inline int connect_peer(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = loopback(port);
    CHECK(fd >= 0 && connect(fd, (struct sockaddr*)&addr, sizeof(addr)) == 0);
    nonblocking(fd);
    return fd;
}

static inline void peer_eof(int fd) {
    uint8_t byte;
    ssize_t n;
    double end = now_ms() + 5000;
    do {
        n = read(fd, &byte, 1);
        CHECK(n == 0 || (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)));
        if (n != 0) poll_pause(end);
    } while (n != 0);
}

/* Only retry the documented bind race, never a different open failure. */
static inline int open_server(stream_t* stream, int type) {
    int attempt, port;
    char path[64], message[MAXSTRMSG];
    for (attempt = 0; attempt < 5; attempt++) {
        port = free_port(type == STR_UDPSVR ? SOCK_DGRAM : SOCK_STREAM);
        snprintf(path, sizeof(path), ":%d", port);
        if (stropen(stream, type, STR_MODE_RW, path)) return port;
        CHECK(strstat(stream, message) == -1);
        matches(message, "^bind error \\([0-9]+\\)");
        /* The numeric code is obtained from this OS, not a Linux constant. */
        {
            int error = 0;
            CHECK(sscanf(message, "bind error (%d)", &error) == 1 && error == EADDRINUSE);
        }
        strclose(stream);
    }
    CHECK(0);
    return 0;
}
#endif
