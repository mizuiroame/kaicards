// A card's sound read whole into memory, ready for the console's output:
// stereo 16-bit at the output's rate. MP3 (dr_mp3), Ogg Vorbis (stb_vorbis)
// and WAV (dr_wav), all public domain, as in KaiPlayer. Cards' sounds are a
// few seconds, so there's no streaming. Pure, tested on the PC.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SOUNDCLIP_MAX_SECONDS 600  // Longer files are cut here.

typedef struct {
    int16_t *samples;  // Interleaved left, right.
    size_t frames;
} SoundClip;

// Reads path (by its extension) at out_rate. False if it can't be read or isn't one of the three kinds.
bool soundClipLoad(const char *path, uint32_t out_rate, SoundClip *out);
void soundClipFree(SoundClip *clip);
// True for an extension soundClipLoad reads ("mp3", "ogg", "wav"; any case).
bool soundClipKnown(const char *path);
