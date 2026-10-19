/* SPDX-License-Identifier: BSD-2-Clause */
#include <string.h>
#include <windows.h>

#include "plat_serial.h"
#include "test_support.h"

int main(void) {
    plat_serial_t* serial = NULL;
    plat_serial_params_t params = {0, 8, 'N', 1, 0, 1, 1, 32768};
    char path[128], small[10];
    int error = 0;
    CHECK(plat_serial_device_path(path, sizeof(path), "COM10") == 0 && !strcmp(path, "\\\\.\\COM10"));
    CHECK(plat_serial_device_path(small, sizeof(small), "abcdefgh") == 0 && !strcmp(small, "\\\\.\\abcd"));
    CHECK(plat_serial_device_path(small, 5, "x") == -1);
    CHECK(plat_serial_open(&serial, path, &params, &error) == PLAT_SERIAL_UNSUPPORTED_RATE);
    params.brate = -1;
    CHECK(plat_serial_open(&serial, path, &params, &error) == PLAT_SERIAL_UNSUPPORTED_RATE);
    params.brate = 115200;
    CHECK(plat_serial_device_path(path, sizeof(path), "mrtk-test-missing-port") == 0);
    CHECK(plat_serial_open(&serial, path, &params, &error) == PLAT_SERIAL_FAILED);
    /* OPEN_EXISTING reports ERROR_FILE_NOT_FOUND for a missing device:
     * https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilea */
    printf("missing serial device error=%d (expected %lu)\n", error, (unsigned long)ERROR_FILE_NOT_FOUND);
    CHECK(error == ERROR_FILE_NOT_FOUND && serial == NULL);
    puts("serial namespace, truncation and unsupported rates: passed");
    return 0;
}
