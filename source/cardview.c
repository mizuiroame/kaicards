// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cardview.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <mupdf/fitz.h>
#include <mupdf/ucdn.h>
#include <webp/decode.h>

#include "compat.h"
#include "textbuf.h"

#define STORE_BYTES (24u << 20)
#define LAYOUT_TALL 60000.0f  // A card is laid out in a column this tall, then cut to what it fills.
#define MARGIN_CSS 16.0f      // As a browser's body margin.
#define ROW_CHAR_CSS_PX 36.0f  // A furigana row holds the card's width over this many CSS pixels per character.
#define ROW_CHARS_MIN 8
#define WEBP_MAX_BYTES (32L << 20)
#define WEBP_MAX_PIXELS (16LL * 1000 * 1000)

static fz_context *g_ctx;
static CardFont g_fonts[CARD_FONT_COUNT];

// Before the deck's CSS, as Anki puts its own: night mode's colors win over a plain ".card" rule,
// and lose to a deck's own night-mode rules (they come after, as specific).
static const char *const BASE_CSS =
    "body { margin: 0; padding: 0; }\n"
    ".card { font-family: sans-serif; font-size: 20px; text-align: center; color: black; }\n"
    ".card.nightMode { color: #E8E8EE; background-color: transparent; }\n"
    ".nightMode a { color: #8AB4F8; }\n"
    ".cloze { font-weight: bold; color: blue; }\n"
    ".nightMode .cloze { color: #8AB4F8; }\n"
    ".cloze-inactive { }\n"
    "img { max-width: 100%; }\n"
    "hr { border: 0; border-top: 1px solid #888888; margin: 12px 0; }\n"
    "ruby rt { font-size: 55%; color: #888888; }\n"  // MuPDF has no ruby layout: the reading follows, small.
    "table { margin-left: auto; margin-right: auto; }\n"
    ".kc-typebox { display: inline-block; min-width: 200px; border: 1px solid #888888; padding: 4px 10px;"
    " margin: 8px; font-family: monospace; }\n"
    ".kc-typed { font-family: monospace; margin: 8px; }\n"
    ".kc-typegood { color: #2E9E4F; }\n"
    ".kc-typebad { color: #D2453A; text-decoration: line-through; }\n"
    ".kc-hint { font-size: 80%; color: #888888; margin-top: 6px; }\n"
    ".kc-missing { color: #D2453A; font-size: 70%; }\n";

void cardviewSetFonts(const CardFont fonts[CARD_FONT_COUNT])
{
    memcpy(g_fonts, fonts, sizeof(g_fonts));
}

static fz_font *fontOf(fz_context *ctx, CardFontKind kind, const char *name)
{
    if (!g_fonts[kind].size)
        return NULL;
    return fz_new_font_from_memory(ctx, name, (const unsigned char *)g_fonts[kind].data, (int)g_fonts[kind].size, 0, 0);
}

static bool isSansName(const char *name)
{
    static const char *const SANS[] = {"arial", "helvetica", "sans-serif", "sans", "verdana", "tahoma",
                                       "segoe ui", "roboto", "noto sans", "open sans", "liberation sans",
                                       "calibri", "system-ui", "-apple-system"};
    for (size_t i = 0; i < sizeof(SANS) / sizeof(SANS[0]); i++)
        if (!strcasecmp(name, SANS[i]))
            return true;
    return false;
}

// The fonts a card's CSS names: the sans ones are KaiCards' Noto Sans (MuPDF's own otherwise).
static fz_font *loadFont(fz_context *ctx, const char *name, int bold, int italic, int exact)
{
    (void)exact;
    if (italic || !isSansName(name))
        return NULL;
    return fontOf(ctx, bold ? CARD_FONT_SANS_BOLD : CARD_FONT_SANS, name);
}

