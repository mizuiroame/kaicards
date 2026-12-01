// SPDX-License-Identifier: AGPL-3.0-or-later
#include "collection.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "applog.h"
#include "sqlite3.h"
#include "syncstore.h"
#include "template.h"

#define SCHEMA_VERSION 1

static const char *const SCHEMA =
    "CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value INTEGER);"
    "CREATE TABLE IF NOT EXISTS presets(id INTEGER PRIMARY KEY, name TEXT, new_per_day INT, reviews_per_day INT,"
    " learn_steps TEXT, relearn_steps TEXT, graduating_ivl INT, easy_ivl INT, starting_ease REAL, easy_bonus REAL,"
    " hard_multiplier REAL, interval_modifier REAL, lapse_multiplier REAL, minimum_lapse_ivl INT, maximum_ivl INT,"
    " leech_threshold INT, leech_suspend INT, fsrs INT, desired_retention REAL, weights TEXT, new_random INT,"
    " bury_new INT, bury_reviews INT);"
    "CREATE TABLE IF NOT EXISTS decks(id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE COLLATE NOCASE,"
    " preset INT NOT NULL DEFAULT 1, collapsed INT NOT NULL DEFAULT 0, mtime INT NOT NULL DEFAULT 0);"
    "CREATE TABLE IF NOT EXISTS notetypes(id INTEGER PRIMARY KEY, name TEXT, kind INT, css TEXT, sort_idx INT,"
    " mtime INT);"
    "CREATE TABLE IF NOT EXISTS fields(ntid INT, ord INT, name TEXT, PRIMARY KEY(ntid, ord));"
    "CREATE TABLE IF NOT EXISTS templates(ntid INT, ord INT, name TEXT, qfmt TEXT, afmt TEXT,"
    " PRIMARY KEY(ntid, ord));"
    "CREATE TABLE IF NOT EXISTS notes(id INTEGER PRIMARY KEY, guid TEXT NOT NULL, mid INT NOT NULL, mod INT NOT NULL,"
    " tags TEXT NOT NULL, flds TEXT NOT NULL, sfld TEXT NOT NULL, csum INT NOT NULL);"
    "CREATE TABLE IF NOT EXISTS cards(id INTEGER PRIMARY KEY, nid INT NOT NULL, did INT NOT NULL, ord INT NOT NULL,"
    " mod INT NOT NULL, type INT NOT NULL, queue INT NOT NULL, due INT NOT NULL, ivl INT NOT NULL,"
    " factor INT NOT NULL, reps INT NOT NULL, lapses INT NOT NULL, left INT NOT NULL, flags INT NOT NULL,"
    " stability REAL, difficulty REAL, last_review INT NOT NULL DEFAULT -1);"
    "CREATE TABLE IF NOT EXISTS revlog(id INTEGER PRIMARY KEY, cid INT NOT NULL, ease INT NOT NULL, ivl INT NOT NULL,"
    " last_ivl INT NOT NULL, factor INT NOT NULL, time INT NOT NULL, type INT NOT NULL);"
    "CREATE TABLE IF NOT EXISTS media(name TEXT PRIMARY KEY, file TEXT NOT NULL UNIQUE);"
    "CREATE TABLE IF NOT EXISTS daily(did INT, day INT, new_done INT NOT NULL DEFAULT 0,"
    " rev_done INT NOT NULL DEFAULT 0, PRIMARY KEY(did, day));"
    "CREATE INDEX IF NOT EXISTS ix_cards_sched ON cards(did, queue, due);"
    "CREATE INDEX IF NOT EXISTS ix_cards_nid ON cards(nid);"
    "CREATE INDEX IF NOT EXISTS ix_notes_guid ON notes(guid);"
    "CREATE INDEX IF NOT EXISTS ix_revlog_cid ON revlog(cid);";

sqlite3_stmt *colPrepare(Collection *col, const char *sql)
{
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(col->db, sql, -1, &st, NULL) != SQLITE_OK)
        return NULL;
    return st;
}

static sqlite3_stmt *prepare(Collection *col, const char *sql)
{
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(col->db, sql, -1, &st, NULL) != SQLITE_OK)
        return NULL;
    return st;
}

// Runs a statement that returns no rows; finalizes it.
static bool finish(sqlite3_stmt *st)
{
    if (!st)
        return false;
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE || rc == SQLITE_ROW;
}

static void bindText(sqlite3_stmt *st, int i, const char *text)
{
    sqlite3_bind_text(st, i, text ? text : "", -1, SQLITE_TRANSIENT);
}

static char *dupColumn(sqlite3_stmt *st, int i)
{
    const unsigned char *t = sqlite3_column_text(st, i);
    return strdup(t ? (const char *)t : "");
}

static void copyColumn(sqlite3_stmt *st, int i, char *out, size_t size)
{
    const unsigned char *t = sqlite3_column_text(st, i);
    snprintf(out, size, "%s", t ? (const char *)t : "");
}

bool colExec(Collection *col, const char *sql)
{
    return sqlite3_exec(col->db, sql, NULL, NULL, NULL) == SQLITE_OK;
}

const char *colError(const Collection *col)
{
    return col->db ? sqlite3_errmsg(col->db) : "not open";
}

int64_t colMetaInt(Collection *col, const char *key, int64_t fallback)
{
    sqlite3_stmt *st = prepare(col, "SELECT value FROM meta WHERE key = ?");
    if (!st)
        return fallback;
    bindText(st, 1, key);
    int64_t v = sqlite3_step(st) == SQLITE_ROW ? sqlite3_column_int64(st, 0) : fallback;
    sqlite3_finalize(st);
    return v;
}

