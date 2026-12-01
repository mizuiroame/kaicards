// SPDX-License-Identifier: AGPL-3.0-or-later
#include "syncprefs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

void syncPrefsDefaults(SyncPrefs *p)
{
    memset(p, 0, sizeof(*p));
    p->check_certificate = true;
}

static void text(const char *value, char *out, size_t size)
{
    if (strlen(value) < size)
        snprintf(out, size, "%s", value);
}

void syncPrefsLoad(SyncPrefs *p, const char *file)
{
    FILE *f = fopen(file, "r");
    if (!f)
        return;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *value = strstr(line, " = ");
        if (line[0] == '#' || !value)
            continue;
        *value = 0;
        value += 3;
        if (!strcmp(line, "address")) {
            char read[SYNC_ADDRESS_MAX];
            if (syncAddressRead(value, read, sizeof(read)) == SYNC_ADDRESS_OK)
                text(read, p->address, sizeof(p->address));
        } else if (!strcmp(line, "user")) {
            text(value, p->user, sizeof(p->user));
        } else if (!strcmp(line, "key")) {
            text(syncKeyOk(value) ? value : "", p->key, sizeof(p->key));
        } else if (!strcmp(line, "check_certificate")) {
            p->check_certificate = strcmp(value, "0") != 0;
        } else if (!strcmp(line, "at_start")) {
            p->at_start = !strcmp(value, "1");
        } else if (!strcmp(line, "last")) {
            long long v = strtoll(value, NULL, 10);
            p->last = v > 0 ? v : 0;
        }
    }
    utilWipe(line, sizeof(line));
    fclose(f);
}

bool syncPrefsSave(const SyncPrefs *p, const char *file)
{
    char temp[600];
    int n = snprintf(temp, sizeof(temp), "%s.new", file);
    FILE *f = n > 0 && n < (int)sizeof(temp) ? fopen(temp, "w") : NULL;
    if (!f)
        return false;
    bool ok = fprintf(f, "# KaiCards' sync server. The key lets whoever has it sync as you: don't share this file.\n"
                         "address = %s\nuser = %s\nkey = %s\ncheck_certificate = %d\nat_start = %d\nlast = %lld\n",
                      p->address, p->user, p->key, p->check_certificate, p->at_start, p->last) > 0;
    ok = fclose(f) == 0 && ok;
    if (!ok) {
        remove(temp);
        return false;
    }
    remove(file);
    return rename(temp, file) == 0;
}

void syncPrefsSetAddress(SyncPrefs *p, const char *address)
{
    if (!strcmp(p->address, address))
        return;
    text(address, p->address, sizeof(p->address));
    p->check_certificate = true;
    syncPrefsSignOut(p);
}

void syncPrefsSignOut(SyncPrefs *p)
{
    utilWipe(p->key, sizeof(p->key));
    p->last = 0;
}

bool syncPrefsReady(const SyncPrefs *p)
{
    return p->address[0] && p->key[0];
}