static fz_font *loadCjk(fz_context *ctx, const char *name, int ordering, int serif)
{
    (void)serif;
    switch (ordering) {
    case FZ_ADOBE_JAPAN:
        return fontOf(ctx, CARD_FONT_JAPANESE, name);
    case FZ_ADOBE_GB:
        return fontOf(ctx, CARD_FONT_CHINESE_SIMPLIFIED, name);
    case FZ_ADOBE_CNS:
        return fontOf(ctx, CARD_FONT_CHINESE_TRADITIONAL, name);
    case FZ_ADOBE_KOREA:
        return fontOf(ctx, CARD_FONT_KOREAN, name);
    default:
        return NULL;
    }
}

// Letters the card's font lacks: Japanese, Chinese and Korean from the console; the rest
// (Greek, Cyrillic...) from Noto Sans.
static fz_font *loadFallback(fz_context *ctx, int script, int language, int serif, int bold, int italic)
{
    (void)serif;
    (void)italic;
    switch (script) {
    case UCDN_SCRIPT_HIRAGANA:
    case UCDN_SCRIPT_KATAKANA:
        return fontOf(ctx, CARD_FONT_JAPANESE, "Japanese");
    case UCDN_SCRIPT_HANGUL:
        return fontOf(ctx, CARD_FONT_KOREAN, "Korean");
    case UCDN_SCRIPT_BOPOMOFO:
        return fontOf(ctx, CARD_FONT_CHINESE_TRADITIONAL, "Chinese");
    case UCDN_SCRIPT_HAN:
        if (language == FZ_LANG_ko)
            return fontOf(ctx, CARD_FONT_KOREAN, "Korean");
        if (language == FZ_LANG_zh_Hant)
            return fontOf(ctx, CARD_FONT_CHINESE_TRADITIONAL, "Chinese");
        if (language == FZ_LANG_zh || language == FZ_LANG_zh_Hans)
            return fontOf(ctx, CARD_FONT_CHINESE_SIMPLIFIED, "Chinese");
        return fontOf(ctx, CARD_FONT_JAPANESE, "Japanese");
    default:
        return fontOf(ctx, bold ? CARD_FONT_SANS_BOLD : CARD_FONT_SANS, "Noto Sans");
    }
}

static void quiet(void *user, const char *message)
{
    (void)user;
    (void)message;
}

static bool ensureContext(void)
{
    if (g_ctx)
        return true;
    g_ctx = fz_new_context(NULL, NULL, STORE_BYTES);
    if (!g_ctx)
        return false;
    fz_set_warning_callback(g_ctx, quiet, NULL);
    fz_set_error_callback(g_ctx, quiet, NULL);
    fz_install_load_system_font_funcs(g_ctx, loadFont, loadCjk, loadFallback);
    return true;
}

void cardviewExit(void)
{
    if (g_ctx)
        fz_drop_context(g_ctx);
    g_ctx = NULL;
}

void cardImageFree(CardImage *img)
{
    free(img->pixels);
    memset(img, 0, sizeof(*img));
}

// The page: the base CSS, the deck's, and the side in a body with Anki's classes.
static char *pageOf(const CardRender *r)
{
    // What MuPDF lacks (flexbox, grid, inline-block, ruby, web links), in terms it has (compat.h).
    CompatInfo info;
    char *css = compatCssInfo(r->css ? r->css : "", &info);
    float css_w = (float)r->width / r->scale;
    int row_chars = (int)(css_w / ROW_CHAR_CSS_PX);
    char *html = compatHtmlFor(r->html ? r->html : "", row_chars < ROW_CHARS_MIN ? ROW_CHARS_MIN : row_chars,
                               r->answer, &info);
    TextBuf b;
    textBufInit(&b, 16u << 20);
    textBufStr(&b, "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>\n");
    textBufStr(&b, BASE_CSS);
    textBufStr(&b, css ? css : (r->css ? r->css : ""));
    textBufStr(&b, "\n");
    textBufStr(&b, COMPAT_CSS_AFTER);
    char body[160];
    snprintf(body, sizeof(body), "\n</style></head><body class=\"card card%d%s\"><div id=\"qa\">", r->card_ord + 1,
             r->night ? " nightMode night_mode" : "");
    textBufStr(&b, body);
    textBufStr(&b, html ? html : (r->html ? r->html : ""));
    textBufStr(&b, "</div></body></html>");
    free(css);
    free(html);
    return textBufTake(&b, NULL);
}

