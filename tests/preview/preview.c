// Renders KaiCards' screens on the PC with the made-up decks of
// ../make_fixtures.py (imported through the real importer), driven by the
// same button and touch code as on the console, and checks that every touch
// target can be reached (none hidden under another). Problems make it fail.
//   run from tests/preview/build: ./preview <out folder>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "buttons.h"
#include "cardview.h"
#include "font.h"
#include "font_bold_ttf.h"
#include "font_regular_ttf.h"
#include "lang.h"
#include "languages.h"
#include "gfx.h"
#include "ui.h"
#include "ui_hit.h"
#include "updatefetch.h"

extern const char *g_preview_typed;
extern const char *g_preview_password;
extern int g_preview_sounds_played;
extern UpdateStatus g_preview_update;

static uint32_t g_pixels[GFX_FB_WIDTH * GFX_FB_HEIGHT];
static int g_problems;
static const char *g_dir;
static uint64_t g_now = 1000000000ull;

static bool writePpm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    int w = gfxFbWidth(), h = gfxFbHeight();
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; i++) {
        uint32_t p = g_pixels[i];
        unsigned char rgb[3] = {p & 0xFF, (p >> 8) & 0xFF, (p >> 16) & 0xFF};
        fwrite(rgb, 1, 3, f);
    }
    return fclose(f) == 0;
}

static void draw(App *app)
{
    gfxSetTarget(g_pixels, (uint32_t)gfxFbWidth());
    uiDraw(app, g_now);
    gfxSetTarget(NULL, 0);
}

static bool isBackground(const HitRegion *r)
{
    return r->kind == HIT_LIST || r->kind == HIT_OVERLAY_OUT || r->kind == HIT_CARD ||
           ((r->kind == HIT_MENU_ITEM || r->kind == HIT_ROW || r->kind == HIT_PICK) && r->arg < 0);
}

// Every target's middle must find that target (not one drawn over it). The ones under an open panel don't count.
static void checkTouch(const char *name)
{
    int first = 0;
    for (int i = 0; i < uiHitCount(); i++)
        if (uiHitAt(i)->kind == HIT_OVERLAY_OUT)
            first = i;
    for (int i = first; i < uiHitCount(); i++) {
        const HitRegion *r = uiHitAt(i);
        if (r->w <= 0 || r->h <= 0 || isBackground(r))
            continue;
        if (r->x < 0 || r->y < 0 || r->x + r->w > gfxLayoutWidth() + 1 || r->y + r->h > gfxLayoutHeight() + 1) {
            printf("TOUCH: %s: kind %d arg %d at %d,%d %dx%d goes off the screen\n", name, r->kind, r->arg, r->x, r->y,
                   r->w, r->h);
            g_problems++;
        }
        const HitRegion *found = uiHitFind(r->x + r->w / 2, r->y + r->h / 2);
        if (found && found->kind == HIT_NOTICE)
            continue;
        if (found != r && !(found && found->kind == r->kind && found->arg == r->arg)) {
            printf("TOUCH: %s: kind %d arg %d at %d,%d is covered by kind %d\n", name, r->kind, r->arg, r->x, r->y,
                   found ? (int)found->kind : -1);
            g_problems++;
        }
    }
}

static const HitRegion *stepTarget(int arg)
{
    for (int i = uiHitCount() - 1; i >= 0; i--)
        if (uiHitAt(i)->kind == HIT_ROW_STEP && uiHitAt(i)->arg == arg)
            return uiHitAt(i);
    return NULL;
}

// A stepped row's arrows are drawn at both sides of its value: a tap on each must step that way.
static void checkArrows(App *app, const char *name)
{
    PanelRow rows[PANEL_ROWS_MAX];
    int n = app->panel == PANEL_SETTINGS ? appSettingsRows(app, rows)
            : app->panel == PANEL_OPTIONS ? appOptionsRows(app, rows)
                                          : 0;
    for (int i = 0; i < n; i++) {
        if (rows[i].kind != ROW_STEP)
            continue;
        const HitRegion *plus = stepTarget(i * 2 + 1), *less = NULL, *more = NULL;
        if (plus) {
            int right = plus->x + plus->w - 20, y = plus->y + plus->h / 2;
            const char *shown = rows[i].value_is_name ? T(rows[i].value) : rows[i].value;
            less = uiHitFind(right - 37 - fontTextWidth(FONT_BOLD, 20, shown), y);
            more = uiHitFind(right - 5, y);
        }
        if (!less || less->kind != HIT_ROW_STEP || less->arg != i * 2) {
            printf("ARROW: %s: row %d (%s): its left arrow doesn't step back\n", name, i, rows[i].label);
            g_problems++;
        }
        if (!more || more->kind != HIT_ROW_STEP || more->arg != i * 2 + 1) {
            printf("ARROW: %s: row %d (%s): its right arrow doesn't step forward\n", name, i, rows[i].label);
            g_problems++;
        }
    }
}

