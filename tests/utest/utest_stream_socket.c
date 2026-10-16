/* Public TCP/UDP API characterization, with independent POSIX peers. */
#include "stream_test_support.h"

static void drive_state(stream_t* stream, int state, const char* message) {
    uint8_t byte;
    char text[MAXSTRMSG];
    double end = now_ms() + 5000;
    while (1) {
        errno = 0; /* EOF does not set errno; make the clean disconnect deterministic. */
        CHECK(strread(stream, &byte, 1) == 0);
        if (strstat(stream, text) == state && !strcmp(text, message)) return;
        poll_pause(end);
    }
}

static void drive_connected(stream_t* stream, const activity_t* activity, const char* message) {
    uint8_t byte;
    char text[MAXSTRMSG];
    double end = now_ms() + 5000;
    while (1) {
        status_observation_t observed;
        errno = 0;
        CHECK(strread(stream, &byte, 1) == 0);
        observed = observe_status(stream, text, 0);
        if ((observed.state == 2 || observed.state == 3) && !strcmp(text, message)) {
            check_connected_state(observed, activity);
            return;
        }
        poll_pause(end);
    }
}

static void server(void) {
    stream_t stream, other;
    int port, a, b;
    char path[64], message[MAXSTRMSG];
    activity_t activity;
    strinit(&stream);
    strinit(&other);
    port = open_server(&stream, STR_TCPSVR);
    status(&stream, 1, "");
    drive_state(&stream, 1, "waiting...");
    snprintf(path, sizeof(path), ":%d", port);
    CHECK(!stropen(&other, STR_TCPSVR, STR_MODE_RW, path));
    CHECK(strstat(&other, message) == -1);
    matches(message, "^bind error \\([0-9]+\\) : [0-9]+$");
    strclose(&other);
    a = connect_peer(port);
    drive_connected(&stream, NULL, "127.0.0.1");
    CHECK(write(a, "first", 5) == 5);
    activity = stream_bytes(&stream, "first", 5);
    connected_status(&stream, &activity, "127.0.0.1", NULL);
    activity = timed_write(&stream, "one", 3);
    fd_bytes(a, "one", 3);
    b = connect_peer(port);
    drive_connected(&stream, &activity, "2 clients");
    CHECK(write(b, "second", 6) == 6);
    activity = stream_bytes(&stream, "second", 6);
    /* The return is the maximum sent to one peer, not the sum. */
    activity = timed_write(&stream, "both", 4);
    fd_bytes(a, "both", 4);
    fd_bytes(b, "both", 4);
    close(a);
    drive_connected(&stream, &activity, "127.0.0.1");
    close(b);
    drive_state(&stream, 1, "waiting...");
    a = connect_peer(port);
    b = connect_peer(port);
    drive_connected(&stream, &activity, "2 clients");
    strclose(&stream);
    status(&stream, 0, "");
    peer_eof(a);
    peer_eof(b);
    close(a);
    close(b);
}

static void reuse(void) {
    stream_t stream;
    char path[64], message[MAXSTRMSG];
    int port, peer;
    strinit(&stream);
    port = open_server(&stream, STR_TCPSVR);
    snprintf(path, sizeof(path), ":%d", port);
    strclose(&stream);
    CHECK(stropen(&stream, STR_TCPSVR, STR_MODE_RW, path));
    peer = connect_peer(port);
    drive_connected(&stream, NULL, "127.0.0.1");
    CHECK(strwrite(&stream, (uint8_t*)"x", 1) == 1);
    fd_bytes(peer, "x", 1);
    strclose(&stream);
    peer_eof(peer);
    close(peer);
    /* known defect, to be fixed: SVR_REUSEADDR is defined only for the mrtk
     * target, not for mrtklib, so SO_REUSEADDR is not set; the active close
     * leaves TIME_WAIT and an immediate reopen of the port fails. */
    CHECK(!stropen(&stream, STR_TCPSVR, STR_MODE_RW, path));
    CHECK(strstat(&stream, message) == -1);
    matches(message, "^bind error \\([0-9]+\\) : [0-9]+$");
    strclose(&stream);
}