static bool hasPicture(const char *html)
{
    for (; *html; html++)
        if (strncasecmp(html, "<img", 4) == 0)
            return true;
    return false;
}

// The HTML without its <img> tags.
static char *withoutPictures(const char *html)
{
    TextBuf b;
    textBufInit(&b, 16u << 20);
    for (const char *s = html; *s;) {
        if (strncasecmp(s, "<img", 4) == 0) {
            const char *end = strchr(s, '>');
            s = end ? end + 1 : s + strlen(s);
            continue;
        }
        textBufAdd(&b, s, 1);
        s++;
    }
    return textBufTake(&b, NULL);
}

static bool renderOnce(const CardRender *r, CardImage *out, char *error, size_t error_size);

bool cardviewRender(const CardRender *r, CardImage *out, char *error, size_t error_size)
{
    memset(out, 0, sizeof(*out));
    if (error_size)
        error[0] = 0;
    if (!ensureContext()) {
        snprintf(error, error_size, "Not enough memory to draw the card.");
        return false;
    }
    if (renderOnce(r, out, error, error_size))
        return true;
    if (!r->html || !hasPicture(r->html))
        return false;
    // A picture MuPDF can't read stops the whole card: the words, at least, are shown.
    char *plain = withoutPictures(r->html);
    if (!plain)
        return false;
    CardRender again = *r;
    again.html = plain;
    bool ok = renderOnce(&again, out, error, error_size);
    free(plain);
    return ok;
}

static bool renderOnce(const CardRender *r, CardImage *out, char *error, size_t error_size)
{
    char *page = pageOf(r);
    if (!page) {
        snprintf(error, error_size, "Not enough memory to draw the card.");
        return false;
    }
    fz_context *ctx = g_ctx;
    fz_buffer *buf = NULL;
    fz_archive *dir = NULL;
    fz_story *story = NULL;
    fz_pixmap *pix = NULL;
    fz_device *dev = NULL, *rec = NULL;
    fz_display_list *list = NULL;
    bool ok = false;
    fz_var(buf);
    fz_var(dir);
    fz_var(story);
    fz_var(pix);
    fz_var(dev);
    fz_var(rec);
    fz_var(list);
    fz_var(ok);
    fz_try(ctx)
    {
        buf = fz_new_buffer_from_copied_data(ctx, (const unsigned char *)page, strlen(page));
        if (r->media_dir && r->media_dir[0])
            dir = fz_open_directory(ctx, r->media_dir);
        story = fz_new_story(ctx, buf, NULL, 12.0f, dir);
        float css_w = (float)r->width / r->scale;
        fz_rect where = fz_make_rect(MARGIN_CSS, MARGIN_CSS, css_w - MARGIN_CSS, LAYOUT_TALL), filled;
        fz_place_story(ctx, story, where, &filled);
        float content = (filled.y1 > MARGIN_CSS ? filled.y1 : MARGIN_CSS) + MARGIN_CSS;
        int content_px = (int)(content * r->scale + 0.5f);
        int height = content_px < r->max_height ? content_px : r->max_height;
        height = height < 1 ? 1 : height;
        pix = fz_new_pixmap(ctx, fz_device_rgb(ctx), r->width, height, NULL, 1);
        uint32_t bg = r->background;
        unsigned char *s = fz_pixmap_samples(ctx, pix);
        for (int i = 0; i < r->width * height; i++)
            memcpy(s + (size_t)i * 4, &bg, 4);
        // Recorded at CSS size, then played scaled: drawn straight with a scale, MuPDF's box
        // backgrounds and borders keep their unscaled width.
        list = fz_new_display_list(ctx, fz_infinite_rect);
        rec = fz_new_list_device(ctx, list);
        fz_draw_story(ctx, story, rec, fz_identity);
        fz_close_device(ctx, rec);
        dev = fz_new_draw_device(ctx, fz_identity, pix);
        fz_run_display_list(ctx, list, dev, fz_scale(r->scale, r->scale), fz_infinite_rect, NULL);
        fz_close_device(ctx, dev);
        out->pixels = malloc((size_t)r->width * (size_t)height * 4);
        if (!out->pixels)
            fz_throw(ctx, FZ_ERROR_SYSTEM, "Not enough memory to draw the card.");
        memcpy(out->pixels, s, (size_t)r->width * (size_t)height * 4);
        out->width = r->width;
        out->height = height;
        out->content_height = content_px;
        ok = true;
    }
    fz_always(ctx)
    {
        fz_drop_device(ctx, dev);
        fz_drop_device(ctx, rec);
        fz_drop_display_list(ctx, list);
        fz_drop_pixmap(ctx, pix);
        fz_drop_story(ctx, story);
        fz_drop_archive(ctx, dir);
        fz_drop_buffer(ctx, buf);
    }
    fz_catch(ctx)
    {
        snprintf(error, error_size, "The card couldn't be drawn: %s", fz_caught_message(ctx));
        cardImageFree(out);
        ok = false;
    }
    free(page);
    return ok;
}

