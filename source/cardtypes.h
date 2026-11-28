// The records KaiCards keeps, with the meanings Anki gives them, so decks go
// in and come out unchanged: a card's type and queue, its due (a position for
// new cards, a time for learning ones, a study day for reviews), its interval
// and ease, and FSRS's memory state.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fsrs.h"

#define STEPS_MAX 12
#define PRESET_NAME_MAX 64

typedef enum {
    CARD_NEW = 0,
    CARD_LEARNING = 1,
    CARD_REVIEW = 2,
    CARD_RELEARNING = 3,
} CardType;

typedef enum {
    QUEUE_MANUALLY_BURIED = -3,
    QUEUE_SIBLING_BURIED = -2,
    QUEUE_SUSPENDED = -1,
    QUEUE_NEW = 0,
    QUEUE_LEARN = 1,      // due: seconds since 1970.
    QUEUE_REVIEW = 2,     // due: a study day (daytime.h).
    QUEUE_DAY_LEARN = 3,  // A learning step of a day or more: due a study day.
} CardQueue;

typedef struct {
    int64_t id, nid, did;
    int ord;
    int64_t mod;          // Last changed, seconds since 1970.
    int type, queue;
    int64_t due;
    int ivl;              // Days (reviews).
    int factor;           // Ease in permille: 2500 is 2.5.
    int reps, lapses;
    int left;             // Learning steps left.
    int flags;            // Anki's flag colors, 0 none.
    bool has_memory;      // FSRS's state is known.
    float stability, difficulty;
    int64_t last_review;  // The study day of its last review, -1 unknown.
} Card;

typedef struct {
    int64_t id;
    char name[PRESET_NAME_MAX];
    int new_per_day, reviews_per_day;
    float learn_steps[STEPS_MAX];  // Minutes.
    int learn_count;
    float relearn_steps[STEPS_MAX];
    int relearn_count;
    int graduating_ivl, easy_ivl;  // Days (SM-2).
    float starting_ease, easy_bonus, hard_multiplier, interval_modifier, lapse_multiplier;
    int minimum_lapse_ivl, maximum_ivl;
    int leech_threshold;
    bool leech_suspend;            // A leech is suspended (else only tagged).
    bool fsrs;
    float desired_retention;
    float weights[FSRS_PARAMS];
    int weight_count;              // 0: FSRS's defaults.
    bool new_random;               // New cards in random order, else in the order added.
    bool bury_new, bury_reviews;   // Siblings wait for the next day.
} Preset;

void presetDefaults(Preset *p);
// Steps as typed ("1m 10m 1h 2d"): false, nothing changed, if a part can't be read.
bool presetParseSteps(const char *text, float *steps, int *count);
void presetFormatSteps(const float *steps, int count, char *out, int size);
