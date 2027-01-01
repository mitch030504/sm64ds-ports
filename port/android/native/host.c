/* port/android/native/host.c -- the phone as the program's window, keys, pads, sound and microphone.
   X86_SIZE=1280x720 keeps all of it out: win_ui.c's window that nobody sees. */
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#ifndef __APPLE__
#include <sys/resource.h>
#include <sys/syscall.h>
#endif
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <SDL.h>
#include "driver.h"
#include "host.h"
#include "picture.h"
#include "testaid.h"
#include "touch.h"
#include "run.h"
#include "host_x86.h"

#ifdef X86_MOVES
w2c_sm64 g_inst;                                  /* host_start */
#else
w2c_sm64 g_inst = {{(uint8_t *)X86_AT, 1ull << 32}};
#endif
int g_trace;

/* ---------------------------------------------------------------- what the shared files ask for (host.h) */
void host_log(const char *f, ...) { va_list v; va_start(v, f); vfprintf(stderr, f, v); va_end(v); }
void host_exit(int code) { host_audio_stop(); pic_stop(); fflush(NULL); _exit(code); }
void host_fatal(const char *f, ...) { va_list v; va_start(v, f); fprintf(stderr, "\n[host] fatal: "); vfprintf(stderr, f, v); fputc('\n', stderr); va_end(v); fflush(NULL); _exit(71); }
uint64_t host_clock_ns(int real) { struct timespec t; clock_gettime(real ? CLOCK_REALTIME : CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
void host_sleep_ns(uint64_t ns) { struct timespec t = {(time_t)(ns / 1000000000u), (long)(ns % 1000000000u)}; while (nanosleep(&t, &t) && errno == EINTR) { } }
int host_turbo(void) { return 0; }
uint64_t host_now_ns(void) { return host_clock_ns(0); }

/* before the program sees its environment */
void host_start(void)
{
#ifdef X86_MOVES
    g_inst = (w2c_sm64){{(uint8_t *)X86_AT, 1ull << 32}};
#endif
    if (!host_on()) return;
    two_start();
    setenv("SM64DS_PAD_BACKEND", "xinput", 0);        /* the SDL inside the program wants a real Windows */
    setenv("SM64DS_IP_MT", "0", 0);                   /* the pictures between two ticks come through draw_game.c's hooks */
    setenv("SM64DS_PRESENTER", "0", 0);
    setenv("SM64DS_INTERP_FORCE_FIT", "1", 0);        /* never "too slow for pictures between": after a few late ticks the program made none at all. draw_game.c makes fewer */
    char root[4200]; snprintf(root, sizeof root, "Z:%s", win_dir); setenv("SM64DS_ASSET_ROOT", root, 0);
#ifndef HOST_WINDOW                                       /* a PC begins with Tango's own settings */
    if (access("settings.json", F_OK)) {              /* the first start; from then on the settings page has the word. A finger is the stylus: the pointer stays free */
        FILE *f = fopen("settings.json", "w");
        if (f) { fputs("{\n  \"FrameRate\": 60,\n  \"SmoothMotion\": true,\n  \"RenderScale\": 3,\n  \"MinigameHiRes\": 1,\n  \"MouseCapture\": false\n}\n", f); fclose(f); }
    }
#endif
    aid_init();
}

/* ---------------------------------------------------------------- the window (win_ui.c asks) */
static int g_open;
#ifdef HOST_WINDOW
#include "../../linux/window.h"
#endif
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;     /* all of the state below; never held while anything else is waited for */
static struct { u32 m, w, l; } g_q[512]; static u32 g_in, g_out;
static u8 g_key[256]; static u32 g_buttons;                 /* held down; the mouse's as MK_* */
static HostPad g_pad[2];
static volatile int g_state, g_away; static int g_x, g_y;
static u32 xy(void) { return ((u32)g_x & 0xFFFF) | (u32)g_y << 16; }
static void post(u32 m, u32 w, u32 l) { if (g_in - g_out < 512) { g_q[g_in & 511].m = m; g_q[g_in & 511].w = w; g_q[g_in++ & 511].l = l; } }
/* The game looks 30 times a second, some menus once a picture: what was only touched stays down for two of either. g_since: when each key, mouse button (1, 2, 4) and pad button (256 on) went down, in ms */
enum { TOUCHED = 70 };
static uint32_t g_since[256 + 16], g_look, g_look_then[256 + 16], g_made_then[256 + 16];
static uint32_t ms(void) { return (uint32_t)(host_clock_ns(0) / 1000000) | 1; }
static int touched(u32 what)
{
    const uint32_t t = ms() - g_since[what];
    return g_since[what] && (t < TOUCHED || g_look - g_look_then[what] < 2 || (t < 1000 && pic_made() - g_made_then[what] < 2));      /* a menu can take longer than TOUCHED for a picture */
}
static void touch(u32 what) { g_since[what] = ms(); g_look_then[what] = g_look; g_made_then[what] = pic_made(); }
static void flag(int bit, int on) { if (on) __atomic_or_fetch(&g_state, bit, __ATOMIC_RELAXED); else __atomic_and_fetch(&g_state, ~bit, __ATOMIC_RELAXED); }

void host_post(uint32_t m, uint32_t w, uint32_t l) { pthread_mutex_lock(&g_lock); post(m, w, l); pthread_mutex_unlock(&g_lock); }
void host_pad(int from, const HostPad *p) { 
    pthread_mutex_lock(&g_lock);
    for (int b = 0; b < 16; ++b) if (p->buttons & ~g_pad[from != 0].buttons & 1u << b) touch(256 + b);
    g_pad[from != 0] = *p;
    pthread_mutex_unlock(&g_lock);
}
/* What is written. The game's text fields ask once a tick which keys are down: letters that come quicker would melt together or change places, and a phone's keyboard writes whole
   words at once. So each one is a key pressed for long enough, in turn; the same key twice is let go in between. */
static struct { u8 vk, shift; } g_type[256];
static u32 g_type_in, g_type_out, g_type_ms, g_type_look, g_type_now, g_type_last, g_type_shift;
static int writing(void) { return g_state & 4 || (g_state & 10) == 10; }        /* touch.h: in a menu with others the first letter opens the chat */
static void type(u32 vk, u32 shift) { if (g_type_in - g_type_out < 256) { g_type[g_type_in & 255].vk = (u8)vk; g_type[g_type_in++ & 255].shift = (u8)shift; } }
static void type_step(void)
{
    int early = ms() - g_type_ms < 40 || g_look - g_type_look < 2;
    if (g_type_now) {
        if (early) return;
        post(0x101, g_type_now, 0xC0000001u);
        if (g_type_shift) post(0x101, 0x10, 0xC0000001u);
        g_type_last = g_type_now; g_type_now = g_type_shift = 0; g_type_ms = ms(); g_type_look = g_look; early = 1;
    }
    if (g_type_in == g_type_out || (early && g_type[g_type_out & 255].vk == g_type_last)) return;
    g_type_now = g_type[g_type_out & 255].vk; g_type_shift = g_type[g_type_out++ & 255].shift; g_type_ms = ms(); g_type_look = g_look;
    if (g_type_shift) post(0x100, 0x10, 1);
    post(0x100, g_type_now, 1);
}
void host_press(int vk, int down)
{
    if (vk < 1 || vk > 255) return;
    pthread_mutex_lock(&g_lock);
    if (writing() && !g_key[0x11] && !g_key[0x12] && host_vk_letter((u32)vk, 0) && (down || !g_key[vk])) {
        if (down) type((u32)vk, g_key[0x10]);
        pthread_mutex_unlock(&g_lock);
        return;
    }
    const int was = g_key[vk], alt = g_key[0xA4] || g_key[0xA5] || vk == 0xA4 || vk == 0xA5, say = aid_vk_msg(vk);
    if (down || was) {                                      /* a key let go that was never down is not the game's */
        if (down && !was) { touch((u32)vk); touch((u32)say); }
        g_key[vk] = down != 0;
        g_key[say] = (u8)(down || (vk != say && (g_key[0xA0 + (say - 0x10) * 2] || g_key[0xA1 + (say - 0x10) * 2])));      /* Shift is down while either is */
        post(down ? alt ? 0x104 : 0x100 : alt ? 0x105 : 0x101, (u32)say, 1u | (alt ? 1u << 29 : 0) | (!down || was ? 1u << 30 : 0) | (down ? 0 : 1u << 31));
    }
    pthread_mutex_unlock(&g_lock);
}
/* Windows sends letters by the byte in the machine's own code page: what that has not got (above FF) is left out */
void host_letter(uint32_t c)
{
    for (u32 k = 0x20 * 2; c >= 32 && c < 127 && k < 256 * 2; ++k) if (host_vk_letter(k / 2, k & 1) == c) { pthread_mutex_lock(&g_lock); type(k / 2, k & 1); pthread_mutex_unlock(&g_lock); return; }
    if (c > 127 && c < 256) host_post(0x102, c, 1);            /* no key has it */
}
void host_mouse(int x, int y, int button, int down)
{
    pthread_mutex_lock(&g_lock);
    const u32 bit = button == 1 ? 1 : button == 2 ? 2 : button == 4 ? 16 : 0;
    if (x >= 0 && y >= 0) { g_x = x; g_y = y; }
    if (!bit) post(0x200, g_buttons, xy());
    else if (!(g_buttons & bit) != !down) {
        g_buttons ^= bit;
        if (down) touch((u32)button);
        post((button == 1 ? 0x201 : button == 2 ? 0x204 : 0x207) + !down, g_buttons, xy());
    }
    pthread_mutex_unlock(&g_lock);
}
/* may leave the screen: the game puts the pointer back where the drag began, and near an edge there would be no room that way */
void host_mouse_by(int x, int y) { pthread_mutex_lock(&g_lock); g_x += x; g_y += y; post(0x200, g_buttons, xy()); pthread_mutex_unlock(&g_lock); }
u32 host_pointer(void) { pthread_mutex_lock(&g_lock); const u32 at = xy(); pthread_mutex_unlock(&g_lock); return at; }
void host_warp(int x, int y) { pthread_mutex_lock(&g_lock); g_x = x; g_y = y; pthread_mutex_unlock(&g_lock); }
void host_wheel(int steps) { pthread_mutex_lock(&g_lock); post(0x20A, (u32)(steps * 120) << 16 | g_buttons, xy()); pthread_mutex_unlock(&g_lock); }
void host_away(int on)
{
    pthread_mutex_lock(&g_lock);
    if (g_away != on) {
        g_away = on;
        for (int k = 0; on && k < 256; ++k) if (g_key[k]) { g_key[k] = 0; post(0x101, (u32)k, 0xC0000001u); }        /* nothing stays held down */
        if (on && g_buttons & 1) post(0x202, 0, xy());
        if (on && g_buttons & 2) post(0x205, 0, xy());
        if (on) { g_buttons = 0; memset(g_pad, 0, sizeof g_pad); memset(g_since, 0, sizeof g_since); }
        post(0x1C, (u32)!on, 0);                            /* WM_ACTIVATEAPP */
    }
    pthread_mutex_unlock(&g_lock);
#ifdef __ANDROID__
    if (on) gx_vk_keep(0);
#endif
}
void host_quit(void) { host_post(0x10, 0, 0); }
int host_state(void) { return g_state; }
void host_stay(int on) { flag(8, on); }
void host_menu(int on) { flag(2, on); }
void host_typing(int on) { flag(4, on); }
void host_level(int on) { flag(1, on); }
void host_buttons(int on) { flag(32, on); }
#pragma weak host_ask                               /* not there in the test build for a PC */
void host_shake(float strength, float seconds)
{
    char t[32]; snprintf(t, sizeof t, "%d %d", (int)(strength * 255), (int)(seconds * 1000));
    if (&host_ask && host_ask) host_ask("shake ", t);
}
/* Android sees a core that is busy for part of a tick and clocks it low, and then pictures are left out for want of time. So it is told what a tick took (Android 13 and newer). */
#ifdef __APPLE__
void host_worker(void) { }
#else
static int32_t g_worker[8]; static size_t g_workers;
void host_worker(void)                                      /* the calling thread helps with every picture: first in line, as Android's own drawing threads are (some brands do so by themselves), and in what it is told */
{
#ifdef __ANDROID__
    setpriority(PRIO_PROCESS, 0, -10);
#endif
    pthread_mutex_lock(&g_lock); if (g_workers < sizeof g_worker / sizeof *g_worker) g_worker[g_workers++] = (int32_t)syscall(SYS_gettid); pthread_mutex_unlock(&g_lock);
}
#endif
#ifdef __ANDROID__
void host_work(int64_t took, int64_t may)
{
    static void *(*manager)(void), *(*make)(void *, const int32_t *, size_t, int64_t), (*end)(void *), *session;
    static int (*goal)(void *, int64_t), (*report)(void *, int64_t), there; static size_t with; static int64_t now;
    if (!there) {
        there = 1; host_worker();
        manager = (void *(*)(void))dlsym(RTLD_DEFAULT, "APerformanceHint_getManager"); make = (void *(*)(void *, const int32_t *, size_t, int64_t))dlsym(RTLD_DEFAULT, "APerformanceHint_createSession");
        end = (void (*)(void *))dlsym(RTLD_DEFAULT, "APerformanceHint_closeSession"); goal = (int (*)(void *, int64_t))dlsym(RTLD_DEFAULT, "APerformanceHint_updateTargetWorkDuration");
        report = (int (*)(void *, int64_t))dlsym(RTLD_DEFAULT, "APerformanceHint_reportActualWorkDuration");
    }
    if (!manager || !make || !end || !goal || !report || took <= 0 || may <= 0) return;
    if (with != g_workers) {                                /* the helpers come with the first picture that needs them */
        if (session) end(session);
        void *const m = manager();
        with = g_workers; now = may; session = m ? make(m, g_worker, with, may) : NULL;
        host_log("[host] Android %s how long a tick may take\n", session ? "is told" : "does not want to know");
    }
    if (!session) return;
    if (now != may) goal(session, now = may);
    report(session, took);
}
#else
void host_work(int64_t took, int64_t may) { (void)took; (void)may; }
#endif
int host_take(void *to, int w, int h) { return pic_take(to, w, h); }
void host_hold(int on) { flag(16, on); }

/* for the tests' scripts (testaid.c) */
int host_vk_by_name(const char *n)
{
    static const struct { const char *n; int vk; } t[] = {{"Return", 13}, {"Escape", 27}, {"Space", 32}, {"Tab", 9}, {"Backspace", 8}, {"Left", 37}, {"Up", 38}, {"Right", 39}, {"Down", 40},
        {"Left Shift", 0xA0}, {"Left Ctrl", 0xA2}, {"Left Alt", 0xA4}, {"RightMouse", 2}, {"/", 0xBF}};
    int f;
    if (n[0] && !n[1] && ((n[0] >= '0' && n[0] <= '9') || (n[0] >= 'A' && n[0] <= 'Z'))) return n[0];
    if (sscanf(n, "F%d", &f) == 1 && f >= 1 && f <= 12) return 0x6F + f;
    for (size_t i = 0; i < sizeof t / sizeof *t; ++i) if (!strcmp(n, t[i].n)) return t[i].vk;
    return 0;
}

void (*host_leave)(void);
static void ends(void)
{
    host_audio_stop(); pic_stop(); if (win_over) pic_close();
    driver_clean();
#ifdef HOST_WINDOW
    window_close();
#endif
    if (host_leave) host_leave(); }
int host_on(void) { static int on = -1; if (on < 0) on = !getenv("X86_SIZE"); return on; }
int host_open(u32 title, u32 *w, u32 *h)
{
    (void)title;
    int x, y;
    if (!host_on()) return 0;
#ifdef HOST_WINDOW
    const int window = window_open("Super Mario 64 DS", (int)*w, (int)*h);
#endif
    w2c_port_gpu_ready(NULL); driver_tell();
#ifdef HOST_WINDOW
    if (window) { pic_window(&x, &y); pic_surface(&g_open, x, y); }
#endif
    g_open = 1; win_end = ends;
    pic_window(&x, &y); *w = (u32)x; *h = (u32)y;
    return 1;
}
/* the player signs in while the game runs (ios/online.m). The program's own _putenv does it, on a thread of its own: so its C library and Windows both know */
static char g_set[4][700]; static unsigned g_set_in, g_set_out;
void host_variable(const char *s)
{
    pthread_mutex_lock(&g_lock);
    if (g_set_in - g_set_out < 4 && strlen(s) < sizeof *g_set) strcpy(g_set[g_set_in++ & 3], s); else fprintf(stderr, "[host] a variable is lost\n");
    pthread_mutex_unlock(&g_lock);
}
static void variables(void)                                    /* with g_lock */
{
    static u32 f;
    while (g_set_in != g_set_out) {
        const char *s = g_set[g_set_out++ & 3];
        const u32 at = f || (f = x86_named("__putenv")) ? heap_get((u32)strlen(s) + 1) : 0;         /* stays: a few hundred bytes, a few times a session */
        if (at) { strcpy(STR(at), s); win_start(f, at); } else fprintf(stderr, "[host] a variable is not set\n");
    }
}
int host_event(u32 *m, u32 *w, u32 *l)
{
    static int ww, wh;
    int x, y;
    if (!g_open) return 0;
    if (aid_poll(m, w, l)) return 1;
    if (aid_window(&x, &y)) pic_surface(NULL, x, y);
    pic_window(&x, &y);
    if (x != ww || y != wh) { const int first = !ww; ww = x; wh = y; if (!first) { *m = 5; *w = 0; *l = (u32)x | (u32)y << 16; return 1; } }       /* WM_SIZE: turned, folded, split */
    pthread_mutex_lock(&g_lock);
    type_step(); variables();
    int any = g_in != g_out;
    if (any) { const u32 e = g_q[g_out & 511].m, k = g_q[g_out & 511].w; if (e == 0x202 ? touched(1) : e == 0x205 ? touched(2) : !writing() && (e == 0x101 || e == 0x105) && touched(k & 255)) any = 0; }
    if (any) { *m = g_q[g_out & 511].m; *w = g_q[g_out & 511].w; *l = g_q[g_out++ & 511].l; }
    else ++g_look;
    pthread_mutex_unlock(&g_lock);
    return any;
}
u32 host_key(u32 vk)
{
    if (!g_open || vk > 255) return 0;
    if (aid_key((int)vk)) return 0x8000;
    pthread_mutex_lock(&g_lock);
    if (g_type_now && (vk == 0x10 || vk == 0xA0 || vk == 0xA1)) { const int s = g_type_shift && vk != 0xA1; pthread_mutex_unlock(&g_lock); return s ? 0x8000 : 0; }     /* the letter's own */
    const int down = vk == 1 ? g_buttons & 1 : vk == 2 ? g_buttons & 2 : vk == 4 ? g_buttons & 16 : g_key[vk] || (g_type_now && vk == g_type_now), just = touched(vk);
    pthread_mutex_unlock(&g_lock);
    return down || just ? 0x8000 : 0;
}

/* Nobody looks and nobody waits for this player: the game stands still, without a sound, until somebody does. */
static void hush(int on);
static void rest(void)
{
#ifdef HOST_WINDOW
    if (window_on()) return;                              /* beside other windows it goes on, as on Windows */
#endif
    if (!g_away || g_state & 8) return;
    const uint64_t t = host_clock_ns(0);
    hush(1);
    while (g_away && !(g_state & 8) && !win_over) host_sleep_ns(20000000);
    hush(0);
    host_log("[host] the game stood still for %.1f s\n", (double)(host_clock_ns(0) - t) * 1e-9);
}
/* rows of 0xXXRRGGBB from src on, stride bytes to the next one, may be negative */
void host_show(u32 src, u32 w, u32 h, i32 stride, const i32 dst[4])
{
    win_leave();
    w2c_port_present(NULL, src, w, h, (u32)stride, (u32)dst[0], (u32)dst[1], (u32)dst[2], (u32)dst[3]);
    rest();
    win_enter();
}
void host_rest(void) { rest(); }

/* ---------------------------------------------------------------- xinput1_4: the controls on the screen and a gamepad as one */
static i16 far(i16 a, i16 b) { return abs(a) > abs(b) ? a : b; }
static int pad_now(HostPad *p)
{
    memset(p, 0, sizeof *p);
    if (aid_pad(0, &p->buttons, &p->lx, &p->ly, &p->rx, &p->ry)) return 1;
    pthread_mutex_lock(&g_lock);
    HostPad a = g_pad[0];
    const HostPad b = g_pad[1];
    for (u32 i = 0; i < 16; ++i) if (touched(256 + i)) a.buttons |= (u16)(1u << i);
    pthread_mutex_unlock(&g_lock);
    *p = (HostPad){a.on || b.on, a.buttons | b.buttons, a.lt > b.lt ? a.lt : b.lt, a.rt > b.rt ? a.rt : b.rt, far(a.lx, b.lx), far(a.ly, b.ly), far(a.rx, b.rx), far(a.ry, b.ry)};
    return p->on;
}
static pthread_mutex_t g_pad_lock = PTHREAD_MUTEX_INITIALIZER;     /* asked by more than one of the program's threads */
W(XInputGetState, 2)
{
    static HostPad was; static u32 n;
    HostPad p;
    if (!g_open || a[0] || !pad_now(&p)) return 1167;
    pthread_mutex_lock(&g_pad_lock);
    if (memcmp(&p, &was, sizeof p)) { was = p; ++n; }
    S32(a[1], n); S16(a[1] + 4, p.buttons); S8(a[1] + 6, p.lt); S8(a[1] + 7, p.rt);
    S16(a[1] + 8, p.lx); S16(a[1] + 10, p.ly); S16(a[1] + 12, p.rx); S16(a[1] + 14, p.ry);
    pthread_mutex_unlock(&g_pad_lock);
    return 0;
}
W(XInputGetCapabilities, 3) { HostPad p; if (!g_open || a[0] || !pad_now(&p)) return 1167; memset(AT(a[2]), 0, 20); S8(a[2], 1); S8(a[2] + 1, 1); S16(a[2] + 4, 0xF3FF); memset(AT(a[2] + 6), 0xFF, 10); return 0; }
W(XInputSetState, 2) { return a[0] ? 1167 : 0; }       /* the game never shakes a gamepad */
W(XInputGetBatteryInformation, 3) { return 1167; }

/* ---------------------------------------------------------------- winmm: sound */
static SDL_AudioDeviceID g_dev; static u64 g_sent;
static int out_open(u32 rate, u32 channels)
{
    const SDL_AudioSpec want = {.freq = (int)rate, .format = AUDIO_S16LSB, .channels = (Uint8)channels, .samples = 512};
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) || !(g_dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0))) { host_log("[host] sound: %s\n", SDL_GetError()); return 0; }
    g_sent = 0;
    SDL_PauseAudioDevice(g_dev, 0);
    return 1;
}
static void out_write(const void *p, u32 n) { if (SDL_QueueAudio(g_dev, p, n) == 0) g_sent += n; }
static u64 out_played(void) { const u64 q = SDL_GetQueuedAudioSize(g_dev); return g_sent > q ? g_sent - q : 0; }
static void out_close(void) { SDL_CloseAudioDevice(g_dev); g_dev = 0; }
static void hush(int on) { if (g_dev) SDL_PauseAudioDevice(g_dev, on); }
static struct { u32 h; u64 end; } g_wave[64]; static u32 g_wave_in, g_wave_out; static u64 g_wave_sent; static int g_wave_open;
static pthread_mutex_t g_wave_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_wave_cond = PTHREAD_COND_INITIALIZER;
static pthread_t g_wave_thread; static int g_wave_started, g_wave_stop;
static void wave_back(u32 h) { S32(h + 16, (L32(h + 16) & ~0x10u) | 1); }              /* dwFlags: WHDR_INQUEUE off, WHDR_DONE on */
static void *wave_main(void *x)                                                        /* the program looks at the flag without asking anybody */
{
    pthread_mutex_lock(&g_wave_lock);
    for (;;) {
        while (!g_wave_stop && (!g_wave_open || g_wave_in == g_wave_out)) pthread_cond_wait(&g_wave_cond, &g_wave_lock);
        if (g_wave_stop) break;
        const u64 at = out_played();
        while (g_wave_in != g_wave_out && g_wave[g_wave_out & 63].end <= at) wave_back(g_wave[g_wave_out++ & 63].h);
        if (g_wave_in != g_wave_out) {
            const u64 ns = host_clock_ns(1) + 2000000;
            const struct timespec t = {(time_t)(ns / 1000000000u), (long)(ns % 1000000000u)};
            pthread_cond_timedwait(&g_wave_cond, &g_wave_lock, &t);
        }
    }
    pthread_mutex_unlock(&g_wave_lock);
    return x;
}
W(waveOutGetNumDevs, 0) { return host_on(); }
W(waveOutOpen, 6)
{
    if (!host_on()) return 2;
    if (L16(a[2]) != 1 || L16(a[2] + 14) != 16) return 32;
    if (a[5] & 1) return 0;
    if (g_wave_open) return 4;
    if (a[5] >> 16 & 7) fprintf(stderr, "[win] waveOutOpen wants to be called back (%x): not done\n", a[5]);
    if (!out_open(L32(a[2] + 4), L16(a[2] + 2))) return 6;
    pthread_mutex_lock(&g_wave_lock);
    g_wave_in = g_wave_out = 0; g_wave_sent = 0; g_wave_stop = 0; g_wave_open = 1;
    if (!g_wave_started) {
        if (pthread_create(&g_wave_thread, NULL, wave_main, NULL)) { g_wave_open = 0; out_close(); pthread_mutex_unlock(&g_wave_lock); return 6; }
        g_wave_started = 1;
    }
    pthread_mutex_unlock(&g_wave_lock);
    if (a[0]) S32(a[0], 0x90001);
    return 0;
}
W(waveOutPrepareHeader, 3) { S32(a[1] + 16, L32(a[1] + 16) | 2); return 0; }
W(waveOutUnprepareHeader, 3) { if (L32(a[1] + 16) & 0x10) return 33; S32(a[1] + 16, L32(a[1] + 16) & ~2u); return 0; }
W(waveOutWrite, 3)
{
    pthread_mutex_lock(&g_wave_lock);
    if (!g_wave_open) { pthread_mutex_unlock(&g_wave_lock); return 5; }
    const int room = g_wave_in - g_wave_out < 64;
    if (room) {
        const u32 h = a[1], n = L32(h + 4);
        S32(h + 16, (L32(h + 16) & ~1u) | 0x10);
        out_write(AT(L32(h)), n);
        g_wave_sent += n; g_wave[g_wave_in & 63].h = h; g_wave[g_wave_in++ & 63].end = g_wave_sent;
        pthread_cond_signal(&g_wave_cond);
    }
    pthread_mutex_unlock(&g_wave_lock);
    return room ? 0 : 7;
}
W(waveOutReset, 1) { pthread_mutex_lock(&g_wave_lock); while (g_wave_in != g_wave_out) wave_back(g_wave[g_wave_out++ & 63].h); pthread_cond_broadcast(&g_wave_cond); pthread_mutex_unlock(&g_wave_lock); return 0; }
W(waveOutClose, 1)
{
    pthread_mutex_lock(&g_wave_lock);
    if (g_wave_in != g_wave_out) { pthread_mutex_unlock(&g_wave_lock); return 33; }
    if (g_wave_open) out_close();
    g_wave_open = 0; pthread_cond_broadcast(&g_wave_cond);
    pthread_mutex_unlock(&g_wave_lock);
    return 0;
}