bool colSetMetaInt(Collection *col, const char *key, int64_t value)
{
    sqlite3_stmt *st = prepare(col, "INSERT OR REPLACE INTO meta(key, value) VALUES(?, ?)");
    if (!st)
        return false;
    bindText(st, 1, key);
    sqlite3_bind_int64(st, 2, value);
    return finish(st);
}

static bool ensureDefaults(Collection *col)
{
    Preset p;
    if (!colPresetGet(col, DEFAULT_PRESET_ID, &p)) {
        presetDefaults(&p);
        if (!colPresetSave(col, &p))
            return false;
    }
    Deck d;
    if (!colDeckGet(col, DEFAULT_DECK_ID, &d)) {
        sqlite3_stmt *st = prepare(col, "INSERT INTO decks(id, name, preset) VALUES(1, 'Default', 1)");
        if (!finish(st))
            return false;
    }
    if (colMetaInt(col, "schema", 0) == 0)
        colSetMetaInt(col, "schema", SCHEMA_VERSION);
    return colAddStockNotetypes(col);
}

bool colOpen(Collection *col, const char *folder)
{
    memset(col, 0, sizeof(*col));
    col->rollover = 4;
    snprintf(col->folder, sizeof(col->folder), "%s", folder);
    snprintf(col->media, sizeof(col->media), "%s/media", folder);
    mkdir(col->media, 0777);
    char path[COL_PATH_MAX + 32];
    snprintf(path, sizeof(path), "%s/collection.kaicards", folder);
    int rc = sqlite3_open_v2(path, &col->db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
    if (rc != SQLITE_OK) {
        appLog("collection: open %s: %d %s", path, rc, col->db ? sqlite3_errmsg(col->db) : "");
        sqlite3_close(col->db);
        col->db = NULL;
        return false;
    }
    const char *step = "pragmas";
    bool ok = colExec(col, "PRAGMA journal_mode = TRUNCATE; PRAGMA synchronous = NORMAL; PRAGMA foreign_keys = OFF;");
    if (ok) {
        step = "schema";
        ok = colExec(col, SCHEMA);
    }
    if (ok) {
        step = "defaults";
        ok = ensureDefaults(col);
    }
    if (ok) {
        step = "sync";
        ok = syncStoreInit(col);
    }
    if (!ok) {
        appLog("collection: %s failed: %d %s", step, sqlite3_extended_errcode(col->db), sqlite3_errmsg(col->db));
        colClose(col);
        return false;
    }
    appLog("collection: open (%s)", path);
    col->rollover = (int)colMetaInt(col, "rollover", 4);
    return true;
}

void colClose(Collection *col)
{
    if (col->db)
        sqlite3_close(col->db);
    col->db = NULL;
}

// --- Decks ---

int deckLevels(const char *name)
{
    int n = 1;
    for (const char *s = name; (s = strstr(s, "::")); s += 2)
        n++;
    return n;
}

const char *deckLeaf(const char *name)
{
    const char *leaf = name;
    for (const char *s = name; (s = strstr(s, "::")); s += 2)
        leaf = s + 2;
    return leaf;
}

int deckCompare(const char *a, const char *b)
{
    for (;;) {
        const char *ea = strstr(a, "::"), *eb = strstr(b, "::");
        size_t la = ea ? (size_t)(ea - a) : strlen(a), lb = eb ? (size_t)(eb - b) : strlen(b);
        size_t n = la < lb ? la : lb;
        for (size_t i = 0; i < n; i++) {
            int ca = tolower((unsigned char)a[i]), cb = tolower((unsigned char)b[i]);
            if (ca != cb)
                return ca - cb;
        }
        if (la != lb)
            return la < lb ? -1 : 1;
        if (!ea || !eb)
            return (ea ? 1 : 0) - (eb ? 1 : 0);
        a = ea + 2;
        b = eb + 2;
    }
}

static int compareDecks(const void *a, const void *b)
{
    return deckCompare(((const Deck *)a)->name, ((const Deck *)b)->name);
}

static void readDeck(sqlite3_stmt *st, Deck *d)
{
    d->id = sqlite3_column_int64(st, 0);
    copyColumn(st, 1, d->name, sizeof(d->name));
    d->preset = sqlite3_column_int64(st, 2);
    d->collapsed = sqlite3_column_int(st, 3) != 0;
}

int colDecks(Collection *col, Deck **out)
{
    *out = NULL;
    sqlite3_stmt *st = prepare(col, "SELECT id, name, preset, collapsed FROM decks");
    if (!st)
        return 0;
    int n = 0, cap = 0;
    Deck *list = NULL;
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (n == cap) {
            cap = cap ? cap * 2 : 16;
            Deck *grown = realloc(list, (size_t)cap * sizeof(Deck));
            if (!grown)
                break;
            list = grown;
        }
        readDeck(st, &list[n++]);
    }
    sqlite3_finalize(st);
    if (n > 1)
        qsort(list, (size_t)n, sizeof(Deck), compareDecks);
    *out = list;
    return n;
}

bool colDeckGet(Collection *col, int64_t id, Deck *out)
{
    sqlite3_stmt *st = prepare(col, "SELECT id, name, preset, collapsed FROM decks WHERE id = ?");
    if (!st)
        return false;
    sqlite3_bind_int64(st, 1, id);
    bool found = sqlite3_step(st) == SQLITE_ROW;
    if (found)
        readDeck(st, out);
    sqlite3_finalize(st);
    return found;
}

static int64_t deckIdByName(Collection *col, const char *name)
{
    sqlite3_stmt *st = prepare(col, "SELECT id FROM decks WHERE name = ?");
    if (!st)
        return 0;
    bindText(st, 1, name);
    int64_t id = sqlite3_step(st) == SQLITE_ROW ? sqlite3_column_int64(st, 0) : 0;
    sqlite3_finalize(st);
    return id;
}

