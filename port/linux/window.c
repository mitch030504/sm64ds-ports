/* port/linux/window.c -- the game in a window on a Linux desktop: SDL tells what the player does, android/native/host.c takes it (touch.h), android/native/picture.c draws.
   Everything SDL's video wants from one thread is done in main_of(); the game's threads leave a wish and wake it. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include <SDL_vulkan.h>
#include "run.h"
#include "host_x86.h"
#include "host.h"
#include "picture.h"
#include "touch.h"
#include "window.h"
#include "../x86/clip.h"
#include "../wasm/host_linux/vk.h"

static SDL_Window *g_win;
static SDL_GameController *g_pad;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_told = PTHREAD_COND_INITIALIZER;
static Uint32 g_wake;                                     /* our own event */
static int g_state, g_hz = 60, g_screen_w = 1920, g_screen_h = 1080;        /* g_state: 1 the desktop is there, 2 so is the window, -1 none (any more) */
static struct {                                           /* wishes, under g_lock */
    int open, w, h, full, sized, warp, x, y, shake, shake_ms, close, copy, paste;
    char title[160], say[160], clip[512];
} g_wish;

int window_on(void) { return g_state > 1; }
int window_hz(void) { return __atomic_load_n(&g_hz, __ATOMIC_RELAXED); }
static void wake(void) { SDL_Event e = {.type = g_wake}; SDL_PushEvent(&e); }

/* ---- the window's thread */
static double g_px = 1, g_py = 1;                         /* pixels to a point of the desktop's */
static void size_now(void)
{
    int w, h, pw, ph;
    SDL_GetWindowSize(g_win, &w, &h); SDL_Vulkan_GetDrawableSize(g_win, &pw, &ph);
    if (w < 1 || h < 1 || pw < 1 || ph < 1) return;
    g_px = (double)pw / w; g_py = (double)ph / h;
    pic_surface(NULL, pw, ph);
}
static void screen_now(void)
{
    SDL_DisplayMode m;
    const int d = g_win ? SDL_GetWindowDisplayIndex(g_win) : 0;
    if (SDL_GetDesktopDisplayMode(d < 0 ? 0 : d, &m)) return;
    if (m.refresh_rate > 1) __atomic_store_n(&g_hz, m.refresh_rate, __ATOMIC_RELAXED);
    if (m.w > 0 && m.h > 0) { g_screen_w = m.w; g_screen_h = m.h; }
}
static void pad_open(void) { for (int i = 0; !g_pad && i < SDL_NumJoysticks(); ++i) if (SDL_IsGameController(i)) g_pad = SDL_GameControllerOpen(i); }
static void pad_tell(void)
{
    static const struct { u8 sdl; uint16_t x; } b[] = {{SDL_CONTROLLER_BUTTON_DPAD_UP, 1}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, 2}, {SDL_CONTROLLER_BUTTON_DPAD_LEFT, 4}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 8},
        {SDL_CONTROLLER_BUTTON_START, 0x10}, {SDL_CONTROLLER_BUTTON_BACK, 0x20}, {SDL_CONTROLLER_BUTTON_LEFTSTICK, 0x40}, {SDL_CONTROLLER_BUTTON_RIGHTSTICK, 0x80},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, 0x100}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 0x200}, {SDL_CONTROLLER_BUTTON_A, 0x1000}, {SDL_CONTROLLER_BUTTON_B, 0x2000},
        {SDL_CONTROLLER_BUTTON_X, 0x4000}, {SDL_CONTROLLER_BUTTON_Y, 0x8000}};
#define AXIS(n) SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_##n)
#define UP(v) (int16_t)((v) == -32768 ? 32767 : -(v))              /* SDL's are down */
    static HostPad was;
    HostPad p = {0};
    if (g_pad) {
        p = (HostPad){.on = 1, .lt = (u8)(AXIS(TRIGGERLEFT) >> 7), .rt = (u8)(AXIS(TRIGGERRIGHT) >> 7), .lx = AXIS(LEFTX), .ly = UP(AXIS(LEFTY)), .rx = AXIS(RIGHTX), .ry = UP(AXIS(RIGHTY))};
        for (size_t i = 0; i < sizeof b / sizeof *b; ++i) if (SDL_GameControllerGetButton(g_pad, b[i].sdl)) p.buttons |= b[i].x;
    }
    if (memcmp(&p, &was, sizeof p)) { was = p; host_pad(1, &p); }
