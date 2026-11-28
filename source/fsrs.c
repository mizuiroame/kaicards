// SPDX-License-Identifier: AGPL-3.0-or-later
// Formulas from fsrs-rs src/model_v6.rs (BSD 3-Clause, Open Spaced Repetition).
#include "fsrs.h"

#include <math.h>
#include <string.h>

#define D_MIN 1.0f
#define D_MAX 10.0f
#define FSRS5_DECAY 0.5f

const float FSRS_DEFAULTS[FSRS_PARAMS] = {
    0.212f,  1.2931f, 2.3065f, 8.2956f, 6.4133f, 0.8334f, 3.0194f, 0.001f,  1.8722f, 0.1666f, 0.796f,
    1.4835f, 0.0614f, 0.2629f, 1.6483f, 0.6014f, 1.8729f, 0.5425f, 0.0912f, 0.0658f, 0.1542f,
};

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

bool fsrsParameters(const float *given, int count, float *w)
{
    switch (count) {
    case 0:
        memcpy(w, FSRS_DEFAULTS, sizeof(FSRS_DEFAULTS));
        return true;
    case 17:
        memcpy(w, given, 17 * sizeof(float));
        w[4] = w[5] * 2.0f + w[4];
        w[5] = logf(w[5] * 3.0f + 1.0f) / 3.0f;
        w[6] += 0.5f;
        w[17] = w[18] = w[19] = 0.0f;
        w[20] = FSRS5_DECAY;
        return true;
    case 19:
        memcpy(w, given, 19 * sizeof(float));
        w[19] = 0.0f;
        w[20] = FSRS5_DECAY;
        return true;
    case FSRS_PARAMS:
        memcpy(w, given, FSRS_PARAMS * sizeof(float));
        return true;
    default:
        return false;
    }
}

static float factorOf(const float *w)
{
    float decay = -w[20];
    return powf(0.9f, 1.0f / decay) - 1.0f;
}

float fsrsRetrievability(const float *w, float days, float s)
{
    s = s < FSRS_S_MIN ? FSRS_S_MIN : s;
    float t = roundf(days < 0 ? 0 : days);
    return powf(t / s * factorOf(w) + 1.0f, -w[20]);
}

float fsrsInterval(const float *w, float s, float retention)
{
    s = s < FSRS_S_MIN ? FSRS_S_MIN : s;
    retention = clampf(retention, 0.0001f, 0.9999f);
    float decay = -w[20];
    return clampf(s / factorOf(w) * (powf(retention, 1.0f / decay) - 1.0f), 0.0f, FSRS_S_MAX);
}

static float initStability(const float *w, int rating)
{
    return clampf(w[rating - 1], FSRS_S_MIN, FSRS_S_MAX);
}

static float initDifficulty(const float *w, int rating)
{
    return w[4] - expf(w[5] * (float)(rating - 1)) + 1.0f;
}

static float nextDifficulty(const float *w, float d, int rating)
{
    float delta = -w[6] * (float)(rating - 3);
    float next = d + (10.0f - d) / 9.0f * delta;
    float reverted = w[7] * initDifficulty(w, FSRS_EASY) + (1.0f - w[7]) * next;
    return clampf(reverted, D_MIN, D_MAX);
}

static float afterSuccess(const float *w, float s, float r, float d, int rating)
{
    float hard = rating == FSRS_HARD ? w[15] : 1.0f;
    float easy = rating == FSRS_EASY ? w[16] : 1.0f;
    float grow = expf(w[8]) * (11.0f - d) * powf(s, -w[9]) * (expf((1.0f - r) * w[10]) - 1.0f) * hard * easy;
    return clampf(s * (grow + 1.0f), FSRS_S_MIN, FSRS_S_MAX);
}

static float afterFailure(const float *w, float s, float r, float d)
{
    float floor_s = s / expf(w[17] * w[18]);
    float next = w[11] * powf(d, -w[12]) * (powf(s + 1.0f, w[13]) - 1.0f) * expf((1.0f - r) * w[14]);
    return clampf(next < floor_s ? next : floor_s, FSRS_S_MIN, FSRS_S_MAX);
}

static float shortTerm(const float *w, float s, int rating)
{
    float sinc = expf(w[17] * ((float)rating - 3.0f + w[18])) * powf(s, -w[19]);
    if (rating >= FSRS_HARD && sinc < 1.0f)
        sinc = 1.0f;
    return clampf(s * sinc, FSRS_S_MIN, FSRS_S_MAX);
}

FsrsState fsrsNext(const float *w, bool has_state, FsrsState state, float days, int rating)
{
    rating = rating < 1 ? 1 : rating > 4 ? 4 : rating;
    if (!has_state || state.stability <= 0.0f)
        return (FsrsState){initStability(w, rating), clampf(initDifficulty(w, rating), D_MIN, D_MAX)};
    days = roundf(days < 0 ? 0 : days);
    float s = clampf(state.stability, FSRS_S_MIN, FSRS_S_MAX);
    float d = clampf(state.difficulty, D_MIN, D_MAX);
    float r = fsrsRetrievability(w, days, s);
    float next_s = days == 0.0f      ? shortTerm(w, s, rating)
                   : rating == FSRS_AGAIN ? afterFailure(w, s, r, d)
                                          : afterSuccess(w, s, r, d, rating);
    return (FsrsState){next_s, nextDifficulty(w, d, rating)};
}

FsrsState fsrsFromSm2(const float *w, float ease, float interval, float retention)
{
    float decay = -w[20];
    float factor = factorOf(w);
    float s = (interval < FSRS_S_MIN ? FSRS_S_MIN : interval) * factor / (powf(retention, 1.0f / decay) - 1.0f);
    float d = 11.0f - (ease - 1.0f) / (expf(w[8]) * powf(s, -w[9]) * expm1f((1.0f - retention) * w[10]));
    if (!isfinite(s) || !isfinite(d))
        return (FsrsState){clampf(interval, FSRS_S_MIN, FSRS_S_MAX), 5.0f};
    return (FsrsState){clampf(s, FSRS_S_MIN, FSRS_S_MAX), clampf(d, D_MIN, D_MAX)};
}
