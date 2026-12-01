// What syncing and the update check are made of, without a network: SHA-1,
// addresses, the media zips, the saved server, what's noted as changed, releases.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <archive.h>
#include <archive_entry.h>
#include <jansson.h>

#include "check.h"
#include "collection.h"
#include "fileio.h"
#include "sha1.h"
#include "syncaddr.h"
#include "syncjson.h"
#include "syncmedia.h"
#include "syncprefs.h"
#include "syncstore.h"
#include "synczip.h"
#include "update.h"
#include "updaterelease.h"

static void hashOf(const char *text, size_t times, char out[SHA1_HEX_SIZE])
{
    Sha1 s;
    uint8_t digest[20];
    sha1Init(&s);
    for (size_t i = 0; i < times; i++)
        sha1Add(&s, text, strlen(text));
    sha1Finish(&s, digest);
    sha1Hex(digest, out);
}

void testSha1(void)
{
    char hex[SHA1_HEX_SIZE];  // FIPS 180's examples.
    hashOf("", 1, hex);
    CHECK(!strcmp(hex, "da39a3ee5e6b4b0d3255bfef95601890afd80709"));
    hashOf("abc", 1, hex);
    CHECK(!strcmp(hex, "a9993e364706816aba3e25717850c26c9cd0d89d"));
    hashOf("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 1, hex);
    CHECK(!strcmp(hex, "84983e441c3bd26ebaae4aa1f95129e5e54670f1"));
    hashOf("a", 1000000, hex);
    CHECK(!strcmp(hex, "34aa973cd4c4daa4f61eeb2bdbad27316534016f"));
}

static SyncAddress readAddress(const char *typed, char out[SYNC_ADDRESS_MAX])
{
    out[0] = 0;
    return syncAddressRead(typed, out, SYNC_ADDRESS_MAX);
}

void testSyncAddress(void)
{
    char a[SYNC_ADDRESS_MAX], again[SYNC_ADDRESS_MAX];
    CHECK(readAddress("nas:8080", a) == SYNC_ADDRESS_OK && !strcmp(a, "http://nas:8080/"));
    CHECK(syncAddressIsPlain(a));
    CHECK(readAddress("  https://home.example/anki// ", a) == SYNC_ADDRESS_OK && !strcmp(a, "https://home.example/anki/"));
    CHECK(!syncAddressIsPlain(a));
    CHECK(readAddress("http://nas:8080/msync/", a) == SYNC_ADDRESS_OK && !strcmp(a, "http://nas:8080/"));
    CHECK(readAddress("http://nas:8080/sync", a) == SYNC_ADDRESS_OK && !strcmp(a, "http://nas:8080/"));
    CHECK(readAddress(a, again) == SYNC_ADDRESS_OK && !strcmp(a, again));  // Read again, the same.
    CHECK(readAddress("http://[fd00::1]:8080", a) == SYNC_ADDRESS_OK);
    static const char *const ANKIWEBS[] = {"ankiweb.net", "https://sync.ankiweb.net/", "HTTPS://SYNC5.ANKIWEB.NET",
                                           "ankiweb.net.", "http://ankiweb.net:80/x"};
    for (size_t i = 0; i < sizeof(ANKIWEBS) / sizeof(ANKIWEBS[0]); i++)
        CHECK(readAddress(ANKIWEBS[i], a) == SYNC_ADDRESS_ANKIWEB);
    CHECK(readAddress("notankiweb.net", a) == SYNC_ADDRESS_OK);
    static const char *const BAD[] = {"",     "ftp://nas",     "http://",     "http://user@nas", "http://nas/?a",
                                      "a b",  "http://nas\r\nX: y", "http://n\xC3\xA1s", "file:///etc", "http://:80"};
    for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); i++)
        CHECK(readAddress(BAD[i], a) == SYNC_ADDRESS_BAD);
    char longer[2 * SYNC_ADDRESS_MAX];
    memset(longer, 'a', sizeof(longer));
    longer[sizeof(longer) - 1] = 0;
    CHECK(readAddress(longer, a) == SYNC_ADDRESS_BAD);
}

// A zip as the server sends it: "0" and its name in _meta (an object; the ones sent have a list instead).
static size_t serverZip(char *out, size_t cap, const char *meta)
{
    static const char *const NAMES[2] = {"0", "_meta"};
    const char *const texts[2] = {"sound", meta};
    size_t size = 0;
    struct archive *a = archive_write_new();
    archive_write_set_format_zip(a);
    archive_write_open_memory(a, out, cap, &size);
    for (int i = 0; i < 2; i++) {
        struct archive_entry *e = archive_entry_new();
        archive_entry_set_pathname(e, NAMES[i]);
        archive_entry_set_size(e, (la_int64_t)strlen(texts[i]));
        archive_entry_set_filetype(e, AE_IFREG);
        archive_write_header(a, e);
        archive_write_data(a, texts[i], strlen(texts[i]));
        archive_entry_free(e);
    }
    archive_write_close(a);
    archive_write_free(a);
    return size;
}

