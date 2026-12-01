// HTTP(S) with libcurl, for the sync server and GitHub's update check. A client
// keeps its connection between requests. One thread uses a client at a time.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NET_USER_AGENT "KaiCards/" KAICARDS_VERSION " (+https://github.com/mizuiroame/kaicards)"
#define NET_ERROR_MAX 128

// Starts sockets and curl. False if the network can't be used. Each user
// (a sync, the update check) starts it; it stops after the last one's netExit.
// Main thread only.
bool netInit(void);
void netExit(void);

typedef struct NetClient NetClient;

NetClient *netClientOpen(void);
void netClientClose(NetClient *c);

typedef struct {
    const char *url;
    const char *header;           // One more header ("name: value"), or NULL.
    const void *post;             // POSTs these bytes; NULL for a GET.
    size_t post_size;
    const volatile bool *cancel;  // Stops the transfer when it becomes true; may be NULL.
    volatile float *progress;     // What's been sent of post, 0 to 1; may be NULL.
    long timeout_s;               // For the whole transfer; 0: as long as data keeps coming.
    long stall_s;                 // Gives up with no data after this; 0: the usual.
    bool accept_json;
    bool any_certificate;         // Takes any https certificate (the sync server's check is off).
} NetRequest;

// Takes a piece of the answer. False stops the transfer, which then counts as fine.
typedef bool (*NetSink)(const void *data, size_t size, void *user);

// What went wrong with a request, in the steps a connection takes.
typedef enum {
    NET_OK,           // An answer came (see the status for what it says).
    NET_NO_NAME,      // The address's name couldn't be looked up.
    NET_NO_CONNECT,   // Nothing took the connection at that address and port.
    NET_TIMEOUT,      // No answer in time.
    NET_SECURE,       // The https handshake failed.
    NET_CERTIFICATE,  // The server's certificate isn't trusted.
    NET_STATUS,       // It answered, with a status other than 2xx.
    NET_OTHER,
} NetProblem;

// True for a 2xx answer. status is the HTTP status, 0 without an answer. problem may be NULL.
bool netFetch(NetClient *c, const NetRequest *request, NetSink sink, void *user, long *status, NetProblem *problem,
              char *error, size_t error_size);

typedef struct {
    char *data;  // NUL-terminated; free with netResponseFree.
    size_t size;
    long status;
    NetProblem problem;
    char error[NET_ERROR_MAX];
} NetResponse;

// The whole answer, up to max_bytes (more fails).
bool netFetchText(NetClient *c, const NetRequest *request, size_t max_bytes, NetResponse *out);
void netResponseFree(NetResponse *r);
