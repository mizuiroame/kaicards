// A study session, as Anki's: the cards due today in a deck and its
// subdecks, within each deck's daily limits (new cards and reviews), learning
// cards when their step is up, new cards spread among the reviews. Answers go
// through sched.h; each one is logged, can be undone, and counts toward
// today's limits. Also the counts the deck list shows.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "collection.h"
#include "sched.h"

#define STUDY_UNDO_MAX 20
#define STUDY_SIBLINGS_MAX 16

typedef struct {
    int new_count, learn_count, review_count;
} DeckCounts;

typedef enum { STUDY_NEW, STUDY_LEARN, STUDY_REVIEW } StudyKind;

typedef struct {
    Card before;          // The card as it was.
    int64_t revlog_id;
    int64_t buried[STUDY_SIBLINGS_MAX];  // Siblings it buried, and the queues they had.
    int buried_queue[STUDY_SIBLINGS_MAX];
    int buried_count;
    StudyKind kind;
    bool leech_suspended;
} StudyUndo;

typedef struct {
    Collection *col;
    int64_t did;
    int64_t today;
    int64_t *new_ids, *review_ids;
    int new_count, new_at, review_count, review_at;
    int since_new;        // Reviews shown since the last new card.
    StudyUndo undo[STUDY_UNDO_MAX];
    int undo_count;
    int64_t redo_first;   // An undone card, shown next.
    int studied;          // Answers this session.
} StudySession;

// The counts of every deck (in the order given), each with its subdecks, within the limits.
bool studyDeckCounts(Collection *col, const Deck *decks, int count, int64_t now, DeckCounts *out);

// Puts buried cards back when a new study day has started since the last time.
void studyUnburyIfNewDay(Collection *col, int64_t now);

bool studyStart(StudySession *s, Collection *col, int64_t did, int64_t now);
void studyFree(StudySession *s);
// The next card to show, or false when the deck is done for now.
bool studyNext(StudySession *s, int64_t now, Card *out, StudyKind *kind);
// What's left: new, learning, review (as the reviewer's counts show them).
DeckCounts studyRemaining(StudySession *s, int64_t now);
// The context sched.h needs for a card: its deck's options.
bool studyContext(Collection *col, const Card *card, int64_t now, Preset *preset, SchedContext *ctx);
// Answers the card with rating (1 Again to 4 Easy), after ms of thinking. False if it couldn't be saved.
bool studyAnswer(StudySession *s, const Card *card, StudyKind kind, int rating, int ms, int64_t now, bool *leech);
// Takes back the last answer: the card is shown again next. False if there is none.
bool studyUndo(StudySession *s, int64_t *card_id);

// The card shown (taken from its list by studyNext) goes back to be shown again: before an undo.
void studyPutBack(StudySession *s, StudyKind kind);
// A note was deleted: its answers can't be undone any more.
void studyForgetNote(StudySession *s, int64_t nid);

// Suspends (or unsuspends) a card, or buries it until tomorrow.
bool studySetSuspended(Collection *col, int64_t cid, bool suspended);
bool studyBury(Collection *col, int64_t cid);
// When the next learning card of a deck tree is due (seconds), 0 if none today.
int64_t studyNextLearning(StudySession *s, int64_t now);

// Today's numbers for the deck list's line: cards studied and seconds spent.
void studyToday(Collection *col, int64_t now, int *cards, int *seconds);
