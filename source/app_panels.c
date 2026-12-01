// SPDX-License-Identifier: AGPL-3.0-or-later
// The panels in pages: KaiCards' Settings (Sync, Study, Display, About) and a deck's
// options (its preset: daily limits, new cards, lapses, the scheduler,
// burying), and the lists chosen from (a deck, a note type, a preset, a
// language, a background).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "background.h"
#include "keyboard_system.h"
#include "lang.h"
#include "languages.h"
#include "theme.h"

enum {
    S_OPEN_SYNC,
    S_OPEN_STUDY,
    S_OPEN_DISPLAY,
    S_OPEN_ABOUT,
    S_NIGHT,
    S_AUTOPLAY,
    S_INTERVALS,
    S_COUNTS,
    S_ZOOM,
    S_ROLLOVER,
    S_LANGUAGE,
    S_ACCENT,
    S_CLOCK,
    S_BACKGROUND,
    S_BLUR,
};

enum { OPT_MAIN, OPT_LIMITS, OPT_NEW, OPT_LAPSES, OPT_SCHED, OPT_BURY };
enum {
    O_PRESET,
    O_OPEN_LIMITS,
    O_OPEN_NEW,
    O_OPEN_LAPSES,
    O_OPEN_SCHED,
    O_OPEN_BURY,
    O_RENAME,
    O_NEW_PER_DAY,
    O_REVIEWS_PER_DAY,
    O_LEARN_STEPS,
    O_GRADUATING,
    O_EASY_IVL,
    O_ORDER,
    O_RELEARN_STEPS,
    O_MIN_LAPSE,
    O_LEECH_THRESHOLD,
    O_LEECH_ACTION,
    O_FSRS,
    O_RETENTION,
    O_MAX_IVL,
    O_START_EASE,
    O_EASY_BONUS,
    O_IVL_MOD,
    O_HARD,
    O_LAPSE_MULT,
    O_WEIGHTS,
    O_BURY_NEW,
    O_BURY_REVIEWS,
};

static PanelRow row(int id, RowKind kind, const char *label, const char *help)
{
    PanelRow r;
    memset(&r, 0, sizeof(r));
    r.id = id;
    r.kind = kind;
    r.label = label;
    r.help = help;
    return r;
}

static void name(PanelRow *r, const char *english)
{
    snprintf(r->value, sizeof(r->value), "%s", english);
    r->value_is_name = true;
}

// --- Settings ---

const char *appSettingsTitle(const App *app)
{
    static const char *const TITLES[] = {N_("Settings"), N_("Sync"),  N_("Study"),
                                         N_("Display"),  N_("About"), N_("Credits and licenses")};
    return TITLES[app->settings_page];
}

static int syncRows(const App *app, PanelRow *rows)
{
    int n = 0;
    const SyncPrefs *s = &app->sync;
    rows[n] = row(S_SYNC_ADDRESS, ROW_PICK, N_("Server"),
                  N_("Your own Anki sync server: Anki on a PC has one inside. AnkiWeb doesn't allow other apps."));
    if (s->address[0])
        snprintf(rows[n++].value, sizeof(rows[0].value), "%s", s->address);
    else
        name(&rows[n++], N_("None"));
    rows[n] = row(S_SYNC_ACCOUNT, ROW_PICK, N_("Account"),
                  N_("Signs in and syncs. The password isn't kept: only the key the server gives for it."));
    if (s->key[0])
        snprintf(rows[n++].value, sizeof(rows[0].value), "%s", s->user);
    else
        name(&rows[n++], N_("Not signed in"));
    rows[n] = row(S_SYNC_CERTIFICATE, ROW_STEP, N_("Certificate check"),
                  N_("For https. Off only for a server of yours whose certificate you made yourself."));
    name(&rows[n++], s->check_certificate ? N_("On") : N_("Off"));
    rows[n] = row(S_SYNC_START, ROW_STEP, N_("Sync at start"), N_("Syncs each time KaiCards opens."));
    name(&rows[n++], s->at_start ? N_("On") : N_("Off"));
    rows[n] = row(S_SYNC_NOW, ROW_ACTION, N_("Sync now"),
                  N_("Sends what you studied here and brings what you studied elsewhere."));
    if (s->key[0])
        appSyncLastText(app, rows[n].value, sizeof(rows[0].value));
    n++;
    if (s->key[0])
        rows[n++] = row(S_SYNC_SIGN_OUT, ROW_ACTION, N_("Sign out"), N_("Forgets the server's key. Your cards stay here."));
    return n;
}

