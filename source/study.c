// SPDX-License-Identifier: AGPL-3.0-or-later
#include "study.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "daytime.h"
#include "sqlite3.h"

#define TREE_MAX 1024
#define IN_LIST_MAX (TREE_MAX * 21 + 8)

// --- Deck trees and limits ---

typedef struct {
    const Deck *decks;
    int count;
    int *parent;           // Index of each deck's parent, -1 for a top deck.
    int *new_left, *rev_left;  // Today's limits left, per deck.
    int *new_avail, *rev_avail, *learn;
} Tree;

static bool isUnder(const char *name, const char *root)
{
    size_t n = strlen(root);
    return strncasecmp(name, root, n) == 0 && name[n] == ':' && name[n + 1] == ':';
}

static int findDeck(const Tree *t, int64_t id)
{
    for (int i = 0; i < t->count; i++)
        if (t->decks[i].id == id)
            return i;
    return -1;
}

static int64_t today(Collection *col, int64_t now)
{
    return dayNumber(now, col->rollover);
}

static void countBy(Collection *col, const char *sql, int64_t a, int64_t b, const Tree *t, int *out)
{
    sqlite3_stmt *st = colPrepare(col, sql);
    if (!st)
        return;
    sqlite3_bind_int64(st, 1, a);
    if (strchr(sql, '?') != strrchr(sql, '?'))
        sqlite3_bind_int64(st, 2, b);
    while (sqlite3_step(st) == SQLITE_ROW) {
        int i = findDeck(t, sqlite3_column_int64(st, 0));
        if (i >= 0)
            out[i] += sqlite3_column_int(st, 1);
    }
    sqlite3_finalize(st);
}

static bool treeBuild(Collection *col, const Deck *decks, int count, int64_t now, Tree *t)
{
    memset(t, 0, sizeof(*t));
    t->decks = decks;
    t->count = count;
    int *all = calloc((size_t)count * 6 + 1, sizeof(int));
    if (!all)
        return false;
    t->parent = all;
    t->new_left = all + count;
    t->rev_left = all + 2 * count;
    t->new_avail = all + 3 * count;
    t->rev_avail = all + 4 * count;
    t->learn = all + 5 * count;
    int64_t day = today(col, now), next_day = dayStart(day + 1, col->rollover);
    Preset *presets = NULL;
    int preset_count = colPresets(col, &presets);
    for (int i = 0; i < count; i++) {
        t->parent[i] = -1;
        for (int j = i - 1; j >= 0; j--)  // The nearest deck before it that it's under.
            if (isUnder(decks[i].name, decks[j].name) && deckLevels(decks[j].name) == deckLevels(decks[i].name) - 1) {
                t->parent[i] = j;
                break;
            }
        Preset p;
        presetDefaults(&p);
        for (int k = 0; k < preset_count; k++)
            if (presets[k].id == decks[i].preset)
                p = presets[k];
        t->new_left[i] = p.new_per_day;
        t->rev_left[i] = p.reviews_per_day;
    }
    free(presets);
    sqlite3_stmt *st = colPrepare(col, "SELECT did, new_done, rev_done FROM daily WHERE day = ?");
    if (st) {
        sqlite3_bind_int64(st, 1, day);
        while (sqlite3_step(st) == SQLITE_ROW) {
            int i = findDeck(t, sqlite3_column_int64(st, 0));
            if (i >= 0) {
                t->new_left[i] -= sqlite3_column_int(st, 1);
                t->rev_left[i] -= sqlite3_column_int(st, 2);
            }
        }
        sqlite3_finalize(st);
    }
    for (int i = 0; i < count; i++) {
        t->new_left[i] = t->new_left[i] < 0 ? 0 : t->new_left[i];
        t->rev_left[i] = t->rev_left[i] < 0 ? 0 : t->rev_left[i];
    }
    countBy(col, "SELECT did, count(*) FROM cards WHERE queue = 0 GROUP BY did", 0, 0, t, t->new_avail);
    countBy(col, "SELECT did, count(*) FROM cards WHERE queue = 2 AND due <= ? GROUP BY did", day, 0, t, t->rev_avail);
    countBy(col, "SELECT did, count(*) FROM cards WHERE (queue = 1 AND due < ?) OR (queue = 3 AND due <= ?) GROUP BY did",
            next_day, day, t, t->learn);
    return true;
}

