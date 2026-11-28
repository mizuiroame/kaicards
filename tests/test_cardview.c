// Cards drawn by MuPDF: something is drawn, night mode turns the text light,
// pictures come from the media folder. The drawings are kept in
// build/cards/*.ppm to look at.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "cardview.h"
#include "check.h"
#include "soundclip.h"

static void *readAll(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *data = malloc((size_t)n);
    if (data && fread(data, 1, (size_t)n, f) != (size_t)n) {
        free(data);
        data = NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return data;
}

static void writePpm(const char *path, const CardImage *img)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", img->width, img->height);
    for (int i = 0; i < img->width * img->height; i++) {
        uint32_t p = img->pixels[i];
        unsigned char rgb[3] = {p & 0xFF, (p >> 8) & 0xFF, (p >> 16) & 0xFF};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

// How many pixels are near color (0xRRGGBB).
static int pixelsNear(const CardImage *img, unsigned r, unsigned g, unsigned b)
{
    int n = 0;
    for (int i = 0; i < img->width * img->height; i++) {
        uint32_t p = img->pixels[i];
        int dr = (int)(p & 0xFF) - (int)r, dg = (int)((p >> 8) & 0xFF) - (int)g, db = (int)((p >> 16) & 0xFF) - (int)b;
        n += dr * dr + dg * dg + db * db < 900;
    }
    return n;
}

void testCardview(void)
{
    size_t reg_size = 0, bold_size = 0;
    void *reg = readAll("../../data/font_regular.ttf", &reg_size), *bold = readAll("../../data/font_bold.ttf", &bold_size);
    CHECK(reg && bold);
    CardFont fonts[CARD_FONT_COUNT] = {{reg, reg_size}, {bold, bold_size}};
    cardviewSetFonts(fonts);
    mkdir("cards", 0777);
    // A picture in a media folder of its own (the blue PNG the fixtures use is made here too).
    mkdir("cards/media", 0777);
    FILE *png = fopen("cards/media/0123456789abcdef.png", "wb");
    static const unsigned char PNG_RED_4x4[] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00,
        0x00, 0x04, 0x00, 0x00, 0x00, 0x04, 0x08, 0x02, 0x00, 0x00, 0x00, 0x26, 0x93, 0x09, 0x29, 0x00, 0x00, 0x00,
        0x10, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0x00, 0x47, 0x0C, 0xC4, 0x71, 0x00, 0xAE,
        0x93, 0x0F, 0xF1, 0xD0, 0x5F, 0x23, 0x9E, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60,
        0x82};
    if (png) {
        fwrite(PNG_RED_4x4, 1, sizeof(PNG_RED_4x4), png);
        fclose(png);
    }
    const char *css = ".card { font-family: arial; font-size: 20px; text-align: center; color: black;"
                      " background-color: white; }";
    CardRender r = {
        .html = "Hola <b>mundo</b><hr id=answer>Hello <i>world</i> <ruby>日本<rt>にほん</rt></ruby>"
                "<br><img src=\"0123456789abcdef.png\" style=\"width:80px\">",
        .css = css,
        .card_ord = 0,
        .night = false,
        .media_dir = "cards/media",
        .width = 900,
        .scale = 1.5f,
        .max_height = 2000,
        .background = 0xFFFFFFFFu,
    };
    CardImage day, night;
    char error[256];
    CHECK(cardviewRender(&r, &day, error, sizeof(error)));
    if (!day.pixels)
        fprintf(stderr, "card: %s\n", error);
    if (day.pixels) {
        writePpm("cards/day.ppm", &day);
        CHECK(day.width == 900 && day.height > 60 && day.height == day.content_height);
        CHECK(pixelsNear(&day, 0, 0, 0) > 100);    // Black text on white.
        CHECK(pixelsNear(&day, 255, 0, 0) > 100);  // The red picture.
    }
    r.night = true;
    r.background = 0xFF211C1Cu;  // COLOR_SURFACE
    CHECK(cardviewRender(&r, &night, error, sizeof(error)));
    if (night.pixels) {
        writePpm("cards/night.ppm", &night);
        CHECK(pixelsNear(&night, 0xE8, 0xE8, 0xEE) > 100);  // Light text in night mode.
        CHECK(pixelsNear(&night, 0, 0, 0) < 20);
    }
    // A long card is cut at max_height and says how long it is.
    char longer[20000] = "";
    for (int i = 0; i < 200; i++)
        strcat(longer, "line of text<br>");
    r.html = longer;
    r.max_height = 500;
    CardImage cut;
    CHECK(cardviewRender(&r, &cut, error, sizeof(error)) && cut.height == 500 && cut.content_height > 500);
    cardImageFree(&day);
    cardImageFree(&night);
    cardImageFree(&cut);
    cardviewExit();
    free(reg);
    free(bold);

    // Sounds: the fixtures' tone (WAV) read at 48 kHz, stereo.
    SoundClip clip;
    CHECK(soundClipKnown("x.MP3") && soundClipKnown("a.ogg") && !soundClipKnown("a.m4a"));
    FILE *wav = fopen("cards/tone.wav", "wb");
    if (wav) {
        // 0.1 s of a 22050 Hz mono square wave.
        unsigned frames = 2205, data = frames * 2;
        unsigned char header[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1,
                                    0, 1, 0, 0x22, 0x56, 0, 0, 0x44, 0xAC, 0, 0, 2, 0, 16, 0, 'd', 'a', 't', 'a'};
        unsigned riff = 36 + data;
        memcpy(header + 4, &riff, 4);
        memcpy(header + 40, &data, 4);
        fwrite(header, 1, 44, wav);
        for (unsigned i = 0; i < frames; i++) {
            short s = (i / 25) % 2 ? 8000 : -8000;
            fwrite(&s, 2, 1, wav);
        }
        fclose(wav);
    }
    CHECK(soundClipLoad("cards/tone.wav", 48000, &clip));
    CHECK(clip.frames >= 4790 && clip.frames <= 4810);
    CHECK(clip.samples && clip.samples[0] == clip.samples[1]);  // Mono on both sides.
    soundClipFree(&clip);
    CHECK(!soundClipLoad("cards/missing.mp3", 48000, &clip));
}
