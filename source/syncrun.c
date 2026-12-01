// SPDX-License-Identifier: AGPL-3.0-or-later
#include "syncrun.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "applog.h"
#include "daytime.h"
#include "lang.h"
#include "sqlite3.h"
#include "study.h"
#include "syncapply.h"
#include "syncfile.h"
#include "syncmedia.h"
#include "syncstore.h"
#include "fileio.h"

#define PROTOCOL 11
#define CLIENT_NAME "kaicards," KAICARDS_VERSION ",switch2"
#define CLOCK_OFF_MAX 300  // Seconds the two clocks may differ by, as Anki allows.

typedef struct {
    Collection *col;
    SyncHttp *http;
    SyncProgress *progress;
    SyncResult *result;
    SyncStamp stamp;
    SyncMarks marks;     // The last sync's.
    int64_t remote_mod, remote_scm;
    int remote_usn, remote_media_usn;
    bool remote_empty;
    bool full_needed;    // The sanity check or a note type says only a full sync can follow.
} Sync;

static bool failWith(Sync *s, const char *error)
{
    if (!s->result->error)
        s->result->error = error;
    s->result->state = SYNC_FAILED;
    return false;
}

static const char *problemText(NetProblem problem)
{
    switch (problem) {
    case NET_NO_NAME: return N_("The server's name wasn't found.");
    case NET_NO_CONNECT: return N_("Nothing answers at the server's address.");
    case NET_TIMEOUT: return N_("The server didn't answer in time.");
    case NET_SECURE: return N_("The secure connection failed.");
    case NET_CERTIFICATE: return N_("The server's certificate isn't trusted.");
    default: return N_("The answer isn't an Anki sync server's.");
    }
}

// A request failed: the state and the words for it.
static bool failReply(Sync *s, const SyncReply *reply)
{
    SyncResult *r = s->result;
    if (s->progress && s->progress->cancel) {
        r->state = SYNC_CANCELLED;
        return false;
    }
    snprintf(r->detail, sizeof(r->detail), "%s", reply->error);
    if (reply->problem != NET_STATUS)
        return failWith(s, problemText(reply->problem));
    if (reply->status == 403) {
        r->state = SYNC_SIGN_IN;
        r->error = N_("The server didn't take the user and password.");
        return false;
    }
    return failWith(s, reply->status == 409   ? N_("Another device is syncing. Try again in a few minutes.")
                       : reply->status == 501 ? N_("This server is too old: update Anki on it.")
                       : reply->status == 413 ? N_("The collection is too big for the server.")
                       : reply->status >= 500 ? N_("The server had an error.")
                       : reply->status == 400 ? N_("The server refused what KaiCards sent.")
                                              : N_("The answer isn't an Anki sync server's."));
}

// A request whose JSON answer must be there; the body is taken. NULL (and the result set) if it failed.
static json_t *ask(Sync *s, const char *method, json_t *body)
{
    SyncReply reply;
    json_t *answer = syncHttpJson(s->http, method, body, &reply);
    json_decref(body);
    if (!answer)
        failReply(s, &reply);
    return answer;
}

static bool tell(Sync *s, const char *method, json_t *body)
{
    json_t *answer = ask(s, method, body);
    json_decref(answer);
    return answer != NULL;
}

SyncState syncSignIn(SyncHttp *h, const char *user, const char *password, char *key, size_t key_size,
                     SyncResult *result)
{
    memset(result, 0, sizeof(*result));
    Sync s = {.http = h, .result = result};
    json_t *answer = ask(&s, "sync/hostKey", json_pack("{s:s,s:s}", "u", user, "p", password));
    if (!answer)
        return result->state;
    const char *got = syncText(answer, "key");
    if (got[0] && strlen(got) < key_size && syncKeyOk(got)) {
        snprintf(key, key_size, "%s", got);
        result->state = SYNC_DONE;
    } else {
        failWith(&s, N_("The answer isn't an Anki sync server's."));
    }
    json_decref(answer);
    return result->state;
}

