/* SPDX-License-Identifier: BSD-2-Clause */
#include "plat_serial.h"
#include "stdio_test_support.h"

int main(void) {
    plat_serial_t* serial = NULL;
    plat_serial_params_t params = {9600, 8, 'N', 1, 0, 1, 1, 32768};
    char path[128];
    int error = 0;
    CHECK(plat_serial_device_path(path, sizeof(path), "mrtk-test-missing-port") == 0);
    CHECK(plat_serial_open(&serial, path, &params, &error) == PLAT_SERIAL_FAILED);
    CHECK(serial == NULL && error != 0);
    plat_serial_close(NULL);
    printf("missing serial device: error=%d; NULL close: passed\n", error);
    return 0;
}
