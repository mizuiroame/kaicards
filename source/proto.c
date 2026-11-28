// SPDX-License-Identifier: AGPL-3.0-or-later
#include "proto.h"

#include <stdlib.h>
#include <string.h>

void protoInit(ProtoReader *r, const void *data, size_t size)
{
    r->data = data;
    r->size = data ? size : 0;
    r->at = 0;
}

static bool readVarint(ProtoReader *r, uint64_t *out)
{
    uint64_t v = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        if (r->at >= r->size)
            return false;
        uint8_t b = r->data[r->at++];
        v |= (uint64_t)(b & 0x7F) << shift;
        if (!(b & 0x80)) {
            *out = v;
            return true;
        }
    }
    return false;
}

bool protoNext(ProtoReader *r, ProtoField *f)
{
    uint64_t key;
    if (r->at >= r->size || !readVarint(r, &key))
        return false;
    memset(f, 0, sizeof(*f));
    f->number = (uint32_t)(key >> 3);
    f->wire = (int)(key & 7);
    switch (f->wire) {
    case 0:
        return readVarint(r, &f->value);
    case 1:
        if (r->size - r->at < 8)
            return false;
        for (int i = 0; i < 8; i++)
            f->value |= (uint64_t)r->data[r->at + (size_t)i] << (8 * i);
        r->at += 8;
        return true;
    case 2: {
        uint64_t len;
        if (!readVarint(r, &len) || len > r->size - r->at)
            return false;
        f->bytes = r->data + r->at;
        f->length = (size_t)len;
        r->at += (size_t)len;
        return true;
    }
    case 5:
        if (r->size - r->at < 4)
            return false;
        for (int i = 0; i < 4; i++)
            f->value |= (uint64_t)r->data[r->at + (size_t)i] << (8 * i);
        r->at += 4;
        return true;
    default:
        return false;
    }
}

char *protoString(const void *data, size_t size, uint32_t number)
{
    ProtoReader r;
    ProtoField f;
    protoInit(&r, data, size);
    while (protoNext(&r, &f)) {
        if (f.number == number && f.wire == 2) {
            char *out = malloc(f.length + 1);
            if (out) {
                memcpy(out, f.bytes, f.length);
                out[f.length] = 0;
            }
            return out;
        }
    }
    return NULL;
}

uint64_t protoVarint(const void *data, size_t size, uint32_t number, uint64_t fallback)
{
    ProtoReader r;
    ProtoField f;
    protoInit(&r, data, size);
    while (protoNext(&r, &f))
        if (f.number == number && f.wire == 0)
            return f.value;
    return fallback;
}
