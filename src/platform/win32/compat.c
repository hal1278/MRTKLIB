/* SPDX-License-Identifier: BSD-2-Clause */
#include <direct.h>
#include <stdlib.h>

#include "plat_compat.h"

int plat_mkdir(const char* path) { return _mkdir(path); }

int plat_unsetenv(const char* name) { return _putenv_s(name, "") == 0 ? 0 : -1; }