#undef AXIS
#undef UP
}
/* the game hides the pointer to turn the camera with it: the mouse then only says how far it moved */
static int g_held;
static void hold_now(void)
{
    const int on = (host_state() & 16) != 0 && (SDL_GetWindowFlags(g_win) & SDL_WINDOW_INPUT_FOCUS);
    if (on == g_held) return;
    g_held = on;
    SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE);
}
static void wishes(void)
{
    pthread_mutex_lock(&g_lock);
    typeof(g_wish) w = g_wish;
    g_wish.sized = g_wish.warp = g_wish.shake_ms = g_wish.copy = 0;
    pthread_mutex_unlock(&g_lock);
    if (w.sized) {
        const int full = (SDL_GetWindowFlags(g_win) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
        if (w.full != full) SDL_SetWindowFullscreen(g_win, w.full ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        if (!w.full && w.w > 0 && w.h > 0) SDL_SetWindowSize(g_win, (int)(w.w / g_px), (int)(w.h / g_py));
    }
    hold_now();
    if (w.warp && !g_held && SDL_GetWindowFlags(g_win) & SDL_WINDOW_INPUT_FOCUS) SDL_WarpMouseInWindow(g_win, (int)(w.x / g_px), (int)(w.y / g_py));
    if (w.shake_ms && g_pad) SDL_GameControllerRumble(g_pad, (Uint16)(w.shake * 257), (Uint16)(w.shake * 257), (Uint32)w.shake_ms);
    static char title[160];
    const char *t = w.say[0] ? w.say : w.title;
    if (strcmp(title, t)) { snprintf(title, sizeof title, "%s", t); SDL_SetWindowTitle(g_win, t); }
    if (w.copy) SDL_SetClipboardText(w.clip);
    if (w.paste) {
        char *s = SDL_GetClipboardText();
        pthread_mutex_lock(&g_lock); snprintf(g_wish.clip, sizeof g_wish.clip, "%s", s ? s : ""); g_wish.paste = 0; pthread_cond_broadcast(&g_told); pthread_mutex_unlock(&g_lock);
        SDL_free(s);
    }
}
static void one(const SDL_Event *e)
{
    static int closes;
    const int down = e->type == SDL_KEYDOWN || e->type == SDL_MOUSEBUTTONDOWN;
    switch (e->type) {
    case SDL_QUIT: if (++closes > 3) host_exit(0); host_quit(); break;       /* a game that hangs can still be closed */
    case SDL_WINDOWEVENT:
        switch (e->window.event) {
        case SDL_WINDOWEVENT_SIZE_CHANGED: size_now(); break;
        case SDL_WINDOWEVENT_DISPLAY_CHANGED: case SDL_WINDOWEVENT_MOVED: screen_now(); break;
        case SDL_WINDOWEVENT_FOCUS_GAINED: host_away(0); break;
        case SDL_WINDOWEVENT_FOCUS_LOST: if (!getenv("SM64DS_BENCH")) host_away(1); break;
        }
        break;
    case SDL_KEYDOWN: case SDL_KEYUP: {
        const int vk = vk_of(e->key.keysym.scancode);
        if (down && host_state() & 4 && !(e->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) && host_vk_letter((u32)vk, 0) >= 32) break;       /* its letter comes as SDL_TEXTINPUT, by the player's own layout; Backspace, Tab, Enter and Esc never do */
        if (vk) host_press(vk, down);
        break; }
    case SDL_TEXTINPUT:
        if (!(host_state() & 4)) break;
        for (const u8 *s = (const u8 *)e->text.text; *s; ++s)               /* UTF-8; the game's fields know nothing above FF */
            if (*s < 0x80) host_letter(*s); else if ((*s & 0xFC) == 0xC0 && s[1]) { host_letter((*s & 3u) << 6 | (s[1] & 63u)); ++s; }
        break;
    case SDL_MOUSEMOTION:
        if (e->motion.which == SDL_TOUCH_MOUSEID) break;
        if (g_held) { static double x, y; x += e->motion.xrel * g_px; y += e->motion.yrel * g_py; const int dx = (int)x, dy = (int)y; x -= dx; y -= dy; if (dx || dy) host_mouse_by(dx, dy); }
        else host_mouse((int)(e->motion.x * g_px), (int)(e->motion.y * g_py), 0, 0);
        break;
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: {
        const int b = e->button.button == SDL_BUTTON_LEFT ? 1 : e->button.button == SDL_BUTTON_RIGHT ? 2 : e->button.button == SDL_BUTTON_MIDDLE ? 4 : 0;
        if (b) host_mouse(g_held ? -1 : (int)(e->button.x * g_px), g_held ? -1 : (int)(e->button.y * g_py), b, down);
        break; }
    case SDL_MOUSEWHEEL: if (e->wheel.y) host_wheel(e->wheel.y); break;
    case SDL_CONTROLLERDEVICEADDED: pad_open(); break;
    case SDL_CONTROLLERDEVICEREMOVED:
        if (g_pad && e->cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pad))) { SDL_GameControllerClose(g_pad); g_pad = NULL; pad_open(); }
        break;
    }
}
static void *main_of(void *x)
{
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    SDL_SetHint(SDL_HINT_APP_NAME, "Super Mario 64 DS");
    const int no = SDL_InitSubSystem(SDL_INIT_VIDEO);
    if (no) host_log("[window] %s\n", SDL_GetError());
    else { SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER); g_wake = SDL_RegisterEvents(1); screen_now(); }
    pthread_mutex_lock(&g_lock); g_state = no ? -1 : 1; pthread_cond_broadcast(&g_told); while (!no && !g_wish.open) pthread_cond_wait(&g_told, &g_lock); pthread_mutex_unlock(&g_lock);
    if (!no) {
        g_win = SDL_CreateWindow(g_wish.title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, g_wish.w, g_wish.h, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
        if (!g_win) host_log("[window] %s\n", SDL_GetError());
    }
    if (g_win) { screen_now(); size_now(); SDL_StartTextInput(); host_log("[window] %s, monitor %dx%d at %d Hz\n", SDL_GetCurrentVideoDriver(), g_screen_w, g_screen_h, g_hz); }
    pthread_mutex_lock(&g_lock); g_state = g_win ? 2 : -1; pthread_cond_broadcast(&g_told); pthread_mutex_unlock(&g_lock);
    while (g_win && !__atomic_load_n(&g_wish.close, __ATOMIC_RELAXED)) {
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, 8)) do one(&e); while (SDL_PollEvent(&e));
        pad_tell(); wishes();
    }
    if (g_win) SDL_HideWindow(g_win);
    pthread_mutex_lock(&g_lock); g_state = -1; pthread_cond_broadcast(&g_told); pthread_mutex_unlock(&g_lock);
    return x;
}

