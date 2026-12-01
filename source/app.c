// SPDX-License-Identifier: AGPL-3.0-or-later
// KaiCards' state: starting, the deck list, the overview, the + menu and the
// way buttons and taps reach each screen. Studying is in app_review.c,
// the editor in app_editor.c, importing in app_import.c, the panels in pages
// in app_panels.c, Browse in app_browse.c.
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "background.h"
#include "buttons.h"
#include "daytime.h"
#include "gfx.h"
#include "keyboard_system.h"
#include "applog.h"
#include "lang.h"
#include "sqlite3.h"
#include "util.h"
#include <strings.h>
#include "languages.h"
#include "sound.h"
#include "theme.h"
#include "ui_hit.h"

#ifndef KAICARDS_IMPORT_FOLDER
#define KAICARDS_IMPORT_FOLDER "sdmc:/kaicards"
#endif
#define DRAG_SCROLL_MIN 6

static int64_t nowSecs(void)
{
    return (int64_t)time(NULL);
}

void appNotice(App *app, int kind, const char *text)
{
    noticePush(&app->notices, (NoticeKind)kind, text, app->now_ns);
}

static void settingsPath(const App *app, char *out, size_t size)
{
    snprintf(out, size, "%s/settings.txt", app->folder);
}

// --- Decks ---

int appDeckRowsShown(void)
{
    int h = gfxLayoutHeight() - DECK_TOP - FOOTER_H - 40;  // 40: today's line under the list.
    return h / DECK_ROW_H;
}

static bool hidden(const App *app, int index)
{
    // A deck is hidden when any deck above it in the tree is collapsed.
    const char *name = app->decks[index].name;
    for (int j = index - 1; j >= 0; j--) {
        size_t n = strlen(app->decks[j].name);
        if (app->decks[j].collapsed && strncasecmp(name, app->decks[j].name, n) == 0 && name[n] == ':' &&
            name[n + 1] == ':')
            return true;
    }
    return false;
}

static void buildLines(App *app)
{
    app->line_count = 0;
    for (int i = 0; i < app->deck_count && app->line_count < (int)(sizeof(app->lines) / sizeof(app->lines[0])); i++) {
        // The Default deck is shown only when it has cards or is the only one, as Anki does.
        if (app->decks[i].id == DEFAULT_DECK_ID && app->deck_count > 1 && app->counts &&
            app->counts[i].new_count + app->counts[i].learn_count + app->counts[i].review_count == 0) {
            sqlite3_stmt *st = colPrepare(&app->col, "SELECT 1 FROM cards WHERE did = 1 LIMIT 1");
            bool has = st && sqlite3_step(st) == SQLITE_ROW;
            sqlite3_finalize(st);
            if (!has)
                continue;
        }
        if (hidden(app, i))
            continue;
        DeckLine *l = &app->lines[app->line_count++];
        l->deck = i;
        l->depth = deckLevels(app->decks[i].name) - 1;
        size_t n = strlen(app->decks[i].name);
        l->has_children = i + 1 < app->deck_count && strncasecmp(app->decks[i + 1].name, app->decks[i].name, n) == 0 &&
                          app->decks[i + 1].name[n] == ':';
    }
    if (app->deck_cursor >= app->line_count)
        app->deck_cursor = app->line_count ? app->line_count - 1 : 0;
}

void appRefreshDecks(App *app)
{
    int64_t chosen = app->line_count && app->deck_cursor < app->line_count && app->decks
                         ? app->decks[app->lines[app->deck_cursor].deck].id
                         : app->current_deck;
    free(app->decks);
    free(app->counts);
    app->decks = NULL;
    app->counts = NULL;
    app->deck_count = 0;
    if (!app->col_open)
        return;
    studyUnburyIfNewDay(&app->col, nowSecs());
    app->deck_count = colDecks(&app->col, &app->decks);
    app->counts = calloc((size_t)(app->deck_count + 1), sizeof(DeckCounts));
    if (app->counts)
        studyDeckCounts(&app->col, app->decks, app->deck_count, nowSecs(), app->counts);
    buildLines(app);
    for (int i = 0; i < app->line_count; i++)
        if (app->decks[app->lines[i].deck].id == chosen)
            app->deck_cursor = i;
    studyToday(&app->col, nowSecs(), &app->studied_cards, &app->studied_seconds);
    app->browse_stale = app->stats_stale = true;
}

static const Deck *cursorDeck(const App *app)
{
    if (app->line_count == 0 || app->deck_cursor >= app->line_count)
        return NULL;
    return &app->decks[app->lines[app->deck_cursor].deck];
}

static void keepDeckCursorShown(App *app)
{
    int rows = appDeckRowsShown();
    int top = app->deck_scroll / DECK_ROW_H;
    if (app->deck_cursor < top)
        app->deck_scroll = app->deck_cursor * DECK_ROW_H;
    else if (app->deck_cursor >= top + rows)
        app->deck_scroll = (app->deck_cursor - rows + 1) * DECK_ROW_H;
}

