// Importing Anki's deck files: .apkg (a deck) and .colpkg (a whole
// collection), in all three of Anki's formats: collection.anki2 and .anki21
// (schema 11, note types in JSON) and collection.anki21b (schema 18, note types
// in protocol buffers, everything zstd-compressed). Notes already here (the
// same guid) are kept as they are; new ones come with their cards, their
// scheduling and review history, and their media. Runs on a thread of its own:
// the collection must not be used by anything else meanwhile.
#pragma once

#include <stdbool.h>

#include "collection.h"

typedef struct {
    int notes_added, notes_kept;  // kept: already in the collection (the same guid).
    int cards_added;
    int media_added;
    int notetypes_added;
    int decks_seen;
    char first_deck[DECK_NAME_MAX];  // A deck the cards went to, to show after.
    char error[256];
} ImportResult;

// Called now and then with how far it is (0 to 1); return false to stop.
typedef bool (*ImportProgress)(void *user, float fraction);

bool importPackage(Collection *col, const char *path, ImportProgress progress, void *user, ImportResult *out);

// A note type from Anki's schema 11 JSON (notetypeFree it, even on failure). Syncing uses it too.
typedef struct json_t json_t;
bool notetypeFromJson(json_t *m, Notetype *nt);