static void treeFree(Tree *t)
{
    free(t->parent);
    t->parent = NULL;
}

// How many of avail cards of deck j can be taken when studying root: as many as every limit from j up to root allows.
static int takeable(const Tree *t, const int *left, int j, int root, int avail)
{
    int take = avail;
    for (int k = j; k >= 0; k = t->parent[k]) {
        take = take < left[k] ? take : left[k];
        if (k == root)
            break;
    }
    return take < 0 ? 0 : take;
}

static void spend(const Tree *t, int *left, int j, int root, int n)
{
    for (int k = j; k >= 0; k = t->parent[k]) {
        left[k] -= n;
        if (k == root)
            break;
    }
}

// The decks of root's tree, in order: root, then its subdecks.
static int treeOf(const Tree *t, int root, int *out, int max)
{
    int n = 0;
    out[n++] = root;
    for (int j = root + 1; j < t->count && n < max && isUnder(t->decks[j].name, t->decks[root].name); j++)
        out[n++] = j;
    return n;
}

static DeckCounts countsOf(const Tree *t, int root, int *scratch_new, int *scratch_rev)
{
    DeckCounts c = {0};
    memcpy(scratch_new, t->new_left, (size_t)t->count * sizeof(int));
    memcpy(scratch_rev, t->rev_left, (size_t)t->count * sizeof(int));
    for (int j = root; j < t->count; j++) {
        if (j != root && !isUnder(t->decks[j].name, t->decks[root].name))
            break;
        int take = takeable(t, scratch_new, j, root, t->new_avail[j]);
        spend(t, scratch_new, j, root, take);
        c.new_count += take;
        take = takeable(t, scratch_rev, j, root, t->rev_avail[j]);
        spend(t, scratch_rev, j, root, take);
        c.review_count += take;
        c.learn_count += t->learn[j];
    }
    return c;
}

bool studyDeckCounts(Collection *col, const Deck *decks, int count, int64_t now, DeckCounts *out)
{
    Tree t;
    if (!treeBuild(col, decks, count, now, &t))
        return false;
    int *scratch = malloc((size_t)(count * 2 + 1) * sizeof(int));
    if (!scratch) {
        treeFree(&t);
        return false;
    }
    for (int i = 0; i < count; i++)
        out[i] = countsOf(&t, i, scratch, scratch + count);
    free(scratch);
    treeFree(&t);
    return true;
}

void studyUnburyIfNewDay(Collection *col, int64_t now)
{
    int64_t day = today(col, now);
    if (colMetaInt(col, "unburied", -1) == day)
        return;
    // Learning cards go back by their due: a time (a step today) or a study day (a step of days).
    colExec(col, "UPDATE cards SET queue = CASE type WHEN 0 THEN 0 WHEN 2 THEN 2 ELSE"
                 " (CASE WHEN due < 1000000000 THEN 3 ELSE 1 END) END WHERE queue IN (-2, -3)");
    colSetMetaInt(col, "unburied", day);
}

// --- A session ---

static char g_in_list[IN_LIST_MAX];  // "did IN (...)" of the session's tree.

static void buildInList(const int64_t *ids, int n)
{
    size_t used = (size_t)snprintf(g_in_list, sizeof(g_in_list), "did IN (");
    for (int i = 0; i < n && used + 24 < sizeof(g_in_list); i++)
        used += (size_t)snprintf(g_in_list + used, sizeof(g_in_list) - used, "%s%lld", i ? "," : "", (long long)ids[i]);
    snprintf(g_in_list + used, sizeof(g_in_list) - used, ")");
}

static bool appendIds(int64_t **list, int *count, int *cap, int64_t id)
{
    if (*count == *cap) {
        int grown_cap = *cap ? *cap * 2 : 64;
        int64_t *grown = realloc(*list, (size_t)grown_cap * sizeof(int64_t));
        if (!grown)
            return false;
        *list = grown;
        *cap = grown_cap;
    }
    (*list)[(*count)++] = id;
    return true;
}