static void toggleDeck(App *app, int line, int open)  // open: 1 open, 0 close, -1 flip.
{
    if (line < 0 || line >= app->line_count || !app->lines[line].has_children)
        return;
    Deck *d = &app->decks[app->lines[line].deck];
    bool collapsed = open < 0 ? !d->collapsed : !open;
    if (collapsed == d->collapsed)
        return;
    d->collapsed = collapsed;
    colDeckSetCollapsed(&app->col, d->id, collapsed);
    buildLines(app);
}

void appOpenOverview(App *app, int64_t did)
{
    app->current_deck = did;
    app->view = VIEW_OVERVIEW;
    app->panel = PANEL_NONE;
    appRefreshDecks(app);
}

// A deck's counts, from the cached list.
static DeckCounts countsOf(const App *app, int64_t did)
{
    for (int i = 0; i < app->deck_count; i++)
        if (app->decks[i].id == did && app->counts)
            return app->counts[i];
    return (DeckCounts){0};
}

static void newDeck(App *app)
{
    char name[DECK_NAME_MAX];
    if (systemKeyboardInput(T("New deck's name (\"Parent::Child\" for a subdeck)"), "", name, sizeof(name),
                            DECK_NAME_MAX - 1) != SYSTEM_KEYBOARD_OK || !name[0])
        return;
    int64_t id = colDeckEnsure(&app->col, name);
    if (!id) {
        appNotice(app, NOTICE_ERROR, T("The deck couldn't be made."));
        return;
    }
    app->current_deck = id;
    appRefreshDecks(app);
    for (int i = 0; i < app->line_count; i++)
        if (app->decks[app->lines[i].deck].id == id)
            app->deck_cursor = i;
    keepDeckCursorShown(app);
}

static void renameDeck(App *app)
{
    const Deck *d = cursorDeck(app);
    if (!d)
        return;
    char name[DECK_NAME_MAX];
    if (systemKeyboardInput(T("Deck's new name"), d->name, name, sizeof(name), DECK_NAME_MAX - 1) != SYSTEM_KEYBOARD_OK ||
        !name[0] || !strcmp(name, d->name))
        return;
    if (!colDeckRename(&app->col, d->id, name))
        appNotice(app, NOTICE_ERROR, T("That name is taken, or empty."));
    appRefreshDecks(app);
}

static void askDeleteDeck(App *app)
{
    const Deck *d = cursorDeck(app);
    if (!d)
        return;
    DeckCounts c = countsOf(app, d->id);
    (void)c;
    snprintf(app->confirm_text, sizeof(app->confirm_text), T("Delete \"%s\", its subdecks and all their cards?"),
             d->name);
    app->current_deck = d->id;
    app->confirm = CONFIRM_DELETE_DECK;
    app->confirm_cursor = 1;
    app->panel = PANEL_CONFIRM;
}

static void confirmChosen(App *app)
{
    app->panel = PANEL_NONE;
    if (app->confirm_cursor != 0)
        return;
    switch (app->confirm) {
    case CONFIRM_DELETE_DECK:
        if (colDeckDelete(&app->col, app->current_deck))
            appNotice(app, NOTICE_DONE, T("Deck deleted."));
        else
            appNotice(app, NOTICE_ERROR, T("The deck couldn't be deleted."));
        app->current_deck = DEFAULT_DECK_ID;
        app->view = VIEW_HOME;
        appRefreshDecks(app);
        break;
    case CONFIRM_DELETE_NOTE: {
        int64_t nid = app->view == VIEW_REVIEW ? app->card.nid
                      : app->browse_count && app->browse_cursor < app->browse_count ? app->browse[app->browse_cursor].nid
                                                                                     : 0;
        char sql[320];
        snprintf(sql, sizeof(sql),
                 "SAVEPOINT sp_delnote; DELETE FROM cards WHERE nid = %lld; DELETE FROM notes WHERE id = %lld;"
                 " RELEASE sp_delnote;",  // Its reviews stay, as in Anki.
                 (long long)nid, (long long)nid);
        if (nid && colExec(&app->col, sql)) {
            appNotice(app, NOTICE_DONE, T("Note deleted."));
            if (app->studying)  // Its answers can't come back.
                studyForgetNote(&app->session, nid);
        } else if (nid) {
            colExec(&app->col, "ROLLBACK TO sp_delnote; RELEASE sp_delnote;");
            appNotice(app, NOTICE_ERROR, T("The note couldn't be deleted."));
        }
        if (app->view == VIEW_REVIEW) {
            app->has_card = false;
            appRenderCard(app);
        }
        appRefreshDecks(app);
        appBrowseRefresh(app);
        break;
    }
    case CONFIRM_DISCARD_NOTE:
        appCloseEditor(app);
        break;
    }
}

// --- The + menu ---

const Deck *appMenuDeck(const App *app)
{
    if (app->view == VIEW_HOME)
        return app->tab == TAB_DECKS ? cursorDeck(app) : NULL;
    for (int i = 0; i < app->deck_count; i++)
        if (app->decks[i].id == app->current_deck)
            return &app->decks[i];
    return NULL;
}

bool appMenuIsGroup(MenuItem item)
{
    return item == MENU_GROUP_ADD || item == MENU_GROUP_DECK || item == MENU_GROUP_CARD ||
           item == MENU_GROUP_NOTE;
}

