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

// The deck's CSS rewritten (malloc'd).
char *compatCss(const char *css);
// The side's HTML rewritten (malloc'd). row_chars: how many characters (a CJK one
// counts 1, a Latin one half) a row of furigana holds before the next row.
char *compatHtml(const char *html, int row_chars);
// The CSS that goes after the deck's, for what compatHtml writes and images kept inline.
extern const char *const COMPAT_CSS_AFTER;
