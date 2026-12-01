// SPDX-License-Identifier: AGPL-3.0-or-later
// KaiCards' main screens: the header with its tabs, the deck list (as
// Anki's: a tree with New, Learn and Due columns), a deck's overview, and the
// small panels (+ menu, exit, confirm, import). The reviewer, the editor,
// Browse, Stats and the panels in pages have files of their own.
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "background.h"
#include "font.h"
#include "gfx.h"
#include "lang.h"
#include "ui_buttons.h"
#include "ui_common.h"
#include "ui_hit.h"
#include "ui_notice.h"
#include "util.h"

#define PANEL_RADIUS 22
#define MENU_W 520
#define MENU_ROW_H 54
#define TAB_GAP 28
#define TAB_GAP_MIN 14
#define TAB_TEXT_MIDDLE 28.5f
#define HINT_GAP 14
#define HEADER_GAP 16
#define COL_W 120       // Each count column of the deck list.
#define GEAR_W 52
#define INDENT 28

static const char *const TAB_NAMES[TAB_COUNT] = {N_("Decks"), N_("Browse"), N_("Stats")};

static int minInt(int a, int b)
{
    return a < b ? a : b;
}

static void drawTabs(App *app, int left, int right)
{
    int widths[TAB_COUNT], names = 0;
    for (int i = 0; i < TAB_COUNT; i++) {
        widths[i] = fontTextWidth((int)app->tab == i ? FONT_BOLD : FONT_REGULAR, 20, T(TAB_NAMES[i]));
        names += widths[i];
    }
    int first = left + HEADER_GAP + HINT_GAP + uiButtonWidth("ZL");
    int room = right - HEADER_GAP - HINT_GAP - uiButtonWidth("ZR") - first;
    int gap = TAB_GAP;
    if (names + gap * (TAB_COUNT - 1) > room)
        gap = (room - names) / (TAB_COUNT - 1);
    gap = gap < TAB_GAP_MIN ? TAB_GAP_MIN : gap;
    int total = names + gap * (TAB_COUNT - 1);
    int x = (gfxLayoutWidth() - total) / 2;
    int last = first + room - total;
    x = x > last ? last : x;
    x = x < first ? first : x;
    uiDrawButton(x - HINT_GAP - uiButtonWidth("ZL"), TAB_TEXT_MIDDLE, "ZL", COLOR_SURFACE_HI, COLOR_DIM);
    for (int i = 0; i < TAB_COUNT; i++) {
        bool active = (int)app->tab == i;
        fontDraw(active ? FONT_BOLD : FONT_REGULAR, 20, x, 18, T(TAB_NAMES[i]), active ? COLOR_TEXT : COLOR_DIM);
        uiHitAdd(x - gap / 2, 4, widths[i] + gap, HEADER_H - 8, HIT_TAB, i);
        if (active)
            gfxFillRoundRect(x, 48, widths[i], 3, 1, COLOR_ACCENT);
        x += widths[i] + gap;
    }
    uiDrawButton(x - gap + HINT_GAP, TAB_TEXT_MIDDLE, "ZR", COLOR_SURFACE_HI, COLOR_DIM);
}

void uiDrawTopBar(App *app, bool tabs)
{
    int title_end = uiDrawHeader("KaiCards");
    int status_x = uiDrawStatus(&app->sys, app->prefs.clock_24h, gfxLayoutWidth() - MARGIN, 18, COLOR_TEXT, COLOR_DIM);
    if (tabs)
        drawTabs(app, title_end, status_x);
}

int uiDrawCount(int x, float cy, int count, Color color, bool bold)
{
    char text[16];
    snprintf(text, sizeof(text), "%d", count);
    int w = fontTextWidth(bold ? FONT_BOLD : FONT_REGULAR, 20, text);
    fontDrawMiddle(bold ? FONT_BOLD : FONT_REGULAR, 20, x - w, cy, text, count ? color : COLOR_FAINT);
    return w;
}