static void shot(App *app, const char *name)
{
    app->notices = (Notices){0};
    draw(app);
    checkTouch(name);
    checkArrows(app, name);
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", g_dir, name);
    if (!writePpm(path))
        fprintf(stderr, "cannot write %s\n", path);
}

// A shot with the notices of the steps before it, as they'd show.
static void shotWithNotices(App *app, const char *name)
{
    draw(app);
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", g_dir, name);
    writePpm(path);
}

static void press(App *app, uint64_t buttons)
{
    g_now += 300000000ull;
    appHandleButtons(app, buttons, g_now);
    appUpdate(app, g_now);
    draw(app);  // The touch targets of what's now on screen.
}

// A tap on the first target of kind (and arg, unless -1), as a finger would: down, then up.
static bool tap(App *app, HitKind kind, int arg)
{
    draw(app);
    for (int i = uiHitCount() - 1; i >= 0; i--) {
        const HitRegion *r = uiHitAt(i);
        if (r->kind != kind || (arg >= 0 && r->arg != arg))
            continue;
        int x = r->x + r->w / 2, y = r->y + r->h / 2;
        g_now += 16000000ull;
        appHandleTouch(app, true, x, y, g_now);
        g_now += 80000000ull;
        appHandleTouch(app, false, x, y, g_now);
        appUpdate(app, g_now);
        return true;
    }
    printf("PREVIEW: no target of kind %d arg %d to tap\n", (int)kind, arg);
    g_problems++;
    return false;
}

static void expect(bool ok, const char *what)
{
    if (!ok) {
        printf("PREVIEW: %s\n", what);
        g_problems++;
    }
}

static void waitImport(App *app)
{
    for (int i = 0; i < 3000 && app->panel == PANEL_IMPORTING; i++) {
        struct timespec ts = {0, 5000000};
        nanosleep(&ts, NULL);
        g_now += 16000000ull;
        appUpdate(app, g_now);
    }
}

static int lineOf(const App *app, const char *deck)
{
    for (int i = 0; i < app->line_count; i++)
        if (!strcmp(app->decks[app->lines[i].deck].name, deck))
            return i;
    return -1;
}

static void settingsShots(App *app)
{
    press(app, HidNpadButton_Plus);
    MenuItem rows[MENU_COUNT];
    int n = appMenuRows(app, rows);
    for (int i = 0; i < n; i++)
        if (rows[i] == MENU_SETTINGS)
            app->menu_cursor = i;
    press(app, HidNpadButton_A);
    shot(app, "20-settings");
    static const char *const NAMES[] = {"21-settings-sync-empty", "21-settings-study", "22-settings-display", "23-settings-about"};
    for (int page = 0; page < 4; page++) {
        app->settings_cursor = page;
        press(app, HidNpadButton_A);
        shot(app, NAMES[page]);
        press(app, HidNpadButton_B);
        expect(app->settings_page == SET_MAIN && app->settings_cursor == page, "B goes back to the row it was opened from");
    }
    press(app, HidNpadButton_A);  // About, still chosen: its credits, and back by touch.
    press(app, HidNpadButton_A);
    expect(app->settings_page == SET_CREDITS, "About's first row opens the credits");
    shot(app, "23-settings-credits");
    tap(app, HIT_PANEL_BACK, -1);
    expect(app->settings_page == SET_ABOUT, "Back on the credits goes to About");
    g_preview_update = (UpdateStatus){.state = UPDATE_FOUND, .place = UPDATE_PLACE_LOOSE, .tag = "v9.9.9", .serial = 1};
    app->settings_cursor = 2;
    shot(app, "23-settings-about-found");
    press(app, 0);
    appUpdate(app, g_now);
    expect(!strcmp(app->prefs.update_tag, "v9.9.9"), "a newer version found is remembered");
    g_preview_update = (UpdateStatus){.state = UPDATE_IDLE, .serial = 1};
    app->prefs.update_tag[0] = 0;
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
    expect(app->panel == PANEL_NONE, "B on Settings' main page closes it");
}

