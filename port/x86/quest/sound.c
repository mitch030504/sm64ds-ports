/* port/x86/quest/sound.c -- what the game uses of SDL's sound, on Android's AAudio: one device to play (1), what is queued or what a callback gives, and one microphone that calls back (2). 16 bit only, which is all the game has. */
#include "sound.h"
#include <SDL.h>
#include <aaudio/AAudio.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { RING = 1 << 18 };                     /* 1.4 s of stereo at 48 kHz; the game keeps far less waiting */
static struct Dev { AAudioStream *s; SDL_AudioSpec want; int on, lost, open, opening; unsigned backoff, faults; uint64_t retry; } g_dev[3];
static unsigned char g_ring[RING];
static unsigned g_in, g_out;                 /* bytes ever written and taken */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_mic = PTHREAD_MUTEX_INITIALIZER;     /* device state; stream callbacks use only the atomics above */
static uint64_t milliseconds(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }
static void retry_later(struct Dev *d)
{
    const unsigned wait = d->backoff ? d->backoff : 50;
    d->retry = milliseconds() + wait; d->backoff = wait < 500 ? wait * 2 : 1000;
    __atomic_store_n(&d->lost, 1, __ATOMIC_RELEASE);
}
static void retry_reset(struct Dev *d) { d->retry = 0; d->backoff = 0; }