void uiDrawPillButton(int x, int y, int w, int h, const char *key, const char *label, Color bg, Color fg, bool on)
{
    gfxFillRoundRect(x, y, w, h, h / 2, bg);
    if (on)
        gfxFillRoundRect(x - 3, y - 3, w + 6, 3, 1, COLOR_ACCENT);
    int lw = fontTextWidth(FONT_BOLD, 20, label);
    int bw = key ? uiButtonWidth(key) + 10 : 0;
    int start = x + (w - lw - bw) / 2;
    if (key)
        uiDrawButton(start, y + h / 2.0f, key, COLOR_SURFACE_HI, COLOR_TEXT);
    fontDrawMiddle(FONT_BOLD, 20, start + bw, y + h / 2.0f, label, fg);
}

// --- The deck list ---

static void drawEmptyDecks(App *app)
{
    int w = gfxLayoutWidth();
    fontDrawCentered(FONT_BOLD, 26, w / 2.0f, 250.0f, T("No cards yet."), COLOR_TEXT);
    char line[256];
    snprintf(line, sizeof(line), T("Copy Anki decks (.apkg, .colpkg) to %s: KaiDrop does it from your PC."),
             app->import_folder);
    fontDrawCentered(FONT_REGULAR, 19, w / 2.0f, 296.0f, line, COLOR_DIM);
    fontDrawCentered(FONT_REGULAR, 19, w / 2.0f, 330.0f, T("Then import them, or add notes of your own."), COLOR_DIM);
    int bw = 260, y = 380;
    uiDrawPillButton(w / 2 - bw - 12, y, bw, 52, "-", T("Import a deck"), COLOR_SURFACE_HI, COLOR_TEXT, false);
    uiHitAdd(w / 2 - bw - 12, y, bw, 52, HIT_IMPORT, 0);
    uiDrawPillButton(w / 2 + 12, y, bw, 52, "Y", T("Add a note"), COLOR_SURFACE_HI, COLOR_TEXT, false);
    uiHitAdd(w / 2 + 12, y, bw, 52, HIT_ADD, 0);
}

static void drawDeckLine(App *app, int line, int y, int w)
{
    const DeckLine *l = &app->lines[line];
    const Deck *d = &app->decks[l->deck];
    DeckCounts c = app->counts ? app->counts[l->deck] : (DeckCounts){0};
    bool on = line == app->deck_cursor && app->panel == PANEL_NONE;
    int x = MARGIN - 12, rw = w - 2 * (MARGIN - 12), h = DECK_ROW_H - 4;
    if (on)
        uiRowHighlight(x, y, rw, h);
    float mid = y + h / 2.0f;
    int name_x = MARGIN + 8 + l->depth * INDENT;
    if (l->has_children) {  // + or - to show or hide its subdecks.
        Color tc = on ? COLOR_TEXT : COLOR_DIM;
        if (d->collapsed)
            gfxFillTriangleRight(name_x, (int)mid - 7, 10, 14, tc);
        else
            gfxTriangle(name_x - 1, mid - 5, name_x + 13, mid - 5, name_x + 6, mid + 5, tc);
    }
    name_x += 24;
    int cols_x = w - MARGIN - GEAR_W - 3 * COL_W;
    gfxSetClip(name_x, y, cols_x - name_x - 12, h);
    fontDrawMiddle(on ? FONT_BOLD : FONT_REGULAR, 21, name_x, mid, deckLeaf(d->name), COLOR_TEXT);
    gfxResetClip();
    uiHitAdd(x, y, cols_x - x, h, HIT_DECK, line);
    if (l->has_children)  // Over the row's own target: the triangle opens or closes.
        uiHitAdd(MARGIN + 8 + l->depth * INDENT - 14, y, 40, h, HIT_DECK_TOGGLE, line);
    uiDrawCount(cols_x + COL_W - 16, mid, c.new_count, COLOR_NEW, on);
    uiDrawCount(cols_x + 2 * COL_W - 16, mid, c.learn_count, COLOR_LEARN, on);
    uiDrawCount(cols_x + 3 * COL_W - 16, mid, c.review_count, COLOR_REVIEW, on);
    uiHitAdd(cols_x, y, 3 * COL_W, h, HIT_DECK, line);
    // Its options: a small gear.
    float gx = (float)(w - MARGIN - GEAR_W / 2), r = 9.0f;
    Color gc = on ? COLOR_TEXT : COLOR_FAINT;
    for (int i = 0; i < 6; i++) {
        float a = (float)i * (float)M_PI / 3.0f;
        gfxLine(gx + cosf(a) * (r - 1), mid + sinf(a) * (r - 1), gx + cosf(a) * (r + 4), mid + sinf(a) * (r + 4), 4.0f, gc);
    }
    gfxFillCircle((int)gx, (int)mid, (int)r, gc);
    gfxFillCircle((int)gx, (int)mid, 4, on ? COLOR_SURFACE_HI : COLOR_BG);
    uiHitAdd(w - MARGIN - GEAR_W, y, GEAR_W, h, HIT_DECK_GEAR, line);
}