static void optionsShots(App *app)
{
    press(app, HidNpadButton_X);
    expect(app->panel == PANEL_OPTIONS, "X opens the deck's options");
    shot(app, "24-options");
    static const char *const NAMES[] = {"25-options-limits", "26-options-new", "27-options-lapses",
                                        "28-options-scheduler", "29-options-burying"};
    for (int page = 0; page < 5; page++) {
        app->options_cursor = page + 1;
        press(app, HidNpadButton_A);
        shot(app, NAMES[page]);
        if (page == 0) {  // New cards a day, one more with right, and back.
            int before = app->options_preset.new_per_day;
            press(app, HidNpadButton_Right);
            expect(app->options_preset.new_per_day == before + 1, "Right raises new cards a day");
            press(app, HidNpadButton_Left);
        }
        if (page == 3) {  // SM-2's rows, then back to FSRS.
            press(app, HidNpadButton_Right);
            shot(app, "28-options-scheduler-sm2");
            press(app, HidNpadButton_Right);
            expect(app->options_preset.fsrs, "the scheduler steps back to FSRS");
        }
        press(app, HidNpadButton_B);
    }
    app->options_cursor = 0;
    press(app, HidNpadButton_A);  // The preset's list.
    shot(app, "30-pick-preset");
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
    expect(app->panel == PANEL_NONE, "B closes the options");
}

static void openMenuRow(App *app, MenuItem item)
{
    app->notices = (Notices){0};  // They'd cover the rows.
    press(app, HidNpadButton_Plus);
    MenuItem rows[MENU_COUNT];
    int n = appMenuRows(app, rows);
    for (int i = 0; i < n; i++)
        if (rows[i] == item)
            tap(app, HIT_MENU_ITEM, i);
}

// The + menu's pages: opened by button and by touch, left by B and by Back.
static void menuPages(App *app, MenuItem group, const char *name)
{
    openMenuRow(app, group);
    expect(app->panel == PANEL_MENU && app->menu_page == group, "a menu's group opens its page");
    shot(app, name);
    tap(app, HIT_PANEL_BACK, -1);
    MenuItem rows[MENU_COUNT];
    int n = appMenuRows(app, rows);
    expect(app->menu_page == MENU_TOP && app->menu_cursor < n && rows[app->menu_cursor] == group,
           "Back goes to the group's row");
    press(app, HidNpadButton_A);
    expect(app->menu_page == group, "A opens the group");
    press(app, HidNpadButton_B);
    expect(app->panel == PANEL_MENU && app->menu_page == MENU_TOP, "B on a page goes to the menu");
    press(app, HidNpadButton_B);
    expect(app->panel == PANEL_NONE, "B on the menu closes it");
}

