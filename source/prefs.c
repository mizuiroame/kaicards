// SPDX-License-Identifier: AGPL-3.0-or-later
#include "prefs.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const int ZOOMS[PREFS_ZOOMS] = {80, 90, 100, 115, 130, 150, 175, 200};

void prefsDefaults(Prefs *p)
{
    memset(p, 0, sizeof(*p));
    p->night = true;
    p->autoplay = true;
    p->show_intervals = true;
    p->show_counts = true;
    p->rollover = 4;
    p->card_zoom = PREFS_ZOOM_DEFAULT;
    p->clock_24h = true;
    p->accent = 0;
    p->background_blur = 2;
    p->update_check = true;
    snprintf(p->language, sizeof(p->language), "en");
}

int prefsZoomPercent(int zoom)
{
    return ZOOMS[zoom < 0 ? 0 : zoom >= PREFS_ZOOMS ? PREFS_ZOOMS - 1 : zoom];
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n'))
        s[--n] = 0;
    return s;
}

static bool number(const char *text, int min, int max, int *out)
{
    char *end;
    long v = strtol(text, &end, 10);
    if (end == text || *end || v < min || v > max)
        return false;
    *out = (int)v;
    return true;
}

static void text(const char *value, char *out, size_t size)
{
    if (strlen(value) < size && !strpbrk(value, "\r\n"))
        snprintf(out, size, "%s", value);
}

bool prefsLoad(Prefs *p, const char *file)
{
    FILE *f = fopen(file, "r");
    if (!f)
        return errno == ENOENT;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '=');
        if (line[0] == '#' || !eq)
            continue;
        *eq = 0;
        const char *key = trim(line), *value = trim(eq + 1);
        int v;
        if (!strcmp(key, "night") && number(value, 0, 1, &v))
            p->night = v;
        else if (!strcmp(key, "autoplay") && number(value, 0, 1, &v))
            p->autoplay = v;
        else if (!strcmp(key, "show_intervals") && number(value, 0, 1, &v))
            p->show_intervals = v;
        else if (!strcmp(key, "show_counts") && number(value, 0, 1, &v))
            p->show_counts = v;
        else if (!strcmp(key, "rollover") && number(value, 0, 23, &v))
            p->rollover = v;
        else if (!strcmp(key, "card_zoom") && number(value, 0, PREFS_ZOOMS - 1, &v))
            p->card_zoom = v;
        else if (!strcmp(key, "clock_24h") && number(value, 0, 1, &v))
            p->clock_24h = v;
        else if (!strcmp(key, "accent") && number(value, 0, 5, &v))
            p->accent = v;
        else if (!strcmp(key, "background"))
            text(value, p->background, sizeof(p->background));
        else if (!strcmp(key, "background_blur") && number(value, 0, 3, &v))
            p->background_blur = v;
        else if (!strcmp(key, "language"))
            text(value, p->language, sizeof(p->language));
        else if (!strcmp(key, "last_import"))
            text(value, p->last_import, sizeof(p->last_import));
        else if (!strcmp(key, "update_check") && number(value, 0, 1, &v))
            p->update_check = v;
        else if (!strcmp(key, "update_checked"))
            p->update_checked = strtoll(value, NULL, 10);
        else if (!strcmp(key, "update_tag") && !strpbrk(value, "/\\"))
            text(value, p->update_tag, sizeof(p->update_tag));
    }
    fclose(f);
    return true;
}

bool prefsSave(const Prefs *p, const char *file)
{
    char temp[600];
    snprintf(temp, sizeof(temp), "%s.new", file);
    FILE *f = fopen(temp, "w");
    if (!f)
        return false;
    fprintf(f, "# KaiCards' settings\n");
    fprintf(f, "night = %d\nautoplay = %d\nshow_intervals = %d\nshow_counts = %d\n", p->night, p->autoplay,
            p->show_intervals, p->show_counts);
    fprintf(f, "rollover = %d\ncard_zoom = %d\nclock_24h = %d\naccent = %d\n", p->rollover, p->card_zoom, p->clock_24h,
            p->accent);
    fprintf(f, "background = %s\nbackground_blur = %d\nlanguage = %s\nlast_import = %s\n", p->background,
            p->background_blur, p->language, p->last_import);
    fprintf(f, "update_check = %d\nupdate_checked = %lld\nupdate_tag = %s\n", p->update_check, p->update_checked,
            p->update_tag);
    bool ok = fclose(f) == 0;
    if (ok) {
        remove(file);
        ok = rename(temp, file) == 0;
    }
    return ok;
}