static void drawDecks(App *app)
{
    int w = gfxLayoutWidth();
    if (app->line_count == 0 || (app->line_count == 1 && app->counts && app->deck_count == 1 &&
                                 app->counts[0].new_count + app->counts[0].review_count + app->counts[0].learn_count == 0 &&
                                 app->studied_cards == 0)) {
        drawEmptyDecks(app);
        uiDrawFooter(T("[-] Import  [Y] Add  [ZL][ZR] Tabs  [+] Menu"));
        return;
    }
    int cols_x = w - MARGIN - GEAR_W - 3 * COL_W;
    fontDraw(FONT_BOLD, 18, MARGIN + 8, 104, T("Deck"), COLOR_DIM);
    static const char *const COLS[3] = {N_("New"), N_("Learn"), N_("Due")};
    static const Color COLORS[3] = {COLOR_NEW, COLOR_LEARN, COLOR_REVIEW};
    for (int i = 0; i < 3; i++) {
        const char *t = T(COLS[i]);
        int tw = fontTextWidth(FONT_BOLD, 18, t);
        fontDraw(FONT_BOLD, 18, cols_x + (i + 1) * COL_W - 16 - tw, 104, t, COLORS[i]);
    }
    gfxFillRect(MARGIN, 136, w - 2 * MARGIN, 1, COLOR_SURFACE_HI);
    int rows = appDeckRowsShown(), view_h = rows * DECK_ROW_H;
    gfxSetClip(0, DECK_TOP - 4, w, view_h + 4);
    uiHitClip(DECK_TOP - 4, DECK_TOP + view_h);
    uiHitAdd(0, DECK_TOP - 4, w, view_h + 4, HIT_LIST, 0);
    for (int i = 0; i < app->line_count; i++) {
        int y = DECK_TOP + i * DECK_ROW_H - app->deck_scroll;
        if (y + DECK_ROW_H < DECK_TOP - 4 || y > DECK_TOP + view_h)
            continue;
        drawDeckLine(app, i, y, w);
    }
    uiHitClip(0, gfxLayoutHeight());
    gfxResetClip();
    if (app->line_count > rows) {  // Where the rows shown are in the list.
        int track = view_h, bar = track * rows / app->line_count;
        int max = app->line_count * DECK_ROW_H - view_h;
        int at = DECK_TOP + (track - bar) * (max ? app->deck_scroll : 0) / (max ? max : 1);
        gfxFillRoundRect(w - 10, at, 4, bar, 2, COLOR_FAINT);
    }
    char today[160];
    int minutes = (app->studied_seconds + 30) / 60;
    snprintf(today, sizeof(today),
             app->studied_cards == 1 ? T("Studied 1 card in %d minutes today.") : T("Studied %d cards in %d minutes today."),
             app->studied_cards == 1 ? minutes : app->studied_cards, minutes);
    fontDrawCentered(FONT_REGULAR, 17, w / 2.0f, (float)(DECK_TOP + view_h + 20), today, COLOR_DIM);
    uiDrawFooter(T("[A] Open  [X] Options  [Y] Add  [-] Import  [ZL][ZR] Tabs  [+] Menu"));
}