// --- What the server has ---

static bool askMeta(Sync *s)
{
    json_t *meta = ask(s, "sync/meta", json_pack("{s:i,s:s}", "v", PROTOCOL, "cv", CLIENT_NAME));
    if (!meta)
        return false;
    s->remote_mod = syncNumber(meta, "mod", -1);
    s->remote_scm = syncNumber(meta, "scm", -1);
    s->remote_usn = (int)syncNumber(meta, "usn", -1);
    s->remote_media_usn = (int)syncNumber(meta, "media_usn", 0);
    s->remote_empty = syncNumber(meta, "empty", 0) != 0;
    int64_t server_now = syncNumber(meta, "ts", 0);
    bool go = syncNumber(meta, "cont", 0) != 0;
    snprintf(s->result->detail, sizeof(s->result->detail), "%s", syncText(meta, "msg"));
    json_decref(meta);
    if (!go)
        return failWith(s, N_("The server refused to sync."));
    if (s->remote_mod < 0 || s->remote_scm < 0 || s->remote_usn < 0)
        return failWith(s, N_("The answer isn't an Anki sync server's."));
    int64_t off = server_now - (int64_t)time(NULL);
    if (off > CLOCK_OFF_MAX || off < -CLOCK_OFF_MAX)
        return failWith(s, N_("The console's clock and the server's differ by more than 5 minutes: set the console's."));
    return true;
}

// --- A normal sync ---

static bool graves(Sync *s)
{
    json_t *remote = ask(s, "sync/start", json_pack("{s:i,s:b,s:n}", "minUsn", s->marks.usn, "lnewer", 0, "graves"));
    if (!remote)
        return false;
    bool ok = true;
    json_t *mine;
    while (ok && (mine = syncTakeGraves(s->col)))
        ok = tell(s, "sync/applyGraves", json_pack("{s:o}", "chunk", mine));
    ok = ok && (syncApplyGraves(s->col, remote) || failWith(s, N_("The changes couldn't be written to the card.")));
    json_decref(remote);
    return ok;
}

static bool applied(Sync *s, SyncApply r)
{
    if (r == SYNC_APPLY_SCHEMA)
        s->full_needed = true;
    return r == SYNC_APPLY_OK || failWith(s, r == SYNC_APPLY_SCHEMA ? N_("A note type's fields changed.")
                                                                    : N_("The server's changes couldn't be put in."));
}

static bool changes(Sync *s)
{
    json_t *mine = syncGatherChanges(s->col, &s->stamp);
    if (!mine)
        return failWith(s, N_("The collection couldn't be read."));
    json_t *remote = ask(s, "sync/applyChanges", json_pack("{s:O}", "changes", mine));
    bool ok = remote && applied(s, syncApplyChanges(s->col, remote, mine, &s->stamp));
    json_decref(remote);
    json_decref(mine);
    return ok;
}

static int chunkSize(const json_t *chunk)
{
    return (int)(json_array_size(json_object_get(chunk, "revlog")) + json_array_size(json_object_get(chunk, "cards")) +
                 json_array_size(json_object_get(chunk, "notes")));
}

static bool receiveChunks(Sync *s)
{
    for (bool last = false; !last;) {
        json_t *chunk = ask(s, "sync/chunk", NULL);
        if (!chunk)
            return false;
        last = json_is_true(json_object_get(chunk, "done"));
        int n = chunkSize(chunk);
        bool ok = applied(s, syncApplyChunk(s->col, chunk, &s->stamp));
        json_decref(chunk);
        if (!ok)
            return false;
        if (n == 0 && !last)  // Never with a real server: not asked forever.
            return failWith(s, N_("The answer isn't an Anki sync server's."));
        s->progress->received += n;
    }
    return syncFinishCards(s->col) || failWith(s, N_("The changes couldn't be written to the card."));
}

