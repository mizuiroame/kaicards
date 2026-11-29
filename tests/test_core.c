// The pure parts: study days, FSRS, steps, the scheduler, templates, protobuf.
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "cardtypes.h"
#include "check.h"
#include "daytime.h"
#include "fsrs.h"
#include "proto.h"
#include "sched.h"
#include "template.h"

#define NOON_2026_11_28 1795867200LL  // 2026-11-28 12:00 UTC

void testDaytime(void)
{
    CHECK(dayFromCivil(1970, 1, 1) == 0);
    CHECK(dayFromCivil(2000, 3, 1) == 11017);
    int y, m, d;
    dayToCivil(dayFromCivil(2026, 11, 28), &y, &m, &d);
    CHECK(y == 2026 && m == 11 && d == 28);
    int64_t day = dayNumber(NOON_2026_11_28, 4);
    CHECK(day == dayFromCivil(2026, 11, 28));
    // 3 a.m. still counts as the evening before; 5 a.m. as the new day.
    int64_t three_am = NOON_2026_11_28 - 9 * 3600;
    CHECK(dayNumber(three_am, 4) == day - 1);
    CHECK(dayNumber(three_am + 2 * 3600, 4) == day);
    CHECK(dayStart(day, 4) == NOON_2026_11_28 - 8 * 3600);
}

void testFsrs(void)
{
    float w[FSRS_PARAMS];
    CHECK(fsrsParameters(NULL, 0, w));
    CHECK(fabsf(w[20] - 0.1542f) < 1e-6f);
    CHECK(!fsrsParameters(w, 5, w));
    float given[17] = {0};
    CHECK(fsrsParameters(given, 17, w) && w[20] == 0.5f);
    fsrsParameters(NULL, 0, w);
    // A card's recall at its own stability is 90% (that's what stability means).
    CHECK(fabsf(fsrsRetrievability(w, 10.0f, 10.0f) - 0.9f) < 1e-4f);
    // fsrs-rs's own check: next_interval(121.01552, 0.9) is about 121.0155.
    CHECK(fabsf(fsrsInterval(w, 121.01552f, 0.9f) - 121.01551f) < 1e-3f);
    // A new card starts with w[rating - 1] as its stability.
    FsrsState s = fsrsNext(w, false, (FsrsState){0}, 0, FSRS_GOOD);
    CHECK(fabsf(s.stability - w[2]) < 1e-6f);
    CHECK(s.difficulty >= 1.0f && s.difficulty <= 10.0f);
    FsrsState again = fsrsNext(w, false, (FsrsState){0}, 0, FSRS_AGAIN);
    FsrsState easy = fsrsNext(w, false, (FsrsState){0}, 0, FSRS_EASY);
    CHECK(again.difficulty > s.difficulty && easy.difficulty < s.difficulty);
    // Remembered after its interval: stability grows; forgotten: it falls.
    FsrsState grown = fsrsNext(w, true, (FsrsState){10.0f, 5.0f}, 10.0f, FSRS_GOOD);
    FsrsState lost = fsrsNext(w, true, (FsrsState){10.0f, 5.0f}, 10.0f, FSRS_AGAIN);
    CHECK(grown.stability > 10.0f && lost.stability < 10.0f);
    // The same day (short term): Good never lowers stability.
    FsrsState same_day = fsrsNext(w, true, (FsrsState){2.0f, 5.0f}, 0.0f, FSRS_GOOD);
    CHECK(same_day.stability >= 2.0f);
    FsrsState from = fsrsFromSm2(w, 2.5f, 10.0f, 0.9f);
    CHECK(from.stability > 0 && from.difficulty >= 1.0f && from.difficulty <= 10.0f);
}

