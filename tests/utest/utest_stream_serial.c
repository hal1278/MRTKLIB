/* Pseudo-terminal observations through the public serial stream API. */
#include <termios.h>

#include "stream_test_support.h"

static int pty(char* port, size_t size, int* slave) {
    int master = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    char* name;
    CHECK(master >= 0 && grantpt(master) == 0 && unlockpt(master) == 0);
    name = ptsname(master);
    CHECK(name && !strncmp(name, "/dev/", 5));
    CHECK(strlen(name + 5) < size);
    strcpy(port, name + 5);
    *slave = open(name, O_RDWR | O_NOCTTY | O_NONBLOCK);
    CHECK(*slave >= 0);
    return master;
}

static void settings_one(const char* options, tcflag_t flags, speed_t speed) {
    stream_t stream;
    struct termios baseline, requested, expected, actual;
    int slave, master, result;
    char port[128], path[256], dev[140];
    master = pty(port, sizeof(port), &slave);
    CHECK(tcgetattr(slave, &baseline) == 0);
    baseline.c_cflag &= ~(CSIZE | PARENB | PARODD | CSTOPB | CRTSCTS);
    baseline.c_cflag |= CS8;
    CHECK(tcsetattr(slave, TCSANOW, &baseline) == 0);
    CHECK(tcgetattr(slave, &baseline) == 0);
    requested = baseline;
    requested.c_iflag = requested.c_oflag = requested.c_lflag = 0;
    requested.c_cc[VMIN] = requested.c_cc[VTIME] = 0;
    CHECK(cfsetispeed(&requested, speed) == 0 && cfsetospeed(&requested, speed) == 0);
    /* pinned current behaviour: openserial ORs CS7 into the existing CS8,
     * rather than clearing CSIZE. Thus a request for seven bits remains CS8. */
    requested.c_cflag |= flags;
    /* Probe this PTY's termios support separately: PTYs can discard parity or
     * reject tcsetattr. No OS names or real serial hardware are assumed. */
    result = tcsetattr(slave, TCSANOW, &requested);
    if (result < 0) CHECK(errno == EINVAL);
    CHECK(tcgetattr(slave, &expected) == 0);
    CHECK(tcsetattr(slave, TCSANOW, &baseline) == 0);
    snprintf(path, sizeof(path), "%s:%s", port, options);
    snprintf(dev, sizeof(dev), "/dev/%s", port);
    strinit(&stream);
    /* pinned current behaviour: stropen succeeds even when the driver probe
     * rejects the settings, because openserial ignores tcsetattr's return. */
    CHECK(stropen(&stream, STR_SERIAL, STR_MODE_RW, path));
    status(&stream, initial_connected_state(), dev);
    CHECK(tcgetattr(slave, &actual) == 0);
    CHECK((actual.c_cflag & (CSIZE | PARENB | PARODD | CSTOPB | CRTSCTS)) ==
          (expected.c_cflag & (CSIZE | PARENB | PARODD | CSTOPB | CRTSCTS)));
    CHECK((actual.c_cflag & CSIZE) == CS8);
    CHECK(cfgetispeed(&actual) == cfgetispeed(&expected));
    CHECK(cfgetospeed(&actual) == cfgetospeed(&expected));
    CHECK(actual.c_iflag == expected.c_iflag && actual.c_oflag == expected.c_oflag);
    CHECK(actual.c_lflag == expected.c_lflag);
    CHECK(actual.c_cc[VMIN] == expected.c_cc[VMIN] && actual.c_cc[VTIME] == expected.c_cc[VTIME]);
    if (result == 0) {
        CHECK(actual.c_iflag == 0 && actual.c_oflag == 0 && actual.c_lflag == 0);
        CHECK(actual.c_cc[VMIN] == 0 && actual.c_cc[VTIME] == 0);
        CHECK(cfgetispeed(&actual) == speed && cfgetospeed(&actual) == speed);
    }
    strclose(&stream);
    close(slave);
    close(master);
}

