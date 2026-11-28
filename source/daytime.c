// SPDX-License-Identifier: AGPL-3.0-or-later
#include "daytime.h"

#include <time.h>

int64_t dayFromCivil(int year, int month, int mday)
{
    // Howard Hinnant's days_from_civil.
    int64_t y = (int64_t)year - (month <= 2);
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int64_t yoe = y - era * 400;
    int64_t doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + mday - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

void dayToCivil(int64_t day, int *year, int *month, int *mday)
{
    int64_t z = day + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    int d = (int)(doy - (153 * mp + 2) / 5 + 1);
    int m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *year = (int)(yoe + era * 400 + (m <= 2));
    *month = m;
    *mday = d;
}

int64_t dayNumber(int64_t unix_secs, int rollover_hour)
{
    time_t t = (time_t)(unix_secs - (int64_t)rollover_hour * 3600);
    struct tm local;
    if (!localtime_r(&t, &local))
        return (int64_t)t / 86400;
    return dayFromCivil(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
}

int64_t dayStart(int64_t day, int rollover_hour)
{
    int year, month, mday;
    dayToCivil(day, &year, &month, &mday);
    struct tm local = {0};
    local.tm_year = year - 1900;
    local.tm_mon = month - 1;
    local.tm_mday = mday;
    local.tm_hour = rollover_hour;
    local.tm_isdst = -1;
    time_t t = mktime(&local);
    if (t == (time_t)-1)
        return day * 86400 + (int64_t)rollover_hour * 3600;
    return (int64_t)t;
}