static int aboutRows(const App *app, PanelRow *rows)
{
    int n = 0;
    rows[n++] = row(S_CREDITS, ROW_OPEN, N_("Credits and licenses"), N_("Who made KaiCards, and its licenses."));
    rows[n] = row(S_UPDATE_AUTO, ROW_STEP, N_("Look for new versions"),
                  N_("Asks GitHub once a day whether there's a newer KaiCards, and says so."));
    name(&rows[n++], app->prefs.update_check ? N_("On") : N_("Off"));
    rows[n] = row(S_UPDATE_NOW, ROW_ACTION, N_("New version"),
                  N_("A looks for one now, or installs the one found (checked against GitHub's SHA-256)."));
    appUpdatesValue(app, rows[n].value, sizeof(rows[0].value));
    return n + 1;
}

int appSettingsRows(App *app, PanelRow *rows)
{
    int n = 0;
    const Prefs *p = &app->prefs;
    switch (app->settings_page) {
    case SET_MAIN:
        rows[n] = row(S_OPEN_SYNC, ROW_OPEN, N_("Sync"),
                      N_("Studying here and on your other devices, with a server of yours."));
        name(&rows[n++], app->sync.key[0] ? N_("Signed in") : N_("Off"));
        rows[n++] = row(S_OPEN_STUDY, ROW_OPEN, N_("Study"), N_("How cards are shown while studying."));
        rows[n++] = row(S_OPEN_DISPLAY, ROW_OPEN, N_("Display"), N_("Language, colors, clock and background."));
        rows[n] = row(S_OPEN_ABOUT, ROW_OPEN, N_("About"), N_("KaiCards' version, updates, credits and licenses."));
        snprintf(rows[n++].value, sizeof(rows[0].value), "KaiCards %s", KAICARDS_VERSION);
        break;
    case SET_SYNC:
        return syncRows(app, rows);
    case SET_ABOUT:
        return aboutRows(app, rows);
    case SET_STUDY:
        rows[n] = row(S_NIGHT, ROW_STEP, N_("Card colors"),
                      N_("Night shows cards light on dark, as Anki's night mode; or each deck's own colors."));
        name(&rows[n++], p->night ? N_("Night") : N_("The deck's"));
        rows[n] = row(S_AUTOPLAY, ROW_STEP, N_("Sounds"), N_("A card's sounds play when it shows, or only with Y."));
        name(&rows[n++], p->autoplay ? N_("Play at once") : N_("With Y only"));
        rows[n] = row(S_INTERVALS, ROW_STEP, N_("Next intervals"),
                      N_("When each answer would bring the card back, over its button."));
        name(&rows[n++], p->show_intervals ? N_("Shown") : N_("Hidden"));
        rows[n] = row(S_COUNTS, ROW_STEP, N_("Cards left"), N_("New, learning and review cards left, at the top."));
        name(&rows[n++], p->show_counts ? N_("Shown") : N_("Hidden"));
        rows[n] = row(S_ZOOM, ROW_STEP, N_("Card text size"), N_("Makes cards' text and pictures larger or smaller."));
        snprintf(rows[n++].value, sizeof(rows[0].value), "%d%%", prefsZoomPercent(p->card_zoom));
        rows[n] = row(S_ROLLOVER, app->sync.key[0] ? ROW_INFO : ROW_STEP, N_("A new day starts at"),
                      app->sync.key[0] ? N_("The sync server's: change it in Anki.")
                                       : N_("Cards studied before this hour count for the day before, as in Anki (4 a.m.)."));
        snprintf(rows[n++].value, sizeof(rows[0].value), "%02d:00", p->rollover);
        break;
    case SET_DISPLAY:
        rows[n] = row(S_LANGUAGE, ROW_PICK, N_("Language"), N_("KaiCards' language. Decks keep their own."));
        snprintf(rows[n++].value, sizeof(rows[0].value), "%s", languageName(languageIndex(p->language)));
        rows[n] = row(S_ACCENT, ROW_STEP, N_("Accent color"), N_("The color of the chosen row and the buttons."));
        name(&rows[n++], themeAccentName(p->accent));
        rows[n] = row(S_CLOCK, ROW_STEP, N_("Clock"), N_("The time at the top right."));
        name(&rows[n++], p->clock_24h ? N_("24-hour") : N_("12-hour"));
        rows[n] = row(S_BACKGROUND, ROW_PICK, N_("Background"),
                      N_("A picture of yours behind the deck list: put JPEG or PNG files in KaiCards' Backgrounds folder."));
        if (p->background[0])
            snprintf(rows[n++].value, sizeof(rows[0].value), "%s", p->background);
        else
            name(&rows[n++], N_("None"));
        if (p->background[0]) {
            rows[n] = row(S_BLUR, ROW_STEP, N_("Background blur"), N_("How soft the picture behind is."));
            name(&rows[n++], backgroundBlurName(p->background_blur));
        }
        break;
    default:  // Credits: drawn as text (ui_panels.c).
        break;
    }
    return n;
}

