// SPDX-License-Identifier: AGPL-3.0-or-later
// Settings > About: the daily look for a new version, and what it found
// said on screen (updatefetch.h does the asking and installing).
#include <stdio.h>
#include <time.h>

#include "app.h"
#include "lang.h"
#include "update.h"
#include "updatefetch.h"

void appStartUpdates(App *app, const char *nro_path)
{
    updateFetchInit(nro_path);
    if (app->prefs.update_check && updateDue(app->prefs.update_checked, (int64_t)time(NULL)))
        updateFetchCheck();  // Quietly: only a new version is said.
}

void appStopUpdates(void)
{
    updateFetchExit();
}

static const char *versionOf(const char *tag)
{
    return tag[0] == 'v' ? tag + 1 : tag;
}

// "KaiCards 1.3.0 is out: ...", by where KaiCards runs from.
static void sayFound(App *app, const UpdateStatus *s)
{
    char line[NOTICE_TEXT_MAX];
    const char *version = versionOf(s->tag);
    if (s->place == UPDATE_PLACE_BREWSTORE)
        snprintf(line, sizeof(line), T("KaiCards %s is out: update it in Brewstore."), version);
    else if (s->place == UPDATE_PLACE_LOOSE)
        snprintf(line, sizeof(line), T("KaiCards %s is out: Settings > About installs it."), version);
    else
        snprintf(line, sizeof(line), T("KaiCards %s is out, on its GitHub page."), version);
    appNotice(app, NOTICE_INFO, line);
}

// Not asked again on every start, even if it failed.
static void checked(App *app, const char *tag)
{
    app->prefs.update_checked = (long long)time(NULL);
    if (tag)
        snprintf(app->prefs.update_tag, sizeof(app->prefs.update_tag), "%s", tag);
    appSaveSettings(app);
}

static void sayInstalled(App *app, const UpdateStatus *s)
{
    char line[NOTICE_TEXT_MAX];
    snprintf(line, sizeof(line), T("KaiCards %s is installed: it runs from the next start."), versionOf(s->tag));
    checked(app, "");
    appNotice(app, NOTICE_DONE, line);
}

void appUpdatesTick(App *app)
{
    UpdateStatus s;
    updateFetchStatus(&s);
    if (s.serial == app->update_seen)
        return;
    app->update_seen = s.serial;
    switch (s.state) {
    case UPDATE_CURRENT:
        checked(app, "");
        if (app->update_manual)
            appNotice(app, NOTICE_DONE, T("KaiCards is up to date."));
        break;
    case UPDATE_FOUND:
        checked(app, s.tag);
        sayFound(app, &s);
        break;
    case UPDATE_CHECK_FAILED:
        checked(app, NULL);
        if (app->update_manual)
            appNotice(app, NOTICE_ERROR, s.error);
        break;
    case UPDATE_INSTALLED:
        sayInstalled(app, &s);
        break;
    case UPDATE_INSTALL_FAILED:
        if (s.error[0])
            appNotice(app, NOTICE_ERROR, s.error);
        break;
    default:
        break;
    }
}

void appUpdatesActivate(App *app)
{
    UpdateStatus s;
    updateFetchStatus(&s);
    app->update_manual = true;
    if (s.state == UPDATE_CHECKING || s.state == UPDATE_DOWNLOADING)
        appNotice(app, NOTICE_INFO, T("Already on it."));
    else if (s.state == UPDATE_FOUND && s.place == UPDATE_PLACE_BREWSTORE)
        appNotice(app, NOTICE_INFO, T("Update it in Brewstore."));
    else if (s.state == UPDATE_FOUND && s.place == UPDATE_PLACE_LOOSE)
        updateFetchInstall();
    else if (s.state == UPDATE_INSTALLED)
        appNotice(app, NOTICE_INFO, T("Close KaiCards and open it again to use the new version."));
    else
        updateFetchCheck();
}

static void foundText(UpdatePlace place, const char *version, char *out, size_t size)
{
    if (place == UPDATE_PLACE_LOOSE)
        snprintf(out, size, T("%s is out: A installs it"), version);
    else if (place == UPDATE_PLACE_BREWSTORE)
        snprintf(out, size, T("%s is out, in Brewstore"), version);
    else
        snprintf(out, size, T("%s is out"), version);
}

void appUpdatesValue(const App *app, char *out, size_t size)
{
    UpdateStatus s;
    updateFetchStatus(&s);
    const char *version = versionOf(s.tag[0] ? s.tag : app->prefs.update_tag);
    switch (s.state) {
    case UPDATE_CHECKING:
        snprintf(out, size, "%s", T("Looking..."));
        break;
    case UPDATE_CURRENT:
        snprintf(out, size, "%s", T("Up to date"));
        break;
    case UPDATE_FOUND:
        foundText(s.place, version, out, size);
        break;
    case UPDATE_DOWNLOADING:
        snprintf(out, size, T("Downloading %s... %d%%"), version, (int)(s.progress * 100.0f));
        break;
    case UPDATE_INSTALLED:
        snprintf(out, size, T("%s installed: open KaiCards again"), version);
        break;
    case UPDATE_CHECK_FAILED:
        snprintf(out, size, "%s", T("Couldn't look: A tries again"));
        break;
    case UPDATE_INSTALL_FAILED:
        snprintf(out, size, "%s", T("Not installed: A tries again"));
        break;
    default:  // Nothing asked yet since KaiCards started: what was found before, if it's still newer.
        if (updateIsNewer(app->prefs.update_tag, KAICARDS_VERSION))
            snprintf(out, size, T("%s is out: A looks again"), version);
        else
            snprintf(out, size, T("This is %s: A looks now"), KAICARDS_VERSION);
        break;
    }
}
