// SPDX-License-Identifier: AGPL-3.0-or-later
#include "apkg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <jansson.h>
#include <mupdf/fitz.h>
#include <zstd.h>

#include "daytime.h"
#include "lang.h"
#include "proto.h"
#include "sqlite3.h"

#define ID_MAP_MAX 4096
#define ZSTD_MAGIC 0xFD2FB528u

typedef struct {
    int64_t from, to;
} IdPair;

typedef struct {
    IdPair *pairs;
    int count, cap;
    bool sorted;  // Put in increasing order of from: found by halves.
} IdMap;

typedef struct {
    Collection *col;
    sqlite3 *src;
    fz_context *ctx;
    fz_archive *zip;
    bool zstd;             // Anki's latest format: every file zstd-compressed.
    int schema;            // 11 or 18.
    int64_t src_first_day; // The source's day 0 (its creation), as a day number here.
    int64_t position_base; // New cards go after the ones already here.
    IdMap notetypes, decks, notes;
    ImportProgress progress;
    void *user;
    ImportResult *result;
    char temp[COL_PATH_MAX + 32];
} Import;

// --- Small helpers ---

static void mapPut(IdMap *m, int64_t from, int64_t to)
{
    if (m->count == m->cap) {
        int cap = m->cap ? m->cap * 2 : 64;
        IdPair *grown = realloc(m->pairs, (size_t)cap * sizeof(IdPair));
        if (!grown)
            return;
        m->pairs = grown;
        m->cap = cap;
    }
    m->pairs[m->count++] = (IdPair){from, to};
}

static int64_t mapGet(const IdMap *m, int64_t from)
{
    if (m->sorted) {
        int lo = 0, hi = m->count - 1;
        while (lo <= hi) {
            int mid = lo + (hi - lo) / 2;
            if (m->pairs[mid].from == from)
                return m->pairs[mid].to;
            if (m->pairs[mid].from < from)
                lo = mid + 1;
            else
                hi = mid - 1;
        }
        return 0;
    }
    for (int i = m->count - 1; i >= 0; i--)
        if (m->pairs[i].from == from)
            return m->pairs[i].to;
    return 0;
}

static bool fail(Import *im, const char *message)
{
    snprintf(im->result->error, sizeof(im->result->error), "%s", message);
    return false;
}

static bool report(Import *im, float fraction)
{
    if (im->progress && !im->progress(im->user, fraction))
        return fail(im, N_("Import cancelled."));
    return true;
}

// A file of the package, whole (decompressed if it's zstd); NULL if it isn't there. *size its length.
static unsigned char *readEntry(Import *im, const char *name, size_t *size)
{
    unsigned char *out = NULL;
    fz_buffer *buf = NULL;
    fz_var(buf);
    fz_var(out);
    fz_try(im->ctx)
    {
        if (fz_has_archive_entry(im->ctx, im->zip, name)) {
            buf = fz_read_archive_entry(im->ctx, im->zip, name);
            unsigned char *data;
            size_t len = fz_buffer_storage(im->ctx, buf, &data);
            out = malloc(len + 1);
            if (out) {
                memcpy(out, data, len);
                out[len] = 0;
                *size = len;
            }
        }
    }
    fz_always(im->ctx)
    {
        fz_drop_buffer(im->ctx, buf);
    }
    fz_catch(im->ctx)
    {
        free(out);
        out = NULL;
    }
    return out;
}

static bool isZstd(const unsigned char *data, size_t size)
{
    return size >= 4 && (uint32_t)(data[0] | data[1] << 8 | data[2] << 16 | (uint32_t)data[3] << 24) == ZSTD_MAGIC;
}

