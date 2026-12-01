// SPDX-License-Identifier: AGPL-3.0-or-later
// Syncing with an Anki sync server: Settings > Sync, and the sync itself, on a
// thread of its own while a panel shows how far it is (the collection is the
// sync's until it's done). When one side must be kept whole, a panel asks which.
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "buttons.h"
#include "gfx.h"
#include "keyboard_system.h"
#include "lang.h"
#include "net.h"
#include "syncaddr.h"
#include "syncmedia.h"
#include "syncstore.h"
#include "util.h"

#define SYNC_STACK (1024 * 1024)
#define PASSWORD_MAX 256

// What the thread works with; the main thread leaves it alone while one runs.
typedef struct {
    SyncPrefs server;             // A copy: the settings aren't the thread's.
    char password[PASSWORD_MAX];  // "" unless signing in; wiped once used.
    SyncMode mode;
    bool signing_in;
    bool signed_in;               // It got a new token (in server.key).
    SyncResult result;
} Job;

static Job g_job;
static pthread_t g_thread;
static volatile bool g_done;

static void syncPath(const App *app, char *out, size_t size)
{
    snprintf(out, size, "%s/sync.txt", app->folder);
}

void appSyncLoad(App *app)
{
    char path[APP_FOLDER_MAX + 16];
    syncPath(app, path, sizeof(path));
    syncPrefsDefaults(&app->sync);
    syncPrefsLoad(&app->sync, path);
}

static void save(App *app)
{
    char path[APP_FOLDER_MAX + 16];
    syncPath(app, path, sizeof(path));
    if (!syncPrefsSave(&app->sync, path))
        appNotice(app, NOTICE_ERROR, T("The settings couldn't be written to the card."));
}

// --- The thread ---

static SyncHttp *openServer(Job *job, const char *key, SyncProgress *progress)
{
    SyncHttp *h = syncHttpOpen(job->server.address, key, job->server.check_certificate, &progress->cancel);
    if (!h) {
        memset(&job->result, 0, sizeof(job->result));
        job->result.state = SYNC_FAILED;
        job->result.error = N_("The server's address can't be used.");
    }
    return h;
}

static bool signIn(Job *job, SyncProgress *progress)
{
    SyncHttp *h = openServer(job, "", progress);
    if (!h)
        return false;
    job->signed_in = syncSignIn(h, job->server.user, job->password, job->server.key, sizeof(job->server.key),
                                &job->result) == SYNC_DONE;
    syncHttpClose(h);
    return job->signed_in;
}

static void *syncMain(void *arg)
{
    App *app = arg;
    SyncProgress *progress = &app->sync_progress;
    bool go = !g_job.signing_in || signIn(&g_job, progress);
    utilWipe(g_job.password, sizeof(g_job.password));
    SyncHttp *h = go && !progress->cancel ? openServer(&g_job, g_job.server.key, progress) : NULL;
    if (h) {
        char server[SYNC_ADDRESS_MAX + SYNC_USER_MAX];
        snprintf(server, sizeof(server), "%s %s", g_job.server.address, g_job.server.user);
        syncMediaServer(&app->col, server);
        syncRun(&app->col, h, g_job.mode, progress, &g_job.result);
    } else if (progress->cancel) {
        g_job.result.state = SYNC_CANCELLED;
    }
    syncHttpClose(h);
    g_done = true;
    return NULL;
}

// Leaves whatever is using the collection: the sync may change any of it.
static void leaveStudy(App *app)
{
    if (app->view == VIEW_REVIEW)
        appStopStudy(app);
    if (app->view == VIEW_PREVIEW) {
        gfxImageChanged(app->image.pixels);
        cardImageFree(&app->image);
    }
    app->view = VIEW_HOME;
    app->has_card = false;
}

static bool canStart(App *app)
{
    if (app->sync_running || app->import_running)
        return false;
    if (!app->col_open) {
        appNotice(app, NOTICE_ERROR, T("The collection couldn't be opened. Is the SD card full or locked?"));
        return false;
    }
    if (app->view == VIEW_EDITOR) {
        appNotice(app, NOTICE_INFO, T("Save or close the note first."));
        return false;
    }
    return true;
}

// user and password: to sign in first, else NULL.
static void start(App *app, SyncMode mode, const char *user, const char *password)
{
    if (!canStart(app))
        return;
    if (!netInit()) {
        appNotice(app, NOTICE_ERROR, T("The network can't be used."));
        return;
    }
    leaveStudy(app);
    memset(&g_job, 0, sizeof(g_job));
    g_job.server = app->sync;
    g_job.mode = mode;
    if (user) {  // The settings keep the account there was until the server takes this one.
        snprintf(g_job.server.user, sizeof(g_job.server.user), "%s", user);
        snprintf(g_job.password, sizeof(g_job.password), "%s", password);
        g_job.signing_in = true;
    }
    memset(&app->sync_progress, 0, sizeof(app->sync_progress));
    g_done = false;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, SYNC_STACK);
    app->sync_running = pthread_create(&g_thread, &attr, syncMain, app) == 0;
    pthread_attr_destroy(&attr);
    if (app->sync_running) {
        app->panel = PANEL_SYNCING;
        return;
    }
    utilWipe(g_job.password, sizeof(g_job.password));
    netExit();
    appNotice(app, NOTICE_ERROR, T("The sync couldn't start."));
}

