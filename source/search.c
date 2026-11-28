// SPDX-License-Identifier: AGPL-3.0-or-later
#include "search.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "daytime.h"
#include "lang.h"
#include "sqlite3.h"
#include "template.h"
#include "textbuf.h"

#define TERM_MAX 256

// The next term of the query into term (quotes taken off); false at the end.
static bool nextTerm(const char **s, char *term, size_t size, bool *negated)
{
    const char *p = *s;
    while (isspace((unsigned char)*p))
        p++;
    if (!*p)
        return false;
    *negated = false;
    if (*p == '-' && p[1] && !isspace((unsigned char)p[1])) {
        *negated = true;
        p++;
    }
    size_t n = 0;
    bool quoted = false;
    while (*p && (quoted || !isspace((unsigned char)*p))) {
        if (*p == '"') {
            quoted = !quoted;
            p++;
            continue;
        }
        if (n + 1 < size)
            term[n++] = *p;
        p++;
    }
    term[n] = 0;
    *s = p;
    return true;
}

// Anki's * as SQL's % in a LIKE pattern, with % and _ themselves escaped.
static void likePattern(const char *text, char *out, size_t size)
{
    size_t o = 0;
    for (const char *s = text; *s && o + 3 < size; s++) {
        if (*s == '*')
            out[o++] = '%';
        else if (*s == '%' || *s == '_' || *s == '\\') {
            out[o++] = '\\';
            out[o++] = *s;
        } else
            out[o++] = *s;
    }
    out[o] = 0;
}

static void addCondition(TextBuf *b, const char *term, int64_t today)
{
    char pattern[TERM_MAX * 2];
    char *sql = NULL;
    if (!strncasecmp(term, "deck:", 5)) {
        likePattern(term + 5, pattern, sizeof(pattern));
        sql = sqlite3_mprintf("(d.name LIKE '%q' ESCAPE '\\' OR d.name LIKE '%q::%%' ESCAPE '\\')", pattern, pattern);
    } else if (!strncasecmp(term, "tag:", 4)) {
        likePattern(term + 4, pattern, sizeof(pattern));
        sql = sqlite3_mprintf("(' ' || n.tags || ' ' LIKE '%% %q %%' ESCAPE '\\')", pattern);
    } else if (!strncasecmp(term, "note:", 5)) {
        likePattern(term + 5, pattern, sizeof(pattern));
        sql = sqlite3_mprintf("(n.mid IN (SELECT id FROM notetypes WHERE name LIKE '%q' ESCAPE '\\'))", pattern);
    } else if (!strncasecmp(term, "card:", 5)) {
        char *end;
        long ord = strtol(term + 5, &end, 10);
        if (end != term + 5 && !*end)
            sql = sqlite3_mprintf("(c.ord = %ld)", ord - 1);
        else {
            likePattern(term + 5, pattern, sizeof(pattern));
            sql = sqlite3_mprintf("(EXISTS (SELECT 1 FROM templates t WHERE t.ntid = n.mid AND t.ord = c.ord AND"
                                  " t.name LIKE '%q' ESCAPE '\\'))",
                                  pattern);
        }
    } else if (!strncasecmp(term, "flag:", 5)) {
        sql = sqlite3_mprintf("(c.flags = %d)", atoi(term + 5));
    } else if (!strcasecmp(term, "is:new")) {
        sql = sqlite3_mprintf("(c.type = 0)");
    } else if (!strcasecmp(term, "is:learn")) {
        sql = sqlite3_mprintf("(c.queue IN (1, 3))");
    } else if (!strcasecmp(term, "is:review")) {
        sql = sqlite3_mprintf("(c.type IN (2, 3))");
    } else if (!strcasecmp(term, "is:due")) {
        sql = sqlite3_mprintf("((c.queue = 2 AND c.due <= %lld) OR c.queue IN (1, 3))", (long long)today);
    } else if (!strcasecmp(term, "is:suspended")) {
        sql = sqlite3_mprintf("(c.queue = -1)");
    } else if (!strcasecmp(term, "is:buried")) {
        sql = sqlite3_mprintf("(c.queue IN (-2, -3))");
    } else {
        likePattern(term, pattern, sizeof(pattern));
        sql = sqlite3_mprintf("(n.flds LIKE '%%%q%%' ESCAPE '\\')", pattern);
    }
    if (sql)
        textBufStr(b, sql);
    sqlite3_free(sql);
}

