// Renders KaiCards' screens on the PC with the made-up decks of
// ../make_fixtures.py (imported through the real importer), driven by the
// same button and touch code as on the console, and checks that every touch
// target can be reached (none hidden under another). Problems make it fail.
//   run from tests/preview/build: ./preview <out folder>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "buttons.h"
#include "cardview.h"
#include "font.h"
#include "font_bold_ttf.h"
#include "font_regular_ttf.h"
#include "languages.h"
#include "gfx.h"
#include "ui.h"
#include "ui_hit.h"

extern const char *g_preview_typed;
extern int g_preview_sounds_played;

static uint32_t g_pixels[GFX_FB_WIDTH * GFX_FB_HEIGHT];
static int g_problems;
static const char *g_dir;
static uint64_t g_now = 1000000000ull;

static bool writePpm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    int w = gfxFbWidth(), h = gfxFbHeight();
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; i++) {
        uint32_t p = g_pixels[i];
        unsigned char rgb[3] = {p & 0xFF, (p >> 8) & 0xFF, (p >> 16) & 0xFF};
        fwrite(rgb, 1, 3, f);
    }
    return fclose(f) == 0;
}

static void draw(App *app)
{
    gfxSetTarget(g_pixels, (uint32_t)gfxFbWidth());
    uiDraw(app, g_now);
    gfxSetTarget(NULL, 0);
}

static bool isBackground(const HitRegion *r)
{
    return r->kind == HIT_LIST || r->kind == HIT_OVERLAY_OUT || r->kind == HIT_CARD ||
           ((r->kind == HIT_MENU_ITEM || r->kind == HIT_ROW || r->kind == HIT_PICK) && r->arg < 0);
}

// Every target's middle must find that target (not one drawn over it). The ones under an open panel don't count.
static void checkTouch(const char *name)
{
    int first = 0;
    for (int i = 0; i < uiHitCount(); i++)
        if (uiHitAt(i)->kind == HIT_OVERLAY_OUT)
            first = i;
    for (int i = first; i < uiHitCount(); i++) {
        const HitRegion *r = uiHitAt(i);
        if (r->w <= 0 || r->h <= 0 || isBackground(r))
            continue;
        if (r->x < 0 || r->y < 0 || r->x + r->w > gfxLayoutWidth() + 1 || r->y + r->h > gfxLayoutHeight() + 1) {
            printf("TOUCH: %s: kind %d arg %d at %d,%d %dx%d goes off the screen\n", name, r->kind, r->arg, r->x, r->y,
                   r->w, r->h);
            g_problems++;
        }
        const HitRegion *found = uiHitFind(r->x + r->w / 2, r->y + r->h / 2);
        if (found && found->kind == HIT_NOTICE)
            continue;
        if (found != r && !(found && found->kind == r->kind && found->arg == r->arg)) {
            printf("TOUCH: %s: kind %d arg %d at %d,%d is covered by kind %d\n", name, r->kind, r->arg, r->x, r->y,
                   found ? (int)found->kind : -1);
            g_problems++;
        }
    }
}

static void shot(App *app, const char *name)
{
    app->notices = (Notices){0};
    draw(app);
    checkTouch(name);
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", g_dir, name);
    if (!writePpm(path))
        fprintf(stderr, "cannot write %s\n", path);
}

// A shot with the notices of the steps before it, as they'd show.
static void shotWithNotices(App *app, const char *name)
{
    draw(app);
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", g_dir, name);
    writePpm(path);
}

static void press(App *app, uint64_t buttons)
{
    g_now += 300000000ull;
    appHandleButtons(app, buttons, g_now);
    appUpdate(app, g_now);
    draw(app);  // The touch targets of what's now on screen.
}

