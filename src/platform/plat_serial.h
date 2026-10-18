/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef MRTK_PLAT_SERIAL_H
#define MRTK_PLAT_SERIAL_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct plat_serial plat_serial_t;

typedef struct {
    int brate;    /* Bit rate (bit/s). */
    int bsize;    /* 7 selects seven data bits; otherwise eight. */
    char parity;  /* Upper-case O or E selects odd or even; otherwise none. */
    int stopb;    /* 2 selects two stop bits; otherwise one. */
    int fctr;     /* Nonzero selects RTS/CTS flow control ("rts" in the path). */
    int read;     /* Nonzero requests read access. */
    int write;    /* Nonzero requests write access; neither means read only. */
    int buffsize; /* Buffered output capacity in bytes; POSIX ignores it. */
} plat_serial_params_t;

#define PLAT_SERIAL_FAILED (-1)
#define PLAT_SERIAL_UNSUPPORTED_RATE (-2)

/**
 * @brief Build the device path used for opening a serial port and in messages.
 * @param[out] path Destination buffer.
 * @param[in] size Buffer size in bytes, including the terminating null.
 * @param[in] port Port name without the device prefix.
 * @return Zero on success, -1 when size is less than six.
 * @note POSIX prefixes /dev/; Windows prefixes \\.\ so COM10 and higher work.
 *       At most size - 6 port-name characters are copied on
 *       either system, preserving the stream's existing truncation rule.
 */
int plat_serial_device_path(char* path, int size, const char* port);

/**
 * @brief Open a serial device without waiting for input or output.
 * @param[out] serial Backend-owned device on success, NULL on failure.
 * @param[in] path Device path from plat_serial_device_path().
 * @param[in] params Parsed settings and requested access.
 * @param[out] error System error number when PLAT_SERIAL_FAILED is returned:
 *                  POSIX errno or Windows GetLastError(); numbers differ.
 * @return Zero on success, PLAT_SERIAL_UNSUPPORTED_RATE when the rate cannot
 *         be selected, or PLAT_SERIAL_FAILED for another failure.
 * @note Unsupported rates are rejected before opening the device. POSIX needs
 *       a matching baud constant; Windows rejects non-positive rates and lets
 *       the driver handle positive rates. POSIX uses O_NOCTTY | O_NONBLOCK.
 * @note Settings failures deliberately do not fail the open: POSIX ignores
 *       tcgetattr/tcsetattr errors and preserves its ORed c_cflag settings;
 *       Windows ignores GetCommState/SetCommState errors for device compatibility.
 */
int plat_serial_open(plat_serial_t** serial, const char* path, const plat_serial_params_t* params, int* error);

/**
 * @brief Read available serial data without waiting, including during output.
 * @param[in] serial Open device.
 * @param[out] buf Destination for up to size bytes.
 * @param[in] size Non-negative maximum byte count.
 * @return Bytes read (> 0), zero for no data, or a negative value on failure.
 *         Would-block and interrupted calls return zero.
 * @note Windows uses overlapped I/O with separate read/write requests and a
 *       device-owned 4096-byte read buffer. It polls completion without waiting;
 *       a pending write cannot hold a read behind it.
 */
int plat_serial_read(plat_serial_t* serial, void* buf, int size);

/**
 * @brief Accept serial output without blocking the caller.
 * @param[in] serial Open device.
 * @param[in] buf Bytes to send.
 * @param[in] size Non-negative byte count.
 * @return Bytes accepted (0 through size), or a negative value on failure.
 *         Would-block and interrupted calls accept zero bytes.
 * @note POSIX writes directly. Windows buffers at least 4096 bytes, using
 *       buffsize when larger; a device write failure is sticky and makes
 *       later writes fail.
 */
int plat_serial_write(plat_serial_t* serial, const void* buf, int size);

/**
 * @brief Close a device, releasing all of its backend resources.
 * @param[in] serial Open device, or NULL to do nothing.
 * @note The port can be opened again immediately on return. POSIX closes
 *       directly; buffered output on Windows has a bounded drain before any
 *       remaining output is cancelled and discarded. No device worker survives.
 * @note Windows stops draining after 1000 ms without progress or 10000 ms in
 *       total, whichever comes first. Each device write returns after at most
 *       100 ms with what it sent, so a slow line still shows progress.
 *       Cancellation and thread join finish before freeing storage. These
 *       limits bound draining under flow control; Windows gives no hard time
 *       bound for a driver to acknowledge cancellation or for scheduling:
 *       https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-cancelioex
 */
void plat_serial_close(plat_serial_t* serial);

/**
 * @brief Return a device identifier for traces and extended stream status.
 * @param[in] serial Open device.
 * @return POSIX descriptor, or the Windows handle value as an int.
 * @note The value is for display only. Microsoft states that 64-bit Windows
 *       uses 32-bit handles for interoperability, with only the lower 32 bits
 *       significant (its examples are window and GDI handles):
 *       https://learn.microsoft.com/en-us/windows/win32/winprog64/interprocess-communication
 */
int plat_serial_id(const plat_serial_t* serial);

#ifdef __cplusplus
}
#endif

#endif /* MRTK_PLAT_SERIAL_H */
