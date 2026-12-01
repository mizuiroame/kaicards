// The whole collection as an Anki file (schema 11), for a full upload: the
// server opens it, checks it and keeps it in place of what it had.
#pragma once

#include <stdbool.h>

#include "collection.h"
#include "syncstore.h"

// Writes it at path. marks gets what the file says of itself (as it will be at the server). False if it couldn't.
bool syncFileWrite(Collection *col, const char *path, SyncMarks *marks, const volatile bool *cancel);
