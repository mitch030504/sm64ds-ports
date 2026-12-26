/* port/android/native/sdl/SDL.h -- the few names of SDL2 that host.c and x86/launcher/winlibs.c use for sound, on Android: sound.c has the functions, on AAudio. A PC uses the real SDL2. */
#ifndef PORT_SDL_H
#define PORT_SDL_H
#include <stdint.h>
typedef uint8_t Uint8; typedef uint16_t Uint16; typedef int16_t Sint16; typedef uint32_t Uint32;
typedef Uint32 SDL_AudioDeviceID; typedef Uint16 SDL_AudioFormat; typedef void (*SDL_AudioCallback)(void *user, Uint8 *to, int n);
typedef struct SDL_AudioSpec { int freq; SDL_AudioFormat format; Uint8 channels, silence; Uint16 samples, padding; Uint32 size; SDL_AudioCallback callback; void *userdata; } SDL_AudioSpec;
enum { AUDIO_S16LSB = 0x8010, SDL_INIT_AUDIO = 0x10, SDL_MIX_MAXVOLUME = 128 };
#define SDL_HINT_NO_SIGNAL_HANDLERS ""
#define SDL_SetHint(name, value) ((void)0)
#define SDL_InitSubSystem(what) 0
const char *SDL_GetError(void);
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *name, int capture, const SDL_AudioSpec *want, SDL_AudioSpec *have, int allow);
void SDL_CloseAudioDevice(SDL_AudioDeviceID i), SDL_PauseAudioDevice(SDL_AudioDeviceID i, int off), SDL_LockAudioDevice(SDL_AudioDeviceID i), SDL_UnlockAudioDevice(SDL_AudioDeviceID i);
int SDL_QueueAudio(SDL_AudioDeviceID i, const void *p, Uint32 n), SDL_GetNumAudioDevices(int capture);
Uint32 SDL_GetQueuedAudioSize(SDL_AudioDeviceID i);
const char *SDL_GetAudioDeviceName(int i, int capture);
void SDL_MixAudioFormat(Uint8 *to, const Uint8 *from, SDL_AudioFormat format, Uint32 n, int volume);
#endif
