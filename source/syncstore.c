// SPDX-License-Identifier: AGPL-3.0-or-later
#include "syncstore.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "sqlite3.h"

// No "INSERT OR REPLACE" in a trigger: the statement that fires it (an upsert) has its own conflict rule, used instead.
#define TRACKED "(SELECT value FROM meta WHERE key = 'sync_on') = 1"
#define NOTE_CHANGE(name, event, table, kind, id)                                                  \
    "CREATE TRIGGER IF NOT EXISTS " name " AFTER " event " ON " table " WHEN " TRACKED             \
    " BEGIN DELETE FROM sync_dirty WHERE kind = '" kind "' AND id = new." id ";" \
    " INSERT INTO sync_dirty VALUES('" kind "', new." id ", strftime('%s', 'now')); END;"
#define NOTE_DELETE(name, table, kind, grave)                                                      \
    "CREATE TRIGGER IF NOT EXISTS " name " AFTER DELETE ON " table " WHEN " TRACKED                \
    " BEGIN DELETE FROM sync_dirty WHERE kind = '" kind "' AND id = old.id; " grave " END;"
#define GRAVE(number) "DELETE FROM sync_graves WHERE kind = " number " AND id = old.id; INSERT INTO sync_graves VALUES(" number ", old.id);"

static const char *const SCHEMA =
    "CREATE TABLE IF NOT EXISTS sync_dirty(kind TEXT, id INT, mtime INT, PRIMARY KEY(kind, id)) WITHOUT ROWID;"
    "CREATE TABLE IF NOT EXISTS sync_graves(kind INT, id INT, PRIMARY KEY(kind, id)) WITHOUT ROWID;"
    "CREATE TABLE IF NOT EXISTS sync_raw(kind TEXT, id INT, json TEXT, PRIMARY KEY(kind, id)) WITHOUT ROWID;"
    "CREATE TABLE IF NOT EXISTS sync_media(name TEXT PRIMARY KEY, sha1 TEXT NOT NULL, pending INT NOT NULL);"
    NOTE_CHANGE("sync_card_add", "INSERT", "cards", "c", "id")
    NOTE_CHANGE("sync_card_set", "UPDATE", "cards", "c", "id")
    NOTE_CHANGE("sync_note_add", "INSERT", "notes", "n", "id")
    NOTE_CHANGE("sync_note_set", "UPDATE", "notes", "n", "id")
    NOTE_CHANGE("sync_revlog_add", "INSERT", "revlog", "r", "id")
    NOTE_CHANGE("sync_deck_add", "INSERT", "decks", "d", "id")
    NOTE_CHANGE("sync_deck_set", "UPDATE", "decks", "d", "id")
    NOTE_CHANGE("sync_daily_add", "INSERT", "daily", "d", "did")
    NOTE_CHANGE("sync_daily_set", "UPDATE", "daily", "d", "did")
    NOTE_CHANGE("sync_preset_add", "INSERT", "presets", "p", "id")
    NOTE_CHANGE("sync_preset_set", "UPDATE", "presets", "p", "id")
    NOTE_CHANGE("sync_type_add", "INSERT", "notetypes", "t", "id")
    NOTE_CHANGE("sync_type_set", "UPDATE", "notetypes", "t", "id")
    NOTE_DELETE("sync_card_del", "cards", "c", GRAVE("0"))
    NOTE_DELETE("sync_note_del", "notes", "n", GRAVE("1"))
    NOTE_DELETE("sync_deck_del", "decks", "d", GRAVE("2"))
    NOTE_DELETE("sync_revlog_del", "revlog", "r", "");

bool syncStoreInit(Collection *col)
{
    return colExec(col, SCHEMA);
}

void syncMarksGet(Collection *col, SyncMarks *out)
{
    out->linked = colMetaInt(col, "sync_linked", 0) == 1;
    out->mod = colMetaInt(col, "sync_mod", 0);
    out->scm = colMetaInt(col, "sync_scm", 0);
    out->usn = (int)colMetaInt(col, "sync_usn", 0);
    out->crt = colMetaInt(col, "sync_crt", 0);
    out->first_day = colMetaInt(col, "sync_first_day", 0);
    out->media_usn = (int)colMetaInt(col, "sync_media_usn", 0);
}

bool syncMarksSet(Collection *col, const SyncMarks *m)
{
    return colSetMetaInt(col, "sync_linked", m->linked) && colSetMetaInt(col, "sync_mod", m->mod) &&
           colSetMetaInt(col, "sync_scm", m->scm) && colSetMetaInt(col, "sync_usn", m->usn) &&
           colSetMetaInt(col, "sync_crt", m->crt) && colSetMetaInt(col, "sync_first_day", m->first_day) &&
           colSetMetaInt(col, "sync_media_usn", m->media_usn);
}

