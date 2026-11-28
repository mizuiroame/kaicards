// SPDX-License-Identifier: AGPL-3.0-or-later
// Adding a note (Anki's Add window) and editing one: its note type and deck,
// each field typed with the console's keyboard, its tags.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "buttons.h"
#include "keyboard_system.h"
#include "lang.h"
#include "ui_hit.h"

#define FIELD_TEXT_MAX 4000

static int rowCount(const App *app)
{
    return 2 + app->editor_type.field_count + 1;  // Note type, deck, the fields, tags.
}

static void freeFields(App *app)
{
    for (int i = 0; i < EDIT_FIELDS_MAX; i++) {
        free(app->editor_fields[i]);
        app->editor_fields[i] = NULL;
    }
}

// Loads a note type into the editor; fields already typed stay in their places.
static bool useNotetype(App *app, int64_t id)
{
    Notetype nt;
    if (!colNotetypeGet(&app->col, id, &nt))
        return false;
    if (nt.field_count > EDIT_FIELDS_MAX) {
        notetypeFree(&nt);
        appNotice(app, NOTICE_ERROR, T("This note type has too many fields to edit here."));
        return false;
    }
    if (app->editor_type_loaded)
        notetypeFree(&app->editor_type);
    app->editor_type = nt;
    app->editor_type_loaded = true;
    for (int i = 0; i < EDIT_FIELDS_MAX; i++)
        if (!app->editor_fields[i])
            app->editor_fields[i] = strdup("");
    return true;
}

void appOpenEditor(App *app, int64_t nid)
{
    freeFields(app);
    app->editor_tags[0] = 0;
    app->editor_cursor = 2;
    app->editor_scroll = 0;
    app->editor_changed = false;
    app->editor_back = app->view;
    app->editor_new = nid == 0;
    memset(&app->editor_note, 0, sizeof(app->editor_note));
    if (nid) {
        if (!colNoteGet(&app->col, nid, &app->editor_note)) {
            appNotice(app, NOTICE_ERROR, T("This note is missing."));
            return;
        }
        for (int i = 0; i < EDIT_FIELDS_MAX; i++)
            app->editor_fields[i] = noteField(app->editor_note.flds, i);
        const char *tags = app->editor_note.tags;
        while (*tags == ' ')
            tags++;
        snprintf(app->editor_tags, sizeof(app->editor_tags), "%s", tags);
        size_t n = strlen(app->editor_tags);
        while (n && app->editor_tags[n - 1] == ' ')
            app->editor_tags[--n] = 0;
        if (!useNotetype(app, app->editor_note.mid)) {
            noteFree(&app->editor_note);
            appNotice(app, NOTICE_ERROR, T("This note's type is missing."));
            return;
        }
    } else {
        int64_t type = colMetaInt(&app->col, "last_notetype", 1);
        if (!useNotetype(app, type) && !useNotetype(app, 1)) {
            int64_t *ids = NULL;
            int n = colNotetypeIds(&app->col, &ids);
            bool ok = n && useNotetype(app, ids[0]);
            free(ids);
            if (!ok) {
                appNotice(app, NOTICE_ERROR, T("There's no note type to add with."));
                return;
            }
        }
        app->editor_deck = app->current_deck;
    }
    app->view = VIEW_EDITOR;
    app->panel = PANEL_NONE;
}

void appCloseEditor(App *app)
{
    freeFields(app);
    if (app->editor_type_loaded)
        notetypeFree(&app->editor_type);
    app->editor_type_loaded = false;
    noteFree(&app->editor_note);
    app->view = app->editor_back == VIEW_EDITOR ? VIEW_HOME : app->editor_back;
    if (app->view == VIEW_REVIEW || app->view == VIEW_PREVIEW)
        appRenderCard(app);  // The card as edited.
    appRefreshDecks(app);
}

// The fields joined with 0x1f (malloc'd).
static char *joinedFields(const App *app)
{
    size_t len = 1;
    for (int i = 0; i < app->editor_type.field_count; i++)
        len += strlen(app->editor_fields[i] ? app->editor_fields[i] : "") + 1;
    char *out = malloc(len);
    if (!out)
        return NULL;
    out[0] = 0;
    for (int i = 0; i < app->editor_type.field_count; i++) {
        if (i)
            strcat(out, "\x1f");
        strcat(out, app->editor_fields[i] ? app->editor_fields[i] : "");
    }
    return out;
}

static char *spacedTags(const App *app)
{
    size_t len = strlen(app->editor_tags) + 3;
    char *out = malloc(len);
    if (out)
        snprintf(out, len, app->editor_tags[0] ? " %s " : "", app->editor_tags);
    return out;
}

