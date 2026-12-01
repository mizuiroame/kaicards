// A collection's stats as JSON, for test_stats.py:
//   stats_cli FOLDER FILE.colpkg NOW FSRS(0|1) RANGE DECK(- for all)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apkg.h"
#include "stats.h"

static void ints(const char *name, const int *v, int n)
{
    printf("\"%s\": [", name);
    for (int i = 0; i < n; i++)
        printf("%s%d", i ? ", " : "", v[i]);
    printf("],\n");
}

static void bars(const char *name, const StatsBars *b)
{
    char key[48];
    snprintf(key, sizeof(key), "%s_per", name);
    printf("\"%s\": %d,\n", key, b->per);
    ints(name, b->v, b->count);
}

static void print(const Stats *s)
{
    printf("{\n\"today\": [%d, %d, %d],\n", s->today_cards, s->today_seconds, s->today_again);
    ints("today_kinds", s->today_kinds, STATS_KIND_COUNT);
    printf("\"due_total\": %d, \"due_tomorrow\": %d, \"added_total\": %d,\n", s->due_total, s->due_tomorrow,
           s->added_total);
    printf("\"review_total\": %d, \"review_seconds\": %lld, \"studied_days\": %d,\n", s->review_total,
           (long long)s->review_seconds, s->studied_days);
    bars("due", &s->due);
    bars("added", &s->added);
    static const char *const KINDS[] = {"learn", "relearn", "young", "mature", "filtered"};
    for (int k = 0; k < STATS_KIND_COUNT; k++)
        bars(KINDS[k], &s->reviews[k]);
    ints("retention", s->retention[0], STATS_PERIOD_COUNT * STATS_OUTCOME_COUNT);
    ints("buttons", s->buttons[0], 12);
    ints("hours", s->hours, STATS_HOURS);
    ints("hours_correct", s->hours_correct, STATS_HOURS);
    bars("intervals", &s->intervals);
    bars("stability", &s->stability);
    bars("ease", &s->ease);
    ints("difficulty", s->difficulty, STATS_SLICES);
    ints("retrievability", s->retrievability, STATS_SLICES);
    printf("\"median_ease\": %d, \"median_difficulty\": %d, \"average_retrievability\": %d,\n", s->median_ease,
           s->median_difficulty, s->average_retrievability);
    printf("\"memory_cards\": %d, \"remembered\": %d,\n", s->memory_cards, s->remembered);
    ints("calendar", s->calendar, s->year_days);
    printf("\"streak\": %d, \"best_streak\": %d\n}\n", s->streak, s->best_streak);
}

int main(int argc, char **argv)
{
    if (argc != 7)
        return 2;
    Collection col;
    if (!colOpen(&col, argv[1]))
        return 1;
    col.rollover = 4;
    ImportResult r;
    if (!importPackage(&col, argv[2], NULL, NULL, &r)) {
        fprintf(stderr, "import: %s\n", r.error);
        return 1;
    }
    colExec(&col, atoi(argv[4]) ? "UPDATE presets SET fsrs = 1" : "UPDATE presets SET fsrs = 0");
    StatsQuery q = {.range = (StatsRange)atoi(argv[5])};
    if (strcmp(argv[6], "-") != 0)
        q.deck = colDeckEnsure(&col, argv[6]);
    static Stats s;
    if (!statsLoad(&col, &q, atoll(argv[3]), &s))
        return 1;
    print(&s);
    colClose(&col);
    return 0;
}