// Writes data to path, through zstd when it's compressed. False on any failure.
static bool writeMaybeZstd(const unsigned char *data, size_t size, const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    bool ok = true;
    if (!isZstd(data, size)) {
        ok = fwrite(data, 1, size, f) == size;
    } else {
        ZSTD_DStream *z = ZSTD_createDStream();
        size_t out_cap = ZSTD_DStreamOutSize();
        void *chunk = malloc(out_cap);
        ok = z && chunk && !ZSTD_isError(ZSTD_initDStream(z));
        ZSTD_inBuffer in = {data, size, 0};
        size_t rc = 1;
        // Until all input is read and the last frame is complete: output can still be pending
        // after the input runs out, whenever the buffer came back full.
        while (ok) {
            ZSTD_outBuffer out = {chunk, out_cap, 0};
            rc = ZSTD_decompressStream(z, &out, &in);
            ok = !ZSTD_isError(rc) && fwrite(chunk, 1, out.pos, f) == out.pos;
            if (!ok || (in.pos == in.size && rc == 0 && out.pos < out.size))
                break;
            if (in.pos == in.size && out.pos == 0 && rc != 0) {  // Cut short: no more can come.
                ok = false;
                break;
            }
        }
        ok = ok && rc == 0;
        free(chunk);
        ZSTD_freeDStream(z);
    }
    return fclose(f) == 0 && ok;
}

// The bytes of a zstd blob decompressed (malloc'd, NUL after them), or a copy when it isn't
// compressed. Anki's streamed frames don't say their size, so it grows as it goes.
static unsigned char *decompressed(const unsigned char *data, size_t size, size_t *out_size)
{
    size_t cap = size * 4 + 64, len = 0;
    unsigned char *out = malloc(cap + 1);
    if (!out)
        return NULL;
    if (!isZstd(data, size)) {
        memcpy(out, data, size);
        out[size] = 0;
        *out_size = size;
        return out;
    }
    ZSTD_DStream *z = ZSTD_createDStream();
    bool ok = z && !ZSTD_isError(ZSTD_initDStream(z));
    ZSTD_inBuffer in = {data, size, 0};
    size_t rc = 1;
    while (ok) {
        if (cap - len < 4096) {
            if (cap > 256u * 1024 * 1024) {
                ok = false;
                break;
            }
            unsigned char *grown = realloc(out, cap * 2 + 1);
            if (!grown) {
                ok = false;
                break;
            }
            out = grown;
            cap *= 2;
        }
        ZSTD_outBuffer o = {out + len, cap - len, 0};
        rc = ZSTD_decompressStream(z, &o, &in);
        ok = !ZSTD_isError(rc);
        len += o.pos;
        if (!ok || (in.pos == in.size && rc == 0 && o.pos < o.size))
            break;
        if (in.pos == in.size && o.pos == 0 && rc != 0) {
            ok = false;
            break;
        }
    }
    ok = ok && rc == 0;
    ZSTD_freeDStream(z);
    if (!ok) {
        free(out);
        return NULL;
    }
    out[len] = 0;
    *out_size = len;
    return out;
}

static void quiet(void *user, const char *message)
{
    (void)user;
    (void)message;
}

static sqlite3_stmt *srcPrepare(Import *im, const char *sql)
{
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(im->src, sql, -1, &st, NULL) != SQLITE_OK)
        return NULL;
    return st;
}

// --- Opening the package's collection ---

// Anki's "unicase" collation (Unicode case folding); ASCII case is close enough for reading.
static int compareUnicase(void *user, int la, const void *a, int lb, const void *b)
{
    (void)user;
    int n = la < lb ? la : lb;
    int c = sqlite3_strnicmp(a, b, n);
    return c ? c : la - lb;
}