static bool sendChunks(Sync *s)
{
    for (bool last = false; !last;) {
        json_t *chunk = syncTakeChunk(s->col, &s->stamp);
        if (!chunk)
            return failWith(s, N_("The collection couldn't be read."));
        last = json_is_true(json_object_get(chunk, "done"));
        int n = chunkSize(chunk);
        if (!tell(s, "sync/applyChunk", json_pack("{s:o}", "chunk", chunk)))
            return false;
        s->progress->sent += n;
    }
    return true;
}

static bool sanityCheck(Sync *s)
{
    json_t *counts = syncCounts(s->col);
    char *text = json_dumps(counts, JSON_COMPACT);
    json_t *answer = ask(s, "sync/sanityCheck2", json_pack("{s:o}", "client", counts));
    bool ok = answer && !strcmp(syncText(answer, "status"), "ok");
    if (answer && !ok) {
        char *server = json_dumps(answer, JSON_COMPACT);
        appLog("sync: counts differ: here %.300s, server %.300s", text ? text : "", server ? server : "");
        free(server);
        s->full_needed = true;
        failWith(s, N_("The two collections don't match."));
    }
    json_decref(answer);
    free(text);
    return ok;
}

static bool finish(Sync *s)
{
    json_t *answer = ask(s, "sync/finish", NULL);
    if (!answer)
        return false;
    int64_t mod = json_is_integer(answer) ? json_integer_value(answer) : 0;
    json_decref(answer);
    SyncMarks m = s->marks;
    m.linked = true;
    m.mod = mod;
    m.scm = s->remote_scm;
    m.usn = s->remote_usn + 1;
    m.crt = colMetaInt(s->col, "sync_crt", 0);
    m.first_day = s->stamp.first_day;
    return (mod > 0 && syncMarksSet(s->col, &m)) || failWith(s, N_("The changes couldn't be written to the card."));
}

static bool normalSteps(Sync *s)
{
    s->stamp.usn = s->remote_usn;
    return graves(s) && changes(s) && receiveChunks(s) && sendChunks(s) && sanityCheck(s) && finish(s);
}

// Anki's default deck and preset are always there; a server without them gets KaiCards' on the next sync.
static bool ensureStarters(Collection *col)
{
    return colExec(col, "INSERT OR IGNORE INTO decks(id, name, preset) VALUES(1, 'Default', 1)");
}

// Runs steps in a transaction in which changes aren't noted; undone whole if they fail.
static bool transact(Sync *s, bool wipe)
{
    Collection *col = s->col;
    int rollover = col->rollover;
    if (!colExec(col, "BEGIN IMMEDIATE"))
        return failWith(s, N_("The collection couldn't be written."));
    bool ok = syncTracking(col, false) && (!wipe || syncWipe(col));
    ok = ok ? normalSteps(s) : failWith(s, N_("The collection couldn't be written."));
    ok = ok && (syncTracking(col, true) || failWith(s, N_("The collection couldn't be written.")));
    ok = ok && (!wipe || ensureStarters(col) || failWith(s, N_("The collection couldn't be written.")));
    if (ok && colExec(col, "COMMIT"))
        return true;
    if (ok)  // Everything came, and the card couldn't take it: the same again next time.
        failWith(s, N_("The changes couldn't be written to the card."));
    colExec(col, "ROLLBACK");
    col->rollover = rollover;
    syncHttpAbort(s->http);
    return false;
}

// --- Full syncs ---

static bool collectionEmpty(Collection *col)
{
    return syncQueryInt(col, "SELECT EXISTS(SELECT 1 FROM cards) OR EXISTS(SELECT 1 FROM notes) OR"
                             " EXISTS(SELECT 1 FROM revlog) OR (SELECT count(*) FROM decks) > 1", 0, 1) == 0;
}