static int menuTopRows(const App *app, MenuItem *out)
{
    int n = 0;
    if (app->view == VIEW_REVIEW && app->has_card) {
        out[n++] = MENU_UNDO;
        out[n++] = MENU_GROUP_CARD;
        out[n++] = MENU_GROUP_NOTE;
        out[n++] = MENU_DECK_OPTIONS;
    } else if (app->view == VIEW_OVERVIEW) {
        out[n++] = MENU_ADD;
        out[n++] = MENU_GROUP_DECK;
    } else if (app->view == VIEW_HOME) {
        if (app->tab == TAB_BROWSE && app->browse_count) {
            out[n++] = MENU_SUSPEND;
            out[n++] = MENU_GROUP_NOTE;
        }
        if (appMenuDeck(app))
            out[n++] = MENU_GROUP_DECK;
        out[n++] = MENU_GROUP_ADD;
        out[n++] = MENU_SYNC;
    }
    out[n++] = MENU_SETTINGS;
    out[n++] = MENU_EXIT;
    return n;
}

int appMenuRows(const App *app, MenuItem *out)
{
    int n = 0;
    switch (app->menu_page) {
    case MENU_GROUP_ADD:
        out[n++] = MENU_ADD;
        out[n++] = MENU_NEW_DECK;
        out[n++] = MENU_IMPORT;
        return n;
    case MENU_GROUP_DECK:
        out[n++] = MENU_DECK_OPTIONS;
        out[n++] = MENU_RENAME_DECK;
        out[n++] = MENU_DELETE_DECK;
        return n;
    case MENU_GROUP_CARD:
        out[n++] = MENU_FLAG;
        out[n++] = MENU_BURY;
        out[n++] = MENU_SUSPEND;
        return n;
    case MENU_GROUP_NOTE:
        out[n++] = MENU_EDIT_NOTE;
        out[n++] = MENU_DELETE_NOTE;
        return n;
    default:
        return menuTopRows(app, out);
    }
}

static void openMenu(App *app)
{
    app->panel = PANEL_MENU;
    app->menu_page = MENU_TOP;
    app->menu_cursor = 0;
}

// From a group's page to the first one, on the group's row; from that one, out.
static void menuBack(App *app)
{
    if (app->menu_page == MENU_TOP) {
        app->panel = PANEL_NONE;
        return;
    }
    MenuItem rows[MENU_COUNT], from = app->menu_page;
    app->menu_page = MENU_TOP;
    app->menu_cursor = 0;
    int n = appMenuRows(app, rows);
    for (int i = 0; i < n; i++)
        if (rows[i] == from)
            app->menu_cursor = i;
}

static void flagCard(App *app)
{
    app->card.flags = app->card.flags ? 0 : 1;
    colCardSave(&app->col, &app->card);
    appNotice(app, NOTICE_DONE, app->card.flags ? T("Flagged.") : T("Flag removed."));
}

static void menuChosen(App *app, MenuItem item)
{
    if (appMenuIsGroup(item)) {
        app->menu_page = item;
        app->menu_cursor = 0;
        return;
    }
    app->panel = PANEL_NONE;
    const Deck *d = cursorDeck(app);
    switch (item) {
    case MENU_IMPORT:
        appOpenImport(app);
        break;
    case MENU_SYNC:
        appSyncNow(app);
        break;
    case MENU_ADD:
        appOpenEditor(app, 0);
        break;
    case MENU_NEW_DECK:
        newDeck(app);
        break;
    case MENU_RENAME_DECK:
        if (app->view == VIEW_OVERVIEW)
            for (int i = 0; i < app->line_count; i++)
                if (app->decks[app->lines[i].deck].id == app->current_deck)
                    app->deck_cursor = i;
        renameDeck(app);
        break;
    case MENU_DELETE_DECK:
        if (app->view == VIEW_OVERVIEW)
            for (int i = 0; i < app->line_count; i++)
                if (app->decks[app->lines[i].deck].id == app->current_deck)
                    app->deck_cursor = i;
        askDeleteDeck(app);
        break;
    case MENU_DECK_OPTIONS:
        appOpenOptions(app, app->view == VIEW_HOME && d ? d->id
                            : app->view == VIEW_REVIEW && app->has_card ? app->card.did
                                                                        : app->current_deck);
        break;
    case MENU_UNDO:
        appUndo(app);
        break;
    case MENU_EDIT_NOTE:
        if (app->view == VIEW_REVIEW && app->has_card)
            appOpenEditor(app, app->card.nid);
        else if (app->browse_count && app->browse_cursor < app->browse_count)
            appOpenEditor(app, app->browse[app->browse_cursor].nid);
        break;
    case MENU_FLAG:
        flagCard(app);
        break;
    case MENU_BURY:
        if (studyBury(&app->col, app->card.id)) {
            appNotice(app, NOTICE_DONE, T("Card buried until tomorrow."));
            app->has_card = false;
            appRenderCard(app);
        }
        break;
    case MENU_SUSPEND:
        if (app->view == VIEW_REVIEW) {
            if (studySetSuspended(&app->col, app->card.id, true)) {
                appNotice(app, NOTICE_DONE, T("Card suspended."));
                app->has_card = false;
                appRenderCard(app);
            }
        } else if (app->browse_count) {
            BrowseRow *r = &app->browse[app->browse_cursor];
            studySetSuspended(&app->col, r->cid, r->queue != QUEUE_SUSPENDED);
            appBrowseRefresh(app);
            appRefreshDecks(app);
        }
        break;
    case MENU_DELETE_NOTE:
        snprintf(app->confirm_text, sizeof(app->confirm_text), "%s", T("Delete this note and all its cards?"));
        app->confirm = CONFIRM_DELETE_NOTE;
        app->confirm_cursor = 1;
        app->panel = PANEL_CONFIRM;
        break;
    case MENU_SETTINGS:
        app->panel = PANEL_SETTINGS;
        app->settings_page = 0;
        app->settings_cursor = 0;
        break;
    case MENU_EXIT:
        app->panel = PANEL_EXIT;
        app->menu_cursor = 0;
        break;
    default:
        break;
    }
}

