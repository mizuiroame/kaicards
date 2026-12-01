// SPDX-License-Identifier: AGPL-3.0-or-later
#include "syncmedia.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "applog.h"
#include "fileio.h"
#include "lang.h"
#include "sha1.h"
#include "sqlite3.h"
#include "syncjson.h"
#include "syncstore.h"
#include "synczip.h"
#include "util.h"

#define NAME_MAX_BYTES 120  // Anki's limit.
#define MEDIA_PATH_MAX (COL_PATH_MAX + 160)

typedef struct {
    Collection *col;
    SyncHttp *http;
    SyncProgress *progress;
    const char **error;
    bool changed;
} Media;

static bool failWith(Media *m, const char *error)
{
    if (!*m->error)
        *m->error = error;
    return false;
}

bool syncMediaNameOk(const char *name)
{
    size_t n = strlen(name);
    if (n == 0 || n > NAME_MAX_BYTES || !strcmp(name, ".") || !strcmp(name, "..") || !strcmp(name, "_meta"))
        return false;
    for (const char *s = name; *s;) {
        if ((unsigned char)*s < ' ' || strchr("/\\:", *s))
            return false;
        unsigned cp = utilNextCodePoint(&s);
        // A loose accent or voicing mark: the name isn't composed, and the server refuses the whole zip.
        if ((cp >= 0x300 && cp <= 0x36F) || cp == 0x3099 || cp == 0x309A)
            return false;
    }
    return true;
}

// --- The list of what's here ---

static bool put(Collection *col, const char *name, const char *sha1, bool pending)
{
    sqlite3_stmt *st = colPrepare(col, "INSERT OR REPLACE INTO sync_media VALUES(?, ?, ?)");
    if (!st)
        return false;
    sqlite3_bind_text(st, 1, name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, sha1, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 3, pending);
    bool ok = sqlite3_step(st) == SQLITE_DONE;
    sqlite3_finalize(st);
    return ok;
}

static bool execName(Collection *col, const char *sql, const char *name)
{
    sqlite3_stmt *st = colPrepare(col, sql);
    if (!st)
        return false;
    sqlite3_bind_text(st, 1, name, -1, SQLITE_TRANSIENT);
    bool ok = sqlite3_step(st) == SQLITE_DONE;
    sqlite3_finalize(st);
    return ok;
}

static void sha1Of(const void *data, size_t size, char out[SHA1_HEX_SIZE])
{
    uint8_t digest[20];
    Sha1 s;
    sha1Init(&s);
    sha1Add(&s, data, size);
    sha1Finish(&s, digest);
    sha1Hex(digest, out);
}

// A file's SHA-1, and whether the server takes it (not empty, not too big).
static bool sha1OfFile(const char *path, char out[SHA1_HEX_SIZE])
{
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size <= 0 || (uint64_t)st.st_size > SYNC_MEDIA_FILE_MAX)
        return false;
    size_t size = 0;
    char *data = fileRead(path, &size);
    if (data)
        sha1Of(data, size, out);
    free(data);
    return data != NULL;
}

// Files here that aren't on the list yet go on it, to be sent.
static bool listNewFiles(Media *m)
{
    if (!colExec(m->col, "BEGIN"))
        return failWith(m, N_("The collection couldn't be written."));
    sqlite3_stmt *st = colPrepare(m->col, "SELECT name, file FROM media WHERE name NOT IN (SELECT name FROM sync_media)");
    bool ok = st != NULL;
    while (ok && sqlite3_step(st) == SQLITE_ROW) {
        const char *name = (const char *)sqlite3_column_text(st, 0), *file = (const char *)sqlite3_column_text(st, 1);
        char path[MEDIA_PATH_MAX], sha1[SHA1_HEX_SIZE];
        snprintf(path, sizeof(path), "%s/%s", m->col->media, file ? file : "");
        if (name && file && syncMediaNameOk(name) && sha1OfFile(path, sha1))
            ok = put(m->col, name, sha1, true);
        ok = ok && !m->progress->cancel;
    }
    sqlite3_finalize(st);
    if (!colExec(m->col, "COMMIT")) {
        colExec(m->col, "ROLLBACK");
        ok = false;
    }
    return ok || failWith(m, N_("The collection couldn't be written."));
}

// --- From the server ---

static json_t *ask(Media *m, const char *method, json_t *body)
{
    SyncReply reply;
    json_t *answer = syncHttpJson(m->http, method, body, &reply);
    json_decref(body);
    json_t *data = json_incref(json_object_get(answer, "data"));
    json_decref(answer);
    if (!data) {
        appLog("sync: %s: %ld %s", method, reply.status, reply.error);
        failWith(m, N_("Pictures and sounds couldn't be synced."));
    }
    return data;
}

static bool saveFile(Media *m, const SyncZipFile *f)
{
    char file[128], path[MEDIA_PATH_MAX], sha1[SHA1_HEX_SIZE];
    if (!syncMediaNameOk(f->name)) {  // Never written; kept on the list so both sides count the same.
        sha1Of(f->data, f->size, sha1);
        return put(m->col, f->name, sha1, false);
    }
    if (!colMediaAdd(m->col, f->name, file, sizeof(file)))
        return false;
    snprintf(path, sizeof(path), "%s/%s", m->col->media, file);
    sha1Of(f->data, f->size, sha1);
    return fileReplace(path, f->data, f->size) && put(m->col, f->name, sha1, false);
}