void appSaveSettings(App *app)
{
    char path[APP_FOLDER_MAX + 32];
    snprintf(path, sizeof(path), "%s/settings.txt", app->folder);
    prefsSave(&app->prefs, path);
}

static void openPage(App *app, int page)
{
    app->settings_page = page;
    app->settings_cursor = 0;
}

void appSettingsBack(App *app)
{
    int page = app->settings_page;
    if (page == SET_MAIN) {
        app->panel = PANEL_NONE;
    } else if (page == SET_CREDITS) {
        openPage(app, SET_ABOUT);
    } else {
        openPage(app, SET_MAIN);
        app->settings_cursor = page - SET_SYNC;  // The row it was opened from.
    }
}

static int wrap(int v, int dir, int count)
{
    return ((v + dir) % count + count) % count;
}

void appSettingsActivate(App *app, int index, int dir)
{
    PanelRow rows[PANEL_ROWS_MAX];
    int n = appSettingsRows(app, rows);
    if (index < 0 || index >= n)
        return;
    Prefs *p = &app->prefs;
    int step = dir ? dir : 1;
    bool redraw = false;
    switch (rows[index].id) {
    case S_OPEN_SYNC:
        openPage(app, SET_SYNC);
        return;
    case S_CREDITS:
        openPage(app, SET_CREDITS);
        return;
    case S_UPDATE_AUTO:
        p->update_check = !p->update_check;
        break;
    case S_UPDATE_NOW:
        appUpdatesActivate(app);
        return;
    case S_SYNC_ADDRESS:
    case S_SYNC_ACCOUNT:
    case S_SYNC_CERTIFICATE:
    case S_SYNC_START:
    case S_SYNC_NOW:
    case S_SYNC_SIGN_OUT:
        appSyncActivate(app, rows[index].id);
        return;
    case S_OPEN_STUDY:
        openPage(app, SET_STUDY);
        return;
    case S_OPEN_DISPLAY:
        openPage(app, SET_DISPLAY);
        return;
    case S_OPEN_ABOUT:
        openPage(app, SET_ABOUT);
        return;
    case S_NIGHT:
        p->night = !p->night;
        redraw = true;
        break;
    case S_AUTOPLAY:
        p->autoplay = !p->autoplay;
        break;
    case S_INTERVALS:
        p->show_intervals = !p->show_intervals;
        break;
    case S_COUNTS:
        p->show_counts = !p->show_counts;
        break;
    case S_ZOOM:
        p->card_zoom = p->card_zoom + step < 0 ? 0 : p->card_zoom + step >= PREFS_ZOOMS ? PREFS_ZOOMS - 1 : p->card_zoom + step;
        redraw = true;
        break;
    case S_ROLLOVER:
        if (app->sync.key[0])  // The server's.
            return;
        p->rollover = wrap(p->rollover, step, 24);
        app->col.rollover = p->rollover;
        colSetMetaInt(&app->col, "rollover", p->rollover);
        appRefreshDecks(app);
        break;
    case S_LANGUAGE:
        appPickOpen(app, PICK_LANGUAGE);
        return;
    case S_ACCENT:
        p->accent = wrap(p->accent, step, THEME_ACCENT_COUNT);
        themeApply(p->accent);
        break;
    case S_CLOCK:
        p->clock_24h = !p->clock_24h;
        break;
    case S_BACKGROUND:
        appPickOpen(app, PICK_BACKGROUND);
        return;
    case S_BLUR:
        p->background_blur = wrap(p->background_blur, step, BLUR_COUNT);
        backgroundSetBlur(p->background_blur);
        break;
    default:
        break;
    }
    appSaveSettings(app);
    if (redraw && (app->view == VIEW_REVIEW || app->view == VIEW_PREVIEW))
        appRenderCard(app);
}