// A tap on the first target of kind (and arg, unless -1), as a finger would: down, then up.
static bool tap(App *app, HitKind kind, int arg)
{
    draw(app);
    for (int i = uiHitCount() - 1; i >= 0; i--) {
        const HitRegion *r = uiHitAt(i);
        if (r->kind != kind || (arg >= 0 && r->arg != arg))
            continue;
        int x = r->x + r->w / 2, y = r->y + r->h / 2;
        g_now += 16000000ull;
        appHandleTouch(app, true, x, y, g_now);
        g_now += 80000000ull;
        appHandleTouch(app, false, x, y, g_now);
        appUpdate(app, g_now);
        return true;
    }
    printf("PREVIEW: no target of kind %d arg %d to tap\n", (int)kind, arg);
    g_problems++;
    return false;
}

static void expect(bool ok, const char *what)
{
    if (!ok) {
        printf("PREVIEW: %s\n", what);
        g_problems++;
    }
}

static void waitImport(App *app)
{
    for (int i = 0; i < 3000 && app->panel == PANEL_IMPORTING; i++) {
        struct timespec ts = {0, 5000000};
        nanosleep(&ts, NULL);
        g_now += 16000000ull;
        appUpdate(app, g_now);
    }
}

static int lineOf(const App *app, const char *deck)
{
    for (int i = 0; i < app->line_count; i++)
        if (!strcmp(app->decks[app->lines[i].deck].name, deck))
            return i;
    return -1;
}

static void settingsShots(App *app)
{
    press(app, HidNpadButton_Plus);
    MenuItem rows[MENU_COUNT];
    int n = appMenuRows(app, rows);
    for (int i = 0; i < n; i++)
        if (rows[i] == MENU_SETTINGS)
            app->menu_cursor = i;
    press(app, HidNpadButton_A);
    shot(app, "20-settings");
    static const char *const NAMES[] = {"21-settings-study", "22-settings-display", "23-settings-about"};
    for (int page = 0; page < 3; page++) {
        app->settings_cursor = page;
        press(app, HidNpadButton_A);
        shot(app, NAMES[page]);
        press(app, HidNpadButton_B);
    }
    press(app, HidNpadButton_B);
    expect(app->panel == PANEL_NONE, "B on Settings' main page closes it");
}

static void optionsShots(App *app)
{
    press(app, HidNpadButton_X);
    expect(app->panel == PANEL_OPTIONS, "X opens the deck's options");
    shot(app, "24-options");
    static const char *const NAMES[] = {"25-options-limits", "26-options-new", "27-options-lapses",
                                        "28-options-scheduler", "29-options-burying"};
    for (int page = 0; page < 5; page++) {
        app->options_cursor = page + 1;
        press(app, HidNpadButton_A);
        shot(app, NAMES[page]);
        if (page == 0) {  // New cards a day, one more with right, and back.
            int before = app->options_preset.new_per_day;
            press(app, HidNpadButton_Right);
            expect(app->options_preset.new_per_day == before + 1, "Right raises new cards a day");
            press(app, HidNpadButton_Left);
        }
        if (page == 3) {  // SM-2's rows, then back to FSRS.
            press(app, HidNpadButton_Right);
            shot(app, "28-options-scheduler-sm2");
            press(app, HidNpadButton_Right);
            expect(app->options_preset.fsrs, "the scheduler steps back to FSRS");
        }
        press(app, HidNpadButton_B);
    }
    app->options_cursor = 0;
    press(app, HidNpadButton_A);  // The preset's list.
    shot(app, "30-pick-preset");
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
    expect(app->panel == PANEL_NONE, "B closes the options");
}