bool syncStoreForget(Collection *col)
{
    return colExec(col, "SAVEPOINT sp_forget; DELETE FROM sync_dirty; DELETE FROM sync_graves; DELETE FROM sync_raw;"
                        " DELETE FROM sync_media; DELETE FROM meta WHERE key LIKE 'sync\\_%' ESCAPE '\\';"
                        " RELEASE sp_forget;");
}

bool syncTracking(Collection *col, bool on)
{
    return colSetMetaInt(col, "sync_on", on);
}

static sqlite3_stmt *keyed(Collection *col, const char *sql, const char *kind, int64_t id)
{
    sqlite3_stmt *st = colPrepare(col, sql);
    if (st) {
        sqlite3_bind_text(st, 1, kind, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 2, id);
    }
    return st;
}

static bool done(sqlite3_stmt *st)
{
    if (!st)
        return false;
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE || rc == SQLITE_ROW;
}

bool syncDirty(Collection *col, const char *kind, int64_t id, int64_t *mtime)
{
    sqlite3_stmt *st = keyed(col, "SELECT mtime FROM sync_dirty WHERE kind = ? AND id = ?", kind, id);
    bool found = st && sqlite3_step(st) == SQLITE_ROW;
    if (found && mtime)
        *mtime = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    return found;
}

bool syncMarkDirty(Collection *col, const char *kind, int64_t id)
{
    return done(keyed(col, "INSERT OR REPLACE INTO sync_dirty VALUES(?, ?, strftime('%s', 'now'))", kind, id));
}

bool syncClean(Collection *col, const char *kind, int64_t id)
{
    return done(keyed(col, "DELETE FROM sync_dirty WHERE kind = ? AND id = ?", kind, id));
}

bool syncAnyChange(Collection *col)
{
    return syncQueryInt(col, "SELECT EXISTS(SELECT 1 FROM sync_dirty) OR EXISTS(SELECT 1 FROM sync_graves)", 0, 1) != 0;
}

int syncDirtyIds(Collection *col, const char *kind, int64_t **out)
{
    *out = NULL;
    sqlite3_stmt *st = colPrepare(col, "SELECT id FROM sync_dirty WHERE kind = ? ORDER BY id");
    if (!st)
        return -1;
    sqlite3_bind_text(st, 1, kind, -1, SQLITE_TRANSIENT);
    int n = 0, cap = 0, rc;
    int64_t *ids = NULL;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        if (n == cap) {
            cap = cap ? cap * 2 : 64;
            int64_t *grown = realloc(ids, (size_t)cap * sizeof(int64_t));
            if (!grown)
                break;
            ids = grown;
        }
        ids[n++] = sqlite3_column_int64(st, 0);
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {  // Half a list would leave changes behind.
        free(ids);
        return -1;
    }
    *out = ids;
    return n;
}

json_t *syncRawGet(Collection *col, const char *kind, int64_t id)
{
    sqlite3_stmt *st = keyed(col, "SELECT json FROM sync_raw WHERE kind = ? AND id = ?", kind, id);
    const unsigned char *text = st && sqlite3_step(st) == SQLITE_ROW ? sqlite3_column_text(st, 0) : NULL;
    json_t *json = text ? json_loads((const char *)text, JSON_ALLOW_NUL, NULL) : NULL;
    sqlite3_finalize(st);
    return json;
}

bool syncRawPut(Collection *col, const char *kind, int64_t id, const json_t *json)
{
    char *text = json_dumps(json, JSON_COMPACT | JSON_ENCODE_ANY);
    sqlite3_stmt *st = text ? colPrepare(col, "INSERT OR REPLACE INTO sync_raw VALUES(?, ?, ?)") : NULL;
    if (st) {
        sqlite3_bind_text(st, 1, kind, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 2, id);
        sqlite3_bind_text(st, 3, text, -1, SQLITE_TRANSIENT);
    }
    free(text);
    return done(st);
}

bool syncRawDelete(Collection *col, const char *kind, int64_t id)
{
    return done(keyed(col, "DELETE FROM sync_raw WHERE kind = ? AND id = ?", kind, id));
}

int64_t syncQueryInt(Collection *col, const char *sql, int64_t id, int64_t fallback)
{
    sqlite3_stmt *st = colPrepare(col, sql);
    if (!st)
        return fallback;
    if (sqlite3_bind_parameter_count(st) > 0)
        sqlite3_bind_int64(st, 1, id);
    int64_t v = sqlite3_step(st) == SQLITE_ROW && sqlite3_column_type(st, 0) != SQLITE_NULL ? sqlite3_column_int64(st, 0)
                                                                                            : fallback;
    sqlite3_finalize(st);
    return v;
}

bool syncExecId(Collection *col, const char *sql, int64_t id)
{
    sqlite3_stmt *st = colPrepare(col, sql);
    if (st)
        sqlite3_bind_int64(st, 1, id);
    return done(st);
}
