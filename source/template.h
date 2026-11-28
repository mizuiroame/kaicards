// Card templates, as Anki renders them: {{Field}}, {{#Field}}...{{/Field}}
// and {{^Field}}...{{/Field}}, {{FrontSide}}, {{Tags}}, {{Deck}}, {{Subdeck}},
// {{Card}}, {{Type}}, and the filters text:, cloze:, hint:, type:, furigana:,
// kana: and kanji:. The HTML that comes out is drawn by cardview.h. Sound
// tags ([sound:x.mp3]) are taken out and listed for the audio player. Pure
// logic, tested on the PC.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "collection.h"

#define TEMPLATE_CARDS_MAX 64   // Cards a note can make (templates, or cloze numbers).
#define TEMPLATE_SOUNDS_MAX 16

typedef struct {
    const Notetype *nt;
    const char *flds;   // The note's fields, separated by 0x1f.
    const char *tags;   // " a b ".
    const char *deck;   // "A::B".
    int ord;            // The card's template (or cloze number - 1).
    const char *typed;  // What was typed for {{type:Field}}, on the answer; NULL none.
} CardContext;

typedef struct {
    char *html;         // malloc'd.
    char sounds[TEMPLATE_SOUNDS_MAX][256];  // Media names, in the order they come.
    int sound_count;
    bool wants_typing;  // The question has {{type:Field}}.
    char type_field[FIELD_NAME_MAX];
} RenderedSide;

// The question, and the answer (which has the question as {{FrontSide}}).
bool templateQuestion(const CardContext *c, RenderedSide *out);
bool templateAnswer(const CardContext *c, RenderedSide *out);
void templateFreeSide(RenderedSide *side);

// The card numbers (template ords) a note's fields make. How many.
int templateCardOrds(const Notetype *nt, const char *flds, int *ords, int max);
// The cloze numbers used in text ({{c1::...}}, {{c2::...}}), sorted, each once; how many.
int templateClozeNumbers(const char *text, int *out, int max);

// A field's text (index from 0), malloc'd; "" past the last.
char *noteField(const char *flds, int index);
// The same with its HTML tags taken out and entities read: for lists and sorting.
char *noteFieldText(const char *flds, int index);
// Text without HTML tags, with &nbsp; &amp; &lt; &gt; &quot; read, and spaces squeezed. malloc'd.
char *htmlToText(const char *html);
// Changes every media file name in the HTML's src="..." to the path given by lookup.
// Returns the new HTML (malloc'd).
typedef bool (*MediaLookup)(void *user, const char *name, char *path, size_t size);
char *templateResolveMedia(const char *html, MediaLookup lookup, void *user);
// The same for a note type's CSS: url("_font.woff2") to the file's path (a deck's own fonts).
char *templateResolveCssUrls(const char *css, MediaLookup lookup, void *user);
// The CSS files a note type's CSS @imports from the deck's media, put in its place (MuPDF reads no
// @import). lookup gives a name's path inside media_dir. malloc'd.
char *templateInlineImports(const char *css, MediaLookup lookup, void *user, const char *media_dir);