// A name cleaned: no empty levels, no spaces around them.
static void tidyDeckName(const char *name, char *out, size_t size)
{
    size_t o = 0;
    const char *s = name;
    while (*s && o + 1 < size) {
        const char *end = strstr(s, "::");
        size_t len = end ? (size_t)(end - s) : strlen(s);
        while (len && isspace((unsigned char)*s)) {
            s++;
            len--;
        }
        while (len && isspace((unsigned char)s[len - 1]))
            len--;
        if (len) {
            if (o && o + 2 < size) {
                out[o++] = ':';
                out[o++] = ':';
            }
            for (size_t i = 0; i < len && o + 1 < size; i++)
                out[o++] = s[i];
        }
        if (!end)
            break;
        s = end + 2;
    }
    out[o] = 0;
}

int64_t colDeckEnsure(Collection *col, const char *name)
{
    char tidy[DECK_NAME_MAX];
    tidyDeckName(name, tidy, sizeof(tidy));
    if (!tidy[0])
        return DEFAULT_DECK_ID;
    int64_t id = deckIdByName(col, tidy);
    if (id)
        return id;
    int64_t parent_preset = DEFAULT_PRESET_ID;
    char *cut = strstr(tidy, "::") ? (char *)deckLeaf(tidy) - 2 : NULL;
    if (cut) {  // Its parent first.
        *cut = 0;
        int64_t parent = colDeckEnsure(col, tidy);
        Deck p;
        if (parent && colDeckGet(col, parent, &p))
            parent_preset = p.preset;
        *cut = ':';
    }
    id = colNewId(col, "decks");
    sqlite3_stmt *st = prepare(col, "INSERT INTO decks(id, name, preset, mtime) VALUES(?, ?, ?, ?)");
    if (!st)
        return 0;
    sqlite3_bind_int64(st, 1, id);
    bindText(st, 2, tidy);
    sqlite3_bind_int64(st, 3, parent_preset);
    sqlite3_bind_int64(st, 4, (int64_t)time(NULL));
    return finish(st) ? id : 0;
}

bool colDeckSetCollapsed(Collection *col, int64_t id, bool collapsed)
{
    sqlite3_stmt *st = prepare(col, "UPDATE decks SET collapsed = ? WHERE id = ?");
    if (!st)
        return false;
    sqlite3_bind_int(st, 1, collapsed);
    sqlite3_bind_int64(st, 2, id);
    return finish(st);
}

bool colDeckSetPreset(Collection *col, int64_t id, int64_t preset)
{
    sqlite3_stmt *st = prepare(col, "UPDATE decks SET preset = ? WHERE id = ?");
    if (!st)
        return false;
    sqlite3_bind_int64(st, 1, preset);
    sqlite3_bind_int64(st, 2, id);
    return finish(st);
}

int colDeckTree(Collection *col, int64_t id, int64_t *out, int max)
{
    Deck root;
    if (!colDeckGet(col, id, &root) || max < 1)
        return 0;
    int n = 0;
    out[n++] = id;
    sqlite3_stmt *st = prepare(col, "SELECT id FROM decks WHERE substr(name, 1, ?) = ? COLLATE NOCASE");
    if (!st)
        return n;
    char prefix[DECK_NAME_MAX + 4];
    snprintf(prefix, sizeof(prefix), "%s::", root.name);
    sqlite3_bind_int(st, 1, (int)strlen(prefix));
    bindText(st, 2, prefix);
    while (n < max && sqlite3_step(st) == SQLITE_ROW)
        out[n++] = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    return n;
}

bool colDeckRename(Collection *col, int64_t id, const char *name)
{
    char tidy[DECK_NAME_MAX];
    tidyDeckName(name, tidy, sizeof(tidy));
    Deck d;
    if (!tidy[0] || !colDeckGet(col, id, &d))
        return false;
    int64_t taken = deckIdByName(col, tidy);
    if (taken && taken != id)
        return false;
    int64_t ids[1024];
    int n = colDeckTree(col, id, ids, 1024);
    size_t old_len = strlen(d.name);
    bool ok = colExec(col, "SAVEPOINT sp_rename");
    for (int i = 0; i < n && ok; i++) {
        Deck sub;
        if (!colDeckGet(col, ids[i], &sub))
            continue;
        char renamed[DECK_NAME_MAX * 2];
        snprintf(renamed, sizeof(renamed), "%s%s", tidy, sub.name + old_len);
        sqlite3_stmt *st = prepare(col, "UPDATE decks SET name = ? WHERE id = ?");
        if (!st) {
            ok = false;
            break;
        }
        bindText(st, 1, renamed);
        sqlite3_bind_int64(st, 2, ids[i]);
        ok = finish(st);
    }
    if (ok && strstr(tidy, "::")) {  // Its new parents.
        char parent[DECK_NAME_MAX];
        snprintf(parent, sizeof(parent), "%s", tidy);
        *((char *)deckLeaf(parent) - 2) = 0;
        ok = colDeckEnsure(col, parent) != 0;
    }
    colExec(col, ok ? "RELEASE sp_rename" : "ROLLBACK TO sp_rename");
    if (!ok)
        colExec(col, "RELEASE sp_rename");
    return ok;
}

