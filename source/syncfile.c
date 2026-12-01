// SPDX-License-Identifier: AGPL-3.0-or-later
#include "syncfile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "daytime.h"
#include "sha1.h"
#include "sqlite3.h"
#include "syncapply.h"
#include "syncjson.h"
#include "template.h"

#define UPLOAD_USN 1  // What's uploaded has number 0; what comes after, this one.
#define SECONDS_A_DAY 86400

static const char *const SCHEMA11 =
    "CREATE TABLE col(id integer PRIMARY KEY, crt integer NOT NULL, mod integer NOT NULL, scm integer NOT NULL,"
    " ver integer NOT NULL, dty integer NOT NULL, usn integer NOT NULL, ls integer NOT NULL, conf text NOT NULL,"
    " models text NOT NULL, decks text NOT NULL, dconf text NOT NULL, tags text NOT NULL);"
    "CREATE TABLE notes(id integer PRIMARY KEY, guid text NOT NULL, mid integer NOT NULL, mod integer NOT NULL,"
    " usn integer NOT NULL, tags text NOT NULL, flds text NOT NULL, sfld integer NOT NULL, csum integer NOT NULL,"
    " flags integer NOT NULL, data text NOT NULL);"
    "CREATE TABLE cards(id integer PRIMARY KEY, nid integer NOT NULL, did integer NOT NULL, ord integer NOT NULL,"
    " mod integer NOT NULL, usn integer NOT NULL, type integer NOT NULL, queue integer NOT NULL, due integer NOT NULL,"
    " ivl integer NOT NULL, factor integer NOT NULL, reps integer NOT NULL, lapses integer NOT NULL,"
    " left integer NOT NULL, odue integer NOT NULL, odid integer NOT NULL, flags integer NOT NULL, data text NOT NULL);"
    "CREATE TABLE revlog(id integer PRIMARY KEY, cid integer NOT NULL, usn integer NOT NULL, ease integer NOT NULL,"
    " ivl integer NOT NULL, lastIvl integer NOT NULL, factor integer NOT NULL, time integer NOT NULL,"
    " type integer NOT NULL);"
    "CREATE TABLE graves(usn integer NOT NULL, oid integer NOT NULL, type integer NOT NULL);"
    "CREATE INDEX ix_notes_usn ON notes(usn); CREATE INDEX ix_cards_usn ON cards(usn);"
    "CREATE INDEX ix_revlog_usn ON revlog(usn); CREATE INDEX ix_cards_nid ON cards(nid);"
    "CREATE INDEX ix_cards_sched ON cards(did, queue, due); CREATE INDEX ix_revlog_cid ON revlog(cid);"
    "CREATE INDEX ix_notes_csum ON notes(csum);";

typedef struct {
    Collection *col;
    sqlite3 *db;
    SyncStamp stamp;
    const volatile bool *cancel;
} Writer;

static void bindJson(sqlite3_stmt *st, int i, const json_t *v)
{
    if (json_is_integer(v))
        sqlite3_bind_int64(st, i, json_integer_value(v));
    else
        sqlite3_bind_text(st, i, json_string_value(v) ? json_string_value(v) : "", -1, SQLITE_TRANSIENT);
}

// A note's sort field and the number Anki finds its first field by: the start of its SHA-1.
static bool setNoteIndex(json_t *note, const Notetype *nt)
{
    const char *flds = json_string_value(json_array_get(note, 6));
    char *sort = flds ? noteFieldText(flds, nt->sort_idx) : NULL, *first = flds ? noteFieldText(flds, 0) : NULL;
    if (sort && first) {
        uint8_t digest[20];
        Sha1 s;
        sha1Init(&s);
        sha1Add(&s, first, strlen(first));
        sha1Finish(&s, digest);
        uint32_t sum = (uint32_t)digest[0] << 24 | (uint32_t)digest[1] << 16 | (uint32_t)digest[2] << 8 | digest[3];
        json_array_set_new(note, 7, json_string(sort));
        json_array_set_new(note, 8, json_integer(sum));
    }
    free(sort);
    free(first);
    return sort && first;
}