bool cardviewWebpFits(const unsigned char *data, size_t size)
{
    WebPBitstreamFeatures info;
    if (WebPGetFeatures(data, size, &info) != VP8_STATUS_OK || info.has_animation)
        return false;
    return info.width > 0 && info.height > 0 && (long long)info.width * info.height <= WEBP_MAX_PIXELS;
}

bool cardviewWebpToPng(const char *webp_path, const char *png_path)
{
    if (!ensureContext())
        return false;
    FILE *f = fopen(webp_path, "rb");
    if (!f)
        return false;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *data = size > 0 && size < WEBP_MAX_BYTES ? malloc((size_t)size) : NULL;
    bool ok = data && fread(data, 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    int w = 0, h = 0;
    ok = ok && cardviewWebpFits(data, (size_t)size);  // Before any memory is taken for its pixels.
    uint8_t *rgba = ok ? WebPDecodeRGBA(data, (size_t)size, &w, &h) : NULL;
    free(data);
    if (!rgba || w <= 0 || h <= 0 || (long long)w * h > WEBP_MAX_PIXELS) {
        WebPFree(rgba);
        return false;
    }
    fz_context *ctx = g_ctx;
    fz_pixmap *pix = NULL;
    char part[1100];
    snprintf(part, sizeof(part), "%s.part", png_path);
    ok = false;
    fz_var(pix);
    fz_var(ok);
    fz_try(ctx)
    {
        pix = fz_new_pixmap(ctx, fz_device_rgb(ctx), w, h, NULL, 1);
        unsigned char *s = fz_pixmap_samples(ctx, pix);
        for (int i = 0; i < w * h; i++) {  // MuPDF keeps colors premultiplied by alpha.
            unsigned a = rgba[i * 4 + 3];
            s[i * 4 + 0] = (unsigned char)(rgba[i * 4 + 0] * a / 255);
            s[i * 4 + 1] = (unsigned char)(rgba[i * 4 + 1] * a / 255);
            s[i * 4 + 2] = (unsigned char)(rgba[i * 4 + 2] * a / 255);
            s[i * 4 + 3] = (unsigned char)a;
        }
        fz_save_pixmap_as_png(ctx, pix, part);
        ok = true;
    }
    fz_always(ctx)
    {
        fz_drop_pixmap(ctx, pix);
    }
    fz_catch(ctx)
    {
        ok = false;
    }
    WebPFree(rgba);
    if (ok)
        ok = rename(part, png_path) == 0;
    if (!ok)
        remove(part);
    return ok;
}
