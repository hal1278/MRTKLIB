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

/* pinned current behaviour (kept, display only): a fresh stream has tact=0;
 * the signed activity check can mark it active when tickget's high bit is set
 * (also on macOS's wall-clock fallback). Do not assume an uptime or clock phase. */
static inline int initial_connected_state(uint32_t tick) { return (int)tick <= 200 ? 3 : 2; }

typedef struct {
    uint32_t t0, t1;
} activity_t;

typedef struct {
    int state;
    uint32_t t2, t3;
} status_observation_t;

static struct {
    unsigned activity_checks, activity_undecided, initial_checks, initial_undecided;
    unsigned reopen_attempts, reopen_retries, waiting_skipped, connect_error, recv_error;
} metrics;

static inline void report_metrics(void) {
    printf(
        "stream test metrics: activity_checks=%u activity_undecided=%u initial_checks=%u initial_undecided=%u "
        "reopen_attempts=%u reopen_retries=%u waiting_skipped=%u connect_error=%u recv_error=%u\n",
        metrics.activity_checks, metrics.activity_undecided, metrics.initial_checks, metrics.initial_undecided,
        metrics.reopen_attempts, metrics.reopen_retries, metrics.waiting_skipped, metrics.connect_error,
        metrics.recv_error);
}

static inline status_observation_t observe_status(stream_t* stream, char* text, int extended) {
    status_observation_t observed;
    observed.t2 = tickget();
    observed.state = extended ? strstatx(stream, text) : strstat(stream, text);
    observed.t3 = tickget();
    return observed;
}

/* An I/O timestamp lies in [t0,t1], and the status timestamp in [t2,t3].
 * Scheduler stalls can make the two possible states indistinguishable; only
 * require an exact state when the entire bracket establishes its age. */
static inline int check_connected_state(status_observation_t observed, const activity_t* activity) {
    int expected = 0;
    CHECK(observed.state == 2 || observed.state == 3);
    if (activity) {
        metrics.activity_checks++;
        if ((uint32_t)(observed.t3 - activity->t0) <= 200)
            expected = 3;
        else if ((uint32_t)(observed.t2 - activity->t1) > 200)
            expected = 2;
        else
            metrics.activity_undecided++;
    } else {
        metrics.initial_checks++;
        if (initial_connected_state(observed.t2) == initial_connected_state(observed.t3)) {
            expected = initial_connected_state(observed.t2);
        } else {
            metrics.initial_undecided++;
        }
    }
    if (expected && observed.state != expected) {
        fprintf(stderr, "connected state: expected %d, got %d\n", expected, observed.state);
        CHECK(observed.state == expected);
    }
    return expected;
}

static inline int connected_status(stream_t* stream, const activity_t* activity, const char* message, char* extended) {
    char text[MAXSTRMSG], *filled = extended ? extended : text;
    status_observation_t observed = observe_status(stream, filled, extended != NULL);
    int decided = check_connected_state(observed, activity);
    if (message) CHECK(strcmp(filled, message) == 0);
    return decided;
}

static inline int recent_reopen_status(stream_t* stream, const activity_t* activity, const char* message,
                                       char* extended) {
    metrics.reopen_attempts++;
    if (connected_status(stream, activity, message, extended) == 3) return 1;
    metrics.reopen_retries++;
    return 0;
}

static inline void require_recent_reopen(int attempt) {
    if (attempt == 5) fprintf(stderr, "no decisive recent-activity reopen bracket in 5 attempts\n");
    CHECK(attempt < 5);
}

static inline activity_t timed_write(stream_t* stream, const char* bytes, int length) {
    activity_t activity;
    activity.t0 = tickget();
    CHECK(strwrite(stream, (uint8_t*)bytes, length) == length);
    activity.t1 = tickget();
    return activity;
}

static inline activity_t stream_bytes(stream_t* stream, const void* expected, int length) {
    uint8_t bytes[256];
    int total = 0, n;
    activity_t activity = {0}, read_time;
    double end = now_ms() + 5000;
    CHECK(length <= (int)sizeof(bytes));
    while (total < length) {
        read_time.t0 = tickget();
        n = strread(stream, bytes + total, length - total);
        read_time.t1 = tickget();
        CHECK(n >= 0 && n <= length - total);
        if (n > 0) activity = read_time;
        total += n;
        if (total < length) poll_pause(end);
    }
    CHECK(memcmp(bytes, expected, length) == 0);
    return activity;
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