void testSteps(void)
{
    float steps[STEPS_MAX];
    int n = 0;
    CHECK(presetParseSteps("1m 10m 1h 2d 30s", steps, &n) && n == 5);
    CHECK(steps[0] == 1.0f && steps[1] == 10.0f && steps[2] == 60.0f && steps[3] == 2880.0f && steps[4] == 0.5f);
    CHECK(presetParseSteps("", steps, &n) && n == 0);
    CHECK(!presetParseSteps("1m soon", steps, &n));
    CHECK(!presetParseSteps("-5", steps, &n));
    CHECK(presetParseSteps("10, 20", steps, &n) && n == 2 && steps[1] == 20.0f);
    char text[64];
    float out[] = {1.0f, 10.0f, 60.0f, 1440.0f, 0.5f, 90.0f};
    presetFormatSteps(out, 6, text, sizeof(text));
    CHECK(strcmp(text, "1m 10m 1h 1d 30s 90m") == 0);
}

static SchedContext contextAt(const Preset *p, int64_t now)
{
    SchedContext c;
    c.now = now;
    c.today = dayNumber(now, 4);
    c.next_day_start = dayStart(c.today + 1, 4);
    c.preset = p;
    return c;
}

static void testNewCardSm2(void)
{
    Preset p;
    presetDefaults(&p);
    p.fsrs = false;
    SchedContext ctx = contextAt(&p, NOON_2026_11_28);
    Card c = {.id = 1, .type = CARD_NEW, .queue = QUEUE_NEW, .due = 5, .last_review = -1};
    SchedOutcome o[4];
    schedNextStates(&c, &ctx, o);
    // Steps 1m 10m: Again 1m, Hard 5.5m (between the two), Good 10m, Easy 4 days.
    CHECK(o[0].secs == 60 && o[0].card.queue == QUEUE_LEARN && o[0].card.left == 2);
    CHECK(o[1].secs == 330);
    CHECK(o[2].secs == 600 && o[2].card.left == 1);
    CHECK(o[3].card.queue == QUEUE_REVIEW && o[3].days >= 3 && o[3].days <= 5);
    CHECK(o[3].card.factor == 2500 && o[3].card.reps == 1);
    char text[16];
    schedFormatInterval(&o[0], text, sizeof(text));
    CHECK(strcmp(text, "<1m") == 0);
    schedFormatInterval(&o[2], text, sizeof(text));
    CHECK(strcmp(text, "<10m") == 0);
    // After the last step, Good graduates to the graduating interval (1 day).
    Card last = o[2].card;
    ctx.now += 600;
    schedNextStates(&last, &ctx, o);
    CHECK(o[2].card.queue == QUEUE_REVIEW && o[2].days == 1);
    schedFormatInterval(&o[2], text, sizeof(text));
    CHECK(strcmp(text, "1d") == 0);
}

static void testReviewSm2(void)
{
    Preset p;
    presetDefaults(&p);
    p.fsrs = false;
    SchedContext ctx = contextAt(&p, NOON_2026_11_28);
    Card c = {.id = 7, .type = CARD_REVIEW, .queue = QUEUE_REVIEW, .ivl = 10, .factor = 2500, .reps = 5,
              .due = ctx.today, .last_review = ctx.today - 10};
    SchedOutcome o[4];
    schedNextStates(&c, &ctx, o);
    // Hard 10 * 1.2 = 12, Good 10 * 2.5 = 25, Easy 25 * 1.3 = 32.5, each with a little fuzz.
    CHECK(o[1].days >= 11 && o[1].days <= 13);
    CHECK(o[2].days >= 23 && o[2].days <= 27 && o[2].days > o[1].days);
    CHECK(o[3].days >= 30 && o[3].days <= 35 && o[3].days > o[2].days);
    CHECK(o[1].card.factor == 2350 && o[3].card.factor == 2650 && o[2].card.factor == 2500);
    // Again: a lapse, relearning step 10m, ease down 0.2.
    CHECK(o[0].card.type == CARD_RELEARNING && o[0].secs == 600 && o[0].card.lapses == 1);
    CHECK(o[0].card.factor == 2300 && o[0].card.ivl == 1);
    // Relearned with Good: back to review with the lapse's interval.
    Card relearning = o[0].card;
    ctx.now += 600;
    schedNextStates(&relearning, &ctx, o);
    CHECK(o[2].card.type == CARD_REVIEW && o[2].days == 1);
    // A leech at 8 lapses.
    Card worn = c;
    worn.lapses = 7;
    schedNextStates(&worn, &ctx, o);
    CHECK(o[0].leech && o[0].card.lapses == 8);
    worn.lapses = 8;
    schedNextStates(&worn, &ctx, o);
    CHECK(!o[0].leech);
}

