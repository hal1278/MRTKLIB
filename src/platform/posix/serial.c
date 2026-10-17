/* SPDX-License-Identifier: BSD-2-Clause */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#define __USE_MISC
#ifndef CRTSCTS
#define CRTSCTS 020000000000
#endif
#include <errno.h>
#include <termios.h>

#include "plat_serial.h"

struct plat_serial {
    int dev;
};

int plat_serial_device_path(char* path, int size, const char* port) {
    if (size < 6) {
        return -1;
    }
    sprintf(path, "/dev/%.*s", size - 6, port);
    return 0;
}

int plat_serial_open(plat_serial_t** out, const char* path, const plat_serial_params_t* params, int* error) {
    const int br[] = {300,
                      600,
                      1200,
                      2400,
                      4800,
                      9600,
                      19200,
                      38400,
                      57600,
                      115200,
                      230400
#ifdef B460800
                      ,
                      460800
#endif
#ifdef B921600
                      ,
                      921600
#endif
    };
    const int nbr = (int)(sizeof(br) / sizeof(br[0]));
    const speed_t bs[] = {B300,
                          B600,
                          B1200,
                          B2400,
                          B4800,
                          B9600,
                          B19200,
                          B38400,
                          B57600,
                          B115200,
                          B230400
#ifdef B460800
                          ,
                          B460800
#endif
#ifdef B921600
                          ,
                          B921600
#endif
    };
    struct termios ios = {0};
    plat_serial_t* serial;
    int i, rw = 0, bsize = params->bits, stopb = params->stop_bits;
    char parity = params->parity;

    *out = NULL;
    for (i = 0; i < nbr; i++) {
        if (br[i] == params->baud) {
            break;
        }
    }
    if (i >= nbr) {
        return PLAT_SERIAL_UNSUPPORTED_RATE;
    }
    if (!(serial = (plat_serial_t*)calloc(1, sizeof(plat_serial_t)))) {
        *error = errno;
        return PLAT_SERIAL_FAILED;
    }
    if (params->read && params->write) {
        rw = O_RDWR;
    } else if (params->read) {
        rw = O_RDONLY;
    } else if (params->write) {
        rw = O_WRONLY;
    }

    if ((serial->dev = open(path, rw | O_NOCTTY | O_NONBLOCK)) < 0) {
        *error = errno;
        free(serial);
        return PLAT_SERIAL_FAILED;
    }
    tcgetattr(serial->dev, &ios);
    ios.c_iflag = 0;
    ios.c_oflag = 0;
    ios.c_lflag = 0;    /* non-canonical */
    ios.c_cc[VMIN] = 0; /* non-block-mode */
    ios.c_cc[VTIME] = 0;
    cfsetospeed(&ios, bs[i]);
    cfsetispeed(&ios, bs[i]);
    ios.c_cflag |= bsize == 7 ? CS7 : CS8;
    if (parity == 'O') {
        ios.c_cflag |= (PARENB | PARODD);
    } else if (parity == 'E') {
        ios.c_cflag |= PARENB;
    }
    ios.c_cflag |= stopb == 2 ? CSTOPB : 0;
    ios.c_cflag |= params->rts_cts ? CRTSCTS : 0;
    tcsetattr(serial->dev, TCSANOW, &ios);
    tcflush(serial->dev, TCIOFLUSH);
    *out = serial;
    return 0;
}

int plat_serial_read(plat_serial_t* serial, void* buff, int n) {
    int nr = (int)read(serial->dev, buff, n);
    if (nr < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
        return 0;
    }
    return nr;
}

int plat_serial_write(plat_serial_t* serial, const void* buff, int n) {
    int ns = (int)write(serial->dev, buff, n);
    if (ns < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
        return 0;
    }
    return ns;
}

void plat_serial_close(plat_serial_t* serial) {
    if (!serial) {
        return;
    }
    close(serial->dev);
    free(serial);
}

int plat_serial_id(const plat_serial_t* serial) { return serial->dev; }
