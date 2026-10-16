/* SPDX-License-Identifier: BSD-2-Clause */
#include <stdlib.h>
#include <sys/stat.h>

#include "plat_compat.h"

int plat_mkdir(const char* path) { return mkdir(path, 0777); }

int plat_unsetenv(const char* name) { return unsetenv(name); }
