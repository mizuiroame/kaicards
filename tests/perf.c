// Times KaiCards' heavy steps on a big deck (make_big_deck.py): import, the deck
// list's counts, a study session's start and answers, Browse's search, Stats.
//   run from tests/build: ./perf <deck.apkg>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "apkg.h"
#include "collection.h"
#include "daytime.h"
#include "search.h"
#include "stats.h"
#include "study.h"

static double seconds(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
    if (argc < 2)
        return 2;
    system("rm -rf /tmp/kaicards_perf && mkdir -p /tmp/kaicards_perf");
    Collection col;
    if (!colOpen(&col, "/tmp/kaicards_perf"))
        return 1;
    int64_t now = (int64_t)time(NULL);
    double t = seconds();
    ImportResult r;
    bool ok = importPackage(&col, argv[1], NULL, NULL, &r);
    printf("import: %s %.2f s, %d notes, %d cards, %d media %s\n", ok ? "ok" : "FAILED", seconds() - t, r.notes_added,
           r.cards_added, r.media_added, r.error);
    t = seconds();
    ImportResult again;
    importPackage(&col, argv[1], NULL, NULL, &again);
    printf("import again: %.2f s, kept %d\n", seconds() - t, again.notes_kept);

    t = seconds();
    Deck *decks;
    int n = colDecks(&col, &decks);
    DeckCounts *counts = calloc((size_t)n + 1, sizeof(DeckCounts));
    studyDeckCounts(&col, decks, n, now, counts);
    printf("deck list: %.3f s (%d decks)\n", seconds() - t, n);
    int64_t root = 0;
    for (int i = 0; i < n; i++)
        if (!strcmp(decks[i].name, "Big Made-up"))
            root = decks[i].id;

    t = seconds();
    StudySession s;
    studyStart(&s, &col, root, now);
    printf("study start: %.3f s (%d new, %d reviews)\n", seconds() - t, s.new_count, s.review_count);
    t = seconds();
    int answered = 0;
    Card c;
    StudyKind k;
    while (answered < 100 && studyNext(&s, now, &c, &k)) {
        studyAnswer(&s, &c, k, 3, 3000, now, NULL);
        answered++;
    }
    printf("100 answers: %.3f s (%.1f ms each)\n", seconds() - t, (seconds() - t) * 1000 / (answered ? answered : 1));
    studyFree(&s);

    t = seconds();
    BrowseRow *rows;
    int found = searchCards(&col, "deck:*", dayNumber(now, 4), &rows);
    printf("browse all: %.3f s (%d rows, capped at %d)\n", seconds() - t, found, SEARCH_MAX_RESULTS);
    free(rows);
    t = seconds();
    found = searchCards(&col, "meaning 77", dayNumber(now, 4), &rows);
    printf("browse word: %.3f s (%d rows)\n", seconds() - t, found);
    free(rows);
    colExec(&col, "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 200000) INSERT OR IGNORE"
                  " INTO revlog SELECT 1600000000000 + i * 900000, (SELECT min(id) FROM cards), 1 + i % 4, 10, i % 60, 2500,"
                  " 4000, 1 FROM n");
    t = seconds();
    static Stats st;
    StatsQuery q = {.range = STATS_ALL};
    statsLoad(&col, &q, now, &st);
    printf("stats: %.3f s (%d cards, %d reviews)\n", seconds() - t, st.total, st.review_total);
    t = seconds();
    q.deck = root;
    statsLoad(&col, &q, now, &st);
    printf("stats, a deck: %.3f s (%d cards, %d reviews)\n", seconds() - t, st.total, st.review_total);
    free(decks);
    free(counts);
    colClose(&col);
    return ok ? 0 : 1;
}