static bool openSource(Import *im)
{
    size_t size = 0;
    unsigned char *data = readEntry(im, "collection.anki21b", &size);
    im->zstd = data != NULL;
    if (!data)
        data = readEntry(im, "collection.anki21", &size);
    if (!data)
        data = readEntry(im, "collection.anki2", &size);
    if (!data)
        return fail(im, N_("This file has no Anki collection in it."));
    snprintf(im->temp, sizeof(im->temp), "%s/import.tmp", im->col->folder);
    bool ok = writeMaybeZstd(data, size, im->temp);
    free(data);
    // Anki's files say "write-ahead log" (bytes 18 and 19 of the header are 2), which needs shared
    // memory this SQLite doesn't have. An exported file has no log left, so it reads the same as an
    // ordinary rollback-journal file: say that instead.
    FILE *f = ok ? fopen(im->temp, "r+b") : NULL;
    if (f) {
        unsigned char header[20];
        if (fread(header, 1, sizeof(header), f) == sizeof(header) && header[18] == 2 && header[19] == 2) {
            static const unsigned char LEGACY[2] = {1, 1};
            fseek(f, 18, SEEK_SET);
            ok = fwrite(LEGACY, 1, 2, f) == 2;
        }
        ok = fclose(f) == 0 && ok;
    }
    if (!ok)
        return fail(im, N_("The deck couldn't be unpacked (is the SD card full?)."));
    if (sqlite3_open_v2(im->temp, &im->src, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK)
        return fail(im, N_("The deck's collection couldn't be opened."));
    // Schema 18's names use Anki's own collation; any table with one can't be read without it.
    sqlite3_create_collation(im->src, "unicase", SQLITE_UTF8, NULL, compareUnicase);
    sqlite3_stmt *st = srcPrepare(im, "SELECT ver, crt FROM col");
    if (!st || sqlite3_step(st) != SQLITE_ROW) {
        sqlite3_finalize(st);
        return fail(im, N_("The deck's collection couldn't be read."));
    }
    int ver = sqlite3_column_int(st, 0);
    int64_t crt = sqlite3_column_int64(st, 1);
    sqlite3_finalize(st);
    im->schema = ver >= 15 ? 18 : 11;
    im->src_first_day = dayNumber(crt + 3600, im->col->rollover);
    return true;
}

// --- Note types ---

static bool sameFields(const Notetype *a, const Notetype *b)
{
    if (a->field_count != b->field_count || a->kind != b->kind)
        return false;
    for (int i = 0; i < a->field_count; i++)
        if (strcmp(a->fields[i], b->fields[i]) != 0)
            return false;
    return true;
}

// Saves a note type read from the package, under its id if that's free or the same note type's.
static bool addNotetype(Import *im, Notetype *nt)
{
    int64_t src_id = nt->id;
    Notetype mine;
    if (colNotetypeGet(im->col, nt->id, &mine)) {
        bool same = sameFields(&mine, nt);
        notetypeFree(&mine);
        if (same) {  // Already here: kept as it is (it may have been changed here since).
            mapPut(&im->notetypes, src_id, nt->id);
            return true;
        }
        nt->id = colNewId(im->col, "notetypes");
    } else {
        im->result->notetypes_added++;
    }
    mapPut(&im->notetypes, src_id, nt->id);
    return colNotetypeSave(im->col, nt);
}

static int compareOrd(const void *a, const void *b)
{
    int oa = (int)json_integer_value(json_object_get(*(json_t *const *)a, "ord"));
    int ob = (int)json_integer_value(json_object_get(*(json_t *const *)b, "ord"));
    return (oa > ob) - (oa < ob);
}

static const char *jsonText(json_t *obj, const char *key)
{
    const char *s = json_string_value(json_object_get(obj, key));
    return s ? s : "";
}

bool notetypeFromJson(json_t *m, Notetype *nt)
{
    memset(nt, 0, sizeof(*nt));
    nt->id = (int64_t)json_integer_value(json_object_get(m, "id"));
    snprintf(nt->name, sizeof(nt->name), "%s", jsonText(m, "name"));
    nt->kind = (int)json_integer_value(json_object_get(m, "type")) == 1 ? NOTETYPE_CLOZE : NOTETYPE_NORMAL;
    nt->css = strdup(jsonText(m, "css"));
    nt->sort_idx = (int)json_integer_value(json_object_get(m, "sortf"));
    json_t *flds = json_object_get(m, "flds"), *tmpls = json_object_get(m, "tmpls");
    size_t nf = json_array_size(flds), nt_count = json_array_size(tmpls);
    if (!nt->css || nf == 0)
        return false;
    json_t **sorted = malloc((nf > nt_count ? nf : nt_count) * sizeof(json_t *) + 1);
    nt->fields = calloc(nf, FIELD_NAME_MAX);
    nt->templates = calloc(nt_count ? nt_count : 1, sizeof(NoteTemplate));
    if (!sorted || !nt->fields || !nt->templates) {
        free(sorted);
        return false;
    }
    for (size_t i = 0; i < nf; i++)
        sorted[i] = json_array_get(flds, i);
    qsort(sorted, nf, sizeof(json_t *), compareOrd);
    for (size_t i = 0; i < nf; i++)
        snprintf(nt->fields[i], FIELD_NAME_MAX, "%s", jsonText(sorted[i], "name"));
    nt->field_count = (int)nf;
    for (size_t i = 0; i < nt_count; i++)
        sorted[i] = json_array_get(tmpls, i);
    qsort(sorted, nt_count, sizeof(json_t *), compareOrd);
    for (size_t i = 0; i < nt_count; i++) {
        NoteTemplate *t = &nt->templates[i];
        t->ord = (int)json_integer_value(json_object_get(sorted[i], "ord"));
        snprintf(t->name, sizeof(t->name), "%s", jsonText(sorted[i], "name"));
        t->qfmt = strdup(jsonText(sorted[i], "qfmt"));
        t->afmt = strdup(jsonText(sorted[i], "afmt"));
        nt->template_count++;
    }
    free(sorted);
    return true;
}

static bool notetypes11(Import *im)
{
    sqlite3_stmt *st = srcPrepare(im, "SELECT models FROM col");
    if (!st || sqlite3_step(st) != SQLITE_ROW) {
        sqlite3_finalize(st);
        return fail(im, N_("The deck's note types couldn't be read."));
    }
    json_t *models = json_loads((const char *)sqlite3_column_text(st, 0), 0, NULL);
    sqlite3_finalize(st);
    if (!models)
        return fail(im, N_("The deck's note types couldn't be read."));
    const char *key;
    json_t *m;
    bool ok = true;
    json_object_foreach(models, key, m)
    {
        Notetype nt;
        if (notetypeFromJson(m, &nt))
            ok = addNotetype(im, &nt) && ok;
        notetypeFree(&nt);
    }
    json_decref(models);
    return ok || fail(im, N_("The deck's note types couldn't be saved."));
}

static bool readList18(Import *im, Notetype *nt)
{
    sqlite3_stmt *st = srcPrepare(im, "SELECT name FROM fields WHERE ntid = ? ORDER BY ord");
    if (!st)
        return false;
    sqlite3_bind_int64(st, 1, nt->id);
    while (sqlite3_step(st) == SQLITE_ROW) {
        void *grown = realloc(nt->fields, (size_t)(nt->field_count + 1) * FIELD_NAME_MAX);
        if (!grown)
            break;
        nt->fields = grown;
        const unsigned char *name = sqlite3_column_text(st, 0);
        snprintf(nt->fields[nt->field_count++], FIELD_NAME_MAX, "%s", name ? (const char *)name : "");
    }
    sqlite3_finalize(st);
    st = srcPrepare(im, "SELECT ord, name, config FROM templates WHERE ntid = ? ORDER BY ord");
    if (!st)
        return false;
    sqlite3_bind_int64(st, 1, nt->id);
    while (sqlite3_step(st) == SQLITE_ROW) {
        NoteTemplate *grown = realloc(nt->templates, (size_t)(nt->template_count + 1) * sizeof(NoteTemplate));
        if (!grown)
            break;
        nt->templates = grown;
        NoteTemplate *t = &nt->templates[nt->template_count++];
        t->ord = sqlite3_column_int(st, 0);
        const unsigned char *name = sqlite3_column_text(st, 1);
        snprintf(t->name, sizeof(t->name), "%s", name ? (const char *)name : "");
        const void *config = sqlite3_column_blob(st, 2);
        size_t size = (size_t)sqlite3_column_bytes(st, 2);
        t->qfmt = protoString(config, size, 1);  // Template.Config.q_format
        t->afmt = protoString(config, size, 2);  // a_format
        if (!t->qfmt)
            t->qfmt = strdup("");
        if (!t->afmt)
            t->afmt = strdup("");
    }
    sqlite3_finalize(st);
    return nt->field_count > 0;
}

static bool notetypes18(Import *im)
{
    sqlite3_stmt *st = srcPrepare(im, "SELECT id, name, config FROM notetypes");
    if (!st)
        return fail(im, N_("The deck's note types couldn't be read."));
    bool ok = true;
    while (sqlite3_step(st) == SQLITE_ROW) {
        Notetype nt;
        memset(&nt, 0, sizeof(nt));
        nt.id = sqlite3_column_int64(st, 0);
        const unsigned char *name = sqlite3_column_text(st, 1);
        snprintf(nt.name, sizeof(nt.name), "%s", name ? (const char *)name : "");
        const void *config = sqlite3_column_blob(st, 2);
        size_t size = (size_t)sqlite3_column_bytes(st, 2);
        nt.kind = protoVarint(config, size, 1, 0) == 1 ? NOTETYPE_CLOZE : NOTETYPE_NORMAL;  // Config.kind
        nt.sort_idx = (int)protoVarint(config, size, 2, 0);                                // sort_field_idx
        nt.css = protoString(config, size, 3);                                             // css
        if (!nt.css)
            nt.css = strdup("");
        if (nt.css && readList18(im, &nt))
            ok = addNotetype(im, &nt) && ok;
        notetypeFree(&nt);
    }
    sqlite3_finalize(st);
    return ok || fail(im, N_("The deck's note types couldn't be saved."));
}

// --- Decks ---

static void addDeck(Import *im, int64_t src_id, const char *name)
{
    int64_t id = colDeckEnsure(im->col, name);
    if (id) {
        mapPut(&im->decks, src_id, id);
        im->result->decks_seen++;
    }
}

static bool decks11(Import *im)
{
    sqlite3_stmt *st = srcPrepare(im, "SELECT decks FROM col");
    if (!st || sqlite3_step(st) != SQLITE_ROW) {
        sqlite3_finalize(st);
        return fail(im, N_("The deck's decks couldn't be read."));
    }
    json_t *decks = json_loads((const char *)sqlite3_column_text(st, 0), 0, NULL);
    sqlite3_finalize(st);
    if (!decks)
        return fail(im, N_("The deck's decks couldn't be read."));
    const char *key;
    json_t *d;
    json_object_foreach(decks, key, d)
    {
        if (json_integer_value(json_object_get(d, "dyn")))  // A filtered deck: its cards go home (odid).
            continue;
        addDeck(im, (int64_t)json_integer_value(json_object_get(d, "id")), jsonText(d, "name"));
    }
    json_decref(decks);
    return true;
}

static bool decks18(Import *im)
{
    sqlite3_stmt *st = srcPrepare(im, "SELECT id, name, kind FROM decks");
    if (!st)
        return fail(im, N_("The deck's decks couldn't be read."));
    while (sqlite3_step(st) == SQLITE_ROW) {
        const void *kind = sqlite3_column_blob(st, 2);
        ProtoReader r;
        ProtoField f;
        bool filtered = false;
        protoInit(&r, kind, (size_t)sqlite3_column_bytes(st, 2));
        while (protoNext(&r, &f))
            filtered = filtered || f.number == 2;  // Deck.kind: normal = 1, filtered = 2.
        if (filtered)
            continue;
        const unsigned char *raw = sqlite3_column_text(st, 1);
        char name[DECK_NAME_MAX];
        size_t o = 0;
        for (const unsigned char *s = raw ? raw : (const unsigned char *)""; *s && o + 3 < sizeof(name); s++) {
            if (*s == 0x1f) {  // Schema 18 keeps levels apart with 0x1f.
                name[o++] = ':';
                name[o++] = ':';
            } else {
                name[o++] = (char)*s;
            }
        }
        name[o] = 0;
        addDeck(im, sqlite3_column_int64(st, 0), name);
    }
    sqlite3_finalize(st);
    return true;
}

// --- Notes, cards and their reviews ---

static bool notes(Import *im)
{
    sqlite3_stmt *st = srcPrepare(im, "SELECT id, guid, mid, mod, tags, flds FROM notes ORDER BY id");
    if (!st)
        return fail(im, N_("The deck's notes couldn't be read."));
    sqlite3_stmt *count = srcPrepare(im, "SELECT count(*) FROM notes");
    int total = count && sqlite3_step(count) == SQLITE_ROW ? sqlite3_column_int(count, 0) : 1;
    sqlite3_finalize(count);
    int done = 0;
    bool ok = true;
    while (ok && sqlite3_step(st) == SQLITE_ROW) {
        Note n = {0};
        int64_t src_id = sqlite3_column_int64(st, 0);
        const unsigned char *guid = sqlite3_column_text(st, 1);
        snprintf(n.guid, sizeof(n.guid), "%s", guid ? (const char *)guid : "");
        int64_t existing;
        if (n.guid[0] && colNoteHasGuid(im->col, n.guid, &existing)) {
            im->result->notes_kept++;
        } else {
            n.mid = mapGet(&im->notetypes, sqlite3_column_int64(st, 2));
            Notetype nt;
            if (n.mid && colNotetypeGet(im->col, n.mid, &nt)) {
                Note taken;
                n.id = colNoteGet(im->col, src_id, &taken) ? colNewId(im->col, "notes") : src_id;
                noteFree(&taken);
                n.mod = sqlite3_column_int64(st, 3);
                n.tags = (char *)sqlite3_column_text(st, 4);
                n.flds = (char *)sqlite3_column_text(st, 5);
                ok = colNoteSave(im->col, &n, &nt);
                if (ok) {
                    mapPut(&im->notes, src_id, n.id);
                    im->result->notes_added++;
                }
                notetypeFree(&nt);
            }
        }
        if (++done % 200 == 0 && !report(im, 0.1f + 0.4f * (float)done / (float)(total ? total : 1)))
            ok = false;
    }
    sqlite3_finalize(st);
    return ok ? true : im->result->error[0] ? false : fail(im, N_("The deck's notes couldn't be saved."));
}

static int64_t lastReviewDay(Import *im, int64_t cid, json_t *data)
{
    json_t *lrt = data ? json_object_get(data, "lrt") : NULL;
    if (lrt && json_integer_value(lrt) > 0)
        return dayNumber(json_integer_value(lrt), im->col->rollover);
    sqlite3_stmt *st = srcPrepare(im, "SELECT max(id) FROM revlog WHERE cid = ?");
    int64_t day = -1;
    if (st) {
        sqlite3_bind_int64(st, 1, cid);
        if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_type(st, 0) != SQLITE_NULL)
            day = dayNumber(sqlite3_column_int64(st, 0) / 1000, im->col->rollover);
    }
    sqlite3_finalize(st);
    return day;
}

