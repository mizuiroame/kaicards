// SPDX-License-Identifier: AGPL-3.0-or-later
#include "applog.h"

#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>

#define LOG_MAX_BYTES (256 * 1024)

static char g_path[600];

void appLogSetFolder(const char *folder)
{
    if (!folder || !folder[0]) {
        g_path[0] = 0;
        return;
    }
    snprintf(g_path, sizeof(g_path), "%s/kaicards.log", folder);
    struct stat st;
    if (stat(g_path, &st) == 0 && st.st_size > LOG_MAX_BYTES)
        remove(g_path);
}

void appLog(const char *format, ...)
{
    if (!g_path[0])
        return;
    FILE *f = fopen(g_path, "a");
    if (!f)
        return;
    time_t now = time(NULL);
    struct tm local;
    if (localtime_r(&now, &local))
        fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d ", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                local.tm_hour, local.tm_min, local.tm_sec);
    va_list args;
    va_start(args, format);
    vfprintf(f, format, args);
    va_end(args);
    fputc('\n', f);
    fclose(f);
}
