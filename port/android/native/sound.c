/* port/android/native/sound.c -- what the game and the launcher use of SDL's sound (sdl/SDL.h), on Android's AAudio, and an iPhone's audio units (no microphone there): devices to play, what is queued (1) or what a callback gives, and one microphone that calls back (2). 16 bit only, which is all the game has. */
#include <SDL.h>
#ifdef __APPLE__
#include <AudioToolbox/AudioToolbox.h>
typedef AudioUnit Stream;
#else
#include <aaudio/AAudio.h>
typedef AAudioStream *Stream;
#endif
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static char g_said[200];
const char *SDL_GetError(void) { return g_said; }
static int SDL_SetError(const char *f, ...) { va_list v; va_start(v, f); vsnprintf(g_said, sizeof g_said, f, v); va_end(v); return -1; }

enum { RING = 1 << 18 };                     /* 1.4 s of stereo at 48 kHz; the game keeps far less waiting */
/* 1 plays, 2 is the microphone, 3 and 4 play as well: the launcher's music waits, open, while a video has its sound */
enum { DEVS = 5 };
#define DEV {.lock = PTHREAD_MUTEX_INITIALIZER}
static struct Dev { Stream s; SDL_AudioSpec want; int on, lost, open, opening; unsigned backoff, faults; uint64_t retry; pthread_mutex_t lock; } g_dev[DEVS] = {DEV, DEV, DEV, DEV, DEV};
static pthread_mutex_t g_mic = PTHREAD_MUTEX_INITIALIZER;     /* device state; stream callbacks use only the atomics above */
static int player(SDL_AudioDeviceID i) { return i && i < DEVS && i != 2; }
static unsigned char g_ring[RING];
static unsigned g_in, g_out;                 /* bytes ever written and taken: device 1 only, under its lock */
static uint64_t milliseconds(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }
static void retry_later(struct Dev *d)
{
    const unsigned wait = d->backoff ? d->backoff : 50;
    d->retry = milliseconds() + wait; d->backoff = wait < 500 ? wait * 2 : 1000;
    __atomic_store_n(&d->lost, 1, __ATOMIC_RELEASE);
}
static void retry_reset(struct Dev *d) { d->retry = 0; d->backoff = 0; }

