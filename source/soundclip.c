// SPDX-License-Identifier: AGPL-3.0-or-later
#include "soundclip.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "codecs_config.h"
#include "dr_mp3.h"
#include "dr_wav.h"

extern int stb_vorbis_decode_filename(const char *filename, int *channels, int *sample_rate, short **output);

static const char *extensionOf(const char *path)
{
    const char *dot = strrchr(path, '.');
    return dot ? dot + 1 : "";
}

bool soundClipKnown(const char *path)
{
    const char *ext = extensionOf(path);
    return !strcasecmp(ext, "mp3") || !strcasecmp(ext, "ogg") || !strcasecmp(ext, "wav");
}

// Interleaved float frames (channels of them) to stereo 16-bit at out_rate, by linear interpolation.
static bool convert(const float *in, size_t frames, unsigned channels, uint32_t rate, uint32_t out_rate, SoundClip *out)
{
    if (!frames || !channels || !rate || !out_rate)
        return false;
    if (frames > (size_t)rate * SOUNDCLIP_MAX_SECONDS)
        frames = (size_t)rate * SOUNDCLIP_MAX_SECONDS;
    size_t out_frames = (size_t)((double)frames * out_rate / rate);
    out->samples = malloc((out_frames + 1) * 2 * sizeof(int16_t));
    if (!out->samples)
        return false;
    double step = (double)rate / out_rate;
    for (size_t i = 0; i < out_frames; i++) {
        double pos = (double)i * step;
        size_t a = (size_t)pos;
        size_t b = a + 1 < frames ? a + 1 : a;
        float t = (float)(pos - (double)a);
        for (unsigned c = 0; c < 2; c++) {
            unsigned ch = c < channels ? c : 0;  // Mono plays on both sides.
            float v = in[a * channels + ch] * (1.0f - t) + in[b * channels + ch] * t;
            v = v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
            out->samples[i * 2 + c] = (int16_t)(v * 32767.0f);
        }
    }
    out->frames = out_frames;
    return true;
}

bool soundClipLoad(const char *path, uint32_t out_rate, SoundClip *out)
{
    memset(out, 0, sizeof(*out));
    const char *ext = extensionOf(path);
    float *pcm = NULL;
    unsigned channels = 0, rate = 0;
    size_t frames = 0;
    if (!strcasecmp(ext, "mp3")) {
        drmp3_config config;
        drmp3_uint64 count = 0;
        pcm = drmp3_open_file_and_read_pcm_frames_f32(path, &config, &count, NULL);
        channels = config.channels;
        rate = config.sampleRate;
        frames = (size_t)count;
        bool ok = pcm && convert(pcm, frames, channels, rate, out_rate, out);
        drmp3_free(pcm, NULL);
        return ok;
    }
    if (!strcasecmp(ext, "wav")) {
        drwav_uint64 count = 0;
        pcm = drwav_open_file_and_read_pcm_frames_f32(path, &channels, &rate, &count, NULL);
        frames = (size_t)count;
        bool ok = pcm && convert(pcm, frames, channels, rate, out_rate, out);
        drwav_free(pcm, NULL);
        return ok;
    }
    if (!strcasecmp(ext, "ogg")) {
        short *shorts = NULL;
        int ch = 0, r = 0;
        int count = stb_vorbis_decode_filename(path, &ch, &r, &shorts);
        if (count <= 0 || ch <= 0 || !shorts) {
            free(shorts);
            return false;
        }
        size_t n = (size_t)count * (size_t)ch;
        pcm = malloc(n * sizeof(float));
        bool ok = pcm != NULL;
        for (size_t i = 0; ok && i < n; i++)
            pcm[i] = (float)shorts[i] / 32768.0f;
        free(shorts);
        ok = ok && convert(pcm, (size_t)count, (unsigned)ch, (uint32_t)r, out_rate, out);
        free(pcm);
        return ok;
    }
    return false;
}

void soundClipFree(SoundClip *clip)
{
    free(clip->samples);
    clip->samples = NULL;
    clip->frames = 0;
}
