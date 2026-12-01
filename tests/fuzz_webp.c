// Random damage to WebP pictures, decoded as cardview.c does, with libwebp
// itself built under the sanitizers: make fuzzwebp (a few minutes, not part of run).
//   fuzz_webp SECONDS
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <webp/decode.h>
#include <webp/encode.h>

#define SEEDS 24
#define SIDE_MAX 96
#define PIXELS_MAX (16LL * 1000 * 1000)

static uint64_t g_seed = 88172645463325252ull;

static uint32_t next(void)
{
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 7;
    g_seed ^= g_seed << 17;
    return (uint32_t)(g_seed >> 16);
}

static size_t damage(unsigned char *d, size_t n)
{
    int changes = 1 + (int)(next() % 12);
    for (int i = 0; i < changes; i++)
        d[12 + next() % (n - 12)] = next() % 4 ? (unsigned char)next() : (unsigned char)(next() % 2 ? 0xff : 0);
    return next() % 8 ? n : 12 + next() % (n - 12);
}

// A made-up picture, as noise or as bands, lossless or lossy: kinds that use the decoder's different parts.
static size_t seedPicture(int kind, uint8_t **out)
{
    static uint8_t rgba[SIDE_MAX * SIDE_MAX * 4];
    int w = 1 + (int)(next() % SIDE_MAX), h = 1 + (int)(next() % SIDE_MAX);
    for (int i = 0; i < w * h * 4; i++)
        rgba[i] = kind % 3 ? (uint8_t)((i / 4 % w) * 7 + (i / 4 / w) * 3 + i % 4 * 40) : (uint8_t)next();
    return kind % 2 ? WebPEncodeRGBA(rgba, w, h, w * 4, (float)(10 + kind * 3), out)
                    : WebPEncodeLosslessRGBA(rgba, w, h, w * 4, out);
}

static bool decode(const uint8_t *data, size_t size)
{
    WebPBitstreamFeatures info;
    if (WebPGetFeatures(data, size, &info) != VP8_STATUS_OK || info.has_animation ||
        (long long)info.width * info.height > PIXELS_MAX)
        return false;
    int w, h;
    uint8_t *rgba = WebPDecodeRGBA(data, size, &w, &h);
    WebPFree(rgba);
    return rgba != NULL;
}

int main(int argc, char **argv)
{
    uint8_t *seeds[SEEDS];
    size_t sizes[SEEDS];
    for (int i = 0; i < SEEDS; i++) {
        sizes[i] = seedPicture(i, &seeds[i]);
        if (sizes[i] < 20 || !decode(seeds[i], sizes[i]))
            return 1;
    }
    long runs = 0, read = 0;
    time_t end = time(NULL) + (argc > 1 ? atoi(argv[1]) : 10);
    while (time(NULL) < end) {
        for (int i = 0; i < 200; i++, runs++) {
            int k = (int)(next() % SEEDS);
            uint8_t *copy = malloc(sizes[k]);
            memcpy(copy, seeds[k], sizes[k]);
            size_t size = damage(copy, sizes[k]);
            uint8_t *exact = malloc(size);  // Its own block, so reading past its end is seen.
            memcpy(exact, copy, size);
            free(copy);
            read += decode(exact, size);
            free(exact);
        }
    }
    for (int i = 0; i < SEEDS; i++)
        WebPFree(seeds[i]);
    printf("%ld damaged pictures, %ld still read, no memory errors\n", runs, read);
    return 0;
}
