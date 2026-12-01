// SPDX-License-Identifier: AGPL-3.0-or-later
#include "syncapply.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apkg.h"
#include "daytime.h"
#include "sqlite3.h"
#include "syncstore.h"

#define LAST_REVIEW_UNKNOWN (-2)  // Looked for in the review log once it's all here.
#define RENAMES_MAX 100

// --- Deletions ---

bool syncWipe(Collection *col)
{
    return colExec(col, "DELETE FROM notes; DELETE FROM cards; DELETE FROM revlog; DELETE FROM decks;"
                        "DELETE FROM presets; DELETE FROM notetypes; DELETE FROM fields; DELETE FROM templates;"
                        "DELETE FROM daily; DELETE FROM sync_dirty; DELETE FROM sync_graves; DELETE FROM sync_raw;");
}

json_t *syncTakeGraves(Collection *col)
{
    sqlite3_stmt *st = colPrepare(col, "SELECT kind, id FROM sync_graves LIMIT 250");
    if (!st)
        return NULL;
    json_t *lists[3] = {json_array(), json_array(), json_array()};  // Cards, notes, decks.
    int n = 0;
    while (sqlite3_step(st) == SQLITE_ROW) {
        int kind = sqlite3_column_int(st, 0);
        if (kind >= 0 && kind < 3)
            json_array_append_new(lists[kind], json_integer(sqlite3_column_int64(st, 1)));
        n++;
    }
    sqlite3_finalize(st);
    json_t *out = json_pack("{s:o,s:o,s:o}", "cards", lists[0], "notes", lists[1], "decks", lists[2]);
    if (n && colExec(col, "DELETE FROM sync_graves WHERE (kind, id) IN (SELECT kind, id FROM sync_graves LIMIT 250)"))
        return out;
    json_decref(out);
    return NULL;
}

static bool forget(Collection *col, const char *kind, const char *sql, int64_t id)
{
    return syncExecId(col, sql, id) && syncClean(col, kind, id) && syncRawDelete(col, kind, id);
}

bool syncApplyGraves(Collection *col, const json_t *graves)
{
    static const struct {
        const char *list, *kind, *sql;
    } KINDS[] = {{"notes", SYNC_NOTE, "DELETE FROM notes WHERE id = ?"},
                 {"cards", SYNC_CARD, "DELETE FROM cards WHERE id = ?"},
                 {"decks", SYNC_DECK, "DELETE FROM decks WHERE id = ?"}};
    for (int k = 0; k < 3; k++) {
        const json_t *list = json_object_get(graves, KINDS[k].list);
        for (size_t i = 0; i < json_array_size(list); i++) {
            int64_t id = json_integer_value(json_array_get(list, i));
            if (!forget(col, KINDS[k].kind, KINDS[k].sql, id) || (k == 2 && !syncRawDelete(col, SYNC_FILTERED, id)))
                return false;
        }
    }
    return true;
}

// --- Note types, decks, presets and tags ---

typedef json_t *(*ToJson)(Collection *col, int64_t id, const SyncStamp *stamp);

// Every record of a kind that changed here, as JSON (kept, as the server will have it). NULL on failure.
static json_t *gather(Collection *col, const char *kind, ToJson to_json, const SyncStamp *stamp)
{
    int64_t *ids = NULL;
    int n = syncDirtyIds(col, kind, &ids);
    json_t *list = n >= 0 ? json_array() : NULL;
    for (int i = 0; list && i < n; i++) {
        json_t *j = to_json(col, ids[i], stamp);
        if (!j)  // Gone since (a daily count outlives its deck).
            continue;
        bool kept = syncRawPut(col, kind, ids[i], j) && json_array_append(list, j) == 0;
        json_decref(j);
        if (!kept) {
            json_decref(list);
            list = NULL;
        }
    }
    free(ids);
    return list;
}

static void addTags(json_t *set, const char *tags)
{
    char tag[256];
    while (*tags) {
        tags += strspn(tags, " ");
        size_t n = strcspn(tags, " ");
        if (n > 0 && n < sizeof(tag)) {
            memcpy(tag, tags, n);
            tag[n] = 0;
            json_object_set_new(set, tag, json_true());
        }
        tags += n;
    }
}

