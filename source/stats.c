// SPDX-License-Identifier: AGPL-3.0-or-later
// What each number counts follows Anki's rslib/src/stats/graphs.
#include "stats.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "daytime.h"
#include "sqlite3.h"

#define IN_MAX (1024 * 21 + 32)
#define DECKS_CACHED 64
#define RANGE_MIN_DAYS 30
#define RANGE_MAX_DAYS 100000  // Days and intervals past this are damage.
#define HISTOGRAM_BARS 30
#define EASE_PER 10
#define EASE_BARS 25
#define REVLOG_FILTERED 3

static char g_in[IN_MAX];

// The columns of a card the stats use.
typedef struct {
    int64_t id, did, due, last_review;
    int type, queue, ivl, factor;
    float stability, difficulty;  // 0: no memory state.
} StatCard;

// A deck's scheduler, kept while the cards are read.
typedef struct {
    int64_t did;
    bool fsrs;
    float w[FSRS_PARAMS];
} DeckSched;

typedef struct {
    Collection *col;
    Stats *out;
    int64_t today, year_start;
    int64_t day, day_start, day_end;  // The study day of the review being read.
    int64_t last_counted, run;        // For the streaks.
    int64_t ms;                       // Of the reviews in the range.
    int64_t today_ms;
} Reader;

typedef struct {
    Reader *rd;
    const StatCard *cards;
    int count;
    DeckSched decks[DECKS_CACHED];
    int deck_count;
    int *values, *more;  // Room for one per card each.
} CardReader;

int statsRangeDays(StatsRange range)
{
    static const int DAYS[STATS_RANGE_COUNT] = {30, 90, 365, 0};
    return range < STATS_RANGE_COUNT ? DAYS[range] : 0;
}

// "1" or "c.did IN (...)" for a deck's tree.
static void deckFilter(Collection *col, int64_t deck)
{
    if (!deck) {
        snprintf(g_in, sizeof(g_in), "1");
        return;
    }
    int64_t ids[1024];
    int n = colDeckTree(col, deck, ids, 1024);
    size_t used = (size_t)snprintf(g_in, sizeof(g_in), "c.did IN (");
    for (int i = 0; i < n && used + 24 < sizeof(g_in); i++)
        used += (size_t)snprintf(g_in + used, sizeof(g_in) - used, "%s%lld", i ? "," : "", (long long)ids[i]);
    snprintf(g_in + used, sizeof(g_in) - used, "%s)", n ? "" : "0");
}

static sqlite3_stmt *query(Collection *col, const char *format, ...)
{
    char sql[IN_MAX + 512];
    va_list args;
    va_start(args, format);
    sqlite3_vsnprintf(sizeof(sql), sql, format, args);
    va_end(args);
    return colPrepare(col, sql);
}

// --- Bars ---

static int clampTo(int64_t v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : (int)v;
}

static void barsSet(StatsBars *b, int days)
{
    memset(b, 0, sizeof(*b));
    b->per = (days + STATS_BARS_MAX - 1) / STATS_BARS_MAX;
    b->per = b->per < 1 ? 1 : b->per;
    b->count = (days + b->per - 1) / b->per;
}

// A day days_ago, in bars that end today.
static void barsAddPast(StatsBars *b, int64_t days_ago)
{
    int64_t i = b->count - 1 - days_ago / b->per;
    if (days_ago >= 0 && i >= 0)
        b->v[i]++;
}

static void barsAddCapped(StatsBars *b, int value)
{
    int i = value / b->per;
    b->v[i < 0 ? 0 : i >= b->count ? b->count - 1 : i]++;
}