static void readCardData(Import *im, sqlite3_stmt *st, int col_index, Card *c)
{
    const unsigned char *text = sqlite3_column_text(st, col_index);
    json_t *data = text && text[0] == '{' ? json_loads((const char *)text, 0, NULL) : NULL;
    json_t *s = data ? json_object_get(data, "s") : NULL, *d = data ? json_object_get(data, "d") : NULL;
    if (s && d && json_number_value(s) > 0) {
        c->has_memory = true;
        c->stability = (float)json_number_value(s);
        c->difficulty = (float)json_number_value(d);
    }
    c->last_review = c->type == CARD_NEW ? -1 : lastReviewDay(im, c->id, data);
    json_decref(data);
}

static bool cards(Import *im)
{
    sqlite3_stmt *st = srcPrepare(im, "SELECT id, nid, did, ord, mod, type, queue, due, ivl, factor, reps, lapses,"
                                      " left, odid, flags, data, odue FROM cards ORDER BY nid, ord");
    if (!st)
        return fail(im, N_("The deck's cards couldn't be read."));
    bool ok = true;
    int done = 0;
    while (ok && sqlite3_step(st) == SQLITE_ROW) {
        Card c = {0};
        int64_t src_id = sqlite3_column_int64(st, 0);
        c.nid = mapGet(&im->notes, sqlite3_column_int64(st, 1));
        if (!c.nid)
            continue;  // Its note was here already.
        int64_t odid = sqlite3_column_int64(st, 13);
        c.did = mapGet(&im->decks, odid ? odid : sqlite3_column_int64(st, 2));
        if (!c.did)
            c.did = DEFAULT_DECK_ID;
        Card taken;
        c.id = colCardGet(im->col, src_id, &taken) ? colNewId(im->col, "cards") : src_id;
        c.ord = sqlite3_column_int(st, 3);
        c.mod = sqlite3_column_int64(st, 4);
        c.type = sqlite3_column_int(st, 5);
        c.queue = sqlite3_column_int(st, 6);
        c.due = sqlite3_column_int64(st, 7);
        if (odid && sqlite3_column_int64(st, 16))  // In a filtered deck: its due at home.
            c.due = sqlite3_column_int64(st, 16);
        c.ivl = sqlite3_column_int(st, 8);
        c.factor = sqlite3_column_int(st, 9);
        c.reps = sqlite3_column_int(st, 10);
        c.lapses = sqlite3_column_int(st, 11);
        c.left = sqlite3_column_int(st, 12) % 1000;
        c.flags = sqlite3_column_int(st, 14) & 7;
        if (c.queue == QUEUE_SIBLING_BURIED || c.queue == QUEUE_MANUALLY_BURIED)  // Buried: back in its queue.
            c.queue = c.type == CARD_NEW      ? QUEUE_NEW
                      : c.type == CARD_REVIEW ? QUEUE_REVIEW
                      : c.due < 1000000000    ? QUEUE_DAY_LEARN
                                              : QUEUE_LEARN;
        int home_queue = c.queue == QUEUE_SUSPENDED
                             ? (c.type == CARD_NEW ? QUEUE_NEW : c.type == CARD_REVIEW ? QUEUE_REVIEW : -9)
                             : c.queue;
        if (c.type == CARD_NEW)
            c.due += im->position_base;
        else if (home_queue == QUEUE_REVIEW || home_queue == QUEUE_DAY_LEARN)
            c.due += im->src_first_day;  // A day of the source's: a day number here.
        else if (c.type != CARD_NEW && c.due < 1000000000)  // A day where a time was expected.
            c.due = im->src_first_day + c.due;
        readCardData(im, st, 15, &c);
        ok = colCardSave(im->col, &c);
        if (ok) {
            im->result->cards_added++;
            if (!im->result->first_deck[0]) {
                Deck d;
                if (colDeckGet(im->col, c.did, &d))
                    snprintf(im->result->first_deck, sizeof(im->result->first_deck), "%s", d.name);
            }
            // Its reviews.
            sqlite3_stmt *rv = srcPrepare(im, "SELECT id, ease, ivl, lastIvl, factor, time, type FROM revlog WHERE cid = ?");
            if (rv) {
                sqlite3_bind_int64(rv, 1, src_id);
                while (sqlite3_step(rv) == SQLITE_ROW) {
                    char sql[256];
                    snprintf(sql, sizeof(sql),
                             "INSERT OR IGNORE INTO revlog VALUES(%lld, %lld, %d, %d, %d, %d, %d, %d)",
                             (long long)sqlite3_column_int64(rv, 0), (long long)c.id, sqlite3_column_int(rv, 1),
                             sqlite3_column_int(rv, 2), sqlite3_column_int(rv, 3), sqlite3_column_int(rv, 4),
                             sqlite3_column_int(rv, 5), sqlite3_column_int(rv, 6));
                    colExec(im->col, sql);
                }
                sqlite3_finalize(rv);
            }
        }
        if (++done % 200 == 0 && !report(im, 0.5f + 0.3f * (float)done / (float)(im->notes.count + 1)))
            ok = false;
    }
    sqlite3_finalize(st);
    return ok ? true : im->result->error[0] ? false : fail(im, N_("The deck's cards couldn't be saved."));
}

