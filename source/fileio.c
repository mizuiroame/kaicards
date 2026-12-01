// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fileio.h"

#include <stdio.h>
#include <stdlib.h>

#define PATH_LIMIT 1024

char *fileRead(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    long length = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    char *data = length >= 0 ? malloc((size_t)length + 1) : NULL;
    rewind(f);
    if (data && fread(data, 1, (size_t)length, f) != (size_t)length) {
        free(data);
        data = NULL;
    }
    fclose(f);
    if (data) {
        data[length] = 0;
        *size = (size_t)length;
    }
    return data;
}

// Puts part at path: the console's SD card can't rename onto an existing file.
static bool putInPlace(const char *part, const char *path)
{
    remove(path);
    if (rename(part, path) == 0)
        return true;
    remove(part);
    return false;
}

static bool partPath(const char *path, char *out)
{
    int n = snprintf(out, PATH_LIMIT, "%s.part", path);
    return n > 0 && n < PATH_LIMIT;
}

bool fileReplace(const char *path, const void *data, size_t size)
{
    char part[PATH_LIMIT];
    FILE *f = partPath(path, part) ? fopen(part, "wb") : NULL;
    if (!f)
        return false;
    bool ok = fwrite(data, 1, size, f) == size;
    ok = fclose(f) == 0 && ok;
    if (!ok) {
        remove(part);
        return false;
    }
    return putInPlace(part, path);
}