// Waits for the thread, and keeps the token it got.
static void join(App *app)
{
    pthread_join(g_thread, NULL);
    app->sync_running = false;
    netExit();
    if (g_job.signed_in) {
        snprintf(app->sync.user, sizeof(app->sync.user), "%s", g_job.server.user);
        snprintf(app->sync.key, sizeof(app->sync.key), "%s", g_job.server.key);
    }
    utilWipe(g_job.server.key, sizeof(g_job.server.key));
}

void appSyncStop(App *app)
{
    if (!app->sync_running)
        return;
    app->sync_progress.cancel = true;
    join(app);
    if (g_job.signed_in)
        save(app);
}

// --- What came of it ---

static void sayDone(App *app, const SyncResult *r)
{
    char msg[NOTICE_TEXT_MAX];
    if (r->state == SYNC_NOTHING)
        snprintf(msg, sizeof(msg), "%s", T("Already in sync."));
    else if (g_job.mode == SYNC_UPLOAD)
        snprintf(msg, sizeof(msg), "%s", T("The server now has this console's collection."));
    else if (!r->sent && !r->received)
        snprintf(msg, sizeof(msg), "%s", T("Synced."));
    else
        snprintf(msg, sizeof(msg), T("Synced: %d sent, %d received."), r->sent, r->received);
    appNotice(app, NOTICE_DONE, msg);
    if (r->media_error) {
        snprintf(msg, sizeof(msg), "%s %s", T("The pictures and sounds didn't sync:"), T(r->media_error));
        appNotice(app, NOTICE_ERROR, msg);
    }
}

static void sayFailed(App *app, const SyncResult *r)
{
    char msg[NOTICE_TEXT_MAX];
    const char *error = r->error ? T(r->error) : T("The sync failed.");
    if (r->detail[0])
        snprintf(msg, sizeof(msg), "%s (%s)", error, r->detail);
    else
        snprintf(msg, sizeof(msg), "%s", error);
    appNotice(app, NOTICE_ERROR, msg);
}

static void ask(App *app, const SyncResult *r)
{
    app->sync_choice_count = 0;
    if (r->may_download)
        app->sync_choices[app->sync_choice_count++] = SYNC_CHOICE_DOWNLOAD;
    if (r->may_upload)
        app->sync_choices[app->sync_choice_count++] = SYNC_CHOICE_UPLOAD;
    app->sync_choices[app->sync_choice_count++] = SYNC_CHOICE_CANCEL;
    app->sync_choice = app->sync_choice_count - 1;
    app->sync_why = !r->may_download ? N_("The server has no collection yet.")
                    : !r->may_upload ? N_("This console's collection is empty.")
                    : r->error       ? r->error
                                     : N_("This console and the server can't be joined.");
    app->sync_cards = (int)syncQueryInt(&app->col, "SELECT count(*) FROM cards", 0, 0);
    app->panel = PANEL_SYNC_CHOOSE;
}

static void finished(App *app)
{
    const SyncResult *r = &g_job.result;
    bool cancelled = app->sync_progress.cancel, synced = r->state == SYNC_DONE || r->state == SYNC_NOTHING;
    if (r->state == SYNC_SIGN_IN && !cancelled && !g_job.signing_in)  // The token isn't good any more.
        syncPrefsSignOut(&app->sync);
    if (synced)
        app->sync.last = (long long)time(NULL);
    save(app);
    app->panel = PANEL_NONE;
    if (r->collection_changed)
        app->current_deck = DEFAULT_DECK_ID;
    if (app->prefs.rollover != app->col.rollover) {  // The server's.
        app->prefs.rollover = app->col.rollover;
        appSaveSettings(app);
    }
    appRefreshDecks(app);
    if (synced)
        sayDone(app, r);
    else if (r->state == SYNC_CHOOSE)
        ask(app, r);
    else if (cancelled)
        appNotice(app, NOTICE_INFO, r->collection_changed ? T("Stopped: the cards synced, not all the pictures and sounds.")
                                                          : T("Sync cancelled: nothing changed here."));
    else
        sayFailed(app, r);
}

void appSyncUpdate(App *app)
{
    if (!app->sync_running || !g_done)
        return;
    join(app);
    finished(app);
}

// --- Asking for one ---

void appSyncNow(App *app)
{
    if (syncPrefsReady(&app->sync)) {
        start(app, SYNC_AUTO, NULL, NULL);
        return;
    }
    app->panel = PANEL_SETTINGS;  // Where the server is chosen.
    app->settings_page = SET_SYNC;
    app->settings_cursor = app->sync.address[0] ? 1 : 0;
}