static void studyShots(App *app)
{
    int line = lineOf(app, "Zentari::Verbs");
    expect(line >= 0, "the imported deck Zentari::Verbs is in the list");
    if (line < 0)
        return;
    tap(app, HIT_DECK, line);
    expect(app->view == VIEW_OVERVIEW, "a tap on a deck opens its overview");
    shot(app, "06-overview");
    press(app, HidNpadButton_A);
    expect(app->view == VIEW_REVIEW && app->has_card, "A studies the deck");
    shot(app, "07-review-question");
    int sounds = g_preview_sounds_played;
    tap(app, HIT_SHOW_ANSWER, -1);
    expect(app->answer_shown, "a tap on Show answer shows it");
    expect(g_preview_sounds_played > sounds || app->sound_count == 0, "the answer's sound plays");
    shot(app, "08-review-answer");
    press(app, HidNpadButton_R);  // Good.
    expect(!app->answer_shown, "R answers Good and the next card comes");
    press(app, HidNpadButton_A);
    tap(app, HIT_ANSWER, 0);  // Again, by touch.
    press(app, HidNpadButton_Minus);
    expect(app->has_card, "- undoes the answer");
    press(app, HidNpadButton_Plus);
    shot(app, "09-review-menu");
    press(app, HidNpadButton_B);
    menuPages(app, MENU_GROUP_CARD, "09-review-menu-card");
    int was = app->card.flags;
    openMenuRow(app, MENU_GROUP_CARD);
    press(app, HidNpadButton_A);
    expect(app->panel == PANEL_NONE && app->card.flags != was, "a row of a page does its action");
    openMenuRow(app, MENU_GROUP_CARD);
    press(app, HidNpadButton_A);
    for (int i = 0; i < 40 && app->has_card; i++) {
        press(app, HidNpadButton_A);
        press(app, HidNpadButton_ZR);  // Easy: graduates at once.
    }
    shot(app, "10-review-done");
    press(app, HidNpadButton_B);
    expect(app->view == VIEW_OVERVIEW, "B leaves the reviewer for the overview");
    press(app, HidNpadButton_B);
    // The picture and the cloze, in day colors too.
    line = lineOf(app, "Made-up Places");
    app->deck_cursor = line;
    press(app, HidNpadButton_A);
    press(app, HidNpadButton_A);
    shot(app, "11-review-picture");
    press(app, HidNpadButton_A);
    shot(app, "12-review-picture-answer");
    app->prefs.night = false;
    appRenderCard(app);
    shot(app, "13-review-day-colors");
    app->prefs.night = true;
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
}

static void editorShots(App *app)
{
    press(app, HidNpadButton_Y);
    expect(app->view == VIEW_EDITOR, "Y opens Add");
    g_preview_typed = "to dream";
    press(app, HidNpadButton_A);  // The first field.
    app->editor_cursor = 3;
    g_preview_typed = "sondari";
    press(app, HidNpadButton_A);
    shot(app, "14-add");
    app->editor_cursor = 0;
    press(app, HidNpadButton_A);
    shot(app, "15-pick-notetype");
    press(app, HidNpadButton_B);
    tap(app, HIT_EDIT_SAVE, -1);
    shotWithNotices(app, "16-added");
    press(app, HidNpadButton_B);
    expect(app->view == VIEW_HOME, "B leaves Add");
}

static void addHistory(App *app)
{
    // Made-up reviews of the last 740 days (factor 2501 marks them), so there are years to see.
    colExec(&app->col,
            "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 4000)"
            " INSERT OR IGNORE INTO revlog SELECT (SELECT max(id) FROM revlog) - 63936000000 / 4000 * i"
            " - (i * 7919 % 43200) * 1000, (SELECT min(id) FROM cards), 1 + (i * 7 % 10 > 0) + (i * 7 % 10 > 1)"
            " + (i * 7 % 10 > 7), 10, (i * 13) % 45, 2501, 3000 + i % 9000, CASE i % 11 WHEN 0 THEN 0 WHEN 5 THEN 2"
            " WHEN 7 THEN 3 ELSE 1 END FROM n WHERE i % 97 > 6");
}