static void gather(StudySession *s, const Tree *t, int root, const int *members, int n)
{
    int *new_left = malloc((size_t)t->count * sizeof(int)), *rev_left = malloc((size_t)t->count * sizeof(int));
    if (!new_left || !rev_left) {
        free(new_left);
        free(rev_left);
        return;
    }
    memcpy(new_left, t->new_left, (size_t)t->count * sizeof(int));
    memcpy(rev_left, t->rev_left, (size_t)t->count * sizeof(int));
    int new_cap = 0, rev_cap = 0;
    for (int m = 0; m < n; m++) {
        int j = members[m];
        Preset p;
        if (!colPresetGet(s->col, t->decks[j].preset, &p))
            presetDefaults(&p);
        int take = takeable(t, new_left, j, root, t->new_avail[j]);
        if (take > 0) {
            sqlite3_stmt *st = colPrepare(s->col, p.new_random
                                                      ? "SELECT id FROM cards WHERE did = ? AND queue = 0 ORDER BY random() LIMIT ?"
                                                      : "SELECT id FROM cards WHERE did = ? AND queue = 0 ORDER BY due, ord LIMIT ?");
            if (st) {
                sqlite3_bind_int64(st, 1, t->decks[j].id);
                sqlite3_bind_int(st, 2, take);
                while (sqlite3_step(st) == SQLITE_ROW)
                    appendIds(&s->new_ids, &s->new_count, &new_cap, sqlite3_column_int64(st, 0));
                sqlite3_finalize(st);
            }
            spend(t, new_left, j, root, take);
        }
        take = takeable(t, rev_left, j, root, t->rev_avail[j]);
        if (take > 0) {
            sqlite3_stmt *st = colPrepare(s->col, "SELECT id FROM cards WHERE did = ? AND queue = 2 AND due <= ?"
                                                  " ORDER BY due, (id * 7919) % 104729 LIMIT ?");
            if (st) {
                sqlite3_bind_int64(st, 1, t->decks[j].id);
                sqlite3_bind_int64(st, 2, s->today);
                sqlite3_bind_int(st, 3, take);
                while (sqlite3_step(st) == SQLITE_ROW)
                    appendIds(&s->review_ids, &s->review_count, &rev_cap, sqlite3_column_int64(st, 0));
                sqlite3_finalize(st);
            }
            spend(t, rev_left, j, root, take);
        }
    }
    free(new_left);
    free(rev_left);
}

bool studyStart(StudySession *s, Collection *col, int64_t did, int64_t now)
{
    memset(s, 0, sizeof(*s));
    s->col = col;
    s->did = did;
    s->today = today(col, now);
    studyUnburyIfNewDay(col, now);
    Deck *decks = NULL;
    int count = colDecks(col, &decks);
    Tree t;
    if (!count || !treeBuild(col, decks, count, now, &t)) {
        free(decks);
        return false;
    }
    int root = findDeck(&t, did);
    bool ok = root >= 0;
    if (ok) {
        int members[TREE_MAX];
        int n = treeOf(&t, root, members, TREE_MAX);
        int64_t ids[TREE_MAX];
        for (int i = 0; i < n; i++)
            ids[i] = t.decks[members[i]].id;
        buildInList(ids, n);
        gather(s, &t, root, members, n);
    }
    treeFree(&t);
    free(decks);
    return ok;
}

void studyFree(StudySession *s)
{
    free(s->new_ids);
    free(s->review_ids);
    s->new_ids = s->review_ids = NULL;
}

static bool learningCard(StudySession *s, int64_t until, Card *out)
{
    char sql[IN_LIST_MAX + 160];
    snprintf(sql, sizeof(sql),
             "SELECT id FROM cards WHERE %s AND ((queue = 1 AND due <= ?) OR (queue = 3 AND due <= ?))"
             " ORDER BY queue = 3, due LIMIT 1",
             g_in_list);
    sqlite3_stmt *st = colPrepare(s->col, sql);
    if (!st)
        return false;
    sqlite3_bind_int64(st, 1, until);
    sqlite3_bind_int64(st, 2, s->today);
    int64_t id = sqlite3_step(st) == SQLITE_ROW ? sqlite3_column_int64(st, 0) : 0;
    sqlite3_finalize(st);
    return id && colCardGet(s->col, id, out);
}

