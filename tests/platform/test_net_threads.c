/* SPDX-License-Identifier: BSD-2-Clause */
/* Several threads make the first socket call of the process at the same time
 * and all succeed, so the one-time initialization is thread-safe. Sixteen
 * threads are released together after all have started; this makes an
 * overlap likely but cannot force it, so a race may still go unnoticed. */
#include <pthread.h>

#include "net_test_support.h"

#define THREAD_COUNT 16
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready = PTHREAD_COND_INITIALIZER;
static pthread_cond_t start = PTHREAD_COND_INITIALIZER;
static int waiting, released;

static void* open_socket(void* unused) {
    (void)unused;
    CHECK(pthread_mutex_lock(&lock) == 0);
    waiting++;
    CHECK(pthread_cond_signal(&ready) == 0);
    while (!released) CHECK(pthread_cond_wait(&start, &lock) == 0);
    CHECK(pthread_mutex_unlock(&lock) == 0);
    socket_t sock = tcp_socket();
    CHECK(plat_sock_close(sock) == 0);
    return NULL;
}

int main(void) {
    pthread_t threads[THREAD_COUNT];
    for (int i = 0; i < THREAD_COUNT; i++) CHECK(pthread_create(&threads[i], NULL, open_socket, NULL) == 0);
    CHECK(pthread_mutex_lock(&lock) == 0);
    while (waiting != THREAD_COUNT) CHECK(pthread_cond_wait(&ready, &lock) == 0);
    released = 1;
    CHECK(pthread_cond_broadcast(&start) == 0);
    CHECK(pthread_mutex_unlock(&lock) == 0);
    for (int i = 0; i < THREAD_COUNT; i++) CHECK(pthread_join(threads[i], NULL) == 0);
    CHECK(pthread_cond_destroy(&ready) == 0);
    CHECK(pthread_cond_destroy(&start) == 0);
    CHECK(pthread_mutex_destroy(&lock) == 0);
    return 0;
}