/* ---------------------------------------------------------------- winmm: the microphone, for voice chat. Open only while the program has it open. */
static SDL_AudioDeviceID g_mic; static u32 g_mic_q[64], g_mic_in, g_mic_out; static int g_mic_on;
static pthread_mutex_t g_mic_lock = PTHREAD_MUTEX_INITIALIZER;
static void mic_in(void *x, Uint8 *s, int n)                                           /* fills the program's buffers in their order; what has no buffer is lost, as in Windows */
{
    (void)x; pthread_mutex_lock(&g_mic_lock);
    while (n > 0 && g_mic_on && g_mic_in != g_mic_out) {
        const u32 h = g_mic_q[g_mic_out & 63], have = L32(h + 8), room = L32(h + 4) - have, k = (u32)n < room ? (u32)n : room;
        memcpy(AT(L32(h) + have), s, k); s += k; n -= (int)k; S32(h + 8, have + k);
        if (k == room) { wave_back(h); ++g_mic_out; }
    }
    pthread_mutex_unlock(&g_mic_lock);
}
static int mics(void) { static int up; if (!up) up = SDL_InitSubSystem(SDL_INIT_AUDIO) ? -1 : 1; const int n = up > 0 ? SDL_GetNumAudioDevices(1) : 0; return n > 0 ? n : 0; }
W(waveInGetNumDevs, 0) { return (u32)mics(); }
W(waveInGetDevCapsA, 3)
{
    const int n = mics(); const char *s = (int)a[0] >= 0 && (int)a[0] < n ? SDL_GetAudioDeviceName((int)a[0], 1) : a[0] == ~0u && n ? "Default" : NULL;
    if (!s) return 2;
    if (a[2] < 48) return 11;
    memset(AT(a[1]), 0, 48); snprintf(STR(a[1] + 8), 32, "%s", s); S32(a[1] + 40, 0xFFFFF); S16(a[1] + 44, 1);
    return 0;
}
W(waveInOpen, 6)
{
    const int n = mics();
    if (a[1] != ~0u && a[1] >= (u32)n) return 2;
    if (L16(a[2]) != 1 || L16(a[2] + 14) != 16) return 32;
    if (a[5] & 1) return 0;
    if (g_mic) return 4;
    if (a[5] >> 16 & 7) fprintf(stderr, "[win] waveInOpen wants to be called back (%x): not done\n", a[5]);
    const SDL_AudioSpec want = {.freq = (int)L32(a[2] + 4), .format = AUDIO_S16LSB, .channels = (Uint8)L16(a[2] + 2), .samples = 256, .callback = mic_in};
    g_mic_in = g_mic_out = 0; g_mic_on = 0;
    win_leave(); const SDL_AudioDeviceID d = SDL_OpenAudioDevice(a[1] == ~0u ? NULL : SDL_GetAudioDeviceName((int)a[1], 1), 1, &want, NULL, 0); win_enter();
    if (!d) { fprintf(stderr, "[win] microphone: %s\n", SDL_GetError()); return 2; }
    g_mic = d; if (a[0]) S32(a[0], 0x90002);
    return 0;
}
W(waveInPrepareHeader, 3) { S32(a[1] + 16, L32(a[1] + 16) | 2); return 0; }
W(waveInUnprepareHeader, 3) { if (L32(a[1] + 16) & 0x10) return 33; S32(a[1] + 16, L32(a[1] + 16) & ~2u); return 0; }
W(waveInAddBuffer, 3)
{
    if (!g_mic) return 5;
    pthread_mutex_lock(&g_mic_lock);
    const int room = g_mic_in - g_mic_out < 64;
    if (room) { S32(a[1] + 8, 0); S32(a[1] + 16, (L32(a[1] + 16) & ~1u) | 0x10); g_mic_q[g_mic_in++ & 63] = a[1]; }
    pthread_mutex_unlock(&g_mic_lock);
    return room ? 0 : 7;
}
static u32 mic_run(int on, int all)
{
    if (!g_mic) return 5;
    pthread_mutex_lock(&g_mic_lock); g_mic_on = on;
    while (!on && g_mic_in != g_mic_out && (all || L32(g_mic_q[g_mic_out & 63] + 8))) wave_back(g_mic_q[g_mic_out++ & 63]);      /* stopping gives the one half full back, a reset all of them */
    pthread_mutex_unlock(&g_mic_lock);
    SDL_PauseAudioDevice(g_mic, !on);
    return 0;
}
W(waveInStart, 1) { return mic_run(1, 0); }
W(waveInStop, 1) { return mic_run(0, 0); }
W(waveInReset, 1) { return mic_run(0, 1); }
W(waveInClose, 1) { if (!g_mic) return 5; if (g_mic_in != g_mic_out) return 33; win_leave(); SDL_CloseAudioDevice(g_mic); win_enter(); g_mic = 0; return 0; }


