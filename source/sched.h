// What each answer button does to a card, as Anki's v3 scheduler does it
// (rslib/src/scheduler/states, AGPL-3.0, ported): learning and relearning
// steps, then SM-2 (ease and interval) or FSRS-6 (fsrs.h) for reviews, with
// the same spread ("fuzz") so cards learned together don't all come back on
// one day. Pure logic, tested on the PC.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "cardtypes.h"

#define SCHED_LEARN_AHEAD_SECS (20 * 60)  // Learning cards due this soon may be shown early.

typedef struct {
    int64_t now;     // Seconds since 1970.
    int64_t today;   // The study day (daytime.h).
    int64_t next_day_start;  // When tomorrow starts (seconds): learning steps past it wait a day.
    const Preset *preset;
} SchedContext;

// A card after one answer, and what it shows on its button.
typedef struct {
    Card card;
    int64_t secs;        // Until it's due again: under a day it's a learning step.
    int days;            // Its new interval, for review cards (0 while learning).
    bool leech;          // Its lapses reached the leech threshold now.
} SchedOutcome;

// The four outcomes of a card (index rating - 1).
void schedNextStates(const Card *card, const SchedContext *ctx, SchedOutcome out[4]);
// The text above a button: "<1m", "10m", "1d", "3.5mo", "1.2y".
void schedFormatInterval(const SchedOutcome *o, char *out, int size);
// The revlog's type for an answer to this card: 0 learn, 1 review, 2 relearn.
int schedReviewKind(const Card *card);
// A fuzz factor in [0, 1): the same for a card and its number of reviews (as Anki seeds it).
float schedFuzzFactor(int64_t card_id, int reps);
// The bounds within which fuzz moves an interval, kept inside minimum and maximum.
void schedFuzzBounds(float interval, int minimum, int maximum, int *lower, int *upper);