static void studyShots(App *app)
{
    int line = lineOf(app, "Zentari::Verbs");
    expect(line >= 0, "the imported deck Zentari::Verbs is in the list");
    if (line < 0)
        return;
    tap(app, HIT_DECK, line);
    expect(app->view == VIEW_OVERVIEW, "a tap on a deck opens its overview");
    shot(app, "06-overview");
    press(app, HidNpadButton_A);
    expect(app->view == VIEW_REVIEW && app->has_card, "A studies the deck");
    shot(app, "07-review-question");
    int sounds = g_preview_sounds_played;
    tap(app, HIT_SHOW_ANSWER, -1);
    expect(app->answer_shown, "a tap on Show answer shows it");
    expect(g_preview_sounds_played > sounds || app->sound_count == 0, "the answer's sound plays");
    shot(app, "08-review-answer");
    press(app, HidNpadButton_R);  // Good.
    expect(!app->answer_shown, "R answers Good and the next card comes");
    press(app, HidNpadButton_A);
    tap(app, HIT_ANSWER, 0);  // Again, by touch.
    press(app, HidNpadButton_Minus);
    expect(app->has_card, "- undoes the answer");
    press(app, HidNpadButton_Plus);
    shot(app, "09-review-menu");
    press(app, HidNpadButton_B);
    for (int i = 0; i < 40 && app->has_card; i++) {
        press(app, HidNpadButton_A);
        press(app, HidNpadButton_ZR);  // Easy: graduates at once.
    }
    shot(app, "10-review-done");
    press(app, HidNpadButton_B);
    expect(app->view == VIEW_OVERVIEW, "B leaves the reviewer for the overview");
    press(app, HidNpadButton_B);
    // The picture and the cloze, in day colors too.
    line = lineOf(app, "Made-up Places");
    app->deck_cursor = line;
    press(app, HidNpadButton_A);
    press(app, HidNpadButton_A);
    shot(app, "11-review-picture");
    press(app, HidNpadButton_A);
    shot(app, "12-review-picture-answer");
    app->prefs.night = false;
    appRenderCard(app);
    shot(app, "13-review-day-colors");
    app->prefs.night = true;
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
}

static void editorShots(App *app)
{
    press(app, HidNpadButton_Y);
    expect(app->view == VIEW_EDITOR, "Y opens Add");
    g_preview_typed = "to dream";
    press(app, HidNpadButton_A);  // The first field.
    app->editor_cursor = 3;
    g_preview_typed = "sondari";
    press(app, HidNpadButton_A);
    shot(app, "14-add");
    app->editor_cursor = 0;
    press(app, HidNpadButton_A);
    shot(app, "15-pick-notetype");
    press(app, HidNpadButton_B);
    tap(app, HIT_EDIT_SAVE, -1);
    shotWithNotices(app, "16-added");
    press(app, HidNpadButton_B);
    expect(app->view == VIEW_HOME, "B leaves Add");
}

static void browseShots(App *app)
{
    press(app, HidNpadButton_ZR);
    expect(app->tab == TAB_BROWSE, "ZR goes to Browse");
    appUpdate(app, g_now);
    shot(app, "17-browse");
    g_preview_typed = "tag:verbs";
    tap(app, HIT_SEARCH, -1);
    expect(app->browse_count > 0, "tag:verbs finds the verbs");
    press(app, HidNpadButton_A);
    expect(app->view == VIEW_PREVIEW, "A previews the card");
    shot(app, "18-preview");
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_ZR);
    appUpdate(app, g_now);
    shot(app, "19-stats");
    press(app, HidNpadButton_ZR);
    expect(app->tab == TAB_DECKS, "ZR comes round to Decks");
}

// The screenshots for the README and the catalogs, with the made-up Japanese deck
// (make_demo_deck.py) imported: the deck list, a card's answer, the stats.
static void storeShots(App *app)
{
    int at = -1;
    for (int i = 0; i < app->import_count; i++)
        if (!strcmp(app->import_files[i].name, "demo.apkg"))
            at = i;
    press(app, HidNpadButton_Minus);
    for (int i = 0; i < app->import_count; i++)
        if (!strcmp(app->import_files[i].name, "demo.apkg"))
            at = i;
    expect(at >= 0, "demo.apkg is in the import folder");
    if (at < 0)
        return;
    app->import_cursor = at;
    press(app, HidNpadButton_A);
    waitImport(app);
    app->deck_cursor = lineOf(app, "Japanese::Everyday words");
    app->deck_scroll = 0;
    shot(app, "store-1-decks");
    press(app, HidNpadButton_A);
    press(app, HidNpadButton_A);
    press(app, HidNpadButton_A);  // Its answer.
    shot(app, "store-2-answer");
    press(app, HidNpadButton_R);
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_ZL);  // Stats.
    appUpdate(app, g_now);
    shot(app, "store-3-stats");
    press(app, HidNpadButton_ZR);
}

