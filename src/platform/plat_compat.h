/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef MRTK_PLAT_COMPAT_H
#define MRTK_PLAT_COMPAT_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Create one directory without creating missing parents.
 * @param[in] path Directory path in the active system encoding.
 * @return 0 on success, -1 on failure with errno set; an existing directory
 *         fails with EEXIST.
 * @note POSIX uses mode 0777, filtered by umask. Windows uses the C runtime's
 *       default directory permissions.
 */
int plat_mkdir(const char* path);

/**
 * @brief Remove a variable from the current process environment.
 * @param[in] name Environment variable name.
 * @return 0 on success (including an absent variable), -1 on failure.
 * @note Windows uses an empty value to request removal through its C runtime;
 *       environment variable names are case insensitive there.
 */
int plat_unsetenv(const char* name);

#ifdef __cplusplus
}
#endif

#endif /* MRTK_PLAT_COMPAT_H */