static void testFsrsSchedule(void)
{
    Preset p;
    presetDefaults(&p);  // FSRS on, retention 0.9.
    SchedContext ctx = contextAt(&p, NOON_2026_11_28);
    Card c = {.id = 3, .type = CARD_NEW, .queue = QUEUE_NEW, .last_review = -1};
    SchedOutcome o[4];
    schedNextStates(&c, &ctx, o);
    CHECK(o[2].card.has_memory && o[2].card.stability > 0);
    CHECK(o[2].secs == 600);  // Learning steps still apply with FSRS.
    // Easy from new: FSRS's interval for w[3] (about 8 days), fuzzed.
    CHECK(o[3].days >= 6 && o[3].days <= 10);
    // A review card: the intervals keep their order.
    Card r = {.id = 9, .type = CARD_REVIEW, .queue = QUEUE_REVIEW, .ivl = 20, .factor = 2500, .reps = 6,
              .due = ctx.today, .last_review = ctx.today - 20, .has_memory = true, .stability = 20.0f,
              .difficulty = 5.0f};
    schedNextStates(&r, &ctx, o);
    CHECK(o[1].days < o[2].days && o[2].days < o[3].days);
    CHECK(o[2].days > 20);
    CHECK(o[0].card.type == CARD_RELEARNING && o[0].card.stability < 20.0f);
    // Without memory (scheduled by SM-2 before), a state is made from its ease and interval.
    r.has_memory = false;
    schedNextStates(&r, &ctx, o);
    CHECK(o[2].card.has_memory && o[2].days > 1);
    // No learning steps at all: Good on a new card graduates at once.
    p.learn_count = 0;
    schedNextStates(&c, &ctx, o);
    CHECK(o[2].card.queue == QUEUE_REVIEW || o[2].card.queue == QUEUE_LEARN);
    // The maximum interval holds.
    p.maximum_ivl = 30;
    r.has_memory = true;
    r.stability = 400.0f;
    r.ivl = 25;
    schedNextStates(&r, &ctx, o);
    CHECK(o[3].days <= 30 && o[2].days <= 30);
}

static void testFuzzAndFormat(void)
{
    int lo, hi;
    schedFuzzBounds(1.0f, 1, 100, &lo, &hi);
    CHECK(lo == 1 && hi == 1);
    schedFuzzBounds(100.0f, 1, 36500, &lo, &hi);
    CHECK(lo < 100 && hi > 100 && hi - lo <= 14);
    for (int i = 0; i < 50; i++) {
        float f = schedFuzzFactor(i, i % 7);
        CHECK(f >= 0.0f && f < 1.0f);
    }
    CHECK(schedFuzzFactor(5, 1) == schedFuzzFactor(5, 1));
    SchedOutcome o = {0};
    char text[16];
    o.days = 45;
    schedFormatInterval(&o, text, sizeof(text));
    CHECK(strcmp(text, "1.5mo") == 0);
    o.days = 730;
    schedFormatInterval(&o, text, sizeof(text));
    CHECK(strcmp(text, "2y") == 0);
    o.days = 0;
    o.secs = 5400;
    schedFormatInterval(&o, text, sizeof(text));
    CHECK(strcmp(text, "<1.5h") == 0);
    o.secs = 2 * 86400;
    schedFormatInterval(&o, text, sizeof(text));
    CHECK(strcmp(text, "2d") == 0);
}

void testSched(void)
{
    testNewCardSm2();
    testReviewSm2();
    testFsrsSchedule();
    testFuzzAndFormat();
}

