// The sync server chosen in Settings > Sync, kept in sync.txt next to the
// settings: its address, the user and the server's token. The password is
// never kept.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "syncaddr.h"
#include "synchttp.h"

#define SYNC_USER_MAX 128

typedef struct {
    char address[SYNC_ADDRESS_MAX];  // As syncAddressRead gives it, "" none.
    char user[SYNC_USER_MAX];
    char key[SYNC_KEY_MAX];          // The server's token, "" when signed out.
    bool check_certificate;
    bool at_start;                   // Syncs when KaiCards opens.
    long long last;                  // The last sync that went through (seconds since 1970), 0 none.
} SyncPrefs;

void syncPrefsDefaults(SyncPrefs *p);
// Reads the file over the defaults; a line it can't use is skipped (an address must be one syncAddressRead takes).
void syncPrefsLoad(SyncPrefs *p, const char *file);
bool syncPrefsSave(const SyncPrefs *p, const char *file);
// A new address: the token of the old one isn't sent to it, and its certificate is checked.
void syncPrefsSetAddress(SyncPrefs *p, const char *address);
void syncPrefsSignOut(SyncPrefs *p);
// Whether there's a server to sync with.
bool syncPrefsReady(const SyncPrefs *p);
