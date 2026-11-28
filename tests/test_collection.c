// The collection on SQLite (through KaiCards' own VFS), study sessions, and
// importing the real Anki files make_fixtures.py writes.
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "apkg.h"
#include "check.h"
#include "collection.h"
#include "daytime.h"
#include "sqlite3.h"
#include "study.h"
#include "template.h"

#define NOW 1795867200LL  // 2026-11-28 12:00 UTC

static void freshFolder(const char *path)
{
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "rm -rf %s && mkdir -p %s", path, path);
    CHECK(system(cmd) == 0);
}

static int countRows(Collection *col, const char *sql)
{
    sqlite3_stmt *st = colPrepare(col, sql);
    int n = st && sqlite3_step(st) == SQLITE_ROW ? sqlite3_column_int(st, 0) : -1;
    sqlite3_finalize(st);
    return n;
}

void testCollection(void)
{
    const char *folder = TMP_ROOT "/col";
    freshFolder(folder);
    Collection col;
    CHECK(colOpen(&col, folder));
    // A new collection has the Default deck and preset, and Basic and Cloze.
    Deck d;
    CHECK(colDeckGet(&col, DEFAULT_DECK_ID, &d) && strcmp(d.name, "Default") == 0);
    Preset p;
    CHECK(colPresetGet(&col, DEFAULT_PRESET_ID, &p) && p.fsrs && p.new_per_day == 20 && p.learn_count == 2);
    Notetype basic;
    CHECK(colNotetypeGet(&col, 1, &basic) && basic.field_count == 2 && basic.template_count == 1);

    // Decks: parents made, tree order, levels.
    int64_t kanji = colDeckEnsure(&col, " Japanese :: Kanji ");
    int64_t japanese = colDeckEnsure(&col, "japanese");
    CHECK(kanji && japanese && kanji != japanese);
    CHECK(colDeckEnsure(&col, "Japanese::Kanji") == kanji);
    colDeckEnsure(&col, "Japanese Food");
    Deck *decks;
    int n = colDecks(&col, &decks);
    CHECK(n == 4);
    CHECK(strcmp(decks[1].name, "Japanese") == 0 && strcmp(decks[2].name, "Japanese::Kanji") == 0);
    CHECK(strcmp(decks[3].name, "Japanese Food") == 0);
    free(decks);
    CHECK(deckLevels("A::B::C") == 3 && strcmp(deckLeaf("A::B::C"), "C") == 0);
    int64_t tree[8];
    CHECK(colDeckTree(&col, japanese, tree, 8) == 2);

    // Notes and their cards.
    Note note = {0};
    note.tags = " test ";
    note.flds = "front\x1f" "back";
    CHECK(colNoteAdd(&col, &note, &basic, kanji) == 1);
    CHECK(note.id > 0 && note.guid[0]);
    Note read;
    CHECK(colNoteGet(&col, note.id, &read) && strcmp(read.flds, "front\x1f" "back") == 0);
    noteFree(&read);
    CHECK(colNoteAddTag(&col, note.id, "leech"));
    CHECK(colNoteGet(&col, note.id, &read) && strstr(read.tags, " leech ") && strstr(read.tags, "test"));
    noteFree(&read);
    CHECK(countRows(&col, "SELECT count(*) FROM cards WHERE type = 0 AND queue = 0") == 1);
    Note empty = {0};
    empty.tags = "";
    empty.flds = "\x1f";
    CHECK(colNoteAdd(&col, &empty, &basic, kanji) == 0);

    // Media get ASCII names.
    char file[128], path[700];
    CHECK(colMediaAdd(&col, "caf\xC3\xA9 menu.png", file, sizeof(file)));
    for (const char *c = file; *c; c++)
        CHECK((unsigned char)*c < 0x80 && *c != ' ');
    CHECK(strstr(file, ".png") != NULL);
    CHECK(colMediaPath(&col, "caf\xC3\xA9 menu.png", path, sizeof(path)) && strstr(path, file));
    char again[128];
    CHECK(colMediaAdd(&col, "caf\xC3\xA9 menu.png", again, sizeof(again)) && strcmp(again, file) == 0);

    // Presets.
    int64_t custom = colPresetAdd(&col, "Fast");
    CHECK(custom > 1);
    CHECK(colPresetGet(&col, custom, &p));
    p.fsrs = false;
    p.learn_count = 3;
    p.learn_steps[2] = 60.0f;
    p.weight_count = 2;
    p.weights[0] = 0.5f;
    p.weights[1] = 1.25f;
    CHECK(colPresetSave(&col, &p));
    Preset back;
    CHECK(colPresetGet(&col, custom, &back) && !back.fsrs && back.learn_count == 3 && back.learn_steps[2] == 60.0f);
    CHECK(back.weight_count == 2 && back.weights[1] == 1.25f);

    // Renaming carries subdecks; deleting removes cards and lonely notes.
    CHECK(colDeckRename(&col, japanese, "Nihongo"));
    CHECK(colDeckGet(&col, kanji, &d) && strcmp(d.name, "Nihongo::Kanji") == 0);
    CHECK(!colDeckRename(&col, kanji, "Japanese Food"));
    CHECK(colDeckDelete(&col, japanese));
    CHECK(!colDeckGet(&col, kanji, &d));
    CHECK(countRows(&col, "SELECT count(*) FROM notes") == 0);
    notetypeFree(&basic);
    colClose(&col);

    // It opens again with what it had.
    CHECK(colOpen(&col, folder));
    CHECK(colPresetGet(&col, custom, &back) && strcmp(back.name, "Fast") == 0);
    colClose(&col);
}

