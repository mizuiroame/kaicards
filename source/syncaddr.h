// The sync server's address, as typed and as used. Pure, tested on the PC.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define SYNC_ADDRESS_MAX 256

typedef enum {
    SYNC_ADDRESS_OK,
    SYNC_ADDRESS_BAD,      // Not an http or https address.
    SYNC_ADDRESS_ANKIWEB,  // AnkiWeb, whose terms only allow Anki's own apps.
} SyncAddress;

// "nas:8080" into "http://nas:8080/" (its path ending in a slash, as Anki's clients have it).
SyncAddress syncAddressRead(const char *typed, char *out, size_t size);
// Whether passwords and cards travel unencrypted to it.
bool syncAddressIsPlain(const char *address);