// Stats: every range, by button and by touch, the calendar's years, the deck, and the page to its end.
static void statsShots(App *app)
{
    expect(app->stats.query.range == STATS_MONTH, "Stats starts with a month");
    for (int i = 0; i < STATS_RANGE_COUNT; i++)
        press(app, HidNpadButton_R);
    expect(app->stats.query.range == STATS_ALL, "R reaches All and stays");
    for (int i = 0; i < STATS_RANGE_COUNT; i++)
        press(app, HidNpadButton_L);
    expect(app->stats.query.range == STATS_MONTH, "L comes back to a month");
    tap(app, HIT_STATS_RANGE, STATS_YEAR);
    expect(app->stats.query.range == STATS_YEAR, "a tap chooses a year");
    addHistory(app);
    appStatsRefresh(app);
    int this_year = app->stats.this_year;
    press(app, HidNpadButton_Left);
    expect(app->stats.year == this_year - 1, "left turns the calendar back");
    tap(app, HIT_STATS_YEAR, 0);
    expect(app->stats.year == this_year - 2, "a tap on its arrow too");
    press(app, HidNpadButton_Left);
    expect(app->stats.year == this_year - 2, "no further than the first review");
    tap(app, HIT_STATS_YEAR, 1);
    shot(app, "19-stats-0");
    press(app, HidNpadButton_Right);
    expect(app->stats.year == this_year, "and forward to this year");
    for (int i = 1; i <= 5; i++) {
        press(app, HidNpadButton_StickRDown);
        char name[32];
        snprintf(name, sizeof(name), "19-stats-%d", i);
        shot(app, name);
    }
    colExec(&app->col, "UPDATE presets SET fsrs = 0");
    appStatsRefresh(app);
    app->stats_scroll = 100000;
    shot(app, "19-stats-sm2");
    expect(app->stats.ease_cards > 0 && !app->stats.memory_cards, "SM-2 shows the ease");
    colExec(&app->col, "UPDATE presets SET fsrs = 1");
    appStatsRefresh(app);
    int at = app->stats_scroll;
    press(app, HidNpadButton_StickRDown);
    expect(app->stats_scroll <= at + 420, "the page ends");
    tap(app, HIT_STATS_SCOPE, -1);
    expect(app->stats.query.deck != 0, "a tap chooses the deck");
    press(app, HidNpadButton_X);
    expect(app->stats.query.deck == 0, "X goes back to all decks");
    app->stats_scroll = 0;
    colExec(&app->col, "DELETE FROM revlog WHERE factor = 2501");
    appStatsRefresh(app);
}

static void browseShots(App *app)
{
    press(app, HidNpadButton_ZR);
    expect(app->tab == TAB_BROWSE, "ZR goes to Browse");
    appUpdate(app, g_now);
    shot(app, "17-browse");
    g_preview_typed = "tag:verbs";
    tap(app, HIT_SEARCH, -1);
    expect(app->browse_count > 0, "tag:verbs finds the verbs");
    press(app, HidNpadButton_A);
    expect(app->view == VIEW_PREVIEW, "A previews the card");
    shot(app, "18-preview");
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_ZR);
    appUpdate(app, g_now);
    shot(app, "19-stats");
    statsShots(app);
    press(app, HidNpadButton_ZR);
    expect(app->tab == TAB_DECKS, "ZR comes round to Decks");
}

static void waitSync(App *app)
{
    for (int i = 0; i < 6000 && app->sync_running; i++) {
        struct timespec ts = {0, 5000000};
        nanosleep(&ts, NULL);
        g_now += 16000000ull;
        appUpdate(app, g_now);
    }
    expect(!app->sync_running, "the sync ends");
}

