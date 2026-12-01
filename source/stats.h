// The Stats tab's numbers, for the whole collection or one deck with its
// subdecks, over a range of days: today's study, the cards by state, a year's
// calendar with the streaks, what's due and what was added, the reviews by
// kind, true retention, the answer buttons, the hours, and the cards'
// intervals, ease and FSRS memory. They count what Anki's graphs count
// (tests/test_stats.py compares them with Anki's own library).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "collection.h"

#define STATS_BARS_MAX 75
#define STATS_HOURS 24
#define STATS_SLICES 20       // 5% each.
#define STATS_YEAR_DAYS 366
#define STATS_MATURE_DAYS 21  // A shorter interval is young.
#define STATS_EASE_MIN 130    // Percent: Anki's lowest ease.

typedef enum { STATS_MONTH, STATS_QUARTER, STATS_YEAR, STATS_ALL, STATS_RANGE_COUNT } StatsRange;
typedef enum { STATS_LEARN, STATS_RELEARN, STATS_YOUNG, STATS_MATURE, STATS_FILTERED, STATS_KIND_COUNT } StatsKind;
typedef enum {
    STATS_P_TODAY,
    STATS_P_YESTERDAY,
    STATS_P_WEEK,
    STATS_P_MONTH,
    STATS_P_YEAR,
    STATS_P_ALL,
    STATS_PERIOD_COUNT
} StatsPeriod;
typedef enum { STATS_YOUNG_PASSED, STATS_YOUNG_FAILED, STATS_MATURE_PASSED, STATS_MATURE_FAILED, STATS_OUTCOME_COUNT } StatsOutcome;

typedef struct {
    int64_t deck;      // 0: the whole collection.
    StatsRange range;
    int year;          // The calendar's, 0: this one.
} StatsQuery;

// Bars over per values (days; an interval's days; percent of ease) each.
typedef struct {
    int count, per;
    int v[STATS_BARS_MAX];
} StatsBars;

typedef struct {
    StatsQuery query;
    int today_cards, today_seconds, today_again, today_kinds[STATS_KIND_COUNT];
    int new_cards, learning, young, mature, suspended, total;
    int range_days;   // 30, 90, 365, or the days since the first review (30 at least).

    StatsBars due;    // From today (with the overdue) on.
    int due_total, due_tomorrow;
    StatsBars added;  // Up to today.
    int added_total;
    StatsBars reviews[STATS_KIND_COUNT];  // Up to today.
    int review_total, studied_days;
    int64_t review_seconds;
    int retention[STATS_PERIOD_COUNT][STATS_OUTCOME_COUNT];
    int buttons[3][4];  // Learning, young and mature cards; Again to Easy.
    int hours[STATS_HOURS], hours_correct[STATS_HOURS];

    StatsBars intervals, stability;  // The last bar has all the longer ones too.
    int average_interval, average_stability;
    int ease_cards, median_ease;  // Cards scheduled by SM-2; percent.
    StatsBars ease;               // From STATS_EASE_MIN on; the last, all the higher ones.
    int memory_cards;             // Cards with an FSRS memory state.
    int difficulty[STATS_SLICES], median_difficulty;           // 0 to 100%.
    int retrievability[STATS_SLICES], average_retrievability;  // 0 to 100%.
    int remembered;               // The cards recalled if all were asked now.

    int year, first_year, this_year, year_days;
    int calendar[STATS_YEAR_DAYS];  // Reviews on each day of year.
    int streak, best_streak;        // Days in a row (today needn't be studied yet).
} Stats;

// The days of a range that's not STATS_ALL, 0 for it.
int statsRangeDays(StatsRange range);
// Fills out (query may be out's own). False if the collection can't be read.
bool statsLoad(Collection *col, const StatsQuery *query, int64_t now, Stats *out);