static void drawHome(App *app)
{
    uiDrawTopBar(app, true);
    if (app->tab == TAB_DECKS)
        drawDecks(app);
    else if (app->tab == TAB_BROWSE)
        uiDrawBrowse(app);
    else
        uiDrawStats(app);
}

// --- A deck's overview ---

static void drawOverview(App *app)
{
    int w = gfxLayoutWidth();
    uiDrawTopBar(app, false);
    const Deck *deck = NULL;
    DeckCounts c = {0};
    for (int i = 0; i < app->deck_count; i++)
        if (app->decks[i].id == app->current_deck) {
            deck = &app->decks[i];
            c = app->counts ? app->counts[i] : c;
        }
    // Back, then the deck's name with its parents dimmed.
    gfxFillTriangleLeft(MARGIN + 2, 88, 12, 18, COLOR_DIM);
    uiHitAdd(0, 72, MARGIN + 40, 48, HIT_BACK, 0);
    if (deck) {
        const char *leaf = deckLeaf(deck->name);
        if (leaf != deck->name) {
            char parents[DECK_NAME_MAX];
            snprintf(parents, sizeof(parents), "%.*s", (int)(leaf - deck->name - 2), deck->name);
            fontDrawClipped(FONT_REGULAR, 18, MARGIN + 30, 84, w - 2 * MARGIN - 30, parents, COLOR_DIM);
        }
        fontDrawCentered(FONT_BOLD, 38, w / 2.0f, 190.0f, leaf, COLOR_TEXT);
    }
    // The three counts, as Anki's overview.
    static const char *const LABELS[3] = {N_("New"), N_("Learning"), N_("To review")};
    const int values[3] = {c.new_count, c.learn_count, c.review_count};
    static const Color COLORS[3] = {COLOR_NEW, COLOR_LEARN, COLOR_REVIEW};
    int col_w = 190, x0 = w / 2 - col_w * 3 / 2;
    for (int i = 0; i < 3; i++) {
        float cx = (float)(x0 + i * col_w + col_w / 2);
        char v[16];
        snprintf(v, sizeof(v), "%d", values[i]);
        fontDrawCentered(FONT_BOLD, 44, cx, 284.0f, v, values[i] ? COLORS[i] : COLOR_FAINT);
        fontDrawCentered(FONT_REGULAR, 18, cx, 330.0f, T(LABELS[i]), COLOR_DIM);
    }
    int total = c.new_count + c.learn_count + c.review_count;
    int bw = 320, bh = 64, bx = (w - bw) / 2, by = 392;
    if (total) {
        uiDrawPillButton(bx, by, bw, bh, "A", T("Study now"), COLOR_ACCENT, COLOR_BG, false);
        uiHitAdd(bx, by, bw, bh, HIT_STUDY_NOW, 0);
    } else {
        fontDrawCentered(FONT_BOLD, 24, w / 2.0f, 410.0f, T("Congratulations! You have finished this deck for now."),
                         COLOR_TEXT);
        fontDrawCentered(FONT_REGULAR, 18, w / 2.0f, 448.0f, T("New cards and reviews come back tomorrow."), COLOR_DIM);
    }
    int sw = 220, sy = 490;
    uiDrawPillButton(w / 2 - sw - 10, sy, sw, 48, "X", T("Options"), COLOR_SURFACE_HI, COLOR_TEXT, false);
    uiHitAdd(w / 2 - sw - 10, sy, sw, 48, HIT_OPTIONS, 0);
    uiDrawPillButton(w / 2 + 10, sy, sw, 48, "Y", T("Add"), COLOR_SURFACE_HI, COLOR_TEXT, false);
    uiHitAdd(w / 2 + 10, sy, sw, 48, HIT_ADD, 0);
    uiDrawFooter(total ? T("[A] Study now  [X] Options  [Y] Add  [B] Back  [+] Menu")
                       : T("[X] Options  [Y] Add  [B] Back  [+] Menu"));
}

// --- Small panels ---

