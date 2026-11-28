// SQLite's files on the console: a small VFS over plain open/read/write/lseek,
// which libnx's SD card driver has, instead of SQLite's own Unix layer (it
// needs file locks, mmap and /dev/urandom, which the console doesn't give).
// SQLite is built with SQLITE_OS_OTHER, so this VFS is the only one, on the
// PC tests too. There are no locks: KaiCards opens a database from one thread
// at a time.
#pragma once

#include <stdbool.h>

// Registers the VFS as SQLite's default (sqlite3_os_init calls it).
int kvfsRegister(void);
