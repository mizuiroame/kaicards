// KaiCards' collection from the command line, for test_sync.py: it syncs
// against a real Anki sync server, studies, adds and deletes.
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "apkg.h"
#include "daytime.h"
#include "fileio.h"
#include "sqlite3.h"
#include "study.h"
#include "syncrun.h"
#include "syncstore.h"

// As on the console, whose SD card doesn't open a file that's already open for writing (-Wl,--wrap=fopen).
FILE *__real_fopen(const char *path, const char *mode);
FILE *__wrap_fopen(const char *path, const char *mode)
{
    struct stat want, got;
    if (stat(path, &want) == 0 && S_ISREG(want.st_mode))
        for (int fd = 3; fd < 256; fd++) {
            int flags = fcntl(fd, F_GETFL);
            if (flags >= 0 && (flags & O_ACCMODE) != O_RDONLY && fstat(fd, &got) == 0 && got.st_ino == want.st_ino &&
                got.st_dev == want.st_dev)
                return NULL;
        }
    return __real_fopen(path, mode);
}

static int usage(void)
{
    fprintf(stderr, "sync_cli FOLDER sync ADDRESS USER PASSWORD auto|upload|download\n"
                    "sync_cli FOLDER study DECK RATING COUNT | add FRONT BACK | deldeck DECK | renamedeck DECK NAME\n"
                    "sync_cli FOLDER media NAME FILE | import FILE | sql SQL | query SQL | cancel ...\n");
    return 2;
}

static const char *const STATES[] = {"done", "nothing", "choose", "sign-in", "failed", "cancelled"};

static int runSync(Collection *col, char **arg)
{
    SyncResult r;
    char key[SYNC_KEY_MAX] = "";
    netInit();
    SyncHttp *h = syncHttpOpen(arg[0], "", true, NULL);
    if (!h) {
        printf("bad address\n");
        return 1;
    }
    SyncState state = syncSignIn(h, arg[1], arg[2], key, sizeof(key), &r);
    syncHttpClose(h);
    if (state == SYNC_DONE) {
        static SyncProgress p;
        h = syncHttpOpen(arg[0], key, true, &p.cancel);
        syncRun(col, h, !strcmp(arg[3], "upload") ? SYNC_UPLOAD : !strcmp(arg[3], "download") ? SYNC_DOWNLOAD : SYNC_AUTO,
                &p, &r);
        syncHttpClose(h);
    }
    printf("%s up=%d down=%d error=%s detail=%s media=%s\n", STATES[r.state], r.may_upload, r.may_download,
           r.error ? r.error : "", r.detail, r.media_error ? r.media_error : "");
    netExit();
    return 0;
}

static int runStudy(Collection *col, char **arg)
{
    static StudySession s;
    int64_t now = (int64_t)time(NULL);
    int n = 0, want = atoi(arg[2]);
    Card c;
    StudyKind kind;
    if (!studyStart(&s, col, atoll(arg[0]), now))
        return 1;
    while (n < want && studyNext(&s, now, &c, &kind)) {
        bool leech;
        if (!studyAnswer(&s, &c, kind, atoi(arg[1]), 1500, now, &leech))
            return 1;
        printf("%lld\n", (long long)c.id);
        n++;
    }
    studyFree(&s);
    return 0;
}

static int runAdd(Collection *col, char **arg)
{
    int64_t *ids = NULL, id = 0;
    int n = colNotetypeIds(col, &ids);
    Notetype nt = {0};
    for (int i = 0; i < n && !id; i++)
        if (colNotetypeGet(col, ids[i], &nt)) {
            if (!strcmp(nt.name, "Basic"))
                id = ids[i];
            else
                notetypeFree(&nt);
        }
    free(ids);
    if (!id)
        return 1;
    char flds[512];
    snprintf(flds, sizeof(flds), "%s\x1f%s", arg[0], arg[1]);
    for (int i = 2; i < nt.field_count; i++)  // The fields added since, empty.
        snprintf(flds + strlen(flds), sizeof(flds) - strlen(flds), "%c", 0x1f);
    Note note = {.tags = " kai ", .flds = flds};
    int cards = colNoteAdd(col, &note, &nt, DEFAULT_DECK_ID);
    notetypeFree(&nt);
    printf("%lld\n", (long long)note.id);
    return cards ? 0 : 1;
}

static int runQuery(Collection *col, const char *sql)
{
    sqlite3_stmt *st = colPrepare(col, sql);
    if (!st) {
        fprintf(stderr, "%s\n", colError(col));
        return 1;
    }
    while (sqlite3_step(st) == SQLITE_ROW) {
        for (int i = 0; i < sqlite3_column_count(st); i++)
            printf("%s%s", i ? "|" : "", sqlite3_column_text(st, i) ? (const char *)sqlite3_column_text(st, i) : "");
        printf("\n");
    }
    sqlite3_finalize(st);
    return 0;
}

static int runMedia(Collection *col, char **arg)
{
    char file[128], path[1024];
    if (!colMediaAdd(col, arg[0], file, sizeof(file)))
        return 1;
    snprintf(path, sizeof(path), "%s/%s", col->media, file);
    size_t size = 0;
    char *data = fileRead(arg[1], &size);
    bool ok = data && fileReplace(path, data, size);
    free(data);
    return ok ? 0 : 1;
}

static int run(Collection *col, const char *what, int argc, char **arg)
{
    if (!strcmp(what, "sync") && argc == 4)
        return runSync(col, arg);
    if (!strcmp(what, "study") && argc == 3)
        return runStudy(col, arg);
    if (!strcmp(what, "add") && argc == 2)
        return runAdd(col, arg);
    if (!strcmp(what, "deldeck") && argc == 1)
        return colDeckDelete(col, atoll(arg[0])) ? 0 : 1;
    if (!strcmp(what, "renamedeck") && argc == 2)
        return colDeckRename(col, atoll(arg[0]), arg[1]) ? 0 : 1;
    if (!strcmp(what, "media") && argc == 2)
        return runMedia(col, arg);
    if (!strcmp(what, "import") && argc == 1) {
        ImportResult r = {0};
        return importPackage(col, arg[0], NULL, NULL, &r) ? 0 : 1;
    }
    if (!strcmp(what, "sql") && argc == 1)
        return colExec(col, arg[0]) ? 0 : 1;
    if (!strcmp(what, "query") && argc == 1)
        return runQuery(col, arg[0]);
    return usage();
}

int main(int argc, char **argv)
{
    Collection col;
    if (argc < 3)
        return usage();
    if (!colOpen(&col, argv[1]))
        return 1;
    int rc = run(&col, argv[2], argc - 3, argv + 3);
    colClose(&col);
    return rc;
}
