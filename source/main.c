// SPDX-License-Identifier: AGPL-3.0-or-later
// KaiCards: flashcards for Switch 2 homebrew (kaiHEN + libounce), with Anki's
// decks and scheduling. The screens are drawn with the GPU; cards with MuPDF.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <switch.h>

#include "app.h"
#include "approot.h"
#include "buttons.h"
#include "cardview.h"
#include "font.h"
#include "font_bold_ttf.h"
#include "font_regular_ttf.h"
#include "gfx.h"
#include "input.h"
#include "lang.h"
#include "sound.h"
#include "sysinfo.h"
#include "ui.h"

#define SCREEN_W 1280
#define SCREEN_H 720
#define PANEL_W 1920  // In case the touch panel reports its own resolution.


static char g_folder[APPROOT_PATH_MAX];

static uint64_t nowNs(void)
{
    return armTicksToNs(armGetSystemTick());
}

static void readTouch(App *app, uint64_t now)
{
    static bool full_hd;  // Seen coordinates beyond 1280x720: scale them down.
    HidTouchScreenState state = {0};
    bool touching = hidGetTouchScreenStates(&state, 1) > 0 && state.count > 0;
    int x = touching ? (int)state.touches[0].x : 0, y = touching ? (int)state.touches[0].y : 0;
    if (x >= SCREEN_W || y >= SCREEN_H)
        full_hd = true;
    if (full_hd) {
        x = x * SCREEN_W / PANEL_W;
        y = y * SCREEN_W / PANEL_W;
    }
    appHandleTouch(app, touching, x, y, now);
}

static void runLoop(App *app)
{
    PadState pad;
    padInitializeDefault(&pad);
    hidInitializeTouchScreen();
    InputRepeat repeat;
    inputRepeatInit(&repeat, BUTTONS_REPEATING | HidNpadButton_Left | HidNpadButton_Right | HidNpadButton_StickRLeft |
                                 HidNpadButton_StickRRight);
    while (!app->quit && appletMainLoop()) {
        padUpdate(&pad);
        uint64_t now = nowNs();
        uint64_t pressed = inputRepeatUpdate(&repeat, padGetButtonsDown(&pad), padGetButtons(&pad), now);
        // The right stick's sides as the d-pad's; its up and down page and scroll on their own.
        pressed = buttonsRightStickAsDpad(pressed, HidNpadButton_StickRLeft | HidNpadButton_StickRRight);
        appHandleButtons(app, pressed, now);
        readTouch(app, now);
        appUpdate(app, now);
        sysinfoGet(&app->sys, now);
        gfxBegin();
        uiDraw(app, now);
        gfxEnd();
    }
}

// Cards' fonts: KaiCards' Noto Sans, and the console's Japanese, Chinese and Korean.
static void giveCardsFonts(void)
{
    static const PlSharedFontType TYPES[4] = {PlSharedFontType_Standard, PlSharedFontType_ChineseSimplified,
                                              PlSharedFontType_ChineseTraditional, PlSharedFontType_KO};
    CardFont fonts[CARD_FONT_COUNT] = {
        [CARD_FONT_SANS] = {font_regular_ttf, font_regular_ttf_size},
        [CARD_FONT_SANS_BOLD] = {font_bold_ttf, font_bold_ttf_size},
    };
    if (fontFallbackCount() > 0) {
        for (int i = 0; i < 4; i++) {
            PlFontData font;
            if (R_SUCCEEDED(plGetSharedFontByType(&font, TYPES[i])) && font.address && font.size > 0)
                fonts[CARD_FONT_JAPANESE + i] = (CardFont){font.address, font.size};
        }
    }
    cardviewSetFonts(fonts);
}

// Shows why KaiCards can't start on libnx's text console until + is pressed,
// and writes it to error.txt in KaiCards' folder.
static void startupError(const char *message)
{
    char path[APPROOT_PATH_MAX + 16];
    snprintf(path, sizeof(path), "%s/error.txt", g_folder);
    FILE *f = fopen(path, "w");
    if (f) {
        fprintf(f, "%s\n", message);
        fclose(f);
    }
    consoleInit(NULL);
    printf("\n  %s\n\n  Press + to exit.\n", message);
    PadState pad;
    padInitializeDefault(&pad);
    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
            break;
        consoleUpdate(NULL);
    }
    consoleExit(NULL);
}

int main(int argc, char **argv)
{
    appRootFolder(argc > 0 ? argv[0] : NULL, "kaicards", g_folder, sizeof(g_folder));
    appRootMakeFolder(g_folder);
    srand((unsigned)time(NULL));
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);

    if (!gfxInit()) {
        startupError("KaiCards could not start drawing (the GPU or its window).");
        return 1;
    }
    if (!fontInit()) {
        gfxExit();
        startupError("KaiCards could not load its fonts.");
        return 1;
    }
    giveCardsFonts();
    sysinfoInit();
    bool sound = soundInit();  // Without it, cards are shown without their sounds.
    static App app;
    appInit(&app, g_folder);
    appStartUpdates(&app, argc > 0 ? argv[0] : NULL);
    if (!sound)
        appNotice(&app, 2, T("The console's sound couldn't start: cards' sounds won't play."));

    appSyncAtStart(&app);

    runLoop(&app);

    appFree(&app);
    appStopUpdates();  // Its download cancelled, its thread joined.
    soundExit();
    cardviewExit();
    sysinfoExit();
    fontExit();
    gfxExit();
    return 0;
}