// The tags of the notes that changed here, so the server lists them.
static json_t *gatherTags(Collection *col)
{
    json_t *set = json_object(), *list = json_array();
    sqlite3_stmt *st = colPrepare(col, "SELECT DISTINCT tags FROM notes WHERE id IN"
                                       " (SELECT id FROM sync_dirty WHERE kind = 'n')");
    while (st && sqlite3_step(st) == SQLITE_ROW)
        addTags(set, (const char *)sqlite3_column_text(st, 0));
    sqlite3_finalize(st);
    const char *tag;
    json_t *unused;
    json_object_foreach(set, tag, unused)
        json_array_append_new(list, json_string(tag));
    json_decref(set);
    return list;
}

json_t *syncGatherChanges(Collection *col, const SyncStamp *stamp)
{
    json_t *types = gather(col, SYNC_NOTETYPE, syncNotetypeJson, stamp);
    json_t *decks = gather(col, SYNC_DECK, syncDeckJson, stamp);
    json_t *presets = gather(col, SYNC_PRESET, syncPresetJson, stamp);
    json_t *tags = gatherTags(col);
    if (types && decks && presets && tags &&
        colExec(col, "DELETE FROM sync_dirty WHERE kind IN ('t', 'd', 'p')"))
        return json_pack("{s:o,s:[o,o],s:o}", "models", types, "decks", decks, presets, "tags", tags);
    json_decref(types);
    json_decref(decks);
    json_decref(presets);
    json_decref(tags);
    return NULL;
}

// Whether the server's record replaces the one here: unless the one just sent is newer.
static bool replaces(const json_t *remote, const json_t *sent)
{
    int64_t id = syncNumber(remote, "id", 0);
    for (size_t i = 0; i < json_array_size(sent); i++) {
        const json_t *mine = json_array_get(sent, i);
        if (syncNumber(mine, "id", 0) == id)
            return syncNumber(mine, "mod", 0) <= syncNumber(remote, "mod", 0);
    }
    return true;
}

static SyncApply applyNotetype(Collection *col, json_t *remote)
{
    Notetype nt = {0}, mine = {0};
    int64_t id = syncNumber(remote, "id", 0);
    SyncApply result = SYNC_APPLY_FAILED;
    if (id && notetypeFromJson(remote, &nt)) {
        nt.id = id;
        bool same = true;
        if (colNotetypeGet(col, id, &mine))
            same = mine.field_count == nt.field_count && mine.template_count == nt.template_count;
        if (!same)
            result = SYNC_APPLY_SCHEMA;
        else if (colNotetypeSave(col, &nt) && syncRawPut(col, SYNC_NOTETYPE, id, remote))
            result = SYNC_APPLY_OK;
    }
    notetypeFree(&nt);
    notetypeFree(&mine);
    return result;
}

static int64_t otherDeckNamed(Collection *col, const char *name, int64_t id)
{
    sqlite3_stmt *st = colPrepare(col, "SELECT id FROM decks WHERE name = ? AND id != ?");
    if (!st)
        return 0;
    sqlite3_bind_text(st, 1, name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 2, id);
    int64_t other = sqlite3_step(st) == SQLITE_ROW ? sqlite3_column_int64(st, 0) : 0;
    sqlite3_finalize(st);
    return other;
}

// A count the deck brought for a day: "newToday": [day, amount].
static int todayCount(const json_t *deck, const char *key, int64_t day)
{
    const json_t *pair = json_object_get(deck, key);
    if (json_integer_value(json_array_get(pair, 0)) != day)
        return 0;
    json_int_t n = json_integer_value(json_array_get(pair, 1));
    return n < -100000 ? -100000 : n > 100000 ? 100000 : (int)n;
}