// --- A deck's options ---

const char *appOptionsTitle(const App *app)
{
    static const char *const TITLES[] = {N_("Deck options"), N_("Daily limits"), N_("New cards"),
                                         N_("Lapses"),       N_("Scheduler"),    N_("Burying")};
    return TITLES[app->options_page];
}

void appOpenOptions(App *app, int64_t did)
{
    Deck d;
    if (!colDeckGet(&app->col, did, &d) || !colPresetGet(&app->col, d.preset, &app->options_preset)) {
        appNotice(app, NOTICE_ERROR, T("This deck's options couldn't be read."));
        return;
    }
    app->options_deck = did;
    app->options_page = OPT_MAIN;
    app->options_cursor = 0;
    app->panel = PANEL_OPTIONS;
}

static void numberValue(PanelRow *r, int v, const char *unit)
{
    snprintf(r->value, sizeof(r->value), "%d%s", v, unit);
}

static void decimalValue(PanelRow *r, float v, const char *format)
{
    snprintf(r->value, sizeof(r->value), format, (double)v);
}

static int presetUsers(App *app, int64_t preset)
{
    int n = 0;
    for (int i = 0; i < app->deck_count; i++)
        n += app->decks[i].preset == preset;
    return n;
}

static int optionsMain(App *app, PanelRow *rows)
{
    int n = 0;
    Preset *p = &app->options_preset;
    rows[n] = row(O_PRESET, ROW_PICK, N_("Preset"),
                  N_("Decks with the same preset share these options. A chooses another, or makes a new one."));
    int users = presetUsers(app, p->id);
    snprintf(rows[n++].value, sizeof(rows[0].value), users > 1 ? "%s (%d)" : "%s", p->name, users);
    rows[n++] = row(O_OPEN_LIMITS, ROW_OPEN, N_("Daily limits"), N_("How many new cards and reviews a day."));
    rows[n++] = row(O_OPEN_NEW, ROW_OPEN, N_("New cards"), N_("Learning steps and the first intervals."));
    rows[n++] = row(O_OPEN_LAPSES, ROW_OPEN, N_("Lapses"), N_("Forgotten cards: relearning steps and leeches."));
    rows[n] = row(O_OPEN_SCHED, ROW_OPEN, N_("Scheduler"), N_("FSRS or SM-2, and their settings."));
    name(&rows[n++], p->fsrs ? N_("FSRS") : N_("SM-2"));
    rows[n++] = row(O_OPEN_BURY, ROW_OPEN, N_("Burying"), N_("Whether a note's other cards wait for the next day."));
    rows[n++] = row(O_RENAME, ROW_ACTION, N_("Rename preset"), N_("The preset's name, for every deck that uses it."));
    return n;
}