bool colDeckDelete(Collection *col, int64_t id)
{
    int64_t ids[1024];
    int n = colDeckTree(col, id, ids, 1024);
    if (!n)
        return false;
    bool ok = colExec(col, "SAVEPOINT sp_del");
    for (int i = 0; i < n && ok; i++) {
        char sql[256];
        snprintf(sql, sizeof(sql), "DELETE FROM cards WHERE did = %lld;", (long long)ids[i]);
        ok = colExec(col, sql);
        if (ok && ids[i] != DEFAULT_DECK_ID) {
            snprintf(sql, sizeof(sql), "DELETE FROM decks WHERE id = %lld;", (long long)ids[i]);
            ok = colExec(col, sql);
        }
    }
    if (ok)
        ok = colExec(col, "DELETE FROM notes WHERE id NOT IN (SELECT nid FROM cards);");  // Their reviews stay, as in Anki.
    colExec(col, ok ? "RELEASE sp_del" : "ROLLBACK TO sp_del");
    if (!ok)
        colExec(col, "RELEASE sp_del");
    return ok;
}

// --- Presets ---

static void weightsText(const Preset *p, char *out, size_t size)
{
    size_t used = 0;
    out[0] = 0;
    for (int i = 0; i < p->weight_count && used < size; i++)
        used += (size_t)snprintf(out + used, size - used, "%s%.4f", i ? " " : "", (double)p->weights[i]);
}

bool colPresetSave(Collection *col, const Preset *p)
{
    sqlite3_stmt *st = prepare(col, "INSERT OR REPLACE INTO presets VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    if (!st)
        return false;
    char learn[160], relearn[160], weights[400];
    presetFormatSteps(p->learn_steps, p->learn_count, learn, sizeof(learn));
    presetFormatSteps(p->relearn_steps, p->relearn_count, relearn, sizeof(relearn));
    weightsText(p, weights, sizeof(weights));
    int i = 1;
    sqlite3_bind_int64(st, i++, p->id);
    bindText(st, i++, p->name);
    sqlite3_bind_int(st, i++, p->new_per_day);
    sqlite3_bind_int(st, i++, p->reviews_per_day);
    bindText(st, i++, learn);
    bindText(st, i++, relearn);
    sqlite3_bind_int(st, i++, p->graduating_ivl);
    sqlite3_bind_int(st, i++, p->easy_ivl);
    sqlite3_bind_double(st, i++, p->starting_ease);
    sqlite3_bind_double(st, i++, p->easy_bonus);
    sqlite3_bind_double(st, i++, p->hard_multiplier);
    sqlite3_bind_double(st, i++, p->interval_modifier);
    sqlite3_bind_double(st, i++, p->lapse_multiplier);
    sqlite3_bind_int(st, i++, p->minimum_lapse_ivl);
    sqlite3_bind_int(st, i++, p->maximum_ivl);
    sqlite3_bind_int(st, i++, p->leech_threshold);
    sqlite3_bind_int(st, i++, p->leech_suspend);
    sqlite3_bind_int(st, i++, p->fsrs);
    sqlite3_bind_double(st, i++, p->desired_retention);
    bindText(st, i++, weights);
    sqlite3_bind_int(st, i++, p->new_random);
    sqlite3_bind_int(st, i++, p->bury_new);
    sqlite3_bind_int(st, i++, p->bury_reviews);
    return finish(st);
}

static void readPreset(sqlite3_stmt *st, Preset *p)
{
    presetDefaults(p);
    int i = 0;
    p->id = sqlite3_column_int64(st, i++);
    copyColumn(st, i++, p->name, sizeof(p->name));
    p->new_per_day = sqlite3_column_int(st, i++);
    p->reviews_per_day = sqlite3_column_int(st, i++);
    const char *learn = (const char *)sqlite3_column_text(st, i++);
    presetParseSteps(learn ? learn : "", p->learn_steps, &p->learn_count);
    const char *relearn = (const char *)sqlite3_column_text(st, i++);
    presetParseSteps(relearn ? relearn : "", p->relearn_steps, &p->relearn_count);
    p->graduating_ivl = sqlite3_column_int(st, i++);
    p->easy_ivl = sqlite3_column_int(st, i++);
    p->starting_ease = (float)sqlite3_column_double(st, i++);
    p->easy_bonus = (float)sqlite3_column_double(st, i++);
    p->hard_multiplier = (float)sqlite3_column_double(st, i++);
    p->interval_modifier = (float)sqlite3_column_double(st, i++);
    p->lapse_multiplier = (float)sqlite3_column_double(st, i++);
    p->minimum_lapse_ivl = sqlite3_column_int(st, i++);
    p->maximum_ivl = sqlite3_column_int(st, i++);
    p->leech_threshold = sqlite3_column_int(st, i++);
    p->leech_suspend = sqlite3_column_int(st, i++) != 0;
    p->fsrs = sqlite3_column_int(st, i++) != 0;
    p->desired_retention = (float)sqlite3_column_double(st, i++);
    const char *w = (const char *)sqlite3_column_text(st, i++);
    p->weight_count = 0;
    for (char *end; w && *w && p->weight_count < FSRS_PARAMS; w = end) {
        float v = strtof(w, &end);
        if (end == w)
            break;
        p->weights[p->weight_count++] = v;
    }
    p->new_random = sqlite3_column_int(st, i++) != 0;
    p->bury_new = sqlite3_column_int(st, i++) != 0;
    p->bury_reviews = sqlite3_column_int(st, i++) != 0;
}

bool colPresetGet(Collection *col, int64_t id, Preset *out)
{
    sqlite3_stmt *st = prepare(col, "SELECT * FROM presets WHERE id = ?");
    if (!st)
        return false;
    sqlite3_bind_int64(st, 1, id);
    bool found = sqlite3_step(st) == SQLITE_ROW;
    if (found)
        readPreset(st, out);
    sqlite3_finalize(st);
    return found;
}

int colPresets(Collection *col, Preset **out)
{
    *out = NULL;
    sqlite3_stmt *st = prepare(col, "SELECT * FROM presets ORDER BY id");
    if (!st)
        return 0;
    int n = 0, cap = 0;
    Preset *list = NULL;
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (n == cap) {
            cap = cap ? cap * 2 : 8;
            Preset *grown = realloc(list, (size_t)cap * sizeof(Preset));
            if (!grown)
                break;
            list = grown;
        }
        readPreset(st, &list[n++]);
    }
    sqlite3_finalize(st);
    *out = list;
    return n;
}

