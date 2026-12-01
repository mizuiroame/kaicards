// Host stand-ins for the console-only parts the screens use: sound, the
// console's keyboard (a scripted answer), the system fonts, sysinfo.
#include <stdio.h>
#include <string.h>

#include "keyboard_system.h"
#include "sound.h"
#include "updatefetch.h"

const char *g_preview_typed = NULL;  // What the next keyboard "types"; NULL cancels it.
const char *g_preview_password = NULL;  // The same for a password.
int g_preview_sounds_played;
UpdateStatus g_preview_update;  // What the update check "found".

bool soundInit(void)
{
    return true;
}

void soundExit(void)
{
}

void soundPlay(const char paths[][SOUND_PATH_MAX], int count)
{
    (void)paths;
    if (count > 0)
        g_preview_sounds_played++;
}

void soundStop(void)
{
}

bool soundBusy(void)
{
    return false;
}

SystemKeyboardResult systemKeyboardInput(const char *title, const char *initial, char *out, size_t size,
                                         size_t max_length)
{
    (void)title;
    (void)initial;
    (void)max_length;
    if (!g_preview_typed)
        return SYSTEM_KEYBOARD_CANCELLED;
    snprintf(out, size, "%s", g_preview_typed);
    g_preview_typed = NULL;
    return SYSTEM_KEYBOARD_OK;
}

SystemKeyboardResult systemKeyboardPassword(const char *title, char *out, size_t size, size_t max_length)
{
    (void)title;
    (void)max_length;
    if (!g_preview_password)
        return SYSTEM_KEYBOARD_CANCELLED;
    snprintf(out, size, "%s", g_preview_password);
    g_preview_password = NULL;
    return SYSTEM_KEYBOARD_OK;
}

void updateFetchInit(const char *nro_path)
{
    (void)nro_path;
}

bool updateFetchCheck(void)
{
    return false;
}

bool updateFetchInstall(void)
{
    return false;
}

void updateFetchStatus(UpdateStatus *out)
{
    *out = g_preview_update;
}

void updateFetchExit(void)
{
}
