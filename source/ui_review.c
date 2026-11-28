// SPDX-License-Identifier: AGPL-3.0-or-later
// The reviewer (a card, Show answer, then Again, Hard, Good and Easy with
// their next intervals, as Anki's), Browse's preview of a card, and the note editor.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "font.h"
#include "gfx.h"
#include "lang.h"
#include "ui.h"
#include "ui_buttons.h"
#include "ui_common.h"
#include "ui_hit.h"
#include "util.h"

#define CARD_SIDE 24
#define CARD_RADIUS 16
#define ANSWER_GAP 14
#define ANSWER_W_MAX 240
#define EDIT_ROW_H 74

static void drawBackTitle(App *app, const char *title, Color color)
{
    gfxFillTriangleLeft(MARGIN - 4, 22, 12, 18, COLOR_DIM);
    uiHitAdd(0, 0, MARGIN + 30, REVIEW_TOP - 6, HIT_BACK, 0);
    int status_x = uiDrawStatus(&app->sys, app->prefs.clock_24h, gfxLayoutWidth() - MARGIN, 18, COLOR_TEXT, COLOR_DIM);
    gfxSetClip(MARGIN + 22, 0, status_x - MARGIN - 40, REVIEW_TOP);
    fontDraw(FONT_BOLD, 22, MARGIN + 22, 17, title, color);
    gfxResetClip();
}

// The card's area and the card in it, scrolled.
static void drawCard(App *app)
{
    int x = CARD_SIDE, y = REVIEW_TOP, w = gfxLayoutWidth() - 2 * CARD_SIDE, h = appCardAreaHeight();
    Color paper = app->prefs.night ? COLOR_CARD_NIGHT : GFX_RGB(0xFF, 0xFF, 0xFF);
    gfxFillRoundRect(x, y, w, h, CARD_RADIUS, paper);
    uiHitAdd(x, y, w, h, HIT_CARD, 0);
    if (!app->image.pixels) {
        if (app->image_error[0])
            fontDrawCentered(FONT_REGULAR, 18, x + w / 2.0f, y + h / 2.0f, app->image_error, COLOR_ERROR);
        return;
    }
    float detail = app->image_detail > 0 ? app->image_detail : 1.0f;
    float iw = (float)app->image.width / detail, ih = (float)app->image.height / detail;
    gfxSetClipRound(x, y, w, h, CARD_RADIUS);
    float left = (float)gfxToFb(x) + ((float)gfxToFb(w) - iw) / 2.0f;  // A narrower card: centered.
    gfxDrawImageScaledFb(left, (float)gfxToFb(y) - (float)app->card_scroll, iw, ih, app->image.width,
                         app->image.height, app->image.pixels);
    gfxResetClip();
    float view = (float)gfxToFb(h);
    if (ih > view + 1) {  // Taller than the area: where it is.
        float bar = view * view / ih, at = (view - bar) * (float)app->card_scroll / (ih - view);
        gfxFillRoundRect(x + w - 8, y + (int)(at / 1.5f), 4, (int)(bar / 1.5f), 2,
                         app->prefs.night ? COLOR_FAINT : GFX_RGB(0xB0, 0xB0, 0xB8));
    }
    if (app->image.content_height > app->image.height) {
        fontDrawCentered(FONT_REGULAR, 14, x + w / 2.0f, (float)(y + h - 12), T("(The card goes on; it's too long to show whole.)"),
                         COLOR_FAINT);
    }
}

static void drawCounts(App *app, int center)
{
    char n[16], l[16], r[16];
    snprintf(n, sizeof(n), "%d", app->remaining.new_count);
    snprintf(l, sizeof(l), "%d", app->remaining.learn_count);
    snprintf(r, sizeof(r), "%d", app->remaining.review_count);
    const char *parts[5] = {n, " + ", l, " + ", r};
    Color colors[5] = {COLOR_NEW, COLOR_DIM, COLOR_LEARN, COLOR_DIM, COLOR_REVIEW};
    int widths[5], total = 0;
    for (int i = 0; i < 5; i++)
        total += widths[i] = fontTextWidth(FONT_BOLD, 20, parts[i]);
    int x = center - total / 2;
    int current = app->card_kind == STUDY_NEW ? 0 : app->card_kind == STUDY_LEARN ? 2 : 4;
    for (int i = 0; i < 5; i++) {
        fontDraw(FONT_BOLD, 20, x, 18, parts[i], colors[i]);
        if (i == current && app->has_card)  // The kind of card shown, underlined as Anki does.
            gfxFillRoundRect(x, 46, widths[i], 3, 1, colors[i]);
        x += widths[i];
    }
}