static aaudio_data_callback_result_t data(AAudioStream *s, void *x, void *to, int32_t frames)
{
    (void)s;
    struct Dev *const d = x;
    const unsigned n = (unsigned)frames * d->want.channels * 2;
    if (d == &g_dev[2]) { d->want.callback(d->want.userdata, to, (int)n); return AAUDIO_CALLBACK_RESULT_CONTINUE; }
    pthread_mutex_lock(&g_lock);
    if (d->want.callback) { d->want.callback(d->want.userdata, to, (int)n); pthread_mutex_unlock(&g_lock); return AAUDIO_CALLBACK_RESULT_CONTINUE; }
    const unsigned have = g_in - g_out < n ? g_in - g_out : n, at = g_out % RING, first = have < RING - at ? have : RING - at;
    memcpy(to, g_ring + at, first); memcpy((unsigned char *)to + first, g_ring, have - first);
    g_out += have;
    pthread_mutex_unlock(&g_lock);
    memset((unsigned char *)to + have, 0, n - have);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
static void run(AAudioStream *s, int on) { (on ? AAudioStream_requestStart : AAudioStream_requestStop)(s); }
static void shut(AAudioStream *s) { AAudioStream_close(s); }
static void lost(AAudioStream *s, void *x, aaudio_result_t e)
{
    (void)e; struct Dev *const d = x; const AAudioStream *current = __atomic_load_n(&d->s, __ATOMIC_ACQUIRE);
    if (s && (current == s || (!current && __atomic_load_n(&d->opening, __ATOMIC_ACQUIRE)))) {
        __atomic_add_fetch(&d->faults, 1, __ATOMIC_ACQ_REL); __atomic_store_n(&d->lost, 1, __ATOMIC_RELEASE);
    }
}
static int make(struct Dev *d)
{
    const unsigned faults = __atomic_load_n(&d->faults, __ATOMIC_ACQUIRE);
    __atomic_store_n(&d->opening, 1, __ATOMIC_RELEASE);
    AAudioStreamBuilder *b;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) { __atomic_store_n(&d->opening, 0, __ATOMIC_RELEASE); return SDL_SetError("no AAudio"); }
    AAudioStreamBuilder_setDirection(b, d == &g_dev[2] ? AAUDIO_DIRECTION_INPUT : AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setSampleRate(b, d->want.freq);
    AAudioStreamBuilder_setChannelCount(b, d->want.channels);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(b, data, d);
    AAudioStreamBuilder_setErrorCallback(b, lost, d);
    AAudioStream *s = NULL;
    const aaudio_result_t r = AAudioStreamBuilder_openStream(b, &s);
    AAudioStreamBuilder_delete(b);
    __atomic_store_n(&d->s, s, __ATOMIC_RELEASE); __atomic_store_n(&d->opening, 0, __ATOMIC_RELEASE);
    if (r != AAUDIO_OK) {
        __atomic_store_n(&d->s, NULL, __ATOMIC_RELEASE); if (s) shut(s);
        return SDL_SetError("%s", AAudio_convertResultToText(r));
    }
    if (AAudioStream_getSampleRate(s) != d->want.freq || AAudioStream_getChannelCount(s) != d->want.channels || AAudioStream_getFormat(s) != AAUDIO_FORMAT_PCM_I16) {
        __atomic_store_n(&d->s, NULL, __ATOMIC_RELEASE); shut(s);
        return SDL_SetError("the sound device wants another format");
    }
    __atomic_store_n(&d->lost, 0, __ATOMIC_RELEASE);
    if (faults != __atomic_load_n(&d->faults, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&d->s, NULL, __ATOMIC_RELEASE); shut(s);
        return SDL_SetError("the sound device was lost");
    }
    if (d->on) run(s, 1);
    return 0;
}
static void retry_failed(struct Dev *d)
{
    retry_later(d);
    AAudioStream *s = __atomic_exchange_n(&d->s, NULL, __ATOMIC_ACQ_REL); if (s) shut(s);
}
/* one attempt, with g_mic held; a failed attempt stays lost until a later call */
static void reconnect(struct Dev *d)
{
    AAudioStream *s = __atomic_exchange_n(&d->s, NULL, __ATOMIC_ACQ_REL); if (s) shut(s);
    if (make(d) || __atomic_load_n(&d->lost, __ATOMIC_ACQUIRE)) retry_failed(d); else retry_reset(d);
}
/* the microphone, once the player has said yes: a device that hears nothing until then */
__attribute__((weak)) int xr_may_hear(int ask);
static int g_ask;                            /* which opening the question is for */
static void *hear(void *x)
{
    for (int i = 0; i < 240 && !xr_may_hear(!i); ++i) usleep(500000);
    pthread_mutex_lock(&g_mic);
    if (g_ask == (int)(intptr_t)x && g_dev[2].open && xr_may_hear(0) && !__atomic_load_n(&g_dev[2].s, __ATOMIC_ACQUIRE)) {
        struct Dev *const d = &g_dev[2];
        if (make(d) || __atomic_load_n(&d->lost, __ATOMIC_ACQUIRE)) retry_failed(d); else retry_reset(d);
    }
    pthread_mutex_unlock(&g_mic);
    return NULL;
}
static int make_mic(struct Dev *d)
{
    pthread_t t;
    if (xr_may_hear && xr_may_hear(0)) return make(d);
    if (!xr_may_hear || pthread_create(&t, NULL, hear, (void *)(intptr_t)++g_ask)) return SDL_SetError("no microphone");
    pthread_detach(t);
    return 0;
}
static struct Dev *dev(SDL_AudioDeviceID i)                             /* with g_mic held */
{
    struct Dev *const d = i == 1 || i == 2 ? &g_dev[i] : NULL;
    if (!d || !d->open) return NULL;
    if (__atomic_load_n(&d->lost, __ATOMIC_ACQUIRE)) {
        if (milliseconds() >= d->retry) reconnect(d);
        else { AAudioStream *s = __atomic_exchange_n(&d->s, NULL, __ATOMIC_ACQ_REL); if (s) shut(s); }
    }
    return d;
}

SDL_AudioDeviceID SDL_OpenAudioDevice(const char *name, int capture, const SDL_AudioSpec *want, SDL_AudioSpec *have, int allow)
{
    (void)name; (void)allow;
    if (want->format != AUDIO_S16LSB || (capture && !want->callback)) { SDL_SetError("16 bit only"); return 0; }
    pthread_mutex_lock(&g_mic);
    struct Dev *const d = &g_dev[capture ? 2 : 1];
    if (d->open) { SDL_SetError("open already"); pthread_mutex_unlock(&g_mic); return 0; }
    d->want = *want; d->on = 0; d->open = 1; retry_reset(d);
    __atomic_store_n(&d->lost, 0, __ATOMIC_RELEASE); __atomic_store_n(&d->opening, 0, __ATOMIC_RELEASE);
    if (!capture) g_in = g_out = 0;
    if (capture ? make_mic(d) : make(d)) {
        d->open = 0; retry_reset(d); __atomic_store_n(&d->lost, 0, __ATOMIC_RELEASE);
        pthread_mutex_unlock(&g_mic); return 0;
    }
    if (__atomic_load_n(&d->lost, __ATOMIC_ACQUIRE)) retry_failed(d);
    if (have) *have = *want;
    pthread_mutex_unlock(&g_mic);
    return capture ? 2 : 1;
}
void SDL_CloseAudioDevice(SDL_AudioDeviceID i)
{
    pthread_mutex_lock(&g_mic);
    if (i == 2) ++g_ask;
    struct Dev *const d = i == 1 || i == 2 ? &g_dev[i] : NULL;
    if (d) {
        d->open = 0; d->on = 0; retry_reset(d);
        __atomic_store_n(&d->opening, 0, __ATOMIC_RELEASE); __atomic_store_n(&d->lost, 0, __ATOMIC_RELEASE);
        AAudioStream *s = __atomic_exchange_n(&d->s, NULL, __ATOMIC_ACQ_REL); if (s) shut(s);
    }
    pthread_mutex_unlock(&g_mic);
}
void SDL_PauseAudioDevice(SDL_AudioDeviceID i, int off)
{
    pthread_mutex_lock(&g_mic);
    struct Dev *const d = dev(i);
    if (d && d->on != !off) {
        d->on = !off; AAudioStream *s = __atomic_load_n(&d->s, __ATOMIC_ACQUIRE); if (s) run(s, !off);
    }
    pthread_mutex_unlock(&g_mic);
}
int SDL_QueueAudio(SDL_AudioDeviceID i, const void *p, Uint32 n)
{
    pthread_mutex_lock(&g_mic);
    struct Dev *const d = i == 1 ? dev(i) : NULL;
    if (!d) { pthread_mutex_unlock(&g_mic); return -1; }
    pthread_mutex_lock(&g_lock);
    const int room = RING - (g_in - g_out) >= n;
    if (room) { const unsigned at = g_in % RING, first = n < RING - at ? n : RING - at; memcpy(g_ring + at, p, first); memcpy(g_ring, (const char *)p + first, n - first); g_in += n; }
    pthread_mutex_unlock(&g_lock); pthread_mutex_unlock(&g_mic);
    return room ? 0 : -1;
}
Uint32 SDL_GetQueuedAudioSize(SDL_AudioDeviceID i)
{
    pthread_mutex_lock(&g_mic);
    struct Dev *const d = i == 1 ? dev(i) : NULL;
    if (!d) { pthread_mutex_unlock(&g_mic); return 0; }
    pthread_mutex_lock(&g_lock); const unsigned n = g_in - g_out; pthread_mutex_unlock(&g_lock);
    pthread_mutex_unlock(&g_mic);
    return n;
}
void SDL_LockAudioDevice(SDL_AudioDeviceID i) { if (i == 1) pthread_mutex_lock(&g_lock); }
void SDL_UnlockAudioDevice(SDL_AudioDeviceID i) { if (i == 1) pthread_mutex_unlock(&g_lock); }
int SDL_GetNumAudioDevices(int capture) { (void)capture; return 1; }
const char *SDL_GetAudioDeviceName(int i, int capture) { return i ? NULL : capture ? "Headset microphone" : "Headset"; }
