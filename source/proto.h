// A small protocol buffers reader, for the few messages in Anki's newer
// files (note types, templates, the media list). Pure.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint8_t *data;
    size_t size, at;
} ProtoReader;

typedef struct {
    uint32_t number;
    int wire;              // 0 varint, 1 fixed64, 2 bytes, 5 fixed32.
    uint64_t value;        // Varints and fixed ones.
    const uint8_t *bytes;  // Wire type 2.
    size_t length;
} ProtoField;

void protoInit(ProtoReader *r, const void *data, size_t size);
// The next field; false at the end or on bad data.
bool protoNext(ProtoReader *r, ProtoField *f);
// The first string field of that number in a message, copied (NUL-terminated, malloc'd), or NULL.
char *protoString(const void *data, size_t size, uint32_t number);
// The first varint field of that number, or fallback.
uint64_t protoVarint(const void *data, size_t size, uint32_t number, uint64_t fallback);
