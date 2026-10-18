/* SPDX-License-Identifier: BSD-2-Clause */
#include <fcntl.h>
#include <io.h>
#include <windows.h>

#include "plat_stdio.h"

int plat_stdin_read(void* buff, int nmax) {
    DWORD type, available, count, mode;
    HANDLE input;
    if (nmax <= 0) return 0;
    /* The process standard input. A console program does not redirect it
     * itself, and the C runtime keeps it in step with descriptor 0 in console
     * programs (observed with _dup2 and _close), so this is also C stdio's
     * standard input. A missing handle is NULL or INVALID_HANDLE_VALUE:
     * https://learn.microsoft.com/en-us/windows/console/getstdhandle */
    input = GetStdHandle(STD_INPUT_HANDLE);
    if (input == NULL || input == INVALID_HANDLE_VALUE) return -1;
    /* https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-getfiletype */
    type = GetFileType(input);
    if (type == FILE_TYPE_PIPE) {
        /* Read only available bytes; an empty open pipe is not EOF. A broken
         * pipe fails PeekNamedPipe and is EOF under this contract. One reader
         * prevents another read from consuming the bytes between these calls:
         * https://learn.microsoft.com/en-us/windows/win32/api/namedpipeapi/nf-namedpipeapi-peeknamedpipe */
        if (!PeekNamedPipe(input, NULL, 0, NULL, &available, NULL)) return -1;
        if (!available) return 0;
        if (available < (DWORD)nmax) nmax = (int)available;
    } else if (type == FILE_TYPE_CHAR) {
        /* A console reports a mode; leave its input to the console feature.
         * Other character devices, including NUL, use ReadFile:
         * https://learn.microsoft.com/en-us/windows/console/getconsolemode */
        if (GetConsoleMode(input, &mode)) return 0;
    } else if (type != FILE_TYPE_DISK) {
        return -1;
    }
    /* A successful zero-byte disk/device read denotes EOF here:
     * https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-readfile
     * A message-mode pipe fails a partial read with ERROR_MORE_DATA after
     * transferring the bytes; the rest of the message stays readable:
     * https://learn.microsoft.com/en-us/windows/win32/ipc/named-pipe-type-read-and-wait-modes */
    if (!ReadFile(input, buff, (DWORD)nmax, &count, NULL)) {
        return GetLastError() == ERROR_MORE_DATA && count ? (int)count : -1;
    }
    if (!count) return -1;
    return (int)count;
}

static int valid(DWORD which) {
    HANDLE handle = GetStdHandle(which);
    return handle != NULL && handle != INVALID_HANDLE_VALUE;
}

void plat_stdio_binary(void) {
    /* Binary mode disables CRLF and control-Z translation in C stdio. A
     * missing standard handle has no descriptor, and _setmode would invoke the
     * invalid-parameter handler for it:
     * https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/setmode */
    if (valid(STD_INPUT_HANDLE)) _setmode(0, _O_BINARY);
    if (valid(STD_OUTPUT_HANDLE)) _setmode(1, _O_BINARY);
}
