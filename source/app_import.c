// SPDX-License-Identifier: AGPL-3.0-or-later
// Importing decks: the .apkg and .colpkg files in the import folder
// (sdmc:/kaicards), one imported on a thread of its own while a panel shows
// how far it is. Files imported before are marked (imported.txt keeps their
// names and sizes).
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "app.h"
#include "buttons.h"
#include "lang.h"

#define IMPORT_STACK (1024 * 1024)

static pthread_t g_thread;
static char g_path[APP_FOLDER_MAX + IMPORT_NAME_MAX + 2];

static bool isDeckFile(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && (!strcasecmp(dot, ".apkg") || !strcasecmp(dot, ".colpkg")) && name[0] != '.';
}

static void importedPath(const App *app, char *out, size_t size)
{
    snprintf(out, size, "%s/imported.txt", app->folder);
}

static bool wasImported(const App *app, const char *name, long long size)
{
    char path[APP_FOLDER_MAX + 32], line[IMPORT_NAME_MAX + 32], want[IMPORT_NAME_MAX + 32];
    importedPath(app, path, sizeof(path));
    snprintf(want, sizeof(want), "%lld %s\n", size, name);
    FILE *f = fopen(path, "r");
    bool found = false;
    while (f && !found && fgets(line, sizeof(line), f))
        found = !strcmp(line, want);
    if (f)
        fclose(f);
    return found;
}

static void markImported(const App *app, const char *name, long long size)
{
    if (wasImported(app, name, size))
        return;
    char path[APP_FOLDER_MAX + 32];
    importedPath(app, path, sizeof(path));
    FILE *f = fopen(path, "a");
    if (f) {
        fprintf(f, "%lld %s\n", size, name);
        fclose(f);
    }
}

static int compareFiles(const void *a, const void *b)
{
    return strcasecmp(((const ImportFile *)a)->name, ((const ImportFile *)b)->name);
}

void appOpenImport(App *app)
{
    app->import_count = 0;
    DIR *dir = opendir(app->import_folder);
    struct dirent *e;
    while (dir && (e = readdir(dir)) && app->import_count < IMPORT_FILES_MAX) {
        if (!isDeckFile(e->d_name) || strlen(e->d_name) >= IMPORT_NAME_MAX)
            continue;
        ImportFile *f = &app->import_files[app->import_count];
        snprintf(f->name, sizeof(f->name), "%s", e->d_name);
        char path[APP_FOLDER_MAX + IMPORT_NAME_MAX + 2];
        snprintf(path, sizeof(path), "%s/%s", app->import_folder, e->d_name);
        struct stat st;
        f->size = stat(path, &st) == 0 ? (long long)st.st_size : 0;
        f->imported = wasImported(app, f->name, f->size);
        app->import_count++;
    }
    if (dir)
        closedir(dir);
    qsort(app->import_files, (size_t)app->import_count, sizeof(ImportFile), compareFiles);
    app->import_cursor = 0;
    for (int i = 0; i < app->import_count; i++)  // The first not imported yet.
        if (!app->import_files[i].imported) {
            app->import_cursor = i;
            break;
        }
    app->panel = PANEL_IMPORT;
}

static volatile bool g_cancel;  // KaiCards is closing: the import stops (its transaction rolled back).

static bool progress(void *user, float fraction)
{
    App *app = user;
    app->import_progress = fraction;
    return !g_cancel;
}

void appImportStop(App *app)
{
    if (!app->import_running)
        return;
    g_cancel = true;
    pthread_join(g_thread, NULL);
    app->import_running = false;
    g_cancel = false;
}

static void *importMain(void *arg)
{
    App *app = arg;
    app->import_ok = importPackage(&app->col, g_path, progress, app, &app->import_result);
    app->import_done = true;
    return NULL;
}

void appStartImport(App *app, int index)
{
    if (index < 0 || index >= app->import_count || app->import_running)
        return;
    if (!app->col_open) {  // Said, not silent: the collection couldn't be opened at start.
        appNotice(app, NOTICE_ERROR, T("The collection couldn't be opened. Is the SD card full or locked?"));
        return;
    }
    appStopStudy(app);
    snprintf(app->import_name, sizeof(app->import_name), "%s", app->import_files[index].name);
    snprintf(g_path, sizeof(g_path), "%s/%s", app->import_folder, app->import_name);
    app->import_progress = 0;
    app->import_done = false;
    app->import_running = true;
    app->panel = PANEL_IMPORTING;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, IMPORT_STACK);
    if (pthread_create(&g_thread, &attr, importMain, app) != 0) {
        app->import_running = false;
        app->panel = PANEL_IMPORT;
        appNotice(app, NOTICE_ERROR, T("The import couldn't start."));
    }
    pthread_attr_destroy(&attr);
}

void appImportUpdate(App *app)
{
    if (!app->import_running || !app->import_done)
        return;
    pthread_join(g_thread, NULL);
    app->import_running = false;
    app->panel = PANEL_NONE;
    ImportResult *r = &app->import_result;
    char msg[NOTICE_TEXT_MAX];
    if (app->import_ok) {
        for (int i = 0; i < app->import_count; i++)
            if (!strcmp(app->import_files[i].name, app->import_name))
                markImported(app, app->import_name, app->import_files[i].size);
        snprintf(app->prefs.last_import, sizeof(app->prefs.last_import), "%s", app->import_name);
        if (r->notes_added == 0 && r->notes_kept > 0)
            snprintf(msg, sizeof(msg), T("Nothing new: its %d notes were here already."), r->notes_kept);
        else
            snprintf(msg, sizeof(msg), T("Imported %d notes (%d cards) and %d pictures and sounds."), r->notes_added,
                     r->cards_added, r->media_added);
        appNotice(app, NOTICE_DONE, msg);
        app->view = VIEW_HOME;
        app->tab = TAB_DECKS;
        appRefreshDecks(app);
        if (r->first_deck[0])  // Its deck chosen in the list.
            for (int i = 0; i < app->line_count; i++)
                if (!strcmp(app->decks[app->lines[i].deck].name, r->first_deck))
                    app->deck_cursor = i;
    } else {
        snprintf(msg, sizeof(msg), "%s %s", T("The deck couldn't be imported:"), T(r->error));
        appNotice(app, NOTICE_ERROR, msg);
        appRefreshDecks(app);
    }
}

void appImportButtons(App *app, uint64_t pressed)
{
    if (pressed & BUTTONS_UP)
        app->import_cursor = app->import_cursor > 0 ? app->import_cursor - 1 : app->import_count - 1;
    else if (pressed & BUTTONS_DOWN)
        app->import_cursor = app->import_cursor + 1 < app->import_count ? app->import_cursor + 1 : 0;
    else if (pressed & HidNpadButton_A)
        appStartImport(app, app->import_cursor);
    else if (pressed & HidNpadButton_Y)
        appOpenImport(app);  // Looks again.
    else if (pressed & HidNpadButton_B)
        app->panel = PANEL_NONE;
}