// The next card of a list still in the queue it was taken from.
static bool fromList(StudySession *s, const int64_t *ids, int count, int *at, int queue, Card *out)
{
    while (*at < count) {
        int64_t id = ids[(*at)++];
        if (colCardGet(s->col, id, out) && out->queue == queue)
            return true;
    }
    return false;
}

static bool pickNew(StudySession *s)
{
    int new_left = s->new_count - s->new_at, rev_left = s->review_count - s->review_at;
    if (new_left <= 0)
        return false;
    if (rev_left <= 0)
        return true;
    int every = rev_left / new_left;  // New cards spread evenly through the reviews.
    return s->since_new >= every;
}

bool studyNext(StudySession *s, int64_t now, Card *out, StudyKind *kind)
{
    if (s->redo_first) {
        int64_t id = s->redo_first;
        s->redo_first = 0;
        if (colCardGet(s->col, id, out)) {
            *kind = out->type == CARD_NEW ? STUDY_NEW : out->queue == QUEUE_REVIEW ? STUDY_REVIEW : STUDY_LEARN;
            return true;
        }
    }
    if (learningCard(s, now, out)) {
        *kind = STUDY_LEARN;
        return true;
    }
    for (int tries = 0; tries < 2; tries++) {
        bool want_new = pickNew(s) != (tries == 1);
        if (want_new && fromList(s, s->new_ids, s->new_count, &s->new_at, QUEUE_NEW, out)) {
            s->since_new = 0;
            *kind = STUDY_NEW;
            return true;
        }
        if (!want_new && fromList(s, s->review_ids, s->review_count, &s->review_at, QUEUE_REVIEW, out)) {
            s->since_new++;
            *kind = STUDY_REVIEW;
            return true;
        }
    }
    if (learningCard(s, now + SCHED_LEARN_AHEAD_SECS, out)) {  // Nothing else: a step due soon.
        *kind = STUDY_LEARN;
        return true;
    }
    return false;
}

DeckCounts studyRemaining(StudySession *s, int64_t now)
{
    DeckCounts c = {0};
    c.new_count = s->new_count - s->new_at;
    c.review_count = s->review_count - s->review_at;
    char sql[IN_LIST_MAX + 160];
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM cards WHERE %s AND ((queue = 1 AND due < ?) OR (queue = 3 AND due <= ?))",
             g_in_list);
    sqlite3_stmt *st = colPrepare(s->col, sql);
    if (st) {
        sqlite3_bind_int64(st, 1, dayStart(s->today + 1, s->col->rollover));
        sqlite3_bind_int64(st, 2, s->today);
        if (sqlite3_step(st) == SQLITE_ROW)
            c.learn_count = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    (void)now;
    return c;
}

bool studyContext(Collection *col, const Card *card, int64_t now, Preset *preset, SchedContext *ctx)
{
    Deck d;
    if (!colDeckGet(col, card->did, &d) || !colPresetGet(col, d.preset, preset))
        presetDefaults(preset);
    ctx->now = now;
    ctx->today = today(col, now);
    ctx->next_day_start = dayStart(ctx->today + 1, col->rollover);
    ctx->preset = preset;
    return true;
}

// Today's counts of a deck and its parents go up (or down, for an undo) by one.
static void countAnswer(Collection *col, int64_t did, int64_t day, bool is_new, bool is_review, int delta)
{
    if (!is_new && !is_review)
        return;
    Deck d;
    if (!colDeckGet(col, did, &d))
        return;
    char name[DECK_NAME_MAX];
    snprintf(name, sizeof(name), "%s", d.name);
    for (;;) {
        sqlite3_stmt *st = colPrepare(col, "SELECT id FROM decks WHERE name = ?");
        int64_t id = 0;
        if (st) {
            sqlite3_bind_text(st, 1, name, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(st) == SQLITE_ROW)
                id = sqlite3_column_int64(st, 0);
            sqlite3_finalize(st);
        }
        if (id) {
            st = colPrepare(col, is_new ? "INSERT INTO daily(did, day, new_done) VALUES(?, ?, ?)"
                                          " ON CONFLICT(did, day) DO UPDATE SET new_done = max(0, new_done + excluded.new_done)"
                                        : "INSERT INTO daily(did, day, rev_done) VALUES(?, ?, ?)"
                                          " ON CONFLICT(did, day) DO UPDATE SET rev_done = max(0, rev_done + excluded.rev_done)");
            if (st) {
                sqlite3_bind_int64(st, 1, id);
                sqlite3_bind_int64(st, 2, day);
                sqlite3_bind_int(st, 3, delta);
                sqlite3_step(st);
                sqlite3_finalize(st);
            }
        }
        char *cut = strstr(name, "::") ? (char *)deckLeaf(name) - 2 : NULL;
        if (!cut)
            break;
        *cut = 0;
    }
}