static void settings(void) {
    settings_one("115200:8:n:1", CS8, B115200);
    settings_one("115200:7:n:1", CS7, B115200);
    settings_one("115200:8:o:1", CS8 | PARENB | PARODD, B115200);
    settings_one("115200:8:e:1", CS8 | PARENB, B115200);
    settings_one("115200:8:n:2", CS8 | CSTOPB, B115200);
    settings_one("115200:8:n:1:rts", CS8 | CRTSCTS, B115200);
#ifdef B460800
    settings_one("460800:8:n:1", CS8, B460800);
#endif
#ifdef B921600
    settings_one("921600:8:n:1", CS8, B921600);
#endif
}

static void io(void) {
    stream_t stream;
    int slave, master, inb, outb;
    char port[128], path[256], dev[140];
    uint8_t byte;
    master = pty(port, sizeof(port), &slave);
    snprintf(path, sizeof(path), "%s:115200:8:n:1", port);
    snprintf(dev, sizeof(dev), "/dev/%s", port);
    strinit(&stream);
    CHECK(stropen(&stream, STR_SERIAL, STR_MODE_RW, path));
    status(&stream, initial_connected_state(), dev);
    CHECK(strread(&stream, &byte, 1) == 0);
    CHECK(write(master, "serial\r\n", 8) == 8);
    stream_bytes(&stream, "serial\r\n", 8);
    status(&stream, 3, dev);
    /* pinned current behaviour: writeserial delivers bytes but always returns
     * its zero-initialized ns; strsum consequently counts no output bytes. */
    CHECK(strwrite(&stream, (uint8_t*)"reply\n", 6) == 0);
    fd_bytes(master, "reply\n", 6);
    strsum(&stream, &inb, NULL, &outb, NULL);
    CHECK(inb == 8 && outb == 0);
    strclose(&stream);
    status(&stream, 0, "");
    CHECK(stropen(&stream, STR_SERIAL, STR_MODE_RW, path));
    /* pinned current behaviour: reopen retains the recent activity timestamp. */
    status(&stream, 3, dev);
    CHECK(write(master, "reopened", 8) == 8);
    stream_bytes(&stream, "reopened", 8);
    strclose(&stream);
    close(slave);
    close(master);
}

static void errors(void) {
    stream_t stream;
    int slave, master;
    char port[128], path[256], message[MAXSTRMSG];
    master = pty(port, sizeof(port), &slave);
    snprintf(path, sizeof(path), "%s:1000000:8:n:1", port);
    strinit(&stream);
    CHECK(!stropen(&stream, STR_SERIAL, STR_MODE_RW, path));
    status(&stream, -1, "bitrate error (1000000)");
    CHECK(!stream.port);
    strclose(&stream);
    /* A slash after /dev/null guarantees ENOTDIR, without guessing a missing
     * device name or pinning an OS-specific numeric errno. */
    CHECK(!stropen(&stream, STR_SERIAL, STR_MODE_RW, "null/u23-missing:115200:8:n:1"));
    CHECK(strstat(&stream, message) == -1);
    matches(message, "^/dev/null/u23-missing open error \\([0-9]+\\)$");
    CHECK(!stream.port);
    strclose(&stream);
    close(slave);
    close(master);
}

static void forward(void) {
    stream_t stream;
    int slave, master, port, peer;
    char name[128], path[256];
    master = pty(name, sizeof(name), &slave);
    port = free_port(SOCK_STREAM);
    snprintf(path, sizeof(path), "%s:115200:8:n:1#%d", name, port);
    strinit(&stream);
    CHECK(stropen(&stream, STR_SERIAL, STR_MODE_RW, path));
    peer = connect_peer(port);
    /* Acceptance is driven by the same read that forwards the received bytes. */
    CHECK(write(master, "forwarded", 9) == 9);
    stream_bytes(&stream, "forwarded", 9);
    fd_bytes(peer, "forwarded", 9);
    strclose(&stream);
    peer_eof(peer);
    close(peer);
    close(slave);
    close(master);
}

int main(int argc, char** argv) {
    CHECK(argc == 2);
    signal(SIGPIPE, SIG_IGN);
    strinitcom();
    if (!strcmp(argv[1], "settings"))
        settings();
    else if (!strcmp(argv[1], "io"))
        io();
    else if (!strcmp(argv[1], "errors"))
        errors();
    else if (!strcmp(argv[1], "forward"))
        forward();
    else
        CHECK(0);
    return 0;
}