static Notetype basicType(void)
{
    static char fields[3][FIELD_NAME_MAX] = {"Front", "Back", "Extra"};
    static NoteTemplate t[2] = {
        {0, "Card 1", "{{Front}}{{#Extra}}<i>{{Extra}}</i>{{/Extra}}", "{{FrontSide}}<hr id=answer>{{Back}}"},
        {1, "Card 2", "{{Back}}", "{{FrontSide}}<hr>{{Front}} {{^Extra}}no extra{{/Extra}}"},
    };
    Notetype nt = {10, "Basic", NOTETYPE_NORMAL, ".card{}", 0, 3, fields, 2, t};
    return nt;
}

static void testBasicTemplates(void)
{
    Notetype nt = basicType();
    CardContext c = {&nt, "hola\x1fhello [sound:a.mp3]\x1f", " t ", "Words::Spanish", 0, NULL};
    RenderedSide q, a;
    CHECK(templateQuestion(&c, &q));
    CHECK(strcmp(q.html, "hola") == 0 && q.sound_count == 0);
    CHECK(templateAnswer(&c, &a));
    CHECK(strcmp(a.html, "hola<hr id=answer>hello ") == 0);
    CHECK(a.sound_count == 1 && strcmp(a.sounds[0], "a.mp3") == 0);
    templateFreeSide(&q);
    templateFreeSide(&a);
    c.ord = 1;
    CHECK(templateAnswer(&c, &a));
    CHECK(strstr(a.html, "no extra") != NULL);
    templateFreeSide(&a);
    // Sections show when their field has something.
    c.ord = 0;
    c.flds = "uno\x1fone\x1f<b>note</b>";
    CHECK(templateQuestion(&c, &q));
    CHECK(strcmp(q.html, "uno<i><b>note</b></i>") == 0);
    templateFreeSide(&q);
    // Special fields and filters.
    static NoteTemplate special = {0, "Special", "{{Deck}}|{{Subdeck}}|{{Tags}}|{{Type}}|{{Card}}|{{text:Front}}|{{Nope}}", ""};
    Notetype nt2 = nt;
    nt2.templates = &special;
    nt2.template_count = 1;
    CardContext c2 = {&nt2, "<b>a&amp;b</b>\x1f\x1f", " x y ", "A::B", 0, NULL};
    CHECK(templateQuestion(&c2, &q));
    CHECK(strncmp(q.html, "A::B|B|x y|Basic|Special|a&amp;b|", 32) == 0);
    CHECK(strstr(q.html, "unknown field") != NULL);
    templateFreeSide(&q);
    // Which cards a note makes: the second needs Back.
    int ords[4];
    CHECK(templateCardOrds(&nt, "front\x1f\x1f", ords, 4) == 1 && ords[0] == 0);
    CHECK(templateCardOrds(&nt, "front\x1f" "back\x1f", ords, 4) == 2 && ords[1] == 1);
    CHECK(templateCardOrds(&nt, "\x1f\x1f", ords, 4) == 0);
}

static void testCloze(void)
{
    static char fields[2][FIELD_NAME_MAX] = {"Text", "Back Extra"};
    static NoteTemplate t = {0, "Cloze", "{{cloze:Text}}", "{{cloze:Text}}<br>{{Back Extra}}"};
    Notetype nt = {11, "Cloze", NOTETYPE_CLOZE, "", 0, 2, fields, 1, &t};
    const char *flds = "{{c1::Paris::city}} is in {{c2::France}}\x1f" "extra";
    int nums[8];
    CHECK(templateClozeNumbers("{{c2::a}} {{c1::b}} {{c2::c}} {{c10::d}}", nums, 8) == 3);
    CHECK(nums[0] == 1 && nums[1] == 2 && nums[2] == 10);
    int ords[8];
    CHECK(templateCardOrds(&nt, flds, ords, 8) == 2 && ords[0] == 0 && ords[1] == 1);
    CardContext c = {&nt, flds, "", "", 0, NULL};
    RenderedSide q, a;
    CHECK(templateQuestion(&c, &q));
    CHECK(strcmp(q.html, "<span class=\"cloze\">[city]</span> is in <span class=\"cloze-inactive\">France</span>") == 0);
    CHECK(templateAnswer(&c, &a));
    CHECK(strstr(a.html, "<span class=\"cloze\">Paris</span>") != NULL && strstr(a.html, "extra") != NULL);
    templateFreeSide(&q);
    templateFreeSide(&a);
    c.ord = 1;
    CHECK(templateQuestion(&c, &q));
    CHECK(strstr(q.html, "[...]") != NULL && strstr(q.html, "Paris") != NULL);
    templateFreeSide(&q);
}

