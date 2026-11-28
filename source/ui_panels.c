// SPDX-License-Identifier: AGPL-3.0-or-later
// The panels in pages, drawn as KaiPlayer's Settings (760 wide, a Back pill on
// the pages, values in the accent with arrows), the About page, and the lists to choose from.
#include <stdio.h>
#include <string.h>

#include "font.h"
#include "gfx.h"
#include "lang.h"
#include "ui.h"
#include "ui_brand.h"
#include "ui_common.h"
#include "ui_hit.h"

#define PANEL_RADIUS 22
#define PANEL_W_MAX 760
#define ROW_H 50
#define ABOUT_BRAND_H 64
#define ABOUT_ICON 84
#define PICK_ROWS 9

static int minInt(int a, int b)
{
    return a < b ? a : b;
}

// About's paragraphs from y down; returns where they end. Measures only, without draw.
static int drawAboutText(int x, int y, int w, bool draw)
{
    const char *paragraphs[] = {
        T("A flashcard app for Switch 2 homebrew, by Mizuiro, that studies Anki's decks: import .apkg and .colpkg "
          "files, review with FSRS or SM-2, add and edit notes. Free software under the GNU AGPL 3.0."),
        T("Scheduling ported from Anki (AGPL 3.0) and FSRS from fsrs-rs (Open Spaced Repetition, BSD 3-Clause). "
          "Cards drawn by MuPDF (Artifex, AGPL 3.0), with FreeType, HarfBuzz, Gumbo, libjpeg, OpenJPEG and zlib."),
        T("Collection: SQLite (public domain). Decks: Zstandard (BSD), Jansson (MIT) and libwebp (BSD). Sounds: dr_mp3, dr_wav and "
          "stb_vorbis (public domain). Text: Noto Sans (SIL OFL 1.1) and the console's fonts. Also libnx, libounce and Mesa."),
        T("Not affiliated with Anki's makers, nor with Nintendo. \"Anki\" is their name: KaiCards only reads "
          "the decks it makes. Add-ons and card scripts (JavaScript) don't run here."),
    };
    for (size_t p = 0; p < sizeof(paragraphs) / sizeof(paragraphs[0]); p++) {
        char lines[6][160];
        int n = uiWrapLines(FONT_REGULAR, 17, paragraphs[p], w, lines, 6);
        for (int i = 0; i < n; i++, y += 25)
            if (draw)
                fontDraw(FONT_REGULAR, 17, x, y, lines[i], p == 0 ? COLOR_TEXT : COLOR_DIM);
        y += 12;
    }
    return y;
}

static void drawBack(int x, int y)
{
    int bw = fontTextWidth(FONT_BOLD, 16, T("Back")) + 44;
    gfxFillRoundRect(x + 28, y + 22, bw, 36, 18, COLOR_SURFACE_HI);
    gfxFillTriangleLeft(x + 42, y + 33, 10, 14, COLOR_TEXT);
    fontDrawMiddle(FONT_BOLD, 16, x + 60, y + 40.0f, T("Back"), COLOR_TEXT);
    uiHitAdd(x + 20, y + 14, bw + 16, 52, HIT_PANEL_BACK, 0);
}

static void drawAbout(int x, int y, int w)
{
    uiDrawAppIcon(x + 32, y + 84, ABOUT_ICON);
    fontDraw(FONT_BOLD, 30, x + 32 + ABOUT_ICON + 22, y + 92, "KaiCards", COLOR_TEXT);
    fontDraw(FONT_REGULAR, 18, x + 32 + ABOUT_ICON + 22, y + 134, KAICARDS_VERSION, COLOR_DIM);
    drawAboutText(x + 32, y + 84 + ABOUT_ICON + 20, w - 64, true);
}

static void drawRow(const PanelRow *r, int i, bool on, int x, int y, int w)
{
    int ry = y + 84 + i * ROW_H;
    if (on)
        uiRowHighlight(x + 14, ry, w - 28, ROW_H - 4);
    float mid = ry + (ROW_H - 4) / 2.0f;
    fontDrawMiddle(on ? FONT_BOLD : FONT_REGULAR, 21, x + 32, mid, T(r->label), COLOR_TEXT);
    int right = x + w - 34;
    const char *shown = r->value_is_name ? T(r->value) : r->value;
    int max_vw = w / 2 - 60, vw = fontTextWidth(FONT_BOLD, 20, shown);
    vw = vw > max_vw ? max_vw : vw;
    if (r->kind == ROW_STEP) {
        gfxFillTriangleRight(right - 10, (int)mid - 8, 10, 16, COLOR_DIM);
        gfxSetClip(right - 22 - vw, ry, vw, ROW_H);
        fontDrawMiddle(FONT_BOLD, 20, right - 22 - vw, mid, shown, COLOR_ACCENT);
        gfxResetClip();
        gfxFillTriangleLeft(right - 42 - vw, (int)mid - 8, 10, 16, COLOR_DIM);
        int half = (w - 28) / 2;
        uiHitAdd(x + 14, ry, half, ROW_H - 4, HIT_ROW_STEP, i * 2);
        uiHitAdd(x + 14 + half, ry, w - 28 - half, ROW_H - 4, HIT_ROW_STEP, i * 2 + 1);
        return;
    }
    int arrow = r->kind == ROW_OPEN ? 22 : 0;
    if (shown[0]) {
        gfxSetClip(right - arrow - vw, ry, vw, ROW_H);
        fontDrawMiddle(FONT_BOLD, 20, right - arrow - vw, mid, shown, r->kind == ROW_INFO ? COLOR_DIM : COLOR_TEXT);
        gfxResetClip();
    }
    if (arrow)
        gfxFillTriangleRight(right - 10, (int)mid - 8, 10, 16, on ? COLOR_TEXT : COLOR_DIM);
    uiHitAdd(x + 14, ry, w - 28, ROW_H - 4, HIT_ROW, i);
}

