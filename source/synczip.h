// The zip files media sync exchanges: files named by number ("0", "1", ...) and
// a "_meta" JSON with their real names.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define SYNC_ZIP_FILES 25                               // In one zip, as Anki's.
#define SYNC_ZIP_TARGET (2560 * 1024)                   // No more are added past this size.
#define SYNC_ZIP_MAX (160u * 1024 * 1024)               // All the files of one the server sends.
#define SYNC_MEDIA_FILE_MAX (100u * 1024 * 1024)        // Anki's limit for one file.

typedef struct {
    char *name;
    char *data;
    size_t size;
} SyncZipFile;

typedef struct {
    SyncZipFile files[SYNC_ZIP_FILES + 1];
    int count;
} SyncZip;

// The files of a zip the server sent, under their real names. False if it isn't one.
bool syncZipRead(const void *data, size_t size, SyncZip *out);
// A zip of files to send (malloc'd). NULL on failure.
char *syncZipWrite(const SyncZip *files, size_t *size);
void syncZipFree(SyncZip *z);