static json_t *noteRow(Collection *col, int64_t id, const SyncStamp *stamp)
{
    json_t *j = syncNoteJson(col, id, stamp);
    Notetype nt;
    if (!j || !colNotetypeGet(col, (int64_t)json_integer_value(json_array_get(j, 2)), &nt)) {
        json_decref(j);
        return NULL;
    }
    bool ok = setNoteIndex(j, &nt);
    notetypeFree(&nt);
    if (ok)
        return j;
    json_decref(j);
    return NULL;
}

// Copies a table: each id of the query as JSON, its members in order.
static bool copyRows(Writer *w, const char *query, const char *insert,
                     json_t *(*to_json)(Collection *, int64_t, const SyncStamp *))
{
    sqlite3_stmt *ids = colPrepare(w->col, query), *add = NULL;
    bool ok = ids && sqlite3_prepare_v2(w->db, insert, -1, &add, NULL) == SQLITE_OK;
    int rc = SQLITE_DONE;
    while (ok && (rc = sqlite3_step(ids)) == SQLITE_ROW) {
        json_t *row = to_json(w->col, sqlite3_column_int64(ids, 0), &w->stamp);
        ok = row && !(w->cancel && *w->cancel);
        for (size_t i = 0; ok && i < json_array_size(row); i++)
            bindJson(add, (int)i + 1, json_array_get(row, i));
        ok = ok && sqlite3_step(add) == SQLITE_DONE && sqlite3_reset(add) == SQLITE_OK;
        json_decref(row);
    }
    sqlite3_finalize(ids);
    sqlite3_finalize(add);
    return ok && rc == SQLITE_DONE;
}

// Every record of a kind as {"id": {...}}; kept too, as the server will have them.
static json_t *objects(Writer *w, const char *table, const char *kind,
                       json_t *(*to_json)(Collection *, int64_t, const SyncStamp *))
{
    char sql[64];
    snprintf(sql, sizeof(sql), "SELECT id FROM %s", table);
    sqlite3_stmt *st = colPrepare(w->col, sql);
    json_t *all = st ? json_object() : NULL;
    while (all && sqlite3_step(st) == SQLITE_ROW) {
        int64_t id = sqlite3_column_int64(st, 0);
        char key[24];
        snprintf(key, sizeof(key), "%lld", (long long)id);
        json_t *one = to_json(w->col, id, &w->stamp);
        if (!one || !syncRawPut(w->col, kind, id, one) || json_object_set(all, key, one) != 0) {
            json_decref(all);
            all = NULL;
        }
        json_decref(one);
    }
    sqlite3_finalize(st);
    return all;
}

// Filtered decks go as they came: empty, as their cards are in their own decks.
static bool addFiltered(Writer *w, json_t *decks)
{
    sqlite3_stmt *st = colPrepare(w->col, "SELECT id FROM sync_raw WHERE kind = 'f'");
    while (st && sqlite3_step(st) == SQLITE_ROW) {
        int64_t id = sqlite3_column_int64(st, 0);
        char key[24];
        snprintf(key, sizeof(key), "%lld", (long long)id);
        json_t *one = syncRawGet(w->col, SYNC_FILTERED, id);
        if (one)
            json_object_set_new(decks, key, one);
    }
    sqlite3_finalize(st);
    return st != NULL;
}

static bool bindText(sqlite3_stmt *st, int i, json_t *json)
{
    char *text = json ? json_dumps(json, JSON_COMPACT) : NULL;
    if (text)
        sqlite3_bind_text(st, i, text, -1, SQLITE_TRANSIENT);
    free(text);
    return text != NULL;
}