static const char *menuLabel(const App *app, MenuItem item)
{
    switch (item) {
    case MENU_IMPORT:
        return T("Import a deck");
    case MENU_SYNC:
        return T("Sync");
    case MENU_ADD:
        return T("Add a note");
    case MENU_NEW_DECK:
        return T("Create a deck");
    case MENU_RENAME_DECK:
        return T("Rename the deck");
    case MENU_DELETE_DECK:
        return T("Delete the deck");
    case MENU_DECK_OPTIONS:
        return T("Deck options");
    case MENU_UNDO:
        return T("Undo the last answer");
    case MENU_EDIT_NOTE:
        return T("Edit the note");
    case MENU_BURY:
        return T("Bury the card until tomorrow");
    case MENU_SUSPEND:
        if (app->view == VIEW_HOME && app->browse_count && app->browse[app->browse_cursor].queue == QUEUE_SUSPENDED)
            return T("Unsuspend the card");
        return T("Suspend the card");
    case MENU_FLAG:
        return app->card.flags ? T("Remove the flag") : T("Flag the card");
    case MENU_DELETE_NOTE:
        return T("Delete the note");
    case MENU_SETTINGS:
        return T("Settings");
    case MENU_EXIT:
        return T("Exit KaiCards");
    case MENU_GROUP_ADD:
        return T("Add");
    case MENU_GROUP_DECK:
        return T("Deck");
    case MENU_GROUP_CARD:
        return T("Card");
    case MENU_GROUP_NOTE:
        return T("Note");
    default:
        return "";
    }
}

static void panelBox(int w, int h, int *x, int *y)
{
    *x = (gfxLayoutWidth() - w) / 2;
    *y = (gfxLayoutHeight() - h) / 2;
    gfxFillRoundRect(*x, *y, w, h, PANEL_RADIUS, COLOR_SURFACE);
}

// The menu's name and version, or its page's name under a Back pill.
static void drawMenuHead(const App *app, int x, int y, int w)
{
    if (app->menu_page == MENU_TOP) {
        int name_w = fontDraw(FONT_BOLD, 22, x + 28, y + 24, "KaiCards", COLOR_ACCENT);
        fontDraw(FONT_REGULAR, 15, x + 28 + name_w + 12, y + 31, KAICARDS_VERSION, COLOR_FAINT);
        return;
    }
    int tx = x + 28 + uiDrawPanelBack(x, y);
    const Deck *d = app->menu_page == MENU_GROUP_DECK ? appMenuDeck(app) : NULL;
    char title[DECK_NAME_MAX + 64];
    if (d)
        snprintf(title, sizeof(title), "%s: %s", T("Deck"), deckLeaf(d->name));
    else
        snprintf(title, sizeof(title), "%s", menuLabel(app, app->menu_page));
    gfxSetClip(tx, y, x + w - 28 - tx, 80);
    fontDrawMiddle(FONT_BOLD, 22, tx, y + 40.0f, title, COLOR_TEXT);
    gfxResetClip();
}

static void drawMenu(App *app)
{
    uiDim();
    MenuItem rows[MENU_COUNT];
    int n = appMenuRows(app, rows), x, y;
    int top = app->menu_page == MENU_TOP ? 70 : 78;
    int w = minInt(MENU_W, gfxLayoutWidth() - 40), h = top + n * MENU_ROW_H + 20;
    panelBox(w, h, &x, &y);
    uiHitAdd(x, y, w, h, HIT_MENU_ITEM, -1);
    drawMenuHead(app, x, y, w);
    for (int i = 0; i < n; i++) {
        int ry = y + top + i * MENU_ROW_H;
        bool on = i == app->menu_cursor;
        if (on)
            uiRowHighlight(x + 12, ry, w - 24, MENU_ROW_H - 6);
        if (rows[i] == MENU_SETTINGS && i > 0)  // A thin line before the app's own rows.
            gfxFillRect(x + 28, ry - 4, w - 56, 1, COLOR_SURFACE_HI);
        fontDrawMiddle(on ? FONT_BOLD : FONT_REGULAR, 21, x + 28, ry + (MENU_ROW_H - 6) / 2.0f, menuLabel(app, rows[i]),
                       COLOR_TEXT);
        if (appMenuIsGroup(rows[i]))
            gfxFillTriangleRight(x + w - 38, ry + MENU_ROW_H / 2 - 11, 10, 16, on ? COLOR_TEXT : COLOR_DIM);
        uiHitAdd(x + 12, ry, w - 24, MENU_ROW_H - 6, HIT_MENU_ITEM, i);
    }
    uiDrawFooter(app->menu_page == MENU_TOP ? T("[A] Choose  [B] Close  [+] Exit") : T("[A] Choose  [B] Back"));
}

