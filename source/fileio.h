// Whole files read and replaced.
#pragma once

#include <stdbool.h>
#include <stddef.h>

// The whole file, NUL-terminated (free it), NULL if it can't be read.
char *fileRead(const char *path, size_t *size);
// Writes a file beside path and puts it in its place once whole: never cut short by a full card.
bool fileReplace(const char *path, const void *data, size_t size);
