// Study days, as Anki counts them: a day starts at the rollover hour (4 a.m.
// by default) in local time, not at midnight, so a late session still counts
// as the evening's. Days are numbered from 1970-01-01 (local).
#pragma once

#include <stdint.h>

#define DAYTIME_ROLLOVER_DEFAULT 4

// The study day of a moment (seconds since 1970, UTC).
int64_t dayNumber(int64_t unix_secs, int rollover_hour);
// When a study day starts (seconds since 1970, UTC).
int64_t dayStart(int64_t day, int rollover_hour);
// Days from 1970-01-01 to a calendar date (proleptic Gregorian).
int64_t dayFromCivil(int year, int month, int mday);
// The calendar date of a day number.
void dayToCivil(int64_t day, int *year, int *month, int *mday);