static bool saveDeck(Collection *col, int64_t id, const char *name, const json_t *remote, const SyncStamp *stamp)
{
    sqlite3_stmt *st = colPrepare(col, "INSERT OR REPLACE INTO decks(id, name, preset, collapsed, mtime)"
                                       " VALUES(?, ?, ?, ?, ?)");
    if (!st)
        return false;
    sqlite3_bind_int64(st, 1, id);
    sqlite3_bind_text(st, 2, name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 3, syncNumber(remote, "conf", DEFAULT_PRESET_ID));
    sqlite3_bind_int(st, 4, syncNumber(remote, "collapsed", 0) != 0);
    sqlite3_bind_int64(st, 5, syncNumber(remote, "mod", 0));
    bool ok = sqlite3_step(st) == SQLITE_DONE;
    sqlite3_finalize(st);
    st = ok ? colPrepare(col, "INSERT OR REPLACE INTO daily(did, day, new_done, rev_done) VALUES(?, ?, ?, ?)") : NULL;
    if (!st)
        return false;
    int64_t day = stamp->today - stamp->first_day;
    sqlite3_bind_int64(st, 1, id);
    sqlite3_bind_int64(st, 2, stamp->today);
    sqlite3_bind_int(st, 3, todayCount(remote, "newToday", day));
    sqlite3_bind_int(st, 4, todayCount(remote, "revToday", day));
    ok = sqlite3_step(st) == SQLITE_DONE;
    sqlite3_finalize(st);
    return ok;
}

// A name cut, if it must be, between two characters: half of one couldn't be sent back.
static void copyName(char *out, size_t size, const char *name)
{
    size_t n = strlen(name);
    if (n >= size)
        for (n = size - 1; n > 0 && ((unsigned char)name[n] & 0xC0) == 0x80;)
            n--;
    memcpy(out, name, n);
    out[n] = 0;
}

// A deck here has the name of one that came: it's the one here that becomes "Deck+", as the server does with
// it (so both end alike when its own answer comes).
static bool makeRoom(Collection *col, const char *name, int64_t id)
{
    int64_t other = otherDeckNamed(col, name, id);
    if (!other)
        return true;
    char renamed[DECK_NAME_MAX];
    copyName(renamed, DECK_NAME_MAX - RENAMES_MAX, name);
    for (int i = 0; i < RENAMES_MAX - 1 && otherDeckNamed(col, renamed, 0); i++)
        strcat(renamed, "+");
    sqlite3_stmt *st = colPrepare(col, "UPDATE decks SET name = ? WHERE id = ?");
    if (!st)
        return false;
    sqlite3_bind_text(st, 1, renamed, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 2, other);
    bool ok = sqlite3_step(st) == SQLITE_DONE;
    sqlite3_finalize(st);
    return ok;
}

static SyncApply applyDeck(Collection *col, const json_t *remote, const SyncStamp *stamp)
{
    int64_t id = syncNumber(remote, "id", 0);
    if (!id)
        return SYNC_APPLY_FAILED;
    if (syncNumber(remote, "dyn", 0))
        return syncRawPut(col, SYNC_FILTERED, id, remote) ? SYNC_APPLY_OK : SYNC_APPLY_FAILED;
    char name[DECK_NAME_MAX];
    copyName(name, sizeof(name), syncText(remote, "name"));
    bool ok = name[0] && makeRoom(col, name, id) && saveDeck(col, id, name, remote, stamp) &&
              syncRawPut(col, SYNC_DECK, id, remote);
    return ok ? SYNC_APPLY_OK : SYNC_APPLY_FAILED;
}

static SyncApply applyPreset(Collection *col, const json_t *remote)
{
    Preset p, mine;
    syncPresetFromJson(remote, &p);
    // FSRS on or off is one setting for all of Anki; here it's each preset's, and set from it (applyConfig).
    p.fsrs = colPresetGet(col, p.id, &mine) ? mine.fsrs : colMetaInt(col, "sync_fsrs", 1) != 0;
    return colPresetSave(col, &p) && syncRawPut(col, SYNC_PRESET, p.id, remote) ? SYNC_APPLY_OK : SYNC_APPLY_FAILED;
}