static void fill(struct Dev *d, void *to, unsigned frames)
{
    const unsigned n = frames * d->want.channels * 2;
    if (d == &g_dev[2]) { d->want.callback(d->want.userdata, to, (int)n); return; }
    pthread_mutex_lock(&d->lock);
    if (d->want.callback) { d->want.callback(d->want.userdata, to, (int)n); pthread_mutex_unlock(&d->lock); return; }
    const unsigned have = g_in - g_out < n ? g_in - g_out : n, at = g_out % RING, first = have < RING - at ? have : RING - at;
    memcpy(to, g_ring + at, first); memcpy((unsigned char *)to + first, g_ring, have - first);
    g_out += have;
    pthread_mutex_unlock(&d->lock);
    memset((unsigned char *)to + have, 0, n - have);
}
#ifdef __APPLE__
static OSStatus data(void *x, AudioUnitRenderActionFlags *f, const AudioTimeStamp *t, UInt32 bus, UInt32 frames, AudioBufferList *to) { (void)f; (void)t; (void)bus; fill(x, to->mBuffers[0].mData, frames); return noErr; }
void sound_lost(void)
{
    pthread_mutex_lock(&g_mic);
    for (int i = 1; i < DEVS; ++i) if (g_dev[i].open) { __atomic_add_fetch(&g_dev[i].faults, 1, __ATOMIC_ACQ_REL); __atomic_store_n(&g_dev[i].lost, 1, __ATOMIC_RELEASE); }
    pthread_mutex_unlock(&g_mic);
}
static void run(Stream s, int on) { if (on) AudioOutputUnitStart(s); else AudioOutputUnitStop(s); }
static void shut(Stream s) { AudioOutputUnitStop(s); AudioUnitUninitialize(s); AudioComponentInstanceDispose(s); }
static int make(struct Dev *d)
{
    const unsigned faults = __atomic_load_n(&d->faults, __ATOMIC_ACQUIRE);
    const AudioComponentDescription what = {kAudioUnitType_Output, kAudioUnitSubType_RemoteIO, kAudioUnitManufacturer_Apple, 0, 0};
    const unsigned size = 2u * d->want.channels;
    const AudioStreamBasicDescription form = {d->want.freq, kAudioFormatLinearPCM, kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked, size, 1, size, d->want.channels, 16, 0};
    const AURenderCallbackStruct from = {data, d};
    const AudioComponent c = AudioComponentFindNext(NULL, &what);
    Stream s = NULL;
#if TARGET_OS_SIMULATOR
    if (getenv("NO_SOUND")) return SDL_SetError("no sound in this test");        /* some rented Macs: iOS ends any app there that opens it */
#endif
    if (!c || AudioComponentInstanceNew(c, &s)) { return SDL_SetError("no sound device"); }
    OSStatus r = AudioUnitSetProperty(s, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &form, sizeof form);
    if (!r) r = AudioUnitSetProperty(s, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &from, sizeof from);
    if (!r) r = AudioUnitInitialize(s);
    if (r) { shut(s); return SDL_SetError("the sound device says %d", (int)r); }
    __atomic_store_n(&d->s, s, __ATOMIC_RELEASE);
    if (faults == __atomic_load_n(&d->faults, __ATOMIC_ACQUIRE)) __atomic_store_n(&d->lost, 0, __ATOMIC_RELEASE);
    if (d->on) run(s, 1);
    return 0;
}
#else
static aaudio_data_callback_result_t data(AAudioStream *s, void *x, void *to, int32_t frames) { (void)s; fill(x, to, (unsigned)frames); return AAUDIO_CALLBACK_RESULT_CONTINUE; }
static void run(Stream s, int on) { (on ? AAudioStream_requestStart : AAudioStream_requestStop)(s); }        /* requestPause is for playing only */
static void shut(Stream s) { AAudioStream_close(s); }
static void lost(AAudioStream *s, void *x, aaudio_result_t e)
{
    (void)e; struct Dev *const d = x; const Stream current = __atomic_load_n(&d->s, __ATOMIC_ACQUIRE);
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
    Stream s = NULL;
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
#endif
static void retry_failed(struct Dev *d)
{
    retry_later(d);
    Stream s = __atomic_exchange_n(&d->s, NULL, __ATOMIC_ACQ_REL); if (s) shut(s);
}
/* one attempt, with g_mic held; a failed attempt stays lost until a later call */
static void reconnect(struct Dev *d)
{
    Stream s = __atomic_exchange_n(&d->s, NULL, __ATOMIC_ACQ_REL); if (s) shut(s);
    if (make(d) || __atomic_load_n(&d->lost, __ATOMIC_ACQUIRE)) retry_failed(d); else retry_reset(d);
}
/* the microphone, once the player has said yes: a device that hears nothing until then. shortcut: nobody asks yet (host_may_hear), Tango has switched voice chat off since 1.3 */
#ifdef __APPLE__
static int (*const host_may_hear)(int ask) = NULL;                                   /* no microphone there */
#else
__attribute__((weak)) int host_may_hear(int ask);
#endif
static int g_ask;                            /* which opening the question is for */
static void *hear(void *x)
{
    for (int i = 0; i < 240 && !host_may_hear(!i); ++i) usleep(500000);
    pthread_mutex_lock(&g_mic);
    if (g_ask == (int)(intptr_t)x && g_dev[2].open && host_may_hear(0) && !__atomic_load_n(&g_dev[2].s, __ATOMIC_ACQUIRE)) {
        struct Dev *const d = &g_dev[2];
        if (make(d) || __atomic_load_n(&d->lost, __ATOMIC_ACQUIRE)) retry_failed(d); else retry_reset(d);
    }
    pthread_mutex_unlock(&g_mic);
    return NULL;
}
static int make_mic(struct Dev *d)
{
    pthread_t t;
    if (host_may_hear && host_may_hear(0)) return make(d);
    if (!host_may_hear || pthread_create(&t, NULL, hear, (void *)(intptr_t)++g_ask)) return SDL_SetError("no microphone");
    pthread_detach(t);
    return 0;
}
static struct Dev *dev(SDL_AudioDeviceID i)                             /* with g_mic held */
{
    struct Dev *const d = i && i < DEVS ? &g_dev[i] : NULL;
    if (!d || !d->open) return NULL;
    if (__atomic_load_n(&d->lost, __ATOMIC_ACQUIRE)) {
        if (milliseconds() >= d->retry) reconnect(d);
        else { Stream s = __atomic_exchange_n(&d->s, NULL, __ATOMIC_ACQ_REL); if (s) shut(s); }
    }
    return d;
}

SDL_AudioDeviceID SDL_OpenAudioDevice(const char *name, int capture, const SDL_AudioSpec *want, SDL_AudioSpec *have, int allow)
{
    (void)name; (void)allow;
    if (want->format != AUDIO_S16LSB || (capture && !want->callback)) { SDL_SetError("16 bit only"); return 0; }
    pthread_mutex_lock(&g_mic);
    SDL_AudioDeviceID i = capture ? 2 : 1;
    if (want->callback) while (!capture && i < DEVS - 1 && g_dev[i].open) i += i == 1 ? 2 : 1;
    struct Dev *const d = &g_dev[i];
    if (d->open) { SDL_SetError("open already"); pthread_mutex_unlock(&g_mic); return 0; }
    d->want = *want; d->on = 0; d->open = 1; retry_reset(d);
    __atomic_store_n(&d->lost, 0, __ATOMIC_RELEASE); __atomic_store_n(&d->opening, 0, __ATOMIC_RELEASE);
    if (i == 1) g_in = g_out = 0;
    if (capture ? make_mic(d) : make(d)) {
        d->open = 0; retry_reset(d); __atomic_store_n(&d->lost, 0, __ATOMIC_RELEASE);
        pthread_mutex_unlock(&g_mic); return 0;
    }
    if (__atomic_load_n(&d->lost, __ATOMIC_ACQUIRE)) retry_failed(d);
    if (have) *have = *want;
    pthread_mutex_unlock(&g_mic);
    return i;
}
void SDL_CloseAudioDevice(SDL_AudioDeviceID i)
{
    pthread_mutex_lock(&g_mic);
    if (i == 2) ++g_ask;
    struct Dev *const d = i && i < DEVS ? &g_dev[i] : NULL;
    if (d) {
        d->open = 0; d->on = 0; retry_reset(d);
        __atomic_store_n(&d->opening, 0, __ATOMIC_RELEASE); __atomic_store_n(&d->lost, 0, __ATOMIC_RELEASE);
        Stream s = __atomic_exchange_n(&d->s, NULL, __ATOMIC_ACQ_REL); if (s) shut(s);
    }
    pthread_mutex_unlock(&g_mic);
}
void SDL_PauseAudioDevice(SDL_AudioDeviceID i, int off)
{
    pthread_mutex_lock(&g_mic);
    struct Dev *const d = dev(i);
    if (d && d->on != !off) {
        d->on = !off; Stream s = __atomic_load_n(&d->s, __ATOMIC_ACQUIRE); if (s) run(s, !off);
    }
    pthread_mutex_unlock(&g_mic);
}
int SDL_QueueAudio(SDL_AudioDeviceID i, const void *p, Uint32 n)
{
    pthread_mutex_lock(&g_mic);
    struct Dev *const d = i == 1 ? dev(i) : NULL;
    if (!d) { pthread_mutex_unlock(&g_mic); return -1; }
    pthread_mutex_lock(&d->lock);
    const int room = RING - (g_in - g_out) >= n;
    if (room) { const unsigned at = g_in % RING, first = n < RING - at ? n : RING - at; memcpy(g_ring + at, p, first); memcpy(g_ring, (const char *)p + first, n - first); g_in += n; }
    pthread_mutex_unlock(&d->lock); pthread_mutex_unlock(&g_mic);
    return room ? 0 : -1;
}
Uint32 SDL_GetQueuedAudioSize(SDL_AudioDeviceID i)
{
    pthread_mutex_lock(&g_mic);
    struct Dev *const d = i == 1 ? dev(i) : NULL;
    if (!d) { pthread_mutex_unlock(&g_mic); return 0; }
    pthread_mutex_lock(&d->lock); const unsigned n = g_in - g_out; pthread_mutex_unlock(&d->lock);
    pthread_mutex_unlock(&g_mic);
    return n;
}
void SDL_LockAudioDevice(SDL_AudioDeviceID i) { if (player(i)) pthread_mutex_lock(&g_dev[i].lock); }
void SDL_UnlockAudioDevice(SDL_AudioDeviceID i) { if (player(i)) pthread_mutex_unlock(&g_dev[i].lock); }
int SDL_GetNumAudioDevices(int capture) { (void)capture; return 1; }
const char *SDL_GetAudioDeviceName(int i, int capture) { return i ? NULL : capture ? "Microphone" : "Speaker"; }
void SDL_MixAudioFormat(Uint8 *to, const Uint8 *from, SDL_AudioFormat format, Uint32 n, int volume)
{
    (void)format;                            /* winlibs.c opens 16 bit only */
    Sint16 *const t = (Sint16 *)to;
    const Sint16 *const f = (const Sint16 *)from;
    for (Uint32 i = 0; i < n / 2; ++i) { const int v = t[i] + f[i] * volume / SDL_MIX_MAXVOLUME; t[i] = (Sint16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
}
