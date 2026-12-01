// SPDX-License-Identifier: AGPL-3.0-or-later
// The Stats tab: one page of sections, scrolled, with the deck (X) and the
// range of days (L and R) chosen at the top.
#include <stdio.h>
#include <string.h>

#include "daytime.h"
#include "lang.h"
#include "ui.h"
#include "ui_buttons.h"
#include "ui_common.h"
#include "ui_hit.h"

#define PILLS_TOP 76
#define PILL_H 40
#define VIEW_TOP 126
#define PAGE_TOP 136
#define FOOTER 56
#define CHART_H 150
#define TITLE_H 44        // From a section's title to what it shows.
#define AXIS_H 28
#define SECTION_GAP 36
#define COLUMN_GAP 48
#define CAL_CELL 20
#define CAL_STEP 22
#define CAL_ARROW 44
#define COLOR_MATURE GFX_RGB(0x2E, 0x9E, 0x4F)
#define COLOR_FILTERED GFX_RGB(0xB9, 0x8A, 0xF0)
#define SERIES_MAX STATS_KIND_COUNT

// Bars one over another, in their colors.
typedef struct {
    const int *v[SERIES_MAX];
    Color color[SERIES_MAX];
    int series, count;
} Chart;

static int g_view_bottom;

static bool shown(int y, int h)
{
    return y + h > VIEW_TOP && y < g_view_bottom;
}

static void textRight(int px, int right, int y, const char *text, Color color)
{
    fontDraw(FONT_REGULAR, px, right - fontTextWidth(FONT_REGULAR, px, text), y, text, color);
}

static void drawTitle(int x, int w, int y, const char *title, const char *note)
{
    if (!shown(y, TITLE_H))
        return;
    fontDraw(FONT_BOLD, 20, x, y, title, COLOR_TEXT);
    if (note && note[0])
        textRight(17, x + w, y + 3, note, COLOR_DIM);
}

static void drawAxis(int x, int w, int y, const char *left, const char *right)
{
    fontDraw(FONT_REGULAR, 14, x, y + 6, left, COLOR_FAINT);
    textRight(14, x + w, y + 6, right, COLOR_FAINT);
}

static void drawChart(const Chart *c, int x, int y, int w, int h, const char *left, const char *right)
{
    if (!shown(y - 10, h + AXIS_H + 10) || c->count < 1)
        return;
    int max = 1;
    for (int i = 0; i < c->count; i++) {
        int total = 0;
        for (int k = 0; k < c->series; k++)
            total += c->v[k][i];
        max = total > max ? total : max;
    }
    int gap = c->count > 40 ? 2 : 4;
    float step = (float)(w + gap) / (float)c->count;
    for (int i = 0; i < c->count; i++) {
        int bx = x + (int)(step * (float)i), bw = x + (int)(step * (float)(i + 1)) - gap - bx, bottom = y + h;
        for (int k = 0; k < c->series; k++) {
            int bh = (int)((int64_t)c->v[k][i] * (h - 20) / max);
            bh = c->v[k][i] && bh < 2 ? 2 : bh;
            gfxFillRect(bx, bottom - bh, bw, bh, c->color[k]);
            bottom -= bh;
        }
    }
    gfxFillRect(x, y + h, w, 1, COLOR_SURFACE_HI);
    char top[16];
    snprintf(top, sizeof(top), "%d", max);
    fontDraw(FONT_REGULAR, 14, x, y - 4, top, COLOR_FAINT);
    drawAxis(x, w, y + h, left, right);
}

static void drawBars(const int *v, int count, Color color, int x, int y, int w, const char *left, const char *right)
{
    Chart c = {.v = {v}, .color = {color}, .series = 1, .count = count};
    drawChart(&c, x, y, w, CHART_H, left, right);
}

static int chartSection(void)
{
    return TITLE_H + CHART_H + AXIS_H + SECTION_GAP;
}

static void formatMinutes(int64_t seconds, char *out, size_t size)
{
    int64_t minutes = (seconds + 30) / 60;
    if (minutes < 60)
        snprintf(out, size, T("%d min"), (int)minutes);
    else
        snprintf(out, size, T("%d h %d min"), (int)(minutes / 60), (int)(minutes % 60));
}

