/* port/android/native/second.c -- see second.h. Not through Vulkan: the first screen's thread waits for its own refreshes, and a second screen of 60 Hz would hold it back. */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include "host.h"
#include "second.h"
#include "touch.h"

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;          /* the picture */
static pthread_cond_t g_come = PTHREAD_COND_INITIALIZER;
static uint32_t *g_px; static int g_room, g_w, g_h, g_new;

static pthread_mutex_t g_pen_lock = PTHREAD_MUTEX_INITIALIZER;      /* the cut, the pen */
static struct { int on, was[4], up[4]; float half[6]; } g_cut;
static struct { int down, owed, mouse; float x, y; } g_pen;

/* ---------------------------------------------------------------- touch */
void second_cut(const int was[4], const int up[4], const float half[6])
{
    pthread_mutex_lock(&g_pen_lock);
    if ((g_cut.on = was != NULL)) { memcpy(g_cut.was, was, 16); memcpy(g_cut.up, up, 16); memcpy(g_cut.half, half, sizeof g_cut.half); }
    pthread_mutex_unlock(&g_pen_lock);
}
void second_touch(float x, float y, int down)
{
    x = x < 0 ? 0 : x > 0.999f ? 0.999f : x; y = y < 0 ? 0 : y > 0.999f ? 0.999f : y;
    int cx = -1, cy = -1, press = 0;
    pthread_mutex_lock(&g_pen_lock);
    if (down && !g_pen.down) { g_pen.mouse = g_cut.on; if (!g_cut.on) g_pen.owed = 2; press = 1; }         /* a tap shorter than a tick counts too */
    const int mouse = g_pen.mouse, was = g_pen.down;
    g_pen.x = x; g_pen.y = y; g_pen.down = down;
    if (mouse && g_cut.on) {                                        /* the program finds the place in its picture by itself, and its own pages in it work too */
        cx = g_cut.was[0] + (int)((g_cut.half[4] + x * (g_cut.half[5] - g_cut.half[4])) * (float)g_cut.was[2]);
        cy = g_cut.was[1] + (int)((g_cut.half[2] + y * (g_cut.half[3] - g_cut.half[2])) * (float)g_cut.was[3]);
    }
    pthread_mutex_unlock(&g_pen_lock);
    if (!mouse) return;
    if (press || (!down && was)) host_mouse(cx, cy, 1, down);
    else if (down && cx >= 0) host_mouse(cx, cy, 0, 0);
}
int second_pen(int *x, int *y)
{
    pthread_mutex_lock(&g_pen_lock);
    const int is = !g_pen.mouse && (g_pen.down || g_pen.owed > 0);
    if (g_pen.owed > 0) --g_pen.owed;
    *x = (int)(g_pen.x * 256); *y = (int)(g_pen.y * 192);
    pthread_mutex_unlock(&g_pen_lock);
    return is;
}
void screen_mouse(int x, int y, int button, int down)
{
    pthread_mutex_lock(&g_pen_lock);
    if (g_cut.on && x >= 0 && y >= 0 && g_cut.up[2] > 0 && g_cut.up[3] > 0) {
        const float fx = (float)(x - g_cut.up[0]) / (float)g_cut.up[2], fy = (float)(y - g_cut.up[1]) / (float)g_cut.up[3];
        if (fx < 0 || fx >= 1 || fy < 0 || fy >= 1) x = y = 0;      /* beside the picture: not on its lower half */
        else { x = g_cut.was[0] + (int)(fx * (float)g_cut.was[2]); y = g_cut.was[1] + (int)((g_cut.half[0] + fy * (g_cut.half[1] - g_cut.half[0])) * (float)g_cut.was[3]); }
    }
    pthread_mutex_unlock(&g_pen_lock);
    host_mouse(x, y, button, down);
}

/* ---------------------------------------------------------------- the picture */
void second_show(const uint32_t *px, int stride, int w, int h)
{
    if (w < 1 || h < 1 || w > 4096 || h > 4096) return;
    pthread_mutex_lock(&g_lock);
    int same = g_w == w && g_h == h;
    if (g_room < w * h) { free(g_px); g_px = malloc(4 * (size_t)w * (size_t)h); g_room = g_px ? w * h : 0; same = 0; }
    if (g_px) {
        for (int y = 0; same && y < h; ++y) same = !memcmp(g_px + y * w, px + y * stride, 4 * (size_t)w);
        if (!same) {
            for (int y = 0; y < h; ++y) memcpy(g_px + y * w, px + y * stride, 4 * (size_t)w);
            g_w = w; g_h = h; g_new = 1;
            pthread_cond_signal(&g_come);
        }
    }
    pthread_mutex_unlock(&g_lock);
}

#ifdef __ANDROID__
#include <android/native_window.h>
static pthread_mutex_t g_win_lock = PTHREAD_MUTEX_INITIALIZER;      /* taken before g_lock */
static ANativeWindow *g_win; static int g_win_w, g_win_h, g_buf_w, g_buf_h, g_there, g_scale;
int second_there(void) { return __atomic_load_n(&g_there, __ATOMIC_RELAXED); }
int second_scale(void) { const int k = __atomic_load_n(&g_scale, __ATOMIC_RELAXED); return k < 1 ? 1 : k > 4 ? 4 : k; }