// A real Anki sync server (the Makefile starts it): signing in, choosing a side, syncing again.
static void syncShots(App *app)
{
    app->tab = TAB_DECKS;
    menuPages(app, MENU_GROUP_ADD, "38-menu-add");
    menuPages(app, MENU_GROUP_DECK, "38-menu-deck");
    app->tab = TAB_BROWSE;
    appBrowseRefresh(app);
    menuPages(app, MENU_GROUP_NOTE, "38-menu-note");
    press(app, HidNpadButton_Plus);
    shot(app, "38-menu-browse");
    press(app, HidNpadButton_B);
    app->tab = TAB_DECKS;
    openMenuRow(app, MENU_SYNC);
    expect(app->panel == PANEL_SETTINGS && app->settings_page == SET_SYNC, "Sync without a server opens its settings");
    press(app, HidNpadButton_Down);
    press(app, HidNpadButton_A);
    expect(app->panel == PANEL_SETTINGS, "an account needs an address first");
    g_preview_typed = "https://sync.ankiweb.net";
    tap(app, HIT_ROW, 0);
    expect(!app->sync.address[0], "AnkiWeb is refused");
    g_preview_typed = "127.0.0.1:28711";
    tap(app, HIT_ROW, 0);
    expect(!strcmp(app->sync.address, "http://127.0.0.1:28711/"), "an address is taken");
    shotWithNotices(app, "40-sync-address");
    g_preview_typed = "kai";
    g_preview_password = "wrong";
    tap(app, HIT_ROW, 1);
    expect(app->panel == PANEL_SYNCING, "an account signs in");
    waitSync(app);
    expect(!app->sync.key[0], "a wrong password isn't signed in");
    shotWithNotices(app, "41-sync-wrong");
    openMenuRow(app, MENU_SYNC);
    g_preview_typed = "kai";
    g_preview_password = "secret";
    tap(app, HIT_ROW, 1);
    shot(app, "42-syncing");
    waitSync(app);
    expect(app->sync.key[0] && app->panel == PANEL_SYNC_CHOOSE, "the first sync of two collections asks");
    shot(app, "43-sync-choose");
    expect(app->sync_choices[app->sync_choice] == SYNC_CHOICE_CANCEL, "Cancel is the one chosen first");
    press(app, HidNpadButton_Up);
    expect(app->sync_choices[app->sync_choice] == SYNC_CHOICE_UPLOAD, "Up is Upload");
    int decks = app->deck_count;
    press(app, HidNpadButton_A);
    waitSync(app);
    expect(app->panel == PANEL_NONE && app->sync.last, "the collection is uploaded");
    shotWithNotices(app, "44-sync-uploaded");
    openMenuRow(app, MENU_SYNC);
    tap(app, HIT_SYNC_CANCEL, -1);
    waitSync(app);
    openMenuRow(app, MENU_SYNC);
    waitSync(app);
    expect(app->panel == PANEL_NONE && app->deck_count == decks, "another sync changes nothing");
    press(app, HidNpadButton_Plus);
    MenuItem rows[MENU_COUNT];
    app->menu_cursor = appMenuRows(app, rows) - 2;
    press(app, HidNpadButton_A);
    press(app, HidNpadButton_A);
    shot(app, "45-settings-sync");
    app->sync_choice_count = 3;  // The three rows, as when the server has a collection too.
    app->sync_choices[0] = SYNC_CHOICE_DOWNLOAD;
    app->sync_choices[1] = SYNC_CHOICE_UPLOAD;
    app->sync_choices[2] = SYNC_CHOICE_CANCEL;
    app->sync_choice = 0;
    app->panel = PANEL_SYNC_CHOOSE;
    shot(app, "46-sync-choose-both");
    tap(app, HIT_SYNC_CHOICE, 0);
    waitSync(app);
    expect(app->panel == PANEL_NONE && app->deck_count == decks, "a download brings the same decks back");
    shotWithNotices(app, "47-sync-downloaded");
    press(app, HidNpadButton_Plus);
    app->menu_cursor = appMenuRows(app, rows) - 2;
    press(app, HidNpadButton_A);
    press(app, HidNpadButton_A);
    tap(app, HIT_ROW, 5);
    expect(!app->sync.key[0] && app->sync.user[0], "Sign out forgets the key");
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
}

// The screenshots for the README and the catalogs, with the made-up Japanese deck
// (make_demo_deck.py) imported: the deck list, a card's answer, the stats.
static void storeShots(App *app)
{
    int at = -1;
    for (int i = 0; i < app->import_count; i++)
        if (!strcmp(app->import_files[i].name, "demo.apkg"))
            at = i;
    press(app, HidNpadButton_Minus);
    for (int i = 0; i < app->import_count; i++)
        if (!strcmp(app->import_files[i].name, "demo.apkg"))
            at = i;
    expect(at >= 0, "demo.apkg is in the import folder");
    if (at < 0)
        return;
    app->import_cursor = at;
    press(app, HidNpadButton_A);
    waitImport(app);
    app->deck_cursor = lineOf(app, "Japanese::Everyday words");
    app->deck_scroll = 0;
    shot(app, "store-1-decks");
    press(app, HidNpadButton_A);
    press(app, HidNpadButton_A);
    press(app, HidNpadButton_A);  // Its answer.
    shot(app, "store-2-answer");
    press(app, HidNpadButton_R);
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_ZL);  // Stats.
    appUpdate(app, g_now);
    addHistory(app);
    app->stats_scroll = 0;
    tap(app, HIT_STATS_RANGE, STATS_YEAR);
    appStatsRefresh(app);
    shot(app, "store-3-stats");
    press(app, HidNpadButton_ZR);
}

