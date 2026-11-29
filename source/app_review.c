// SPDX-License-Identifier: AGPL-3.0-or-later
// Studying: the next card, its question, its answer and the four buttons'
// intervals, the answer, undo, sounds, and Browse's preview of a card.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "app.h"
#include "gfx.h"
#include "lang.h"
#include "sound.h"
#include "ui_common.h"

#define CARD_SIDE 24          // The card's room at each side of the screen.
#define CARD_MAX_SCREENS 3    // A card is drawn up to this many screens tall,
#define CARD_MAX_PIXELS (12LL * 1000 * 1000)  // and never more pixels than this (48 MB).
#define CARD_DETAIL_MAX 1.5f
#define CARD_MAX_CSS_W 900.0f
#define MAX_THINK_MS 60000    // Anki keeps at most a minute per answer.

static int64_t nowSecs(void)
{
    return (int64_t)time(NULL);
}

int appCardAreaHeight(void)
{
    return gfxLayoutHeight() - REVIEW_TOP - REVIEW_BAR_H - FOOTER_H;
}

static int cardAreaWidth(void)
{
    return gfxLayoutWidth() - 2 * CARD_SIDE;
}

void appScrollCard(App *app, int dy)
{
    int view_px = gfxToFb(appCardAreaHeight());
    int content = app->image_detail > 0 ? (int)((float)app->image.height / app->image_detail) : 0;  // Framebuffer pixels.
    int max = content - view_px;
    max = max < 0 ? 0 : max;
    app->card_scroll += gfxToFb(dy);
    app->card_scroll = app->card_scroll < 0 ? 0 : app->card_scroll > max ? max : app->card_scroll;
}

typedef struct {
    App *app;
} Lookup;

// A media name to its file's name in the media folder (MuPDF reads that folder).
static bool lookupMedia(void *user, const char *name, char *path, size_t size)
{
    App *app = user;
    char full[COL_PATH_MAX + 160];
    if (!colMediaPath(&app->col, name, full, sizeof(full)))
        return false;
    size_t len = strlen(full);
    if (len > 5 && strcasecmp(full + len - 5, ".webp") == 0) {  // MuPDF can't read WebP: a PNG beside it, made once.
        char png[COL_PATH_MAX + 170];
        snprintf(png, sizeof(png), "%s.png", full);
        struct stat st;
        if (stat(png, &st) != 0 && !cardviewWebpToPng(full, png))
            return false;
        snprintf(full, sizeof(full), "%s", png);
    }
    size_t root = strlen(app->col.media);
    snprintf(path, size, "%s", strncmp(full, app->col.media, root) == 0 ? full + root + 1 : full);  // "ab/....png"
    return true;
}

static void freeImage(App *app)
{
    gfxImageChanged(app->image.pixels);
    cardImageFree(&app->image);
    templateFreeSide(&app->side);
}

static void collectSounds(App *app)
{
    app->sound_count = 0;
    for (int i = 0; i < app->side.sound_count && app->sound_count < TEMPLATE_SOUNDS_MAX; i++) {
        char path[COL_PATH_MAX + 160];
        if (colMediaPath(&app->col, app->side.sounds[i], path, sizeof(path)))
            snprintf(app->sound_paths[app->sound_count++], sizeof(app->sound_paths[0]), "%s", path);
    }
}

void appReplay(App *app)
{
    if (app->sound_count)
        soundPlay((const char(*)[SOUND_PATH_MAX])app->sound_paths, app->sound_count);
}

