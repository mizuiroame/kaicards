// Draws the first cards of a deck, question and answer, as KaiCards would
// (night mode, 1080p): to look at a real deck's templates on the PC.
//   run from tests/build: ./cardshot <deck.apkg> <out folder> [cards] [CJK font]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "apkg.h"
#include "cardview.h"
#include "collection.h"
#include "sqlite3.h"
#include "template.h"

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

static Collection g_col;

static bool lookup(void *user, const char *name, char *path, size_t size)
{
    (void)user;
    char full[1024];
    if (!colMediaPath(&g_col, name, full, sizeof(full)))
        return false;
    size_t len = strlen(full);
    if (len > 5 && strcmp(full + len - 5, ".webp") == 0) {
        char png[1100];
        snprintf(png, sizeof(png), "%s.png", full);
        if (!cardviewWebpToPng(full, png))
            return false;
        snprintf(full, sizeof(full), "%s", png);
    }
    snprintf(path, size, "%s", full + strlen(g_col.media) + 1);
    return true;
}

static void save(const char *path, const CardImage *img)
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

int main(int argc, char **argv)
{
    if (argc < 3)
        return 2;
    int count = argc > 3 ? atoi(argv[3]) : 4;
    size_t a, b, c = 0;
    void *reg = readAll("../../data/font_regular.ttf", &a), *bold = readAll("../../data/font_bold.ttf", &b);
    void *cjk = argc > 4 ? readAll(argv[4], &c) : NULL;
    CardFont fonts[CARD_FONT_COUNT] = {{reg, a}, {bold, b}, {cjk, cjk ? c : 0}};
    cardviewSetFonts(fonts);
    mkdir(argv[2], 0777);
    system("rm -rf /tmp/kaicards_shot && mkdir -p /tmp/kaicards_shot");
    if (!colOpen(&g_col, "/tmp/kaicards_shot"))
        return 1;
    ImportResult r;
    if (!importPackage(&g_col, argv[1], NULL, NULL, &r)) {
        printf("import: %s\n", r.error);
        return 1;
    }
    sqlite3_stmt *st = colPrepare(&g_col, "SELECT id FROM cards ORDER BY due, id LIMIT ?");
    sqlite3_bind_int(st, 1, count);
    int i = 0;
    while (sqlite3_step(st) == SQLITE_ROW) {
        Card card;
        Note note;
        Notetype nt;
        Deck deck;
        if (!colCardGet(&g_col, sqlite3_column_int64(st, 0), &card) || !colNoteGet(&g_col, card.nid, &note) ||
            !colNotetypeGet(&g_col, note.mid, &nt))
            continue;
        colDeckGet(&g_col, card.did, &deck);
        for (int side = 0; side < 2; side++) {
            CardContext ctx = {&nt, note.flds, note.tags, deck.name, card.ord, NULL};
            RenderedSide rs;
            if (!(side ? templateAnswer(&ctx, &rs) : templateQuestion(&ctx, &rs)))
                continue;
            char *html = templateResolveMedia(rs.html, lookup, NULL);
            char *imported = templateInlineImports(nt.css, lookup, NULL, g_col.media);
            char *css = templateResolveCssUrls(imported, lookup, NULL);
            free(imported);
            printf("card %d %s: %d sounds, html %zu bytes%s\n", i, side ? "answer" : "question", rs.sound_count,
                   strlen(rs.html), strstr(nt.css, "@font-face") ? " (CSS has @font-face)" : "");
            CardRender cr = {html, css, nt.kind == NOTETYPE_CLOZE ? 0 : card.ord, true, g_col.media, 1350,
                             1848.0f / 1232.0f, 4000, 0xFF211C1Cu, side == 1};  // 900 CSS pixels wide, as KaiCards lays cards out.
            CardImage img;
            char err[256];
            if (cardviewRender(&cr, &img, err, sizeof(err))) {
                char path[512];
                snprintf(path, sizeof(path), "%s/card%d-%s.ppm", argv[2], i, side ? "a" : "q");
                save(path, &img);
                cardImageFree(&img);
            } else {
                printf("  render failed: %s\n", err);
            }
            free(html);
            free(css);
            templateFreeSide(&rs);
        }
        notetypeFree(&nt);
        noteFree(&note);
        i++;
    }
    sqlite3_finalize(st);
    colClose(&g_col);
    return 0;
}
