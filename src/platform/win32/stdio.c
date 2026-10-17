/* SPDX-License-Identifier: BSD-2-Clause */
#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdlib.h>
#include <windows.h>

#include "plat_stdio.h"

/* This UCRT function is exported by the MinGW import library but absent from
 * some MinGW stdlib headers. Its documented declaration is:
 * https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/set-invalid-parameter-handler-set-thread-local-invalid-parameter-handler
 */
_CRTIMP _invalid_parameter_handler __cdecl _set_thread_local_invalid_parameter_handler(
    _invalid_parameter_handler handler);

static void __cdecl invalid_descriptor(const wchar_t* expression, const wchar_t* function, const wchar_t* file,
                                       unsigned line, uintptr_t reserved) {
    (void)expression;
    (void)function;
    (void)file;
    (void)line;
    (void)reserved;
}

int plat_stdin_read(void* buf, int size) {
    DWORD type, available, count, mode;
    HANDLE input;
    _invalid_parameter_handler previous;
    if (size <= 0) return 0;
    /* A closed CRT descriptor invokes the invalid-parameter handler before
     * returning -1. Scope the handler to this thread and restore it immediately:
     * https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/get-osfhandle
     * https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/set-invalid-parameter-handler-set-thread-local-invalid-parameter-handler
     */
    previous = _set_thread_local_invalid_parameter_handler(invalid_descriptor);
    input = (HANDLE)_get_osfhandle(0);
    _set_thread_local_invalid_parameter_handler(previous);
    if (input == NULL || input == INVALID_HANDLE_VALUE || input == (HANDLE)(intptr_t)-2) return -1;
    /* Classify the CRT's handle, rather than GetStdHandle, which can refer to
     * a different object after descriptor redirection:
     * https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-getfiletype */
    type = GetFileType(input);
    if (type == FILE_TYPE_PIPE) {
        /* Read only available bytes; an empty open pipe is not EOF. A broken
         * pipe fails PeekNamedPipe and is EOF under this contract. One reader
         * prevents another read from consuming the bytes between these calls:
         * https://learn.microsoft.com/en-us/windows/win32/api/namedpipeapi/nf-namedpipeapi-peeknamedpipe */
        if (!PeekNamedPipe(input, NULL, 0, NULL, &available, NULL)) return -1;
        if (!available) return 0;
        if (available < (DWORD)size) size = (int)available;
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
    if (!ReadFile(input, buf, (DWORD)size, &count, NULL)) {
        return GetLastError() == ERROR_MORE_DATA && count ? (int)count : -1;
    }
    if (!count) return -1;
    return (int)count;
}

void plat_stdio_binary(void) {
    /* Binary mode disables CRLF and control-Z translation in C stdio:
     * https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/setmode */
    _invalid_parameter_handler previous = _set_thread_local_invalid_parameter_handler(invalid_descriptor);
    _setmode(0, _O_BINARY);
    _setmode(1, _O_BINARY);
    _set_thread_local_invalid_parameter_handler(previous);
}