// The longest language's words must fit too: a few screens in Spanish.
static void spanishShots(App *app)
{
    expect(languageUse("es"), "Spanish is in the app");
    snprintf(app->prefs.language, sizeof(app->prefs.language), "es");
    shot(app, "es-01-decks");
    app->deck_cursor = lineOf(app, "Zentari::Verbs");
    press(app, HidNpadButton_A);
    shot(app, "es-02-overview");
    press(app, HidNpadButton_A);
    if (app->has_card) {
        shot(app, "es-03-question");
        press(app, HidNpadButton_A);
        shot(app, "es-04-answer");
    } else {
        shot(app, "es-03-done");
    }
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_X);
    app->options_cursor = 4;  // Scheduler.
    press(app, HidNpadButton_A);
    shot(app, "es-05-options-scheduler");
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_B);
    press(app, HidNpadButton_Plus);
    shot(app, "es-06-menu");
    press(app, HidNpadButton_B);
    languageUse("en");
    snprintf(app->prefs.language, sizeof(app->prefs.language), "en");
}

int main(int argc, char **argv)
{
    g_dir = argc > 1 ? argv[1] : "shots";
    mkdir(g_dir, 0777);
    setenv("TZ", "UTC", 1);
    if (!fontInit()) {
        fprintf(stderr, "fonts\n");
        return 1;
    }
    CardFont fonts[CARD_FONT_COUNT] = {{font_regular_ttf, font_regular_ttf_size}, {font_bold_ttf, font_bold_ttf_size}};
    // Screenshots: a CJK font standing in for the console's (KAICARDS_CJK_FONT; never in the repository).
    const char *cjk_path = getenv("KAICARDS_CJK_FONT");
    FILE *cjk_file = cjk_path ? fopen(cjk_path, "rb") : NULL;
    if (cjk_file) {
        fseek(cjk_file, 0, SEEK_END);
        long size = ftell(cjk_file);
        fseek(cjk_file, 0, SEEK_SET);
        void *data = malloc((size_t)size);
        if (data && fread(data, 1, (size_t)size, cjk_file) == (size_t)size)
            for (int i = CARD_FONT_JAPANESE; i < CARD_FONT_COUNT; i++)
                fonts[i] = (CardFont){data, (size_t)size};
        fclose(cjk_file);
    }
    cardviewSetFonts(fonts);
    static App app;
    appInit(&app, "home");
    shot(&app, "01-decks-empty");
    press(&app, HidNpadButton_Minus);
    expect(app.panel == PANEL_IMPORT && app.import_count >= 2, "- lists the decks to import");
    shot(&app, "02-import");
    for (int i = 0; i < app.import_count; i++)
        if (!strcmp(app.import_files[i].name, "latest.apkg"))
            app.import_cursor = i;
    press(&app, HidNpadButton_A);
    shot(&app, "03-importing");
    waitImport(&app);
    expect(app.panel == PANEL_NONE && app.import_ok, "latest.apkg imports");
    shotWithNotices(&app, "04-imported");
    shot(&app, "05-decks");
    press(&app, HidNpadButton_Plus);
    shot(&app, "05-menu");
    press(&app, HidNpadButton_Plus);
    shot(&app, "05-exit");
    press(&app, HidNpadButton_B);
    studyShots(&app);
    editorShots(&app);
    browseShots(&app);
    settingsShots(&app);
    optionsShots(&app);
    spanishShots(&app);
    if (getenv("KAICARDS_DEMO_DECK"))
        storeShots(&app);
    press(&app, HidNpadButton_Plus);
    press(&app, HidNpadButton_Plus);
    press(&app, HidNpadButton_A);
    expect(app.quit, "+ twice and A exits");
    appFree(&app);
    cardviewExit();
    fontExit();
    printf("%d problems\n", g_problems);
    return g_problems ? 1 : 0;
}
