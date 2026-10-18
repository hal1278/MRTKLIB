/* SPDX-License-Identifier: BSD-2-Clause */
/* Run: serial_check <port> <brate> [<seconds> [<hex bytes to send> [<hex prefix to expect>]]]
 * Ports use their normal name, such as ttyUSB0 or COM6. Settings are 8:N:1
 * without flow control; seconds defaults to 3. Quote space-separated hex bytes.
 * Open results include the native error number. Each read window prints its
 * byte count and first 64 bytes. An expected prefix may occur anywhere in the
 * input, including across reads. Zero received bytes is permitted without an
 * expected prefix. Reopen checks immediate reuse of the device. The final
 * zero-byte flood reports queue acceptance and the elapsed close time; it may
 * be inappropriate for devices whose protocol assigns meaning to zero bytes.
 * Exit 0 means open, reopen, requested output and any expected reply succeeded; 1 means a device
 * or reply check failed; 2 means invalid command-line arguments.
 */
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plat_serial.h"
#include "plat_time.h"

static unsigned char* hex_bytes(const char* text, int* count) {
    unsigned char* bytes = (unsigned char*)malloc(strlen(text) / 2 + 1);
    int high = -1, digit;
    *count = 0;
    if (!bytes) return NULL;
    while (*text) {
        unsigned char c = (unsigned char)*text++;
        if (isspace(c)) continue;
        if (c >= '0' && c <= '9')
            digit = c - '0';
        else if (c >= 'a' && c <= 'f')
            digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            digit = c - 'A' + 10;
        else {
            free(bytes);
            return NULL;
        }
        if (high < 0)
            high = digit;
        else {
            bytes[(*count)++] = (unsigned char)(high * 16 + digit);
            high = -1;
        }
    }
    if (high >= 0 || !*count) {
        free(bytes);
        return NULL;
    }
    return bytes;
}

static int read_window(plat_serial_t* serial, uint32_t duration, const unsigned char* prefix, int prefix_size) {
    unsigned char buffer[4096], first[64];
    unsigned char* tail = prefix_size ? (unsigned char*)malloc((size_t)prefix_size) : NULL;
    int captured = 0, filled = 0, found = !prefix_size, failed = 0;
    uint64_t total = 0;
    uint32_t start = plat_tickget();
    if (prefix_size && !tail) return 0;
    while ((uint32_t)(plat_tickget() - start) < duration) {
        int n = plat_serial_read(serial, buffer, sizeof(buffer));
        if (n < 0) {
            puts("read failed");
            failed = 1;
            break;
        }
        for (int i = 0; i < n; i++) {
            if (captured < (int)sizeof(first)) first[captured++] = buffer[i];
            if (prefix_size) {
                if (filled == prefix_size) {
                    memmove(tail, tail + 1, (size_t)prefix_size - 1);
                    filled--;
                }
                tail[filled++] = buffer[i];
                if (filled == prefix_size && !memcmp(tail, prefix, (size_t)prefix_size)) found = 1;
            }
        }
        total += (unsigned)n;
        if (!n) plat_sleepms(1);
    }
    printf("read bytes=%" PRIu64 " first=", total);
    for (int i = 0; i < captured; i++) printf("%s%02X", i ? " " : "", first[i]);
    putchar('\n');
    if (prefix_size) printf("expected reply prefix: %s\n", found ? "received" : "not received");
    free(tail);
    return !failed && found;
}

static plat_serial_t* open_device(const char* path, plat_serial_params_t* params) {
    plat_serial_t* serial = NULL;
    int error = 0, result = plat_serial_open(&serial, path, params, &error);
    printf("open result=%d system_error=%d\n", result, error);
    return serial;
}

int main(int argc, char** argv) {
    plat_serial_params_t params = {0, 8, 'N', 1, 0, 1, 1, 32768};
    plat_serial_t* serial;
    unsigned char *send = NULL, *prefix = NULL, flood[32768] = {0};
    char path[128], *end;
    long brate, seconds = 3;
    int send_size = 0, prefix_size = 0, sent = 0, result;
    uint32_t start;
    if (argc < 3 || argc > 6) goto usage;
    errno = 0;
    brate = strtol(argv[2], &end, 10);
    if (errno == ERANGE || *end || brate <= 0 || brate > INT_MAX) goto usage;
    params.brate = (int)brate;
    if (argc > 3) {
        errno = 0;
        seconds = strtol(argv[3], &end, 10);
        if (errno == ERANGE || *end || seconds <= 0 || seconds > INT_MAX / 1000) goto usage;
    }
    if (argc > 4 && !(send = hex_bytes(argv[4], &send_size))) goto usage;
    if (argc > 5 && !(prefix = hex_bytes(argv[5], &prefix_size))) goto usage;
    if (plat_serial_device_path(path, sizeof(path), argv[1]) < 0) goto usage;
    printf("device=%s brate=%d\n", path, params.brate);
    serial = open_device(path, &params);
    if (!serial) {
        free(send);
        free(prefix);
        return 1;
    }
    start = plat_tickget();
    while (sent < send_size) {
        int n = plat_serial_write(serial, send + sent, send_size - sent);
        if (n < 0) break;
        sent += n;
        if ((uint32_t)(plat_tickget() - start) >= (uint32_t)seconds * 1000) break;
        if (!n) plat_sleepms(1);
    }
    if (send) printf("send accepted=%d requested=%d\n", sent, send_size);
    result = read_window(serial, (uint32_t)seconds * 1000, prefix, prefix_size) && sent == send_size;
    plat_serial_close(serial);
    puts("immediate reopen:");
    serial = open_device(path, &params);
    if (!serial) {
        free(send);
        free(prefix);
        return 1;
    }
    result = read_window(serial, (uint32_t)seconds * 1000, NULL, 0) && result;
    printf("zero-byte flood accepted=%d capacity=%d\n", plat_serial_write(serial, flood, sizeof(flood)),
           params.buffsize);
    start = plat_tickget();
    plat_serial_close(serial);
    printf("close elapsed_ms=%" PRIu32 "\n", (uint32_t)(plat_tickget() - start));
    free(send);
    free(prefix);
    return result ? 0 : 1;
usage:
    free(send);
    free(prefix);
    fprintf(stderr, "usage: serial_check <port> <brate> [<seconds> [<hex bytes to send> [<hex prefix to expect>]]]\n");
    return 2;
}