static int percent(int part, int whole)
{
    return whole ? (int)((int64_t)part * 100 / whole) : 0;
}

// --- The sections: each draws itself at y and says how tall it is ---

static int drawToday(const Stats *s, int y)
{
    char line[200];
    drawTitle(MARGIN, 0, y, T("Today"), NULL);
    int passed = s->today_cards - s->today_again;
    snprintf(line, sizeof(line), T("%d cards in %d minutes. Again: %d. Correct: %d%%."), s->today_cards,
             (s->today_seconds + 30) / 60, s->today_again, percent(passed, s->today_cards));
    if (shown(y, 90)) {
        fontDraw(FONT_REGULAR, 18, MARGIN, y + 32, line, COLOR_DIM);
        snprintf(line, sizeof(line), T("Learning: %d. Reviews: %d. Relearning: %d. Filtered: %d."),
                 s->today_kinds[STATS_LEARN], s->today_kinds[STATS_YOUNG] + s->today_kinds[STATS_MATURE],
                 s->today_kinds[STATS_RELEARN], s->today_kinds[STATS_FILTERED]);
        fontDraw(FONT_REGULAR, 18, MARGIN, y + 58, line, COLOR_DIM);
    }
    return 110;
}

static void drawNumber(int x, int y, int value, const char *label, Color color)
{
    char v[24];
    snprintf(v, sizeof(v), "%d", value);
    fontDraw(FONT_BOLD, 30, x, y, v, color);
    fontDraw(FONT_REGULAR, 16, x, y + 40, label, COLOR_DIM);
}

static int drawCards(const Stats *s, int w, int y)
{
    drawTitle(MARGIN, 0, y, T("Cards"), NULL);
    int col = w / 6, ny = y + 36;
    if (shown(ny, 70)) {
        drawNumber(MARGIN, ny, s->new_cards, T("New"), COLOR_NEW);
        drawNumber(MARGIN + col, ny, s->learning, T("Learning"), COLOR_LEARN);
        drawNumber(MARGIN + 2 * col, ny, s->young, T("Young"), COLOR_REVIEW);
        drawNumber(MARGIN + 3 * col, ny, s->mature, T("Mature"), COLOR_MATURE);
        drawNumber(MARGIN + 4 * col, ny, s->suspended, T("Suspended"), COLOR_HARD);
        drawNumber(MARGIN + 5 * col, ny, s->total, T("Total"), COLOR_TEXT);
    }
    return 36 + 70 + SECTION_GAP;
}

// The year, with an arrow each side where there's another year to see.
static void drawYearPicker(const Stats *s, int right, int y)
{
    char year[16];
    snprintf(year, sizeof(year), "%d", s->year);
    int tw = fontTextWidth(FONT_BOLD, 18, year), left = right - tw - 2 * CAL_ARROW;
    fontDraw(FONT_BOLD, 18, left + CAL_ARROW, y + 2, year, COLOR_ACCENT);
    if (s->year > s->first_year) {
        gfxFillTriangleLeft(left + 16, y + 6, 10, 14, COLOR_TEXT);
        uiHitAdd(left, y - 12, CAL_ARROW, CAL_ARROW, HIT_STATS_YEAR, 0);
    }
    if (s->year < s->this_year) {
        gfxFillTriangleRight(right - 26, y + 6, 10, 14, COLOR_TEXT);
        uiHitAdd(right - CAL_ARROW, y - 12, CAL_ARROW, CAL_ARROW, HIT_STATS_YEAR, 1);
    }
}

static const char *const MONTHS[12] = {N_("Jan"), N_("Feb"), N_("Mar"), N_("Apr"), N_("May"), N_("Jun"),
                                       N_("Jul"), N_("Aug"), N_("Sep"), N_("Oct"), N_("Nov"), N_("Dec")};

