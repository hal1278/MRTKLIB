/* SPDX-License-Identifier: BSD-2-Clause */
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>

#include "plat_serial.h"
#include "plat_time.h"
#include "test_support.h"

static int descriptors(void) {
    int count = 0;
    for (int fd = 0; fd < FD_SETSIZE; fd++) count += fcntl(fd, F_GETFD) >= 0;
    return count;
}

int main(void) {
    plat_serial_t* serial = NULL;
    plat_serial_params_t params = {115200, 8, 'N', 1, 0, 1, 1, 32768};
    char path[128], small[10], bytes[4] = {0};
    int master, error, before, total, n;
    uint32_t start;
    CHECK(plat_serial_device_path(path, sizeof(path), "ttyUSB0") == 0 && !strcmp(path, "/dev/ttyUSB0"));
    CHECK(plat_serial_device_path(small, sizeof(small), "abcdefgh") == 0 && !strcmp(small, "/dev/abcd"));
    CHECK(plat_serial_device_path(small, 5, "x") == -1);
    master = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    CHECK(master >= 0 && grantpt(master) == 0 && unlockpt(master) == 0);
    CHECK(ptsname(master) != NULL);
    snprintf(path, sizeof(path), "%s", ptsname(master));
    CHECK(plat_serial_open(&serial, path, &params, &error) == 0);
    CHECK(plat_serial_id(serial) >= 0 && plat_serial_read(serial, bytes, sizeof(bytes)) == 0);
    CHECK(write(master, "abc", 3) == 3);
    start = plat_tickget();
    for (total = 0; total < 3; total += n) {
        n = plat_serial_read(serial, bytes + total, 3 - total);
        CHECK(n >= 0 && (uint32_t)(plat_tickget() - start) < 2000);
        if (!n) plat_sleepms(1);
    }
    CHECK(!memcmp(bytes, "abc", 3));
    CHECK(plat_serial_write(serial, "xyz", 3) == 3);
    start = plat_tickget();
    for (total = 0; total < 3;) {
        n = (int)read(master, bytes + total, 3 - total);
        CHECK(n >= 0 || errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
        if (n > 0) total += n;
        CHECK((uint32_t)(plat_tickget() - start) < 2000);
        if (n <= 0) plat_sleepms(1);
    }
    CHECK(!memcmp(bytes, "xyz", 3));
    plat_serial_close(serial);
    CHECK(plat_serial_open(&serial, path, &params, &error) == 0);
    plat_serial_close(serial);
    params.brate = 12345;
    before = descriptors();
    CHECK(plat_serial_open(&serial, path, &params, &error) == PLAT_SERIAL_UNSUPPORTED_RATE);
    CHECK(serial == NULL && descriptors() == before);
    CHECK(close(master) == 0);
    puts("serial path, pseudo-terminal I/O, immediate reopen and unsupported rate: passed");
    return 0;
}
