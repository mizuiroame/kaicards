// SPDX-License-Identifier: AGPL-3.0-or-later
#include "compat.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "textbuf.h"

#define OUT_MAX (8u * 1024u * 1024u)
#define OPEN_TAGS_MAX 16
#define TAG_NAME_MAX 16

const char *const COMPAT_CSS_AFTER =
    // Pictures inline, so a centered box centers them (MuPDF can't center a block with margins).
    "body.card img { display: inline; }\n"
    // A summary keeps its box's color (MuPDF draws it black otherwise).
    "body.card summary { color: inherit; display: block; }\n"
    // Furigana left inline (a line mostly in another script): the reading raised, after its base.
    "body.card ruby rt { vertical-align: super; }\n"
    // Furigana rows: the reading over its base, the row centered by the empty cells at its sides.
    "table.kc-furi { width: 100%; border-collapse: collapse; margin: 0; }\n"
    "table.kc-furi td { padding: 0; vertical-align: bottom; }\n"
    // The side cells hold a long run of tiny hidden words: MuPDF gives a table's spare width to its
    // columns in proportion to how much they could stretch, so two equal sides center the middle.
    ".kc-fill { font-size: 1px; line-height: 0; visibility: hidden; }\n"
    "table.kc-furi td.kc-w { text-align: center; white-space: nowrap; }\n"
    "body.card table.kc-furi ruby { display: block; }\n"
    "body.card table.kc-furi ruby rt { display: block; font-size: 55%; line-height: 1.15; text-align: center; }\n";

// strcasestr, which newlib may not declare.
static const char *findNoCase(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (; *hay; hay++)
        if (strncasecmp(hay, needle, n) == 0)
            return hay;
    return NULL;
}

// --- CSS ---

// The value of property in a rule's body (lowercase, spaces squeezed), into out; false if it isn't there.
static bool property(const char *body, size_t len, const char *name, char *out, size_t size)
{
    size_t n = strlen(name);
    for (size_t i = 0; i + n < len; i++) {
        if (strncasecmp(body + i, name, n) != 0 || (i && (isalnum((unsigned char)body[i - 1]) || body[i - 1] == '-')))
            continue;
        size_t j = i + n;
        while (j < len && isspace((unsigned char)body[j]))
            j++;
        if (j >= len || body[j] != ':')
            continue;
        j++;
        size_t o = 0;
        while (j < len && body[j] != ';' && body[j] != '}' && o + 1 < size) {
            if (!isspace((unsigned char)body[j]) || (o && out[o - 1] != ' '))
                out[o++] = (char)tolower((unsigned char)(isspace((unsigned char)body[j]) ? ' ' : body[j]));
            j++;
        }
        while (o && out[o - 1] == ' ')
            o--;
        out[o] = 0;
        return true;
    }
    return false;
}

static bool centers(const char *body, size_t len)
{
    char v[64];
    static const char *const PROPS[] = {"align-items", "justify-content", "justify-items", "place-items",
                                        "place-content", "align-content"};
    for (size_t i = 0; i < sizeof(PROPS) / sizeof(PROPS[0]); i++)
        if (property(body, len, PROPS[i], v, sizeof(v)) &&
            (strstr(v, "center") || strstr(v, "space-around") || strstr(v, "space-evenly")))
            return true;
    return false;
}

// One rule's body: display values MuPDF lacks replaced, and text-align added for a centering box.
static void rewriteBody(TextBuf *b, const char *body, size_t len)
{
    char display[64] = "";
    bool has_display = property(body, len, "display", display, sizeof(display));
    bool box = has_display && (strstr(display, "flex") || strstr(display, "grid"));
    for (size_t i = 0; i < len;) {
        if (strncasecmp(body + i, "display", 7) == 0 &&
            (i == 0 || (!isalnum((unsigned char)body[i - 1]) && body[i - 1] != '-'))) {
            size_t j = i + 7;
            while (j < len && isspace((unsigned char)body[j]))
                j++;
            if (j < len && body[j] == ':') {
                size_t end = j + 1;
                while (end < len && body[end] != ';')
                    end++;
                char v[64];
                snprintf(v, sizeof(v), "%.*s", (int)(end - j - 1), body + j + 1);
                const char *value = v;
                while (isspace((unsigned char)*value))
                    value++;
                const char *now = !strncasecmp(value, "inline-flex", 11) || !strncasecmp(value, "inline-grid", 11) ||
                                          !strncasecmp(value, "inline-block", 12)
                                      ? "inline"
                                  : !strncasecmp(value, "flex", 4) || !strncasecmp(value, "grid", 4) ? "block"
                                                                                                    : NULL;
                if (now) {
                    textBufStr(b, "display: ");
                    textBufStr(b, now);
                    i = end;
                    continue;
                }
            }
        }
        textBufAdd(b, body + i, 1);
        i++;
    }
    if (box && centers(body, len))
        textBufStr(b, "; text-align: center");
}