// The server's settings: the day cards are counted from, when a day starts, and FSRS on or off.
static bool applyConfig(Collection *col, const json_t *config, int64_t crt, SyncStamp *stamp)
{
    bool ok = true;
    int64_t rollover = syncNumber(config, "rollover", 4);
    if (rollover >= 0 && rollover <= 23 && rollover != col->rollover) {
        col->rollover = (int)rollover;
        ok = colSetMetaInt(col, "rollover", rollover);
        stamp->today = dayNumber(stamp->now, col->rollover);
    }
    int64_t first = syncFirstDay(config, crt, col->rollover), moved = first - stamp->first_day;
    if (moved && stamp->first_day)  // Cards kept as study days move with the server's day 0.
        ok = ok && syncExecId(col, "UPDATE cards SET due = due + ? WHERE type != 0 AND due < 1000000000", moved);
    stamp->first_day = first;
    ok = ok && colSetMetaInt(col, "sync_crt", crt) && colSetMetaInt(col, "sync_first_day", first);
    int64_t fsrs = syncNumber(config, "fsrs", 0) != 0;
    if (colMetaInt(col, "sync_fsrs", -1) != fsrs)  // Changed there, or the first time.
        ok = ok && colSetMetaInt(col, "sync_fsrs", fsrs) && syncExecId(col, "UPDATE presets SET fsrs = ?", fsrs);
    return ok && syncRawPut(col, SYNC_CONFIG, 0, config);
}

SyncApply syncApplyChanges(Collection *col, const json_t *remote, const json_t *sent, SyncStamp *stamp)
{
    const json_t *config = json_object_get(remote, "conf");
    if (json_is_object(config)) {
        int64_t crt = syncNumber(remote, "crt", colMetaInt(col, "sync_crt", 0));
        if (crt <= 0 || !applyConfig(col, config, crt, stamp))
            return SYNC_APPLY_FAILED;
    }
    const json_t *decks = json_object_get(remote, "decks"), *sent_decks = json_object_get(sent, "decks");
    const json_t *const lists[3] = {json_object_get(remote, "models"), json_array_get(decks, 1), json_array_get(decks, 0)};
    const json_t *const mine[3] = {json_object_get(sent, "models"), json_array_get(sent_decks, 1),
                                   json_array_get(sent_decks, 0)};
    for (int k = 0; k < 3; k++)
        for (size_t i = 0; i < json_array_size(lists[k]); i++) {
            json_t *one = json_array_get(lists[k], i);
            if (!json_is_object(one))
                return SYNC_APPLY_FAILED;
            if (!replaces(one, mine[k]))
                continue;
            SyncApply r = k == 0 ? applyNotetype(col, one) : k == 1 ? applyPreset(col, one) : applyDeck(col, one, stamp);
            if (r != SYNC_APPLY_OK)
                return r;
        }
    return SYNC_APPLY_OK;
}

// --- Notes, cards and reviews ---

json_t *syncTakeChunk(Collection *col, const SyncStamp *stamp)
{
    sqlite3_stmt *st = colPrepare(col, "SELECT kind, id FROM sync_dirty WHERE kind IN ('r', 'n', 'c') LIMIT 250");
    if (!st)
        return NULL;
    json_t *revlog = json_array(), *cards = json_array(), *notes = json_array();
    char kinds[SYNC_CHUNK];
    int64_t ids[SYNC_CHUNK];
    int n = 0, rc;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW && n < SYNC_CHUNK) {
        kinds[n] = ((const char *)sqlite3_column_text(st, 0))[0];
        ids[n++] = sqlite3_column_int64(st, 1);
    }
    sqlite3_finalize(st);
    bool ok = rc == SQLITE_DONE;
    for (int i = 0; ok && i < n; i++) {
        char kind[2] = {kinds[i], 0};
        json_t *j = kinds[i] == 'r'   ? syncRevlogJson(col, ids[i], stamp)
                    : kinds[i] == 'n' ? syncNoteJson(col, ids[i], stamp)
                                      : syncCardJson(col, ids[i], stamp);
        ok = j && syncClean(col, kind, ids[i]);
        json_array_append_new(kinds[i] == 'r' ? revlog : kinds[i] == 'n' ? notes : cards, j);
    }
    json_t *out = json_pack("{s:b,s:o,s:o,s:o}", "done", n < SYNC_CHUNK, "revlog", revlog, "cards", cards, "notes", notes);
    if (ok)
        return out;
    json_decref(out);
    return NULL;
}

static int64_t at(const json_t *entry, size_t i)
{
    const json_t *v = json_array_get(entry, i);
    return json_is_integer(v) ? json_integer_value(v) : json_is_real(v) ? (int64_t)json_real_value(v) : 0;
}

