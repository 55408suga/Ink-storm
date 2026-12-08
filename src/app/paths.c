#include "paths.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

static bool is_sep_char(char c)
{
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

static bool has_parent_segment(const char *relative_path)
{
    const char *p = relative_path;
    while (*p != '\0') {
        const char *sep = p;
        while (*sep != '\0' && !is_sep_char(*sep)) {
            ++sep;
        }
        const size_t len = (size_t)(sep - p);
        if (len == 2 && p[0] == '.' && p[1] == '.') {
            return true;
        }
        if (*sep == '\0') {
            break;
        }
        p = sep + 1;
    }
    return false;
}

bool app_executable_dir(char *out, size_t size)
{
    if (out == NULL || size == 0) {
        return false;
    }
    out[0] = '\0';

    char executable[PATH_MAX];
#ifdef _WIN32
    const DWORD length = GetModuleFileNameA(NULL, executable, (DWORD)(sizeof executable));
    if (length == 0u || (size_t)length >= sizeof executable) {
        return false;
    }
    executable[length] = '\0';
    for (size_t i = 0; i < (size_t)length; ++i) {
        if (executable[i] == '\\') {
            executable[i] = '/';
        }
    }
    char *const slash = strrchr(executable, '/');
    if (slash == NULL) {
        return false;
    }
    if (slash == executable || (slash == executable + 2 && executable[1] == ':')) {
        slash[1] = '\0';
    } else {
        *slash = '\0';
    }
#else
    const ssize_t length = readlink("/proc/self/exe", executable, sizeof executable - 1);
    if (length < 0 || (size_t)length >= sizeof executable - 1) {
        return false;
    }
    executable[length] = '\0';

    char *const slash = strrchr(executable, '/');
    if (slash == NULL) {
        return false;
    }
    if (slash == executable) {
        executable[1] = '\0';
    } else {
        *slash = '\0';
    }
#endif

    const int written = snprintf(out, size, "%s", executable);
    if (written < 0 || (size_t)written >= size) {
        out[0] = '\0';
        return false;
    }
    return true;
}

bool app_resolve_asset_path(const char *relative_path, char *path, size_t size)
{
    if (relative_path == NULL || path == NULL || size == 0 || is_sep_char(relative_path[0]) ||
        has_parent_segment(relative_path)) {
        return false;
    }
#ifdef _WIN32
    if (relative_path[0] != '\0' && relative_path[1] == ':') {
        return false;
    }
#endif

    char exe_dir[PATH_MAX];
    if (!app_executable_dir(exe_dir, sizeof exe_dir)) {
        return false;
    }

    const size_t dir_len = strlen(exe_dir);
    const bool ends_sep = dir_len > 0 && exe_dir[dir_len - 1u] == '/';
    const int written = ends_sep ? snprintf(path, size, "%sassets/%s", exe_dir, relative_path)
                                 : snprintf(path, size, "%s/assets/%s", exe_dir, relative_path);
#ifdef _WIN32
    return written >= 0 && (size_t)written < size && _access(path, 0) == 0;
#else
    return written >= 0 && (size_t)written < size && access(path, F_OK) == 0;
#endif
}
