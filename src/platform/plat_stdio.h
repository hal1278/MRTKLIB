/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef MRTK_PLAT_STDIO_H
#define MRTK_PLAT_STDIO_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Read standard input without waiting for data.
 * @param[out] buf Destination for up to size bytes.
 * @param[in] size Maximum byte count; zero or negative values return zero.
 * @return Bytes read (> 0), zero for no data, or -1 for end of file or an error,
 *         including invalid standard input. Would-block and interrupted calls
 *         return zero.
 * @note Uses descriptor 0, matching C stdio's standard input. Only one reader
 *       may read at a time; this layer does not count or coordinate readers.
 * @note POSIX polls with a zero timeout before reading. Windows supports pipes
 *       and files; console input returns no data and is left unread.
 */
int plat_stdin_read(void* buf, int size);

/**
 * @brief Switch standard input and output to binary mode before any I/O.
 * @note POSIX does nothing. Windows disables CRLF and control-Z translation on
 *       descriptors 0 and 1; standard output writes LF without adding CR.
 */
void plat_stdio_binary(void);

#ifdef __cplusplus
}
#endif

#endif /* MRTK_PLAT_STDIO_H */