void uiDrawRowsPanel(App *app, bool options)
{
    uiDim();
    PanelRow rows[PANEL_ROWS_MAX];
    int n = options ? appOptionsRows(app, rows) : appSettingsRows(app, rows);
    int page = options ? app->options_page : app->settings_page;
    int cursor = options ? app->options_cursor : app->settings_cursor;
    bool about = !options && page == 3;
    int w = minInt(PANEL_W_MAX, gfxLayoutWidth() - 40);
    int h = about ? 84 + ABOUT_ICON + 20 + drawAboutText(0, 0, w - 64, false) + ABOUT_BRAND_H + 32
                  : 84 + n * ROW_H + 76 + (page == 0 && !options ? 30 : 0);
    int x = (gfxLayoutWidth() - w) / 2, y = (gfxLayoutHeight() - h) / 2;
    gfxFillRoundRect(x, y, w, h, PANEL_RADIUS, COLOR_SURFACE);
    uiHitAdd(x, y, w, h, HIT_ROW, -1);
    int tx = x + 28;
    if (page != 0) {
        drawBack(x, y);
        tx += fontTextWidth(FONT_BOLD, 16, T("Back")) + 44 + 18;
    }
    char title[DECK_NAME_MAX + 64];
    if (options && page == 0) {
        const char *deck = "";
        for (int i = 0; i < app->deck_count; i++)
            if (app->decks[i].id == app->options_deck)
                deck = deckLeaf(app->decks[i].name);
        snprintf(title, sizeof(title), "%s: %s", T(appOptionsTitle(app)), deck);
    } else {
        snprintf(title, sizeof(title), "%s", T(options ? appOptionsTitle(app) : appSettingsTitle(app)));
    }
    gfxSetClip(tx, y, x + w - 28 - tx, 80);
    fontDrawMiddle(FONT_BOLD, 22, tx, y + 40.0f, title, COLOR_TEXT);
    gfxResetClip();
    if (about) {
        drawAbout(x, y, w);
        uiDrawBrandRight(x + w - 32, y + h - 20 - ABOUT_BRAND_H, ABOUT_BRAND_H);
        uiDrawFooter(T("[B] Back"));
        return;
    }
    for (int i = 0; i < n; i++)
        drawRow(&rows[i], i, i == cursor, x, y, w);
    if (cursor < n && rows[cursor].help) {
        char lines[3][160];
        int nl = uiWrapLines(FONT_REGULAR, 16, T(rows[cursor].help), w - 64, lines, 3);
        for (int i = 0; i < nl; i++)
            fontDraw(FONT_REGULAR, 16, x + 32, y + 84 + n * ROW_H + 10 + i * 22, lines[i], COLOR_DIM);
    }
    if (page == 0 && !options)
        fontDrawClipped(FONT_REGULAR, 16, x + 32, y + h - 40, w - 64,
                        T("Open source (AGPL 3.0)  \xC2\xB7  by Mizuiro"), COLOR_FAINT);
    uiDrawFooter(page == 0 && !options ? T("[A] Open  [B] Close")
                 : options && page == 0 ? T("[<>] Change  [A] Choose  [B] Close")
                                        : T("[<>] Change  [A] Choose  [B] Back"));
}

void uiDrawPick(App *app)
{
    uiDim();
    static const char *const TITLES[] = {N_("Deck"), N_("Note type"), N_("Preset"), N_("Language"), N_("Background")};
    int rows = app->pick_count < PICK_ROWS ? app->pick_count : PICK_ROWS;
    rows = rows < 1 ? 1 : rows;
    int w = minInt(640, gfxLayoutWidth() - 40), h = 80 + rows * 50 + 24;
    int x = (gfxLayoutWidth() - w) / 2, y = (gfxLayoutHeight() - h) / 2;
    gfxFillRoundRect(x, y, w, h, PANEL_RADIUS, COLOR_SURFACE);
    uiHitAdd(x, y, w, h, HIT_PICK, -1);
    fontDraw(FONT_BOLD, 22, x + 28, y + 24, T(TITLES[app->pick]), COLOR_TEXT);
    int first = app->pick_cursor >= rows ? app->pick_cursor - rows + 1 : 0;
    for (int r = 0; r < rows && first + r < app->pick_count; r++) {
        int i = first + r, ry = y + 76 + r * 50;
        bool on = i == app->pick_cursor;
        if (on)
            uiRowHighlight(x + 12, ry, w - 24, 46);
        gfxSetClip(x + 28, ry, w - 56, 50);
        fontDrawMiddle(on ? FONT_BOLD : FONT_REGULAR, 20, x + 28, ry + 23.0f, app->pick_names[i], COLOR_TEXT);
        gfxResetClip();
        uiHitAdd(x + 12, ry, w - 24, 46, HIT_PICK, i);
    }
    if (app->pick_count > rows) {
        int track = rows * 50, bar = track * rows / app->pick_count;
        int at = y + 76 + (track - bar) * first / (app->pick_count - rows);
        gfxFillRoundRect(x + w - 8, at, 4, bar, 2, COLOR_FAINT);
    }
    uiDrawFooter(T("[A] Choose  [B] Back"));
}
