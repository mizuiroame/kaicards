// KaiCards' records as the sync protocol's JSON (Anki's schema 11), and back.
// A record the server sent before is written over the JSON kept from it
// (syncstore.h), changing only what KaiCards keeps.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <jansson.h>

#include "collection.h"

typedef struct {
    int usn;            // The number put on what's sent.
    int64_t first_day;  // The study day that is the server's day 0.
    int64_t today;      // Today's study day.
    int64_t now;        // Seconds since 1970.
} SyncStamp;

// --- To the server. NULL on failure; json_decref them. ---
json_t *syncNotetypeJson(Collection *col, int64_t id, const SyncStamp *stamp);
json_t *syncDeckJson(Collection *col, int64_t id, const SyncStamp *stamp);
json_t *syncPresetJson(Collection *col, int64_t id, const SyncStamp *stamp);
json_t *syncNoteJson(Collection *col, int64_t id, const SyncStamp *stamp);
json_t *syncCardJson(Collection *col, int64_t id, const SyncStamp *stamp);
json_t *syncRevlogJson(Collection *col, int64_t id, const SyncStamp *stamp);
// The settings a collection uploaded whole has: the server's last ones, or Anki's.
json_t *syncConfigJson(Collection *col, int64_t crt, const SyncStamp *stamp);

// --- From the server. ---
void syncPresetFromJson(const json_t *json, Preset *out);
// The study day that is day 0 of a collection created at crt with those settings.
int64_t syncFirstDay(const json_t *config, int64_t crt, int rollover);
// A due as Anki keeps it, for a card of that type, and as KaiCards does.
int64_t syncDueIn(int type, int64_t due, int64_t first_day);
int64_t syncDueOut(int type, int64_t due, int64_t first_day);
// Minutes west of UTC at a time, as Anki counts them.
int syncMinutesWest(int64_t unix_secs);

// Small readers: a member's number or text, the fallback if it isn't one (or is out of reach).
int64_t syncNumber(const json_t *obj, const char *key, int64_t fallback);
const char *syncText(const json_t *obj, const char *key);