int64_t colPresetAdd(Collection *col, const char *name)
{
    Preset p;
    presetDefaults(&p);
    p.id = colNewId(col, "presets");
    snprintf(p.name, sizeof(p.name), "%s", name);
    return colPresetSave(col, &p) ? p.id : 0;
}

// --- Note types ---

void notetypeFree(Notetype *nt)
{
    free(nt->css);
    free(nt->fields);
    for (int i = 0; i < nt->template_count; i++) {
        free(nt->templates[i].qfmt);
        free(nt->templates[i].afmt);
    }
    free(nt->templates);
    memset(nt, 0, sizeof(*nt));
}

bool colNotetypeGet(Collection *col, int64_t id, Notetype *out)
{
    memset(out, 0, sizeof(*out));
    sqlite3_stmt *st = prepare(col, "SELECT id, name, kind, css, sort_idx FROM notetypes WHERE id = ?");
    if (!st)
        return false;
    sqlite3_bind_int64(st, 1, id);
    if (sqlite3_step(st) != SQLITE_ROW) {
        sqlite3_finalize(st);
        return false;
    }
    out->id = sqlite3_column_int64(st, 0);
    copyColumn(st, 1, out->name, sizeof(out->name));
    out->kind = sqlite3_column_int(st, 2);
    out->css = dupColumn(st, 3);
    out->sort_idx = sqlite3_column_int(st, 4);
    sqlite3_finalize(st);

    st = prepare(col, "SELECT name FROM fields WHERE ntid = ? ORDER BY ord");
    if (st) {
        sqlite3_bind_int64(st, 1, id);
        while (sqlite3_step(st) == SQLITE_ROW) {
            void *grown = realloc(out->fields, (size_t)(out->field_count + 1) * FIELD_NAME_MAX);
            if (!grown)
                break;
            out->fields = grown;
            copyColumn(st, 0, out->fields[out->field_count++], FIELD_NAME_MAX);
        }
        sqlite3_finalize(st);
    }
    st = prepare(col, "SELECT ord, name, qfmt, afmt FROM templates WHERE ntid = ? ORDER BY ord");
    if (st) {
        sqlite3_bind_int64(st, 1, id);
        while (sqlite3_step(st) == SQLITE_ROW) {
            NoteTemplate *grown = realloc(out->templates, (size_t)(out->template_count + 1) * sizeof(NoteTemplate));
            if (!grown)
                break;
            out->templates = grown;
            NoteTemplate *t = &out->templates[out->template_count++];
            t->ord = sqlite3_column_int(st, 0);
            copyColumn(st, 1, t->name, sizeof(t->name));
            t->qfmt = dupColumn(st, 2);
            t->afmt = dupColumn(st, 3);
        }
        sqlite3_finalize(st);
    }
    if (out->css && (out->field_count > 0 || out->kind == NOTETYPE_CLOZE))
        return true;
    notetypeFree(out);  // Nothing half-read is left to the caller.
    return false;
}

bool colNotetypeSave(Collection *col, const Notetype *nt)
{
    char sql[160];
    bool ok = colExec(col, "SAVEPOINT sp_nt");
    snprintf(sql, sizeof(sql), "DELETE FROM fields WHERE ntid = %lld; DELETE FROM templates WHERE ntid = %lld;",
             (long long)nt->id, (long long)nt->id);
    ok = ok && colExec(col, sql);
    sqlite3_stmt *st = prepare(col, "INSERT OR REPLACE INTO notetypes VALUES(?, ?, ?, ?, ?, ?)");
    if (ok && st) {
        sqlite3_bind_int64(st, 1, nt->id);
        bindText(st, 2, nt->name);
        sqlite3_bind_int(st, 3, nt->kind);
        bindText(st, 4, nt->css);
        sqlite3_bind_int(st, 5, nt->sort_idx);
        sqlite3_bind_int64(st, 6, (int64_t)time(NULL));
        ok = finish(st);
    } else {
        sqlite3_finalize(st);
        ok = false;
    }
    for (int i = 0; ok && i < nt->field_count; i++) {
        st = prepare(col, "INSERT INTO fields VALUES(?, ?, ?)");
        if (!st) {
            ok = false;
            break;
        }
        sqlite3_bind_int64(st, 1, nt->id);
        sqlite3_bind_int(st, 2, i);
        bindText(st, 3, nt->fields[i]);
        ok = finish(st);
    }
    for (int i = 0; ok && i < nt->template_count; i++) {
        st = prepare(col, "INSERT INTO templates VALUES(?, ?, ?, ?, ?)");
        if (!st) {
            ok = false;
            break;
        }
        sqlite3_bind_int64(st, 1, nt->id);
        sqlite3_bind_int(st, 2, nt->templates[i].ord);
        bindText(st, 3, nt->templates[i].name);
        bindText(st, 4, nt->templates[i].qfmt);
        bindText(st, 5, nt->templates[i].afmt);
        ok = finish(st);
    }
    colExec(col, ok ? "RELEASE sp_nt" : "ROLLBACK TO sp_nt");
    if (!ok)
        colExec(col, "RELEASE sp_nt");
    return ok;
}