static int compareInts(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

// The median of sorted or unsorted values (sorts them), 0 of none.
static int median(int *values, int n)
{
    if (!n)
        return 0;
    qsort(values, (size_t)n, sizeof(int), compareInts);
    return n % 2 ? values[n / 2] : (int)lround((values[n / 2 - 1] + values[n / 2]) / 2.0);
}

// Bars for values, so that 95 of 100 have their own; their average.
static int histogram(StatsBars *b, int *values, int n)
{
    barsSet(b, HISTOGRAM_BARS);
    if (!n)
        return 0;
    qsort(values, (size_t)n, sizeof(int), compareInts);
    int most = values[(int)((int64_t)(n - 1) * 95 / 100)];
    b->count = HISTOGRAM_BARS;
    b->per = most / HISTOGRAM_BARS + 1;
    double sum = 0;
    for (int i = 0; i < n; i++) {
        barsAddCapped(b, values[i]);
        sum += values[i];
    }
    return (int)lround(sum / n);
}

// --- The reviews ---

typedef struct {
    int64_t secs, ms;
    int ease, type, last_ivl, factor;
} StatReview;

static StatsKind kindOf(const StatReview *r)
{
    switch (r->type) {
    case 0:
        return STATS_LEARN;
    case 2:
        return STATS_RELEARN;
    case REVLOG_FILTERED:
        return STATS_FILTERED;
    default:
        return r->last_ivl < STATS_MATURE_DAYS ? STATS_YOUNG : STATS_MATURE;
    }
}

static void countStreak(Reader *rd)
{
    if (rd->day == rd->last_counted)
        return;
    rd->run = rd->day == rd->last_counted + 1 ? rd->run + 1 : 1;
    rd->last_counted = rd->day;
    if (rd->run > rd->out->best_streak)
        rd->out->best_streak = (int)rd->run;
}

static void countRetention(Reader *rd, const StatReview *r, int64_t ago)
{
    if (!(r->type == 1 || r->last_ivl <= -86400 || r->last_ivl >= 1))
        return;
    StatsOutcome o = r->last_ivl >= STATS_MATURE_DAYS ? (r->ease > 1 ? STATS_MATURE_PASSED : STATS_MATURE_FAILED)
                                                      : (r->ease > 1 ? STATS_YOUNG_PASSED : STATS_YOUNG_FAILED);
    static const int UP_TO[STATS_PERIOD_COUNT] = {1, 0, 7, 30, 365, 0};
    for (int p = 0; p < STATS_PERIOD_COUNT; p++)
        if (p == STATS_P_ALL || (p == STATS_P_YESTERDAY ? ago == 1 : ago < UP_TO[p]))
            rd->out->retention[p][o]++;
}

// A review of the chosen range: its bar, its button, its hour.
static void countInRange(Reader *rd, const StatReview *r, StatsKind kind, int64_t ago)
{
    Stats *s = rd->out;
    barsAddPast(&s->reviews[kind], ago);
    s->review_total++;
    rd->ms += r->ms;
    if (r->ease >= 1 && r->ease <= 4) {
        int group = kind == STATS_YOUNG ? 1 : kind == STATS_MATURE ? 2 : 0;  // Filtered: as learning.
        s->buttons[group][r->ease - 1]++;
    }
    if (kind != STATS_FILTERED) {
        int64_t after = rd->col->rollover + (r->secs - rd->day_start) / 3600;
        int hour = (int)((after % STATS_HOURS + STATS_HOURS) % STATS_HOURS);
        s->hours[hour]++;
        s->hours_correct[hour] += r->ease > 1;
    }
}

// The reviews come in order: the first says how far STATS_ALL goes.
static void startAll(Reader *rd)
{
    rd->out->range_days = clampTo(rd->today - rd->day + 1, RANGE_MIN_DAYS, RANGE_MAX_DAYS);
    for (int k = 0; k < STATS_KIND_COUNT; k++)
        barsSet(&rd->out->reviews[k], rd->out->range_days);
}

static void countReview(Reader *rd, const StatReview *r, bool *first)
{
    Stats *s = rd->out;
    if (rd->day_end == 0 || r->secs >= rd->day_end || r->secs < rd->day_start) {
        rd->day = dayNumber(r->secs, rd->col->rollover);
        rd->day_start = dayStart(rd->day, rd->col->rollover);
        rd->day_end = dayStart(rd->day + 1, rd->col->rollover);
    }
    int64_t ago = rd->today - rd->day;
    if (ago < 0)
        return;  // From a clock set ahead.
    if (*first) {
        int month, mday;
        dayToCivil(rd->day, &s->first_year, &month, &mday);
        if (s->query.range == STATS_ALL)
            startAll(rd);
        *first = false;
    }
    StatsKind kind = kindOf(r);
    bool rated = r->ease > 0 && !(r->type == REVLOG_FILTERED && r->factor == 0);
    if (ago < s->range_days) {
        s->studied_days += rd->day != rd->last_counted;
        countInRange(rd, r, kind, ago);
    }
    countStreak(rd);
    if (rated)
        countRetention(rd, r, ago);
    if (rd->day >= rd->year_start && rd->day < rd->year_start + s->year_days)
        s->calendar[rd->day - rd->year_start]++;
    if (ago == 0) {
        s->today_cards++;
        rd->today_ms += r->ms;
        s->today_again += r->ease <= 1;
        s->today_kinds[kind]++;
    }
}

static bool readReviews(Reader *rd)
{
    // The whole collection's history has deleted cards' too, as Anki's.
    sqlite3_stmt *st =
        rd->out->query.deck
            ? query(rd->col, "SELECT id, ease, type, last_ivl, factor, time FROM revlog WHERE type < 4 AND cid IN"
                             " (SELECT c.id FROM cards c WHERE %s) ORDER BY id", g_in)
            : query(rd->col, "SELECT id, ease, type, last_ivl, factor, time FROM revlog WHERE type < 4 ORDER BY id");
    if (!st)
        return false;
    bool first = true;
    int step;
    while ((step = sqlite3_step(st)) == SQLITE_ROW) {
        StatReview r = {.secs = sqlite3_column_int64(st, 0) / 1000,
                        .ease = sqlite3_column_int(st, 1),
                        .type = sqlite3_column_int(st, 2),
                        .last_ivl = sqlite3_column_int(st, 3),
                        .factor = sqlite3_column_int(st, 4),
                        .ms = sqlite3_column_int64(st, 5)};
        countReview(rd, &r, &first);
    }
    sqlite3_finalize(st);
    Stats *s = rd->out;
    s->review_seconds = rd->ms / 1000;
    s->today_seconds = (int)(rd->today_ms / 1000);
    s->streak = rd->last_counted >= rd->today - 1 ? (int)rd->run : 0;
    return step == SQLITE_DONE;
}

// --- The cards ---

static StatCard *loadCards(Collection *col, int *count)
{
    *count = 0;
    sqlite3_stmt *st = query(col, "SELECT id, did, due, last_review, type, queue, ivl, factor, stability, difficulty"
                                  " FROM cards c WHERE %s", g_in);
    if (!st)
        return NULL;
    int room = 256, n = 0, step;
    StatCard *cards = malloc((size_t)room * sizeof(*cards));
    while (cards && (step = sqlite3_step(st)) == SQLITE_ROW) {
        if (n == room) {
            StatCard *more = realloc(cards, (size_t)room * 2 * sizeof(*cards));
            if (!more)
                break;
            cards = more;
            room *= 2;
        }
        cards[n++] = (StatCard){.id = sqlite3_column_int64(st, 0),
                                .did = sqlite3_column_int64(st, 1),
                                .due = sqlite3_column_int64(st, 2),
                                .last_review = sqlite3_column_int64(st, 3),
                                .type = sqlite3_column_int(st, 4),
                                .queue = sqlite3_column_int(st, 5),
                                .ivl = sqlite3_column_int(st, 6),
                                .factor = sqlite3_column_int(st, 7),
                                .stability = (float)sqlite3_column_double(st, 8),
                                .difficulty = (float)sqlite3_column_double(st, 9)};
    }
    sqlite3_finalize(st);
    if (!cards || step != SQLITE_DONE) {  // Out of memory, or a read that failed.
        free(cards);
        return NULL;
    }
    *count = n;
    return cards;
}

static const DeckSched *schedOf(CardReader *cr, int64_t did)
{
    for (int i = 0; i < cr->deck_count; i++)
        if (cr->decks[i].did == did)
            return &cr->decks[i];
    DeckSched *d = &cr->decks[cr->deck_count < DECKS_CACHED ? cr->deck_count++ : (int)((uint64_t)did % DECKS_CACHED)];
    Deck deck;
    Preset p;
    presetDefaults(&p);
    if (colDeckGet(cr->rd->col, did, &deck))
        colPresetGet(cr->rd->col, deck.preset, &p);
    d->did = did;
    d->fsrs = p.fsrs;
    if (!fsrsParameters(p.weights, p.weight_count, d->w))
        fsrsParameters(NULL, 0, d->w);
    return d;
}

static void countStates(Stats *s, const StatCard *c)
{
    s->total++;
    s->new_cards += c->type == CARD_NEW && c->queue >= 0;
    s->learning += c->queue == QUEUE_LEARN || c->queue == QUEUE_DAY_LEARN;
    s->young += c->queue == QUEUE_REVIEW && c->ivl < STATS_MATURE_DAYS;
    s->mature += c->queue == QUEUE_REVIEW && c->ivl >= STATS_MATURE_DAYS;
    s->suspended += c->queue == QUEUE_SUSPENDED;
}

// The days until a card is due (0: today, or overdue), -1 if it isn't.
static int64_t dueIn(const Reader *rd, const StatCard *c)
{
    int64_t day;
    if (c->queue == QUEUE_LEARN)
        day = dayNumber(c->due, rd->col->rollover);
    else if (c->queue == QUEUE_REVIEW || c->queue == QUEUE_DAY_LEARN)
        day = c->due;
    else
        return -1;
    return day < rd->today ? 0 : day - rd->today > RANGE_MAX_DAYS ? RANGE_MAX_DAYS : day - rd->today;
}

static void countDays(CardReader *cr)
{
    Reader *rd = cr->rd;
    Stats *s = rd->out;
    int64_t last_due = 0, oldest = 0;
    bool all = s->query.range == STATS_ALL;
    for (int i = 0; all && i < cr->count; i++) {
        int64_t in = dueIn(rd, &cr->cards[i]), ago = rd->today - dayNumber(cr->cards[i].id / 1000, rd->col->rollover);
        last_due = in > last_due ? in : last_due;
        oldest = ago > oldest ? ago : oldest;
    }
    int due_days = all ? clampTo(last_due, RANGE_MIN_DAYS - 1, RANGE_MAX_DAYS) + 1 : s->range_days;
    int added_days = all ? clampTo(oldest, RANGE_MIN_DAYS - 1, RANGE_MAX_DAYS) + 1 : s->range_days;
    barsSet(&s->due, due_days);
    barsSet(&s->added, added_days);
    for (int i = 0; i < cr->count; i++) {
        int64_t in = dueIn(rd, &cr->cards[i]), ago = rd->today - dayNumber(cr->cards[i].id / 1000, rd->col->rollover);
        if (in >= 0 && in < due_days) {
            s->due.v[in / s->due.per]++;
            s->due_total++;
            s->due_tomorrow += in == 1;
        }
        if (ago >= 0 && ago < added_days) {
            barsAddPast(&s->added, ago);
            s->added_total++;
        }
    }
}

// The days since a card's last review, as the scheduler counts them (sched.c).
static float elapsedDays(const Reader *rd, const StatCard *c)
{
    int64_t days = c->last_review >= 0         ? rd->today - c->last_review
                   : c->queue == QUEUE_REVIEW ? c->ivl + rd->today - clampTo(c->due, -RANGE_MAX_DAYS, RANGE_MAX_DAYS)
                                              : 0;
    return days < 0 ? 0.0f : (float)days;
}

static int slice(float percent)
{
    int i = (int)(percent * STATS_SLICES / 100.0f);
    return i < 0 ? 0 : i >= STATS_SLICES ? STATS_SLICES - 1 : i;
}

static bool hasMemory(CardReader *cr, const StatCard *c)
{
    bool sane = c->stability > 0 && c->stability <= FSRS_S_MAX && c->difficulty >= 1.0f && c->difficulty <= 10.0f;
    return sane && schedOf(cr, c->did)->fsrs;
}

static void countMemory(CardReader *cr)
{
    Stats *s = cr->rd->out;
    double recall = 0;
    for (int i = 0; i < cr->count; i++) {
        const StatCard *c = &cr->cards[i];
        if (!hasMemory(cr, c))
            continue;
        float d = (c->difficulty - 1.0f) / 9.0f * 100.0f;
        float r = fsrsRetrievability(schedOf(cr, c->did)->w, elapsedDays(cr->rd, c), c->stability);
        recall += r;
        s->difficulty[slice(d)]++;
        s->retrievability[slice(roundf(r * 100.0f))]++;
        cr->more[s->memory_cards] = (int)lroundf(d);
        cr->values[s->memory_cards++] = (int)lroundf(c->stability);
    }
    s->average_stability = histogram(&s->stability, cr->values, s->memory_cards);
    if (!s->memory_cards)
        return;
    s->median_difficulty = median(cr->more, s->memory_cards);
    s->average_retrievability = (int)lround(recall * 100 / s->memory_cards);
    s->remembered = (int)lround(recall);
}

static void countIntervals(CardReader *cr)
{
    Stats *s = cr->rd->out;
    int n = 0;
    s->ease = (StatsBars){.count = EASE_BARS, .per = EASE_PER};
    for (int i = 0; i < cr->count; i++) {
        const StatCard *c = &cr->cards[i];
        if (c->type != CARD_REVIEW && c->type != CARD_RELEARNING)
            continue;
        cr->values[n++] = clampTo(c->ivl, 0, RANGE_MAX_DAYS);
        if (hasMemory(cr, c))
            continue;
        int ease = clampTo(c->factor / 10, 0, 1000);
        cr->more[s->ease_cards++] = ease;
        barsAddCapped(&s->ease, ease - STATS_EASE_MIN);
    }
    s->average_interval = histogram(&s->intervals, cr->values, n);
    s->median_ease = median(cr->more, s->ease_cards);
}

static bool readCards(Reader *rd)
{
    CardReader *cr = calloc(1, sizeof(*cr));
    if (!cr)
        return false;
    cr->rd = rd;
    StatCard *cards = loadCards(rd->col, &cr->count);
    cr->cards = cards;
    cr->values = malloc((size_t)(cr->count + 1) * sizeof(int));
    cr->more = malloc((size_t)(cr->count + 1) * sizeof(int));
    bool ok = cards && cr->values && cr->more;
    if (ok) {
        for (int i = 0; i < cr->count; i++)
            countStates(rd->out, &cards[i]);
        countDays(cr);
        countIntervals(cr);
        countMemory(cr);
    }
    free(cr->values);
    free(cr->more);
    free(cards);
    free(cr);
    return ok;
}

bool statsLoad(Collection *col, const StatsQuery *asked, int64_t now, Stats *out)
{
    StatsQuery q = *asked;  // It may be out's.
    memset(out, 0, sizeof(*out));
    out->query = q;
    deckFilter(col, q.deck);
    Reader rd = {.col = col, .out = out, .today = dayNumber(now, col->rollover), .last_counted = INT64_MIN / 2};
    int month, mday;
    dayToCivil(rd.today, &out->this_year, &month, &mday);
    out->first_year = out->this_year;
    out->year = q.year ? q.year : out->this_year;
    rd.year_start = dayFromCivil(out->year, 1, 1);
    out->year_days = (int)(dayFromCivil(out->year + 1, 1, 1) - rd.year_start);
    int days = statsRangeDays(q.range);
    out->range_days = days ? days : RANGE_MIN_DAYS;
    for (int k = 0; k < STATS_KIND_COUNT; k++)
        barsSet(&out->reviews[k], out->range_days);
    bool reviews = readReviews(&rd), cards = readCards(&rd);
    return reviews && cards;
}