void testSyncZip(void)
{
    static char zip[64 * 1024];
    static SyncZip in, out;
    size_t size = serverZip(zip, sizeof(zip), "{\"0\":\"\xE6\xB0\xB4.mp3\"}");
    CHECK(syncZipRead(zip, size, &out) && out.count == 1);
    if (out.count == 1)
        CHECK(!strcmp(out.files[0].name, "\xE6\xB0\xB4.mp3") && out.files[0].size == 5 && !memcmp(out.files[0].data, "sound", 5));
    syncZipFree(&out);
    for (size_t cut = 0; cut < size; cut += 7)  // Cut short: refused or partial, never out of bounds.
        if (syncZipRead(zip, cut, &out))
            syncZipFree(&out);
    size = serverZip(zip, sizeof(zip), "{\"1\":\"other\"}");
    CHECK(!syncZipRead(zip, size, &out));  // A file without a name.
    size = serverZip(zip, sizeof(zip), "{");
    CHECK(!syncZipRead(zip, size, &out) && !syncZipRead("not a zip", 9, &out));
    in.count = 1;
    in.files[0] = (SyncZipFile){strdup("sondari.mp3"), strdup("sound"), 5};
    char *sent = syncZipWrite(&in, &size);
    CHECK(sent && size > 4 && !memcmp(sent, "PK", 2));
    free(sent);
    syncZipFree(&in);
    CHECK(syncMediaNameOk("a.png"));
    CHECK(!syncMediaNameOk("") && !syncMediaNameOk("..") && !syncMediaNameOk("a/b.png") && !syncMediaNameOk("_meta"));
    CHECK(!syncMediaNameOk("a\\b.png") && !syncMediaNameOk("cafe\xCC\x81.png"));  // A loose accent.
}

void testSyncPrefs(void)
{
    const char *file = TMP_ROOT "/sync.txt";
    SyncPrefs p, q;
    syncPrefsDefaults(&p);
    CHECK(p.check_certificate && !p.at_start && !syncPrefsReady(&p));
    syncPrefsLoad(&p, TMP_ROOT "/none.txt");
    CHECK(!p.address[0]);
    syncPrefsSetAddress(&p, "http://nas:8080/");
    snprintf(p.user, sizeof(p.user), "kai = me");
    snprintf(p.key, sizeof(p.key), "0123abcd");
    p.check_certificate = false;
    p.at_start = true;
    p.last = 1795867200LL;
    CHECK(syncPrefsReady(&p) && syncPrefsSave(&p, file) && syncPrefsSave(&p, file));  // And over itself.
    syncPrefsDefaults(&q);
    syncPrefsLoad(&q, file);
    CHECK(!memcmp(p.address, q.address, strlen(p.address) + 1) && !strcmp(p.user, q.user) && !strcmp(p.key, q.key));
    CHECK(!q.check_certificate && q.at_start && q.last == p.last);
    syncPrefsSetAddress(&q, "http://nas:8080/");
    CHECK(q.key[0]);  // The same address: still signed in.
    syncPrefsSetAddress(&q, "https://other/");
    CHECK(!q.key[0] && q.check_certificate && !q.last);  // The token isn't another server's.
    FILE *f = fopen(file, "w");
    fprintf(f, "address = https://sync.ankiweb.net/\nkey = x\njunk\nlast = -5\n");
    fclose(f);
    CHECK(syncKeyOk("0123abcd") && !syncKeyOk("a\nkey = b") && !syncKeyOk("a\"b") && !syncKeyOk("a b"));
    syncPrefsDefaults(&q);
    syncPrefsLoad(&q, file);
    CHECK(!q.address[0] && !q.last && !syncPrefsReady(&q));  // Written by hand: still not AnkiWeb.
}

