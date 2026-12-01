// SHA-1 (FIPS 180-4): the sync protocol names media files' contents, and Anki's
// notes their first field, by it. Not for anything that must be secure.
#pragma once

#include <stddef.h>
#include <stdint.h>

#define SHA1_HEX_SIZE 41  // 40 digits and the NUL.

typedef struct {
    uint32_t state[5];
    uint64_t length;
    uint8_t block[64];
    size_t used;
} Sha1;

void sha1Init(Sha1 *s);
void sha1Add(Sha1 *s, const void *data, size_t size);
void sha1Finish(Sha1 *s, uint8_t digest[20]);
void sha1Hex(const uint8_t digest[20], char out[SHA1_HEX_SIZE]);