// Whether the server's note or card replaces the one here: unless it changed here later.
static bool replacesChanged(Collection *col, const char *kind, int64_t id, int64_t mtime)
{
    int64_t mine;
    return !syncDirty(col, kind, id, &mine) || mine < mtime;
}

static bool applyRevlog(Collection *col, const json_t *e)
{
    sqlite3_stmt *st = colPrepare(col, "INSERT OR IGNORE INTO revlog VALUES(?, ?, ?, ?, ?, ?, ?, ?)");
    if (!st || json_array_size(e) < 9) {
        sqlite3_finalize(st);
        return false;
    }
    static const size_t FROM[] = {0, 1, 3, 4, 5, 6, 7, 8};
    for (int i = 0; i < 8; i++)
        sqlite3_bind_int64(st, i + 1, at(e, FROM[i]));
    bool ok = sqlite3_step(st) == SQLITE_DONE;
    sqlite3_finalize(st);
    return ok;
}

// The queue of a card taken out of a filtered deck.
static int homeQueue(int type, int queue, int64_t due)
{
    if (queue < 0)
        return queue;
    return type == CARD_NEW ? QUEUE_NEW : type == CARD_REVIEW ? QUEUE_REVIEW : due < 1000000000 ? QUEUE_DAY_LEARN : QUEUE_LEARN;
}

static void readMemory(Collection *col, const json_t *data, Card *c)
{
    const json_t *s = json_object_get(data, "s"), *d = json_object_get(data, "d");
    if (json_is_number(s) && json_is_number(d) && json_number_value(s) > 0 && json_number_value(s) < 1e9 &&
        fabs(json_number_value(d)) < 1e3) {
        c->has_memory = true;
        c->stability = (float)json_number_value(s);
        c->difficulty = (float)json_number_value(d);
    }
    int64_t lrt = syncNumber(data, "lrt", 0);
    c->last_review = c->type == CARD_NEW ? -1 : lrt > 0 ? dayNumber(lrt, col->rollover) : LAST_REVIEW_UNKNOWN;
}

static bool applyCard(Collection *col, const json_t *e, const SyncStamp *stamp)
{
    Card c = {0};
    c.id = at(e, 0);
    c.mod = at(e, 4);
    if (!c.id || json_array_size(e) < 18)
        return false;
    if (!replacesChanged(col, SYNC_CARD, c.id, c.mod))
        return true;
    int64_t odue = at(e, 14), odid = at(e, 15), due = at(e, 8);
    c.nid = at(e, 1);
    c.did = odid ? odid : at(e, 2);
    c.ord = (int)at(e, 3);
    c.type = (int)at(e, 6);
    if (odid && odue)  // In a filtered deck: shown in its own, with its due there.
        due = odue;
    c.queue = odid || at(e, 7) > QUEUE_DAY_LEARN ? homeQueue(c.type, (int)at(e, 7), due) : (int)at(e, 7);
    c.due = syncDueIn(c.type, due, stamp->first_day);
    c.ivl = (int)at(e, 9);
    c.factor = (int)at(e, 10);
    c.reps = (int)at(e, 11);
    c.lapses = (int)at(e, 12);
    c.left = (int)(at(e, 13) % 1000);
    c.flags = (int)(at(e, 16) & 7);
    const char *text = json_string_value(json_array_get(e, 17));
    json_t *data = text && text[0] == '{' ? json_loads(text, JSON_ALLOW_NUL, NULL) : NULL;
    readMemory(col, data, &c);
    bool ok = c.type >= CARD_NEW && c.type <= CARD_RELEARNING && colCardSave(col, &c) && syncClean(col, SYNC_CARD, c.id) &&
              (json_object_size(data) ? syncRawPut(col, SYNC_CARD, c.id, data) : syncRawDelete(col, SYNC_CARD, c.id));
    json_decref(data);
    return ok;
}

// The note types of a chunk's notes, read once each time they change (most chunks have one).
typedef struct {
    Notetype nt;
    bool loaded;
} TypeCache;

static const Notetype *cachedType(Collection *col, TypeCache *cache, int64_t id)
{
    if (cache->loaded && cache->nt.id == id)
        return &cache->nt;
    if (cache->loaded)
        notetypeFree(&cache->nt);
    cache->loaded = colNotetypeGet(col, id, &cache->nt);
    return cache->loaded ? &cache->nt : NULL;
}