// --- Media ---

static bool copyMedia(Import *im, const char *zip_name, const char *name)
{
    if (!name[0] || strchr(name, '/') || strchr(name, '\\'))
        return true;  // A name with folders is never one a card links to.
    char file[128], path[COL_PATH_MAX + 160];
    if (!colMediaAdd(im->col, name, file, sizeof(file)))
        return false;
    snprintf(path, sizeof(path), "%s/%s", im->col->media, file);
    struct stat st;
    if (stat(path, &st) == 0 && st.st_size > 0)
        return true;  // There already.
    size_t size = 0;
    unsigned char *data = readEntry(im, zip_name, &size);
    if (!data)
        return true;  // Listed but not packed: nothing to copy.
    // Written beside it and put in place when whole: a file cut short (a full card) is never
    // taken for one already there.
    char part[COL_PATH_MAX + 168];
    snprintf(part, sizeof(part), "%s.part", path);
    bool ok = writeMaybeZstd(data, size, part) && rename(part, path) == 0;
    free(data);
    if (ok)
        im->result->media_added++;
    else
        remove(part);
    return ok;
}

static bool mediaList(Import *im);

// The media names go in as one transaction (one write to the card, not one per file).
static bool media(Import *im)
{
    if (!colExec(im->col, "BEGIN"))
        return fail(im, N_("The collection couldn't be changed."));
    bool ok = mediaList(im);
    if (!colExec(im->col, "COMMIT")) {
        colExec(im->col, "ROLLBACK");
        return ok ? fail(im, N_("The collection couldn't be saved.")) : false;
    }
    return ok;
}

