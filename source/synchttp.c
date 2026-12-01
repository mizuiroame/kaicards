// SPDX-License-Identifier: AGPL-3.0-or-later
#include "synchttp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <zstd.h>

#include "syncaddr.h"
#include "util.h"
#ifdef __SWITCH__
#include <switch.h>
#endif

#define PROTOCOL 11
#define CLIENT_NAME "kaicards," KAICARDS_VERSION ",switch2"
#define STALL_S 120L        // The server checks a whole collection before it answers an upload.
#define ABORT_TIMEOUT_S 5L
#define SESSION_MAX 12
#define COMPRESSION 3
#define WINDOW_LOG_MAX 25  // zstd may ask for 32 MB to decompress, not more.

struct SyncHttp {
    NetClient *net;
    char address[SYNC_ADDRESS_MAX];
    char header[SYNC_KEY_MAX + 256];
    bool any_certificate;
    const volatile bool *cancel;
    volatile float *progress;
};

// A name for this sync, so the server tells it from another at the same time.
static void newSession(char *out, size_t size)
{
    unsigned value;
#ifdef __SWITCH__
    randomGet(&value, sizeof(value));
#else
    value = (unsigned)rand() ^ (unsigned)time(NULL);
#endif
    snprintf(out, size, "%08x", value);
}

bool syncKeyOk(const char *key)
{
    for (const char *s = key; *s; s++)
        if ((unsigned char)*s <= ' ' || *s == '"' || *s == '\\' || (unsigned char)*s >= 0x7f)
            return false;
    return true;
}

SyncHttp *syncHttpOpen(const char *address, const char *key, bool check_certificate, const volatile bool *cancel)
{
    // As built in, not only when typed: nothing may ever send requests to AnkiWeb.
    char again[SYNC_ADDRESS_MAX];
    if (syncAddressRead(address, again, sizeof(again)) != SYNC_ADDRESS_OK)
        return NULL;
    if (!syncKeyOk(key))
        return NULL;
    SyncHttp *h = calloc(1, sizeof(*h));
    if (!h)
        return NULL;
    char session[SESSION_MAX];
    newSession(session, sizeof(session));
    snprintf(h->address, sizeof(h->address), "%s", again);
    snprintf(h->header, sizeof(h->header), "anki-sync: {\"v\":%d,\"k\":\"%s\",\"c\":\"" CLIENT_NAME "\",\"s\":\"%s\"}",
             PROTOCOL, key, session);
    h->any_certificate = !check_certificate;
    h->cancel = cancel;
    h->net = netClientOpen();
    if (!h->net) {
        free(h);
        return NULL;
    }
    return h;
}

void syncHttpClose(SyncHttp *h)
{
    if (!h)
        return;
    netClientClose(h->net);
    utilWipe(h->header, sizeof(h->header));
    free(h);
}

void syncHttpProgress(SyncHttp *h, volatile float *progress)
{
    h->progress = progress;
}

typedef struct {
    ZSTD_DStream *zstd;
    char *data;
    size_t size, cap, max;
    bool failed, complete;
} Inflate;

static bool room(Inflate *in, size_t more)
{
    if (in->size + more + 1 <= in->cap)
        return true;
    size_t cap = (in->size + more + 1) * 2;
    char *grown = realloc(in->data, cap);
    if (!grown)
        return false;
    in->data = grown;
    in->cap = cap;
    return true;
}

static bool onAnswer(const void *data, size_t size, void *user)
{
    Inflate *in = user;
    ZSTD_inBuffer from = {data, size, 0};
    while (from.pos < from.size) {
        size_t step = ZSTD_DStreamOutSize();
        if (in->size > in->max || !room(in, step)) {
            in->failed = true;
            return false;
        }
        ZSTD_outBuffer to = {in->data + in->size, step, 0};
        size_t left = ZSTD_decompressStream(in->zstd, &to, &from);
        in->size += to.pos;
        in->data[in->size] = 0;
        if (ZSTD_isError(left)) {
            in->failed = true;  // An error's text isn't compressed: its status is what's kept.
            return false;
        }
        in->complete = left == 0;
    }
    // What the last piece still holds back.
    for (;;) {
        size_t step = ZSTD_DStreamOutSize();
        if (in->complete || in->size > in->max || !room(in, step))
            return true;
        ZSTD_outBuffer to = {in->data + in->size, step, 0};
        size_t left = ZSTD_decompressStream(in->zstd, &to, &from);
        in->size += to.pos;
        in->data[in->size] = 0;
        if (ZSTD_isError(left) || to.pos < to.size) {
            in->complete = left == 0;
            return true;
        }
        in->complete = left == 0;
    }
}

