// SPDX-License-Identifier: AGPL-3.0-or-later
#include "kvfs.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "applog.h"
#include "sqlite3.h"

#define KVFS_NAME "kaicards"
#define KVFS_PATH_MAX 512
#define KVFS_SECTOR 4096

typedef struct {
    sqlite3_file base;
    int fd;
    char path[KVFS_PATH_MAX];
    bool delete_on_close;
    sqlite3_int64 size;  // Kept here: on the console a read past the end fails (EIO) instead of returning 0.
} KvfsFile;

static int kvClose(sqlite3_file *f)
{
    KvfsFile *k = (KvfsFile *)f;
    if (k->fd >= 0)
        close(k->fd);
    k->fd = -1;
    if (k->delete_on_close)
        remove(k->path);
    return SQLITE_OK;
}

static int kvRead(sqlite3_file *f, void *buf, int amount, sqlite3_int64 offset)
{
    KvfsFile *k = (KvfsFile *)f;
    // Only what the file has is asked for; the rest is zeros (a short read, as SQLite expects).
    int wanted = offset >= k->size ? 0 : k->size - offset < amount ? (int)(k->size - offset) : amount;
    if (wanted < amount)
        memset((char *)buf + wanted, 0, (size_t)(amount - wanted));
    if (wanted == 0)
        return amount ? SQLITE_IOERR_SHORT_READ : SQLITE_OK;
    if (lseek(k->fd, (off_t)offset, SEEK_SET) != (off_t)offset) {
        appLog("kvfs: lseek for read at %lld failed in %s (errno %d)", (long long)offset, k->path, errno);
        return SQLITE_IOERR_READ;
    }
    int done = 0;
    while (done < wanted) {
        ssize_t n = read(k->fd, (char *)buf + done, (size_t)(wanted - done));
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0) {
            appLog("kvfs: read %d at %lld failed in %s (errno %d)", amount, (long long)offset, k->path, errno);
            return SQLITE_IOERR_READ;
        }
        if (n == 0)
            break;
        done += (int)n;
    }
    if (done < amount) {  // SQLite wants the rest zeroed on a short read.
        memset((char *)buf + done, 0, (size_t)(amount - done));
        return SQLITE_IOERR_SHORT_READ;
    }
    return SQLITE_OK;
}

static int kvWrite(sqlite3_file *f, const void *buf, int amount, sqlite3_int64 offset)
{
    KvfsFile *k = (KvfsFile *)f;
    if (lseek(k->fd, (off_t)offset, SEEK_SET) != (off_t)offset) {
        appLog("kvfs: lseek for write at %lld failed in %s (errno %d)", (long long)offset, k->path, errno);
        return SQLITE_IOERR_WRITE;
    }
    int done = 0;
    while (done < amount) {
        ssize_t n = write(k->fd, (const char *)buf + done, (size_t)(amount - done));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            appLog("kvfs: write %d at %lld failed in %s (errno %d)", amount, (long long)offset, k->path, errno);
            return errno == ENOSPC ? SQLITE_FULL : SQLITE_IOERR_WRITE;
        }
        done += (int)n;
    }
    if (offset + amount > k->size)
        k->size = offset + amount;
    return SQLITE_OK;
}

static int kvTruncate(sqlite3_file *f, sqlite3_int64 size)
{
    KvfsFile *k = (KvfsFile *)f;
    if (ftruncate(k->fd, (off_t)size) == 0) {
        k->size = size;
        return SQLITE_OK;
    }
    appLog("kvfs: truncate to %lld failed in %s (errno %d)", (long long)size, k->path, errno);
    return SQLITE_IOERR_TRUNCATE;
}

static int kvSync(sqlite3_file *f, int flags)
{
    (void)flags;
    KvfsFile *k = (KvfsFile *)f;
    if (fsync(k->fd) == 0)
        return SQLITE_OK;
    appLog("kvfs: sync failed in %s (errno %d)", k->path, errno);
    return SQLITE_IOERR_FSYNC;
}

static int kvFileSize(sqlite3_file *f, sqlite3_int64 *size)
{
    KvfsFile *k = (KvfsFile *)f;
    struct stat st;
    if (fstat(k->fd, &st) != 0) {
        appLog("kvfs: fstat failed in %s (errno %d)", k->path, errno);
        return SQLITE_IOERR_FSTAT;
    }
    k->size = (sqlite3_int64)st.st_size;
    *size = k->size;
    return SQLITE_OK;
}

static int kvLock(sqlite3_file *f, int level)
{
    (void)f;
    (void)level;
    return SQLITE_OK;
}

static int kvCheckReserved(sqlite3_file *f, int *out)
{
    (void)f;
    *out = 0;
    return SQLITE_OK;
}

static int kvFileControl(sqlite3_file *f, int op, void *arg)
{
    (void)f;
    (void)op;
    (void)arg;
    return SQLITE_NOTFOUND;
}

