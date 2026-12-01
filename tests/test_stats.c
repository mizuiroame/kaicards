// The Stats tab's ranges, calendar and streaks. test_stats.py compares the
// numbers with those of Anki's own library.
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "daytime.h"
#include "sqlite3.h"
#include "stats.h"

#define NOW 1790000000ll  // 2026-09-21 14:13:20 UTC
#define DAY_SECS 86400ll
#define CARD_ID ((NOW - 40 * DAY_SECS) * 1000)  // Added 40 days ago.

// A review of ease at days_ago, seconds after NOW's time of day.
static void review(Collection *col, int days_ago, int seconds, int ease, int last_ivl, int type)
{
    sqlite3_stmt *st = colPrepare(col, "INSERT INTO revlog VALUES(?, ?, ?, 1, ?, 2500, 4000, ?)");
    sqlite3_bind_int64(st, 1, (NOW - days_ago * DAY_SECS + seconds) * 1000);
    sqlite3_bind_int64(st, 2, CARD_ID);
    sqlite3_bind_int(st, 3, ease);
    sqlite3_bind_int(st, 4, last_ivl);
    sqlite3_bind_int(st, 5, type);
    CHECK(sqlite3_step(st) == SQLITE_DONE);
    sqlite3_finalize(st);
}

static int sum(const StatsBars *b)
{
    int total = 0;
    for (int i = 0; i < b->count; i++)
        total += b->v[i];
    return total;
}

static void emptyStats(Collection *col)
{
    static Stats s;
    for (int range = 0; range < STATS_RANGE_COUNT; range++) {
        StatsQuery q = {.range = (StatsRange)range};
        CHECK(statsLoad(col, &q, NOW, &s));
        CHECK(s.total == 0 && s.review_total == 0 && s.streak == 0 && s.best_streak == 0);
        CHECK(s.reviews[0].count > 0 && s.reviews[0].count <= STATS_BARS_MAX);
        CHECK(s.year == 2026 && s.first_year == 2026 && s.year_days == 365);
    }
}

static void addCard(Collection *col)
{
    Card c = {.id = CARD_ID, .nid = 1, .did = DEFAULT_DECK_ID, .type = CARD_REVIEW, .queue = QUEUE_REVIEW,
              .due = dayNumber(NOW, 4) + 1, .ivl = 30, .factor = 2500, .has_memory = true, .stability = 30.0f,
              .difficulty = 5.5f, .last_review = dayNumber(NOW, 4) - 29};
    CHECK(colCardSave(col, &c));
}

static void ranges(Collection *col)
{
    static Stats s;
    StatsQuery q = {.range = STATS_MONTH};
    CHECK(statsLoad(col, &q, NOW, &s));
    CHECK(s.range_days == 30 && s.reviews[0].count == 30 && s.reviews[0].per == 1);
    CHECK(s.review_total == 3 && s.studied_days == 2);
    CHECK(s.reviews[STATS_MATURE].v[29] == 2 && s.reviews[STATS_YOUNG].v[28] == 1);
    CHECK(s.added_total == 0);
    CHECK(s.due_total == 1 && s.due_tomorrow == 1 && s.due.v[1] == 1);
    q.range = STATS_QUARTER;
    CHECK(statsLoad(col, &q, NOW, &s));
    CHECK(s.range_days == 90 && s.reviews[0].per == 2 && s.reviews[0].count == 45 && s.review_total == 5);
    CHECK(s.added_total == 1 && sum(&s.added) == 1);
    q.range = STATS_YEAR;
    CHECK(statsLoad(col, &q, NOW, &s));
    CHECK(s.range_days == 365 && s.reviews[0].count == 73 && s.review_total == 6);
    q.range = STATS_ALL;
    CHECK(statsLoad(col, &q, NOW, &s));
    CHECK(s.range_days == 801 && s.review_total == 7);
    int bars = 0;
    for (int k = 0; k < STATS_KIND_COUNT; k++)
        bars += sum(&s.reviews[k]);
    CHECK(bars == 7 && s.reviews[0].count <= STATS_BARS_MAX);
    CHECK(s.streak == 2 && s.best_streak == 2);
    CHECK(s.memory_cards == 1 && s.difficulty[10] == 1 && s.median_difficulty == 50);
    q.deck = DEFAULT_DECK_ID;
    CHECK(statsLoad(col, &q, NOW, &s) && s.total == 1 && s.review_total == 7);
}