/* ---- for the game's threads */
static void tell(const char *what, const char *text)                /* touch.h, host_ask */
{
    pthread_mutex_lock(&g_lock);
    if (!strcmp(what, "shake ")) sscanf(text, "%d %d", &g_wish.shake, &g_wish.shake_ms);
    else if (!strcmp(what, "say ")) snprintf(g_wish.say, sizeof g_wish.say, "%s", text);
    pthread_mutex_unlock(&g_lock);
    if (window_on()) wake();
}
void (*host_ask)(const char *what, const char *text) = tell;

int window_wanted(void)                                    /* the game asks for the monitor before it opens its window */
{
    static int is = -1;
    pthread_mutex_lock(&g_lock);
    if (is < 0 && (is = host_on() && (getenv("DISPLAY") || getenv("WAYLAND_DISPLAY")))) {
        pthread_t t;
        if (pthread_create(&t, NULL, main_of, NULL)) host_fatal("no thread for the window");
        pthread_detach(t);
        while (!g_state) pthread_cond_wait(&g_told, &g_lock);
        if (g_state < 0) host_fatal("this desktop lets no window be opened");
    }
    pthread_mutex_unlock(&g_lock);
    return is;
}
int window_open(const char *title, int w, int h)
{
    if (!window_wanted()) return 0;
    pthread_mutex_lock(&g_lock);
    snprintf(g_wish.title, sizeof g_wish.title, "%s", title); g_wish.w = w; g_wish.h = h; g_wish.open = 1; pthread_cond_broadcast(&g_told);
    while (g_state == 1) pthread_cond_wait(&g_told, &g_lock);
    pthread_mutex_unlock(&g_lock);
    if (g_state < 0) host_fatal("no window could be opened");
    return 1;
}
VkSurfaceKHR window_surface(VkInstance inst)
{
    VkSurfaceKHR s = VK_NULL_HANDLE;
    if (!SDL_Vulkan_CreateSurface(g_win, inst, &s)) host_fatal("the window takes no pictures from Vulkan: %s", SDL_GetError());
    return s;
}
void window_close(void) { if (window_on()) { __atomic_store_n(&g_wish.close, 1, __ATOMIC_RELAXED); wake(); } }

void host_frame(int w, int h, int full)
{
    if (!window_on()) return;
    pthread_mutex_lock(&g_lock); g_wish.sized = 1; g_wish.w = w; g_wish.h = h; g_wish.full = full; pthread_mutex_unlock(&g_lock);
    wake();
}
void host_point(int x, int y)
{
    if (!window_on()) return;
    pthread_mutex_lock(&g_lock); g_wish.warp = 1; g_wish.x = x; g_wish.y = y; pthread_mutex_unlock(&g_lock);
    wake();
}
int host_screen(int *w, int *h, int *hz) { if (!window_wanted()) return 0; *w = g_screen_w; *h = g_screen_h; *hz = window_hz(); return 1; }

/* ---- clip.h, by SDL: X11's clipboard is not a Wayland window's */
void clip_put(const char *s)
{
    pthread_mutex_lock(&g_lock); snprintf(g_wish.clip, sizeof g_wish.clip, "%s", s); g_wish.copy = window_on(); pthread_mutex_unlock(&g_lock);
    if (window_on()) wake();
}
int clip_get(char *to, int room)
{
    pthread_mutex_lock(&g_lock);
    if (window_on() && !g_wish.copy) {
        struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_sec += 1;                 /* the other program may hang */
        g_wish.paste = 1; wake();
        while (g_wish.paste && !pthread_cond_timedwait(&g_told, &g_lock, &t)) { }
        if (g_wish.paste) { g_wish.paste = 0; g_wish.clip[0] = 0; }
    }
    snprintf(to, (size_t)room, "%s", g_wish.clip);
    pthread_mutex_unlock(&g_lock);
    return *to != 0;
}