static void drawCalendarDays(const Stats *s, int x, int y)
{
    int64_t first = dayFromCivil(s->year, 1, 1);
    int weekday = (int)(((first + 4) % 7 + 7) % 7);  // Sunday 0: day 0 was a Thursday.
    int max = 1;
    for (int i = 0; i < s->year_days; i++)
        max = s->calendar[i] > max ? s->calendar[i] : max;
    for (int i = 0; i < s->year_days; i++) {
        int at = weekday + i, year, month, mday;
        int n = s->calendar[i];
        // A day with any review is never as dark as one without.
        unsigned t = n ? 70 + (unsigned)((int64_t)n * 185 / max) : 0;
        // Square: round corners aren't cut at the page's edges.
        gfxFillRect(x + at / 7 * CAL_STEP, y + 24 + at % 7 * CAL_STEP, CAL_CELL, CAL_CELL,
                    gfxMix(COLOR_SURFACE_HI, COLOR_ACCENT, t));
        dayToCivil(first + i, &year, &month, &mday);
        if (mday == 1)
            fontDraw(FONT_REGULAR, 14, x + (at + 6) / 7 * CAL_STEP, y, T(MONTHS[month - 1]), COLOR_FAINT);
    }
}

static int drawCalendar(const Stats *s, int w, int y)
{
    int height = TITLE_H + 24 + 7 * CAL_STEP;
    if (shown(y - 12, height + 12)) {
        char note[96];
        fontDraw(FONT_BOLD, 20, MARGIN, y, T("Calendar"), COLOR_TEXT);
        snprintf(note, sizeof(note), T("Days in a row: %d (the most: %d)"), s->streak, s->best_streak);
        fontDraw(FONT_REGULAR, 17, MARGIN + fontTextWidth(FONT_BOLD, 20, T("Calendar")) + 24, y + 3, note, COLOR_DIM);
        drawYearPicker(s, MARGIN + w, y);
        drawCalendarDays(s, MARGIN + (w - 54 * CAL_STEP) / 2, y + TITLE_H);
    }
    return height + SECTION_GAP;
}

static int drawDue(const Stats *s, int w, int y)
{
    char note[96], right[48];
    snprintf(note, sizeof(note), T("Total: %d. Tomorrow: %d."), s->due_total, s->due_tomorrow);
    snprintf(right, sizeof(right), T("In %d days"), s->due.count * s->due.per);
    drawTitle(MARGIN, w, y, T("Due"), note);
    drawBars(s->due.v, s->due.count, COLOR_ACCENT, MARGIN, y + TITLE_H, w, T("Today"), right);
    return chartSection();
}

static const char *const KIND_NAMES[STATS_KIND_COUNT] = {N_("Learning"), N_("Relearning"), N_("Young"), N_("Mature"),
                                                         N_("Filtered")};
static const Color KIND_COLORS[STATS_KIND_COUNT] = {COLOR_NEW, COLOR_LEARN, COLOR_REVIEW, COLOR_MATURE, COLOR_FILTERED};

static void daysAgo(const StatsBars *b, char *out, size_t size)
{
    snprintf(out, size, T("%d days ago"), b->count * b->per);
}

static int drawReviews(const Stats *s, int w, int y)
{
    char note[160], left[48], spent[48];
    formatMinutes(s->review_seconds, spent, sizeof(spent));
    snprintf(note, sizeof(note), T("%d reviews in %s. Days studied: %d of %d. A day: %d."), s->review_total, spent,
             s->studied_days, s->range_days, s->studied_days ? s->review_total / s->studied_days : 0);
    drawTitle(MARGIN, w, y, T("Reviews"), note);
    Chart c = {.series = STATS_KIND_COUNT, .count = s->reviews[0].count};
    int legend = MARGIN, ly = y + TITLE_H + CHART_H + AXIS_H + 4;
    for (int k = 0; k < STATS_KIND_COUNT; k++) {
        c.v[k] = s->reviews[k].v;
        c.color[k] = KIND_COLORS[k];
        if (shown(ly, 24)) {
            gfxFillRect(legend, ly + 5, 11, 11, KIND_COLORS[k]);
            legend += 18 + fontDraw(FONT_REGULAR, 16, legend + 18, ly, T(KIND_NAMES[k]), COLOR_DIM) + 24;
        }
    }
    daysAgo(&s->reviews[0], left, sizeof(left));
    drawChart(&c, MARGIN, y + TITLE_H, w, CHART_H, left, T("Today"));
    return chartSection() + 28;
}