// The longest language's words must fit too: a few screens in Spanish.
static void spanishShots(App *app)
{
    expect(languageUse("es"), "Spanish is in the app");
    snprintf(app->prefs.language, sizeof(app->prefs.language), "es");
    app->tab = TAB_STATS;
    for (int i = 0; i < 6; i++) {
        char name[32];
        snprintf(name, sizeof(name), "es-stats-%d", i);
        app->stats_scroll = i * 420;
        shot(app, name);
    }
    app->stats_scroll = 0;
    app->tab = TAB_DECKS;
    shot(app, "es-01-decks");
    app->deck_cursor = lineOf(app, "Zentari::Verbs");
    press(app, HidNpadButton_A);
    shot(app, "es-02-overview");
    press(app, HidNpadButton_A);
    if (app->has_card) {
        shot(app, "es-03-question");
        press(app, HidNpadButton_A);
        shot(app, "es-04-answer");
    } else {
        shot(app, "es-03-done");
    }
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_X);
    app->options_cursor = 4;  // Scheduler.
    press(app, HidNpadButton_A);
    shot(app, "es-05-options-scheduler");
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_Plus);
    shot(app, "es-06-menu");
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
    for (int page = SET_SYNC; page <= SET_CREDITS; page += page == SET_SYNC ? SET_ABOUT - SET_SYNC : 1) {
        app->panel = PANEL_SETTINGS;
        app->settings_page = page;
        app->settings_cursor = 0;
        shot(app, page == SET_SYNC ? "es-07-sync" : page == SET_ABOUT ? "es-08-about" : "es-09-credits");
    }
    app->panel = PANEL_SYNC_CHOOSE;
    shot(app, "es-10-sync-choose");
    app->panel = PANEL_NONE;
    languageUse("en");
    snprintf(app->prefs.language, sizeof(app->prefs.language), "en");
}

int main(int argc, char **argv)
{
    g_dir = argc > 1 ? argv[1] : "shots";
    mkdir(g_dir, 0777);
    setenv("TZ", "UTC", 1);
    if (!fontInit()) {
        fprintf(stderr, "fonts\n");
        return 1;
    }
    CardFont fonts[CARD_FONT_COUNT] = {{font_regular_ttf, font_regular_ttf_size}, {font_bold_ttf, font_bold_ttf_size}};
    // Screenshots: a CJK font standing in for the console's (KAICARDS_CJK_FONT; never in the repository).
    const char *cjk_path = getenv("KAICARDS_CJK_FONT");
    FILE *cjk_file = cjk_path ? fopen(cjk_path, "rb") : NULL;
    if (cjk_file) {
        fseek(cjk_file, 0, SEEK_END);
        long size = ftell(cjk_file);
        fseek(cjk_file, 0, SEEK_SET);
        void *data = malloc((size_t)size);
        if (data && fread(data, 1, (size_t)size, cjk_file) == (size_t)size)
            for (int i = CARD_FONT_JAPANESE; i < CARD_FONT_COUNT; i++)
                fonts[i] = (CardFont){data, (size_t)size};
        fclose(cjk_file);
    }
    cardviewSetFonts(fonts);
    static App app;
    appInit(&app, "home");
    shot(&app, "01-decks-empty");
    press(&app, HidNpadButton_Minus);
    expect(app.panel == PANEL_IMPORT && app.import_count >= 2, "- lists the decks to import");
    shot(&app, "02-import");
    for (int i = 0; i < app.import_count; i++)
        if (!strcmp(app.import_files[i].name, "latest.apkg"))
            app.import_cursor = i;
    press(&app, HidNpadButton_A);
    shot(&app, "03-importing");
    waitImport(&app);
    expect(app.panel == PANEL_NONE && app.import_ok, "latest.apkg imports");
    shotWithNotices(&app, "04-imported");
    shot(&app, "05-decks");
    press(&app, HidNpadButton_Plus);
    shot(&app, "05-menu");
    press(&app, HidNpadButton_Plus);
    shot(&app, "05-exit");
    press(&app, HidNpadButton_B);
    studyShots(&app);
    editorShots(&app);
    browseShots(&app);
    settingsShots(&app);
    optionsShots(&app);
    syncShots(&app);
    spanishShots(&app);
    if (getenv("KAICARDS_DEMO_DECK"))
        storeShots(&app);
    press(&app, HidNpadButton_Plus);
    press(&app, HidNpadButton_Plus);
    press(&app, HidNpadButton_A);
    expect(app.quit, "+ twice and A exits");
    appFree(&app);
    cardviewExit();
    fontExit();
    printf("%d problems\n", g_problems);
    return g_problems ? 1 : 0;
}