// --- Start and stop ---

static void applyLanguage(App *app)
{
    char lang_folder[APP_FOLDER_MAX + 8];
    snprintf(lang_folder, sizeof(lang_folder), "%s/lang", app->folder);
    languagesFind(lang_folder);
    if (!languageUse(app->prefs.language))
        snprintf(app->prefs.language, sizeof(app->prefs.language), "en");
}

void appInit(App *app, const char *folder)
{
    memset(app, 0, sizeof(*app));
    snprintf(app->folder, sizeof(app->folder), "%s", folder);
    snprintf(app->import_folder, sizeof(app->import_folder), "%s", KAICARDS_IMPORT_FOLDER);
    mkdir(app->import_folder, 0777);
    appLogSetFolder(folder);
    appLog("KaiCards %s starting", KAICARDS_VERSION);
    prefsDefaults(&app->prefs);
    char path[APP_FOLDER_MAX + 32];
    settingsPath(app, path, sizeof(path));
    prefsLoad(&app->prefs, path);
    themeApply(app->prefs.accent);
    applyLanguage(app);
    if (app->prefs.background[0])
        backgroundLoad(app->folder, app->prefs.background, app->prefs.background_blur);
    app->col_open = colOpen(&app->col, folder);
    if (app->col_open) {
        app->col.rollover = app->prefs.rollover;
        colSetMetaInt(&app->col, "rollover", app->prefs.rollover);
    } else {
        appNotice(app, NOTICE_ERROR, T("The collection couldn't be opened. Is the SD card full or locked?"));
    }
    app->current_deck = DEFAULT_DECK_ID;
    snprintf(app->search, sizeof(app->search), "deck:*");
    appRefreshDecks(app);
    app->browse_stale = app->stats_stale = true;
    appSyncLoad(app);
}

void appFree(App *app)
{
    appSyncStop(app);
    appImportStop(app);  // Before the collection closes under its thread.
    appStopStudy(app);
    if (app->view == VIEW_EDITOR)
        appCloseEditor(app);
    char path[APP_FOLDER_MAX + 32];
    settingsPath(app, path, sizeof(path));
    prefsSave(&app->prefs, path);
    free(app->decks);
    free(app->counts);
    free(app->browse);
    app->decks = NULL;
    app->counts = NULL;
    app->browse = NULL;
    if (app->col_open)
        colClose(&app->col);
    app->col_open = false;
    gfxImageChanged(app->image.pixels);
    cardImageFree(&app->image);
}

void appUpdate(App *app, uint64_t now_ns)
{
    app->now_ns = now_ns;
    appImportUpdate(app);
    appSyncUpdate(app);
    if (app->import_running || app->sync_running)
        return;  // The collection is the import's, or the sync's, until it's done.
    appUpdatesTick(app);
    // A list gliding after a flick.
    int step = kineticStep(&app->kinetic, now_ns);
    if (step) {
        if (app->view == VIEW_REVIEW || app->view == VIEW_PREVIEW)
            appScrollCard(app, step);
        else if (app->view == VIEW_HOME && app->tab == TAB_DECKS) {
            int max = app->line_count * DECK_ROW_H - appDeckRowsShown() * DECK_ROW_H;
            app->deck_scroll += step;
            app->deck_scroll = app->deck_scroll > max ? max : app->deck_scroll;
            app->deck_scroll = app->deck_scroll < 0 ? 0 : app->deck_scroll;
        } else if (app->view == VIEW_HOME && app->tab == TAB_BROWSE) {
            int max = app->browse_count * BROWSE_ROW_H - appBrowseRowsShown() * BROWSE_ROW_H;
            app->browse_scroll += step;
            app->browse_scroll = app->browse_scroll > max ? max : app->browse_scroll;
            app->browse_scroll = app->browse_scroll < 0 ? 0 : app->browse_scroll;
        } else if (app->view == VIEW_HOME && app->tab == TAB_STATS) {
            app->stats_scroll = app->stats_scroll + step < 0 ? 0 : app->stats_scroll + step;
        }
    }
    // Done for now, waiting for a learning step: it comes when it's due.
    if (app->view == VIEW_REVIEW && !app->has_card && app->next_learning && nowSecs() >= app->next_learning)
        appRenderCard(app);
    if (app->view == VIEW_HOME && app->tab == TAB_BROWSE && app->browse_stale && app->panel == PANEL_NONE)
        appBrowseRefresh(app);
    if (app->view == VIEW_HOME && app->tab == TAB_STATS && app->stats_stale && app->panel == PANEL_NONE)
        appStatsRefresh(app);
}