// A rule's selector, without ":not([attribute...])": MuPDF drops a rule with :not() whole, and
// such attributes are set by a deck's scripts, which don't run here, so the element never has it.
static void addSelector(TextBuf *b, const char *s, const char *stop)
{
    while (s < stop) {
        if (!strncasecmp(s, ":not([", 6)) {
            const char *end = s + 6;
            int depth = 1;  // The parenthesis of :not(.
            while (end < stop && depth) {
                depth += *end == '(';
                depth -= *end == ')';
                end++;
            }
            if (!depth) {
                s = end;
                continue;
            }
        }
        textBufAdd(b, s, 1);
        s++;
    }
}

char *compatCss(const char *css)
{
    TextBuf b;
    textBufInit(&b, OUT_MAX);
    const char *s = css ? css : "";
    while (*s) {
        const char *open = strchr(s, '{');
        if (!open) {
            textBufStr(&b, s);
            break;
        }
        const char *close = strchr(open + 1, '}'), *inner = strchr(open + 1, '{');
        if (!close) {
            textBufStr(&b, s);
            break;
        }
        addSelector(&b, s, open + 1);
        if (inner && inner < close) {  // A block of rules (@media): its rules come next.
            s = open + 1;
            continue;
        }
        rewriteBody(&b, open + 1, (size_t)(close - open - 1));
        textBufAdd(&b, close, 1);
        s = close + 1;
    }
    return textBufTake(&b, NULL);
}

// --- HTML ---

static bool isBlockTag(const char *name)
{
    static const char *const BLOCKS[] = {"div", "p", "br", "hr", "li", "ul", "ol", "table", "tr", "td", "th",
                                         "section", "header", "footer", "details", "summary", "h1", "h2", "h3",
                                         "h4", "h5", "h6", "blockquote", "pre", "dl", "dt", "dd", "body", "html"};
    for (size_t i = 0; i < sizeof(BLOCKS) / sizeof(BLOCKS[0]); i++)
        if (!strcasecmp(name, BLOCKS[i]))
            return true;
    return false;
}

// The tag at s ("<b class=x>", "</div>"): its name (lowercase), whether it closes, and its end (after '>').
static const char *readTag(const char *s, char *name, size_t size, bool *closing)
{
    const char *p = s + 1;
    *closing = *p == '/';
    if (*closing)
        p++;
    size_t n = 0;
    while (isalnum((unsigned char)*p) && n + 1 < size)
        name[n++] = (char)tolower((unsigned char)*p++);
    name[n] = 0;
    const char *end = strchr(p, '>');
    return end ? end + 1 : NULL;
}

// How wide text is, in characters: a CJK (3- or 4-byte UTF-8) one 1, the rest half. Tags don't count.
static float widthOf(const char *s, size_t len)
{
    float w = 0;
    for (size_t i = 0; i < len;) {
        unsigned char c = (unsigned char)s[i];
        if (c == '<') {
            const char *end = memchr(s + i, '>', len - i);
            i = end ? (size_t)(end - s) + 1 : len;
            continue;
        }
        if (c == '&') {
            const char *end = memchr(s + i, ';', len - i < 10 ? len - i : 10);
            w += 0.5f;
            i = end ? (size_t)(end - s) + 1 : i + 1;
            continue;
        }
        size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        w += n >= 3 ? 1.0f : 0.5f;
        i += n;
    }
    return w;
}

typedef struct {
    const char *start;  // A cell's HTML in the source (a ruby element, or the text between).
    size_t len;
    float width;
    char opened[OPEN_TAGS_MAX][TAG_NAME_MAX * 4];  // The inline tags open when it starts ("<b>", "<span class=x>").
    int open_count;
    bool ruby;    // A reading over a base: never broken.
    bool bigger;  // Inside <b> or <strong>, which decks often make larger.
    char *owned;  // Its HTML as rewritten (a ruby, reading first), instead of start and len; malloc'd.
} Cell;

