/* SPDX-License-Identifier: BSD-2-Clause */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "plat_serial.h"

#define SERIAL_CHUNK 4096
/* Close drains the buffered output until it is empty, no byte has gone out for
 * SERIAL_STALL_MS (flow control holds the line or the device is gone), or
 * SERIAL_DRAIN_MS have passed. 10 s sends the largest receiver command buffer
 * (MAXRCVCMD, 4096 bytes) at 4800 bit/s and above. Each device write returns
 * after SERIAL_WRITE_TIMEOUT_MS with what it sent, so progress is recorded
 * several times within the stall limit even when one chunk takes longer than
 * that to send (a 4096-byte chunk takes about 4.3 s at 9600 bit/s). */
#define SERIAL_STALL_MS 1000
#define SERIAL_DRAIN_MS 10000
#define SERIAL_WRITE_TIMEOUT_MS 100

struct plat_serial {
    HANDLE dev, worker, work, closing_event;
    CRITICAL_SECTION lock;
    OVERLAPPED rx, tx;
    unsigned char *queue, received[SERIAL_CHUNK], sending[SERIAL_CHUNK];
    int capacity, head, count, failed, closing, rx_pending;
    DWORD rx_count, rx_offset;
    ULONGLONG close_start, last_progress;
};

int plat_serial_device_path(char* path, int size, const char* port) {
    if (size < 6) return -1;
    /* The device namespace also supports COM10 and higher:
     * https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilea */
    sprintf(path, "\\\\.\\%.*s", size - 6, port);
    return 0;
}

static DWORD drain_wait(plat_serial_t* serial) {
    ULONGLONG now, total, idle;
    DWORD wait = INFINITE;
    EnterCriticalSection(&serial->lock);
    if (serial->closing) {
        /* Sample after acquiring the timestamps: close may just have started
         * on another thread. GetTickCount64 measures elapsed uptime:
         * https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-gettickcount64 */
        now = GetTickCount64();
        total = now - serial->close_start;
        idle = now - serial->last_progress;
        wait = total >= SERIAL_DRAIN_MS || idle >= SERIAL_STALL_MS
                   ? 0
                   : (DWORD)((SERIAL_DRAIN_MS - total < SERIAL_STALL_MS - idle) ? SERIAL_DRAIN_MS - total
                                                                                : SERIAL_STALL_MS - idle);
    }
    LeaveCriticalSection(&serial->lock);
    return wait;
}

static DWORD WINAPI serial_writer(void* argument) {
    plat_serial_t* serial = argument;
    for (;;) {
        DWORD sent = 0, wait_result;
        int count, first, closing;
        BOOL complete;
        EnterCriticalSection(&serial->lock);
        count = serial->count < SERIAL_CHUNK ? serial->count : SERIAL_CHUNK;
        closing = serial->closing;
        first = serial->capacity - serial->head;
        if (first > count) first = count;
        memcpy(serial->sending, serial->queue + serial->head, (size_t)first);
        memcpy(serial->sending + first, serial->queue, (size_t)(count - first));
        LeaveCriticalSection(&serial->lock);
        if (!count) {
            if (closing) break;
            WaitForSingleObject(serial->work, INFINITE);
            continue;
        }
        if (!drain_wait(serial)) break;
        {
            HANDLE event = serial->tx.hEvent;
            serial->tx = (OVERLAPPED){0};
            serial->tx.hEvent = event;
            ResetEvent(event);
        }
        complete = WriteFile(serial->dev, serial->sending, (DWORD)count, &sent, &serial->tx);
        if (!complete && GetLastError() == ERROR_IO_PENDING) {
            for (;;) {
                DWORD wait = drain_wait(serial);
                HANDLE events[] = {serial->tx.hEvent, serial->closing_event};
                if (!wait) {
                    /* Cancellation does not complete the request itself. Do
                     * not reuse its buffer or OVERLAPPED until acknowledged:
                     * https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-cancelioex */
                    CancelIoEx(serial->dev, &serial->tx);
                    GetOverlappedResult(serial->dev, &serial->tx, &sent, TRUE);
                    return 0;
                }
                wait_result = wait == INFINITE ? WaitForMultipleObjects(2, events, FALSE, INFINITE)
                                               : WaitForSingleObject(serial->tx.hEvent, wait);
                if (wait_result == WAIT_OBJECT_0) {
                    complete = GetOverlappedResult(serial->dev, &serial->tx, &sent, FALSE);
                    break;
                }
                if (wait_result == WAIT_FAILED) {
                    CancelIoEx(serial->dev, &serial->tx);
                    GetOverlappedResult(serial->dev, &serial->tx, &sent, TRUE);
                    complete = FALSE;
                    break;
                }
            }
        }
        EnterCriticalSection(&serial->lock);
        if (!complete) serial->failed = 1;
        if (sent > 0) {
            serial->head = (int)(((size_t)serial->head + sent) % serial->capacity);
            serial->count -= (int)sent;
            serial->last_progress = GetTickCount64();
        }
        LeaveCriticalSection(&serial->lock);
        if (!complete) break;
    }
    return 0;
}