void host_audio_stop(void)
{
    pthread_mutex_lock(&g_wave_lock);
    g_wave_stop = 1;
    if (g_dev) out_close();
    g_wave_open = 0; pthread_cond_broadcast(&g_wave_cond);
    const pthread_t t = g_wave_thread; const int join = g_wave_started; g_wave_started = 0;
    pthread_mutex_unlock(&g_wave_lock);
    if (join) pthread_join(t, NULL);
    if (g_mic) { SDL_CloseAudioDevice(g_mic); g_mic = 0; }
    pthread_mutex_lock(&g_wave_lock); g_wave_stop = 0; pthread_mutex_unlock(&g_wave_lock);
}

/* ---------------------------------------------------------------- dwmapi: when the screen takes a picture */
W(DwmGetCompositionTimingInfo, 2)
{
    int64_t last, period; int waiting;
    if (!host_on() || !pic_refresh(&last, &period, &waiting)) return 0x80004005u;
    const u32 t = a[1];                                 /* DWM_TIMING_INFO, packed */
    memset(AT(t + 4), 0, 36);
    S32(t + 4, 1000000000000ull / (u64)period); S32(t + 8, 1000);
    S64(t + 12, (u64)(period + 50) / 100);
    S32(t + 20, L32(t + 4)); S32(t + 24, 1000);
    S64(t + 28, win_ticks((u64)last));
    return 0;
}
