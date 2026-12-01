// KaiCards' collection: one SQLite file (collection.kaicards) and a media
// folder in KaiCards' own folder. The tables keep Anki's columns and meanings
// for notes, cards and the review log, so a deck's history comes in whole.
// Media files are stored under plain ASCII names (the Switch 2 hides files
// with other characters), with a table from each deck's name to its file.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cardtypes.h"

#define COL_PATH_MAX 512
#define DECK_NAME_MAX 256
#define NOTETYPE_NAME_MAX 128
#define FIELD_NAME_MAX 96
#define TEMPLATE_NAME_MAX 96
#define GUID_MAX 128  // Anki's have 10; other programs make longer ones, which must sync whole.
#define DEFAULT_DECK_ID 1
#define DEFAULT_PRESET_ID 1

typedef struct sqlite3 sqlite3;
typedef struct sqlite3_stmt sqlite3_stmt;

typedef struct {
    sqlite3 *db;
    char folder[COL_PATH_MAX];
    char media[COL_PATH_MAX];  // <folder>/media
    int rollover;              // The hour a study day starts (daytime.h).
} Collection;

typedef struct {
    int64_t id;
    char name[DECK_NAME_MAX];  // "Japanese::Kanji": "::" between levels, as Anki shows it.
    int64_t preset;
    bool collapsed;
} Deck;

typedef enum { NOTETYPE_NORMAL = 0, NOTETYPE_CLOZE = 1 } NotetypeKind;

typedef struct {
    int ord;
    char name[TEMPLATE_NAME_MAX];
    char *qfmt, *afmt;
} NoteTemplate;

typedef struct {
    int64_t id;
    char name[NOTETYPE_NAME_MAX];
    int kind;
    char *css;
    int sort_idx;
    int field_count;
    char (*fields)[FIELD_NAME_MAX];
    int template_count;
    NoteTemplate *templates;
} Notetype;

typedef struct {
    int64_t id;
    char guid[GUID_MAX];
    int64_t mid, mod;
    char *tags;  // " tag1 tag2 ", as Anki keeps them.
    char *flds;  // Fields separated by 0x1f.
} Note;

bool colOpen(Collection *col, const char *folder);
void colClose(Collection *col);
bool colExec(Collection *col, const char *sql);  // BEGIN, COMMIT, ROLLBACK...
const char *colError(const Collection *col);
// A statement on the collection (sqlite3_finalize it), NULL if it can't be made.
sqlite3_stmt *colPrepare(Collection *col, const char *sql);

// A key's number in the collection's own settings.
int64_t colMetaInt(Collection *col, const char *key, int64_t fallback);
bool colSetMetaInt(Collection *col, const char *key, int64_t value);

// --- Decks ---
// Every deck, sorted as a tree (a deck's subdecks right after it). Returns how many; *out is malloc'd.
int colDecks(Collection *col, Deck **out);
bool colDeckGet(Collection *col, int64_t id, Deck *out);
// The deck of that name ("A::B"), made with any missing parents. 0 on failure.
int64_t colDeckEnsure(Collection *col, const char *name);
bool colDeckSetCollapsed(Collection *col, int64_t id, bool collapsed);
bool colDeckSetPreset(Collection *col, int64_t id, int64_t preset);
// Renames a deck and its subdecks. False if the name is taken or empty.
bool colDeckRename(Collection *col, int64_t id, const char *name);
// Deletes a deck, its subdecks, their cards, and the notes left without cards.
bool colDeckDelete(Collection *col, int64_t id);
// The ids of a deck and all its subdecks into out (up to max); how many.
int colDeckTree(Collection *col, int64_t id, int64_t *out, int max);
// Splits "A::B::C" into its parts' starts; how many levels. Pure.
int deckLevels(const char *name);
// The last part of a deck's name ("C" of "A::B::C").
const char *deckLeaf(const char *name);
// a's place before b in the deck tree (strcmp-like, by level, without case).
int deckCompare(const char *a, const char *b);

// --- Options presets ---
bool colPresetGet(Collection *col, int64_t id, Preset *out);
bool colPresetSave(Collection *col, const Preset *p);  // Adds it if its id is new.
int colPresets(Collection *col, Preset **out);
int64_t colPresetAdd(Collection *col, const char *name);  // A preset with the defaults; its id, 0 on failure.

// --- Note types ---
bool colNotetypeGet(Collection *col, int64_t id, Notetype *out);
bool colNotetypeSave(Collection *col, const Notetype *nt);  // Replaces one of the same id.
void notetypeFree(Notetype *nt);
// The ids of every note type, by name. Returns how many; *out is malloc'd.
int colNotetypeIds(Collection *col, int64_t **out);
// A Basic and a Cloze note type, if the collection has no note type yet.
bool colAddStockNotetypes(Collection *col);

// --- Notes ---
bool colNoteGet(Collection *col, int64_t id, Note *out);
void noteFree(Note *n);
// Saves a note (fields, tags) as it is, and its sort field.
bool colNoteSave(Collection *col, const Note *n, const Notetype *nt);
// Adds a new note (an id and a guid are given to it) and its cards in deck did. How many cards (0: none would show).
int colNoteAdd(Collection *col, Note *n, const Notetype *nt, int64_t did);
// The cards an edited note makes now that it has none of yet (a new cloze number, a field
// filled): added, in did (0: the deck of its other cards). How many.
int colNoteAddMissingCards(Collection *col, const Note *n, const Notetype *nt, int64_t did);
// Adds the tag to the note if it isn't there.
bool colNoteAddTag(Collection *col, int64_t nid, const char *tag);
bool colNoteHasGuid(Collection *col, const char *guid, int64_t *nid);

// --- Cards ---
bool colCardGet(Collection *col, int64_t id, Card *out);
bool colCardSave(Collection *col, const Card *c);  // Inserts it if its id is new.
bool colCardDelete(Collection *col, int64_t id);
// A new id after the largest of the table (ids are milliseconds since 1970, as Anki's).
int64_t colNewId(Collection *col, const char *table);
// The next position for a new card.
int64_t colNextNewPosition(Collection *col);

// --- The review log ---
// Adds a review (id: its time in milliseconds). Returns its id, 0 on failure.
int64_t colRevlogAdd(Collection *col, int64_t cid, int ease, int ivl, int last_ivl, int factor, int ms, int type);
bool colRevlogDelete(Collection *col, int64_t id);

// --- Media ---
// The file a deck's media name is stored in (a path), or false if it has none.
bool colMediaPath(Collection *col, const char *name, char *out, size_t size);
// Where to write a media file for name: its ASCII file name (in the media folder), recorded.
bool colMediaAdd(Collection *col, const char *name, char *file, size_t size);