static int accept_client(int listener, stream_t* stream, const activity_t* activity, uint32_t* accepted) {
    int peer;
    uint8_t byte;
    double end = now_ms() + 5000;
    while (1) {
        errno = 0; /* EOF does not set errno; make the clean disconnect deterministic. */
        CHECK(strread(stream, &byte, 1) == 0);
        peer = accept(listener, NULL, NULL);
        if (peer >= 0) break;
        CHECK(errno == EAGAIN || errno == EWOULDBLOCK);
        poll_pause(end);
    }
    if (accepted) *accepted = tickget();
    nonblocking(peer);
    drive_connected(stream, activity, "127.0.0.1");
    return peer;
}

static void client(void) {
    stream_t stream;
    char path[64];
    int port = 0, listener = bound_socket(SOCK_STREAM, &port), peer;
    uint8_t byte;
    const uint32_t interval = 1000;
    uint32_t before_detect, reconnected;
    activity_t activity, waiting;
    char message[MAXSTRMSG];
    double end;
    CHECK(listen(listener, 5) == 0);
    snprintf(path, sizeof(path), "127.0.0.1:%d", port);
    strinit(&stream);
    CHECK(stropen(&stream, STR_TCPCLI, STR_MODE_RW, path));
    status(&stream, 0, "");
    strsettimeout(&stream, 0, interval);
    peer = accept_client(listener, &stream, NULL, NULL);
    CHECK(write(peer, "input", 5) == 5);
    activity = stream_bytes(&stream, "input", 5);
    connected_status(&stream, &activity, "127.0.0.1", NULL);
    activity = timed_write(&stream, "output", 6);
    fd_bytes(peer, "output", 6);
    close(peer);
    end = now_ms() + 5000;
    do {
        errno = 0;
        before_detect = tickget();
        CHECK(strread(&stream, &byte, 1) == 0);
        if (strstat(&stream, message) == 0) break;
        poll_pause(end);
    } while (1);
    status(&stream, 0, "disconnected");
    /* before_detect is a lower bound on discontcp's tdis. */
    waiting.t0 = tickget();
    CHECK(strread(&stream, &byte, 1) == 0);
    waiting.t1 = tickget();
    /* Check only when the whole read precedes even the earliest possible
     * reconnect deadline; a stall inside the read can otherwise reconnect. */
    if ((uint32_t)(waiting.t1 - before_detect) < interval) {
        status(&stream, 1, "disconnected");
    } else {
        metrics.waiting_skipped++;
    }
    peer = accept_client(listener, &stream, &activity, &reconnected);
    CHECK((uint32_t)(reconnected - before_detect) >= interval - 1);
    CHECK(write(peer, "again", 5) == 5);
    stream_bytes(&stream, "again", 5);
    close(peer);
    {
        char expected[64], message[MAXSTRMSG];
        double end = now_ms() + 5000;
        snprintf(expected, sizeof(expected), "recv error (%d)", EDOM);
        do {
            /* known defect, to be fixed: the EOF message reads errno, which
             * recv does not set at EOF, so an earlier error number shows. */
            errno = EDOM;
            CHECK(strread(&stream, &byte, 1) == 0);
            if (strstat(&stream, message) == 0) break;
            poll_pause(end);
        } while (1);
        status(&stream, 0, expected);
    }
    strclose(&stream);
    close(listener);
}

static int false_connections;

static void capture_connect(void* arg, int level, const char* message) {
    (void)arg;
    (void)level;
    if (strstr(message, "consock: connected")) false_connections++;
}