int colNotetypeIds(Collection *col, int64_t **out)
{
    *out = NULL;
    sqlite3_stmt *st = prepare(col, "SELECT id FROM notetypes ORDER BY name COLLATE NOCASE");
    if (!st)
        return 0;
    int n = 0, cap = 0;
    int64_t *ids = NULL;
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (n == cap) {
            cap = cap ? cap * 2 : 8;
            int64_t *grown = realloc(ids, (size_t)cap * sizeof(int64_t));
            if (!grown)
                break;
            ids = grown;
        }
        ids[n++] = sqlite3_column_int64(st, 0);
    }
    sqlite3_finalize(st);
    *out = ids;
    return n;
}

static const char *const STOCK_CSS =
    ".card {\n font-family: arial;\n font-size: 20px;\n line-height: 1.5;\n text-align: center;\n color: black;\n"
    " background-color: white;\n}\n";
static const char *const CLOZE_CSS = ".cloze {\n font-weight: bold;\n color: blue;\n}\n";

bool colAddStockNotetypes(Collection *col)
{
    sqlite3_stmt *st = prepare(col, "SELECT count(*) FROM notetypes");
    if (!st)
        return false;
    int count = sqlite3_step(st) == SQLITE_ROW ? sqlite3_column_int(st, 0) : 0;
    sqlite3_finalize(st);
    if (count > 0)
        return true;
    char basic_fields[2][FIELD_NAME_MAX] = {"Front", "Back"};
    NoteTemplate basic_t = {0, "Card 1", "{{Front}}", "{{FrontSide}}\n\n<hr id=answer>\n\n{{Back}}"};
    Notetype basic = {1, "Basic", NOTETYPE_NORMAL, (char *)STOCK_CSS, 0, 2, basic_fields, 1, &basic_t};
    char cloze_css[512];
    snprintf(cloze_css, sizeof(cloze_css), "%s%s", STOCK_CSS, CLOZE_CSS);
    char cloze_fields[2][FIELD_NAME_MAX] = {"Text", "Back Extra"};
    NoteTemplate cloze_t = {0, "Cloze", "{{cloze:Text}}", "{{cloze:Text}}<br>\n{{Back Extra}}"};
    Notetype cloze = {2, "Cloze", NOTETYPE_CLOZE, cloze_css, 0, 2, cloze_fields, 1, &cloze_t};
    return colNotetypeSave(col, &basic) && colNotetypeSave(col, &cloze);
}

// --- Notes ---

void noteFree(Note *n)
{
    free(n->tags);
    free(n->flds);
    n->tags = n->flds = NULL;
}

bool colNoteGet(Collection *col, int64_t id, Note *out)
{
    memset(out, 0, sizeof(*out));
    sqlite3_stmt *st = prepare(col, "SELECT id, guid, mid, mod, tags, flds FROM notes WHERE id = ?");
    if (!st)
        return false;
    sqlite3_bind_int64(st, 1, id);
    bool found = sqlite3_step(st) == SQLITE_ROW;
    if (found) {
        out->id = sqlite3_column_int64(st, 0);
        copyColumn(st, 1, out->guid, sizeof(out->guid));
        out->mid = sqlite3_column_int64(st, 2);
        out->mod = sqlite3_column_int64(st, 3);
        out->tags = dupColumn(st, 4);
        out->flds = dupColumn(st, 5);
    }
    sqlite3_finalize(st);
    return found && out->tags && out->flds;
}

static uint32_t checksum(const char *text)
{
    uint32_t h = 2166136261u;
    for (const unsigned char *s = (const unsigned char *)text; *s; s++)
        h = (h ^ *s) * 16777619u;
    return h & 0x7FFFFFFF;
}

bool colNoteSave(Collection *col, const Note *n, const Notetype *nt)
{
    char *sort = noteFieldText(n->flds, nt ? nt->sort_idx : 0);
    sqlite3_stmt *st = prepare(col, "INSERT OR REPLACE INTO notes VALUES(?, ?, ?, ?, ?, ?, ?, ?)");
    if (!st || !sort) {
        sqlite3_finalize(st);
        free(sort);
        return false;
    }
    sqlite3_bind_int64(st, 1, n->id);
    bindText(st, 2, n->guid);
    sqlite3_bind_int64(st, 3, n->mid);
    sqlite3_bind_int64(st, 4, n->mod ? n->mod : (int64_t)time(NULL));
    bindText(st, 5, n->tags);
    bindText(st, 6, n->flds);
    bindText(st, 7, sort);
    sqlite3_bind_int64(st, 8, checksum(sort));
    free(sort);
    return finish(st);
}