static bool writeCol(Writer *w, const SyncMarks *marks)
{
    json_t *types = objects(w, "notetypes", SYNC_NOTETYPE, syncNotetypeJson);
    json_t *decks = objects(w, "decks", SYNC_DECK, syncDeckJson);
    json_t *presets = objects(w, "presets", SYNC_PRESET, syncPresetJson);
    json_t *config = syncConfigJson(w->col, marks->crt, &w->stamp);
    sqlite3_stmt *st = NULL;
    bool ok = types && decks && presets && config && addFiltered(w, decks) &&
              syncRawPut(w->col, SYNC_CONFIG, 0, config) &&
              sqlite3_prepare_v2(w->db, "INSERT INTO col VALUES(1,?,?,?,11,0,?,?,?,?,?,?,'{}')", -1, &st, NULL) == SQLITE_OK;
    if (ok) {
        sqlite3_bind_int64(st, 1, marks->crt);
        sqlite3_bind_int64(st, 2, marks->mod);
        sqlite3_bind_int64(st, 3, marks->scm);
        sqlite3_bind_int(st, 4, marks->usn);
        sqlite3_bind_int64(st, 5, marks->mod);
        ok = bindText(st, 6, config) && bindText(st, 7, types) && bindText(st, 8, decks) && bindText(st, 9, presets) &&
             sqlite3_step(st) == SQLITE_DONE;
    }
    sqlite3_finalize(st);
    json_decref(types);
    json_decref(decks);
    json_decref(presets);
    json_decref(config);
    return ok;
}

// Day 0: the server's, or the day of the oldest thing here (a due before it would be negative).
static void chooseCreation(Writer *w, SyncMarks *marks)
{
    if (marks->crt > 0)
        return;
    int64_t oldest = syncQueryInt(w->col, "SELECT min(id) FROM (SELECT min(id) AS id FROM notes WHERE id > 1000000000000"
                                          " UNION ALL SELECT min(id) FROM revlog WHERE id > 1000000000000)", 0,
                                  w->stamp.now * 1000) / 1000;
    int64_t due = syncQueryInt(w->col, "SELECT min(due) FROM cards WHERE type = 2", 0, w->stamp.today);
    int64_t day = dayNumber(oldest, w->col->rollover);
    day = due > 0 && due < day ? due : day;
    marks->first_day = day < w->stamp.today ? day : w->stamp.today;
    marks->crt = dayStart(marks->first_day, w->col->rollover);
}

static bool writeAll(Writer *w, SyncMarks *marks)
{
    if (sqlite3_exec(w->db, "PRAGMA journal_mode = OFF; PRAGMA synchronous = OFF; BEGIN;", NULL, NULL, NULL) != SQLITE_OK ||
        sqlite3_exec(w->db, SCHEMA11, NULL, NULL, NULL) != SQLITE_OK)
        return false;
    chooseCreation(w, marks);
    w->stamp.first_day = marks->first_day;
    marks->mod = marks->scm = w->stamp.now * 1000;
    marks->usn = UPLOAD_USN;
    marks->linked = true;
    return writeCol(w, marks) &&
           copyRows(w, "SELECT id FROM notes",
                    "INSERT INTO notes VALUES(?,?,?,?,?,?,?,?,?,?,?)", noteRow) &&
           copyRows(w, "SELECT id FROM cards", "INSERT INTO cards VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                    syncCardJson) &&
           copyRows(w, "SELECT id FROM revlog", "INSERT INTO revlog VALUES(?,?,?,?,?,?,?,?,?)", syncRevlogJson) &&
           sqlite3_exec(w->db, "COMMIT", NULL, NULL, NULL) == SQLITE_OK;
}

bool syncFileWrite(Collection *col, const char *path, SyncMarks *marks, const volatile bool *cancel)
{
    remove(path);
    Writer w = {.col = col, .cancel = cancel};
    w.stamp.now = (int64_t)time(NULL);
    w.stamp.today = dayNumber(w.stamp.now, col->rollover);
    bool ok = sqlite3_open_v2(path, &w.db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL) == SQLITE_OK &&
              writeAll(&w, marks);
    ok = sqlite3_close(w.db) == SQLITE_OK && ok;
    if (!ok)
        remove(path);
    return ok;
}
