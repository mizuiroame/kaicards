// SPDX-License-Identifier: AGPL-3.0-or-later
#include "stats.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "daytime.h"
#include "sqlite3.h"

#define IN_MAX (1024 * 21 + 32)

static char g_in[IN_MAX];

// "1" or "c.did IN (...)" for a deck's tree.
static void deckFilter(Collection *col, int64_t deck)
{
    if (!deck) {
        snprintf(g_in, sizeof(g_in), "1");
        return;
    }
    int64_t ids[1024];
    int n = colDeckTree(col, deck, ids, 1024);
    size_t used = (size_t)snprintf(g_in, sizeof(g_in), "c.did IN (");
    for (int i = 0; i < n && used + 24 < sizeof(g_in); i++)
        used += (size_t)snprintf(g_in + used, sizeof(g_in) - used, "%s%lld", i ? "," : "", (long long)ids[i]);
    snprintf(g_in + used, sizeof(g_in) - used, "%s)", n ? "" : "0");
}

static sqlite3_stmt *query(Collection *col, const char *format, ...)
{
    char sql[IN_MAX + 512];
    va_list args;
    va_start(args, format);
    sqlite3_vsnprintf(sizeof(sql), sql, format, args);
    va_end(args);
    return colPrepare(col, sql);
}

bool statsLoad(Collection *col, int64_t deck, int64_t now, Stats *out)
{
    memset(out, 0, sizeof(*out));
    out->deck = deck;
    deckFilter(col, deck);
    int64_t today = dayNumber(now, col->rollover);
    int64_t today_ms = dayStart(today, col->rollover) * 1000;
    int64_t month_ms = dayStart(today - (STATS_DAYS - 1), col->rollover) * 1000;

    sqlite3_stmt *st = query(col,
                             "SELECT count(*), coalesce(sum(r.time), 0), coalesce(sum(r.ease = 1), 0),"
                             " coalesce(sum(r.type IN (0, 2)), 0), coalesce(sum(r.type = 1), 0)"
                             " FROM revlog r JOIN cards c ON c.id = r.cid WHERE r.id >= %lld AND %s",
                             (long long)today_ms, g_in);
    if (!st)
        return false;
    if (sqlite3_step(st) == SQLITE_ROW) {
        out->today_cards = sqlite3_column_int(st, 0);
        out->today_seconds = (int)(sqlite3_column_int64(st, 1) / 1000);
        out->today_again = sqlite3_column_int(st, 2);
        out->today_learn = sqlite3_column_int(st, 3);
        out->today_review = sqlite3_column_int(st, 4);
    }
    sqlite3_finalize(st);

    st = query(col,
               "SELECT coalesce(sum(type = 0 AND queue >= 0), 0), coalesce(sum(queue IN (1, 3)), 0),"
               " coalesce(sum(queue = 2 AND ivl < 21), 0), coalesce(sum(queue = 2 AND ivl >= 21), 0),"
               " coalesce(sum(queue = -1), 0), count(*) FROM cards c WHERE %s",
               g_in);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        out->new_cards = sqlite3_column_int(st, 0);
        out->learning = sqlite3_column_int(st, 1);
        out->young = sqlite3_column_int(st, 2);
        out->mature = sqlite3_column_int(st, 3);
        out->suspended = sqlite3_column_int(st, 4);
        out->total = sqlite3_column_int(st, 5);
    }
    sqlite3_finalize(st);

    st = query(col, "SELECT max(0, due - %lld), count(*) FROM cards c WHERE queue IN (2, 3) AND due < %lld AND %s GROUP BY 1",
               (long long)today, (long long)(today + STATS_DAYS), g_in);
    while (st && sqlite3_step(st) == SQLITE_ROW) {
        int day = sqlite3_column_int(st, 0);
        if (day >= 0 && day < STATS_DAYS)
            out->forecast[day] += sqlite3_column_int(st, 1);
    }
    sqlite3_finalize(st);
    st = query(col, "SELECT count(*) FROM cards c WHERE queue = 1 AND %s", g_in);  // Learning: due today.
    if (st && sqlite3_step(st) == SQLITE_ROW)
        out->forecast[0] += sqlite3_column_int(st, 0);
    sqlite3_finalize(st);

    st = query(col, "SELECT r.id, r.ease, r.type FROM revlog r JOIN cards c ON c.id = r.cid WHERE r.id >= %lld AND %s",
               (long long)month_ms, g_in);
    while (st && sqlite3_step(st) == SQLITE_ROW) {
        int64_t day = dayNumber(sqlite3_column_int64(st, 0) / 1000, col->rollover);
        int index = (int)(day - (today - (STATS_DAYS - 1)));
        if (index >= 0 && index < STATS_DAYS)
            out->history[index]++;
        if (sqlite3_column_int(st, 2) == 1) {
            out->month_reviews++;
            out->month_passed += sqlite3_column_int(st, 1) > 1;
        }
    }
    sqlite3_finalize(st);
    return true;
}