// --- Buttons ---

static void moveDeckCursor(App *app, int by)
{
    if (!app->line_count)
        return;
    int c = app->deck_cursor + by;
    app->deck_cursor = c < 0 ? 0 : c >= app->line_count ? app->line_count - 1 : c;
    keepDeckCursorShown(app);
}

static void switchTab(App *app, int by)
{
    app->tab = (HomeTab)((app->tab + by + TAB_COUNT) % TAB_COUNT);
    kineticStop(&app->kinetic);
}

static void decksButtons(App *app, uint64_t pressed)
{
    const Deck *d = cursorDeck(app);
    if (pressed & BUTTONS_UP)
        moveDeckCursor(app, -1);
    else if (pressed & BUTTONS_DOWN)
        moveDeckCursor(app, 1);
    else if (pressed & HidNpadButton_Right)
        toggleDeck(app, app->deck_cursor, 1);
    else if (pressed & HidNpadButton_Left)
        toggleDeck(app, app->deck_cursor, 0);
    else if (pressed & HidNpadButton_StickRDown)
        moveDeckCursor(app, appDeckRowsShown());
    else if (pressed & HidNpadButton_StickRUp)
        moveDeckCursor(app, -appDeckRowsShown());
    else if ((pressed & HidNpadButton_A) && d)
        appOpenOverview(app, d->id);
    else if ((pressed & HidNpadButton_X) && d)
        appOpenOptions(app, d->id);
    else if (pressed & HidNpadButton_Y) {
        if (d)
            app->current_deck = d->id;
        appOpenEditor(app, 0);
    } else if (pressed & HidNpadButton_Minus)
        appOpenImport(app);
}

static void statsButtons(App *app, uint64_t pressed)
{
    if (pressed & BUTTONS_DOWN)
        app->stats_scroll += 60;
    else if (pressed & BUTTONS_UP)
        app->stats_scroll = app->stats_scroll > 60 ? app->stats_scroll - 60 : 0;
    else if (pressed & HidNpadButton_X) {
        app->stats.deck = app->stats.deck ? 0 : app->current_deck;
        app->stats_stale = true;
        statsLoad(&app->col, app->stats.deck, nowSecs(), &app->stats);
        app->stats_stale = false;
    }
}

static void homeButtons(App *app, uint64_t pressed)
{
    if (pressed & HidNpadButton_ZL) {
        switchTab(app, -1);
        return;
    }
    if (pressed & HidNpadButton_ZR) {
        switchTab(app, 1);
        return;
    }
    if (app->tab == TAB_DECKS)
        decksButtons(app, pressed);
    else if (app->tab == TAB_BROWSE)
        appBrowseButtons(app, pressed);
    else
        statsButtons(app, pressed);
}

static void overviewButtons(App *app, uint64_t pressed)
{
    if (pressed & HidNpadButton_A)
        appStartStudy(app);
    else if (pressed & HidNpadButton_B) {
        app->view = VIEW_HOME;
        app->tab = TAB_DECKS;
    } else if (pressed & HidNpadButton_X)
        appOpenOptions(app, app->current_deck);
    else if (pressed & HidNpadButton_Y)
        appOpenEditor(app, 0);
}

static void reviewButtons(App *app, uint64_t pressed)
{
    if (pressed & HidNpadButton_B) {
        appStopStudy(app);
        appOpenOverview(app, app->current_deck);
        return;
    }
    if (pressed & HidNpadButton_Minus) {
        appUndo(app);
        return;
    }
    if (pressed & HidNpadButton_Y) {
        appReplay(app);
        return;
    }
    if (pressed & HidNpadButton_StickRDown)
        appScrollCard(app, 80);
    if (pressed & HidNpadButton_StickRUp)
        appScrollCard(app, -80);
    if (!app->has_card)
        return;
    if (!app->answer_shown) {
        if (pressed & HidNpadButton_A)
            appShowAnswer(app);
        else if (pressed & HidNpadButton_X && app->side.wants_typing) {
            char typed[512];
            if (systemKeyboardInput(T("Type the answer"), app->typed, typed, sizeof(typed), sizeof(typed) - 1) ==
                SYSTEM_KEYBOARD_OK) {
                snprintf(app->typed, sizeof(app->typed), "%s", typed);
                appRenderCard(app);
            }
        } else if (pressed & BUTTONS_DOWN)
            appScrollCard(app, 80);
        else if (pressed & BUTTONS_UP)
            appScrollCard(app, -80);
        return;
    }
    static const uint64_t DIRECT[4] = {HidNpadButton_ZL, HidNpadButton_L, HidNpadButton_R, HidNpadButton_ZR};
    for (int i = 0; i < 4; i++)
        if (pressed & DIRECT[i]) {
            appAnswer(app, i + 1);
            return;
        }
    if (pressed & BUTTONS_LEFT)
        app->answer_cursor = app->answer_cursor > 0 ? app->answer_cursor - 1 : 0;
    else if (pressed & BUTTONS_RIGHT)
        app->answer_cursor = app->answer_cursor < 3 ? app->answer_cursor + 1 : 3;
    else if (pressed & BUTTONS_DOWN)
        appScrollCard(app, 80);
    else if (pressed & BUTTONS_UP)
        appScrollCard(app, -80);
    else if (pressed & HidNpadButton_A)
        appAnswer(app, app->answer_cursor + 1);
}

