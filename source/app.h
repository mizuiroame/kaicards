// KaiCards' state and what the buttons and the touch screen do with it. The
// screens (ui*.c) only draw it, from what's cached here: they never read the
// collection, which an import may be using from its thread.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "apkg.h"
#include "cardview.h"
#include "collection.h"
#include "kinetic.h"
#include "notice.h"
#include "prefs.h"
#include "search.h"
#include "stats.h"
#include "study.h"
#include "syncprefs.h"
#include "syncrun.h"
#include "sysinfo.h"
#include "template.h"
#include "touch.h"

#define APP_FOLDER_MAX 512
#define FOOTER_H 56
#define DECK_ROW_H 50
#define DECK_TOP 150          // The deck list's first row.
#define BROWSE_ROW_H 44
#define BROWSE_TOP 150
#define REVIEW_TOP 66         // The card's area, under the reviewer's bar,
#define REVIEW_BAR_H 132      // and over its buttons (then the help line).
#define IMPORT_FILES_MAX 64
#define IMPORT_NAME_MAX 256
#define PANEL_ROWS_MAX 10
#define EDIT_FIELDS_MAX 64  // A note type with more fields can be studied, not edited.

typedef enum {
    VIEW_HOME,      // Tabs: Decks, Browse, Stats.
    VIEW_OVERVIEW,  // A deck: its counts and Study now.
    VIEW_REVIEW,    // Studying.
    VIEW_EDITOR,    // Adding a note, or editing one.
    VIEW_PREVIEW,   // A card from Browse, question then answer.
} View;

typedef enum { TAB_DECKS, TAB_BROWSE, TAB_STATS, TAB_COUNT } HomeTab;

typedef enum {
    PANEL_NONE,
    PANEL_MENU,       // +: things to do, Settings, Exit.
    PANEL_SETTINGS,   // Settings, in pages.
    PANEL_OPTIONS,    // A deck's options (its preset), in pages.
    PANEL_EXIT,       // "Exit KaiCards?"
    PANEL_IMPORT,     // The decks in the import folder.
    PANEL_IMPORTING,  // An import running.
    PANEL_CONFIRM,    // "Delete ...?"
    PANEL_PICK,       // Choosing from a list (a deck, a note type, a preset).
    PANEL_SYNCING,    // A sync running.
    PANEL_SYNC_CHOOSE,  // Which side to keep, when the two can't be joined.
} Panel;

typedef enum {
    MENU_IMPORT,
    MENU_SYNC,
    MENU_ADD,
    MENU_NEW_DECK,
    MENU_RENAME_DECK,
    MENU_DELETE_DECK,
    MENU_DECK_OPTIONS,
    MENU_UNDO,          // Reviewing: the last answer back.
    MENU_EDIT_NOTE,     // Reviewing or browsing: the card's note.
    MENU_BURY,
    MENU_SUSPEND,
    MENU_FLAG,          // Reviewing: the card's flag, red, then none.
    MENU_DELETE_NOTE,
    MENU_SETTINGS,
    MENU_EXIT,
    MENU_GROUP_ADD,     // The groups open their own page, as Settings' rows do.
    MENU_GROUP_DECK,
    MENU_GROUP_CARD,
    MENU_GROUP_NOTE,
    MENU_COUNT,
    MENU_TOP = MENU_COUNT,  // No group: the menu's first page.
} MenuItem;

// Settings' pages, and the rows of Sync's and About's (the others' are app_panels.c's).
enum { SET_MAIN, SET_SYNC, SET_STUDY, SET_DISPLAY, SET_ABOUT, SET_CREDITS };
enum {
    S_SYNC_ADDRESS = 100,
    S_SYNC_ACCOUNT,
    S_SYNC_CERTIFICATE,
    S_SYNC_START,
    S_SYNC_NOW,
    S_SYNC_SIGN_OUT,
    S_CREDITS,
    S_UPDATE_AUTO,
    S_UPDATE_NOW,
};

typedef enum { SYNC_CHOICE_DOWNLOAD, SYNC_CHOICE_UPLOAD, SYNC_CHOICE_CANCEL } SyncChoice;