bool appEditorSave(App *app)
{
    char *flds = joinedFields(app), *tags = spacedTags(app);
    bool ok = false;
    if (flds && tags) {
        if (app->editor_new) {
            Note n = {0};
            n.flds = flds;
            n.tags = tags;
            int cards = colNoteAdd(&app->col, &n, &app->editor_type, app->editor_deck);
            ok = cards > 0;
            if (ok) {
                char msg[96];
                snprintf(msg, sizeof(msg), cards == 1 ? T("Added (1 card).") : T("Added (%d cards)."), cards);
                appNotice(app, NOTICE_DONE, msg);
                colSetMetaInt(&app->col, "last_notetype", app->editor_type.id);
                for (int i = 0; i < EDIT_FIELDS_MAX; i++) {  // Ready for the next one; the tags stay.
                    free(app->editor_fields[i]);
                    app->editor_fields[i] = strdup("");
                }
                app->editor_cursor = 2;
                app->editor_changed = false;
            } else {
                appNotice(app, NOTICE_ERROR,
                          app->editor_type.kind == NOTETYPE_CLOZE
                              ? T("This note makes no cards: mark text with {{c1::...}} first.")
                              : T("This note makes no cards: its first field is empty."));
            }
        } else {
            free(app->editor_note.flds);
            free(app->editor_note.tags);
            app->editor_note.flds = flds;
            app->editor_note.tags = tags;
            app->editor_note.mod = 0;
            flds = tags = NULL;  // The note has them now.
            ok = colNoteSave(&app->col, &app->editor_note, &app->editor_type);
            int added = ok ? colNoteAddMissingCards(&app->col, &app->editor_note, &app->editor_type, 0) : 0;
            char msg[96];
            snprintf(msg, sizeof(msg), added == 1 ? T("Saved, with 1 new card.") : T("Saved, with %d new cards."), added);
            appNotice(app, ok ? NOTICE_DONE : NOTICE_ERROR, !ok ? T("The note couldn't be saved.") : added ? msg : T("Saved."));
            if (ok)
                appCloseEditor(app);
        }
    }
    free(flds);
    free(tags);
    return ok;
}

static void editRow(App *app, int row)
{
    int fields = app->editor_type.field_count;
    if (row == 0) {
        if (app->editor_new)
            appPickOpen(app, PICK_NOTETYPE);
        return;
    }
    if (row == 1) {
        if (app->editor_new)
            appPickOpen(app, PICK_DECK);
        return;
    }
    char *buffer = malloc(FIELD_TEXT_MAX);
    if (!buffer)
        return;
    if (row < 2 + fields) {
        int f = row - 2;
        if (systemKeyboardInput(app->editor_type.fields[f], app->editor_fields[f], buffer, FIELD_TEXT_MAX,
                                FIELD_TEXT_MAX - 1) == SYSTEM_KEYBOARD_OK) {
            free(app->editor_fields[f]);
            app->editor_fields[f] = strdup(buffer);
            app->editor_changed = true;
        }
    } else if (systemKeyboardInput(T("Tags, separated by spaces"), app->editor_tags, buffer, sizeof(app->editor_tags),
                                   sizeof(app->editor_tags) - 1) == SYSTEM_KEYBOARD_OK) {
        snprintf(app->editor_tags, sizeof(app->editor_tags), "%s", buffer);
        app->editor_changed = true;
    }
    free(buffer);
}

void appEditorButtons(App *app, uint64_t pressed)
{
    int n = rowCount(app);
    if (pressed & BUTTONS_UP)
        app->editor_cursor = app->editor_cursor > 0 ? app->editor_cursor - 1 : n - 1;
    else if (pressed & BUTTONS_DOWN)
        app->editor_cursor = app->editor_cursor + 1 < n ? app->editor_cursor + 1 : 0;
    else if (pressed & HidNpadButton_A)
        editRow(app, app->editor_cursor);
    else if (pressed & HidNpadButton_X)
        appEditorSave(app);
    else if (pressed & HidNpadButton_B) {
        if (app->editor_changed) {
            snprintf(app->confirm_text, sizeof(app->confirm_text), "%s", T("Leave without saving what you typed?"));
            app->confirm = CONFIRM_DISCARD_NOTE;
            app->confirm_cursor = 1;
            app->panel = PANEL_CONFIRM;
        } else {
            appCloseEditor(app);
        }
    }
}

void appEditorTap(App *app, int kind, int arg)
{
    if (kind == HIT_EDIT_SAVE) {
        appEditorSave(app);
        return;
    }
    app->editor_cursor = arg;
    editRow(app, arg);
}

// The note type chosen in the list: the editor uses it.
void appEditorSetNotetype(App *app, int64_t id)
{
    if (useNotetype(app, id))
        app->editor_cursor = 2;
}
