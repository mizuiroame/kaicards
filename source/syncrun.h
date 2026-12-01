// Syncing with an Anki sync server (anki --syncserver): a port of the client
// half of rslib/src/sync (AGPL 3.0). Normal syncs exchange what changed since
// the last; when the two sides can't be joined, a full one keeps one side. Runs
// on a thread of its own: nothing else may use the collection meanwhile.
#pragma once

#include <stdbool.h>

#include "collection.h"
#include "synchttp.h"

typedef enum {
    SYNC_AUTO,      // Whatever is needed; stops at SYNC_CHOOSE if one side must be kept.
    SYNC_UPLOAD,    // This console's collection replaces the server's.
    SYNC_DOWNLOAD,  // The server's replaces this console's.
} SyncMode;

typedef enum {
    SYNC_DONE,
    SYNC_NOTHING,    // Both sides were the same already.
    SYNC_CHOOSE,     // One side must be kept: may_upload, may_download.
    SYNC_SIGN_IN,    // The server doesn't take the token any more.
    SYNC_FAILED,     // error says why; nothing here changed.
    SYNC_CANCELLED,
} SyncState;

typedef enum { SYNC_STAGE_CONNECT, SYNC_STAGE_CARDS, SYNC_STAGE_MEDIA } SyncStage;

// Read by the screen while the sync runs.
typedef struct {
    volatile SyncStage stage;
    volatile int sent, received;  // Cards, notes and reviews; or media files.
    volatile float progress;      // Of a whole collection being sent, 0 to 1.
    volatile bool cancel;         // Set to stop it.
} SyncProgress;

typedef struct {
    SyncState state;
    bool may_upload, may_download;
    int sent, received;          // Cards, notes and reviews exchanged by a normal sync.
    bool collection_changed;     // Decks and cards are to be read again.
    const char *error;           // English, for T(), NULL if none.
    char detail[NET_ERROR_MAX];  // The network's or the server's own words, "" if none.
    const char *media_error;     // The cards synced but their media didn't, why; NULL if they did.
    int rollover;                // The hour a study day starts now.
} SyncResult;

// The server's token for a user: the password isn't kept. SYNC_SIGN_IN if it's wrong.
SyncState syncSignIn(SyncHttp *h, const char *user, const char *password, char *key, size_t key_size,
                     SyncResult *result);
void syncRun(Collection *col, SyncHttp *h, SyncMode mode, SyncProgress *progress, SyncResult *result);
