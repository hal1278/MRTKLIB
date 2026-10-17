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

/* Find the device without depending on the private stream layout. The test
 * opens few descriptors, so scanning below select's FD_SETSIZE is sufficient. */
static int stream_device(int master, int slave) {
    struct stat expected, actual;
    int found = -1;
    CHECK(fstat(slave, &expected) == 0);
    for (int fd = 0; fd < FD_SETSIZE; fd++) {
        if (fd == master || fd == slave) continue;
        if (fstat(fd, &actual) == 0 && S_ISCHR(actual.st_mode) && actual.st_rdev == expected.st_rdev) {
            CHECK(found == -1);
            found = fd;
        }
    }
    CHECK(found >= 0);
    return found;
}

static void open_flags(int mode, int access) {
    stream_t stream;
    int slave, master, fd, flags;
    char port[128], path[256];
    master = pty(port, sizeof(port), &slave);
    snprintf(path, sizeof(path), "%s:115200:8:n:1", port);
    strinit(&stream);
    CHECK(stropen(&stream, STR_SERIAL, mode, path));
    fd = stream_device(master, slave);
    flags = fcntl(fd, F_GETFL);
    CHECK(flags >= 0 && (flags & O_ACCMODE) == access);
    CHECK(flags & O_NONBLOCK);
    strclose(&stream);
    CHECK(fcntl(fd, F_GETFD) == -1 && errno == EBADF);
    close(slave);
    close(master);
}

static void extended_status(void) {
    stream_t stream;
    int slave, master, fd;
    char port[128], path[256], expected[256], actual[4096];
    master = pty(port, sizeof(port), &slave);
    snprintf(path, sizeof(path), "%s:115200:8:n:1", port);
    strinit(&stream);
    CHECK(stropen(&stream, STR_SERIAL, STR_MODE_RW, path));
    fd = stream_device(master, slave);
    snprintf(expected, sizeof(expected), "serial:\n  state   = 2\n  dev     = %d\n  error   = 0\n", fd);
    connected_status(&stream, NULL, expected, actual);
    strclose(&stream);
    CHECK(fcntl(fd, F_GETFD) == -1 && errno == EBADF);
    close(slave);
    close(master);
}