static bool post(SyncHttp *h, const char *method, const void *packed, size_t packed_size, const volatile bool *cancel,
                 long timeout_s, size_t max, SyncReply *reply)
{
    char url[SYNC_ADDRESS_MAX + 64];
    snprintf(url, sizeof(url), "%s%s", h->address, method);
    Inflate in = {.zstd = ZSTD_createDStream(), .max = max};
    if (!in.zstd)
        return false;
    ZSTD_initDStream(in.zstd);
    ZSTD_DCtx_setParameter(in.zstd, ZSTD_d_windowLogMax, WINDOW_LOG_MAX);
    NetRequest request = {.url = url,
                          .header = h->header,
                          .post = packed,
                          .post_size = packed_size,
                          .cancel = cancel,
                          .progress = h->progress,
                          .timeout_s = timeout_s,
                          .stall_s = STALL_S,
                          .any_certificate = h->any_certificate};
    bool ok = netFetch(h->net, &request, onAnswer, &in, &reply->status, &reply->problem, reply->error,
                       sizeof(reply->error));
    ZSTD_freeDStream(in.zstd);
    if (ok && (in.failed || !in.complete)) {  // Not a sync server, or cut short.
        snprintf(reply->error, sizeof(reply->error), "The answer isn't a sync server's");
        reply->problem = NET_OTHER;
        ok = false;
    }
    if (!ok) {
        free(in.data);
        return false;
    }
    reply->data = in.data;
    reply->size = in.size;
    return true;
}

static bool postPacked(SyncHttp *h, const char *method, const void *body, size_t size, size_t max, SyncReply *reply)
{
    memset(reply, 0, sizeof(*reply));
    reply->problem = NET_OTHER;
    size_t bound = ZSTD_compressBound(size);
    void *packed = malloc(bound);
    size_t n = packed ? ZSTD_compress(packed, bound, body, size, COMPRESSION) : 0;
    bool ok = packed && !ZSTD_isError(n) && post(h, method, packed, n, h->cancel, 0, max, reply);
    if (packed)
        utilWipe(packed, bound);  // It may hold the password.
    free(packed);
    return ok;
}

bool syncHttpPost(SyncHttp *h, const char *method, const void *body, size_t size, SyncReply *reply)
{
    return postPacked(h, method, body, size, SYNC_ANSWER_MAX, reply);
}

json_t *syncHttpJson(SyncHttp *h, const char *method, const json_t *body, SyncReply *reply)
{
    char *text = body ? json_dumps(body, JSON_COMPACT) : strdup("{}");
    json_t *answer = NULL;
    memset(reply, 0, sizeof(*reply));
    if (text && postPacked(h, method, text, strlen(text), SYNC_JSON_MAX, reply)) {
        answer = json_loadb(reply->data, reply->size, JSON_DECODE_ANY | JSON_ALLOW_NUL, NULL);
        if (!answer) {
            snprintf(reply->error, sizeof(reply->error), "The answer isn't a sync server's");
            reply->problem = NET_OTHER;
        }
    }
    if (text)
        utilWipe(text, strlen(text));
    free(text);
    syncReplyFree(reply);
    return answer;
}

void syncHttpAbort(SyncHttp *h)
{
    char packed[64];
    size_t n = ZSTD_compress(packed, sizeof(packed), "{}", 2, COMPRESSION);
    SyncReply reply = {0};
    if (!ZSTD_isError(n))
        post(h, "sync/abort", packed, n, NULL, ABORT_TIMEOUT_S, SYNC_JSON_MAX, &reply);
    syncReplyFree(&reply);
}

void syncReplyFree(SyncReply *r)
{
    free(r->data);
    r->data = NULL;
    r->size = 0;
}