// "91%  (200)", or a dash of none.
static void drawRate(int x, int y, int passed, int failed, Color color)
{
    char text[40];
    int total = passed + failed;
    if (!total) {
        fontDraw(FONT_REGULAR, 18, x, y, "\xE2\x80\x94", COLOR_FAINT);
        return;
    }
    snprintf(text, sizeof(text), "%.1f%%", 100.0 * passed / total);
    int tw = fontDraw(FONT_BOLD, 18, x, y, text, color);
    snprintf(text, sizeof(text), "(%d)", total);
    fontDraw(FONT_REGULAR, 16, x + tw + 10, y + 2, text, COLOR_FAINT);
}

static int drawRetention(const Stats *s, int w, int y)
{
    static const char *const PERIODS[STATS_PERIOD_COUNT] = {N_("Today"),      N_("Yesterday"), N_("Last week"),
                                                            N_("Last month"), N_("Last year"), N_("All time")};
    int height = TITLE_H + 28 + STATS_PERIOD_COUNT * 30, col = w / 4;
    drawTitle(MARGIN, w, y, T("True retention"), T("Reviews remembered, of those asked"));
    if (!shown(y, height))
        return height + SECTION_GAP;
    int ty = y + TITLE_H;
    fontDraw(FONT_BOLD, 16, MARGIN + col, ty, T("Young"), COLOR_DIM);
    fontDraw(FONT_BOLD, 16, MARGIN + 2 * col, ty, T("Mature"), COLOR_DIM);
    fontDraw(FONT_BOLD, 16, MARGIN + 3 * col, ty, T("Total"), COLOR_DIM);
    for (int p = 0; p < STATS_PERIOD_COUNT; p++) {
        const int *r = s->retention[p];
        int ry = ty + 28 + p * 30;
        fontDraw(FONT_REGULAR, 18, MARGIN, ry, T(PERIODS[p]), COLOR_TEXT);
        drawRate(MARGIN + col, ry, r[STATS_YOUNG_PASSED], r[STATS_YOUNG_FAILED], COLOR_REVIEW);
        drawRate(MARGIN + 2 * col, ry, r[STATS_MATURE_PASSED], r[STATS_MATURE_FAILED], COLOR_MATURE);
        drawRate(MARGIN + 3 * col, ry, r[STATS_YOUNG_PASSED] + r[STATS_MATURE_PASSED],
                 r[STATS_YOUNG_FAILED] + r[STATS_MATURE_FAILED], COLOR_TEXT);
    }
    return height + SECTION_GAP;
}

static void drawButtons(const Stats *s, int x, int w, int y)
{
    static const char *const GROUPS[3] = {N_("Learning"), N_("Young"), N_("Mature")};
    static const Color COLORS[4] = {COLOR_AGAIN, COLOR_HARD, COLOR_GOOD, COLOR_EASY};
    drawTitle(x, w, y, T("Answer buttons"), T("Again, Hard, Good, Easy"));
    int cy = y + TITLE_H, max = 1, group_w = w / 3, bar = (group_w - 40) / 4;
    if (!shown(cy, CHART_H + AXIS_H))
        return;
    for (int i = 0; i < 12; i++)
        max = s->buttons[i / 4][i % 4] > max ? s->buttons[i / 4][i % 4] : max;
    gfxFillRect(x, cy + CHART_H, w, 1, COLOR_SURFACE_HI);
    for (int g = 0; g < 3; g++) {
        const int *b = s->buttons[g];
        int gx = x + g * group_w + 14, total = b[0] + b[1] + b[2] + b[3];
        for (int i = 0; i < 4; i++) {
            int bh = (int)((int64_t)b[i] * (CHART_H - 20) / max);
            bh = b[i] && bh < 2 ? 2 : bh;
            gfxFillRect(gx + i * (bar + 4), cy + CHART_H - bh, bar, bh, COLORS[i]);
        }
        char label[80];
        snprintf(label, sizeof(label), total ? "%s  %d%%" : "%s", T(GROUPS[g]), percent(total - b[0], total));
        fontDraw(FONT_REGULAR, 14, gx, cy + CHART_H + 6, label, COLOR_FAINT);
    }
}