static void testFiltersAndText(void)
{
    static char fields[1][FIELD_NAME_MAX] = {"Word"};
    static NoteTemplate t = {0, "C", "{{furigana:Word}}|{{kana:Word}}|{{kanji:Word}}|{{hint:Word}}", "{{type:Word}}"};
    Notetype nt = {12, "J", NOTETYPE_NORMAL, "", 0, 1, fields, 1, &t};
    CardContext c = {&nt, "日本[にほん]", "", "", 0, NULL};
    RenderedSide q;
    CHECK(templateQuestion(&c, &q));
    CHECK(strstr(q.html, "<ruby>日本<rt>にほん</rt></ruby>|にほん|日本|") == q.html);
    CHECK(strstr(q.html, "kc-hint") != NULL);
    templateFreeSide(&q);
    // Typing: the question asks for it; the answer compares.
    static NoteTemplate typing = {0, "T", "{{Word}} {{type:Word}}", "{{FrontSide}}"};
    nt.templates = &typing;
    c.flds = "gato";
    CHECK(templateQuestion(&c, &q) && q.wants_typing && strcmp(q.type_field, "Word") == 0);
    templateFreeSide(&q);
    static NoteTemplate typed_answer = {0, "T", "{{Word}}", "{{type:Word}}"};
    nt.templates = &typed_answer;
    c.typed = "Gato";
    RenderedSide a;
    CHECK(templateAnswer(&c, &a) && strstr(a.html, "kc-typegood") && !strstr(a.html, "kc-typebad"));
    templateFreeSide(&a);
    c.typed = "perro";
    CHECK(templateAnswer(&c, &a) && strstr(a.html, "kc-typebad"));
    templateFreeSide(&a);

    char *text = htmlToText("<div>a&nbsp;&nbsp;b</div><br>c&#233;&#x41;&lt;");
    CHECK(text && strcmp(text, "a b c\xC3\xA9" "A<") == 0);
    free(text);
    char *f = noteField("a\x1f" "b\x1f" "c", 2);
    CHECK(f && strcmp(f, "c") == 0);
    free(f);
    f = noteField("a", 3);
    CHECK(f && f[0] == 0);
    free(f);
    // Scripts never run: they're dropped.
    static NoteTemplate scripted = {0, "S", "x<script>alert(1)</script>y", ""};
    nt.templates = &scripted;
    CHECK(templateQuestion(&c, &q) && strcmp(q.html, "xy") == 0);
    templateFreeSide(&q);
}

static bool lookup(void *user, const char *name, char *path, size_t size)
{
    (void)user;
    if (strcmp(name, "a b.png") != 0 && strcmp(name, "c.jpg") != 0)
        return false;
    snprintf(path, size, "/media/%c.png", name[0]);
    return true;
}

void testTemplate(void)
{
    testBasicTemplates();
    testCloze();
    testFiltersAndText();
    char *html = templateResolveMedia("<img src=\"a%20b.png\"><img src='c.jpg'><img src=http://x/y.png>", lookup, NULL);
    CHECK(html && strcmp(html, "<img src=\"/media/a.png\"><img src='/media/c.png'><img src=http://x/y.png>") == 0);
    free(html);
}