static void drawTwoChoices(int cursor, const char *title, const char *first, const char *second, HitKind kind)
{
    uiDim();
    int w = minInt(MENU_W + 120, gfxLayoutWidth() - 40);
    char lines[3][160];
    int nl = uiWrapLines(FONT_BOLD, 22, title, w - 56, lines, 3);
    int h = 40 + nl * 32 + 2 * MENU_ROW_H + 30, x, y;
    panelBox(w, h, &x, &y);
    uiHitAdd(x, y, w, h, HIT_MENU_ITEM, -1);
    for (int i = 0; i < nl; i++)
        fontDraw(FONT_BOLD, 22, x + 28, y + 22 + i * 32, lines[i], COLOR_TEXT);
    const char *answers[2] = {first, second};
    for (int i = 0; i < 2; i++) {
        int ry = y + 40 + nl * 32 + i * MENU_ROW_H;
        bool on = i == cursor;
        if (on)
            uiRowHighlight(x + 12, ry, w - 24, MENU_ROW_H - 4);
        fontDrawMiddle(on ? FONT_BOLD : FONT_REGULAR, 21, x + 28, ry + (MENU_ROW_H - 4) / 2.0f, answers[i], COLOR_TEXT);
        uiHitAdd(x + 12, ry, w - 24, MENU_ROW_H - 4, kind, i);
    }
}

static void drawImport(App *app)
{
    uiDim();
    int w = minInt(760, gfxLayoutWidth() - 40), rows = app->import_count ? minInt(app->import_count, 8) : 2;
    int h = 84 + rows * MENU_ROW_H + 70, x, y;
    panelBox(w, h, &x, &y);
    uiHitAdd(x, y, w, h, HIT_MENU_ITEM, -1);
    fontDraw(FONT_BOLD, 22, x + 28, y + 24, T("Import a deck"), COLOR_TEXT);
    fontDrawClipped(FONT_REGULAR, 16, x + 28, y + 56, w - 56, app->import_folder, COLOR_DIM);
    if (!app->import_count) {
        char lines[3][160];
        int nl = uiWrapLines(FONT_REGULAR, 18,
                             T("No decks here. Copy .apkg or .colpkg files from Anki (File > Export) to this folder."),
                             w - 56, lines, 3);
        for (int i = 0; i < nl; i++)
            fontDraw(FONT_REGULAR, 18, x + 28, y + 100 + i * 26, lines[i], COLOR_TEXT);
        uiDrawFooter(T("[Y] Look again  [B] Close"));
        return;
    }
    int first = app->import_cursor >= rows ? app->import_cursor - rows + 1 : 0;
    for (int r = 0; r < rows && first + r < app->import_count; r++) {
        int i = first + r, ry = y + 88 + r * MENU_ROW_H;
        const ImportFile *f = &app->import_files[i];
        bool on = i == app->import_cursor;
        if (on)
            uiRowHighlight(x + 12, ry, w - 24, MENU_ROW_H - 6);
        float mid = ry + (MENU_ROW_H - 6) / 2.0f;
        char size[32];
        snprintf(size, sizeof(size), f->size >= 1024 * 1024 ? "%.1f MB" : "%.0f KB",
                 f->size >= 1024 * 1024 ? (double)f->size / (1024.0 * 1024.0) : (double)f->size / 1024.0);
        int sw = fontTextWidth(FONT_REGULAR, 16, size);
        fontDrawMiddle(FONT_REGULAR, 16, x + w - 32 - sw, mid, size, COLOR_DIM);
        int right = x + w - 44 - sw;
        if (f->imported) {
            const char *done = T("imported");
            int dw = fontTextWidth(FONT_REGULAR, 16, done);
            fontDrawMiddle(FONT_REGULAR, 16, right - dw, mid, done, COLOR_REVIEW);
            right -= dw + 16;
        }
        gfxSetClip(x + 28, ry, right - x - 28, MENU_ROW_H);
        fontDrawMiddle(on ? FONT_BOLD : FONT_REGULAR, 20, x + 28, mid, f->name, f->imported ? COLOR_DIM : COLOR_TEXT);
        gfxResetClip();
        uiHitAdd(x + 12, ry, w - 24, MENU_ROW_H - 6, HIT_IMPORT_FILE, i);
    }
    uiDrawFooter(T("[A] Import  [Y] Look again  [B] Close"));
}