static bool mediaList(Import *im)
{
    size_t size = 0;
    unsigned char *raw = readEntry(im, "media", &size);
    if (!raw)
        return true;
    size_t len = 0;
    unsigned char *list = decompressed(raw, size, &len);
    free(raw);
    if (!list)
        return fail(im, N_("The deck's media list couldn't be read."));
    bool ok = true;
    if (len && list[0] == '{') {  // The older format: {"0": "name.jpg", ...}.
        json_t *map = json_loads((const char *)list, 0, NULL);
        const char *key;
        json_t *value;
        int done = 0, total = (int)json_object_size(map);
        json_object_foreach(map, key, value)
        {
            ok = copyMedia(im, key, json_string_value(value) ? json_string_value(value) : "") && ok;
            if (++done % 20 == 0 && !report(im, 0.8f + 0.2f * (float)done / (float)(total ? total : 1))) {
                ok = false;
                break;
            }
        }
        json_decref(map);
    } else {  // MediaEntries: repeated MediaEntry entries = 1 {name = 1, legacy_zip_filename = 255}.
        ProtoReader r;
        ProtoField f;
        protoInit(&r, list, len);
        int total = 0;  // Counted first, for the progress bar.
        while (protoNext(&r, &f))
            total += f.number == 1 && f.wire == 2;
        protoInit(&r, list, len);
        int index = 0;
        while (ok && protoNext(&r, &f)) {
            if (f.number != 1 || f.wire != 2)
                continue;
            char *name = protoString(f.bytes, f.length, 1);
            uint64_t zip_index = protoVarint(f.bytes, f.length, 255, (uint64_t)index);
            char zip_name[24];
            snprintf(zip_name, sizeof(zip_name), "%llu", (unsigned long long)zip_index);
            ok = name && copyMedia(im, zip_name, name);
            free(name);
            if (++index % 20 == 0 && !report(im, 0.8f + 0.19f * (float)index / (float)(total ? total : 1)))
                ok = false;
        }
    }
    free(list);
    return ok ? true : im->result->error[0] ? false : fail(im, N_("The deck's pictures and sounds couldn't be copied."));
}