static void device_loss(void) {
    stream_t stream;
    int slave, master, fd;
    char port[128], path[256], dev[140], expected[256], actual[4096];
    uint8_t byte;
    ssize_t result;
    master = pty(port, sizeof(port), &slave);
    snprintf(path, sizeof(path), "%s:115200:8:n:1", port);
    snprintf(dev, sizeof(dev), "/dev/%s", port);
    strinit(&stream);
    CHECK(stropen(&stream, STR_SERIAL, STR_MODE_RW, path));
    fd = stream_device(master, slave);
    CHECK(close(master) == 0);
    /* pinned current behaviour, fixed separately: a disconnected device read
     * returns 0 without changing the stream's state or message. */
    CHECK(strread(&stream, &byte, 1) == 0);
    connected_status(&stream, NULL, dev, NULL);
    result = write(slave, "x", 1);
    if (result == 1) {
        puts("SKIP serial write failure: this pseudo-terminal accepts writes after its master closes");
    } else {
        CHECK(result <= 0);
        /* pinned current behaviour, fixed separately: a failed write sets
         * the error state but writeserial still returns 0 (#343). */
        CHECK(strwrite(&stream, (uint8_t*)"x", 1) == 0);
        status(&stream, -1, dev);
        snprintf(expected, sizeof(expected), "serial:\n  state   = -1\n  dev     = %d\n  error   = 1\n", fd);
        CHECK(strstatx(&stream, actual) == -1 && !strcmp(actual, expected));
        CHECK(strread(&stream, &byte, 1) == 0);
        status(&stream, -1, dev);
    }
    strclose(&stream);
    CHECK(fcntl(fd, F_GETFD) == -1 && errno == EBADF);
    close(slave);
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
    /* known defect, to be fixed: openserial ORs CS7 into the existing CS8
     * instead of clearing CSIZE, so a request for seven bits remains CS8. */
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
    /* known defect, to be fixed: stropen succeeds even when the driver
     * rejects the settings, because openserial ignores tcsetattr's return. */
    CHECK(stropen(&stream, STR_SERIAL, STR_MODE_RW, path));
    connected_status(&stream, NULL, dev, NULL);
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

static void existing_flags(void) {
    const tcflag_t mask = PARENB | PARODD | CSTOPB | CRTSCTS;
    const tcflag_t candidates[] = {CSTOPB, PARODD, PARENB, CRTSCTS};
    stream_t stream;
    struct termios seeded, trial, observed;
    tcflag_t retained;
    int slave, master;
    size_t i;
    char port[128], path[256];
    master = pty(port, sizeof(port), &slave);
    CHECK(tcgetattr(slave, &seeded) == 0);
    seeded.c_cflag &= ~(CSIZE | mask);
    seeded.c_cflag |= CS8;
    CHECK(tcsetattr(slave, TCSANOW, &seeded) == 0);
    CHECK(tcgetattr(slave, &seeded) == 0);
    for (i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        trial = seeded;
        trial.c_cflag |= candidates[i];
        if (tcsetattr(slave, TCSANOW, &trial) == 0) {
            CHECK(tcgetattr(slave, &observed) == 0);
            if ((observed.c_cflag & seeded.c_cflag & mask) == (seeded.c_cflag & mask)) seeded = observed;
        } else {
            CHECK(errno == EINVAL);
        }
        CHECK(tcsetattr(slave, TCSANOW, &seeded) == 0);
    }
    CHECK(tcgetattr(slave, &seeded) == 0);
    retained = seeded.c_cflag & mask;
    CHECK(retained != 0);
    snprintf(path, sizeof(path), "%s:115200:8:n:1", port);
    strinit(&stream);
    CHECK(stropen(&stream, STR_SERIAL, STR_MODE_RW, path));
    CHECK(tcgetattr(slave, &observed) == 0);
    /* known defect, to be fixed: 8:n:1 with no flow option does not clear
     * pre-existing parity, stop or flow bits that this PTY retains. */
    CHECK((observed.c_cflag & mask) == retained);
    printf("termios retained: stop=%d odd=%d parity=%d rts=%d\n", !!(retained & CSTOPB), !!(retained & PARODD),
           !!(retained & PARENB), !!(retained & CRTSCTS));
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
    existing_flags();
}

static void io(void) {
    stream_t stream;
    int slave, master, inb, outb, attempt;
    char port[128], path[256], dev[140];
    uint8_t byte;
    activity_t activity;
    master = pty(port, sizeof(port), &slave);
    snprintf(path, sizeof(path), "%s:115200:8:n:1", port);
    snprintf(dev, sizeof(dev), "/dev/%s", port);
    strinit(&stream);
    CHECK(stropen(&stream, STR_SERIAL, STR_MODE_RW, path));
    connected_status(&stream, NULL, dev, NULL);
    CHECK(strread(&stream, &byte, 1) == 0);
    CHECK(write(master, "serial\r\n", 8) == 8);
    activity = stream_bytes(&stream, "serial\r\n", 8);
    connected_status(&stream, &activity, dev, NULL);
    /* known defect, to be fixed (h-shiono/MRTKLIB#343): writeserial delivers
     * bytes but always returns 0, so strsum counts no output bytes. */
    CHECK(strwrite(&stream, (uint8_t*)"reply\n", 6) == 0);
    fd_bytes(master, "reply\n", 6);
    strsum(&stream, &inb, NULL, &outb, NULL);
    CHECK(inb == 8 && outb == 0);
    /* pinned current behaviour (kept, display only): reopen retains the last
     * read time. Writes do not update it while writeserial returns 0 (#343). */
    for (attempt = 0; attempt < 5; attempt++) {
        CHECK(write(master, "reopened", 8) == 8);
        activity = stream_bytes(&stream, "reopened", 8);
        strclose(&stream);
        status(&stream, 0, "");
        CHECK(stropen(&stream, STR_SERIAL, STR_MODE_RW, path));
        if (recent_reopen_status(&stream, &activity, dev, NULL)) break;
    }
    require_recent_reopen(attempt);
    CHECK(write(master, "after reopen", 12) == 12);
    stream_bytes(&stream, "after reopen", 12);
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
    CHECK(!stropen(&stream, STR_SERIAL, STR_MODE_RW, "null/mrtk-test-missing:115200:8:n:1"));
    CHECK(strstat(&stream, message) == -1);
    matches(message, "^/dev/null/mrtk-test-missing open error \\([0-9]+\\)$");
    CHECK(!stream.port);
    strclose(&stream);
    close(slave);
    close(master);
}

static void forward(void) {
    stream_t stream;
    int slave, master, port, peer = -1, attempt;
    char name[128], path[256];
    master = pty(name, sizeof(name), &slave);
    strinit(&stream);
    for (attempt = 0; attempt < 5; attempt++) {
        struct sockaddr_in addr;
        int error;
        port = free_port(SOCK_STREAM);
        snprintf(path, sizeof(path), "%s:115200:8:n:1#%d", name, port);
        CHECK(stropen(&stream, STR_SERIAL, STR_MODE_RW, path));
        addr = loopback(port);
        peer = socket(AF_INET, SOCK_STREAM, 0);
        CHECK(peer >= 0);
        if (connect(peer, (struct sockaddr*)&addr, sizeof(addr)) == 0) break;
        error = errno;
        close(peer);
        peer = -1;
        strclose(&stream);
        /* openserial hides its nested TCP bind failure; refusal is the only
         * observable allocation race for which this case retries a new port. */
        CHECK(error == ECONNREFUSED);
    }
    CHECK(peer >= 0);
    nonblocking(peer);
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
    else if (!strcmp(argv[1], "read_flags"))
        open_flags(STR_MODE_R, O_RDONLY);
    else if (!strcmp(argv[1], "write_flags"))
        open_flags(STR_MODE_W, O_WRONLY);
    else if (!strcmp(argv[1], "readwrite_flags"))
        open_flags(STR_MODE_RW, O_RDWR);
    else if (!strcmp(argv[1], "status"))
        extended_status();
    else if (!strcmp(argv[1], "device_loss"))
        device_loss();
    else
        CHECK(0);
    report_metrics();
    return 0;
}
