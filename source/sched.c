// SPDX-License-Identifier: AGPL-3.0-or-later
// Ported from Anki's rslib/src/scheduler/states (learning.rs, review.rs,
// relearning.rs, steps.rs, fuzz.rs; Anki Software, LLC and contributors, AGPL-3.0).
#include "sched.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define DAY_SECS 86400
#define EASE_AGAIN_DELTA (-0.2f)
#define EASE_HARD_DELTA (-0.15f)
#define EASE_EASY_DELTA 0.15f
#define EASE_MINIMUM 1.3f
#define SHORT_TERM_DAYS 0.5f  // FSRS's interval under half a day, without steps: a step of that length.
#define SM2_RETENTION 0.9f    // SM-2 aims at this, for a memory state made from its ease.

// --- Steps (steps.rs) ---

typedef struct {
    const float *steps;
    int count;
} Steps;

static int64_t stepSecs(float minutes)
{
    return (int64_t)(minutes * 60.0f);
}

static int stepIndex(Steps s, int remaining)
{
    int idx = s.count - (remaining % 1000);
    if (idx < 0)
        idx = 0;
    if (idx > s.count - 1)
        idx = s.count - 1;
    return idx < 0 ? 0 : idx;
}

static int64_t roundInDays(int64_t secs)
{
    return secs > DAY_SECS ? (int64_t)lroundf((float)secs / DAY_SECS) * DAY_SECS : secs;
}

// -1 when there is no step for it.
static int64_t againDelay(Steps s)
{
    return s.count ? stepSecs(s.steps[0]) : -1;
}

static int64_t hardDelay(Steps s, int remaining)
{
    if (!s.count)
        return -1;
    int idx = stepIndex(s, remaining);
    int64_t current = stepSecs(s.steps[idx]);
    if (idx != 0)
        return current;
    if (s.count > 1)
        return roundInDays((current + stepSecs(s.steps[1])) / 2);
    int64_t secs = current * 3 / 2;
    if (secs > current + DAY_SECS)
        secs = current + DAY_SECS;
    return roundInDays(secs);
}

static int64_t goodDelay(Steps s, int remaining)
{
    if (!s.count)
        return -1;
    int idx = stepIndex(s, remaining);
    return idx + 1 < s.count ? stepSecs(s.steps[idx + 1]) : -1;
}

static int remainingForGood(Steps s, int remaining)
{
    int left = s.count - (stepIndex(s, remaining) + 1);
    return left < 0 ? 0 : left;
}

// --- Fuzz (fuzz.rs) ---

float schedFuzzFactor(int64_t card_id, int reps)
{
    uint64_t x = (uint64_t)card_id + (uint64_t)reps;  // splitmix64
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    x ^= x >> 31;
    return (float)(x >> 40) / (float)(1ull << 24);
}

static float fuzzDelta(float interval)
{
    static const float RANGES[3][3] = {{2.5f, 7.0f, 0.15f}, {7.0f, 20.0f, 0.1f}, {20.0f, 1e30f, 0.05f}};
    if (interval < 2.5f)
        return 0.0f;
    float delta = 1.0f;
    for (int i = 0; i < 3; i++) {
        float span = (interval < RANGES[i][1] ? interval : RANGES[i][1]) - RANGES[i][0];
        delta += RANGES[i][2] * (span > 0 ? span : 0);
    }
    return delta;
}

