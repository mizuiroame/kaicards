// SPDX-License-Identifier: AGPL-3.0-or-later
#include "template.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "textbuf.h"

#define HTML_MAX (4u * 1024u * 1024u)  // A side's HTML stops growing here.
#define FIELD_SEP '\x1f'
#define SECTION_DEPTH_MAX 32

// strcasestr, which newlib may not declare.
static const char *findNoCase(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (; *hay; hay++)
        if (strncasecmp(hay, needle, n) == 0)
            return hay;
    return NULL;
}

// --- Fields ---

char *noteField(const char *flds, int index)
{
    const char *s = flds ? flds : "";
    for (int i = 0; i < index; i++) {
        const char *sep = strchr(s, FIELD_SEP);
        if (!sep)
            return strdup("");
        s = sep + 1;
    }
    const char *end = strchr(s, FIELD_SEP);
    size_t len = end ? (size_t)(end - s) : strlen(s);
    char *out = malloc(len + 1);
    if (out) {
        memcpy(out, s, len);
        out[len] = 0;
    }
    return out;
}

static void addCodePoint(TextBuf *b, unsigned cp)
{
    char u[4];
    size_t n;
    if (cp < 0x80) {
        u[0] = (char)cp;
        n = 1;
    } else if (cp < 0x800) {
        u[0] = (char)(0xC0 | (cp >> 6));
        u[1] = (char)(0x80 | (cp & 0x3F));
        n = 2;
    } else if (cp < 0x10000) {
        u[0] = (char)(0xE0 | (cp >> 12));
        u[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        u[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    } else {
        u[0] = (char)(0xF0 | (cp >> 18));
        u[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        u[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        u[3] = (char)(0x80 | (cp & 0x3F));
        n = 4;
    }
    textBufAdd(b, u, n);
}

// An entity at s ("&amp;"): adds what it stands for and returns its length, or 0 if it isn't one.
static size_t readEntity(const char *s, TextBuf *b)
{
    static const struct {
        const char *name;
        unsigned cp;
    } NAMED[] = {{"&nbsp;", ' '}, {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
    for (size_t i = 0; i < sizeof(NAMED) / sizeof(NAMED[0]); i++) {
        size_t len = strlen(NAMED[i].name);
        if (strncmp(s, NAMED[i].name, len) == 0) {
            addCodePoint(b, NAMED[i].cp);
            return len;
        }
    }
    if (s[1] == '#') {
        char *end;
        bool hex = s[2] == 'x' || s[2] == 'X';
        unsigned long cp = strtoul(s + (hex ? 3 : 2), &end, hex ? 16 : 10);
        if (*end == ';' && cp > 0 && cp < 0x110000) {
            addCodePoint(b, (unsigned)cp);
            return (size_t)(end - s) + 1;
        }
    }
    return 0;
}

char *htmlToText(const char *html)
{
    TextBuf b;
    textBufInit(&b, HTML_MAX);
    bool space = true;  // A space was the last thing added (or nothing was).
    for (const char *s = html ? html : ""; *s;) {
        if (*s == '<') {
            const char *end = strchr(s, '>');
            if (!end)
                break;
            if (!space && (strncasecmp(s, "<br", 3) == 0 || strncasecmp(s, "<div", 4) == 0 ||
                           strncasecmp(s, "</div", 5) == 0 || strncasecmp(s, "<p", 2) == 0)) {
                textBufAdd(&b, " ", 1);
                space = true;
            }
            s = end + 1;
            continue;
        }
        if (*s == '&') {
            TextBuf one;
            textBufInit(&one, 8);
            size_t len = readEntity(s, &one);
            char *decoded = textBufTake(&one, NULL);
            if (len && decoded) {
                bool is_space = decoded[0] == ' ';
                if (!(is_space && space))
                    textBufStr(&b, decoded);
                space = is_space;
                s += len;
                free(decoded);
                continue;
            }
            free(decoded);
        }
        if (isspace((unsigned char)*s)) {
            if (!space)
                textBufAdd(&b, " ", 1);
            space = true;
        } else {
            textBufAdd(&b, s, 1);
            space = false;
        }
        s++;
    }
    char *out = textBufTake(&b, NULL);
    if (out) {
        size_t len = strlen(out);
        while (len && out[len - 1] == ' ')
            out[--len] = 0;
    }
    return out;
}

char *noteFieldText(const char *flds, int index)
{
    char *field = noteField(flds, index);
    char *text = htmlToText(field);
    free(field);
    return text;
}

static int fieldIndex(const Notetype *nt, const char *name, size_t len)
{
    for (int i = 0; i < nt->field_count; i++)
        if (strlen(nt->fields[i]) == len && strncmp(nt->fields[i], name, len) == 0)
            return i;
    for (int i = 0; i < nt->field_count; i++)
        if (strlen(nt->fields[i]) == len && strncasecmp(nt->fields[i], name, len) == 0)
            return i;
    return -1;
}

// A field is empty if it has nothing but tags and spaces.
static bool fieldEmpty(const char *value)
{
    char *text = htmlToText(value);
    bool empty = !text || !text[0];
    // An image or a sound alone is not empty.
    if (empty && value && (strstr(value, "<img") || strstr(value, "[sound:")))
        empty = false;
    free(text);
    return empty;
}

// --- Cloze ---

int templateClozeNumbers(const char *text, int *out, int max)
{
    int n = 0;
    for (const char *s = text; (s = strstr(s, "{{c"));) {
        s += 3;
        char *end;
        long num = strtol(s, &end, 10);
        if (end == s || strncmp(end, "::", 2) != 0 || num <= 0 || num > 500)
            continue;
        bool seen = false;
        for (int i = 0; i < n; i++)
            seen = seen || out[i] == num;
        if (!seen && n < max) {
            int at = n++;
            while (at > 0 && out[at - 1] > num) {
                out[at] = out[at - 1];
                at--;
            }
            out[at] = (int)num;
        }
    }
    return n;
}

// The end of a cloze starting at s ("{{c1::"): where its closing "}}" is, with nested ones skipped.
static const char *clozeEnd(const char *s)
{
    int depth = 0;
    for (const char *p = s; *p; p++) {
        if (strncmp(p, "{{c", 3) == 0 && isdigit((unsigned char)p[3])) {
            depth++;
            p += 2;
        } else if (strncmp(p, "}}", 2) == 0) {
            if (--depth == 0)
                return p;
            p++;
        }
    }
    return NULL;
}

static void renderCloze(TextBuf *b, const char *text, size_t len, int number, bool answer);

// One cloze's body (between "::" and its end): its text and its hint.
static void renderOneCloze(TextBuf *b, const char *body, size_t len, int num, int number, bool answer)
{
    // The hint: after the last "::" outside nested clozes.
    size_t text_len = len, depth = 0;
    const char *hint = NULL;
    for (size_t i = 0; i + 1 < len; i++) {
        if (strncmp(body + i, "{{", 2) == 0)
            depth++;
        else if (strncmp(body + i, "}}", 2) == 0 && depth)
            depth--;
        else if (!depth && strncmp(body + i, "::", 2) == 0) {
            text_len = i;
            hint = body + i + 2;
        }
    }
    if (num == number && !answer) {
        textBufStr(b, "<span class=\"cloze\">[");
        if (hint)
            textBufAdd(b, hint, (size_t)(body + len - hint));
        else
            textBufStr(b, "...");
        textBufStr(b, "]</span>");
        return;
    }
    textBufStr(b, num == number ? "<span class=\"cloze\">" : "<span class=\"cloze-inactive\">");
    renderCloze(b, body, text_len, number, answer);
    textBufStr(b, "</span>");
}

static void renderCloze(TextBuf *b, const char *text, size_t len, int number, bool answer)
{
    const char *s = text, *stop = text + len;
    while (s < stop) {
        const char *open = NULL;
        for (const char *p = s; p + 3 < stop; p++)
            if (strncmp(p, "{{c", 3) == 0 && isdigit((unsigned char)p[3])) {
                open = p;
                break;
            }
        if (!open) {
            textBufAdd(b, s, (size_t)(stop - s));
            return;
        }
        textBufAdd(b, s, (size_t)(open - s));
        char *after;
        long num = strtol(open + 3, &after, 10);
        const char *end = clozeEnd(open);
        if (strncmp(after, "::", 2) != 0 || !end || end > stop) {
            textBufAdd(b, open, 3);
            s = open + 3;
            continue;
        }
        const char *body = after + 2;
        renderOneCloze(b, body, (size_t)(end - body), (int)num, number, answer);
        s = end + 2;
    }
}

// --- Furigana: "漢字[かんじ]" ---

// The start of the word a reading belongs to: back to a space or the text's start.
static const char *rubyBase(const char *start, const char *bracket)
{
    const char *p = bracket;
    while (p > start && p[-1] != ' ' && p[-1] != '>')
        p--;
    return p;
}

static void renderFurigana(TextBuf *b, const char *text, int mode)  // 0 furigana, 1 kana, 2 kanji
{
    const char *s = text;
    for (;;) {
        const char *open = strchr(s, '[');
        const char *close = open ? strchr(open, ']') : NULL;
        if (!open || !close || strncmp(open, "[sound:", 7) == 0) {
            textBufStr(b, s);
            return;
        }
        const char *base = rubyBase(s, open);
        // The space before a word with a reading only marks where it starts: Anki drops it (its
        // filters match " ?base[reading]").
        textBufAdd(b, s, (size_t)(base - s) - (base > s && base[-1] == ' ' ? 1 : 0));
        if (base < open && base[0] == ' ')
            base++;
        if (mode == 0) {
            textBufStr(b, "<ruby>");
            textBufAdd(b, base, (size_t)(open - base));
            textBufStr(b, "<rt>");
            textBufAdd(b, open + 1, (size_t)(close - open - 1));
            textBufStr(b, "</rt></ruby>");
        } else if (mode == 1) {
            textBufAdd(b, open + 1, (size_t)(close - open - 1));
        } else {
            textBufAdd(b, base, (size_t)(open - base));
        }
        s = close + 1;
    }
}

// --- Rendering ---

typedef struct {
    const CardContext *c;
    bool answer;
    bool blank;              // Every field as empty (to tell whether a front shows anything).
    const char *front_side;  // The question's HTML, for {{FrontSide}}.
    RenderedSide *side;
} Render;

static void renderTyping(Render *r, TextBuf *b, const char *value, const char *field)
{
    if (!r->answer) {
        r->side->wants_typing = true;
        snprintf(r->side->type_field, sizeof(r->side->type_field), "%s", field);
        textBufStr(b, "<div class=\"kc-typebox\">");
        if (r->c->typed && r->c->typed[0])
            textBufEscaped(b, r->c->typed, strlen(r->c->typed));
        else
            textBufStr(b, "&#160;");
        textBufStr(b, "</div>");
        return;
    }
    char *expected = htmlToText(value);
    const char *typed = r->c->typed ? r->c->typed : "";
    bool right = expected && strcasecmp(expected, typed) == 0;
    textBufStr(b, "<div class=\"kc-typed\">");
    if (typed[0] && !right) {
        textBufStr(b, "<span class=\"kc-typebad\">");
        textBufEscaped(b, typed, strlen(typed));
        textBufStr(b, "</span><br>&#8595;<br>");
    }
    textBufStr(b, "<span class=\"kc-typegood\">");
    if (expected)
        textBufEscaped(b, expected, strlen(expected));
    textBufStr(b, "</span></div>");
    free(expected);
}

// The value of {{filters:name}} (inner: the text between the braces).
static void renderReplacement(Render *r, TextBuf *b, const char *inner, size_t len)
{
    while (len && isspace((unsigned char)*inner)) {
        inner++;
        len--;
    }
    while (len && isspace((unsigned char)inner[len - 1]))
        len--;
    // The field's name is after the last ':'; the filters before it, applied from the right.
    size_t name_at = 0;
    for (size_t i = 0; i < len; i++)
        if (inner[i] == ':')
            name_at = i + 1;
    const char *name = inner + name_at;
    size_t name_len = len - name_at;
    const CardContext *c = r->c;
    char *value = NULL;
    if (name_len == 9 && strncmp(name, "FrontSide", 9) == 0) {
        value = strdup(r->answer && r->front_side ? r->front_side : "");
    } else if (name_len == 4 && strncmp(name, "Tags", 4) == 0) {
        value = htmlToText(c->tags);
    } else if (name_len == 4 && strncmp(name, "Type", 4) == 0) {
        value = strdup(c->nt->name);
    } else if (name_len == 4 && strncmp(name, "Deck", 4) == 0) {
        value = strdup(c->deck ? c->deck : "");
    } else if (name_len == 7 && strncmp(name, "Subdeck", 7) == 0) {
        value = strdup(c->deck ? deckLeaf(c->deck) : "");
    } else if (name_len == 4 && strncmp(name, "Card", 4) == 0) {
        const char *card = "";
        for (int i = 0; i < c->nt->template_count; i++)
            if (c->nt->templates[i].ord == c->ord || c->nt->kind == NOTETYPE_CLOZE)
                card = c->nt->templates[i].name;
        value = strdup(card);
    } else {
        int idx = fieldIndex(c->nt, name, name_len);
        if (idx < 0) {  // As Anki: an unknown field is shown as such.
            TextBuf e;
            textBufInit(&e, 512);
            textBufStr(&e, "<span class=\"kc-missing\">{{");
            textBufEscaped(&e, inner, len);
            textBufStr(&e, "}}: unknown field</span>");
            value = textBufTake(&e, NULL);
        } else {
            value = r->blank ? strdup("") : noteField(c->flds, idx);
        }
    }
    if (!value)
        return;
    // Filters, right to left.
    size_t end = name_at ? name_at - 1 : 0;
    while (end > 0) {
        size_t start = end;
        while (start > 0 && inner[start - 1] != ':')
            start--;
        const char *filter = inner + start;
        size_t flen = end - start;
        TextBuf out;
        textBufInit(&out, HTML_MAX);
        if (flen == 4 && strncmp(filter, "text", 4) == 0) {
            char *t = htmlToText(value);
            if (t)
                textBufEscaped(&out, t, strlen(t));
            free(t);
        } else if (flen == 5 && strncmp(filter, "cloze", 5) == 0) {
            renderCloze(&out, value, strlen(value), c->ord + 1, r->answer);
        } else if (flen == 4 && strncmp(filter, "type", 4) == 0) {
            char field[FIELD_NAME_MAX];
            snprintf(field, sizeof(field), "%.*s", (int)name_len, name);
            renderTyping(r, &out, value, field);
        } else if (flen == 4 && strncmp(filter, "hint", 4) == 0) {
            if (!fieldEmpty(value)) {
                textBufStr(&out, "<div class=\"kc-hint\">");
                textBufStr(&out, value);
                textBufStr(&out, "</div>");
            }
        } else if (flen == 8 && strncmp(filter, "furigana", 8) == 0) {
            renderFurigana(&out, value, 0);
        } else if (flen == 4 && strncmp(filter, "kana", 4) == 0) {
            renderFurigana(&out, value, 1);
        } else if (flen == 5 && strncmp(filter, "kanji", 5) == 0) {
            renderFurigana(&out, value, 2);
        } else {  // tts and the rest: the field as it is.
            textBufStr(&out, value);
        }
        free(value);
        value = textBufTake(&out, NULL);
        if (!value)
            return;
        end = start ? start - 1 : 0;
    }
    textBufStr(b, value);
    free(value);
}

// Whether a section's field ({{#name}}) has something.
static bool sectionShown(Render *r, const char *name, size_t len)
{
    if (r->blank)
        return false;
    int idx = fieldIndex(r->c->nt, name, len);
    if (idx < 0)
        return false;
    char *value = noteField(r->c->flds, idx);
    bool shown = value && !fieldEmpty(value);
    free(value);
    return shown;
}

// The end of the section opened before body: where its "{{/name}}" starts, with nested ones skipped.
static const char *sectionClose(const char *body, const char *name, size_t len, const char **after)
{
    int depth = 1;
    for (const char *p = body; (p = strstr(p, "{{"));) {
        const char *end = strstr(p, "}}");
        if (!end)
            return NULL;
        const char *tag = p + 2;
        while (isspace((unsigned char)*tag))
            tag++;
        if ((*tag == '#' || *tag == '^') && (size_t)(end - tag - 1) >= len && strncmp(tag + 1, name, len) == 0)
            depth++;
        else if (*tag == '/' && strncmp(tag + 1, name, len) == 0) {
            if (--depth == 0) {
                *after = end + 2;
                return p;
            }
        }
        p = end + 2;
    }
    return NULL;
}

static void renderRange(Render *r, TextBuf *b, const char *s, const char *stop, int depth)
{
    while (s < stop) {
        const char *open = strstr(s, "{{");
        if (!open || open >= stop) {
            textBufAdd(b, s, (size_t)(stop - s));
            return;
        }
        textBufAdd(b, s, (size_t)(open - s));
        const char *close = strstr(open + 2, "}}");
        if (!close || close >= stop) {
            textBufAdd(b, open, (size_t)(stop - open));
            return;
        }
        const char *tag = open + 2;
        while (isspace((unsigned char)*tag))
            tag++;
        if ((*tag == '#' || *tag == '^') && depth < SECTION_DEPTH_MAX) {
            bool negated = *tag == '^';
            const char *name = tag + 1;
            size_t len = (size_t)(close - name);
            while (len && isspace((unsigned char)name[len - 1]))
                len--;
            const char *after = NULL;
            const char *end = sectionClose(close + 2, name, len, &after);
            if (!end) {
                s = close + 2;
                continue;
            }
            if (sectionShown(r, name, len) != negated)
                renderRange(r, b, close + 2, end, depth + 1);
            s = after;
            continue;
        }
        if (*tag == '/') {  // A stray close.
            s = close + 2;
            continue;
        }
        renderReplacement(r, b, open + 2, (size_t)(close - open - 2));
        s = close + 2;
    }
}

// Takes [sound:name] out of html into the side's list, and drops <script> blocks and [anki:tts] tags.
static char *takeSounds(const char *html, RenderedSide *side)
{
    TextBuf b;
    textBufInit(&b, HTML_MAX);
    for (const char *s = html; *s;) {
        if (strncmp(s, "[sound:", 7) == 0) {
            const char *end = strchr(s + 7, ']');
            if (end) {
                if (side->sound_count < TEMPLATE_SOUNDS_MAX)
                    snprintf(side->sounds[side->sound_count++], sizeof(side->sounds[0]), "%.*s", (int)(end - s - 7),
                             s + 7);
                s = end + 1;
                continue;
            }
        }
        if (strncasecmp(s, "<script", 7) == 0) {
            const char *end = findNoCase(s, "</script>");
            s = end ? end + 9 : s + strlen(s);
            continue;
        }
        if (strncmp(s, "[anki:tts", 9) == 0) {
            const char *end = strstr(s, "[/anki:tts]");
            if (end) {  // The text stays, without its tags.
                const char *text = strchr(s, ']');
                if (text && text < end)
                    textBufAdd(&b, text + 1, (size_t)(end - text - 1));
                s = end + 11;
                continue;
            }
        }
        textBufAdd(&b, s, 1);
        s++;
    }
    return textBufTake(&b, NULL);
}

static const char *formatOf(const CardContext *c, bool answer)
{
    const NoteTemplate *t = NULL;
    for (int i = 0; i < c->nt->template_count; i++)
        if (c->nt->templates[i].ord == c->ord || c->nt->kind == NOTETYPE_CLOZE) {
            t = &c->nt->templates[i];
            break;
        }
    if (!t && c->nt->template_count)
        t = &c->nt->templates[0];
    return !t ? "" : answer ? t->afmt : t->qfmt;
}

static bool renderSide(const CardContext *c, bool answer, bool blank, const char *front, RenderedSide *out)
{
    memset(out, 0, sizeof(*out));
    Render r = {c, answer, blank, front, out};
    const char *fmt = formatOf(c, answer);
    TextBuf b;
    textBufInit(&b, HTML_MAX);
    renderRange(&r, &b, fmt, fmt + strlen(fmt), 0);
    char *raw = textBufTake(&b, NULL);
    if (!raw)
        return false;
    out->html = takeSounds(raw, out);
    free(raw);
    return out->html != NULL;
}

bool templateQuestion(const CardContext *c, RenderedSide *out)
{
    return renderSide(c, false, false, NULL, out);
}

bool templateAnswer(const CardContext *c, RenderedSide *out)
{
    RenderedSide q;
    if (!renderSide(c, false, false, NULL, &q))
        return false;
    bool ok = renderSide(c, true, false, q.html, out);
    templateFreeSide(&q);
    return ok;
}

void templateFreeSide(RenderedSide *side)
{
    free(side->html);
    side->html = NULL;
}

int templateCardOrds(const Notetype *nt, const char *flds, int *ords, int max)
{
    if (nt->kind == NOTETYPE_CLOZE) {
        int nums[TEMPLATE_CARDS_MAX], n = 0;
        for (int f = 0; f < nt->field_count; f++) {
            char *value = noteField(flds, f);
            int found[TEMPLATE_CARDS_MAX];
            int k = value ? templateClozeNumbers(value, found, TEMPLATE_CARDS_MAX) : 0;
            for (int i = 0; i < k; i++) {
                bool seen = false;
                for (int j = 0; j < n; j++)
                    seen = seen || nums[j] == found[i];
                if (!seen && n < TEMPLATE_CARDS_MAX)
                    nums[n++] = found[i];
            }
            free(value);
        }
        int count = 0;
        for (int i = 0; i < n && count < max; i++)
            ords[count++] = nums[i] - 1;
        for (int i = 1; i < count; i++)  // In order.
            for (int j = i; j > 0 && ords[j - 1] > ords[j]; j--) {
                int t = ords[j];
                ords[j] = ords[j - 1];
                ords[j - 1] = t;
            }
        return count;
    }
    int count = 0;
    for (int i = 0; i < nt->template_count && count < max; i++) {
        CardContext c = {nt, flds, "", "", nt->templates[i].ord, NULL};
        RenderedSide full, blank;
        if (!renderSide(&c, false, false, NULL, &full))
            continue;
        if (!renderSide(&c, false, true, NULL, &blank)) {
            templateFreeSide(&full);
            continue;
        }
        char *a = htmlToText(full.html), *b = htmlToText(blank.html);
        bool shows = a && b && (strcmp(a, b) != 0 || full.sound_count > blank.sound_count ||
                                (strstr(full.html, "<img") && !strstr(blank.html, "<img")));
        free(a);
        free(b);
        templateFreeSide(&full);
        templateFreeSide(&blank);
        if (shows)
            ords[count++] = nt->templates[i].ord;
    }
    return count;
}

// --- Media ---

static void decodeName(const char *in, size_t len, char *out, size_t size)
{
    size_t o = 0;
    for (size_t i = 0; i < len && o + 1 < size; i++) {
        if (in[i] == '%' && i + 2 < len && isxdigit((unsigned char)in[i + 1]) && isxdigit((unsigned char)in[i + 2])) {
            char hex[3] = {in[i + 1], in[i + 2], 0};
            out[o++] = (char)strtol(hex, NULL, 16);
            i += 2;
        } else if (strncmp(in + i, "&amp;", 5) == 0 && i + 5 <= len) {
            out[o++] = '&';
            i += 4;
        } else {
            out[o++] = in[i];
        }
    }
    out[o] = 0;
}

char *templateResolveMedia(const char *html, MediaLookup lookup, void *user)
{
    TextBuf b;
    textBufInit(&b, HTML_MAX);
    const char *s = html;
    for (;;) {
        const char *src = findNoCase(s, "src=");
        if (!src) {
            textBufStr(&b, s);
            break;
        }
        const char *v = src + 4;
        char quote = (*v == '"' || *v == '\'') ? *v : 0;
        const char *start = quote ? v + 1 : v;
        const char *end = start;
        while (*end && (quote ? *end != quote : (!isspace((unsigned char)*end) && *end != '>')))
            end++;
        textBufAdd(&b, s, (size_t)(start - s));
        char name[512], path[1024];
        size_t len = (size_t)(end - start);
        snprintf(name, sizeof(name), "%.*s", (int)(len < sizeof(name) ? len : sizeof(name) - 1), start);
        bool found = !strstr(name, "://") && lookup(user, name, path, sizeof(path));
        if (!found && !strstr(name, "://")) {
            char decoded[512];
            decodeName(start, len, decoded, sizeof(decoded));
            found = lookup(user, decoded, path, sizeof(path));
        }
        if (found)
            textBufStr(&b, path);
        else
            textBufAdd(&b, start, len);
        s = end;
    }
    return textBufTake(&b, NULL);
}

char *templateResolveCssUrls(const char *css, MediaLookup lookup, void *user)
{
    TextBuf b;
    textBufInit(&b, HTML_MAX);
    const char *s = css ? css : "";
    for (;;) {
        const char *url = findNoCase(s, "url(");
        if (!url) {
            textBufStr(&b, s);
            break;
        }
        const char *v = url + 4;
        while (*v == ' ')
            v++;
        char quote = (*v == '"' || *v == '\'') ? *v : 0;
        const char *start = quote ? v + 1 : v;
        const char *end = start;
        while (*end && (quote ? *end != quote : *end != ')'))
            end++;
        textBufAdd(&b, s, (size_t)(start - s));
        char name[512], path[1024];
        size_t len = (size_t)(end - start);
        snprintf(name, sizeof(name), "%.*s", (int)(len < sizeof(name) ? len : sizeof(name) - 1), start);
        if (!strstr(name, "://") && strncmp(name, "data:", 5) != 0 && lookup(user, name, path, sizeof(path)))
            textBufStr(&b, path);
        else
            textBufAdd(&b, start, len);
        s = end;
    }
    return textBufTake(&b, NULL);
}

#define IMPORT_MAX_BYTES (2u * 1024u * 1024u)

char *templateInlineImports(const char *css, MediaLookup lookup, void *user, const char *media_dir)
{
    TextBuf b;
    textBufInit(&b, HTML_MAX);
    const char *s = css ? css : "";
    for (;;) {
        const char *at = findNoCase(s, "@import");
        if (!at) {
            textBufStr(&b, s);
            break;
        }
        textBufAdd(&b, s, (size_t)(at - s));
        const char *end = strchr(at, ';');
        if (!end) {
            textBufStr(&b, at);
            break;
        }
        // The file's name: in url("..."), or in quotes.
        const char *q = at + 7;
        while (q < end && *q != '"' && *q != '\'' && strncasecmp(q, "url(", 4) != 0)
            q++;
        if (q < end && !strncasecmp(q, "url(", 4))
            q += 4;
        while (q < end && (*q == ' ' || *q == '"' || *q == '\''))
            q++;
        const char *name_end = q;
        while (name_end < end && *name_end != '"' && *name_end != '\'' && *name_end != ')')
            name_end++;
        char name[256], path[1024];
        snprintf(name, sizeof(name), "%.*s", (int)(name_end - q), q);
        bool inlined = false;
        if (name[0] && !strstr(name, "://") && lookup(user, name, path, sizeof(path))) {
            char full[1600];
            snprintf(full, sizeof(full), "%s/%s", media_dir, path);
            FILE *f = fopen(full, "rb");
            if (f) {
                // Read by its size: on the console a read past a file's end fails instead of stopping.
                fseek(f, 0, SEEK_END);
                long size = ftell(f);
                fseek(f, 0, SEEK_SET);
                size_t want = size > 0 && size <= (long)IMPORT_MAX_BYTES ? (size_t)size : 0;
                char *text = malloc(want + 1);
                size_t n = text && want ? fread(text, 1, want, f) : 0;
                fclose(f);
                if (text) {
                    text[n] = 0;
                    // Its own urls are names in the media folder too.
                    char *resolved = templateResolveCssUrls(text, lookup, user);
                    textBufStr(&b, "\n");
                    textBufStr(&b, resolved ? resolved : text);
                    textBufStr(&b, "\n");
                    free(resolved);
                    free(text);
                    inlined = true;
                }
            }
        }
        if (!inlined)
            textBufAdd(&b, at, (size_t)(end - at + 1));
        s = end + 1;
    }
    return textBufTake(&b, NULL);
}
