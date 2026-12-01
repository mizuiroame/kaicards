// SPDX-License-Identifier: AGPL-3.0-or-later
#include "syncaddr.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define ANKIWEB "ankiweb.net"

static bool startsWith(const char *s, const char *start)
{
    return strncasecmp(s, start, strlen(start)) == 0;
}

// The host (and its dot-ended form, "ankiweb.net.") is AnkiWeb's or one under it.
static bool isAnkiWeb(const char *host, size_t n)
{
    while (n > 0 && host[n - 1] == '.')
        n--;
    size_t m = sizeof(ANKIWEB) - 1;
    return n >= m && strncasecmp(host + n - m, ANKIWEB, m) == 0 && (n == m || host[n - m - 1] == '.');
}

SyncAddress syncAddressRead(const char *typed, char *out, size_t size)
{
    while (isspace((unsigned char)*typed))
        typed++;
    size_t n = strlen(typed);
    while (n > 0 && isspace((unsigned char)typed[n - 1]))
        n--;
    for (size_t i = 0; i < n; i++)  // Nothing that could end a header, and no user, query or fragment.
        if ((unsigned char)typed[i] <= ' ' || (unsigned char)typed[i] >= 0x7f || strchr("@?#%\\\"<>", typed[i]))
            return SYNC_ADDRESS_BAD;
    bool schemed = startsWith(typed, "http://") || startsWith(typed, "https://");
    if (!schemed && strstr(typed, "://"))
        return SYNC_ADDRESS_BAD;
    int len = snprintf(out, size, "%s%.*s", schemed ? "" : "http://", (int)n, typed);
    if (len <= 0 || (size_t)len + 2 > size)
        return SYNC_ADDRESS_BAD;
    while (len > 0 && out[len - 1] == '/')
        out[--len] = 0;
    for (int i = 0; i < 2; i++) {  // "/sync" and "/msync" are added to it, as Anki's clients do.
        static const char *const ENDINGS[] = {"/msync", "/sync"};
        int m = (int)strlen(ENDINGS[i]);
        if (len > m && !strcasecmp(out + len - m, ENDINGS[i]))
            out[len -= m] = 0;
    }
    const char *host = strstr(out, "://");
    if (!host)
        return SYNC_ADDRESS_BAD;
    host += 3;
    size_t host_len = strcspn(host, ":/");
    if (host[0] == '[')  // An IPv6 address.
        host_len = strcspn(host, "/");
    if (host_len == 0)
        return SYNC_ADDRESS_BAD;
    if (isAnkiWeb(host, host_len))
        return SYNC_ADDRESS_ANKIWEB;
    out[len] = '/';
    out[len + 1] = 0;
    return SYNC_ADDRESS_OK;
}

bool syncAddressIsPlain(const char *address)
{
    return !startsWith(address, "https://");
}
