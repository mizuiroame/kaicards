// Colors, layout and small drawings shared by KaiCards' screens.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "font.h"
#include "gfx.h"
#include "sysinfo.h"
#include "theme.h"

#define COLOR_BG GFX_RGB(0x12, 0x12, 0x14)
#define COLOR_SURFACE GFX_RGB(0x1C, 0x1C, 0x21)
#define COLOR_SURFACE_HI GFX_RGB(0x2C, 0x2C, 0x34)
#define COLOR_ACCENT g_accent  // Chosen in Settings (theme.h): KaiCards' cyan by default.
#define COLOR_TEXT GFX_RGB(0xF2, 0xF2, 0xF5)
#define COLOR_DIM GFX_RGB(0xA4, 0xA4, 0xB0)
#define COLOR_FAINT GFX_RGB(0x5E, 0x5E, 0x6A)
#define COLOR_ERROR GFX_RGB(0xFF, 0x8A, 0x5C)
#define COLOR_CHARGING GFX_RGB(0x5B, 0xD6, 0x7A)
// Anki's colors for the counts: new cards blue, learning red, reviews green.
#define COLOR_NEW GFX_RGB(0x5B, 0x9B, 0xFF)
#define COLOR_LEARN GFX_RGB(0xFF, 0x6E, 0x5E)
#define COLOR_REVIEW GFX_RGB(0x5B, 0xD6, 0x7A)
// And for the answer buttons: Again red, Hard amber, Good green, Easy blue.
#define COLOR_AGAIN GFX_RGB(0xFF, 0x6E, 0x5E)
#define COLOR_HARD GFX_RGB(0xF2, 0xB5, 0x4A)
#define COLOR_GOOD GFX_RGB(0x5B, 0xD6, 0x7A)
#define COLOR_EASY GFX_RGB(0x5B, 0x9B, 0xFF)
#define COLOR_CARD_NIGHT COLOR_SURFACE  // Under a card in night mode.

#define MARGIN 32
#define HEADER_H 64

// The clock and the battery, right-aligned to right at y (the header's line).
// Where they begin, at the left.
int uiDrawStatus(const SysInfo *sys, bool clock_24h, int right, int y, Color text, Color dim);

// The X (quits) and the title (opens the menu) at the top left. Where the title ends.
int uiDrawHeader(const char *title);
// Splits text into up to max_lines lines of width w (words kept whole when they can be): how many.
int uiWrapLines(FontFace face, int px, const char *text, int w, char lines[][160], int max_lines);
// A spinner: dots around (cx, cy) going round.
void uiDrawSpinner(float cx, float cy, float r, uint64_t now_ns, Color color);
// A panel's row, as the other Kai apps': chosen, a lighter band with the accent's mark at its left.
void uiRowHighlight(int x, int y, int w, int h);
// The help line at the bottom.
void uiDrawFooter(const char *help);
// Darkens what's under a panel, and makes a tap there close it.
void uiDim(void);
// The Back pill of a page of the panel at (x, y); returns the width its title leaves to it.
int uiDrawPanelBack(int x, int y);