static int clampInt(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

void schedFuzzBounds(float interval, int minimum, int maximum, int *lower, int *upper)
{
    minimum = minimum < maximum ? minimum : maximum;
    interval = interval < minimum ? (float)minimum : interval > maximum ? (float)maximum : interval;
    float delta = fuzzDelta(interval);
    int lo = clampInt((int)lroundf(interval - delta), minimum, maximum);
    int hi = clampInt((int)lroundf(interval + delta), minimum, maximum);
    if (hi == lo && hi > 2 && hi < maximum)
        hi = lo + 1;
    *lower = lo;
    *upper = hi;
}

typedef struct {
    const SchedContext *ctx;
    const Card *card;
    float fuzz;
    Steps learn, relearn;
    bool fsrs;
    float w[FSRS_PARAMS];
    FsrsState next[4];   // FSRS's states after each rating.
    float next_ivl[4];   // And their intervals (days, not rounded).
} Ctx;

static void minMax(const Ctx *c, int minimum, int *lo, int *hi)
{
    int maximum = c->ctx->preset->maximum_ivl > 1 ? c->ctx->preset->maximum_ivl : 1;
    *hi = maximum;
    *lo = clampInt(minimum, 1, maximum);
}

static int withFuzz(const Ctx *c, float interval, int minimum, int maximum)
{
    int lo, hi;
    schedFuzzBounds(interval, minimum, maximum, &lo, &hi);
    return (int)floorf((float)lo + c->fuzz * (float)(1 + hi - lo));
}

static int fuzzed(const Ctx *c, float interval, int minimum)
{
    int lo, hi;
    minMax(c, minimum, &lo, &hi);
    return withFuzz(c, interval, lo, hi);
}

static int minimumReviewFuzz(float interval, int previous, int maximum)
{
    int rounded = (int)lroundf(interval), lo, hi;
    schedFuzzBounds(interval, 1, maximum, &lo, &hi);
    if (rounded > previous)
        return previous + 1;
    return previous <= hi ? previous : 0;
}

// --- Outcomes ---

static bool isReviewish(const Card *card)
{
    return card->type == CARD_REVIEW || card->type == CARD_RELEARNING;
}

static SchedOutcome base(const Ctx *c, int rating)
{
    SchedOutcome o = {0};
    o.card = *c->card;
    o.card.reps++;
    o.card.mod = c->ctx->now;
    o.card.last_review = c->ctx->today;
    if (c->fsrs) {
        o.card.has_memory = true;
        o.card.stability = c->next[rating - 1].stability;
        o.card.difficulty = c->next[rating - 1].difficulty;
    }
    return o;
}

// A learning step (relearning, for a card that was in review) of secs.
static SchedOutcome learnStep(const Ctx *c, int rating, int remaining, int64_t secs)
{
    SchedOutcome o = base(c, rating);
    bool relearn = isReviewish(c->card);
    o.card.type = relearn ? CARD_RELEARNING : CARD_LEARNING;
    o.card.left = remaining;
    o.secs = secs;
    int64_t at = c->ctx->now + secs;
    if (at < c->ctx->next_day_start) {
        o.card.queue = QUEUE_LEARN;
        o.card.due = at;
    } else {
        o.card.queue = QUEUE_DAY_LEARN;
        o.card.due = c->ctx->today + 1 + (at - c->ctx->next_day_start) / DAY_SECS;
    }
    return o;
}

static SchedOutcome review(const Ctx *c, int rating, int days, float ease)
{
    SchedOutcome o = base(c, rating);
    o.card.type = CARD_REVIEW;
    o.card.queue = QUEUE_REVIEW;
    o.card.ivl = days;
    o.card.due = c->ctx->today + days;
    o.card.factor = (int)lroundf(ease * 1000.0f);
    o.card.left = 0;
    o.days = days;
    o.secs = (int64_t)days * DAY_SECS;
    return o;
}

static float cardEase(const Card *card)
{
    return card->factor > 0 ? (float)card->factor / 1000.0f : 2.5f;
}

static int elapsedDays(const Ctx *c)
{
    const Card *card = c->card;
    int64_t days;
    if (card->last_review >= 0)
        days = c->ctx->today - card->last_review;
    else if (card->queue == QUEUE_REVIEW)
        days = card->ivl + (c->ctx->today - card->due);
    else
        days = 0;
    return days < 0 ? 0 : (int)days;
}

static bool shortTerm(Steps steps, float interval)
{
    return steps.count == 0 && interval < SHORT_TERM_DAYS;
}

// A learning card (or a new one) after rating, with no step left for it: a review.
static SchedOutcome graduate(const Ctx *c, int rating, int remaining)
{
    const Preset *p = c->ctx->preset;
    if (c->fsrs) {
        float ivl = c->next_ivl[rating - 1];
        if (shortTerm(c->learn, ivl))
            return learnStep(c, rating, remaining, (int64_t)(ivl * DAY_SECS));
        return review(c, rating, fuzzed(c, fmaxf(roundf(ivl), 1.0f), 1), p->starting_ease);
    }
    return review(c, rating, fuzzed(c, (float)p->graduating_ivl, 1), p->starting_ease);
}

static void learnStates(const Ctx *c, SchedOutcome out[4])
{
    const Preset *p = c->ctx->preset;
    int remaining = c->card->type == CARD_NEW ? c->learn.count : c->card->left;
    int64_t d = againDelay(c->learn);
    out[0] = d >= 0 ? learnStep(c, FSRS_AGAIN, c->learn.count, d) : graduate(c, FSRS_AGAIN, c->learn.count);
    d = hardDelay(c->learn, remaining);
    out[1] = d >= 0 ? learnStep(c, FSRS_HARD, remaining, d) : graduate(c, FSRS_HARD, remaining);
    d = goodDelay(c->learn, remaining);
    out[2] = d >= 0 ? learnStep(c, FSRS_GOOD, remainingForGood(c->learn, remaining), d)
                    : graduate(c, FSRS_GOOD, remaining);
    int lo, hi, days;
    minMax(c, 1, &lo, &hi);
    if (c->fsrs) {
        int good = withFuzz(c, c->next_ivl[2], lo, hi);
        days = withFuzz(c, fmaxf(roundf(c->next_ivl[3]), 1.0f), good + 1 < hi ? good + 1 : hi, hi);
    } else {
        days = withFuzz(c, (float)p->easy_ivl, lo, hi);
    }
    out[3] = review(c, FSRS_EASY, days, p->starting_ease);
}

static int constrainPassing(const Ctx *c, float interval, int minimum, bool fuzz)
{
    if (!c->fsrs)
        interval *= c->ctx->preset->interval_modifier;
    int lo, hi;
    minMax(c, minimum, &lo, &hi);
    if (fuzz)
        return withFuzz(c, interval, lo, hi);
    return clampInt((int)lroundf(interval), lo, hi);
}

static void passingIntervals(const Ctx *c, int *hard, int *good, int *easy)
{
    const Card *card = c->card;
    const Preset *p = c->ctx->preset;
    int scheduled = card->ivl;
    int maximum = p->maximum_ivl > 1 ? p->maximum_ivl : 1;
    if (c->fsrs) {
        int m = minimumReviewFuzz(c->next_ivl[1], scheduled, maximum);
        *hard = constrainPassing(c, c->next_ivl[1], m > 1 ? m : 1, true);
        m = minimumReviewFuzz(c->next_ivl[2], scheduled, maximum);
        *good = constrainPassing(c, c->next_ivl[2], m > *hard + 1 ? m : *hard + 1, true);
        m = minimumReviewFuzz(c->next_ivl[3], scheduled, maximum);
        *easy = constrainPassing(c, c->next_ivl[3], m > *good + 1 ? m : *good + 1, true);
        return;
    }
    float ease = cardEase(card), current = (float)(scheduled > 1 ? scheduled : 1);
    int elapsed = elapsedDays(c), late = elapsed - scheduled;
    if (late < 0) {  // Early, as passing_early_review_intervals.
        float sched = current, el = (float)elapsed;
        float half = p->hard_multiplier / 2.0f;
        *hard = constrainPassing(c, fmaxf(el * p->hard_multiplier, sched * half), 0, false);
        *good = constrainPassing(c, fmaxf(el * ease, sched), 0, false);
        float bonus = p->easy_bonus - (p->easy_bonus - 1.0f) / 2.0f;
        *easy = constrainPassing(c, fmaxf(el * ease, sched) * bonus, 0, false);
        return;
    }
    float days_late = (float)late;
    int hard_min = p->hard_multiplier <= 1.0f ? 0 : scheduled + 1;
    *hard = constrainPassing(c, current * p->hard_multiplier, hard_min, true);
    int good_min = p->hard_multiplier <= 1.0f ? scheduled + 1 : *hard + 1;
    *good = constrainPassing(c, (current + days_late / 2.0f) * ease, good_min, true);
    *easy = constrainPassing(c, (current + days_late) * ease * p->easy_bonus, *good + 1, true);
}

static bool leechMet(int lapses, int threshold)
{
    if (threshold <= 0)
        return false;
    int half = (threshold + 1) / 2;
    half = half < 1 ? 1 : half;
    return lapses >= threshold && (lapses - threshold) % half == 0;
}

// Again on a review card, or in relearning: the days it'll have once relearned.
static float failingInterval(const Ctx *c)
{
    const Preset *p = c->ctx->preset;
    if (c->fsrs)
        return c->next_ivl[0];
    float base_ivl = (float)(c->card->ivl > 1 ? c->card->ivl : 1) * p->lapse_multiplier;
    return (float)fuzzed(c, base_ivl, p->minimum_lapse_ivl);
}

static SchedOutcome lapse(const Ctx *c, bool from_review)
{
    float ease = cardEase(c->card) + (from_review ? EASE_AGAIN_DELTA : 0.0f);
    ease = ease < EASE_MINIMUM ? EASE_MINIMUM : ease;
    float days = failingInterval(c);
    int review_days = (int)fmaxf(roundf(days), 1.0f);
    int64_t d = againDelay(c->relearn);
    SchedOutcome o;
    if (d >= 0) {
        o = learnStep(c, FSRS_AGAIN, c->relearn.count, d);
    } else if (c->fsrs && shortTerm(c->relearn, days)) {
        o = learnStep(c, FSRS_AGAIN, c->relearn.count, (int64_t)(days * DAY_SECS));
    } else {
        if (c->fsrs)
            review_days = fuzzed(c, fmaxf(roundf(days), 1.0f), 1);
        o = review(c, FSRS_AGAIN, review_days, ease);
    }
    o.card.ivl = review_days;
    o.card.factor = (int)lroundf(ease * 1000.0f);
    if (from_review) {
        o.card.lapses++;
        o.leech = leechMet(o.card.lapses, c->ctx->preset->leech_threshold);
    }
    return o;
}

static void reviewStates(const Ctx *c, SchedOutcome out[4])
{
    int hard, good, easy;
    passingIntervals(c, &hard, &good, &easy);
    float ease = cardEase(c->card);
    out[0] = lapse(c, true);
    out[1] = review(c, FSRS_HARD, hard, fmaxf(ease + EASE_HARD_DELTA, EASE_MINIMUM));
    out[2] = review(c, FSRS_GOOD, good, ease);
    out[3] = review(c, FSRS_EASY, easy, ease + EASE_EASY_DELTA);
}

// Hard and Good in relearning: the next step, or back to review.
static SchedOutcome relearnPass(const Ctx *c, int rating, int64_t delay, int remaining)
{
    if (delay >= 0) {
        SchedOutcome o = learnStep(c, rating, remaining, delay);
        o.card.ivl = c->card->ivl;
        return o;
    }
    float ease = cardEase(c->card);
    if (!c->fsrs)
        return review(c, rating, c->card->ivl > 1 ? c->card->ivl : 1, ease);
    float ivl = c->next_ivl[rating - 1];
    if (shortTerm(c->relearn, ivl)) {
        SchedOutcome o = learnStep(c, rating, remaining, (int64_t)(ivl * DAY_SECS));
        o.card.ivl = c->card->ivl;
        return o;
    }
    return review(c, rating, fuzzed(c, fmaxf(roundf(ivl), 1.0f), 1), ease);
}

static void relearnStates(const Ctx *c, SchedOutcome out[4])
{
    int remaining = c->card->left;
    out[0] = lapse(c, false);
    out[1] = relearnPass(c, FSRS_HARD, hardDelay(c->relearn, remaining), remaining);
    out[2] = relearnPass(c, FSRS_GOOD, goodDelay(c->relearn, remaining), remainingForGood(c->relearn, remaining));
    int days;
    if (c->fsrs) {
        int lo, hi;
        minMax(c, 1, &lo, &hi);
        int good = withFuzz(c, c->next_ivl[2], lo, hi);
        days = withFuzz(c, fmaxf(roundf(c->next_ivl[3]), 1.0f), good + 1 < hi ? good + 1 : hi, hi);
    } else {
        days = c->card->ivl + 1;
    }
    out[3] = review(c, FSRS_EASY, days, cardEase(c->card));
}

static void fsrsStates(Ctx *c)
{
    const Card *card = c->card;
    const Preset *p = c->ctx->preset;
    if (!fsrsParameters(p->weights, p->weight_count, c->w))
        fsrsParameters(NULL, 0, c->w);
    bool has = card->type != CARD_NEW && card->has_memory && card->stability > 0;
    FsrsState state = {card->stability, card->difficulty};
    if (!has && isReviewish(card)) {  // Scheduled by SM-2 until now.
        state = fsrsFromSm2(c->w, cardEase(card), (float)(card->ivl > 0 ? card->ivl : 1), SM2_RETENTION);
        has = true;
    }
    float days = (float)elapsedDays(c);
    for (int r = 0; r < 4; r++) {
        c->next[r] = fsrsNext(c->w, has, state, days, r + 1);
        c->next_ivl[r] = fsrsInterval(c->w, c->next[r].stability, p->desired_retention);
    }
}

void schedNextStates(const Card *card, const SchedContext *ctx, SchedOutcome out[4])
{
    Ctx c = {0};
    c.ctx = ctx;
    c.card = card;
    c.fuzz = schedFuzzFactor(card->id, card->reps);
    c.learn = (Steps){ctx->preset->learn_steps, ctx->preset->learn_count};
    c.relearn = (Steps){ctx->preset->relearn_steps, ctx->preset->relearn_count};
    c.fsrs = ctx->preset->fsrs;
    if (c.fsrs)
        fsrsStates(&c);
    switch (card->type) {
    case CARD_REVIEW:
        reviewStates(&c, out);
        break;
    case CARD_RELEARNING:
        relearnStates(&c, out);
        break;
    default:
        learnStates(&c, out);
        break;
    }
}

int schedReviewKind(const Card *card)
{
    return card->type == CARD_REVIEW ? 1 : card->type == CARD_RELEARNING ? 2 : 0;
}

static void formatAmount(char *out, int size, const char *prefix, float amount, const char *unit)
{
    float r = roundf(amount * 10.0f) / 10.0f;
    if (r >= 10.0f || fabsf(r - roundf(r)) < 0.05f)
        snprintf(out, (size_t)size, "%s%d%s", prefix, (int)lroundf(amount), unit);
    else
        snprintf(out, (size_t)size, "%s%.1f%s", prefix, r, unit);
}

void schedFormatInterval(const SchedOutcome *o, char *out, int size)
{
    if (o->days <= 0 && o->secs < DAY_SECS) {  // A learning step: "<10m", as Anki shows it.
        int64_t s = o->secs;
        if (s < 60)
            snprintf(out, (size_t)size, "<1m");
        else if (s < 3600)
            snprintf(out, (size_t)size, "<%dm", (int)((s + 59) / 60));
        else
            formatAmount(out, size, "<", (float)s / 3600.0f, "h");
        return;
    }
    float days = o->days > 0 ? (float)o->days : (float)o->secs / DAY_SECS;
    if (days < 30.0f)
        snprintf(out, (size_t)size, "%dd", (int)lroundf(days));
    else if (days < 365.0f)
        formatAmount(out, size, "", days / 30.0f, "mo");
    else
        formatAmount(out, size, "", days / 365.0f, "y");
}