// The copies made before: before-sync becomes before-sync-2, and that one before-sync-3.
static void ageBackups(const char *folder)
{
    static const char *const NAMES[] = {"before-sync", "before-sync-2", "before-sync-3"};
    for (int i = 1; i >= 0; i--) {
        char from[COL_PATH_MAX + 48], to[COL_PATH_MAX + 48];
        snprintf(from, sizeof(from), "%s/collection.%s.kaicards", folder, NAMES[i]);
        snprintf(to, sizeof(to), "%s/collection.%s.kaicards", folder, NAMES[i + 1]);
        FILE *f = fopen(from, "rb");
        if (!f)
            continue;
        fclose(f);
        remove(to);
        rename(from, to);
    }
}

// The collection copied to path by SQLite: the console doesn't open again a file that's open for writing.
static bool copyCollection(Collection *col, const char *path)
{
    sqlite3 *db = NULL;
    remove(path);
    bool ok = sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL) == SQLITE_OK &&
              sqlite3_exec(db, "PRAGMA journal_mode = OFF", NULL, NULL, NULL) == SQLITE_OK;
    sqlite3_backup *b = ok ? sqlite3_backup_init(db, "main", col->db, "main") : NULL;
    ok = b && sqlite3_backup_step(b, -1) == SQLITE_DONE;
    if (b && sqlite3_backup_finish(b) != SQLITE_OK)
        ok = false;
    if (!ok)
        appLog("sync: copy to %s: %s", path, db ? sqlite3_errmsg(db) : "");
    if (sqlite3_close(db) != SQLITE_OK)
        ok = false;
    if (!ok)
        remove(path);
    return ok;
}

// A copy of the collection as it was, beside it, before another takes its place.
static bool backUp(Sync *s)
{
    char part[COL_PATH_MAX + 48], to[COL_PATH_MAX + 48];
    snprintf(part, sizeof(part), "%s/collection.before-sync-new.kaicards", s->col->folder);
    snprintf(to, sizeof(to), "%s/collection.before-sync.kaicards", s->col->folder);
    if (collectionEmpty(s->col))  // Nothing worth keeping mustn't push out what is.
        return true;
    bool ok = copyCollection(s->col, part);
    if (ok) {  // Only now: a copy that can't be made mustn't push out the others.
        ageBackups(s->col->folder);
        remove(to);
        ok = rename(part, to) == 0;
    }
    return ok || failWith(s, N_("The collection couldn't be copied first: is the SD card full?"));
}

static bool download(Sync *s)
{
    if (!backUp(s))
        return false;
    int media = s->marks.media_usn;
    memset(&s->marks, 0, sizeof(s->marks));  // Everything, from the start.
    s->marks.media_usn = media;
    s->stamp.first_day = 0;
    return transact(s, true);
}

static bool sendFile(Sync *s, const char *path)
{
    size_t size = 0;
    char *data = fileRead(path, &size);
    if (!data)
        return failWith(s, N_("The collection couldn't be read."));
    SyncReply reply;
    syncHttpProgress(s->http, &s->progress->progress);
    bool ok = syncHttpPost(s->http, "sync/upload", data, size, &reply);
    syncHttpProgress(s->http, NULL);
    free(data);
    if (!ok)
        return failReply(s, &reply);
    ok = reply.size == 2 && !memcmp(reply.data, "OK", 2);  // Anything else is why not.
    if (!ok)
        snprintf(s->result->detail, sizeof(s->result->detail), "%s", reply.data ? reply.data : "");
    syncReplyFree(&reply);
    return ok || failWith(s, N_("The server refused the collection."));
}

