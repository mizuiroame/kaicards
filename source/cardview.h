// Drawing a card's HTML into pixels with MuPDF's HTML and CSS layout
// (fz_story), the engine KaiReader reads EPUBs with: the note type's CSS,
// pictures from the media folder, the console's fonts for Japanese, Chinese
// and Korean. No JavaScript (MuPDF has none for HTML), as a deck's scripts
// can't run here. Done on the main thread: a card is small.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const void *data;
    size_t size;
} CardFont;

typedef enum {
    CARD_FONT_SANS,       // KaiCards' own Noto Sans, for "arial", "sans-serif" and the like.
    CARD_FONT_SANS_BOLD,
    CARD_FONT_JAPANESE,
    CARD_FONT_CHINESE_SIMPLIFIED,
    CARD_FONT_CHINESE_TRADITIONAL,
    CARD_FONT_KOREAN,
    CARD_FONT_COUNT,
} CardFontKind;

// Fonts given once, before any card is drawn; the data must stay.
void cardviewSetFonts(const CardFont fonts[CARD_FONT_COUNT]);

typedef struct {
    uint32_t *pixels;  // 0xAABBGGRR, width x height.
    int width, height;
    int content_height;  // In pixels; more than height when the card was cut at the limit.
} CardImage;

typedef struct {
    const char *html;       // The side's HTML (template.h), media names already plain file names.
    const char *css;        // The note type's CSS.
    int card_ord;           // For the body's "card1", "card2" class.
    bool night;             // Anki's night mode: the base CSS's dark colors, and .nightMode on the body.
    const char *media_dir;  // Where pictures are read from.
    int width;              // Pixels.
    float scale;            // Pixels per CSS pixel (the text size and the screen's resolution).
    int max_height;         // Pixels; a longer card is cut there.
    uint32_t background;    // 0xAABBGGRR under it all.
    bool answer;            // The answer side (the question hides readings some decks reveal later).
} CardRender;

bool cardviewRender(const CardRender *r, CardImage *out, char *error, size_t error_size);
void cardImageFree(CardImage *img);
// True if a WebP file's header says a still picture of a size KaiCards reads (nothing is decoded).
bool cardviewWebpFits(const unsigned char *data, size_t size);
// A WebP picture (which MuPDF can't read) written as a PNG, for cards to show. False if it can't be read.
bool cardviewWebpToPng(const char *webp_path, const char *png_path);
// Frees MuPDF's context (at exit).
void cardviewExit(void);