static void drawDone(App *app)
{
    int w = gfxLayoutWidth(), mid = REVIEW_TOP + appCardAreaHeight() / 2;
    fontDrawCentered(FONT_BOLD, 28, w / 2.0f, (float)(mid - 40), T("Congratulations! You have finished this deck for now."),
                     COLOR_TEXT);
    char line[160];
    if (app->next_learning) {
        char at[16];
        appFormatTime(app, app->next_learning, at, sizeof(at));
        snprintf(line, sizeof(line), T("A card you're learning comes back at %s."), at);
    } else {
        snprintf(line, sizeof(line), "%s", T("New cards and reviews come back tomorrow."));
    }
    fontDrawCentered(FONT_REGULAR, 20, w / 2.0f, (float)(mid + 6), line, COLOR_DIM);
    char studied[96];
    snprintf(studied, sizeof(studied), T("Cards studied now: %d."), app->session.studied);
    fontDrawCentered(FONT_REGULAR, 18, w / 2.0f, (float)(mid + 44), studied, COLOR_FAINT);
}

static void drawAnswerButtons(App *app, int y)
{
    static const char *const LABELS[4] = {N_("Again"), N_("Hard"), N_("Good"), N_("Easy")};
    static const char *const KEYS[4] = {"ZL", "L", "R", "ZR"};
    const Color colors[4] = {COLOR_AGAIN, COLOR_HARD, COLOR_GOOD, COLOR_EASY};
    int w = gfxLayoutWidth();
    int bw = (w - 2 * MARGIN - 3 * ANSWER_GAP) / 4;
    bw = bw > ANSWER_W_MAX ? ANSWER_W_MAX : bw;
    int total = 4 * bw + 3 * ANSWER_GAP, x = (w - total) / 2, bh = 62;
    int by = y + (app->prefs.show_intervals ? 34 : 18);
    for (int i = 0; i < 4; i++, x += bw + ANSWER_GAP) {
        bool on = i == app->answer_cursor;
        if (app->prefs.show_intervals)
            fontDrawCentered(FONT_REGULAR, 17, x + bw / 2.0f, (float)(y + 18), app->intervals[i], COLOR_DIM);
        gfxFillRoundRect(x, by, bw, bh, 14, on ? COLOR_SURFACE_HI : COLOR_SURFACE);
        if (on)
            gfxFillRoundRect(x + 14, by + bh - 4, bw - 28, 4, 2, colors[i]);
        int kw = uiButtonWidth(KEYS[i]), lw = fontTextWidth(FONT_BOLD, 21, T(LABELS[i]));
        int start = x + (bw - kw - 10 - lw) / 2;
        uiDrawButton(start, by + bh / 2.0f, KEYS[i], COLOR_SURFACE_HI, COLOR_DIM);
        fontDrawMiddle(FONT_BOLD, 21, start + kw + 10, by + bh / 2.0f, T(LABELS[i]), colors[i]);
        uiHitAdd(x, y, bw, by + bh - y, HIT_ANSWER, i);
    }
}

static void drawQuestionButtons(App *app, int y)
{
    int w = gfxLayoutWidth(), bw = 360, bh = 62, bx = (w - bw) / 2, by = y + 34;
    uiDrawPillButton(bx, by, bw, bh, "A", T("Show answer"), COLOR_ACCENT, COLOR_BG, false);
    uiHitAdd(bx, by, bw, bh, HIT_SHOW_ANSWER, 0);
    if (app->sound_count) {
        int rw = 170;
        uiDrawPillButton(MARGIN, by + 8, rw, bh - 16, "Y", T("Replay"), COLOR_SURFACE_HI, COLOR_TEXT, false);
        uiHitAdd(MARGIN, by + 8, rw, bh - 16, HIT_REPLAY, 0);
    }
    if (app->session.undo_count) {
        int uw = 160;
        uiDrawPillButton(w - MARGIN - uw, by + 8, uw, bh - 16, "-", T("Undo"), COLOR_SURFACE_HI, COLOR_TEXT, false);
        uiHitAdd(w - MARGIN - uw, by + 8, uw, bh - 16, HIT_UNDO, 0);
    }
}

void uiDrawReview(App *app, uint64_t now_ns)
{
    (void)now_ns;
    const char *leaf = app->card_deck[0] ? deckLeaf(app->card_deck) : "";
    drawBackTitle(app, leaf, COLOR_DIM);
    if (app->prefs.show_counts)
        drawCounts(app, gfxLayoutWidth() / 2);
    int bar_y = REVIEW_TOP + appCardAreaHeight();
    if (!app->has_card) {
        drawDone(app);
        uiDrawFooter(T("[B] Back  [-] Undo  [+] Menu"));
        return;
    }
    drawCard(app);
    if (app->answer_shown) {
        drawAnswerButtons(app, bar_y);
        uiDrawFooter(app->sound_count ? T("[<>] Choose  [A] Answer  [ZL][L][R][ZR] Again to Easy  [Y] Replay  [-] Undo  [+] Menu")
                                      : T("[<>] Choose  [A] Answer  [ZL][L][R][ZR] Again to Easy  [-] Undo  [+] Menu"));
    } else {
        drawQuestionButtons(app, bar_y);
        uiDrawFooter(app->side.wants_typing ? T("[A] Show answer  [X] Type the answer  [-] Undo  [B] Back  [+] Menu")
                                            : T("[A] Show answer  [-] Undo  [B] Back  [+] Menu"));
    }
}