void appSyncAtStart(App *app)
{
    if (app->col_open && app->sync.at_start && syncPrefsReady(&app->sync))
        start(app, SYNC_AUTO, NULL, NULL);
}

void appSyncCancel(App *app)
{
    app->sync_progress.cancel = true;
}

void appSyncChoose(App *app, int index)
{
    if (index < 0 || index >= app->sync_choice_count)
        return;
    SyncChoice choice = app->sync_choices[index];
    app->panel = PANEL_NONE;
    if (choice != SYNC_CHOICE_CANCEL)
        start(app, choice == SYNC_CHOICE_UPLOAD ? SYNC_UPLOAD : SYNC_DOWNLOAD, NULL, NULL);
}

void appSyncChooseButtons(App *app, uint64_t pressed)
{
    int n = app->sync_choice_count;
    if (pressed & BUTTONS_UP)
        app->sync_choice = app->sync_choice > 0 ? app->sync_choice - 1 : n - 1;
    else if (pressed & BUTTONS_DOWN)
        app->sync_choice = app->sync_choice + 1 < n ? app->sync_choice + 1 : 0;
    else if (pressed & HidNpadButton_A)
        appSyncChoose(app, app->sync_choice);
    else if (pressed & HidNpadButton_B)
        app->panel = PANEL_NONE;
}

// --- Settings > Sync ---

void appSyncLastText(const App *app, char *out, size_t size)
{
    time_t t = (time_t)app->sync.last;
    struct tm local;
    char clock[16];
    if (!app->sync.last || !localtime_r(&t, &local)) {
        snprintf(out, size, "%s", T("Never"));
        return;
    }
    utilFormatClock(clock, sizeof(clock), local.tm_hour, local.tm_min, app->prefs.clock_24h);
    snprintf(out, size, "%04d-%02d-%02d %s", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, clock);
}

static void typeAddress(App *app)
{
    char typed[SYNC_ADDRESS_MAX], address[SYNC_ADDRESS_MAX];
    if (systemKeyboardInput(T("Your Anki sync server, as http://192.168.1.10:8080"), app->sync.address, typed,
                            sizeof(typed), SYNC_ADDRESS_MAX - 1) != SYSTEM_KEYBOARD_OK)
        return;
    if (!typed[strspn(typed, " ")]) {  // Emptied: no server.
        syncPrefsSetAddress(&app->sync, "");
        save(app);
        return;
    }
    SyncAddress read = syncAddressRead(typed, address, sizeof(address));
    if (read == SYNC_ADDRESS_ANKIWEB) {
        appNotice(app, NOTICE_ERROR, T("AnkiWeb only allows Anki's own apps: KaiCards syncs with a server of yours."));
        return;
    }
    if (read != SYNC_ADDRESS_OK) {
        appNotice(app, NOTICE_ERROR, T("That isn't an address: use http:// or https://, the server and its port."));
        return;
    }
    syncPrefsSetAddress(&app->sync, address);
    save(app);
    if (syncAddressIsPlain(address))
        appNotice(app, NOTICE_INFO,
                  T("Without https, your password and cards travel unencrypted: use it only on your own network."));
}

static void typeAccount(App *app)
{
    if (!app->sync.address[0]) {
        appNotice(app, NOTICE_INFO, T("Type the server's address first."));
        return;
    }
    char user[SYNC_USER_MAX], password[PASSWORD_MAX];
    if (systemKeyboardInput(T("The server's user"), app->sync.user, user, sizeof(user), SYNC_USER_MAX - 1) !=
            SYSTEM_KEYBOARD_OK ||
        !user[0] || strpbrk(user, "\r\n"))
        return;
    if (systemKeyboardPassword(T("Its password (it isn't kept)"), password, sizeof(password), PASSWORD_MAX - 1) ==
            SYSTEM_KEYBOARD_OK &&
        password[0])
        start(app, SYNC_AUTO, user, password);
    utilWipe(password, sizeof(password));
}

void appSyncActivate(App *app, int row_id)
{
    switch (row_id) {
    case S_SYNC_ADDRESS:
        typeAddress(app);
        break;
    case S_SYNC_ACCOUNT:
        typeAccount(app);
        break;
    case S_SYNC_CERTIFICATE:
        app->sync.check_certificate = !app->sync.check_certificate;
        save(app);
        break;
    case S_SYNC_START:
        app->sync.at_start = !app->sync.at_start;
        save(app);
        break;
    case S_SYNC_NOW:
        if (syncPrefsReady(&app->sync))
            start(app, SYNC_AUTO, NULL, NULL);
        else
            appNotice(app, NOTICE_INFO, T("Type the server's address and sign in first."));
        break;
    case S_SYNC_SIGN_OUT:
        syncPrefsSignOut(&app->sync);
        save(app);
        app->settings_cursor = 0;
        appNotice(app, NOTICE_DONE, T("Signed out. Your cards stay here."));
        break;
    default:
        break;
    }
}