static int64_t addBasic(Collection *col, int64_t did, const char *front)
{
    Notetype nt;
    colNotetypeGet(col, 1, &nt);
    char flds[128];
    snprintf(flds, sizeof(flds), "%s\x1f" "answer", front);
    Note n = {0};
    n.tags = "";
    n.flds = flds;
    colNoteAdd(col, &n, &nt, did);
    notetypeFree(&nt);
    return n.id;
}

void testStudy(void)
{
    const char *folder = TMP_ROOT "/study";
    freshFolder(folder);
    Collection col;
    CHECK(colOpen(&col, folder));
    int64_t parent = colDeckEnsure(&col, "Lang");
    int64_t child = colDeckEnsure(&col, "Lang::Words");
    for (int i = 0; i < 30; i++) {
        char front[32];
        snprintf(front, sizeof(front), "word %d", i);
        addBasic(&col, i < 25 ? child : parent, front);
    }
    // A review card due today.
    int64_t nid = addBasic(&col, child, "old one");
    sqlite3_stmt *st = colPrepare(&col, "SELECT id FROM cards WHERE nid = ?");
    sqlite3_bind_int64(st, 1, nid);
    sqlite3_step(st);
    int64_t review_id = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    Card rc;
    CHECK(colCardGet(&col, review_id, &rc));
    rc.type = CARD_REVIEW;
    rc.queue = QUEUE_REVIEW;
    rc.ivl = 5;
    rc.factor = 2500;
    rc.due = dayNumber(NOW, 4);
    rc.last_review = rc.due - 5;
    CHECK(colCardSave(&col, &rc));

    Deck *decks;
    int n = colDecks(&col, &decks);
    DeckCounts counts[8];
    CHECK(studyDeckCounts(&col, decks, n, NOW, counts));
    for (int i = 0; i < n; i++) {
        if (decks[i].id == parent)  // 20 new a day, for the deck with its subdeck.
            CHECK(counts[i].new_count == 20 && counts[i].review_count == 1);
        if (decks[i].id == child)
            CHECK(counts[i].new_count == 20 && counts[i].review_count == 1);
    }
    free(decks);

    StudySession s;
    CHECK(studyStart(&s, &col, parent, NOW));
    DeckCounts left = studyRemaining(&s, NOW);
    CHECK(left.new_count == 20 && left.review_count == 1 && left.learn_count == 0);
    Card card;
    StudyKind kind;
    CHECK(studyNext(&s, NOW, &card, &kind));
    bool leech = false;
    CHECK(studyAnswer(&s, &card, kind, 3, 4000, NOW, &leech));
    CHECK(countRows(&col, "SELECT count(*) FROM revlog") == 1);
    // Undo puts it back as it was, and shows it again.
    int64_t undone = 0;
    CHECK(studyUndo(&s, &undone) && undone == card.id);
    CHECK(countRows(&col, "SELECT count(*) FROM revlog") == 0);
    Card first;
    CHECK(studyNext(&s, NOW, &first, &kind) && first.id == card.id && first.queue == card.queue);
    // Studying everything: new cards go to learning, come back after their step.
    CHECK(studyAnswer(&s, &first, kind, 3, 2000, NOW, NULL));  // The card shown again after the undo.
    int answered = 1;
    int64_t now = NOW + 30;
    while (studyNext(&s, now, &card, &kind) && answered < 200) {
        if (kind == STUDY_LEARN && card.queue == QUEUE_LEARN && card.due > now)
            break;  // Only learning steps shown early are left (learning ahead): stop there.
        studyAnswer(&s, &card, kind, 3, 2000, now, NULL);
        answered++;
        now += 30;
    }
    CHECK(answered >= 21);
    left = studyRemaining(&s, now);
    CHECK(left.new_count == 0 && left.review_count == 0);
    CHECK(left.learn_count > 0);  // Waiting for their 10-minute step.
    CHECK(studyNextLearning(&s, now) > now);
    studyFree(&s);
    // Today's limit is spent: the deck list shows no new cards.
    n = colDecks(&col, &decks);
    CHECK(studyDeckCounts(&col, decks, n, now, counts));
    for (int i = 0; i < n; i++)
        if (decks[i].id == parent)
            CHECK(counts[i].new_count == 0);
    free(decks);
    int cards = 0, seconds = 0;
    studyToday(&col, now, &cards, &seconds);
    CHECK(cards == answered && seconds >= answered * 2 - 1);
    // Tomorrow, the limit is back.
    n = colDecks(&col, &decks);
    CHECK(studyDeckCounts(&col, decks, n, now + 86400, counts));
    for (int i = 0; i < n; i++)
        if (decks[i].id == parent)
            CHECK(counts[i].new_count == 10);  // 30 cards, 20 seen.
    free(decks);
    // Suspend and bury.
    CHECK(studySetSuspended(&col, review_id, true));
    CHECK(colCardGet(&col, review_id, &card) && card.queue == QUEUE_SUSPENDED);
    CHECK(studySetSuspended(&col, review_id, false));
    CHECK(colCardGet(&col, review_id, &card) && card.queue >= 0);
    CHECK(studyBury(&col, review_id));
    studyUnburyIfNewDay(&col, now + 86400);
    CHECK(colCardGet(&col, review_id, &card) && card.queue >= 0);
    // A day-long learning step, buried, comes back to the day queue (its due is a day, not a time).
    card.type = CARD_LEARNING;
    card.queue = QUEUE_DAY_LEARN;
    card.due = dayNumber(now, 4) + 3;
    CHECK(colCardSave(&col, &card) && studyBury(&col, review_id));
    studyUnburyIfNewDay(&col, now + 2 * 86400);
    CHECK(colCardGet(&col, review_id, &card) && card.queue == QUEUE_DAY_LEARN);

    // Undo while a card of another kind is shown: that card is shown again after the undone one.
    int64_t fresh = colDeckEnsure(&col, "Fresh");
    addBasic(&col, fresh, "one");
    addBasic(&col, fresh, "two");
    StudySession u;
    CHECK(studyStart(&u, &col, fresh, now + 2 * 86400));
    Card first_card, second_card, again_card;
    StudyKind k1, k2, k3;
    CHECK(studyNext(&u, now + 2 * 86400, &first_card, &k1));
    CHECK(studyAnswer(&u, &first_card, k1, 4, 1000, now + 2 * 86400, NULL));
    CHECK(studyNext(&u, now + 2 * 86400, &second_card, &k2) && second_card.id != first_card.id);
    CHECK(studyUndo(&u, NULL));
    studyPutBack(&u, k2);
    CHECK(studyNext(&u, now + 2 * 86400, &again_card, &k3) && again_card.id == first_card.id);
    CHECK(studyAnswer(&u, &again_card, k3, 4, 1000, now + 2 * 86400, NULL));
    CHECK(studyNext(&u, now + 2 * 86400, &again_card, &k3) && again_card.id == second_card.id);
    studyFree(&u);

    // An edited cloze note gets the card of its new number.
    Notetype cloze;
    CHECK(colNotetypeGet(&col, 2, &cloze));
    Note cn = {0};
    cn.tags = "";
    cn.flds = "{{c1::a}} b\x1f";
    CHECK(colNoteAdd(&col, &cn, &cloze, fresh) == 1);
    char *edited = strdup("{{c1::a}} {{c2::b}}\x1f");
    cn.flds = edited;
    CHECK(colNoteSave(&col, &cn, &cloze));
    CHECK(colNoteAddMissingCards(&col, &cn, &cloze, 0) == 1);
    CHECK(colNoteAddMissingCards(&col, &cn, &cloze, 0) == 0);
    free(edited);
    notetypeFree(&cloze);
    colClose(&col);
}

