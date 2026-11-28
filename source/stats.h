// The Stats tab's numbers, for the whole collection or one deck with its
// subdecks: today's study, the cards by state, the reviews due in the next
// days, the reviews done in the last days, and how often reviews were
// remembered.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "collection.h"

#define STATS_DAYS 30

typedef struct {
    int64_t deck;          // 0: the whole collection.
    int today_cards, today_seconds, today_again, today_learn, today_review;
    int new_cards, learning, young, mature, suspended, total;  // young: interval under 21 days.
    int forecast[STATS_DAYS];  // Reviews due on each of the next days (0: today, with the overdue).
    int history[STATS_DAYS];   // Reviews done each day, STATS_DAYS - 1 being today.
    int month_reviews, month_passed;  // Reviews of review cards in the last 30 days, and those not failed.
} Stats;

bool statsLoad(Collection *col, int64_t deck, int64_t now, Stats *out);
