// Touch targets. The UI adds a region for each control as it draws it; a
// tap is matched against the regions of the last frame, topmost first, so
// touch areas always match what is on screen.
#pragma once

#include <stdbool.h>

#define HIT_MAX_REGIONS 256

typedef enum {
    HIT_EXIT,          // The X in the corner: asks to quit.
    HIT_MENU_BUTTON,   // The title: opens the + menu.
    HIT_TAB,           // arg: a home tab.
    HIT_DECK,          // arg: a line of the deck list. A tap opens the deck.
    HIT_DECK_TOGGLE,   // arg: a line: its subdecks shown or hidden.
    HIT_DECK_GEAR,     // arg: a line: its options.
    HIT_LIST,          // A list's whole area, for drags.
    HIT_STUDY_NOW,     // The overview's button.
    HIT_OPTIONS,       // The overview's options button.
    HIT_ADD,           // Add a note (the overview, the empty deck list).
    HIT_IMPORT,        // Import (the empty deck list).
    HIT_BACK,          // A back arrow at the top left.
    HIT_SHOW_ANSWER,
    HIT_ANSWER,        // arg: 0 Again to 3 Easy.
    HIT_CARD,          // The card: a tap shows the answer; drags scroll it.
    HIT_REPLAY,        // The card's sounds again.
    HIT_UNDO,
    HIT_MENU_ITEM,     // arg: a row of the + menu (-1: the panel itself).
    HIT_EXIT_ITEM,     // arg: 0 Exit, 1 Cancel.
    HIT_OVERLAY_OUT,   // Outside a panel: closes it.
    HIT_NOTICE,        // A notice bubble: a tap sends it away.
    HIT_ROW,           // arg: a row of a panel in pages (-1: the panel itself).
    HIT_ROW_STEP,      // arg: row * 2, + 1 for the right half: steps a value back or forward.
    HIT_PANEL_BACK,    // A panel page's Back.
    HIT_IMPORT_FILE,   // arg: a deck file to import.
    HIT_CONFIRM_ITEM,  // arg: 0 the action, 1 Cancel.
    HIT_PICK,          // arg: a row of a list to choose from.
    HIT_EDIT_ROW,      // arg: a row of the note editor.
    HIT_EDIT_SAVE,     // The editor's Add or Save.
    HIT_SEARCH,        // Browse's search box.
    HIT_BROWSE_ROW,    // arg: a card in Browse.
    HIT_STATS_SCOPE,   // The Stats tab: the whole collection, or the chosen deck.
    HIT_STATS_RANGE,   // arg: a StatsRange.
    HIT_STATS_YEAR,    // arg: 0 the calendar's year before, 1 the next.
    HIT_SYNC_CANCEL,   // A sync's Cancel.
    HIT_SYNC_CHOICE,   // arg: a row of "Which collection to keep?".
    HIT_FLIP,          // The preview: question or answer.
} HitKind;

typedef struct {
    int x, y, w, h;
    HitKind kind;
    int arg;
} HitRegion;

void uiHitReset(void);
void uiHitAdd(int x, int y, int w, int h, HitKind kind, int arg);
// Targets added from now on are cut to between top and bottom (a list's place).
void uiHitClip(int top, int bottom);
// The topmost region at (x, y), or NULL.
const HitRegion *uiHitFind(int x, int y);
// The regions of the last frame, bottom first: for checks.
int uiHitCount(void);
const HitRegion *uiHitAt(int index);