bool searchWhere(const char *query, int64_t today, char *out, size_t size)
{
    TextBuf b;
    textBufInit(&b, size);
    const char *s = query ? query : "";
    char term[TERM_MAX];
    bool negated, any = false;
    while (nextTerm(&s, term, sizeof(term), &negated)) {
        if (!term[0])
            continue;
        textBufStr(&b, any ? " AND " : "");
        if (negated)
            textBufStr(&b, "NOT ");
        addCondition(&b, term, today);
        any = true;
    }
    if (!any)
        textBufStr(&b, "1");
    bool full = b.full || b.failed;
    char *text = textBufTake(&b, NULL);
    if (!text || full) {
        free(text);
        return false;
    }
    snprintf(out, size, "%s", text);
    free(text);
    return true;
}

int searchCards(Collection *col, const char *query, int64_t today, BrowseRow **out)
{
    *out = NULL;
    char where[8192];
    if (!searchWhere(query, today, where, sizeof(where)))
        return 0;
    char *sql = sqlite3_mprintf(
        "SELECT c.id, c.nid, n.sfld, c.ord, d.name, c.type, c.queue, c.due, c.ivl, c.flags, nt.kind,"
        " (SELECT name FROM templates t WHERE t.ntid = n.mid AND t.ord = c.ord)"
        " FROM cards c JOIN notes n ON n.id = c.nid LEFT JOIN decks d ON d.id = c.did"
        " LEFT JOIN notetypes nt ON nt.id = n.mid WHERE %s ORDER BY n.sfld COLLATE NOCASE, c.ord LIMIT %d",
        where, SEARCH_MAX_RESULTS);
    sqlite3_stmt *st = sql ? colPrepare(col, sql) : NULL;
    sqlite3_free(sql);
    if (!st)
        return 0;
    int n = 0, cap = 0;
    BrowseRow *rows = NULL;
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (n == cap) {
            cap = cap ? cap * 2 : 64;
            BrowseRow *grown = realloc(rows, (size_t)cap * sizeof(BrowseRow));
            if (!grown)
                break;
            rows = grown;
        }
        BrowseRow *r = &rows[n++];
        memset(r, 0, sizeof(*r));
        r->cid = sqlite3_column_int64(st, 0);
        r->nid = sqlite3_column_int64(st, 1);
        const char *sort = (const char *)sqlite3_column_text(st, 2);
        snprintf(r->sort, sizeof(r->sort), "%s", sort ? sort : "");
        int ord = sqlite3_column_int(st, 3);
        const char *deck = (const char *)sqlite3_column_text(st, 4);
        snprintf(r->deck, sizeof(r->deck), "%s", deck ? deck : "");
        r->type = sqlite3_column_int(st, 5);
        r->queue = sqlite3_column_int(st, 6);
        r->due = sqlite3_column_int64(st, 7);
        r->ivl = sqlite3_column_int(st, 8);
        r->flags = sqlite3_column_int(st, 9);
        const char *tname = (const char *)sqlite3_column_text(st, 11);
        if (sqlite3_column_int(st, 10) == NOTETYPE_CLOZE)
            snprintf(r->card, sizeof(r->card), "Cloze %d", ord + 1);
        else
            snprintf(r->card, sizeof(r->card), "%s", tname ? tname : "");
    }
    sqlite3_finalize(st);
    *out = rows;
    return n;
}

void searchFormatDue(const BrowseRow *r, int64_t today, int rollover, char *out, size_t size)
{
    (void)today;
    if (r->queue == QUEUE_SUSPENDED || r->queue == QUEUE_SIBLING_BURIED || r->queue == QUEUE_MANUALLY_BURIED) {
        snprintf(out, size, "%s", r->queue == QUEUE_SUSPENDED ? N_("(suspended)") : N_("(buried)"));
        return;
    }
    if (r->type == CARD_NEW) {
        snprintf(out, size, "New #%lld", (long long)r->due);
        return;
    }
    int64_t day = r->queue == QUEUE_LEARN ? dayNumber(r->due, rollover) : r->due;
    int y, m, d;
    dayToCivil(day, &y, &m, &d);
    snprintf(out, size, "%04d-%02d-%02d", y, m, d);
}