static void release_serial(plat_serial_t* serial) {
    if (serial->dev != INVALID_HANDLE_VALUE) CloseHandle(serial->dev);
    if (serial->worker) CloseHandle(serial->worker);
    if (serial->work) CloseHandle(serial->work);
    if (serial->closing_event) CloseHandle(serial->closing_event);
    if (serial->rx.hEvent) CloseHandle(serial->rx.hEvent);
    if (serial->tx.hEvent) CloseHandle(serial->tx.hEvent);
    DeleteCriticalSection(&serial->lock);
    free(serial->queue);
    free(serial);
}

int plat_serial_open(plat_serial_t** out, const char* path, const plat_serial_params_t* params, int* error) {
    plat_serial_t* serial;
    DWORD access = 0;
    DCB settings = {0};
    COMMTIMEOUTS timeouts = {0};
    *out = NULL;
    if (params->baud <= 0) return PLAT_SERIAL_UNSUPPORTED_RATE;
    serial = (plat_serial_t*)calloc(1, sizeof(*serial));
    if (!serial) {
        *error = ERROR_NOT_ENOUGH_MEMORY;
        return PLAT_SERIAL_FAILED;
    }
    serial->dev = INVALID_HANDLE_VALUE;
    InitializeCriticalSection(&serial->lock);
    if (params->read || !params->write) access |= GENERIC_READ;
    if (params->write) access |= GENERIC_WRITE;
    /* Without OVERLAPPED, Windows serializes reads behind writes, even when
     * separate OVERLAPPED structures are passed. Exclusive OPEN_EXISTING is
     * required for communication resources:
     * https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilea */
    serial->dev = CreateFileA(path, access, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (serial->dev == INVALID_HANDLE_VALUE) goto failed;
    settings.DCBlength = sizeof(settings);
    GetCommState(serial->dev, &settings);
    /* Set all raw-mode and handshake fields; retain the historical tolerance
     * of devices that reject settings. fBinary must be TRUE on Windows:
     * https://learn.microsoft.com/en-us/windows/win32/api/winbase/ns-winbase-dcb
     * https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-setcommstate */
    settings.DCBlength = sizeof(settings);
    settings.BaudRate = (DWORD)params->baud;
    settings.ByteSize = params->bits == 7 ? 7 : 8;
    settings.Parity = params->parity == 'O' ? ODDPARITY : params->parity == 'E' ? EVENPARITY : NOPARITY;
    settings.StopBits = params->stop_bits == 2 ? TWOSTOPBITS : ONESTOPBIT;
    settings.fBinary = TRUE;
    settings.fParity = settings.Parity != NOPARITY;
    settings.fOutxCtsFlow = !!params->rts_cts;
    settings.fOutxDsrFlow = FALSE;
    settings.fDtrControl = DTR_CONTROL_ENABLE;
    settings.fDsrSensitivity = FALSE;
    settings.fTXContinueOnXoff = TRUE;
    settings.fOutX = settings.fInX = settings.fErrorChar = settings.fNull = FALSE;
    settings.fRtsControl = params->rts_cts ? RTS_CONTROL_HANDSHAKE : RTS_CONTROL_ENABLE;
    settings.fAbortOnError = FALSE;
    settings.fDummy2 = 0;
    settings.wReserved = settings.wReserved1 = 0;
    settings.XonLim = settings.XoffLim = 0;
    settings.XonChar = 0x11;
    settings.XoffChar = 0x13;
    settings.ErrorChar = settings.EofChar = settings.EvtChar = 0;
    SetCommState(serial->dev, &settings);
    /* MAXDWORD/0/0 reads return immediately, even with no bytes. A finite
     * write timeout permits flow-control stalls to complete without progress:
     * https://learn.microsoft.com/en-us/windows/win32/api/winbase/ns-winbase-commtimeouts */
    timeouts.ReadIntervalTimeout = MAXDWORD;
    timeouts.WriteTotalTimeoutConstant = SERIAL_WRITE_TIMEOUT_MS;
    if (!SetCommTimeouts(serial->dev, &timeouts)) goto failed;
    /* Discard both directions, matching the POSIX input/output flush:
     * https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-purgecomm */
    PurgeComm(serial->dev, PURGE_RXABORT | PURGE_TXABORT | PURGE_RXCLEAR | PURGE_TXCLEAR);
    serial->capacity = params->write_buffer < SERIAL_CHUNK ? SERIAL_CHUNK : params->write_buffer;
    serial->queue = (unsigned char*)malloc((size_t)serial->capacity);
    if (!serial->queue) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto failed;
    }
    serial->work = CreateEvent(NULL, FALSE, FALSE, NULL);
    if (!serial->work) goto failed;
    serial->closing_event = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (!serial->closing_event) goto failed;
    serial->rx.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (!serial->rx.hEvent) goto failed;
    serial->tx.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (!serial->tx.hEvent) goto failed;
    /* An idle writer sleeps on work; close wakes it. It never polls a timer:
     * https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-createthread
     * https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-createeventa */
    serial->worker = CreateThread(NULL, 0, serial_writer, serial, 0, NULL);
    if (!serial->worker) goto failed;
    *out = serial;
    return 0;
failed:
    *error = (int)GetLastError();
    release_serial(serial);
    return PLAT_SERIAL_FAILED;
}