static bool applyNote(Collection *col, const json_t *e, TypeCache *cache)
{
    const char *guid = json_string_value(json_array_get(e, 1)), *tags = json_string_value(json_array_get(e, 5)),
               *flds = json_string_value(json_array_get(e, 6));
    Note n = {0};
    n.id = at(e, 0);
    n.mid = at(e, 2);
    n.mod = at(e, 3);
    if (!n.id || !guid || !tags || !flds)
        return false;
    if (!replacesChanged(col, SYNC_NOTE, n.id, n.mod))
        return true;
    const Notetype *nt = cachedType(col, cache, n.mid);
    if (!nt)
        return false;
    snprintf(n.guid, sizeof(n.guid), "%s", guid);
    n.tags = (char *)tags;
    n.flds = (char *)flds;
    return colNoteSave(col, &n, nt) && syncClean(col, SYNC_NOTE, n.id);
}

SyncApply syncApplyChunk(Collection *col, const json_t *chunk, const SyncStamp *stamp)
{
    const json_t *revlog = json_object_get(chunk, "revlog"), *cards = json_object_get(chunk, "cards"),
                 *notes = json_object_get(chunk, "notes");
    TypeCache cache = {0};
    bool ok = true;
    for (size_t i = 0; ok && i < json_array_size(revlog); i++)
        ok = applyRevlog(col, json_array_get(revlog, i));
    for (size_t i = 0; ok && i < json_array_size(cards); i++)
        ok = applyCard(col, json_array_get(cards, i), stamp);
    for (size_t i = 0; ok && i < json_array_size(notes); i++)
        ok = applyNote(col, json_array_get(notes, i), &cache);
    if (cache.loaded)
        notetypeFree(&cache.nt);
    return ok ? SYNC_APPLY_OK : SYNC_APPLY_FAILED;
}

bool syncFinishCards(Collection *col)
{
    sqlite3_stmt *st = colPrepare(col, "SELECT id, (SELECT max(id) FROM revlog WHERE cid = cards.id) FROM cards"
                                       " WHERE last_review = -2");
    sqlite3_stmt *set = colPrepare(col, "UPDATE cards SET last_review = ? WHERE id = ?");
    bool ok = st && set;
    // Read whole before any is written: the rows found change as they're set.
    int64_t(*found)[2] = NULL;
    size_t n = 0, cap = 0;
    while (ok && sqlite3_step(st) == SQLITE_ROW) {
        if (n == cap) {
            cap = cap ? cap * 2 : 256;
            void *grown = realloc(found, cap * sizeof(*found));
            if (!grown) {
                ok = false;
                break;
            }
            found = grown;
        }
        found[n][0] = sqlite3_column_int64(st, 0);
        found[n++][1] = sqlite3_column_type(st, 1) != SQLITE_NULL
                            ? dayNumber(sqlite3_column_int64(st, 1) / 1000, col->rollover)
                            : -1;
    }
    for (size_t i = 0; ok && i < n; i++) {
        sqlite3_bind_int64(set, 1, found[i][1]);
        sqlite3_bind_int64(set, 2, found[i][0]);
        ok = sqlite3_step(set) == SQLITE_DONE && sqlite3_reset(set) == SQLITE_OK;
    }
    free(found);
    sqlite3_finalize(st);
    sqlite3_finalize(set);
    return ok;
}

static json_int_t count(Collection *col, const char *sql)
{
    return (json_int_t)syncQueryInt(col, sql, 0, -1);
}

json_t *syncCounts(Collection *col)
{
    return json_pack("[[i,i,i],I,I,I,i,I,I,I]", 0, 0, 0, count(col, "SELECT count(*) FROM cards"),
                     count(col, "SELECT count(*) FROM notes"), count(col, "SELECT count(*) FROM revlog"), 0,
                     count(col, "SELECT count(*) FROM notetypes"),
                     count(col, "SELECT (SELECT count(*) FROM decks) + (SELECT count(*) FROM sync_raw WHERE kind = 'f')"),
                     count(col, "SELECT count(*) FROM presets"));
}