static void previewButtons(App *app, uint64_t pressed)
{
    if (pressed & HidNpadButton_B) {
        app->view = VIEW_HOME;
        gfxImageChanged(app->image.pixels);
        cardImageFree(&app->image);
        return;
    }
    if (pressed & HidNpadButton_A) {
        app->answer_shown = !app->answer_shown;
        appRenderCard(app);
    } else if (pressed & HidNpadButton_X) {
        appOpenEditor(app, app->card.nid);
    } else if (pressed & (HidNpadButton_Left | HidNpadButton_Right)) {
        int by = (pressed & HidNpadButton_Left) ? -1 : 1;
        int next = app->browse_cursor + by;
        if (next >= 0 && next < app->browse_count) {
            app->browse_cursor = next;
            app->preview_card = app->browse[next].cid;
            app->answer_shown = false;
            appRenderCard(app);
        }
    } else if (pressed & BUTTONS_DOWN)
        appScrollCard(app, 80);
    else if (pressed & BUTTONS_UP)
        appScrollCard(app, -80);
    else if (pressed & HidNpadButton_Y)
        appReplay(app);
}

static void menuButtons(App *app, uint64_t pressed)
{
    MenuItem rows[MENU_COUNT];
    int n = appMenuRows(app, rows);
    if (pressed & BUTTONS_UP)
        app->menu_cursor = app->menu_cursor > 0 ? app->menu_cursor - 1 : n - 1;
    else if (pressed & BUTTONS_DOWN)
        app->menu_cursor = app->menu_cursor + 1 < n ? app->menu_cursor + 1 : 0;
    else if (pressed & HidNpadButton_A)
        menuChosen(app, rows[app->menu_cursor < n ? app->menu_cursor : 0]);
    else if (pressed & HidNpadButton_B)
        menuBack(app);
    else if (pressed & HidNpadButton_Plus) {  // + again: "Exit KaiCards?", as the other Kai apps.
        app->panel = PANEL_EXIT;
        app->menu_cursor = 0;
    }
}

static void exitButtons(App *app, uint64_t pressed)
{
    if (pressed & (BUTTONS_UP | BUTTONS_DOWN))
        app->menu_cursor = !app->menu_cursor;
    else if (pressed & HidNpadButton_Plus || ((pressed & HidNpadButton_A) && app->menu_cursor == 0))
        app->quit = true;
    else if (pressed & (HidNpadButton_A | HidNpadButton_B))
        app->panel = PANEL_NONE;
}

static void confirmButtons(App *app, uint64_t pressed)
{
    if (pressed & (BUTTONS_UP | BUTTONS_DOWN))
        app->confirm_cursor = !app->confirm_cursor;
    else if (pressed & HidNpadButton_A)
        confirmChosen(app);
    else if (pressed & HidNpadButton_B)
        app->panel = PANEL_NONE;
}

static void rowsButtons(App *app, uint64_t pressed, bool options)
{
    PanelRow rows[PANEL_ROWS_MAX];
    int n = options ? appOptionsRows(app, rows) : appSettingsRows(app, rows);
    int *cursor = options ? &app->options_cursor : &app->settings_cursor;
    if (*cursor >= n)
        *cursor = n ? n - 1 : 0;
    if (pressed & BUTTONS_UP)
        *cursor = *cursor > 0 ? *cursor - 1 : n - 1;
    else if (pressed & BUTTONS_DOWN)
        *cursor = *cursor + 1 < n ? *cursor + 1 : 0;
    else if (pressed & (HidNpadButton_Left | HidNpadButton_Right | HidNpadButton_A)) {
        int dir = (pressed & HidNpadButton_Left) ? -1 : (pressed & HidNpadButton_Right) ? 1 : 0;
        if (n && (dir == 0 || rows[*cursor].kind == ROW_STEP)) {
            if (options)
                appOptionsActivate(app, *cursor, dir);
            else
                appSettingsActivate(app, *cursor, dir);
        }
    } else if (pressed & HidNpadButton_B) {
        if (options) {
            appOptionsBack(app);
        } else {
            appSettingsBack(app);
        }
    }
}