// Each hour's reviews, the remembered ones brighter.
static void drawHours(const Stats *s, int x, int w, int y)
{
    int failed[STATS_HOURS];
    for (int i = 0; i < STATS_HOURS; i++)
        failed[i] = s->hours[i] - s->hours_correct[i];
    drawTitle(x, w, y, T("Hours"), T("Correct, and all"));
    Chart c = {.v = {s->hours_correct, failed}, .color = {COLOR_ACCENT, COLOR_FAINT}, .series = 2, .count = STATS_HOURS};
    drawChart(&c, x, y + TITLE_H, w, CHART_H, "0:00", "23:00");
}

static void drawDays(const StatsBars *b, const char *title, int average, Color color, int x, int w, int y)
{
    char note[64], right[32];
    snprintf(note, sizeof(note), T("Average: %d days"), average);
    snprintf(right, sizeof(right), "%d+", (b->count - 1) * b->per);
    drawTitle(x, w, y, title, note);
    drawBars(b->v, b->count, color, x, y + TITLE_H, w, "0", right);
}

static void drawEase(const Stats *s, int x, int w, int y)
{
    char note[64], left[16], right[16];
    snprintf(note, sizeof(note), T("Median: %d%%"), s->median_ease);
    snprintf(left, sizeof(left), "%d%%", STATS_EASE_MIN);
    snprintf(right, sizeof(right), "%d%%+", STATS_EASE_MIN + (s->ease.count - 1) * s->ease.per);
    drawTitle(x, w, y, T("Ease"), note);
    drawBars(s->ease.v, s->ease.count, COLOR_HARD, x, y + TITLE_H, w, left, right);
}

static void drawPercents(const int *v, const char *title, const char *note, Color color, int x, int w, int y)
{
    drawTitle(x, w, y, title, note);
    drawBars(v, STATS_SLICES, color, x, y + TITLE_H, w, "0%", "100%");
}

// The cards' charts, two in a row: those that the scheduler in use has.
static int drawMemory(const Stats *s, int w, int y)
{
    int cw = (w - COLUMN_GAP) / 2, right = MARGIN + cw + COLUMN_GAP, at = 0, top = y;
    char note[96];
    drawDays(&s->intervals, T("Intervals"), s->average_interval, COLOR_ACCENT, MARGIN, cw, y);
    if (s->memory_cards) {
        drawDays(&s->stability, T("Stability"), s->average_stability, COLOR_EASY, right, cw, y);
        y += chartSection();
        snprintf(note, sizeof(note), T("Median: %d%%"), s->median_difficulty);
        drawPercents(s->difficulty, T("Difficulty"), note, COLOR_AGAIN, MARGIN, cw, y);
        snprintf(note, sizeof(note), T("Average: %d%%. Remembered now: %d."), s->average_retrievability, s->remembered);
        drawPercents(s->retrievability, T("Retrievability"), note, COLOR_REVIEW, right, cw, y);
        at = 1;
    }
    if (s->ease_cards) {
        y += at ? chartSection() : 0;
        drawEase(s, at ? MARGIN : right, cw, y);
    }
    return y + chartSection() - top;
}

static int drawAdded(const Stats *s, int w, int y)
{
    char note[64], left[48];
    snprintf(note, sizeof(note), T("Total: %d"), s->added_total);
    daysAgo(&s->added, left, sizeof(left));
    drawTitle(MARGIN, w, y, T("Added"), note);
    drawBars(s->added.v, s->added.count, COLOR_NEW, MARGIN, y + TITLE_H, w, left, T("Today"));
    return chartSection();
}

// --- The page ---