static bool run(Import *im, const char *path)
{
    fz_try(im->ctx)
    {
        im->zip = fz_open_zip_archive(im->ctx, path);
    }
    fz_catch(im->ctx)
    {
        im->zip = NULL;
    }
    if (!im->zip)
        return fail(im, N_("This file isn't an Anki deck (it can't be opened as one)."));
    if (!report(im, 0.02f) || !openSource(im) || !report(im, 0.08f))
        return false;
    if (!colExec(im->col, "BEGIN"))
        return fail(im, N_("The collection couldn't be changed."));
    im->position_base = colNextNewPosition(im->col);
    bool ok = (im->schema == 18 ? notetypes18(im) : notetypes11(im)) && (im->schema == 18 ? decks18(im) : decks11(im)) &&
              notes(im) && cards(im);
    if (!ok) {
        colExec(im->col, "ROLLBACK");
        return false;
    }
    if (!colExec(im->col, "COMMIT"))
        return fail(im, N_("The collection couldn't be saved."));
    // Media last, outside the transaction: a file already copied stays useful.
    return media(im) && report(im, 1.0f);
}

bool importPackage(Collection *col, const char *path, ImportProgress progress, void *user, ImportResult *out)
{
    memset(out, 0, sizeof(*out));
    Import im = {0};
    im.col = col;
    im.progress = progress;
    im.user = user;
    im.result = out;
    im.notes.sorted = true;  // Notes are read in the order of their ids.
    im.ctx = fz_new_context(NULL, NULL, FZ_STORE_DEFAULT);
    if (!im.ctx)
        return fail(&im, N_("Not enough memory to import."));
    fz_set_warning_callback(im.ctx, quiet, NULL);  // The error it ends in is told in words of its own.
    fz_set_error_callback(im.ctx, quiet, NULL);
    bool ok = run(&im, path);
    if (im.src)
        sqlite3_close(im.src);
    if (im.temp[0])
        remove(im.temp);
    if (im.zip)
        fz_drop_archive(im.ctx, im.zip);
    fz_drop_context(im.ctx);
    free(im.notetypes.pairs);
    free(im.decks.pairs);
    free(im.notes.pairs);
    return ok;
}