static int kvSectorSize(sqlite3_file *f)
{
    (void)f;
    return KVFS_SECTOR;
}

static int kvDeviceCharacteristics(sqlite3_file *f)
{
    (void)f;
    return 0;
}

static const sqlite3_io_methods IO = {
    .iVersion = 1,
    .xClose = kvClose,
    .xRead = kvRead,
    .xWrite = kvWrite,
    .xTruncate = kvTruncate,
    .xSync = kvSync,
    .xFileSize = kvFileSize,
    .xLock = kvLock,
    .xUnlock = kvLock,
    .xCheckReservedLock = kvCheckReserved,
    .xFileControl = kvFileControl,
    .xSectorSize = kvSectorSize,
    .xDeviceCharacteristics = kvDeviceCharacteristics,
};

static int kvOpen(sqlite3_vfs *vfs, const char *name, sqlite3_file *f, int flags, int *out_flags)
{
    (void)vfs;
    KvfsFile *k = (KvfsFile *)f;
    memset(k, 0, sizeof(*k));
    k->fd = -1;
    if (!name)  // Temporary files are kept in memory (SQLITE_TEMP_STORE=3); none should come.
        return SQLITE_CANTOPEN;
    snprintf(k->path, sizeof(k->path), "%s", name);
    int mode = (flags & SQLITE_OPEN_READWRITE) ? O_RDWR : O_RDONLY;
    if (flags & SQLITE_OPEN_CREATE)
        mode |= O_CREAT;
    if (flags & SQLITE_OPEN_EXCLUSIVE)
        mode |= O_EXCL;
    k->fd = open(name, mode, 0644);
    if (k->fd < 0) {
        appLog("kvfs: open %s (flags 0x%x) failed (errno %d)", name, (unsigned)flags, errno);
        return SQLITE_CANTOPEN;
    }
    k->delete_on_close = (flags & SQLITE_OPEN_DELETEONCLOSE) != 0;
    struct stat st;
    k->size = fstat(k->fd, &st) == 0 ? (sqlite3_int64)st.st_size : 0;
    k->base.pMethods = &IO;
    if (out_flags)
        *out_flags = flags;
    return SQLITE_OK;
}

static int kvDelete(sqlite3_vfs *vfs, const char *name, int sync_dir)
{
    (void)vfs;
    (void)sync_dir;
    if (remove(name) == 0 || errno == ENOENT)
        return SQLITE_OK;
    appLog("kvfs: delete %s failed (errno %d)", name, errno);
    return SQLITE_IOERR_DELETE;
}

static int kvAccess(sqlite3_vfs *vfs, const char *name, int flags, int *out)
{
    (void)vfs;
    (void)flags;
    struct stat st;
    *out = stat(name, &st) == 0;
    return SQLITE_OK;
}

static int kvFullPathname(sqlite3_vfs *vfs, const char *name, int size, char *out)
{
    (void)vfs;
    if ((int)strlen(name) >= size)
        return SQLITE_CANTOPEN;
    snprintf(out, (size_t)size, "%s", name);
    return SQLITE_OK;
}

static int kvRandomness(sqlite3_vfs *vfs, int size, char *out)
{
    (void)vfs;
    for (int i = 0; i < size; i++)
        out[i] = (char)(rand() & 0xFF);
    return size;
}

static int kvSleep(sqlite3_vfs *vfs, int micros)
{
    (void)vfs;
    struct timespec ts = {micros / 1000000, (long)(micros % 1000000) * 1000};
    nanosleep(&ts, NULL);
    return micros;
}

static int kvCurrentTime(sqlite3_vfs *vfs, double *out)
{
    (void)vfs;
    *out = 2440587.5 + (double)time(NULL) / 86400.0;  // Julian day.
    return SQLITE_OK;
}

static int kvLastError(sqlite3_vfs *vfs, int size, char *out)
{
    (void)vfs;
    if (size > 0)
        out[0] = 0;
    return errno;
}

static sqlite3_vfs VFS = {
    .iVersion = 1,
    .szOsFile = sizeof(KvfsFile),
    .mxPathname = KVFS_PATH_MAX,
    .zName = KVFS_NAME,
    .xOpen = kvOpen,
    .xDelete = kvDelete,
    .xAccess = kvAccess,
    .xFullPathname = kvFullPathname,
    .xRandomness = kvRandomness,
    .xSleep = kvSleep,
    .xCurrentTime = kvCurrentTime,
    .xGetLastError = kvLastError,
};

int kvfsRegister(void)
{
    return sqlite3_vfs_register(&VFS, 1);
}

// SQLite built with SQLITE_OS_OTHER asks the app for these.
int sqlite3_os_init(void)
{
    return kvfsRegister();
}

int sqlite3_os_end(void)
{
    return SQLITE_OK;
}