// A row of a panel in pages (Settings, a deck's options): what it does and shows.
typedef enum {
    ROW_OPEN,    // Opens a page.
    ROW_STEP,    // A value: left and right change it.
    ROW_PICK,    // A value chosen with A (the keyboard, or a list).
    ROW_ACTION,  // Does something.
    ROW_INFO,    // Only shows a value.
} RowKind;

typedef struct {
    int id;
    RowKind kind;
    const char *label;  // English, shown with T().
    char value[200];
    bool value_is_name;  // value goes through T().
    const char *help;   // English, shown with T().
} PanelRow;

typedef enum { CONFIRM_DELETE_DECK, CONFIRM_DELETE_NOTE, CONFIRM_DISCARD_NOTE } ConfirmKind;
typedef enum { PICK_DECK, PICK_NOTETYPE, PICK_PRESET, PICK_LANGUAGE, PICK_BACKGROUND } PickKind;

// A deck as the list shows it.
typedef struct {
    int deck;       // Index in App.decks.
    int depth;
    bool has_children;
} DeckLine;

typedef struct {
    char name[IMPORT_NAME_MAX];
    long long size;
    bool imported;  // Imported before (its name and size in imported.txt).
} ImportFile;

typedef struct {
    char folder[APP_FOLDER_MAX];         // KaiCards' own files (next to the NRO).
    char import_folder[APP_FOLDER_MAX];  // Where decks to import are put (sdmc:/kaicards).
    Collection col;
    bool col_open;
    Prefs prefs;
    SysInfo sys;
    Notices notices;
    TouchTracker touch;
    Kinetic kinetic;
    bool quit;
    uint64_t now_ns;

    View view;
    HomeTab tab;
    Panel panel;
    int menu_cursor;
    MenuItem menu_page;          // MENU_TOP, or the group open.

    // Decks: the collection's, their counts, and the lines shown (collapsed decks hide their subdecks).
    Deck *decks;
    DeckCounts *counts;
    int deck_count;
    DeckLine lines[1024];
    int line_count;
    int deck_cursor;     // A line.
    int deck_scroll;     // Pixels.
    int studied_cards, studied_seconds;  // Today's.
    int64_t current_deck;  // The deck chosen (overview, review, Add's default).

    // Study.
    StudySession session;
    bool studying;
    Card card;
    StudyKind card_kind;
    bool has_card;
    bool answer_shown;
    int answer_cursor;     // 0 Again to 3 Easy.
    SchedOutcome outcomes[4];
    char intervals[4][16];
    RenderedSide side;     // The side shown (the answer has the question in it).
    CardImage image;
    float image_detail;    // Its pixels per framebuffer pixel.
    char image_error[256];
    int card_scroll;       // Pixels of the card scrolled up.
    uint64_t shown_ns;     // When the question came, for the time taken.
    DeckCounts remaining;
    char typed[512];       // What was typed for {{type:}}.
    char card_deck[DECK_NAME_MAX];
    char sound_paths[TEMPLATE_SOUNDS_MAX][700];
    int sound_count;
    int64_t next_learning; // Done for now: when the next learning step is due (seconds), 0 none.
    int64_t preview_card;  // Browse's preview: the card shown.

    // Panels in pages.
    int settings_page, settings_cursor;
    int options_page, options_cursor;
    int64_t options_deck;
    Preset options_preset;
    bool options_dirty;
    PickKind pick;
    int pick_cursor, pick_count, pick_first;
    int64_t pick_ids[1024];
    char pick_names[1024][DECK_NAME_MAX];
    ConfirmKind confirm;
    int confirm_cursor;
    char confirm_text[320];

    // Import.
    ImportFile import_files[IMPORT_FILES_MAX];
    int import_count, import_cursor;
    volatile float import_progress;
    volatile bool import_running, import_done, import_ok;
    ImportResult import_result;
    char import_name[IMPORT_NAME_MAX];

    // Syncing (app_sync.c).
    SyncPrefs sync;
    SyncProgress sync_progress;  // Written by the sync's thread.
    bool sync_running;           // The collection is the sync's.
    SyncChoice sync_choices[3];  // PANEL_SYNC_CHOOSE's rows, the one chosen,
    int sync_choice_count, sync_choice;
    const char *sync_why;        // why it asks (English, for T()), and the cards here.
    int sync_cards;

    // Updates (app_update.c).
    unsigned update_seen;  // The update status last said.
    bool update_manual;    // Asked from Settings: "up to date" and failures are said.

    // The editor.
    bool editor_new;           // Adding (else editing editor_note).
    Note editor_note;
    Notetype editor_type;
    bool editor_type_loaded;
    int64_t editor_deck;
    char *editor_fields[EDIT_FIELDS_MAX];
    char editor_tags[512];
    int editor_cursor;         // 0 note type, 1 deck, then the fields, then tags.
    int editor_scroll;
    bool editor_changed;
    View editor_back;          // Where it was opened from.

    // Browse.
    char search[256];
    BrowseRow *browse;
    int browse_count, browse_cursor, browse_scroll;
    bool browse_stale;

    // Stats.
    Stats stats;
    bool stats_stale;
    int stats_scroll;
} App;