static void importOne(const char *file, bool expect_history)
{
    char folder[128], path[256];
    snprintf(folder, sizeof(folder), TMP_ROOT "/import-%s", file);
    freshFolder(folder);
    snprintf(path, sizeof(path), FIXTURES "/%s", file);
    Collection col;
    CHECK(colOpen(&col, folder));
    ImportResult r;
    bool ok = importPackage(&col, path, NULL, NULL, &r);
    if (!ok)
        fprintf(stderr, "import %s: %s\n", file, r.error);
    CHECK(ok);
    // 4 reversed notes (2 cards each), 2 basic, 1 cloze with 2 numbers: 7 notes, 12 cards.
    CHECK(r.notes_added == 7 && r.cards_added == 12);
    CHECK(r.media_added == 3);
    CHECK(countRows(&col, "SELECT count(*) FROM decks WHERE name = 'Zentari::Verbs'") == 1);
    CHECK(countRows(&col, "SELECT count(*) FROM decks WHERE name = 'Made-up Places'") == 1);
    CHECK(countRows(&col, "SELECT count(*) FROM notetypes WHERE kind = 1") >= 1);
    // The media are on the card under ASCII names, and the cards' HTML finds them.
    char media[700];
    CHECK(colMediaPath(&col, "caf\xC3\xA9.png", media, sizeof(media)));
    struct stat st;
    CHECK(stat(media, &st) == 0 && st.st_size > 60);
    FILE *f = fopen(media, "rb");
    unsigned char sig[4] = {0};
    if (f) {
        CHECK(fread(sig, 1, 4, f) == 4);
        fclose(f);
    }
    CHECK(sig[0] == 0x89 && sig[1] == 'P');  // Decompressed: a real PNG.
    CHECK(colMediaPath(&col, "tone.wav", media, sizeof(media)));
    if (expect_history) {
        // The five answers came with the cards: reviews, learning states, FSRS memory.
        CHECK(countRows(&col, "SELECT count(*) FROM revlog") == 5);
        CHECK(countRows(&col, "SELECT count(*) FROM cards WHERE type != 0") >= 3);
        CHECK(countRows(&col, "SELECT count(*) FROM cards WHERE stability IS NOT NULL") >= 3);
        CHECK(countRows(&col, "SELECT count(*) FROM cards WHERE type != 0 AND last_review < 0") == 0);
    }
    // The cloze card renders its own number.
    sqlite3_stmt *q = colPrepare(&col, "SELECT n.mid, n.flds FROM notes n JOIN notetypes t ON t.id = n.mid WHERE t.kind = 1");
    if (q && sqlite3_step(q) == SQLITE_ROW) {
        Notetype nt;
        CHECK(colNotetypeGet(&col, sqlite3_column_int64(q, 0), &nt));
        CardContext c = {&nt, (const char *)sqlite3_column_text(q, 1), "", "Made-up Places", 0, NULL};
        RenderedSide side;
        CHECK(templateQuestion(&c, &side) && strstr(side.html, "[a city]") && strstr(side.html, "Ostra"));
        templateFreeSide(&side);
        notetypeFree(&nt);
    } else {
        CHECK(false);
    }
    sqlite3_finalize(q);
    // Importing the same file again keeps what's there.
    ImportResult again;
    CHECK(importPackage(&col, path, NULL, NULL, &again));
    CHECK(again.notes_added == 0 && again.notes_kept == 7 && again.cards_added == 0);
    CHECK(countRows(&col, "SELECT count(*) FROM cards") == 12);
    colClose(&col);
}

static bool cancelAtOnce(void *user, float fraction)
{
    (void)user;
    (void)fraction;
    return false;
}

void testImport(void)
{
    importOne("latest.apkg", true);
    importOne("legacy.apkg", true);
    importOne("full.colpkg", true);
    // Not a deck, and a cancelled import, leave the collection as it was.
    const char *folder = TMP_ROOT "/import-bad";
    freshFolder(folder);
    Collection col;
    CHECK(colOpen(&col, folder));
    ImportResult r;
    FILE *f = fopen(TMP_ROOT "/notzip.apkg", "wb");
    if (f) {
        fputs("hello", f);
        fclose(f);
    }
    CHECK(!importPackage(&col, TMP_ROOT "/notzip.apkg", NULL, NULL, &r) && r.error[0]);
    CHECK(!importPackage(&col, FIXTURES "/latest.apkg", cancelAtOnce, NULL, &r));
    CHECK(countRows(&col, "SELECT count(*) FROM notes") == 0);
    CHECK(access(TMP_ROOT "/import-bad/import.tmp", F_OK) != 0);  // The unpacked copy is gone.
    colClose(&col);
}
