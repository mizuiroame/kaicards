// SPDX-License-Identifier: AGPL-3.0-or-later
#include "synczip.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <archive.h>
#include <archive_entry.h>
#include <jansson.h>

#define META "_meta"
#define META_MAX (1024 * 1024)
#define ENTRY_OVERHEAD 512  // A zip's own bytes for one file, at most.

void syncZipFree(SyncZip *z)
{
    for (int i = 0; i < z->count; i++) {
        free(z->files[i].name);
        free(z->files[i].data);
    }
    memset(z, 0, sizeof(*z));
}

// The entry's whole content (malloc'd), by what can be read of it, not by the size it says.
static char *readEntry(struct archive *a, size_t max, size_t *size)
{
    size_t cap = 64 * 1024, used = 0;
    char *data = malloc(cap);
    while (data) {
        if (used == cap) {
            char *grown = cap < max ? realloc(data, cap * 2) : NULL;
            if (!grown)
                break;
            data = grown;
            cap *= 2;
        }
        la_ssize_t n = archive_read_data(a, data + used, cap - used);
        if (n < 0 || used + (size_t)(n > 0 ? n : 0) > max)
            break;
        if (n == 0) {
            *size = used;
            return data;
        }
        used += (size_t)n;
    }
    free(data);
    return NULL;
}

static bool readAll(struct archive *a, SyncZip *out, json_t **meta)
{
    struct archive_entry *entry;
    int rc;
    size_t total = 0;
    while ((rc = archive_read_next_header(a, &entry)) == ARCHIVE_OK) {
        const char *name = archive_entry_pathname(entry);
        bool is_meta = name && !strcmp(name, META);
        if (!name || (!is_meta && out->count >= SYNC_ZIP_FILES))
            return false;
        size_t size = 0;
        char *data = readEntry(a, is_meta ? META_MAX : SYNC_MEDIA_FILE_MAX, &size);
        if (!data)
            return false;
        total += size;
        if (total > SYNC_ZIP_MAX) {
            free(data);
            return false;
        }
        if (is_meta) {
            json_decref(*meta);
            *meta = json_loadb(data, size, 0, NULL);
            free(data);
            continue;
        }
        SyncZipFile *f = &out->files[out->count++];
        f->name = strdup(name);
        f->data = data;
        f->size = size;
        if (!f->name)
            return false;
    }
    return rc == ARCHIVE_EOF && json_is_object(*meta);
}

bool syncZipRead(const void *data, size_t size, SyncZip *out)
{
    memset(out, 0, sizeof(*out));
    struct archive *a = archive_read_new();
    json_t *meta = NULL;
    bool ok = a && archive_read_support_format_zip(a) == ARCHIVE_OK &&
              archive_read_open_memory(a, data, size) == ARCHIVE_OK && readAll(a, out, &meta);
    for (int i = 0; ok && i < out->count; i++) {  // "0" is the name in the zip; _meta has its real one.
        const char *real = json_string_value(json_object_get(meta, out->files[i].name));
        char *copy = real ? strdup(real) : NULL;
        ok = copy != NULL;
        if (ok) {
            free(out->files[i].name);
            out->files[i].name = copy;
        }
    }
    json_decref(meta);
    archive_read_free(a);
    if (!ok)
        syncZipFree(out);
    return ok;
}

static bool addEntry(struct archive *a, const char *name, const void *data, size_t size)
{
    struct archive_entry *e = archive_entry_new();
    if (!e)
        return false;
    archive_entry_set_pathname(e, name);
    archive_entry_set_size(e, (la_int64_t)size);
    archive_entry_set_filetype(e, AE_IFREG);
    archive_entry_set_perm(e, 0644);
    bool ok = archive_write_header(a, e) == ARCHIVE_OK && archive_write_data(a, data, size) == (la_ssize_t)size;
    archive_entry_free(e);
    return ok;
}

char *syncZipWrite(const SyncZip *files, size_t *size)
{
    json_t *meta = json_array();
    size_t cap = ENTRY_OVERHEAD;
    for (int i = 0; i < files->count; i++) {
        char number[16];
        snprintf(number, sizeof(number), "%d", i);
        json_array_append_new(meta, json_pack("[s,s]", files->files[i].name, number));
        cap += files->files[i].size + ENTRY_OVERHEAD;
    }
    char *text = json_dumps(meta, JSON_COMPACT);
    json_decref(meta);
    cap += (text ? strlen(text) : 0) + ENTRY_OVERHEAD + 32 * 1024;  // And libarchive's last block.
    char *out = malloc(cap);
    struct archive *a = archive_write_new();
    bool ok = text && out && a && archive_write_set_format_zip(a) == ARCHIVE_OK &&
              archive_write_set_options(a, "zip:compression=store") == ARCHIVE_OK &&
              archive_write_open_memory(a, out, cap, size) == ARCHIVE_OK;
    for (int i = 0; ok && i < files->count; i++) {
        char number[16];
        snprintf(number, sizeof(number), "%d", i);
        ok = addEntry(a, number, files->files[i].data, files->files[i].size);
    }
    ok = ok && addEntry(a, META, text, strlen(text)) && archive_write_close(a) == ARCHIVE_OK;
    archive_write_free(a);
    free(text);
    if (ok)
        return out;
    free(out);
    return NULL;
}
