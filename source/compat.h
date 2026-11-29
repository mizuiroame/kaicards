// What decks made for Anki's web view need, in terms MuPDF's HTML layout has.
// MuPDF has no flexbox, grid, inline-block or ruby, and a card can't open web
// links on the console:
//   - CSS: a flex or grid box that centers its items centers its text instead,
//     and becomes a block; inline-block becomes inline.
//   - HTML: furigana (<ruby>base<rt>reading</rt></ruby>) is laid out as a
//     centered table, a reading over each base, in rows short enough to fit;
//     links to web pages are dropped.
// Pure, tested on the PC.
#pragma once

#include <stdbool.h>

#define COMPAT_OVERLAYS_MAX 8
#define COMPAT_CLASS_MAX 48

// What the CSS says the HTML needs: the classes of boxes laid over another (position: absolute at
// the top left corner), which MuPDF can't place.
typedef struct {
    char overlays[COMPAT_OVERLAYS_MAX][COMPAT_CLASS_MAX];
    int overlay_count;
} CompatInfo;

// The deck's CSS rewritten (malloc'd); info (may be NULL) gets what the HTML pass needs.
char *compatCss(const char *css);
char *compatCssInfo(const char *css, CompatInfo *info);
// The side's HTML rewritten (malloc'd). row_chars: how many characters (a CJK one
// counts 1, a Latin one half) a row of furigana holds before the next row.
char *compatHtml(const char *html, int row_chars);
// The same, also dropping each copy laid over another (info's overlay classes): the copy under it
// shows instead, with its readings hidden on the question (answer false), as the overlay showed it.
char *compatHtmlFor(const char *html, int row_chars, bool answer, const CompatInfo *info);
// The CSS that goes after the deck's, for what compatHtml writes and images kept inline.
extern const char *const COMPAT_CSS_AFTER;