static void drawImporting(App *app, uint64_t now_ns)
{
    uiDim();
    int w = minInt(640, gfxLayoutWidth() - 40), h = 190, x, y;
    panelBox(w, h, &x, &y);
    fontDraw(FONT_BOLD, 22, x + 28, y + 24, T("Importing..."), COLOR_TEXT);
    fontDrawClipped(FONT_REGULAR, 18, x + 28, y + 64, w - 56, app->import_name, COLOR_DIM);
    int bx = x + 28, by = y + 112, bw = w - 56;
    gfxFillRoundRect(bx, by, bw, 12, 6, COLOR_SURFACE_HI);
    float p = app->import_progress;
    p = p < 0 ? 0 : p > 1 ? 1 : p;
    if (p > 0)
        gfxFillRoundRect(bx, by, (int)(bw * p) > 12 ? (int)(bw * p) : 12, 12, 6, COLOR_ACCENT);
    uiDrawSpinner(x + w - 44.0f, y + 40.0f, 12.0f, now_ns, COLOR_ACCENT);
    fontDraw(FONT_REGULAR, 16, x + 28, y + 140, T("Keep the SD card in until it's done."), COLOR_FAINT);
}

void uiDraw(App *app, uint64_t now_ns)
{
    uiHitReset();
    const uint32_t *background = backgroundPixels();
    if (background && app->view == VIEW_HOME)
        gfxCopyFrame(background);
    else
        gfxClear(COLOR_BG);
    switch (app->view) {
    case VIEW_HOME:
        drawHome(app);
        break;
    case VIEW_OVERVIEW:
        drawOverview(app);
        break;
    case VIEW_REVIEW:
        uiDrawReview(app, now_ns);
        break;
    case VIEW_EDITOR:
        uiDrawEditor(app);
        break;
    case VIEW_PREVIEW:
        uiDrawPreview(app);
        break;
    }
    switch (app->panel) {
    case PANEL_MENU:
        drawMenu(app);
        break;
    case PANEL_EXIT:
        drawTwoChoices(app->menu_cursor, T("Exit KaiCards?"), T("Exit"), T("Cancel"), HIT_EXIT_ITEM);
        uiDrawFooter(T("[A] Choose  [B] Cancel  [+] Exit"));
        break;
    case PANEL_CONFIRM:
        drawTwoChoices(app->confirm_cursor, app->confirm_text,
                       app->confirm == CONFIRM_DISCARD_NOTE ? T("Leave") : T("Delete"), T("Cancel"), HIT_CONFIRM_ITEM);
        uiDrawFooter(T("[A] Choose  [B] Cancel"));
        break;
    case PANEL_SETTINGS:
        uiDrawRowsPanel(app, false);
        break;
    case PANEL_OPTIONS:
        uiDrawRowsPanel(app, true);
        break;
    case PANEL_IMPORT:
        drawImport(app);
        break;
    case PANEL_IMPORTING:
        drawImporting(app, now_ns);
        break;
    case PANEL_PICK:
        uiDrawPick(app);
        break;
    case PANEL_SYNCING:
        uiDrawSyncing(app, now_ns);
        break;
    case PANEL_SYNC_CHOOSE:
        uiDrawSyncChoose(app);
        break;
    case PANEL_NONE:
        break;
    }
    NoticeView views[NOTICE_STACK + 1];
    int count = noticeVisible(&app->notices, now_ns, views);
    uiDrawNotices(views, count);
}
