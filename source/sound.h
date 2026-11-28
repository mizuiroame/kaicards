// Playing a card's sounds one after another on the console (audout, from a
// thread of its own). The UI asks and returns at once.
#pragma once

#include <stdbool.h>

#define SOUND_QUEUE_MAX 16
#define SOUND_PATH_MAX 700

bool soundInit(void);
void soundExit(void);
// Stops what's playing and plays these files in turn.
void soundPlay(const char paths[][SOUND_PATH_MAX], int count);
void soundStop(void);
// Something is playing or waiting to.
bool soundBusy(void);