static void burySiblings(StudySession *s, const Card *card, const Preset *p, StudyUndo *u)
{
    if (!p->bury_new && !p->bury_reviews)
        return;
    sqlite3_stmt *st = colPrepare(s->col, "SELECT id, queue FROM cards WHERE nid = ? AND id != ?"
                                          " AND ((queue = 0 AND ?) OR (queue = 2 AND due <= ? AND ?))");
    if (!st)
        return;
    sqlite3_bind_int64(st, 1, card->nid);
    sqlite3_bind_int64(st, 2, card->id);
    sqlite3_bind_int(st, 3, p->bury_new);
    sqlite3_bind_int64(st, 4, s->today);
    sqlite3_bind_int(st, 5, p->bury_reviews);
    while (sqlite3_step(st) == SQLITE_ROW && u->buried_count < STUDY_SIBLINGS_MAX) {
        u->buried[u->buried_count] = sqlite3_column_int64(st, 0);
        u->buried_queue[u->buried_count++] = sqlite3_column_int(st, 1);
    }
    sqlite3_finalize(st);
    for (int i = 0; i < u->buried_count; i++) {
        char sql[128];
        snprintf(sql, sizeof(sql), "UPDATE cards SET queue = -2 WHERE id = %lld", (long long)u->buried[i]);
        colExec(s->col, sql);
    }
}

// The review log's interval: days, or minus the seconds of a learning step.
static int logInterval(const Card *c, int64_t secs_if_learning)
{
    if (c->queue == QUEUE_REVIEW || c->type == CARD_REVIEW)
        return c->ivl;
    if (c->type == CARD_NEW)
        return 0;
    return -(int)(secs_if_learning > 0 ? secs_if_learning : 60);
}

bool studyAnswer(StudySession *s, const Card *card, StudyKind kind, int rating, int ms, int64_t now, bool *leech)
{
    Preset preset;
    SchedContext ctx;
    studyContext(s->col, card, now, &preset, &ctx);
    SchedOutcome outs[4];
    schedNextStates(card, &ctx, outs);
    SchedOutcome *o = &outs[rating - 1];
    StudyUndo u = {0};
    u.before = *card;
    u.kind = kind;
    if (!colExec(s->col, "SAVEPOINT answer"))
        return false;
    bool suspend = o->leech && preset.leech_suspend;
    if (suspend)
        o->card.queue = QUEUE_SUSPENDED;
    u.leech_suspended = suspend;
    bool ok = colCardSave(s->col, &o->card);
    int64_t last_secs = card->queue == QUEUE_LEARN ? 600 : 0;
    u.revlog_id = ok ? colRevlogAdd(s->col, card->id, rating, logInterval(&o->card, o->secs),
                                    logInterval(card, last_secs), o->card.factor, ms > 60000 ? 60000 : ms,
                                    schedReviewKind(card))
                     : 0;
    ok = ok && u.revlog_id;
    if (ok) {
        countAnswer(s->col, card->did, s->today, kind == STUDY_NEW, card->queue == QUEUE_REVIEW, 1);
        burySiblings(s, card, &preset, &u);
        if (o->leech)
            colNoteAddTag(s->col, card->nid, "leech");
    }
    if (ok && !colExec(s->col, "RELEASE answer"))  // The commit: a full card can refuse it.
        ok = false;
    if (!ok) {
        colExec(s->col, "ROLLBACK TO answer");
        colExec(s->col, "RELEASE answer");
        return false;
    }
    if (s->undo_count == STUDY_UNDO_MAX) {
        memmove(s->undo, s->undo + 1, (STUDY_UNDO_MAX - 1) * sizeof(StudyUndo));
        s->undo_count--;
    }
    s->undo[s->undo_count++] = u;
    s->studied++;
    if (leech)
        *leech = o->leech;
    return true;
}