static void pickButtons(App *app, uint64_t pressed)
{
    if (pressed & BUTTONS_UP)
        app->pick_cursor = app->pick_cursor > 0 ? app->pick_cursor - 1 : app->pick_count - 1;
    else if (pressed & BUTTONS_DOWN)
        app->pick_cursor = app->pick_cursor + 1 < app->pick_count ? app->pick_cursor + 1 : 0;
    else if (pressed & HidNpadButton_A)
        appPickChoose(app, app->pick_cursor);
    else if (pressed & HidNpadButton_B)
        app->panel = app->pick == PICK_PRESET ? PANEL_OPTIONS
                     : app->pick == PICK_LANGUAGE || app->pick == PICK_BACKGROUND ? PANEL_SETTINGS
                                                                                 : PANEL_NONE;
}

void appHandleButtons(App *app, uint64_t pressed, uint64_t now_ns)
{
    app->now_ns = now_ns;
    if (!pressed)
        return;
    if (pressed & ~BUTTONS_STICKS)
        kineticStop(&app->kinetic);
    switch (app->panel) {
    case PANEL_IMPORTING:
        return;  // It can't be stopped halfway: the collection would be left half-written.
    case PANEL_SYNCING:
        if (pressed & HidNpadButton_B)
            appSyncCancel(app);
        return;
    case PANEL_SYNC_CHOOSE:
        appSyncChooseButtons(app, pressed);
        return;
    case PANEL_MENU:
        menuButtons(app, pressed);
        return;
    case PANEL_EXIT:
        exitButtons(app, pressed);
        return;
    case PANEL_CONFIRM:
        confirmButtons(app, pressed);
        return;
    case PANEL_SETTINGS:
        rowsButtons(app, pressed, false);
        return;
    case PANEL_OPTIONS:
        rowsButtons(app, pressed, true);
        return;
    case PANEL_IMPORT:
        appImportButtons(app, pressed);
        return;
    case PANEL_PICK:
        pickButtons(app, pressed);
        return;
    case PANEL_NONE:
        break;
    }
    if (pressed & HidNpadButton_Plus) {
        openMenu(app);
        return;
    }
    switch (app->view) {
    case VIEW_HOME:
        homeButtons(app, pressed);
        break;
    case VIEW_OVERVIEW:
        overviewButtons(app, pressed);
        break;
    case VIEW_REVIEW:
        reviewButtons(app, pressed);
        break;
    case VIEW_EDITOR:
        appEditorButtons(app, pressed);
        break;
    case VIEW_PREVIEW:
        previewButtons(app, pressed);
        break;
    }
}

// --- Touch ---

static void tapped(App *app, const HitRegion *r)
{
    switch (r->kind) {
    case HIT_NOTICE:
        noticeDismiss(&app->notices, (uint64_t)r->arg, app->now_ns);
        return;
    case HIT_OVERLAY_OUT:
        if (app->panel == PANEL_OPTIONS)
            appOptionsBack(app);
        else if (app->panel != PANEL_IMPORTING && app->panel != PANEL_SYNCING)
            app->panel = app->panel == PANEL_PICK && app->pick == PICK_PRESET ? PANEL_OPTIONS : PANEL_NONE;
        return;
    case HIT_EXIT:
        app->panel = PANEL_EXIT;
        app->menu_cursor = 0;
        return;
    case HIT_MENU_BUTTON:
        openMenu(app);
        return;
    case HIT_MENU_ITEM: {
        MenuItem rows[MENU_COUNT];
        int n = appMenuRows(app, rows);
        if (r->arg >= 0 && r->arg < n)
            menuChosen(app, rows[r->arg]);
        return;
    }
    case HIT_EXIT_ITEM:
        if (r->arg == 0)
            app->quit = true;
        else
            app->panel = PANEL_NONE;
        return;
    case HIT_CONFIRM_ITEM:
        app->confirm_cursor = r->arg;
        confirmChosen(app);
        return;
    case HIT_TAB:
        app->tab = (HomeTab)r->arg;
        return;
    case HIT_DECK:
        app->deck_cursor = r->arg;
        appOpenOverview(app, app->decks[app->lines[r->arg].deck].id);
        return;
    case HIT_DECK_TOGGLE:
        toggleDeck(app, r->arg, -1);
        return;
    case HIT_DECK_GEAR:
        app->deck_cursor = r->arg;
        appOpenOptions(app, app->decks[app->lines[r->arg].deck].id);
        return;
    case HIT_STUDY_NOW:
        appStartStudy(app);
        return;
    case HIT_OPTIONS:
        appOpenOptions(app, app->current_deck);
        return;
    case HIT_ADD:
        appOpenEditor(app, 0);
        return;
    case HIT_IMPORT:
        appOpenImport(app);
        return;
    case HIT_BACK:
        if (app->view == VIEW_REVIEW) {
            appStopStudy(app);
            appOpenOverview(app, app->current_deck);
        } else if (app->view == VIEW_EDITOR) {
            appEditorButtons(app, HidNpadButton_B);
        } else if (app->view == VIEW_PREVIEW) {
            previewButtons(app, HidNpadButton_B);
        } else {
            app->view = VIEW_HOME;
        }
        return;
    case HIT_SHOW_ANSWER:
        appShowAnswer(app);
        return;
    case HIT_CARD:
        if (app->view == VIEW_REVIEW && !app->answer_shown)
            appShowAnswer(app);
        else if (app->view == VIEW_PREVIEW)
            previewButtons(app, HidNpadButton_A);
        return;
    case HIT_FLIP:
        previewButtons(app, HidNpadButton_A);
        return;
    case HIT_ANSWER:
        appAnswer(app, r->arg + 1);
        return;
    case HIT_REPLAY:
        appReplay(app);
        return;
    case HIT_UNDO:
        appUndo(app);
        return;
    case HIT_ROW:
    case HIT_ROW_STEP: {
        bool options = app->panel == PANEL_OPTIONS;
        if (r->arg < 0)
            return;
        int row = r->kind == HIT_ROW ? r->arg : r->arg / 2;
        int dir = r->kind == HIT_ROW ? 0 : (r->arg % 2 ? 1 : -1);
        if (options) {
            app->options_cursor = row;
            appOptionsActivate(app, row, dir);
        } else {
            app->settings_cursor = row;
            appSettingsActivate(app, row, dir);
        }
        return;
    }
    case HIT_PANEL_BACK:
        if (app->panel == PANEL_MENU)
            menuBack(app);
        else
            rowsButtons(app, HidNpadButton_B, app->panel == PANEL_OPTIONS);
        return;
    case HIT_SYNC_CANCEL:
        appSyncCancel(app);
        return;
    case HIT_SYNC_CHOICE:
        appSyncChoose(app, r->arg);
        return;
    case HIT_IMPORT_FILE:
        app->import_cursor = r->arg;
        appStartImport(app, r->arg);
        return;
    case HIT_PICK:
        if (r->arg >= 0)
            appPickChoose(app, r->arg);
        return;
    case HIT_EDIT_ROW:
    case HIT_EDIT_SAVE:
        appEditorTap(app, r->kind, r->arg);
        return;
    case HIT_SEARCH:
        appBrowseButtons(app, HidNpadButton_Y);
        return;
    case HIT_BROWSE_ROW:
        if (app->browse_cursor == r->arg)
            appBrowseButtons(app, HidNpadButton_A);
        app->browse_cursor = r->arg;
        return;
    case HIT_STATS_SCOPE:
        statsButtons(app, HidNpadButton_X);
        return;
    case HIT_LIST:
        return;
    }
}