static void calendar(Collection *col)
{
    static Stats s;
    StatsQuery q = {.range = STATS_MONTH};
    CHECK(statsLoad(col, &q, NOW, &s));
    int64_t jan1 = dayFromCivil(2026, 1, 1), today = dayNumber(NOW, 4);
    CHECK(s.year == 2026 && s.this_year == 2026 && s.first_year == 2024);
    CHECK(s.calendar[today - jan1] == 2 && s.calendar[today - jan1 - 1] == 1);
    s.query.year = 2024;  // The query inside what's filled.
    CHECK(statsLoad(col, &s.query, NOW, &s));
    CHECK(s.year == 2024 && s.year_days == 366 && s.query.year == 2024);
    CHECK(s.calendar[today - 800 - dayFromCivil(2024, 1, 1)] == 1);
    // A day before anything is studied, the streak of the day before still counts.
    CHECK(statsLoad(col, &q, NOW + DAY_SECS, &s) && s.streak == 2);
    CHECK(statsLoad(col, &q, NOW + 2 * DAY_SECS, &s) && s.streak == 0 && s.best_streak == 2);
}

// What a damaged or odd synced collection could hold: nothing is written out of place.
static void damaged(Collection *col)
{
    static Stats s;
    int64_t due[] = {2147483600, INT64_MAX, INT64_MIN, 0};
    float stability[] = {3e9f, INFINITY, NAN, -1.0f};
    for (int i = 0; i < 80; i++) {  // More decks than are kept, with negative ids.
        Card c = {.id = i < 4 ? -2147483600000 - i : CARD_ID + 1 + i, .nid = 2, .did = -1 - i, .type = CARD_REVIEW,
                  .queue = QUEUE_REVIEW, .due = due[i % 4], .ivl = i % 2 ? -40 : INT32_MAX, .factor = INT32_MIN,
                  .has_memory = true, .stability = stability[i % 4], .difficulty = i % 3 ? NAN : 1e30f, .last_review = -1};
        colCardSave(col, &c);
    }
    col->rollover = -5;
    for (int range = 0; range < STATS_RANGE_COUNT; range++) {
        StatsQuery q = {.range = (StatsRange)range};
        CHECK(statsLoad(col, &q, NOW, &s));
        CHECK(s.due.count > 0 && s.due.count <= STATS_BARS_MAX && s.added.count > 0 && s.added.count <= STATS_BARS_MAX);
        CHECK(s.intervals.per >= 1 && s.stability.per >= 1);
        CHECK(s.average_retrievability >= 0 && s.average_retrievability <= 100);
        CHECK(sum(&s.due) == s.due_total);
    }
    col->rollover = 4;
}

void testStats(void)
{
    CHECK(system("rm -rf " TMP_ROOT "/stats && mkdir -p " TMP_ROOT "/stats") == 0);
    Collection col;
    CHECK(colOpen(&col, TMP_ROOT "/stats"));
    col.rollover = 4;
    emptyStats(&col);
    addCard(&col);
    review(&col, 0, 0, 3, 30, 1);
    review(&col, 0, 1, 1, 30, 1);
    review(&col, 0, 2, 0, 30, 4);  // Set by hand: not a review.
    review(&col, 1, 0, 3, 10, 1);
    review(&col, 45, 0, 3, 10, 1);
    review(&col, 60, 0, 3, -600, 0);
    review(&col, 300, 0, 2, 10, 1);
    review(&col, 800, 0, 4, 10, 1);
    ranges(&col);
    calendar(&col);
    damaged(&col);
    colClose(&col);
}