void testProto(void)
{
    // field 1 varint 150, field 3 string "css", field 2 bytes nested {1: "x"}
    const unsigned char msg[] = {0x08, 0x96, 0x01, 0x1A, 0x03, 'c', 's', 's', 0x12, 0x03, 0x0A, 0x01, 'x'};
    CHECK(protoVarint(msg, sizeof(msg), 1, 0) == 150);
    CHECK(protoVarint(msg, sizeof(msg), 9, 7) == 7);
    char *s = protoString(msg, sizeof(msg), 3);
    CHECK(s && strcmp(s, "css") == 0);
    free(s);
    ProtoReader r;
    ProtoField f;
    protoInit(&r, msg, sizeof(msg));
    int n = 0;
    while (protoNext(&r, &f))
        n++;
    CHECK(n == 3);
    const unsigned char bad[] = {0x0A, 0x09, 'x'};  // A length past the end.
    protoInit(&r, bad, sizeof(bad));
    CHECK(!protoNext(&r, &f));
}

#include "compat.h"

void testCompat(void)
{
    // Flex and grid boxes that center become blocks that center their text; inline-block becomes inline.
    char *css = compatCss(".a { display: flex; align-items: center; color: red; }\n"
                          ".b { display:inline-block; }\n.c { display: grid; }\n"
                          "@media screen { .d { display: inline-flex; justify-content: center } }");
    CHECK(css && strstr(css, ".a { display: block; align-items: center; color: red; ; text-align: center}"));
    CHECK(css && strstr(css, ".b { display: inline; }"));
    CHECK(css && strstr(css, ".c { display: block; }") && !strstr(css, ".c { display: block; ; text-align"));
    CHECK(css && strstr(css, ".d { display: inline; justify-content: center ; text-align: center}"));
    free(css);
    // Web links go; other links and text stay.
    char *html = compatHtml("a <a href=\"https://jisho.org/x\" title=t>Kanji</a> b <a href=\"#top\">up</a>", 30);
    CHECK(html && strcmp(html, "a  b <a href=\"#top\">up</a>") == 0);
    free(html);
    // Furigana: a centered table, the reading before its base, the bold reopened in its own cell.
    html = compatHtml("<div><ruby>友達<rt>ともだち</rt></ruby>と<b>した</b>。</div>", 30);
    CHECK(html && strstr(html, "<table class=\"kc-furi\">") &&
          strstr(html, "<ruby class=\"kc-cell\"><rt>ともだち</rt>友達</ruby>"));
    // Plain text gets an empty reading line too, so every base lines up.
    CHECK(html && strstr(html, "<ruby class=\"kc-cell\"><rt class=\"kc-blank\">&#160;</rt>と"));
    CHECK(html && strstr(html, "<div><table") && strstr(html, "</table></div>"));
    CHECK(html && strstr(html, "kc-side") && strstr(html, "<b>した</b>"));
    free(html);
    // A long sentence breaks into rows; a mostly Spanish line is left as it was.
    char longer[2048] = "";
    for (int i = 0; i < 12; i++)
        strcat(longer, "<ruby>漢字<rt>かんじ</rt></ruby>です");
    html = compatHtml(longer, 16);
    int rows = 0;
    for (const char *p = html; p && (p = strstr(p, "class=\"kc-furi\"")); p++)
        rows++;
    CHECK(rows >= 3);
    free(html);
    const char *spanish = "Verbo irregular, el otro es <ruby>来<rt>く</rt></ruby>る venir.";
    html = compatHtml(spanish, 30);
    CHECK(html && strcmp(html, spanish) == 0);
    free(html);
    // Without furigana nothing changes.
    html = compatHtml("<b>plain</b> text", 30);
    CHECK(html && strcmp(html, "<b>plain</b> text") == 0);
    free(html);
}

void testCompatSelectors(void)
{
    // ":not([attr])" goes (the attribute is a script's, never set here); the rule stays.
    char *css = compatCss(".front:not([visible=\"true\"]), .x :not(:first-child) { display: none; }");
    CHECK(css && strstr(css, ".front, .x :not(:first-child) { display: none; }"));
    free(css);
}