void testSyncStore(void)
{
    mkdir(TMP_ROOT "/store", 0777);
    Collection col;
    CHECK(colOpen(&col, TMP_ROOT "/store"));
    SyncMarks m;
    syncMarksGet(&col, &m);
    CHECK(!m.linked && !syncAnyChange(&col));
    int64_t id = colDeckEnsure(&col, "Untracked");
    CHECK(id && !syncAnyChange(&col));  // Nothing is noted until it syncs.
    CHECK(syncTracking(&col, true));
    id = colDeckEnsure(&col, "Tracked");
    int64_t when = 0;
    CHECK(syncDirty(&col, SYNC_DECK, id, &when) && when > 0);
    CHECK(colDeckRename(&col, id, "Tracked again"));  // An upsert or an update: noted once, no failure.
    int64_t *ids = NULL;
    CHECK(syncDirtyIds(&col, SYNC_DECK, &ids) >= 1);
    free(ids);
    CHECK(colDeckDelete(&col, id) && !syncDirty(&col, SYNC_DECK, id, NULL));
    char sql[96];
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM sync_graves WHERE kind = 2 AND id = %lld", (long long)id);
    CHECK(syncQueryInt(&col, sql, 0, 0) == 1);
    json_t *raw = json_pack("{s:i}", "rollover", 5);
    CHECK(syncRawPut(&col, SYNC_CONFIG, 0, raw));
    json_decref(raw);
    raw = syncRawGet(&col, SYNC_CONFIG, 0);
    CHECK(syncNumber(raw, "rollover", 0) == 5 && syncNumber(raw, "none", 7) == 7 && syncNumber(NULL, "x", 3) == 3);
    json_decref(raw);
    CHECK(syncStoreForget(&col) && !syncAnyChange(&col) && !syncRawGet(&col, SYNC_CONFIG, 0));
    colClose(&col);
}

void testFileIo(void)
{
    const char *a = TMP_ROOT "/io-a";
    size_t size = 0;
    CHECK(fileReplace(a, "first", 5) && fileReplace(a, "second", 6));
    char *data = fileRead(a, &size);
    CHECK(data && size == 6 && !strcmp(data, "second"));
    free(data);
    CHECK(!fileRead(TMP_ROOT "/io-none", &size));
}

#define SHA "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define RELEASE(tag, url, digest)                                                                         \
    "{\"tag_name\":\"" tag "\",\"assets\":[{\"name\":\"KaiCards.nro\",\"size\":1234,\"digest\":\"" digest \
    "\",\"browser_download_url\":\"" url "\"}]}"
#define GOOD_URL "https://github.com/mizuiroame/kaicards/releases/download/v1.2.0/KaiCards.nro"

static bool readRelease(const char *json, UpdateRelease *out)
{
    return updateReadRelease(json, "kaicards", "KaiCards.nro", out);
}

void testUpdate(void)
{
    CHECK(updatePlaceOf("sdmc:/switch/kaicards/KaiCards.nro") == UPDATE_PLACE_LOOSE);
    CHECK(updatePlaceOf("sdmc:/brewstore/apps/kaicards/KaiCards.nro") == UPDATE_PLACE_BREWSTORE);
    CHECK(updatePlaceOf("sdmc:/switch/../hbmenu.nro") == UPDATE_PLACE_UNKNOWN && updatePlaceOf(NULL) == UPDATE_PLACE_UNKNOWN);
    CHECK(updatePlaceOf("sdmc:/hbmenu.nro") == UPDATE_PLACE_UNKNOWN);
    CHECK(updatePlaceOf("sdmc:/switch/other.nro") == UPDATE_PLACE_UNKNOWN);
    CHECK(updatePlaceOf("sdmc:/KaiCards.nro") == UPDATE_PLACE_UNKNOWN);
    CHECK(updateIsNewer("v1.2.0", "1.1.0") && updateIsNewer("1.10.0", "1.9.9"));
    CHECK(!updateIsNewer("v1.1.0", "1.1.0") && !updateIsNewer("v2.0.0-rc1", "1.1.0") && !updateIsNewer("", "1.1.0"));
    CHECK(updateDue(0, 1000000) && !updateDue(999999, 1000000) && updateDue(2000000, 1000000));
    UpdateRelease r;
    CHECK(readRelease(RELEASE("v1.2.0", GOOD_URL, "sha256:" SHA), &r) && r.size == 1234 && !strcmp(r.sha256, SHA));
    CHECK(!readRelease(RELEASE("v1.2.0", "https://evil.example/KaiCards.nro", "sha256:" SHA), &r));
    CHECK(!readRelease(RELEASE("v1.3.0", GOOD_URL, "sha256:" SHA), &r));  // Another tag's file.
    CHECK(!readRelease(RELEASE("v1.2.0", GOOD_URL, "md5:" SHA), &r) && !readRelease("[]", &r) && !readRelease("{", &r));
    const char *nro = TMP_ROOT "/K.nro", *fresh = TMP_ROOT "/K.nro.new";
    char path[UPDATE_PATH_MAX];
    size_t size = 0;
    CHECK(fileReplace(nro, "old", 3) && fileReplace(fresh, "newer", 5) && updateSwap(nro, fresh));
    char *data = fileRead(nro, &size);
    CHECK(data && !strcmp(data, "newer"));
    free(data);
    CHECK(!updateSwap(nro, fresh));  // Nothing to put in place: the one there stays.
    data = fileRead(nro, &size);
    CHECK(data && !strcmp(data, "newer"));
    free(data);
    CHECK(updateNewPath(nro, path, sizeof(path)) && !strcmp(path, fresh));
}