static int optionsPage(App *app, PanelRow *rows)
{
    int n = 0;
    Preset *p = &app->options_preset;
    char steps[160];
    switch (app->options_page) {
    case OPT_LIMITS:
        rows[n] = row(O_NEW_PER_DAY, ROW_STEP, N_("New cards a day"),
                      N_("New cards shown each day, at most (a deck's subdecks count toward it). A types a number."));
        numberValue(&rows[n++], p->new_per_day, "");
        rows[n] = row(O_REVIEWS_PER_DAY, ROW_STEP, N_("Maximum reviews a day"),
                      N_("Reviews shown each day, at most. A types a number."));
        numberValue(&rows[n++], p->reviews_per_day, "");
        break;
    case OPT_NEW:
        rows[n] = row(O_LEARN_STEPS, ROW_PICK, N_("Learning steps"),
                      N_("Delays before a new card graduates, as \"1m 10m\" (s, m, h, d). A types them."));
        presetFormatSteps(p->learn_steps, p->learn_count, steps, sizeof(steps));
        snprintf(rows[n++].value, sizeof(rows[0].value), "%s", steps[0] ? steps : "-");
        if (!p->fsrs) {
            rows[n] = row(O_GRADUATING, ROW_STEP, N_("Graduating interval"),
                          N_("Days until a card that graduated comes back."));
            numberValue(&rows[n++], p->graduating_ivl, "d");
            rows[n] = row(O_EASY_IVL, ROW_STEP, N_("Easy interval"), N_("Days for a new card answered Easy."));
            numberValue(&rows[n++], p->easy_ivl, "d");
        }
        rows[n] = row(O_ORDER, ROW_STEP, N_("Order"), N_("New cards in the order they were added, or at random."));
        name(&rows[n++], p->new_random ? N_("Random") : N_("In order"));
        break;
    case OPT_LAPSES:
        rows[n] = row(O_RELEARN_STEPS, ROW_PICK, N_("Relearning steps"),
                      N_("Delays for a forgotten card before it's a review again. A types them."));
        presetFormatSteps(p->relearn_steps, p->relearn_count, steps, sizeof(steps));
        snprintf(rows[n++].value, sizeof(rows[0].value), "%s", steps[0] ? steps : "-");
        if (!p->fsrs) {
            rows[n] = row(O_MIN_LAPSE, ROW_STEP, N_("Minimum interval"), N_("Days, at least, after a lapse."));
            numberValue(&rows[n++], p->minimum_lapse_ivl, "d");
        }
        rows[n] = row(O_LEECH_THRESHOLD, ROW_STEP, N_("Leech threshold"),
                      N_("Lapses before a card is a leech (0: never)."));
        numberValue(&rows[n++], p->leech_threshold, "");
        rows[n] = row(O_LEECH_ACTION, ROW_STEP, N_("Leech action"),
                      N_("A leech is tagged \"leech\"; it can also be suspended."));
        name(&rows[n++], p->leech_suspend ? N_("Suspend") : N_("Tag only"));
        break;
    case OPT_SCHED:
        rows[n] = row(O_FSRS, ROW_STEP, N_("Scheduler"),
                      N_("FSRS learns how well you remember each card; SM-2 is Anki's older one, by ease."));
        name(&rows[n++], p->fsrs ? N_("FSRS") : N_("SM-2"));
        if (p->fsrs) {
            rows[n] = row(O_RETENTION, ROW_STEP, N_("Desired retention"),
                          N_("How likely you'll remember a card when it comes back. Higher: more reviews."));
            decimalValue(&rows[n++], p->desired_retention, "%.2f");
            rows[n] = row(O_WEIGHTS, ROW_INFO, N_("FSRS parameters"),
                          N_("KaiCards uses FSRS-6's defaults, or the ones a deck brought from Anki."));
            name(&rows[n++], p->weight_count ? N_("The deck's") : N_("Default"));
        }
        rows[n] = row(O_MAX_IVL, ROW_STEP, N_("Maximum interval"), N_("Days a card waits, at most."));
        numberValue(&rows[n++], p->maximum_ivl, "d");
        if (!p->fsrs) {
            rows[n] = row(O_START_EASE, ROW_STEP, N_("Starting ease"), N_("The ease a card graduates with."));
            decimalValue(&rows[n++], p->starting_ease, "%.2f");
            rows[n] = row(O_EASY_BONUS, ROW_STEP, N_("Easy bonus"), N_("How much longer Easy's interval is than Good's."));
            decimalValue(&rows[n++], p->easy_bonus, "%.2f");
            rows[n] = row(O_IVL_MOD, ROW_STEP, N_("Interval modifier"), N_("Every review interval times this."));
            decimalValue(&rows[n++], p->interval_modifier, "%.2f");
            rows[n] = row(O_HARD, ROW_STEP, N_("Hard interval"), N_("Hard's interval: the last one times this."));
            decimalValue(&rows[n++], p->hard_multiplier, "%.2f");
            rows[n] = row(O_LAPSE_MULT, ROW_STEP, N_("New interval"), N_("A lapse's interval: the last one times this."));
            decimalValue(&rows[n++], p->lapse_multiplier, "%.2f");
        }
        break;
    case OPT_BURY:
        rows[n] = row(O_BURY_NEW, ROW_STEP, N_("Bury new siblings"),
                      N_("A note's other new cards wait until tomorrow once one is studied."));
        name(&rows[n++], p->bury_new ? N_("On") : N_("Off"));
        rows[n] = row(O_BURY_REVIEWS, ROW_STEP, N_("Bury review siblings"),
                      N_("A note's other reviews wait until tomorrow once one is studied."));
        name(&rows[n++], p->bury_reviews ? N_("On") : N_("Off"));
        break;
    default:
        break;
    }
    return n;
}