static void drawScope(const App *app)
{
    const Stats *s = &app->stats;
    const char *scope = T("All decks");
    for (int i = 0; i < app->deck_count && s->query.deck; i++)
        if (app->decks[i].id == s->query.deck)
            scope = app->decks[i].name;
    gfxFillRoundRect(MARGIN, PILLS_TOP, 420, PILL_H, PILL_H / 2, COLOR_SURFACE_HI);
    uiDrawButton(MARGIN + 10, PILLS_TOP + PILL_H / 2.0f, "X", COLOR_SURFACE, COLOR_DIM);
    gfxSetClip(MARGIN + 46, PILLS_TOP, 360, PILL_H);
    fontDrawMiddle(FONT_BOLD, 18, MARGIN + 46, PILLS_TOP + PILL_H / 2.0f, scope, COLOR_TEXT);
    gfxResetClip();
    uiHitAdd(MARGIN, PILLS_TOP, 420, PILL_H, HIT_STATS_SCOPE, 0);
}

static void drawRanges(const Stats *s, int w)
{
    static const char *const RANGES[STATS_RANGE_COUNT] = {N_("1 month"), N_("3 months"), N_("1 year"), N_("All")};
    int x = MARGIN + w;
    for (int i = STATS_RANGE_COUNT - 1; i >= 0; i--) {
        bool on = s->query.range == (StatsRange)i;
        int tw = fontTextWidth(FONT_BOLD, 17, T(RANGES[i])), pw = tw + 36;
        x -= pw;
        gfxFillRoundRect(x, PILLS_TOP, pw, PILL_H, PILL_H / 2, on ? COLOR_ACCENT : COLOR_SURFACE_HI);
        fontDrawMiddle(FONT_BOLD, 17, x + 18, PILLS_TOP + PILL_H / 2.0f, T(RANGES[i]), on ? COLOR_BG : COLOR_DIM);
        uiHitAdd(x, PILLS_TOP, pw, PILL_H, HIT_STATS_RANGE, i);
        x -= 8;
    }
}

// Every section from top on; how tall they are.
static int drawPage(const Stats *s, int w, int top)
{
    int y = top, cw = (w - COLUMN_GAP) / 2;
    y += drawToday(s, y);
    y += drawCards(s, w, y);
    y += drawCalendar(s, w, y);
    y += drawDue(s, w, y);
    y += drawReviews(s, w, y);
    y += drawRetention(s, w, y);
    drawButtons(s, MARGIN, cw, y);
    drawHours(s, MARGIN + cw + COLUMN_GAP, cw, y);
    y += chartSection();
    y += drawMemory(s, w, y);
    y += drawAdded(s, w, y);
    return y - top;
}

void uiDrawStats(App *app)
{
    int w = gfxLayoutWidth() - 2 * MARGIN;
    const Stats *s = &app->stats;
    g_view_bottom = gfxLayoutHeight() - FOOTER;
    drawScope(app);
    drawRanges(s, w);
    gfxSetClip(0, VIEW_TOP, gfxLayoutWidth(), g_view_bottom - VIEW_TOP);
    uiHitClip(VIEW_TOP, g_view_bottom);
    uiHitAdd(0, VIEW_TOP, gfxLayoutWidth(), g_view_bottom - VIEW_TOP, HIT_LIST, 0);
    int view_h = g_view_bottom - PAGE_TOP;
    g_view_bottom = -1000000;  // Nothing shown: only measured.
    int content = drawPage(s, w, 0), max = content > view_h ? content - view_h : 0;
    g_view_bottom = PAGE_TOP + view_h;
    app->stats_scroll = app->stats_scroll > max ? max : app->stats_scroll;
    int top = PAGE_TOP - app->stats_scroll;
    drawPage(s, w, top);
    uiHitClip(0, gfxLayoutHeight());
    gfxResetClip();
    if (max) {
        int bar = view_h * view_h / content;
        gfxFillRoundRect(gfxLayoutWidth() - 10, PAGE_TOP + (view_h - bar) * app->stats_scroll / max, 4, bar, 2, COLOR_FAINT);
    }
    uiDrawFooter(T("[^v] Scroll  [<>] Year  [L][R] Range  [X] All decks or this one  [ZL][ZR] Tabs  [+] Menu"));
}
