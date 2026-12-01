// What syncing keeps in the collection: what changed here since the last sync
// (noted by triggers, so every way of changing a card is seen), what was
// deleted, and the server's own JSON of each note type, deck and preset, so the
// parts of them KaiCards doesn't use go back as they came.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <jansson.h>

#include "collection.h"

// The kinds of things that sync, as the tables name them.
#define SYNC_CARD "c"
#define SYNC_NOTE "n"
#define SYNC_REVLOG "r"
#define SYNC_DECK "d"
#define SYNC_FILTERED "f"  // A filtered deck: only its JSON is kept, its cards are shown in their own decks.
#define SYNC_PRESET "p"
#define SYNC_NOTETYPE "t"
#define SYNC_CONFIG "o"    // The server's settings, under id 0.

enum { SYNC_GRAVE_CARD = 0, SYNC_GRAVE_NOTE = 1, SYNC_GRAVE_DECK = 2 };  // Anki's numbers.

typedef struct {
    bool linked;        // Synced at least once: changes are being noted.
    int64_t mod, scm;   // The server's marks at the last sync (milliseconds).
    int usn;            // The next change's number at the server.
    int64_t crt;        // The server's collection's creation (seconds),
    int64_t first_day;  // and the study day that is its day 0.
    int media_usn;
} SyncMarks;

// Makes the tables and triggers (colOpen calls it).
bool syncStoreInit(Collection *col);
void syncMarksGet(Collection *col, SyncMarks *out);
bool syncMarksSet(Collection *col, const SyncMarks *marks);
// Forgets the server: the next sync asks which side to keep.
bool syncStoreForget(Collection *col);
// Changes are noted (or not, while the server's are being put in).
bool syncTracking(Collection *col, bool on);

// Whether something changed here since the last sync, and when (seconds).
bool syncDirty(Collection *col, const char *kind, int64_t id, int64_t *mtime);
bool syncMarkDirty(Collection *col, const char *kind, int64_t id);
bool syncClean(Collection *col, const char *kind, int64_t id);
bool syncAnyChange(Collection *col);
// The ids of a kind that changed. Returns how many, -1 on failure; *out is malloc'd.
int syncDirtyIds(Collection *col, const char *kind, int64_t **out);

// The server's JSON of a thing (json_decref it), NULL if there's none.
json_t *syncRawGet(Collection *col, const char *kind, int64_t id);
bool syncRawPut(Collection *col, const char *kind, int64_t id, const json_t *json);
bool syncRawDelete(Collection *col, const char *kind, int64_t id);

// One number of a query, fallback if it gives none. The query may have one ? for an id.
int64_t syncQueryInt(Collection *col, const char *sql, int64_t id, int64_t fallback);
// Runs a statement with one ? for an id.
bool syncExecId(Collection *col, const char *sql, int64_t id);
