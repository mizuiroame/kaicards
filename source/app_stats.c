// SPDX-License-Identifier: AGPL-3.0-or-later
// The Stats tab's choices (the deck, the range of days, the calendar's year) and its numbers.
#include <time.h>

#include "app.h"
#include "buttons.h"
#include "lang.h"

#define SCROLL_STEP 60
#define SCROLL_PAGE 420

void appStatsRefresh(App *app)
{
    app->stats_stale = false;
    Deck deck;
    if (app->col_open && app->stats.query.deck && !colDeckGet(&app->col, app->stats.query.deck, &deck))
        app->stats.query.deck = 0;  // Deleted, or gone in a sync.
    if (app->col_open && !statsLoad(&app->col, &app->stats.query, (int64_t)time(NULL), &app->stats))
        appNotice(app, NOTICE_ERROR, T("The stats couldn't be read."));
}

void appStatsSetRange(App *app, int range)
{
    if (range < 0 || range >= STATS_RANGE_COUNT || range == (int)app->stats.query.range)
        return;
    app->stats.query.range = (StatsRange)range;
    appStatsRefresh(app);
}

void appStatsTurnYear(App *app, int by)
{
    int year = app->stats.year + by;
    if (year < app->stats.first_year || year > app->stats.this_year)
        return;
    app->stats.query.year = year == app->stats.this_year ? 0 : year;
    appStatsRefresh(app);
}

void appStatsButtons(App *app, uint64_t pressed)
{
    int by = pressed & BUTTONS_DOWN                  ? SCROLL_STEP
             : pressed & BUTTONS_UP                  ? -SCROLL_STEP
             : pressed & HidNpadButton_StickRDown    ? SCROLL_PAGE
             : pressed & HidNpadButton_StickRUp      ? -SCROLL_PAGE
                                                     : 0;
    if (by) {
        int at = app->stats_scroll + by;
        app->stats_scroll = at < 0 ? 0 : at;  // Drawing keeps it above the page's end.
    } else if (pressed & HidNpadButton_X) {
        app->stats.query.deck = app->stats.query.deck ? 0 : app->current_deck;
        appStatsRefresh(app);
    } else if (pressed & HidNpadButton_L) {
        appStatsSetRange(app, (int)app->stats.query.range - 1);
    } else if (pressed & HidNpadButton_R) {
        appStatsSetRange(app, (int)app->stats.query.range + 1);
    } else if (pressed & BUTTONS_LEFT) {
        appStatsTurnYear(app, -1);
    } else if (pressed & BUTTONS_RIGHT) {
        appStatsTurnYear(app, 1);
    }
}
