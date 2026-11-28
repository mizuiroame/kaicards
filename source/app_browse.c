// SPDX-License-Identifier: AGPL-3.0-or-later
// The Browse tab (cards found by a search, as Anki's browser) and the Stats tab's numbers.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "buttons.h"
#include "daytime.h"
#include "gfx.h"
#include "keyboard_system.h"
#include "lang.h"

int appBrowseRowsShown(void)
{
    return (gfxLayoutHeight() - BROWSE_TOP - FOOTER_H - 8) / BROWSE_ROW_H;
}

void appBrowseRefresh(App *app)
{
    free(app->browse);
    app->browse = NULL;
    app->browse_count = 0;
    app->browse_stale = false;
    if (!app->col_open)
        return;
    int64_t today = dayNumber((int64_t)time(NULL), app->col.rollover);
    app->browse_count = searchCards(&app->col, app->search, today, &app->browse);
    if (app->browse_cursor >= app->browse_count)
        app->browse_cursor = app->browse_count ? app->browse_count - 1 : 0;
}

static void keepShown(App *app)
{
    int rows = appBrowseRowsShown();
    int top = app->browse_scroll / BROWSE_ROW_H;
    if (app->browse_cursor < top)
        app->browse_scroll = app->browse_cursor * BROWSE_ROW_H;
    else if (app->browse_cursor >= top + rows)
        app->browse_scroll = (app->browse_cursor - rows + 1) * BROWSE_ROW_H;
}

static void move(App *app, int by)
{
    if (!app->browse_count)
        return;
    int c = app->browse_cursor + by;
    app->browse_cursor = c < 0 ? 0 : c >= app->browse_count ? app->browse_count - 1 : c;
    keepShown(app);
}

void appBrowseButtons(App *app, uint64_t pressed)
{
    if (pressed & BUTTONS_UP)
        move(app, -1);
    else if (pressed & BUTTONS_DOWN)
        move(app, 1);
    else if (pressed & (HidNpadButton_Left | HidNpadButton_StickRUp))
        move(app, -appBrowseRowsShown());
    else if (pressed & (HidNpadButton_Right | HidNpadButton_StickRDown))
        move(app, appBrowseRowsShown());
    else if (pressed & HidNpadButton_Y) {
        char typed[256];
        if (systemKeyboardInput(T("Search (words, deck:Name, tag:name, is:due, is:new...)"), app->search, typed,
                                sizeof(typed), sizeof(typed) - 1) == SYSTEM_KEYBOARD_OK) {
            snprintf(app->search, sizeof(app->search), "%s", typed[0] ? typed : "deck:*");
            app->browse_cursor = 0;
            app->browse_scroll = 0;
            appBrowseRefresh(app);
        }
    } else if ((pressed & HidNpadButton_A) && app->browse_count) {
        app->preview_card = app->browse[app->browse_cursor].cid;
        app->view = VIEW_PREVIEW;
        app->answer_shown = false;
        appRenderCard(app);
    } else if ((pressed & HidNpadButton_X) && app->browse_count) {
        appOpenEditor(app, app->browse[app->browse_cursor].nid);
    } else if ((pressed & HidNpadButton_Minus) && app->browse_count) {
        BrowseRow *r = &app->browse[app->browse_cursor];
        bool suspend = r->queue != QUEUE_SUSPENDED;
        if (studySetSuspended(&app->col, r->cid, suspend))
            appNotice(app, NOTICE_DONE, suspend ? T("Card suspended.") : T("Card unsuspended."));
        appBrowseRefresh(app);
        appRefreshDecks(app);
    }
}

void appStatsRefresh(App *app)
{
    app->stats_stale = false;
    if (app->col_open)
        statsLoad(&app->col, app->stats.deck, (int64_t)time(NULL), &app->stats);
}