// Draws the side shown of app->card into app->image.
static void drawSide(App *app)
{
    freeImage(app);
    app->image_error[0] = 0;
    app->card_scroll = 0;
    Note note;
    Notetype nt;
    if (!colNoteGet(&app->col, app->card.nid, &note)) {
        snprintf(app->image_error, sizeof(app->image_error), "%s", T("This card's note is missing."));
        return;
    }
    if (!colNotetypeGet(&app->col, note.mid, &nt)) {
        noteFree(&note);
        snprintf(app->image_error, sizeof(app->image_error), "%s", T("This card's note type is missing."));
        return;
    }
    Deck deck;
    snprintf(app->card_deck, sizeof(app->card_deck), "%s", colDeckGet(&app->col, app->card.did, &deck) ? deck.name : "");
    CardContext c = {&nt, note.flds, note.tags, app->card_deck, app->card.ord, app->typed};
    bool ok = app->answer_shown ? templateAnswer(&c, &app->side) : templateQuestion(&c, &app->side);
    char *html = ok ? templateResolveMedia(app->side.html, lookupMedia, app) : NULL;
    char *imported = html ? templateInlineImports(nt.css, lookupMedia, app, app->col.media) : NULL;
    char *css = imported ? templateResolveCssUrls(imported, lookupMedia, app) : NULL;  // A deck's own fonts.
    free(imported);
    if (html) {
        int area_w = cardAreaWidth();
        // Sharp at the screen's resolution, up to CARD_DETAIL_MAX times 1080p's (a 4K TV gets 1.5).
        float detail = gfxDetail() > CARD_DETAIL_MAX ? CARD_DETAIL_MAX : gfxDetail();
        // Laid out at most CARD_MAX_CSS_W wide, as Anki's window is about: a deck's left-aligned
        // text then reads in a column, centered on the screen.
        float css_full = (float)area_w * 100.0f / (float)prefsZoomPercent(app->prefs.card_zoom);
        float css_w = css_full < CARD_MAX_CSS_W ? css_full : CARD_MAX_CSS_W;
        float scale = (float)gfxToFb(area_w) * detail / css_full;
        int width = (int)(css_w * scale);
        app->image_detail = detail;
        int tallest = (int)((float)gfxToFb(appCardAreaHeight()) * detail * CARD_MAX_SCREENS);
        if ((long long)tallest * width > CARD_MAX_PIXELS)
            tallest = (int)(CARD_MAX_PIXELS / width);
        CardRender r = {
            .html = html,
            .css = css ? css : nt.css,
            .card_ord = nt.kind == NOTETYPE_CLOZE ? 0 : app->card.ord,
            .night = app->prefs.night,
            .media_dir = app->col.media,
            .width = width,
            .scale = scale,
            .max_height = tallest,
            .background = app->prefs.night ? COLOR_CARD_NIGHT : 0xFFFFFFFFu,
            .answer = app->answer_shown,
        };
        if (!cardviewRender(&r, &app->image, app->image_error, sizeof(app->image_error)))
            appNotice(app, NOTICE_ERROR, app->image_error);
        free(html);
        free(css);
    }
    collectSounds(app);
    if (app->prefs.autoplay && app->sound_count)
        appReplay(app);
    else
        soundStop();
    notetypeFree(&nt);
    noteFree(&note);
}

static void computeIntervals(App *app)
{
    Preset preset;
    SchedContext ctx;
    studyContext(&app->col, &app->card, nowSecs(), &preset, &ctx);
    schedNextStates(&app->card, &ctx, app->outcomes);
    for (int i = 0; i < 4; i++)
        schedFormatInterval(&app->outcomes[i], app->intervals[i], sizeof(app->intervals[i]));
}

void appRenderCard(App *app)
{
    if (app->view == VIEW_PREVIEW) {
        if (colCardGet(&app->col, app->preview_card, &app->card))
            drawSide(app);
        return;
    }
    if (!app->studying)
        return;
    if (!app->has_card) {
        app->answer_shown = false;
        app->typed[0] = 0;
        app->has_card = studyNext(&app->session, nowSecs(), &app->card, &app->card_kind);
        app->remaining = studyRemaining(&app->session, nowSecs());
        if (!app->has_card) {
            freeImage(app);
            soundStop();
            app->next_learning = studyNextLearning(&app->session, nowSecs());
            return;
        }
        app->next_learning = 0;
        app->answer_cursor = 2;  // Good, as Anki's space bar.
        app->shown_ns = app->now_ns;
        computeIntervals(app);
    }
    drawSide(app);
}

void appStartStudy(App *app)
{
    appStopStudy(app);
    if (!studyStart(&app->session, &app->col, app->current_deck, nowSecs())) {
        appNotice(app, NOTICE_ERROR, T("This deck can't be studied."));
        return;
    }
    app->studying = true;
    app->has_card = false;
    app->view = VIEW_REVIEW;
    appRenderCard(app);
}

void appStopStudy(App *app)
{
    if (!app->studying)
        return;
    soundStop();
    studyFree(&app->session);
    app->studying = false;
    app->has_card = false;
    freeImage(app);
    appRefreshDecks(app);
}

void appShowAnswer(App *app)
{
    if (!app->has_card || app->answer_shown || app->view != VIEW_REVIEW)
        return;
    app->answer_shown = true;
    drawSide(app);
}

void appAnswer(App *app, int rating)
{
    if (!app->has_card || !app->answer_shown || rating < 1 || rating > 4)
        return;
    uint64_t thought = (app->now_ns - app->shown_ns) / 1000000ull;
    int ms = thought > MAX_THINK_MS ? MAX_THINK_MS : (int)thought;
    bool leech = false;
    if (!studyAnswer(&app->session, &app->card, app->card_kind, rating, ms, nowSecs(), &leech)) {
        appNotice(app, NOTICE_ERROR, T("The answer couldn't be saved."));
        return;
    }
    if (leech)
        appNotice(app, NOTICE_INFO, T("This card is a leech: it was forgotten many times (tagged \"leech\")."));
    app->has_card = false;
    appRenderCard(app);
}

void appUndo(App *app)
{
    if (!app->studying)
        return;
    int64_t cid;
    StudyKind shown = app->card_kind;
    bool had = app->has_card;
    if (!studyUndo(&app->session, &cid)) {
        appNotice(app, NOTICE_INFO, T("Nothing to undo."));
        return;
    }
    if (had)  // The card that was shown comes after the one undone.
        studyPutBack(&app->session, shown);
    appNotice(app, NOTICE_DONE, T("Answer undone."));
    app->has_card = false;
    appRenderCard(app);
}