// A ruby element (<ruby>base<rt>reading</rt></ruby>, with <rb> and <rp> too) written reading first,
// so the reading stacks over its base: <ruby ...><rt>reading</rt>base</ruby>.
static char *readingFirst(const char *p, size_t len)
{
    const char *stop = p + len;
    const char *open_end = memchr(p, '>', len);
    if (!open_end)
        return NULL;
    TextBuf base, reading, out;
    textBufInit(&base, OUT_MAX);
    textBufInit(&reading, OUT_MAX);
    textBufInit(&out, OUT_MAX);
    bool in_rt = false, in_rp = false;
    for (const char *s = open_end + 1; s < stop;) {
        if (*s == '<') {
            char name[TAG_NAME_MAX];
            bool closing;
            const char *end = readTag(s, name, sizeof(name), &closing);
            if (!end || end > stop)
                break;
            if (!strcmp(name, "rt"))
                in_rt = !closing;
            else if (!strcmp(name, "rp"))
                in_rp = !closing;
            else if (!strcmp(name, "ruby") || !strcmp(name, "rb"))
                ;  // Their tags go; what they hold stays.
            else if (!in_rp)
                textBufAdd(in_rt ? &reading : &base, s, (size_t)(end - s));
            s = end;
            continue;
        }
        if (!in_rp)
            textBufAdd(in_rt ? &reading : &base, s, 1);
        s++;
    }
    char *b = textBufTake(&base, NULL), *r = textBufTake(&reading, NULL);
    textBufAdd(&out, p, (size_t)(open_end - p + 1));
    textBufStr(&out, "<rt>");
    textBufStr(&out, r ? r : "");
    textBufStr(&out, "</rt>");
    textBufStr(&out, b ? b : "");
    textBufStr(&out, "</ruby>");
    free(b);
    free(r);
    return textBufTake(&out, NULL);
}

// Whether bold starts between s and stop.
static bool findBold(const char *s, const char *stop)
{
    for (const char *p = s; p < stop; p++)
        if (*p == '<' && (!strncasecmp(p, "<b>", 3) || !strncasecmp(p, "<b ", 3) || !strncasecmp(p, "<strong", 7)))
            return true;
    return false;
}

// Whether a run of text is mostly Latin letters (a sentence in Spanish with a word of furigana):
// left as it is, since cells would break its words apart.
static bool mostlyLatin(const char *s, const char *stop)
{
    int latin = 0;
    float cjk = 0;
    for (const char *p = s; p < stop;) {
        if (*p == '<') {
            const char *end = memchr(p, '>', (size_t)(stop - p));
            p = end ? end + 1 : stop;
            continue;
        }
        unsigned char c = (unsigned char)*p;
        if (isalpha(c))
            latin++;
        size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        if (n >= 3)
            cjk += 1.0f;
        p += n;
    }
    return latin > 6 && (float)latin * 0.5f > cjk;
}

// The end of the ruby element starting at s, or NULL.
static const char *rubyEnd(const char *s)
{
    const char *end = findNoCase(s, "</ruby>");
    return end ? end + 7 : NULL;
}

#define BIGGER_TEXT 1.2f   // How much larger bold text may be than the rest.
#define CELL_SLACK_EM 0.02f       // Plain text's cells,
#define RUBY_SLACK_EM 0.2f        // and furigana's: a little air between one reading and the next.
#define PLAIN_CELL_MIN_CHARS 4.0f
#define FILL_WORDS 2400  // At 1px, wider than any card.

static const char *filler(void)
{
    static char text[sizeof("<span class=\"kc-fill\">") + FILL_WORDS * 2 + sizeof("</span>")];
    if (!text[0]) {
        size_t o = (size_t)snprintf(text, sizeof(text), "<span class=\"kc-fill\">");
        for (int i = 0; i < FILL_WORDS; i++) {
            text[o++] = 'x';
            text[o++] = ' ';
        }
        snprintf(text + o, sizeof(text) - o, "</span>");
    }
    return text;
}