void appInit(App *app, const char *folder);
void appFree(App *app);
void appUpdate(App *app, uint64_t now_ns);
void appHandleButtons(App *app, uint64_t pressed, uint64_t now_ns);
void appHandleTouch(App *app, bool touching, int x, int y, uint64_t now_ns);
void appNotice(App *app, int kind, const char *text);

// Shared between app*.c files.
void appRefreshDecks(App *app);
void appOpenOverview(App *app, int64_t did);
void appStartStudy(App *app);
void appStopStudy(App *app);
void appShowAnswer(App *app);
void appAnswer(App *app, int rating);
void appUndo(App *app);
void appReplay(App *app);
void appRenderCard(App *app);
void appScrollCard(App *app, int dy);
int appCardAreaHeight(void);
void appOpenEditor(App *app, int64_t nid);
void appEditorButtons(App *app, uint64_t pressed);
void appEditorTap(App *app, int kind, int arg);
bool appEditorSave(App *app);
void appCloseEditor(App *app);
void appOpenImport(App *app);
void appImportButtons(App *app, uint64_t pressed);
void appStartImport(App *app, int index);
void appImportUpdate(App *app);
// Stops an import running (at exit) and waits for its thread.
void appImportStop(App *app);
// Settings > Sync, and syncing: stopped (cancelled and waited for) at exit, before the collection closes.
void appSyncLoad(App *app);
void appSyncAtStart(App *app);
void appSyncNow(App *app);
void appSyncUpdate(App *app);
void appSyncCancel(App *app);
void appSyncStop(App *app);
void appSyncChoose(App *app, int index);
void appSyncChooseButtons(App *app, uint64_t pressed);
void appSyncActivate(App *app, int row_id);
void appSyncLastText(const App *app, char *out, size_t size);
// Settings > About's updates: started with argv[0].
void appStartUpdates(App *app, const char *nro_path);
void appStopUpdates(void);
void appUpdatesTick(App *app);
void appUpdatesActivate(App *app);
void appUpdatesValue(const App *app, char *out, size_t size);
void appSaveSettings(App *app);
void appSettingsBack(App *app);
void appOpenOptions(App *app, int64_t did);
int appOptionsRows(App *app, PanelRow *rows);
void appOptionsActivate(App *app, int row, int dir);
void appOptionsBack(App *app);
const char *appOptionsTitle(const App *app);
int appSettingsRows(App *app, PanelRow *rows);
void appSettingsActivate(App *app, int row, int dir);
const char *appSettingsTitle(const App *app);
void appBrowseRefresh(App *app);
void appBrowseButtons(App *app, uint64_t pressed);
void appStatsRefresh(App *app);
void appStatsButtons(App *app, uint64_t pressed);
void appStatsSetRange(App *app, int range);
void appStatsTurnYear(App *app, int by);  // -1 or 1: the calendar's.
int appMenuRows(const App *app, MenuItem *out);
bool appMenuIsGroup(MenuItem item);
// The deck the + menu's Deck page acts on, or NULL.
const Deck *appMenuDeck(const App *app);
void appPickOpen(App *app, PickKind kind);
void appPickChoose(App *app, int index);
// Lines of the deck list that fit.
int appDeckRowsShown(void);
int appBrowseRowsShown(void);
// The time of day the next learning card is due, for "Come back at 10:42".
void appFormatTime(const App *app, int64_t unix_secs, char *out, int size);
