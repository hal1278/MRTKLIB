/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef MRTK_PLAT_TIME_H
#define MRTK_PLAT_TIME_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Read a millisecond tick count, wrapping modulo 2^32.
 * @return Current tick; its origin is unspecified. Compare unsigned differences
 *         over intervals shorter than the wrap period (about 49.7 days).
 * @note Windows uses a monotonic performance counter. POSIX uses the raw
 *       monotonic clock where available, falling back to wall time otherwise
 *       or on clock failure; wall time can jump when the system clock changes.
 */
uint32_t plat_tickget(void);

/**
 * @brief Sleep for approximately the requested number of milliseconds.
 * @param[in] ms Requested duration; zero or negative values do nothing.
 * @note Resolution and scheduling depend on the system timer. POSIX sleep may
 *       return early when interrupted by a signal and is not retried.
 */
void plat_sleepms(int ms);

#ifdef __cplusplus
}
#endif

#endif /* MRTK_PLAT_TIME_H */
