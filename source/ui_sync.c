// SPDX-License-Identifier: AGPL-3.0-or-later
// The sync's panels: how far it is, and which side to keep when the two can't be joined.
#include <stdio.h>

#include "font.h"
#include "gfx.h"
#include "lang.h"
#include "ui.h"
#include "ui_common.h"
#include "ui_hit.h"

#define PANEL_RADIUS 22
#define SYNCING_W 640
#define SYNCING_H 220
#define CHOOSE_W 760
#define CHOICE_H 62
#define CANCEL_W 200
#define CANCEL_H 46

static void panelBox(int w, int h, int *x, int *y)
{
    *x = (gfxLayoutWidth() - w) / 2;
    *y = (gfxLayoutHeight() - h) / 2;
    gfxFillRoundRect(*x, *y, w, h, PANEL_RADIUS, COLOR_SURFACE);
}

static void stageText(const SyncProgress *p, char *out, size_t size)
{
    if (p->cancel)
        snprintf(out, size, "%s", T("Cancelling..."));
    else if (p->stage == SYNC_STAGE_CONNECT)
        snprintf(out, size, "%s", T("Connecting..."));
    else if (p->progress > 0 && p->stage == SYNC_STAGE_CARDS)
        snprintf(out, size, T("Sending the collection: %d%%"), (int)(p->progress * 100.0f));
    else if (p->stage == SYNC_STAGE_CARDS)
        snprintf(out, size, T("Cards and reviews: %d sent, %d received"), p->sent, p->received);
    else
        snprintf(out, size, T("Pictures and sounds: %d sent, %d received"), p->sent, p->received);
}

void uiDrawSyncing(App *app, uint64_t now_ns)
{
    uiDim();
    int x, y;
    panelBox(SYNCING_W, SYNCING_H, &x, &y);
    fontDraw(FONT_BOLD, 22, x + 28, y + 24, T("Syncing..."), COLOR_TEXT);
    fontDrawClipped(FONT_REGULAR, 16, x + 28, y + 60, SYNCING_W - 100, app->sync.address, COLOR_FAINT);
    uiDrawSpinner(x + SYNCING_W - 44.0f, y + 40.0f, 12.0f, now_ns, COLOR_ACCENT);
    char line[160];
    stageText(&app->sync_progress, line, sizeof(line));
    fontDrawClipped(FONT_REGULAR, 19, x + 28, y + 100, SYNCING_W - 56, line, COLOR_TEXT);
    int bx = x + SYNCING_W - 28 - CANCEL_W, by = y + SYNCING_H - 24 - CANCEL_H;
    uiDrawPillButton(bx, by, CANCEL_W, CANCEL_H, "B", T("Cancel"), COLOR_SURFACE_HI, COLOR_TEXT, false);
    uiHitAdd(bx, by, CANCEL_W, CANCEL_H, HIT_SYNC_CANCEL, 0);
    uiDrawFooter(T("[B] Cancel"));
}

static const char *choiceLabel(SyncChoice c)
{
    return c == SYNC_CHOICE_DOWNLOAD ? T("Download from the server")
           : c == SYNC_CHOICE_UPLOAD ? T("Upload to the server")
                                     : T("Cancel");
}

static const char *choiceHelp(SyncChoice c)
{
    return c == SYNC_CHOICE_DOWNLOAD ? T("The server's collection replaces this console's.")
           : c == SYNC_CHOICE_UPLOAD ? T("This console's collection replaces the server's, for all your devices.")
                                     : T("Nothing changes on either side.");
}

void uiDrawSyncChoose(App *app)
{
    uiDim();
    char text[512], counts[96], lines[4][160];
    snprintf(counts, sizeof(counts), T("Cards on this console: %d."), app->sync_cards);
    bool both = app->sync_choice_count > 2;
    if (both)
        snprintf(text, sizeof(text), "%s %s %s", T(app->sync_why),
                 T("One of the two must be kept whole, and replaces the other."), counts);
    else
        snprintf(text, sizeof(text), "%s %s", T(app->sync_why), counts);
    int nl = uiWrapLines(FONT_REGULAR, 18, text, CHOOSE_W - 56, lines, 4), x, y;
    panelBox(CHOOSE_W, 76 + nl * 26 + 16 + app->sync_choice_count * CHOICE_H + 20, &x, &y);
    uiHitAdd(x, y, CHOOSE_W, 76 + nl * 26 + 16 + app->sync_choice_count * CHOICE_H + 20, HIT_MENU_ITEM, -1);
    fontDraw(FONT_BOLD, 22, x + 28, y + 24, both ? T("Which collection to keep?") : T("Copy to one side?"), COLOR_TEXT);
    for (int i = 0; i < nl; i++)
        fontDraw(FONT_REGULAR, 18, x + 28, y + 66 + i * 26, lines[i], COLOR_DIM);
    for (int i = 0; i < app->sync_choice_count; i++) {
        int ry = y + 82 + nl * 26 + i * CHOICE_H;
        bool on = i == app->sync_choice;
        if (on)
            uiRowHighlight(x + 12, ry, CHOOSE_W - 24, CHOICE_H - 6);
        fontDraw(on ? FONT_BOLD : FONT_REGULAR, 20, x + 28, ry + 6, choiceLabel(app->sync_choices[i]), COLOR_TEXT);
        fontDrawClipped(FONT_REGULAR, 15, x + 28, ry + 33, CHOOSE_W - 56, choiceHelp(app->sync_choices[i]), COLOR_DIM);
        uiHitAdd(x + 12, ry, CHOOSE_W - 24, CHOICE_H - 6, HIT_SYNC_CHOICE, i);
    }
    uiDrawFooter(T("[A] Choose  [B] Cancel"));
}