// Asks for the files named, as many zips as it takes.
static bool downloadFiles(Media *m, json_t *names)
{
    while (json_array_size(names) > 0) {
        json_t *some = json_array();
        for (size_t i = 0; i < json_array_size(names) && i < SYNC_ZIP_FILES; i++)
            json_array_append(some, json_array_get(names, i));
        json_t *request = json_pack("{s:o}", "files", some);
        char *text = json_dumps(request, JSON_COMPACT);
        json_decref(request);
        SyncReply reply = {0};
        SyncZip zip = {0};
        bool ok = text && syncHttpPost(m->http, "msync/downloadFiles", text, strlen(text), &reply) &&
                  syncZipRead(reply.data, reply.size, &zip) && zip.count > 0;
        free(text);
        syncReplyFree(&reply);
        for (int i = 0; ok && i < zip.count; i++)
            ok = saveFile(m, &zip.files[i]);
        if (ok) {  // The server sends the first ones asked for, in order, as many as fit.
            size_t got = (size_t)zip.count;
            for (size_t i = 0; i < got && json_array_size(names) > 0; i++)
                json_array_remove(names, 0);
            m->progress->received += zip.count;
            m->changed = true;
        }
        syncZipFree(&zip);
        if (!ok)
            return failWith(m, N_("Pictures and sounds couldn't be synced."));
    }
    return true;
}

static bool deleteFile(Media *m, const char *name)
{
    char path[MEDIA_PATH_MAX];
    if (colMediaPath(m->col, name, path, sizeof(path)))
        remove(path);
    m->changed = true;
    return execName(m->col, "DELETE FROM media WHERE name = ?", name) &&
           execName(m->col, "DELETE FROM sync_media WHERE name = ?", name);
}

// What one change of the server's asks for, as Anki decides it (determine_required_change).
static bool applyChange(Media *m, const char *name, const char *remote, json_t *wanted)
{
    sqlite3_stmt *st = colPrepare(m->col, "SELECT sha1, pending FROM sync_media WHERE name = ?");
    if (!st)
        return false;
    sqlite3_bind_text(st, 1, name, -1, SQLITE_TRANSIENT);
    char local[SHA1_HEX_SIZE] = "";
    bool known = sqlite3_step(st) == SQLITE_ROW, pending = false;
    if (known) {
        snprintf(local, sizeof(local), "%s", (const char *)sqlite3_column_text(st, 0));
        pending = sqlite3_column_int(st, 1) != 0;
    }
    sqlite3_finalize(st);
    if (!remote[0])  // Deleted there: kept only if it's new here.
        return !known || pending || deleteFile(m, name);
    if (strcmp(local, remote) != 0)
        return json_array_append_new(wanted, json_string(name)) == 0;
    return !pending || put(m->col, name, local, false);  // Both have it: nothing to send.
}

static bool fetchChanges(Media *m, int usn)
{
    for (;;) {
        json_t *batch = ask(m, "msync/mediaChanges", json_pack("{s:i}", "lastUsn", usn));
        if (!batch)
            return false;
        size_t n = json_array_size(batch);
        int last = (int)json_integer_value(json_array_get(json_array_get(batch, n - 1), 1));
        json_t *wanted = json_array();
        bool ok = colExec(m->col, "BEGIN");
        for (size_t i = 0; ok && i < n; i++) {
            const json_t *one = json_array_get(batch, i);
            const char *name = json_string_value(json_array_get(one, 0)), *sha1 = json_string_value(json_array_get(one, 2));
            ok = name && sha1 && applyChange(m, name, sha1, wanted);
        }
        json_decref(batch);
        ok = ok && downloadFiles(m, wanted) && (n == 0 || colSetMetaInt(m->col, "sync_media_usn", last));
        json_decref(wanted);
        ok = ok && colExec(m->col, "COMMIT");
        if (!ok) {
            colExec(m->col, "ROLLBACK");
            return failWith(m, N_("Pictures and sounds couldn't be synced."));
        }
        if (n == 0)
            return true;
        if (last <= usn)  // Never with a real server: not asked forever.
            return failWith(m, N_("Pictures and sounds couldn't be synced."));
        usn = last;
    }
}

// --- To the server ---

