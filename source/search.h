// Browse's search, a part of Anki's: words (in any field), "quoted words",
// -word (not), deck:Name (with its subdecks; * matches anything), tag:name,
// note:Type, card:Name or card:2, is:new / learn / review / due / suspended /
// buried, flag:1 to 7, and prop:ivl>10 style comparisons are not here.
// Words are matched without case (ASCII). The SQL is built here, pure and
// tested; searchCards runs it.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "collection.h"

#define SEARCH_MAX_RESULTS 2000

typedef struct {
    int64_t cid, nid;
    char sort[120];   // The note's sort field, as text.
    char card[64];    // The card's template name ("Card 1", "Cloze 2").
    char deck[120];
    int type, queue;
    int64_t due;
    int ivl;
    int flags;
} BrowseRow;

// The WHERE clause for query over "cards c JOIN notes n" (deck names from a decks d join), into out.
// today is the study day (for is:due). False if it doesn't fit.
bool searchWhere(const char *query, int64_t today, char *out, size_t size);
// The cards matching query, sorted by their notes' sort field. Returns how many; *out is malloc'd.
int searchCards(Collection *col, const char *query, int64_t today, BrowseRow **out);
// A card's due, as Browse shows it: "New #12", "2026-12-03", "(suspended)" and the like.
void searchFormatDue(const BrowseRow *r, int64_t today, int rollover, char *out, size_t size);
