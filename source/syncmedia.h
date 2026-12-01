// Pictures and sounds, synced after the cards: a port of rslib/src/sync/media's
// client. Files are named as the decks name them; here they keep KaiCards'
// ASCII file names (colMediaAdd). KaiCards never deletes a deck's media, so only
// new files are sent.
#pragma once

#include "collection.h"
#include "synchttp.h"
#include "syncrun.h"

typedef enum { SYNC_MEDIA_SAME, SYNC_MEDIA_CHANGED, SYNC_MEDIA_FAILED } SyncMediaResult;

// server_usn: the server's number, from its meta. error: English, for T().
SyncMediaResult syncMedia(Collection *col, SyncHttp *h, int server_usn, SyncProgress *progress, const char **error);
// Says which server (its address and user) the next sync is with: another's list of files isn't this one's.
void syncMediaServer(Collection *col, const char *server);
// Whether the server takes a file of that name: not too long, no folders, its accents composed (NFC).
bool syncMediaNameOk(const char *name);