// The next files to send, read whole. What can't be read any more leaves the list.
static bool nextFiles(Media *m, SyncZip *zip)
{
    sqlite3_stmt *st = colPrepare(m->col, "SELECT name FROM sync_media WHERE pending = 1 LIMIT 25");
    if (!st)
        return false;
    char names[SYNC_ZIP_FILES][NAME_MAX_BYTES + 1];
    int n = 0;
    while (n < SYNC_ZIP_FILES && sqlite3_step(st) == SQLITE_ROW)
        snprintf(names[n++], sizeof(names[0]), "%s", (const char *)sqlite3_column_text(st, 0));
    sqlite3_finalize(st);
    size_t total = 0;
    for (int i = 0; i < n && total <= SYNC_ZIP_TARGET; i++) {
        char path[MEDIA_PATH_MAX];
        SyncZipFile *f = &zip->files[zip->count];
        f->data = colMediaPath(m->col, names[i], path, sizeof(path)) ? fileRead(path, &f->size) : NULL;
        f->name = f->data && f->size > 0 ? strdup(names[i]) : NULL;
        if (!f->name) {
            free(f->data);
            memset(f, 0, sizeof(*f));
            if (!execName(m->col, "DELETE FROM sync_media WHERE name = ?", names[i]))
                return false;
            continue;
        }
        total += f->size;
        zip->count++;
    }
    return true;
}

// Marks the files the server took; its number moves with them if nobody else sent any meanwhile.
static bool markSent(Media *m, const SyncZip *zip, int processed, int server_usn)
{
    bool ok = colExec(m->col, "BEGIN");
    for (int i = 0; ok && i < zip->count && i < processed; i++)
        ok = execName(m->col, "UPDATE sync_media SET pending = 0 WHERE name = ?", zip->files[i].name);
    int64_t usn = colMetaInt(m->col, "sync_media_usn", 0);
    if (ok && usn + processed == server_usn)
        ok = colSetMetaInt(m->col, "sync_media_usn", server_usn);
    if (ok && colExec(m->col, "COMMIT"))
        return true;
    colExec(m->col, "ROLLBACK");
    return false;
}

static bool sendZip(Media *m, const SyncZip *zip)
{
    size_t size = 0;
    char *data = syncZipWrite(zip, &size);
    SyncReply reply = {0};
    bool ok = data && syncHttpPost(m->http, "msync/uploadChanges", data, size, &reply);
    free(data);
    json_t *answer = ok ? json_loadb(reply.data, reply.size, 0, NULL) : NULL;
    const json_t *result = json_object_get(answer, "data");
    int processed = (int)json_integer_value(json_array_get(result, 0));
    int usn = (int)json_integer_value(json_array_get(result, 1));
    ok = ok && json_array_size(result) == 2 && processed > 0 && markSent(m, zip, processed, usn);
    if (!ok)
        appLog("sync: media upload: %ld %s", reply.status, reply.error);
    json_decref(answer);
    syncReplyFree(&reply);
    m->progress->sent += ok ? processed : 0;
    m->changed = m->changed || ok;
    return ok;
}

static bool sendChanges(Media *m)
{
    while (syncQueryInt(m->col, "SELECT EXISTS(SELECT 1 FROM sync_media WHERE pending = 1)", 0, 0)) {
        SyncZip zip = {0};
        bool ok = nextFiles(m, &zip) && (zip.count == 0 || sendZip(m, &zip));
        syncZipFree(&zip);
        if (!ok || m->progress->cancel)
            return failWith(m, N_("Pictures and sounds couldn't be synced."));
    }
    return true;
}

// Both sides must have as many files; if not, the next sync looks at all of them again.
static bool sanityCheck(Media *m)
{
    int64_t here = syncQueryInt(m->col, "SELECT count(*) FROM sync_media", 0, 0);
    json_t *answer = ask(m, "msync/mediaSanity", json_pack("{s:I}", "local", (json_int_t)here));
    bool ok = answer && json_is_string(answer) && !strcmp(json_string_value(answer), "OK");
    if (answer && !ok) {
        appLog("sync: %lld media files here, not as many on the server", (long long)here);
        colExec(m->col, "DELETE FROM sync_media; DELETE FROM meta WHERE key = 'sync_media_usn';");
        failWith(m, N_("Pictures and sounds didn't match: the next sync checks all of them."));
    }
    json_decref(answer);
    return ok;
}

SyncMediaResult syncMedia(Collection *col, SyncHttp *h, int server_usn, SyncProgress *progress, const char **error)
{
    Media m = {.col = col, .http = h, .progress = progress, .error = error};
    *error = NULL;
    bool ok = listNewFiles(&m);
    int usn = (int)colMetaInt(col, "sync_media_usn", 0);
    bool fetch = usn != server_usn;
    ok = ok && (!fetch || fetchChanges(&m, usn)) && sendChanges(&m);
    if (ok && (fetch || m.changed))
        ok = sanityCheck(&m);
    return !ok ? SYNC_MEDIA_FAILED : m.changed ? SYNC_MEDIA_CHANGED : SYNC_MEDIA_SAME;
}

void syncMediaServer(Collection *col, const char *server)
{
    uint8_t digest[20];
    Sha1 s;
    sha1Init(&s);
    sha1Add(&s, server, strlen(server));
    sha1Finish(&s, digest);
    int64_t id = 0;
    for (int i = 0; i < 7; i++)
        id = id << 8 | digest[i];
    if (colMetaInt(col, "sync_media_server", 0) == id)
        return;
    if (!colExec(col, "DELETE FROM sync_media; DELETE FROM meta WHERE key = 'sync_media_usn';") ||
        !colSetMetaInt(col, "sync_media_server", id))
        appLog("sync: the list of media couldn't be started again");
}
