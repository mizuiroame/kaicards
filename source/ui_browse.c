// SPDX-License-Identifier: AGPL-3.0-or-later
// The Browse tab: the search, then the cards found (sort field, card, due, deck).
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "daytime.h"
#include "font.h"
#include "gfx.h"
#include "lang.h"
#include "ui.h"
#include "ui_buttons.h"
#include "ui_common.h"
#include "ui_hit.h"

#define SEARCH_TOP 76
#define SEARCH_H 44

static Color typeColor(const BrowseRow *r)
{
    if (r->queue == QUEUE_SUSPENDED)
        return COLOR_HARD;
    if (r->type == CARD_NEW)
        return COLOR_NEW;
    if (r->queue == QUEUE_LEARN || r->queue == QUEUE_DAY_LEARN)
        return COLOR_LEARN;
    return COLOR_REVIEW;
}

void uiDrawBrowse(App *app)
{
    int w = gfxLayoutWidth();
    // The search box: a tap or Y types it.
    int sx = MARGIN, sw = w - 2 * MARGIN;
    gfxFillRoundRect(sx, SEARCH_TOP, sw, SEARCH_H, SEARCH_H / 2, COLOR_SURFACE_HI);
    uiDrawButton(sx + 12, SEARCH_TOP + SEARCH_H / 2.0f, "Y", COLOR_SURFACE, COLOR_DIM);
    gfxSetClip(sx + 50, SEARCH_TOP, sw - 200, SEARCH_H);
    fontDrawMiddle(FONT_REGULAR, 19, sx + 50, SEARCH_TOP + SEARCH_H / 2.0f, app->search, COLOR_TEXT);
    gfxResetClip();
    char count[64];
    snprintf(count, sizeof(count),
             app->browse_count >= SEARCH_MAX_RESULTS ? T("The first %d cards")
             : app->browse_count == 1                ? T("1 card")
                                                     : T("%d cards"),
             app->browse_count);
    int cw = fontTextWidth(FONT_REGULAR, 17, count);
    fontDrawMiddle(FONT_REGULAR, 17, sx + sw - 18 - cw, SEARCH_TOP + SEARCH_H / 2.0f, count, COLOR_DIM);
    uiHitAdd(sx, SEARCH_TOP, sw, SEARCH_H, HIT_SEARCH, 0);

    int col_card = w / 2 - 40, col_due = w - MARGIN - 420, col_deck = w - MARGIN - 270;
    fontDraw(FONT_BOLD, 16, MARGIN + 8, BROWSE_TOP - 24, T("Sort field"), COLOR_DIM);
    fontDraw(FONT_BOLD, 16, col_card, BROWSE_TOP - 24, T("Card"), COLOR_DIM);
    fontDraw(FONT_BOLD, 16, col_due, BROWSE_TOP - 24, T("Due date"), COLOR_DIM);
    fontDraw(FONT_BOLD, 16, col_deck, BROWSE_TOP - 24, T("Deck"), COLOR_DIM);
    if (!app->browse_count) {
        fontDrawCentered(FONT_REGULAR, 20, w / 2.0f, 300.0f, T("No cards match this search."), COLOR_DIM);
        uiDrawFooter(T("[Y] Search  [ZL][ZR] Tabs  [+] Menu"));
        return;
    }
    int rows = appBrowseRowsShown(), view_h = rows * BROWSE_ROW_H;
    int64_t today = dayNumber((int64_t)time(NULL), app->col.rollover);
    gfxSetClip(0, BROWSE_TOP, w, view_h);
    uiHitClip(BROWSE_TOP, BROWSE_TOP + view_h);
    uiHitAdd(0, BROWSE_TOP, w, view_h, HIT_LIST, 0);
    int first = app->browse_scroll / BROWSE_ROW_H;
    for (int i = first; i < app->browse_count && i <= first + rows; i++) {
        const BrowseRow *r = &app->browse[i];
        int y = BROWSE_TOP + i * BROWSE_ROW_H - app->browse_scroll;
        bool on = i == app->browse_cursor && app->panel == PANEL_NONE;
        if (on)
            uiRowHighlight(MARGIN - 12, y, w - 2 * MARGIN + 24, BROWSE_ROW_H - 4);
        float mid = y + (BROWSE_ROW_H - 4) / 2.0f;
        gfxFillCircle(MARGIN, (int)mid, 4, typeColor(r));
        gfxSetClip(MARGIN + 12, y, col_card - MARGIN - 24, BROWSE_ROW_H);
        fontDrawMiddle(on ? FONT_BOLD : FONT_REGULAR, 18, MARGIN + 12, mid, r->sort[0] ? r->sort : "\xE2\x80\x94",
                       r->queue == QUEUE_SUSPENDED ? COLOR_DIM : COLOR_TEXT);
        gfxSetClip(col_card, y, col_due - col_card - 12, BROWSE_ROW_H);
        fontDrawMiddle(FONT_REGULAR, 17, col_card, mid, r->card, COLOR_DIM);
        char due[48];
        searchFormatDue(r, today, app->col.rollover, due, sizeof(due));
        gfxSetClip(col_due, y, col_deck - col_due - 12, BROWSE_ROW_H);
        fontDrawMiddle(FONT_REGULAR, 17, col_due, mid, due[0] == '(' ? T(due) : due, COLOR_DIM);
        gfxSetClip(col_deck, y, w - MARGIN - col_deck, BROWSE_ROW_H);
        fontDrawMiddle(FONT_REGULAR, 17, col_deck, mid, deckLeaf(r->deck), COLOR_DIM);
        gfxSetClip(0, BROWSE_TOP, w, view_h);
        uiHitAdd(MARGIN - 12, y, w - 2 * MARGIN + 24, BROWSE_ROW_H - 4, HIT_BROWSE_ROW, i);
    }
    uiHitClip(0, gfxLayoutHeight());
    gfxResetClip();
    if (app->browse_count > rows) {
        int bar = view_h * rows / app->browse_count, max = app->browse_count * BROWSE_ROW_H - view_h;
        int at = BROWSE_TOP + (view_h - bar) * app->browse_scroll / (max > 0 ? max : 1);
        gfxFillRoundRect(w - 10, at, 4, bar, 2, COLOR_FAINT);
    }
    uiDrawFooter(T("[A] Preview  [X] Edit  [Y] Search  [-] Suspend  [ZL][ZR] Tabs  [+] Menu"));
}
