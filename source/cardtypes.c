// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cardtypes.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void presetDefaults(Preset *p)
{
    memset(p, 0, sizeof(*p));
    p->id = 1;
    snprintf(p->name, sizeof(p->name), "Default");
    p->new_per_day = 20;
    p->reviews_per_day = 200;
    p->learn_steps[0] = 1.0f;
    p->learn_steps[1] = 10.0f;
    p->learn_count = 2;
    p->relearn_steps[0] = 10.0f;
    p->relearn_count = 1;
    p->graduating_ivl = 1;
    p->easy_ivl = 4;
    p->starting_ease = 2.5f;
    p->easy_bonus = 1.3f;
    p->hard_multiplier = 1.2f;
    p->interval_modifier = 1.0f;
    p->lapse_multiplier = 0.0f;
    p->minimum_lapse_ivl = 1;
    p->maximum_ivl = 36500;
    p->leech_threshold = 8;
    p->leech_suspend = false;
    p->fsrs = true;  // KaiCards schedules with FSRS unless a deck's options say SM-2.
    p->desired_retention = 0.9f;
}

bool presetParseSteps(const char *text, float *steps, int *count)
{
    float parsed[STEPS_MAX];
    int n = 0;
    const char *s = text;
    while (*s) {
        while (*s == ' ' || *s == ',')
            s++;
        if (!*s)
            break;
        char *end;
        float v = strtof(s, &end);
        if (end == s || v <= 0 || n == STEPS_MAX)
            return false;
        char unit = (char)tolower((unsigned char)*end);
        float minutes = unit == 's' ? v / 60.0f : unit == 'h' ? v * 60.0f : unit == 'd' ? v * 1440.0f : v;
        if (unit == 's' || unit == 'm' || unit == 'h' || unit == 'd')
            end++;
        else if (*end && *end != ' ' && *end != ',')
            return false;
        parsed[n++] = minutes;
        s = end;
    }
    memcpy(steps, parsed, (size_t)n * sizeof(float));
    *count = n;
    return true;
}

static void formatStep(float minutes, char *out, size_t size)
{
    if (minutes < 1.0f)
        snprintf(out, size, "%gs", (double)(minutes * 60.0f));
    else if (minutes >= 1440.0f && (int)minutes % 1440 == 0)
        snprintf(out, size, "%dd", (int)minutes / 1440);
    else if (minutes >= 60.0f && (int)minutes % 60 == 0)
        snprintf(out, size, "%dh", (int)minutes / 60);
    else
        snprintf(out, size, "%gm", (double)minutes);
}

void presetFormatSteps(const float *steps, int count, char *out, int size)
{
    int used = 0;
    out[0] = 0;
    for (int i = 0; i < count && used < size; i++) {
        char one[24];
        formatStep(steps[i], one, sizeof(one));
        used += snprintf(out + used, (size_t)(size - used), "%s%s", i ? " " : "", one);
    }
}