void uiDrawPreview(App *app)
{
    char title[160];
    snprintf(title, sizeof(title), "%s  \xC2\xB7  %s", T("Preview"), app->answer_shown ? T("Answer") : T("Question"));
    drawBackTitle(app, title, COLOR_TEXT);
    drawCard(app);
    int w = gfxLayoutWidth(), bw = 300, bh = 56, by = REVIEW_TOP + appCardAreaHeight() + 40;
    uiDrawPillButton((w - bw) / 2, by, bw, bh, "A", app->answer_shown ? T("Show the question") : T("Show the answer"),
                     COLOR_SURFACE_HI, COLOR_TEXT, false);
    uiHitAdd((w - bw) / 2, by, bw, bh, HIT_FLIP, 0);
    uiDrawFooter(T("[A] Flip  [<>] Previous and next  [X] Edit  [Y] Replay  [B] Back"));
}

// --- The note editor ---

static void drawEditRow(App *app, int index, int y, const char *label, const char *value, bool fixed)
{
    int w = gfxLayoutWidth(), x = MARGIN, rw = w - 2 * MARGIN;
    bool on = index == app->editor_cursor && app->panel == PANEL_NONE;
    if (on)
        uiRowHighlight(x - 12, y, rw + 24, EDIT_ROW_H - 6);
    fontDraw(FONT_REGULAR, 15, x + 8, y + 6, label, fixed ? COLOR_FAINT : COLOR_DIM);
    char *text = htmlToText(value);
    gfxSetClip(x + 8, y, rw - 16, EDIT_ROW_H);
    fontDraw(on ? FONT_BOLD : FONT_REGULAR, 21, x + 8, y + 30, text && text[0] ? text : "\xE2\x80\x94",
             text && text[0] ? COLOR_TEXT : COLOR_FAINT);
    gfxResetClip();
    free(text);
    uiHitAdd(x - 12, y, rw + 24, EDIT_ROW_H - 6, HIT_EDIT_ROW, index);
}

void uiDrawEditor(App *app)
{
    drawBackTitle(app, app->editor_new ? T("Add") : T("Edit note"), COLOR_TEXT);
    int rows = 2 + app->editor_type.field_count + 1;
    int top = REVIEW_TOP + 10, bottom = gfxLayoutHeight() - FOOTER_H - 80;
    int shown = (bottom - top) / EDIT_ROW_H;
    int first = app->editor_cursor >= shown ? app->editor_cursor - shown + 1 : 0;
    char deck[DECK_NAME_MAX] = "";
    for (int i = 0; i < app->deck_count; i++)
        if (app->decks[i].id == app->editor_deck)
            snprintf(deck, sizeof(deck), "%s", app->decks[i].name);
    for (int r = 0; r < shown && first + r < rows; r++) {
        int i = first + r, y = top + r * EDIT_ROW_H;
        if (i == 0)
            drawEditRow(app, i, y, T("Type"), app->editor_type.name, !app->editor_new);
        else if (i == 1)
            drawEditRow(app, i, y, T("Deck"), app->editor_new ? deck : T("(each card keeps its deck)"), !app->editor_new);
        else if (i < 2 + app->editor_type.field_count)
            drawEditRow(app, i, y, app->editor_type.fields[i - 2], app->editor_fields[i - 2], false);
        else
            drawEditRow(app, i, y, T("Tags"), app->editor_tags, false);
    }
    int w = gfxLayoutWidth(), bw = 240, bh = 54, by = gfxLayoutHeight() - FOOTER_H - 66;
    uiDrawPillButton(w - MARGIN - bw, by, bw, bh, "X", app->editor_new ? T("Add") : T("Save"), COLOR_ACCENT, COLOR_BG,
                     false);
    uiHitAdd(w - MARGIN - bw, by, bw, bh, HIT_EDIT_SAVE, 0);
    if (rows > shown) {
        char more[64];
        snprintf(more, sizeof(more), "%d / %d", app->editor_cursor + 1, rows);
        fontDraw(FONT_REGULAR, 16, MARGIN, by + 18, more, COLOR_FAINT);
    }
    uiDrawFooter(app->editor_new ? T("[A] Type  [X] Add  [B] Close") : T("[A] Type  [X] Save  [B] Close"));
}