static void refused(void) {
    stream_t stream;
    mrtk_ctx_t* ctx = mrtk_ctx_create();
    int port = 0, reservation = bound_socket(SOCK_STREAM, &port), listener, peer, attempts = 0, before_attempt = 0;
    char path[64], message[MAXSTRMSG];
    uint8_t byte;
    double end = now_ms() + 5000;
    CHECK(ctx);
    g_mrtk_ctx = ctx;
    CHECK(tracesink(ctx, capture_connect, NULL, 3));
    CHECK(tracesinklevel(ctx, 3));
    /* A bound, non-listening peer reserves the port and refuses connects. */
    snprintf(path, sizeof(path), "127.0.0.1:%d", port);
    strinit(&stream);
    CHECK(stropen(&stream, STR_TCPCLI, STR_MODE_RW, path));
    strsettimeout(&stream, 0, 50);
    while (attempts < 2) {
        CHECK(strread(&stream, &byte, 1) == 0);
        if (strstat(&stream, message) == 0) {
            /* pinned current behaviour (kept, only the message differs):
             * direct connect errors have no success trace; the in-progress
             * path ignores SO_ERROR, traces one false success, then reports a
             * receive error in the same public read and reconnects. */
            matches(message, "^(recv|connect) error \\([0-9]+\\)$");
            if (!strncmp(message, "connect error", 13)) {
                CHECK(false_connections - before_attempt == 0);
                metrics.connect_error++;
            } else {
                CHECK(false_connections - before_attempt == 1);
                metrics.recv_error++;
            }
            before_attempt = false_connections;
            attempts++;
        }
        poll_pause(end);
    }
    listener = reservation;
    CHECK(listen(listener, 5) == 0);
    peer = accept_client(listener, &stream, NULL, NULL);
    CHECK(write(peer, "recovered", 9) == 9);
    stream_bytes(&stream, "recovered", 9);
    strclose(&stream);
    close(peer);
    close(listener);
    g_mrtk_ctx = NULL;
    mrtk_ctx_destroy(ctx);
}

static void udp(void) {
    stream_t stream, client;
    struct sockaddr_in addr;
    int port, peer_port = 0, peer = bound_socket(SOCK_DGRAM, &peer_port), n;
    uint8_t bytes[64];
    char path[64];
    double end;
    activity_t activity;
    strinit(&stream);
    strinit(&client);
    port = open_server(&stream, STR_UDPSVR);
    connected_status(&stream, NULL, "", NULL);
    CHECK(strread(&stream, bytes, sizeof(bytes)) == 0);
    addr = loopback(port);
    CHECK(sendto(peer, "datagram", 8, 0, (struct sockaddr*)&addr, sizeof(addr)) == 8);
    stream_bytes(&stream, "datagram", 8);
    CHECK(sendto(peer, "0123456789abcdef", 16, 0, (struct sockaddr*)&addr, sizeof(addr)) == 16);
    end = now_ms() + 5000;
    do {
        n = strread(&stream, bytes, 5);
        if (!n) poll_pause(end);
    } while (!n);
    /* POSIX recvfrom truncates the datagram and discards the tail (Windows
     * reports an error for such a datagram instead). */
    CHECK(n == 5 && memcmp(bytes, "01234", 5) == 0);
    CHECK(strread(&stream, bytes, sizeof(bytes)) == 0);
    CHECK(sendto(peer, "next", 4, 0, (struct sockaddr*)&addr, sizeof(addr)) == 4);
    activity = stream_bytes(&stream, "next", 4);
    connected_status(&stream, &activity, "", NULL);
    strclose(&stream);
    /* Both an omitted server address and an explicit IPv4 address are accepted. */
    snprintf(path, sizeof(path), "127.0.0.1:%d", port);
    CHECK(stropen(&stream, STR_UDPSVR, STR_MODE_R, path));
    CHECK(sendto(peer, "ip", 2, 0, (struct sockaddr*)&addr, sizeof(addr)) == 2);
    stream_bytes(&stream, "ip", 2);
    snprintf(path, sizeof(path), "127.0.0.1:%d", peer_port);
    CHECK(stropen(&client, STR_UDPCLI, STR_MODE_W, path));
    connected_status(&client, NULL, "", NULL);
    CHECK(strwrite(&client, (uint8_t*)"numeric", 7) == 7);
    fd_bytes(peer, "numeric", 7);
    strclose(&client);
    snprintf(path, sizeof(path), "localhost:%d", peer_port);
    CHECK(stropen(&client, STR_UDPCLI, STR_MODE_W, path));
    CHECK(strwrite(&client, (uint8_t*)"hostname", 8) == 8);
    fd_bytes(peer, "hostname", 8);
    strclose(&client);
    strclose(&stream);
    close(peer);
}

int main(int argc, char** argv) {
    CHECK(argc == 2);
    signal(SIGPIPE, SIG_IGN);
    strinitcom();
    if (!strcmp(argv[1], "server"))
        server();
    else if (!strcmp(argv[1], "reuse"))
        reuse();
    else if (!strcmp(argv[1], "client"))
        client();
    else if (!strcmp(argv[1], "refused"))
        refused();
    else if (!strcmp(argv[1], "udp"))
        udp();
    else
        CHECK(0);
    report_metrics();
    return 0;
}