static void newGuid(char *out, size_t size)
{
    static const char ALPHABET[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!#$%&()*+,-./:;<=>?@[]^_`{|}~";
    size_t n = sizeof(ALPHABET) - 1;
    size_t len = size - 1 < 10 ? size - 1 : 10;
    for (size_t i = 0; i < len; i++)
        out[i] = ALPHABET[(size_t)rand() % n];
    out[len] = 0;
}

int colNoteAdd(Collection *col, Note *n, const Notetype *nt, int64_t did)
{
    int ords[TEMPLATE_CARDS_MAX];
    int count = templateCardOrds(nt, n->flds, ords, TEMPLATE_CARDS_MAX);
    if (count == 0)
        return 0;
    n->id = colNewId(col, "notes");
    n->mid = nt->id;
    n->mod = (int64_t)time(NULL);
    if (!n->guid[0])
        newGuid(n->guid, sizeof(n->guid));
    if (!colExec(col, "SAVEPOINT sp_add"))
        return 0;
    bool ok = colNoteSave(col, n, nt);
    int64_t position = colNextNewPosition(col);
    for (int i = 0; ok && i < count; i++) {
        Card c = {0};
        c.id = colNewId(col, "cards");
        c.nid = n->id;
        c.did = did;
        c.ord = ords[i];
        c.mod = n->mod;
        c.type = CARD_NEW;
        c.queue = QUEUE_NEW;
        c.due = position;
        c.last_review = -1;
        ok = colCardSave(col, &c);
    }
    colExec(col, ok ? "RELEASE sp_add" : "ROLLBACK TO sp_add");
    if (!ok)
        colExec(col, "RELEASE sp_add");
    return ok ? count : 0;
}

int colNoteAddMissingCards(Collection *col, const Note *n, const Notetype *nt, int64_t did)
{
    int ords[TEMPLATE_CARDS_MAX];
    int count = templateCardOrds(nt, n->flds, ords, TEMPLATE_CARDS_MAX), added = 0;
    if (did == 0) {  // Beside the note's other cards.
        sqlite3_stmt *st = prepare(col, "SELECT did FROM cards WHERE nid = ? LIMIT 1");
        if (st) {
            sqlite3_bind_int64(st, 1, n->id);
            did = sqlite3_step(st) == SQLITE_ROW ? sqlite3_column_int64(st, 0) : DEFAULT_DECK_ID;
            sqlite3_finalize(st);
        }
    }
    int64_t position = colNextNewPosition(col);
    for (int i = 0; i < count; i++) {
        sqlite3_stmt *st = prepare(col, "SELECT 1 FROM cards WHERE nid = ? AND ord = ?");
        if (!st)
            continue;
        sqlite3_bind_int64(st, 1, n->id);
        sqlite3_bind_int(st, 2, ords[i]);
        bool there = sqlite3_step(st) == SQLITE_ROW;
        sqlite3_finalize(st);
        if (there)
            continue;
        Card c = {0};
        c.id = colNewId(col, "cards");
        c.nid = n->id;
        c.did = did ? did : DEFAULT_DECK_ID;
        c.ord = ords[i];
        c.mod = (int64_t)time(NULL);
        c.type = CARD_NEW;
        c.queue = QUEUE_NEW;
        c.due = position;
        c.last_review = -1;
        added += colCardSave(col, &c);
    }
    return added;
}

bool colNoteAddTag(Collection *col, int64_t nid, const char *tag)
{
    Note n;
    if (!colNoteGet(col, nid, &n))
        return false;
    char needle[128];
    snprintf(needle, sizeof(needle), " %s ", tag);
    bool ok = true;
    if (!strstr(n.tags, needle)) {
        size_t len = strlen(n.tags) + strlen(tag) + 4;
        char *tags = malloc(len);
        if (tags) {
            const char *old = n.tags;
            while (*old == ' ')
                old++;
            snprintf(tags, len, " %s%s%s ", old, *old && old[strlen(old) - 1] != ' ' ? " " : "", tag);
            sqlite3_stmt *st = prepare(col, "UPDATE notes SET tags = ?, mod = ? WHERE id = ?");
            ok = st != NULL;
            if (st) {
                bindText(st, 1, tags);
                sqlite3_bind_int64(st, 2, (int64_t)time(NULL));
                sqlite3_bind_int64(st, 3, nid);
                ok = finish(st);
            }
            free(tags);
        }
    }
    noteFree(&n);
    return ok;
}

bool colNoteHasGuid(Collection *col, const char *guid, int64_t *nid)
{
    sqlite3_stmt *st = prepare(col, "SELECT id FROM notes WHERE guid = ?");
    if (!st)
        return false;
    bindText(st, 1, guid);
    bool found = sqlite3_step(st) == SQLITE_ROW;
    if (found && nid)
        *nid = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    return found;
}

// --- Cards ---

static void readCard(sqlite3_stmt *st, Card *c)
{
    int i = 0;
    c->id = sqlite3_column_int64(st, i++);
    c->nid = sqlite3_column_int64(st, i++);
    c->did = sqlite3_column_int64(st, i++);
    c->ord = sqlite3_column_int(st, i++);
    c->mod = sqlite3_column_int64(st, i++);
    c->type = sqlite3_column_int(st, i++);
    c->queue = sqlite3_column_int(st, i++);
    c->due = sqlite3_column_int64(st, i++);
    c->ivl = sqlite3_column_int(st, i++);
    c->factor = sqlite3_column_int(st, i++);
    c->reps = sqlite3_column_int(st, i++);
    c->lapses = sqlite3_column_int(st, i++);
    c->left = sqlite3_column_int(st, i++);
    c->flags = sqlite3_column_int(st, i++);
    c->has_memory = sqlite3_column_type(st, i) != SQLITE_NULL;
    c->stability = (float)sqlite3_column_double(st, i++);
    c->difficulty = (float)sqlite3_column_double(st, i++);
    c->last_review = sqlite3_column_int64(st, i++);
}

bool colCardGet(Collection *col, int64_t id, Card *out)
{
    sqlite3_stmt *st = prepare(col, "SELECT * FROM cards WHERE id = ?");
    if (!st)
        return false;
    sqlite3_bind_int64(st, 1, id);
    bool found = sqlite3_step(st) == SQLITE_ROW;
    if (found)
        readCard(st, out);
    sqlite3_finalize(st);
    return found;
}

bool colCardSave(Collection *col, const Card *c)
{
    sqlite3_stmt *st = prepare(col, "INSERT OR REPLACE INTO cards VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    if (!st)
        return false;
    int i = 1;
    sqlite3_bind_int64(st, i++, c->id);
    sqlite3_bind_int64(st, i++, c->nid);
    sqlite3_bind_int64(st, i++, c->did);
    sqlite3_bind_int(st, i++, c->ord);
    sqlite3_bind_int64(st, i++, c->mod);
    sqlite3_bind_int(st, i++, c->type);
    sqlite3_bind_int(st, i++, c->queue);
    sqlite3_bind_int64(st, i++, c->due);
    sqlite3_bind_int(st, i++, c->ivl);
    sqlite3_bind_int(st, i++, c->factor);
    sqlite3_bind_int(st, i++, c->reps);
    sqlite3_bind_int(st, i++, c->lapses);
    sqlite3_bind_int(st, i++, c->left);
    sqlite3_bind_int(st, i++, c->flags);
    if (c->has_memory) {
        sqlite3_bind_double(st, i++, c->stability);
        sqlite3_bind_double(st, i++, c->difficulty);
    } else {
        sqlite3_bind_null(st, i++);
        sqlite3_bind_null(st, i++);
    }
    sqlite3_bind_int64(st, i++, c->last_review);
    return finish(st);
}

bool colCardDelete(Collection *col, int64_t id)
{
    sqlite3_stmt *st = prepare(col, "DELETE FROM cards WHERE id = ?");
    if (!st)
        return false;
    sqlite3_bind_int64(st, 1, id);
    return finish(st);
}

int64_t colNewId(Collection *col, const char *table)
{
    char sql[96];
    snprintf(sql, sizeof(sql), "SELECT max(id) FROM %s", table);
    sqlite3_stmt *st = prepare(col, sql);
    int64_t max = 0;
    if (st && sqlite3_step(st) == SQLITE_ROW)
        max = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    int64_t now_ms = (int64_t)time(NULL) * 1000;
    return max >= now_ms ? max + 1 : now_ms;
}

int64_t colNextNewPosition(Collection *col)
{
    sqlite3_stmt *st = prepare(col, "SELECT max(due) FROM cards WHERE type = 0");
    int64_t max = 0;
    if (st && sqlite3_step(st) == SQLITE_ROW)
        max = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    return max + 1;
}

// --- The review log ---

int64_t colRevlogAdd(Collection *col, int64_t cid, int ease, int ivl, int last_ivl, int factor, int ms, int type)
{
    int64_t id = colNewId(col, "revlog");
    sqlite3_stmt *st = prepare(col, "INSERT INTO revlog VALUES(?, ?, ?, ?, ?, ?, ?, ?)");
    if (!st)
        return 0;
    sqlite3_bind_int64(st, 1, id);
    sqlite3_bind_int64(st, 2, cid);
    sqlite3_bind_int(st, 3, ease);
    sqlite3_bind_int(st, 4, ivl);
    sqlite3_bind_int(st, 5, last_ivl);
    sqlite3_bind_int(st, 6, factor);
    sqlite3_bind_int(st, 7, ms);
    sqlite3_bind_int(st, 8, type);
    return finish(st) ? id : 0;
}

bool colRevlogDelete(Collection *col, int64_t id)
{
    sqlite3_stmt *st = prepare(col, "DELETE FROM revlog WHERE id = ?");
    if (!st)
        return false;
    sqlite3_bind_int64(st, 1, id);
    return finish(st);
}

// --- Media ---

bool colMediaPath(Collection *col, const char *name, char *out, size_t size)
{
    sqlite3_stmt *st = prepare(col, "SELECT file FROM media WHERE name = ?");
    if (!st)
        return false;
    bindText(st, 1, name);
    bool found = sqlite3_step(st) == SQLITE_ROW;
    if (found) {
        char file[128];
        copyColumn(st, 0, file, sizeof(file));
        snprintf(out, size, "%s/%s", col->media, file);
    }
    sqlite3_finalize(st);
    return found;
}

// The file name for a media name: an FNV-1a hash in hex and its extension when that's plain.
static void mediaFileName(const char *name, unsigned attempt, char *out, size_t size)
{
    uint64_t h = 1469598103934665603ull;
    for (const unsigned char *s = (const unsigned char *)name; *s; s++)
        h = (h ^ *s) * 1099511628211ull;
    h += attempt;
    const char *dot = strrchr(name, '.');
    char ext[12] = "";
    if (dot && strlen(dot) < sizeof(ext)) {
        bool plain = true;
        for (const char *e = dot + 1; *e; e++)
            plain = plain && isalnum((unsigned char)*e);
        if (plain)
            for (size_t i = 0; dot[i]; i++)
                ext[i] = (char)tolower((unsigned char)dot[i]);
    }
    // In one of 256 folders by its first two digits: thousands of files in one folder are slow on the SD card.
    snprintf(out, size, "%02x/%016llx%s", (unsigned)(h >> 56), (unsigned long long)h, ext);
}

bool colMediaAdd(Collection *col, const char *name, char *file, size_t size)
{
    char existing[COL_PATH_MAX + 160];
    if (colMediaPath(col, name, existing, sizeof(existing))) {
        snprintf(file, size, "%s", existing + strlen(col->media) + 1);  // Its path inside the media folder.
        return true;
    }
    for (unsigned attempt = 0; attempt < 16; attempt++) {
        mediaFileName(name, attempt, file, size);
        char folder[COL_PATH_MAX + 8];
        snprintf(folder, sizeof(folder), "%s/%.2s", col->media, file);
        mkdir(folder, 0777);
        sqlite3_stmt *st = prepare(col, "INSERT INTO media(name, file) VALUES(?, ?)");
        if (!st)
            return false;
        bindText(st, 1, name);
        bindText(st, 2, file);
        if (finish(st))
            return true;
    }
    return false;
}