// Writes the cells of a run as rows of a centered table, each row up to row_chars wide.
static void writeRows(TextBuf *b, Cell *cells, int count, int row_chars)
{
    int first = 0;
    while (first < count) {
        float width = 0;
        int last = first;
        while (last < count && (last == first || width + cells[last].width <= (float)row_chars))
            width += cells[last++].width;
        textBufStr(b, "<table class=\"kc-furi\"><tr><td class=\"kc-side\">");
        textBufStr(b, filler());
        textBufStr(b, "</td>");
        for (int i = first; i < last; i++) {
            // Its width given, in ems: MuPDF measures a cell's text before the console's CJK font is
            // chosen for it, too narrow, and the next cell would overlap it.
            float em = cells[i].width * (cells[i].bigger ? BIGGER_TEXT : 1.0f) +
                       (cells[i].ruby ? RUBY_SLACK_EM : CELL_SLACK_EM);
            char td[64];
            snprintf(td, sizeof(td), "<td class=\"kc-w\" style=\"width: %.2fem\">", (double)em);
            textBufStr(b, td);
            for (int t = 0; t < cells[i].open_count; t++)  // The inline tags around it, open again inside its cell.
                textBufStr(b, cells[i].opened[t]);
            if (cells[i].owned)
                textBufStr(b, cells[i].owned);
            else
                textBufAdd(b, cells[i].start, cells[i].len);
            // Closed at the cell's end: what opened before and inside it.
            char stack[OPEN_TAGS_MAX * 2][TAG_NAME_MAX];
            int depth = 0;
            for (int t = 0; t < cells[i].open_count && depth < OPEN_TAGS_MAX * 2; t++) {
                bool closing;
                readTag(cells[i].opened[t], stack[depth], TAG_NAME_MAX, &closing);
                depth++;
            }
            for (const char *p = cells[i].start; p < cells[i].start + cells[i].len; p++) {
                if (*p != '<')
                    continue;
                char name[TAG_NAME_MAX];
                bool closing;
                readTag(p, name, sizeof(name), &closing);
                if (!name[0] || !strcmp(name, "ruby") || !strcmp(name, "rt") || !strcmp(name, "rb") ||
                    !strcmp(name, "rp") || !strcmp(name, "img"))
                    continue;
                if (closing) {
                    if (depth && !strcmp(stack[depth - 1], name))
                        depth--;
                } else if (depth < OPEN_TAGS_MAX * 2) {
                    snprintf(stack[depth++], TAG_NAME_MAX, "%s", name);
                }
            }
            while (depth > 0) {
                textBufStr(b, "</");
                textBufStr(b, stack[--depth]);
                textBufStr(b, ">");
            }
            textBufStr(b, "</td>");
        }
        textBufStr(b, "<td class=\"kc-side\">");
        textBufStr(b, filler());
        textBufStr(b, "</td></tr></table>");
        first = last;
    }
}

// The open inline tags at a point: the stack, kept as their opening tags' text.
typedef struct {
    char tags[OPEN_TAGS_MAX][TAG_NAME_MAX * 4];
    char names[OPEN_TAGS_MAX][TAG_NAME_MAX];
    int count;
} OpenTags;

static void track(OpenTags *o, const char *tag, size_t len, const char *name, bool closing)
{
    if (!strcmp(name, "img") || !strcmp(name, "br") || !name[0])
        return;
    if (closing) {
        for (int i = o->count - 1; i >= 0; i--)
            if (!strcmp(o->names[i], name)) {
                o->count = i;
                return;
            }
        return;
    }
    if (o->count < OPEN_TAGS_MAX && len < sizeof(o->tags[0])) {
        snprintf(o->tags[o->count], sizeof(o->tags[0]), "%.*s", (int)len, tag);
        snprintf(o->names[o->count], sizeof(o->names[0]), "%s", name);
        o->count++;
    }
}

