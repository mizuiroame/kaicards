// SPDX-License-Identifier: AGPL-3.0-or-later
// The Browse tab (the search, then the cards found: sort field, card, due,
// deck) and the Stats tab (today, the cards by state, the next 30 days'
// reviews, the last 30 days' reviews), with charts in the cards' colors.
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

// --- Stats ---

static void drawBars(int x, int y, int w, int h, const int *values, int count, Color color, const char *left,
                     const char *right)
{
    int max = 1;
    for (int i = 0; i < count; i++)
        max = values[i] > max ? values[i] : max;
    gfxFillRect(x, y + h, w, 1, COLOR_SURFACE_HI);
    int gap = 4, bw = (w - gap * (count - 1)) / count;
    for (int i = 0; i < count; i++) {
        int bh = values[i] * (h - 20) / max;
        if (values[i] && bh < 2)
            bh = 2;
        gfxFillRoundRect(x + i * (bw + gap), y + h - bh, bw, bh, 2, color);
    }
    char top[16];
    snprintf(top, sizeof(top), "%d", max);
    fontDraw(FONT_REGULAR, 14, x, y - 4, top, COLOR_FAINT);
    fontDraw(FONT_REGULAR, 14, x, y + h + 6, left, COLOR_FAINT);
    int rw = fontTextWidth(FONT_REGULAR, 14, right);
    fontDraw(FONT_REGULAR, 14, x + w - rw, y + h + 6, right, COLOR_FAINT);
}

static int drawNumber(int x, int y, int value, const char *label, Color color)
{
    char v[24];
    snprintf(v, sizeof(v), "%d", value);
    fontDraw(FONT_BOLD, 30, x, y, v, color);
    fontDraw(FONT_REGULAR, 16, x, y + 40, label, COLOR_DIM);
    return 0;
}

void uiDrawStats(App *app)
{
    int w = gfxLayoutWidth(), h = gfxLayoutHeight();
    const Stats *s = &app->stats;
    // Which cards: the whole collection, or the chosen deck (X).
    const char *scope = T("All decks");
    for (int i = 0; i < app->deck_count && s->deck; i++)
        if (app->decks[i].id == s->deck)
            scope = app->decks[i].name;
    gfxFillRoundRect(MARGIN, 76, 420, 40, 20, COLOR_SURFACE_HI);
    uiDrawButton(MARGIN + 10, 96.0f, "X", COLOR_SURFACE, COLOR_DIM);
    gfxSetClip(MARGIN + 46, 76, 360, 40);
    fontDrawMiddle(FONT_BOLD, 18, MARGIN + 46, 96.0f, scope, COLOR_TEXT);
    gfxResetClip();
    uiHitAdd(MARGIN, 76, 420, 40, HIT_STATS_SCOPE, 0);

    int top = 136 - app->stats_scroll, view_bottom = h - FOOTER_H;
    gfxSetClip(0, 126, w, view_bottom - 126);
    uiHitAdd(0, 126, w, view_bottom - 126, HIT_LIST, 0);
    // Today.
    fontDraw(FONT_BOLD, 20, MARGIN, top, T("Today"), COLOR_TEXT);
    char line[200];
    int minutes = (s->today_seconds + 30) / 60;
    int passed = s->today_cards - s->today_again;
    snprintf(line, sizeof(line), T("%d cards in %d minutes. Again: %d. Correct: %d%%."), s->today_cards, minutes,
             s->today_again, s->today_cards ? passed * 100 / s->today_cards : 0);
    fontDraw(FONT_REGULAR, 18, MARGIN, top + 32, line, COLOR_DIM);
    // The cards by state.
    int y = top + 84, col = (w - 2 * MARGIN) / 6;
    fontDraw(FONT_BOLD, 20, MARGIN, y, T("Cards"), COLOR_TEXT);
    y += 36;
    drawNumber(MARGIN, y, s->new_cards, T("New"), COLOR_NEW);
    drawNumber(MARGIN + col, y, s->learning, T("Learning"), COLOR_LEARN);
    drawNumber(MARGIN + 2 * col, y, s->young, T("Young"), COLOR_REVIEW);
    drawNumber(MARGIN + 3 * col, y, s->mature, T("Mature"), GFX_RGB(0x2E, 0x9E, 0x4F));
    drawNumber(MARGIN + 4 * col, y, s->suspended, T("Suspended"), COLOR_HARD);
    drawNumber(MARGIN + 5 * col, y, s->total, T("Total"), COLOR_TEXT);
    // The next 30 days, and the last.
    y += 104;
    fontDraw(FONT_BOLD, 20, MARGIN, y, T("Due in the next 30 days"), COLOR_TEXT);
    drawBars(MARGIN, y + 44, w - 2 * MARGIN, 150, s->forecast, STATS_DAYS, COLOR_ACCENT, T("Today"), T("In 30 days"));
    y += 240;
    fontDraw(FONT_BOLD, 20, MARGIN, y, T("Reviews in the last 30 days"), COLOR_TEXT);
    if (s->month_reviews) {
        snprintf(line, sizeof(line), T("Remembered: %d%% of %d reviews"), s->month_passed * 100 / s->month_reviews,
                 s->month_reviews);
        int lw = fontTextWidth(FONT_REGULAR, 17, line);
        fontDraw(FONT_REGULAR, 17, w - MARGIN - lw, y + 4, line, COLOR_DIM);
    }
    drawBars(MARGIN, y + 44, w - 2 * MARGIN, 150, s->history, STATS_DAYS, COLOR_REVIEW, T("30 days ago"), T("Today"));
    int content = y + 44 + 190 - top;
    gfxResetClip();
    int max = content - (view_bottom - 136);
    if (app->stats_scroll > (max > 0 ? max : 0))
        app->stats_scroll = max > 0 ? max : 0;
    uiDrawFooter(T("[^v] Scroll  [X] All decks or this one  [ZL][ZR] Tabs  [+] Menu"));
}
