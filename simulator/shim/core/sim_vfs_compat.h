// Host declarations the vendored vfs_api.cpp gets from newlib / esp32-hal on target.
#pragma once
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp32-hal-log.h"
#ifndef _IFMT
#define _IFMT S_IFMT
#endif
static inline const char *pathToFileName(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}