// One run of inline content (between block tags) that has furigana: as rows of cells.
static void writeRun(TextBuf *b, const char *s, const char *stop, int row_chars)
{
    // Plain text between readings is one cell, split only when it's long (a row must be able to break).
    float split = (float)row_chars / 3.0f > PLAIN_CELL_MIN_CHARS ? (float)row_chars / 3.0f : PLAIN_CELL_MIN_CHARS;
    Cell *cells = calloc(256, sizeof(Cell));
    if (!cells) {
        textBufAdd(b, s, (size_t)(stop - s));
        return;
    }
    int count = 0;
    OpenTags open = {0};
    const char *p = s;
    while (p < stop && count < 256) {
        Cell *c = &cells[count];
        c->open_count = open.count;
        for (int i = 0; i < open.count; i++)
            snprintf(c->opened[i], sizeof(c->opened[i]), "%s", open.tags[i]);
        c->start = p;
        for (int i = 0; i < open.count; i++)
            c->bigger = c->bigger || !strcmp(open.names[i], "b") || !strcmp(open.names[i], "strong");
        if (!strncasecmp(p, "<ruby", 5) && (p[5] == '>' || isspace((unsigned char)p[5]))) {
            const char *end = rubyEnd(p);
            if (!end || end > stop)
                end = stop;
            c->len = (size_t)(end - p);
            // Its width: the base's or the reading's at half size, whichever is wider.
            const char *rt = findNoCase(p, "<rt");
            float base = widthOf(p, (size_t)((rt && rt < end ? rt : end) - p));
            float reading = rt && rt < end ? widthOf(rt, (size_t)(end - rt)) * 0.55f : 0;
            c->width = base > reading ? base : reading;
            c->ruby = true;
            c->owned = readingFirst(p, c->len);
            p = end;
        } else {
            // Text up to the next ruby; tags in it are followed so the next cell can reopen them.
            const char *q = p;
            while (q < stop) {
                if (*q == '<') {
                    if (!strncasecmp(q, "<ruby", 5) && (q[5] == '>' || isspace((unsigned char)q[5])))
                        break;
                    char name[TAG_NAME_MAX];
                    bool closing;
                    const char *end = readTag(q, name, sizeof(name), &closing);
                    if (!end || end > stop)
                        end = stop;
                    track(&open, q, (size_t)(end - q), name, closing);
                    q = end;
                    continue;
                }
                // Long text: a cell per few characters, so rows can break between them.
                if (widthOf(p, (size_t)(q - p)) >= split && (unsigned char)*q >= 0x80 &&
                    ((unsigned char)*q & 0xC0) != 0x80)
                    break;
                q++;
            }
            c->len = (size_t)(q - p);
            c->width = widthOf(p, c->len);
            c->bigger = c->bigger || findBold(p, q);
            p = q;
        }
        if (c->len)
            count++;
    }
    if (p < stop && count == 256) {  // Too many: the rest as it was.
        writeRows(b, cells, count, row_chars);
        textBufAdd(b, p, (size_t)(stop - p));
    } else {
        writeRows(b, cells, count, row_chars);
    }
    for (int i = 0; i < count; i++)
        free(cells[i].owned);
    free(cells);
}

// Drops links to web pages (<a href="http...">...</a>): they can't be opened here.
static char *withoutWebLinks(const char *html)
{
    TextBuf b;
    textBufInit(&b, OUT_MAX);
    for (const char *s = html; *s;) {
        if (!strncasecmp(s, "<a ", 3)) {
            const char *tag_end = strchr(s, '>');
            const char *href = findNoCase(s, "href=");
            if (tag_end && href && href < tag_end) {
                const char *v = href + 5;
                v += *v == '"' || *v == '\'';
                const char *end = findNoCase(tag_end, "</a>");
                if (end && (!strncasecmp(v, "http:", 5) || !strncasecmp(v, "https:", 6))) {
                    s = end + 4;
                    continue;
                }
            }
        }
        textBufAdd(&b, s, 1);
        s++;
    }
    return textBufTake(&b, NULL);
}

char *compatHtml(const char *html, int row_chars)
{
    char *clean = withoutWebLinks(html ? html : "");
    if (!clean)
        return NULL;
    if (!findNoCase(clean, "<ruby"))
        return clean;
    TextBuf b;
    textBufInit(&b, OUT_MAX);
    const char *s = clean;
    while (*s) {
        // The next run: up to a block tag.
        const char *run = s, *p = s;
        bool ruby = false;
        while (*p) {
            if (*p == '<') {
                char name[TAG_NAME_MAX];
                bool closing;
                const char *end = readTag(p, name, sizeof(name), &closing);
                if (!end)
                    break;
                if (isBlockTag(name))
                    break;
                ruby = ruby || (!closing && !strcmp(name, "ruby"));
                p = end;
                continue;
            }
            p++;
        }
        // Spaces at its ends stay outside the table.
        const char *lead = run, *trail = p;
        while (lead < trail && isspace((unsigned char)*lead))
            lead++;
        while (trail > lead && isspace((unsigned char)trail[-1]))
            trail--;
        if (ruby && lead < trail && !mostlyLatin(lead, trail)) {
            textBufAdd(&b, run, (size_t)(lead - run));
            writeRun(&b, lead, trail, row_chars);
            textBufAdd(&b, trail, (size_t)(p - trail));
        } else {
            textBufAdd(&b, run, (size_t)(p - run));
        }
        if (!*p)
            break;
        const char *end = strchr(p, '>');  // The block tag itself.
        if (!end) {
            textBufStr(&b, p);
            break;
        }
        textBufAdd(&b, p, (size_t)(end - p + 1));
        s = end + 1;
    }
    free(clean);
    return textBufTake(&b, NULL);
}