static bool draggable(const App *app, const HitRegion *start)
{
    if (!start || app->panel != PANEL_NONE)
        return false;
    return start->kind == HIT_CARD || start->kind == HIT_LIST || start->kind == HIT_DECK ||
           start->kind == HIT_DECK_GEAR || start->kind == HIT_DECK_TOGGLE || start->kind == HIT_BROWSE_ROW;
}

static void dragBy(App *app, int dy)
{
    if (app->view == VIEW_REVIEW || app->view == VIEW_PREVIEW) {
        appScrollCard(app, -dy);
    } else if (app->tab == TAB_DECKS) {
        int max = app->line_count * DECK_ROW_H - appDeckRowsShown() * DECK_ROW_H;
        app->deck_scroll -= dy;
        app->deck_scroll = app->deck_scroll > max ? max : app->deck_scroll;
        app->deck_scroll = app->deck_scroll < 0 ? 0 : app->deck_scroll;
    } else if (app->tab == TAB_BROWSE) {
        int max = app->browse_count * BROWSE_ROW_H - appBrowseRowsShown() * BROWSE_ROW_H;
        app->browse_scroll -= dy;
        app->browse_scroll = app->browse_scroll > max ? max : app->browse_scroll;
        app->browse_scroll = app->browse_scroll < 0 ? 0 : app->browse_scroll;
    } else {
        app->stats_scroll = app->stats_scroll - dy < 0 ? 0 : app->stats_scroll - dy;
    }
}

void appHandleTouch(App *app, bool touching, int x, int y, uint64_t now_ns)
{
    app->now_ns = now_ns;
    TouchEvent e = touchUpdate(&app->touch, touching, x, y, now_ns);
    switch (e.type) {
    case TOUCH_PRESS:
        kineticStop(&app->kinetic);
        break;
    case TOUCH_TAP: {
        const HitRegion *r = uiHitFind(e.x, e.y);
        if (r)
            tapped(app, r);
        break;
    }
    case TOUCH_DRAG: {
        const HitRegion *start = uiHitFind(e.start_x, e.start_y);
        if (app->view == VIEW_HOME && app->panel == PANEL_NONE && !start)
            break;
        if (draggable(app, start) || (app->view == VIEW_HOME && app->tab == TAB_STATS && app->panel == PANEL_NONE)) {
            dragBy(app, e.dy);
            kineticDrag(&app->kinetic, -e.dy, now_ns);
        }
        break;
    }
    case TOUCH_DRAG_END:
        kineticRelease(&app->kinetic, now_ns);
        break;
    default:
        break;
    }
    (void)DRAG_SCROLL_MIN;
}

void appFormatTime(const App *app, int64_t unix_secs, char *out, int size)
{
    time_t t = (time_t)unix_secs;
    struct tm local;
    if (!localtime_r(&t, &local)) {
        snprintf(out, (size_t)size, "?");
        return;
    }
    utilFormatClock(out, (size_t)size, local.tm_hour, local.tm_min, app->prefs.clock_24h);
}