int plat_serial_read(plat_serial_t* serial, void* buf, int size) {
    DWORD count;
    if (size <= 0) return 0;
    if (!serial->rx_count) {
        if (!serial->rx_pending) {
            HANDLE event = serial->rx.hEvent;
            serial->rx = (OVERLAPPED){0};
            serial->rx.hEvent = event;
            ResetEvent(event);
            /* Device-owned storage survives a pending read after this call:
             * https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-readfile */
            if (ReadFile(serial->dev, serial->received, (DWORD)(size < SERIAL_CHUNK ? size : SERIAL_CHUNK), &count,
                         &serial->rx)) {
                serial->rx_count = count;
            } else if (GetLastError() == ERROR_IO_PENDING) {
                serial->rx_pending = 1;
            } else {
                return -1;
            }
        }
        if (serial->rx_pending) {
            /* FALSE polls completion; ERROR_IO_INCOMPLETE leaves the request
             * and its storage live for the next call:
             * https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-getoverlappedresult */
            if (!GetOverlappedResult(serial->dev, &serial->rx, &count, FALSE)) {
                if (GetLastError() == ERROR_IO_INCOMPLETE) return 0;
                serial->rx_pending = 0;
                return -1;
            }
            serial->rx_pending = 0;
            serial->rx_count = count;
        }
        serial->rx_offset = 0;
    }
    count = serial->rx_count < (DWORD)size ? serial->rx_count : (DWORD)size;
    memcpy(buf, serial->received + serial->rx_offset, count);
    serial->rx_offset += count;
    serial->rx_count -= count;
    return (int)count;
}

int plat_serial_write(plat_serial_t* serial, const void* buf, int size) {
    int count, tail, first;
    EnterCriticalSection(&serial->lock);
    if (serial->failed || serial->closing) {
        LeaveCriticalSection(&serial->lock);
        return -1;
    }
    if (size <= 0) {
        LeaveCriticalSection(&serial->lock);
        return 0;
    }
    count = serial->capacity - serial->count;
    if (count > size) count = size;
    tail = (int)(((size_t)serial->head + serial->count) % serial->capacity);
    first = serial->capacity - tail;
    if (first > count) first = count;
    memcpy(serial->queue + tail, buf, (size_t)first);
    memcpy(serial->queue, (const unsigned char*)buf + first, (size_t)(count - first));
    serial->count += count;
    LeaveCriticalSection(&serial->lock);
    SetEvent(serial->work);
    return count;
}

void plat_serial_close(plat_serial_t* serial) {
    DWORD count;
    if (!serial) return;
    EnterCriticalSection(&serial->lock);
    serial->closing = 1;
    serial->close_start = serial->last_progress = GetTickCount64();
    LeaveCriticalSection(&serial->lock);
    SetEvent(serial->closing_event);
    SetEvent(serial->work);
    /* A thread handle becomes signalled only after it has stopped, so the
     * device storage cannot be released while the worker still uses it:
     * https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-waitforsingleobject */
    WaitForSingleObject(serial->worker, INFINITE);
    if (serial->rx_pending) {
        CancelIoEx(serial->dev, &serial->rx);
        GetOverlappedResult(serial->dev, &serial->rx, &count, TRUE);
    }
    release_serial(serial);
}

int plat_serial_id(const plat_serial_t* serial) { return (int)(intptr_t)serial->dev; }
