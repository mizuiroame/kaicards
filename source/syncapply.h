// The server's changes put into the collection, and the ones made here
// gathered to send: the two halves of a normal sync (syncrun.h), ported from
// Anki's rslib/src/sync/collection. All of it runs inside the sync's
// transaction, with syncTracking off.
#pragma once

#include <stdbool.h>

#include <jansson.h>

#include "collection.h"
#include "syncjson.h"

#define SYNC_CHUNK 250  // Records in one request, as Anki sends them.

typedef enum {
    SYNC_APPLY_OK,
    SYNC_APPLY_FAILED,   // The card couldn't be written, or the server's answer made no sense.
    SYNC_APPLY_SCHEMA,   // A note type's fields changed: only a full sync can follow.
} SyncApply;

// Empties the collection (its media stays): a full download fills it again.
bool syncWipe(Collection *col);

// Deletions made here, up to SYNC_CHUNK of them, taken off the list. NULL when there are no more.
json_t *syncTakeGraves(Collection *col);
bool syncApplyGraves(Collection *col, const json_t *graves);

// Note types, decks, presets and tags changed here. NULL on failure.
json_t *syncGatherChanges(Collection *col, const SyncStamp *stamp);
// The server's; sent is what syncGatherChanges gave. Updates stamp and the marks' first day from its settings.
SyncApply syncApplyChanges(Collection *col, const json_t *remote, const json_t *sent, SyncStamp *stamp);

// Notes, cards and reviews changed here, up to SYNC_CHUNK, taken off the list ("done" when none are left).
json_t *syncTakeChunk(Collection *col, const SyncStamp *stamp);
SyncApply syncApplyChunk(Collection *col, const json_t *chunk, const SyncStamp *stamp);

// After the last chunk: the last review's day of the cards that came without it.
bool syncFinishCards(Collection *col);
// The counts both sides must agree on.
json_t *syncCounts(Collection *col);