static bool upload(Sync *s)
{
    char path[COL_PATH_MAX + 32];
    snprintf(path, sizeof(path), "%s/upload.anki2", s->col->folder);
    SyncMarks m = s->marks;
    Collection *col = s->col;
    if (!colExec(col, "BEGIN IMMEDIATE"))
        return failWith(s, N_("The collection couldn't be written."));
    // Cards without a note (never shown) would make the server refuse it all.
    bool ok = syncTracking(col, false) &&
              colExec(col, "DELETE FROM notes WHERE mid NOT IN (SELECT id FROM notetypes);"
                           "DELETE FROM cards WHERE nid NOT IN (SELECT id FROM notes);"
                           "DELETE FROM sync_dirty; DELETE FROM sync_graves;") &&
              syncFileWrite(col, path, &m, &s->progress->cancel) && syncMarksSet(col, &m) && syncTracking(col, true);
    if (!ok) {
        if (s->progress->cancel)
            s->result->state = SYNC_CANCELLED;
        else
            failWith(s, N_("The collection couldn't be written."));
    }
    ok = ok && sendFile(s, path);
    remove(path);
    if (ok && colExec(col, "COMMIT")) {
        s->marks = m;
        return true;
    }
    if (ok)
        failWith(s, N_("The changes couldn't be written to the card."));
    colExec(col, "ROLLBACK");
    return false;
}

// --- The whole of it ---

static bool needsFull(const Sync *s)
{
    return !s->marks.linked || s->marks.scm != s->remote_scm || s->marks.usn > s->remote_usn;
}

static bool syncCards(Sync *s, SyncMode mode)
{
    SyncResult *r = s->result;
    if (mode == SYNC_UPLOAD)
        return upload(s);
    if (mode == SYNC_DOWNLOAD)
        return download(s);
    bool changed = syncAnyChange(s->col);
    if (s->marks.linked && s->marks.mod == s->remote_mod && s->marks.scm == s->remote_scm && !changed) {
        r->state = SYNC_NOTHING;
        return true;
    }
    bool empty = collectionEmpty(s->col);
    if (needsFull(s)) {
        if (empty)  // Nothing here to lose.
            return download(s);
        r->state = SYNC_CHOOSE;
        r->may_upload = true;
        r->may_download = !s->remote_empty;
        return false;
    }
    if (transact(s, false))
        return true;
    if (s->full_needed) {  // As Anki: joined sides that don't match end in one of them.
        r->state = SYNC_CHOOSE;
        r->may_upload = !empty;
        r->may_download = !s->remote_empty;
    }
    return false;
}

// The hour a study day starts is the server's: one changed here while signed out goes back to it.
static void useServersDay(Collection *col)
{
    json_t *config = syncRawGet(col, SYNC_CONFIG, 0);
    int64_t hour = syncNumber(config, "rollover", col->rollover);
    json_decref(config);
    if (hour >= 0 && hour <= 23 && hour != col->rollover && colSetMetaInt(col, "rollover", hour))
        col->rollover = (int)hour;
}

void syncRun(Collection *col, SyncHttp *h, SyncMode mode, SyncProgress *progress, SyncResult *result)
{
    memset(result, 0, sizeof(*result));
    Sync s = {.col = col, .http = h, .progress = progress, .result = result};
    progress->stage = SYNC_STAGE_CONNECT;
    if (mode != SYNC_UPLOAD)
        useServersDay(col);
    result->rollover = col->rollover;
    s.stamp.now = (int64_t)time(NULL);
    studyUnburyIfNewDay(col, s.stamp.now);  // Before counting what changed, as Anki does.
    syncMarksGet(col, &s.marks);
    s.stamp.first_day = s.marks.first_day;
    s.stamp.today = dayNumber(s.stamp.now, col->rollover);
    if (!askMeta(&s))
        return;
    progress->stage = SYNC_STAGE_CARDS;
    if (!syncCards(&s, mode))
        return;
    if (result->state != SYNC_NOTHING) {
        result->state = SYNC_DONE;
        result->collection_changed = true;
        result->rollover = col->rollover;
    }
    result->sent = progress->sent;
    result->received = progress->received;
    progress->stage = SYNC_STAGE_MEDIA;
    progress->sent = progress->received = 0;
    SyncMediaResult media = syncMedia(col, h, s.remote_media_usn, progress, &result->media_error);
    if (media == SYNC_MEDIA_CHANGED && result->state == SYNC_NOTHING)
        result->state = SYNC_DONE;
    if (media == SYNC_MEDIA_FAILED && progress->cancel)
        result->state = SYNC_CANCELLED;
}
