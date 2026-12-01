// Requests to an Anki sync server (sync protocol 11): bodies and answers
// compressed with zstd, who asks in an "anki-sync" header.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include <jansson.h>

#include "net.h"

#define SYNC_KEY_MAX 128
#define SYNC_JSON_MAX (64u * 1024 * 1024)     // An answer, decompressed: 250 notes at most in one;
#define SYNC_ANSWER_MAX (128u * 1024 * 1024)  // a zip of media, whose biggest file is 100 MB.

typedef struct SyncHttp SyncHttp;

typedef struct {
    char *data;  // Decompressed and NUL-terminated; syncReplyFree it.
    size_t size;
    long status;
    NetProblem problem;
    char error[NET_ERROR_MAX];
} SyncReply;

// Whether a token can go in a header (and a line of sync.txt): printable ASCII, no quotes.
bool syncKeyOk(const char *key);

// address ends in '/' (syncAddressRead). key: the server's token, "" to sign in.
SyncHttp *syncHttpOpen(const char *address, const char *key, bool check_certificate, const volatile bool *cancel);
void syncHttpClose(SyncHttp *h);
// How much of a large body has been sent, 0 to 1; may be NULL.
void syncHttpProgress(SyncHttp *h, volatile float *progress);
// POSTs body to method ("sync/meta"). True for a 200.
bool syncHttpPost(SyncHttp *h, const char *method, const void *body, size_t size, SyncReply *reply);
// The same with JSON both ways. NULL if it failed (reply->error); reply's data isn't kept. body NULL sends "{}".
json_t *syncHttpJson(SyncHttp *h, const char *method, const json_t *body, SyncReply *reply);
// Tells the server to forget the sync under way; works after a cancel too.
void syncHttpAbort(SyncHttp *h);
void syncReplyFree(SyncReply *r);