bool studyUndo(StudySession *s, int64_t *card_id)
{
    if (s->undo_count == 0)
        return false;
    StudyUndo *u = &s->undo[--s->undo_count];
    if (!colExec(s->col, "SAVEPOINT undo")) {
        s->undo_count++;
        return false;
    }
    bool ok = colCardSave(s->col, &u->before) && colRevlogDelete(s->col, u->revlog_id);
    for (int i = 0; ok && i < u->buried_count; i++) {
        char sql[128];
        snprintf(sql, sizeof(sql), "UPDATE cards SET queue = %d WHERE id = %lld", u->buried_queue[i],
                 (long long)u->buried[i]);
        ok = colExec(s->col, sql);
    }
    if (ok)
        countAnswer(s->col, u->before.did, s->today, u->kind == STUDY_NEW, u->before.queue == QUEUE_REVIEW, -1);
    if (ok && !colExec(s->col, "RELEASE undo"))
        ok = false;
    if (!ok) {
        colExec(s->col, "ROLLBACK TO undo");
        colExec(s->col, "RELEASE undo");
        s->undo_count++;  // Still there to undo.
        return false;
    }
    s->redo_first = u->before.id;  // Shown next; the card shown now goes back with studyPutBack.
    s->studied = s->studied > 0 ? s->studied - 1 : 0;
    if (card_id)
        *card_id = u->before.id;
    return true;
}

void studyPutBack(StudySession *s, StudyKind kind)
{
    if (kind == STUDY_NEW && s->new_at > 0)
        s->new_at--;
    else if (kind == STUDY_REVIEW && s->review_at > 0)
        s->review_at--;
    if (kind == STUDY_NEW)
        s->since_new = 0;
}

void studyForgetNote(StudySession *s, int64_t nid)
{
    int kept = 0;
    for (int i = 0; i < s->undo_count; i++)
        if (s->undo[i].before.nid != nid)
            s->undo[kept++] = s->undo[i];
    s->undo_count = kept;
}

bool studySetSuspended(Collection *col, int64_t cid, bool suspended)
{
    Card c;
    if (!colCardGet(col, cid, &c))
        return false;
    if (suspended)
        c.queue = QUEUE_SUSPENDED;
    else if (c.queue == QUEUE_SUSPENDED)
        c.queue = c.type == CARD_NEW ? QUEUE_NEW : c.type == CARD_REVIEW ? QUEUE_REVIEW
                  : c.due > 1000000000                                    ? QUEUE_LEARN
                                                                          : QUEUE_DAY_LEARN;
    return colCardSave(col, &c);
}

bool studyBury(Collection *col, int64_t cid)
{
    Card c;
    if (!colCardGet(col, cid, &c) || c.queue < 0)
        return false;
    c.queue = QUEUE_MANUALLY_BURIED;
    return colCardSave(col, &c);
}

int64_t studyNextLearning(StudySession *s, int64_t now)
{
    char sql[IN_LIST_MAX + 128];
    snprintf(sql, sizeof(sql), "SELECT min(due) FROM cards WHERE %s AND queue = 1 AND due < ?", g_in_list);
    sqlite3_stmt *st = colPrepare(s->col, sql);
    int64_t due = 0;
    if (st) {
        sqlite3_bind_int64(st, 1, dayStart(s->today + 1, s->col->rollover));
        if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_type(st, 0) != SQLITE_NULL)
            due = sqlite3_column_int64(st, 0);
        sqlite3_finalize(st);
    }
    (void)now;
    return due;
}

void studyToday(Collection *col, int64_t now, int *cards, int *seconds)
{
    *cards = 0;
    *seconds = 0;
    sqlite3_stmt *st = colPrepare(col, "SELECT count(*), coalesce(sum(time), 0) FROM revlog WHERE id >= ?");
    if (!st)
        return;
    sqlite3_bind_int64(st, 1, dayStart(today(col, now), col->rollover) * 1000);
    if (sqlite3_step(st) == SQLITE_ROW) {
        *cards = sqlite3_column_int(st, 0);
        *seconds = (int)(sqlite3_column_int64(st, 1) / 1000);
    }
    sqlite3_finalize(st);
}
