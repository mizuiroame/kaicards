// FSRS-6, the Free Spaced Repetition Scheduler that Anki uses: how well a card
// is remembered (stability S in days, difficulty D from 1 to 10) and when it
// should come back. A port of the formulas in fsrs-rs (Open Spaced
// Repetition, BSD 3-Clause; third_party/fsrs-rs-BSD-3-Clause.txt). Pure math,
// tested on the PC; the optimizer that fits the parameters to a review
// history isn't here: KaiCards uses the defaults or the parameters a deck brought.
#pragma once

#include <stdbool.h>

#define FSRS_PARAMS 21
#define FSRS_S_MIN 0.0001f
#define FSRS_S_MAX 36500.0f

typedef struct {
    float stability;
    float difficulty;
} FsrsState;

// The four ratings, as Anki numbers them.
enum { FSRS_AGAIN = 1, FSRS_HARD = 2, FSRS_GOOD = 3, FSRS_EASY = 4 };

extern const float FSRS_DEFAULTS[FSRS_PARAMS];

// Fills w (FSRS_PARAMS) from count given parameters: 0 (the defaults), 17
// (FSRS-4.5), 19 (FSRS-5) or 21 (FSRS-6), as fsrs-rs converts them. False for any other count.
bool fsrsParameters(const float *given, int count, float *w);

// The chance of recalling a card of stability s, days after its last review.
float fsrsRetrievability(const float *w, float days, float s);
// The interval (days, not rounded) at which recall falls to retention.
float fsrsInterval(const float *w, float s, float retention);
// The state after a rating, from none (a new card: has_state false) or from state, days after its last review.
FsrsState fsrsNext(const float *w, bool has_state, FsrsState state, float days, int rating);
// A state for a card scheduled by SM-2 (ease as 2.5, interval in days), as Anki makes one when FSRS is turned on.
FsrsState fsrsFromSm2(const float *w, float ease, float interval, float retention);