static void draw(void)                                              /* larger by whole points; Android makes the rest of the way, smoothly */
{
    static uint32_t *mine; static int room;
    pthread_mutex_lock(&g_win_lock);
    pthread_mutex_lock(&g_lock);
    const int w = g_w, h = g_h;
    int ok = g_win && g_px && w && h;
    if (ok && room < w * h) { free(mine); mine = malloc(4 * (size_t)w * (size_t)h); room = mine ? w * h : 0; ok = mine != NULL; }
    if (ok) memcpy(mine, g_px, 4 * (size_t)w * (size_t)h);
    g_new = 0;
    pthread_mutex_unlock(&g_lock);
    int k = ok ? g_win_w / w < g_win_h / h ? g_win_w / w : g_win_h / h : 0;
    if (k < 1) k = 1;
    const int bw = ok ? w * k : 0, bh = ok ? h * k : 0;
    if (ok && (bw != g_buf_w || bh != g_buf_h)) {
        if (ANativeWindow_setBuffersGeometry(g_win, bw, bh, WINDOW_FORMAT_RGBX_8888)) ok = 0;
        else { g_buf_w = bw; g_buf_h = bh; }
    }
    ANativeWindow_Buffer b;
    if (ok && !ANativeWindow_lock(g_win, &b, NULL)) {
        for (int y = 0; y < h && (y + 1) * k <= b.height; ++y) {
            uint32_t *const d = (uint32_t *)b.bits + (size_t)(y * k) * (size_t)b.stride, *p = d;
            for (int x = 0; x < w && (x + 1) * k <= b.width; ++x) {
                const uint32_t c = mine[y * w + x], q = 0xFF000000u | (c & 0xFF00) | (c >> 16 & 255) | (c & 255) << 16;
                for (int i = 0; i < k; ++i) *p++ = q;
            }
            for (int i = 1; i < k; ++i) memcpy(d + (size_t)i * (size_t)b.stride, d, 4 * (size_t)(p - d));
        }
        ANativeWindow_unlockAndPost(g_win);
    }
    pthread_mutex_unlock(&g_win_lock);
}
static void *second_main(void *x)
{
    (void)x;
    for (;;) {
        pthread_mutex_lock(&g_lock);
        while (!g_new) pthread_cond_wait(&g_come, &g_lock);
        pthread_mutex_unlock(&g_lock);
        draw();
    }
    return NULL;
}
void second_surface(void *window, int w, int h)
{
    static int begun;
    pthread_mutex_lock(&g_win_lock);
    if (g_win == window && g_win_w == w && g_win_h == h) {
        pthread_mutex_unlock(&g_win_lock);
        if (!window) second_touch(0, 0, 0);
        return;
    }
    if (g_win) ANativeWindow_release(g_win);
    g_win = window; g_win_w = w; g_win_h = h; g_buf_w = g_buf_h = 0;
    if (g_win) ANativeWindow_acquire(g_win);
    __atomic_store_n(&g_scale, w / 256 < h / 192 ? w / 256 : h / 192, __ATOMIC_RELAXED);
    __atomic_store_n(&g_there, g_win != NULL, __ATOMIC_RELAXED);
    pthread_mutex_unlock(&g_win_lock);
    if (!window) { second_touch(0, 0, 0); return; }
    pthread_t t;
    if (!begun && !pthread_create(&t, NULL, second_main, NULL)) { pthread_detach(t); begun = 1; host_log("[pic] a second screen: %dx%d\n", w, h); }
    pthread_mutex_lock(&g_lock); g_new = 1; pthread_cond_signal(&g_come); pthread_mutex_unlock(&g_lock);        /* what is there already */
}
#else
/* On a PC: SM64_HOST_SECOND=1 there is one, SM64_HOST_SHOTS saves it beside the first (testaid.c). SM64_HOST_PEN="X,Y@A-B ...": touched there, in DS points, from A to B as in SM64_HOST_SCRIPT */
#include <stdio.h>
#include "testaid.h"
void second_surface(void *window, int w, int h) { (void)window; (void)w; (void)h; }
int second_there(void)
{
    static int is = -1;
    if (is < 0) is = getenv("SM64_HOST_SECOND") != NULL;
    return is;
}
int second_scale(void) { return 3; }
void second_test(uint32_t n)                                        /* testaid.c, with every picture of the first screen */
{
    int x, y, down = 0, used; unsigned a, b;
    if (!second_there()) return;
    for (const char *e = getenv("SM64_HOST_PEN"); e && sscanf(e, " %d,%d@%u-%u%n", &x, &y, &a, &b, &used) == 4; e += used) if (n >= a && n <= b) { second_touch(((float)x + 0.5f) / 256, ((float)y + 0.5f) / 192, 1); down = 1; }
    if (!down && g_pen.down) second_touch(g_pen.x, g_pen.y, 0);
}
uint32_t *second_copy(int *w, int *h)                                /* to be freed; NULL: none yet */
{
    pthread_mutex_lock(&g_lock);
    uint32_t *const p = second_there() && g_px && g_w ? malloc(4 * (size_t)g_w * (size_t)g_h) : NULL;
    if (p) memcpy(p, g_px, 4 * (size_t)g_w * (size_t)g_h);
    *w = g_w; *h = g_h; (void)g_new;
    pthread_mutex_unlock(&g_lock);
    return p;
}
#endif
