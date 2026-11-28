// SPDX-License-Identifier: AGPL-3.0-or-later
// The audout loop, as KaiPlayer's player.c: three buffers in turn, filled from the clip playing.
#include "sound.h"

#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include <switch.h>

#include "soundclip.h"

#define BUFFER_COUNT 3
#define BUFFER_FRAMES 2048
#define BUFFER_BYTES (BUFFER_FRAMES * 2 * sizeof(s16))
#define BUFFER_ALIGN 0x1000
#define THREAD_STACK_SIZE 0x20000
#define THREAD_PRIORITY 0x2B
#define IDLE_SLEEP_NS 10000000ull
#define WAIT_TIMEOUT_NS 50000000ull

static Thread g_thread;
static Mutex g_lock;
static volatile bool g_running, g_started;
static AudioOutBuffer g_buffers[BUFFER_COUNT];
static bool g_queued[BUFFER_COUNT];
static u32 g_rate;

static char g_paths[SOUND_QUEUE_MAX][SOUND_PATH_MAX];  // Waiting, under g_lock.
static int g_count, g_next;
static unsigned g_generation, g_playing_generation;
static SoundClip g_clip;  // The audio thread's only.
static size_t g_at;

// The next clip to play, loaded; false if none waits.
static bool loadNext(void)
{
    char path[SOUND_PATH_MAX];
    for (;;) {
        mutexLock(&g_lock);
        bool any = g_next < g_count;
        if (any)
            snprintf(path, sizeof(path), "%s", g_paths[g_next++]);
        g_playing_generation = g_generation;
        mutexUnlock(&g_lock);
        if (!any)
            return false;
        soundClipFree(&g_clip);
        g_at = 0;
        if (soundClipLoad(path, g_rate, &g_clip))
            return true;
    }
}

static bool fill(AudioOutBuffer *b)
{
    s16 *out = b->buffer;
    size_t done = 0;
    while (done < BUFFER_FRAMES) {
        if (g_at >= g_clip.frames && !loadNext())
            break;
        size_t n = g_clip.frames - g_at;
        if (n > BUFFER_FRAMES - done)
            n = BUFFER_FRAMES - done;
        memcpy(out + done * 2, g_clip.samples + g_at * 2, n * 2 * sizeof(s16));
        g_at += n;
        done += n;
    }
    if (done == 0)
        return false;
    memset(out + done * 2, 0, (BUFFER_FRAMES - done) * 2 * sizeof(s16));
    b->data_size = BUFFER_BYTES;
    b->data_offset = 0;
    return true;
}

static void threadMain(void *arg)
{
    (void)arg;
    while (g_running) {
        mutexLock(&g_lock);
        bool changed = g_generation != g_playing_generation;
        mutexUnlock(&g_lock);
        if (changed) {  // A new card: what was playing stops.
            soundClipFree(&g_clip);
            g_at = 0;
            mutexLock(&g_lock);
            g_playing_generation = g_generation;
            mutexUnlock(&g_lock);
        }
        bool any_queued = false;
        for (int i = 0; i < BUFFER_COUNT; i++) {
            if (!g_queued[i] && fill(&g_buffers[i]) && R_SUCCEEDED(audoutAppendAudioOutBuffer(&g_buffers[i])))
                g_queued[i] = true;
            any_queued |= g_queued[i];
        }
        if (!any_queued) {
            svcSleepThread(IDLE_SLEEP_NS);
            continue;
        }
        AudioOutBuffer *released = NULL;
        u32 count = 0;
        if (R_SUCCEEDED(audoutWaitPlayFinish(&released, &count, WAIT_TIMEOUT_NS)) && count)
            for (int i = 0; i < BUFFER_COUNT; i++)
                if (released == &g_buffers[i])
                    g_queued[i] = false;
    }
}

bool soundInit(void)
{
    mutexInit(&g_lock);
    if (R_FAILED(audoutInitialize()))
        return false;
    bool ok = audoutGetChannelCount() == 2 && audoutGetPcmFormat() == PcmFormat_Int16;
    for (int i = 0; ok && i < BUFFER_COUNT; i++) {
        void *memory = memalign(BUFFER_ALIGN, BUFFER_BYTES);
        ok = memory != NULL;
        if (ok) {
            memset(memory, 0, BUFFER_BYTES);
            g_buffers[i] = (AudioOutBuffer){.buffer = memory, .buffer_size = BUFFER_BYTES, .data_size = BUFFER_BYTES};
        }
    }
    ok = ok && R_SUCCEEDED(audoutStartAudioOut());
    g_rate = audoutGetSampleRate();
    g_running = ok;
    ok = ok && R_SUCCEEDED(threadCreate(&g_thread, threadMain, NULL, NULL, THREAD_STACK_SIZE, THREAD_PRIORITY, -2)) &&
         R_SUCCEEDED(threadStart(&g_thread));
    if (!ok) {
        g_running = false;
        for (int i = 0; i < BUFFER_COUNT; i++) {
            free(g_buffers[i].buffer);
            g_buffers[i].buffer = NULL;
        }
        audoutExit();
        return false;
    }
    g_started = true;
    return true;
}

void soundExit(void)
{
    if (!g_started)
        return;
    g_running = false;
    threadWaitForExit(&g_thread);
    threadClose(&g_thread);
    audoutStopAudioOut();
    bool flushed;
    audoutFlushAudioOutBuffers(&flushed);
    for (int i = 0; i < BUFFER_COUNT; i++) {
        free(g_buffers[i].buffer);
        g_buffers[i].buffer = NULL;
    }
    audoutExit();
    soundClipFree(&g_clip);
    g_started = false;
}

void soundPlay(const char paths[][SOUND_PATH_MAX], int count)
{
    if (!g_started)
        return;
    mutexLock(&g_lock);
    g_count = count < SOUND_QUEUE_MAX ? count : SOUND_QUEUE_MAX;
    for (int i = 0; i < g_count; i++)
        snprintf(g_paths[i], SOUND_PATH_MAX, "%s", paths[i]);
    g_next = 0;
    g_generation++;
    mutexUnlock(&g_lock);
}

void soundStop(void)
{
    soundPlay(NULL, 0);
}

bool soundBusy(void)
{
    if (!g_started)
        return false;
    mutexLock(&g_lock);
    bool busy = g_next < g_count || g_clip.frames > g_at;
    mutexUnlock(&g_lock);
    return busy;
}