int appOptionsRows(App *app, PanelRow *rows)
{
    return app->options_page == OPT_MAIN ? optionsMain(app, rows) : optionsPage(app, rows);
}

static int clampInt(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static float clampStep(float v, float step, int dir, float lo, float hi)
{
    v = roundf((v + step * (float)dir) / step) * step;
    return v < lo ? lo : v > hi ? hi : v;
}

// A whole number typed with the keyboard (it replaces *value when it's one within the bounds).
static void typeNumber(const char *title, int *value, int lo, int hi)
{
    char text[24], typed[24];
    snprintf(text, sizeof(text), "%d", *value);
    if (systemKeyboardInput(title, text, typed, sizeof(typed), 6) != SYSTEM_KEYBOARD_OK)
        return;
    char *end;
    long v = strtol(typed, &end, 10);
    if (end != typed && !*end && v >= lo && v <= hi)
        *value = (int)v;
}

static void typeSteps(App *app, float *steps, int *count)
{
    char text[160], typed[160];
    presetFormatSteps(steps, *count, text, sizeof(text));
    if (systemKeyboardInput(T("Steps, as \"1m 10m 1h\""), text, typed, sizeof(typed), sizeof(typed) - 1) !=
        SYSTEM_KEYBOARD_OK)
        return;
    if (!presetParseSteps(typed, steps, count))
        appNotice(app, NOTICE_ERROR, T("Those steps can't be read: use numbers with s, m, h or d, as \"1m 10m\"."));
}

static void renamePreset(App *app)
{
    char typed[PRESET_NAME_MAX];
    if (systemKeyboardInput(T("Preset's name"), app->options_preset.name, typed, sizeof(typed), PRESET_NAME_MAX - 1) ==
            SYSTEM_KEYBOARD_OK &&
        typed[0])
        snprintf(app->options_preset.name, sizeof(app->options_preset.name), "%s", typed);
}

static void optionsChanged(App *app)
{
    if (!colPresetSave(&app->col, &app->options_preset))
        appNotice(app, NOTICE_ERROR, T("The options couldn't be saved."));
    app->options_dirty = true;
}

void appOptionsActivate(App *app, int index, int dir)
{
    PanelRow rows[PANEL_ROWS_MAX];
    int n = appOptionsRows(app, rows);
    if (index < 0 || index >= n)
        return;
    Preset *p = &app->options_preset;
    int id = rows[index].id;
    if (id >= O_OPEN_LIMITS && id <= O_OPEN_BURY) {
        static const int PAGES[] = {OPT_LIMITS, OPT_NEW, OPT_LAPSES, OPT_SCHED, OPT_BURY};
        app->options_page = PAGES[id - O_OPEN_LIMITS];
        app->options_cursor = 0;
        return;
    }
    switch (id) {
    case O_PRESET:
        appPickOpen(app, PICK_PRESET);
        return;
    case O_RENAME:
        renamePreset(app);
        break;
    case O_NEW_PER_DAY:
        if (dir)
            p->new_per_day = clampInt(p->new_per_day + dir * (p->new_per_day >= 50 ? 10 : 1), 0, 9999);
        else
            typeNumber(T("New cards a day"), &p->new_per_day, 0, 9999);
        break;
    case O_REVIEWS_PER_DAY:
        if (dir)
            p->reviews_per_day = clampInt(p->reviews_per_day + dir * (p->reviews_per_day >= 100 ? 50 : 10), 0, 99999);
        else
            typeNumber(T("Maximum reviews a day"), &p->reviews_per_day, 0, 99999);
        break;
    case O_LEARN_STEPS:
        typeSteps(app, p->learn_steps, &p->learn_count);
        break;
    case O_RELEARN_STEPS:
        typeSteps(app, p->relearn_steps, &p->relearn_count);
        break;
    case O_GRADUATING:
        if (dir)
            p->graduating_ivl = clampInt(p->graduating_ivl + dir, 1, 365);
        else
            typeNumber(T("Graduating interval"), &p->graduating_ivl, 1, 365);
        break;
    case O_EASY_IVL:
        if (dir)
            p->easy_ivl = clampInt(p->easy_ivl + dir, 1, 365);
        else
            typeNumber(T("Easy interval"), &p->easy_ivl, 1, 365);
        break;
    case O_ORDER:
        p->new_random = !p->new_random;
        break;
    case O_MIN_LAPSE:
        p->minimum_lapse_ivl = clampInt(p->minimum_lapse_ivl + (dir ? dir : 1), 1, 365);
        break;
    case O_LEECH_THRESHOLD:
        p->leech_threshold = clampInt(p->leech_threshold + (dir ? dir : 1), 0, 99);
        break;
    case O_LEECH_ACTION:
        p->leech_suspend = !p->leech_suspend;
        break;
    case O_FSRS:
        p->fsrs = !p->fsrs;
        break;
    case O_RETENTION:
        p->desired_retention = clampStep(p->desired_retention, 0.01f, dir ? dir : 1, 0.70f, 0.99f);
        break;
    case O_MAX_IVL:
        if (dir)
            p->maximum_ivl = clampInt(p->maximum_ivl + dir * (p->maximum_ivl > 365 ? 365 : 30), 1, 36500);
        else
            typeNumber(T("Maximum interval"), &p->maximum_ivl, 1, 36500);
        break;
    case O_START_EASE:
        p->starting_ease = clampStep(p->starting_ease, 0.05f, dir ? dir : 1, 1.31f, 5.0f);
        break;
    case O_EASY_BONUS:
        p->easy_bonus = clampStep(p->easy_bonus, 0.05f, dir ? dir : 1, 1.0f, 5.0f);
        break;
    case O_IVL_MOD:
        p->interval_modifier = clampStep(p->interval_modifier, 0.05f, dir ? dir : 1, 0.5f, 2.0f);
        break;
    case O_HARD:
        p->hard_multiplier = clampStep(p->hard_multiplier, 0.05f, dir ? dir : 1, 0.5f, 1.3f);
        break;
    case O_LAPSE_MULT:
        p->lapse_multiplier = clampStep(p->lapse_multiplier, 0.05f, dir ? dir : 1, 0.0f, 1.0f);
        break;
    case O_BURY_NEW:
        p->bury_new = !p->bury_new;
        break;
    case O_BURY_REVIEWS:
        p->bury_reviews = !p->bury_reviews;
        break;
    default:
        return;
    }
    optionsChanged(app);
}

void appOptionsBack(App *app)
{
    if (app->options_page != OPT_MAIN) {
        app->options_page = OPT_MAIN;
        app->options_cursor = 0;
        return;
    }
    app->panel = PANEL_NONE;
    if (app->options_dirty) {
        app->options_dirty = false;
        appRefreshDecks(app);  // New limits change the counts.
        if (app->view == VIEW_REVIEW && app->has_card && !app->answer_shown)
            appRenderCard(app);
    }
}

// --- Lists to choose from ---

static void addPick(App *app, int64_t id, const char *text)
{
    if (app->pick_count >= 1024)
        return;
    app->pick_ids[app->pick_count] = id;
    snprintf(app->pick_names[app->pick_count], DECK_NAME_MAX, "%s", text);
    app->pick_count++;
}

void appPickOpen(App *app, PickKind kind)
{
    app->pick = kind;
    app->pick_count = 0;
    app->pick_cursor = 0;
    app->pick_first = 0;
    switch (kind) {
    case PICK_DECK:
        for (int i = 0; i < app->deck_count; i++) {
            addPick(app, app->decks[i].id, app->decks[i].name);
            if (app->decks[i].id == app->editor_deck)
                app->pick_cursor = app->pick_count - 1;
        }
        break;
    case PICK_NOTETYPE: {
        int64_t *ids = NULL;
        int n = colNotetypeIds(&app->col, &ids);
        for (int i = 0; i < n; i++) {
            Notetype nt;
            if (colNotetypeGet(&app->col, ids[i], &nt)) {
                addPick(app, nt.id, nt.name);
                if (nt.id == app->editor_type.id)
                    app->pick_cursor = app->pick_count - 1;
                notetypeFree(&nt);
            }
        }
        free(ids);
        break;
    }
    case PICK_PRESET: {
        Preset *presets = NULL;
        int n = colPresets(&app->col, &presets);
        for (int i = 0; i < n; i++) {
            addPick(app, presets[i].id, presets[i].name);
            if (presets[i].id == app->options_preset.id)
                app->pick_cursor = app->pick_count - 1;
        }
        free(presets);
        addPick(app, 0, T("New preset..."));
        break;
    }
    case PICK_LANGUAGE:
        for (int i = 0; i < languagesCount(); i++) {
            addPick(app, i, languageName(i));
            if (!strcmp(languageId(i), app->prefs.language))
                app->pick_cursor = i;
        }
        break;
    case PICK_BACKGROUND: {
        static char names[BACKGROUND_MAX_IMAGES][BACKGROUND_NAME_MAX];
        size_t n = backgroundList(app->folder, names, BACKGROUND_MAX_IMAGES);
        addPick(app, -1, T("None"));
        for (size_t i = 0; i < n; i++) {
            addPick(app, (int64_t)i, names[i]);
            if (!strcmp(names[i], app->prefs.background))
                app->pick_cursor = app->pick_count - 1;
        }
        break;
    }
    }
    app->panel = PANEL_PICK;
}

void appEditorSetNotetype(App *app, int64_t id);

void appPickChoose(App *app, int index)
{
    if (index < 0 || index >= app->pick_count)
        return;
    int64_t id = app->pick_ids[index];
    switch (app->pick) {
    case PICK_DECK:
        app->editor_deck = id;
        app->panel = PANEL_NONE;
        break;
    case PICK_NOTETYPE:
        appEditorSetNotetype(app, id);
        app->panel = PANEL_NONE;
        break;
    case PICK_PRESET:
        if (!id) {
            char typed[PRESET_NAME_MAX];
            if (systemKeyboardInput(T("New preset's name"), "", typed, sizeof(typed), PRESET_NAME_MAX - 1) !=
                    SYSTEM_KEYBOARD_OK ||
                !typed[0])
                return;
            id = colPresetAdd(&app->col, typed);
        }
        if (id && colDeckSetPreset(&app->col, app->options_deck, id) &&
            colPresetGet(&app->col, id, &app->options_preset))
            app->options_dirty = true;
        appRefreshDecks(app);
        app->panel = PANEL_OPTIONS;
        break;
    case PICK_LANGUAGE:
        if (languageUse(languageId((int)id)))
            snprintf(app->prefs.language, sizeof(app->prefs.language), "%s", languageId((int)id));
        appSaveSettings(app);
        app->panel = PANEL_SETTINGS;
        break;
    case PICK_BACKGROUND:
        if (id < 0)
            app->prefs.background[0] = 0;
        else
            snprintf(app->prefs.background, sizeof(app->prefs.background), "%s", app->pick_names[index]);
        if (!backgroundLoad(app->folder, app->prefs.background, app->prefs.background_blur) && app->prefs.background[0]) {
            appNotice(app, NOTICE_ERROR, T("That picture can't be read."));
            app->prefs.background[0] = 0;
        }
        appSaveSettings(app);
        app->panel = PANEL_SETTINGS;
        break;
    }
}
