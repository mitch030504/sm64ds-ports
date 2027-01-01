/* port/ios/scene.c -- see scene.h. On a PC, for the picture an iPhone's is compared with (check.py): build.sh reference OUT.ppm */
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "gx_vk.h"
#include "host.h"
#include "picture.h"
#include "scene.h"
#include "testaid.h"
#include "touch.h"

/* what host.c and testaid.c are for in the game */
w2c_sm64 g_inst;
void (*host_ask)(const char *, const char *);
void host_log(const char *f, ...) { va_list v; va_start(v, f); vfprintf(stderr, f, v); va_end(v); }
void host_fatal(const char *f, ...) { va_list v; va_start(v, f); fprintf(stderr, "[host] fatal: "); vfprintf(stderr, f, v); fputc('\n', stderr); va_end(v); fflush(NULL); _exit(71); }
uint64_t host_clock_ns(int real) { struct timespec t; clock_gettime(real ? CLOCK_REALTIME : CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
void host_sleep_ns(uint64_t ns) { struct timespec t = {(time_t)(ns / 1000000000u), (long)(ns % 1000000000u)}; nanosleep(&t, NULL); }
int aid_wants(void) { return 0; }
void bench_present(int a, int b, double c, double d, int e, int f, int g, int h, int i) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i; }      /* Apple's linker wants it there, weak or not */
void bench_gpu_sample(double ms, int status) { (void)ms; (void)status; }
uint32_t aid_present(const uint32_t *px, int w, int h, int pitch) { (void)px; (void)w; (void)h; (void)pitch; return 0; }
u32 w2c_port_gpu_ready(void *p);
u32 w2c_port_gpu_draw(void *p, u32 at);
u32 w2c_port_gpu_present(void *p, u32 at);

enum { FRAME = 0x10000, CARD = 0x10100, TEX = 0x20000, OVER = 0x100000, TRIS = 0x1000000, TRI = 204, SIDE = 64, MOST = 4000 };      /* addresses in the 4 GB */
typedef struct { float x, y, z, w, u, v; uint32_t col; float more[7]; } Corner;
typedef struct { Corner c[3]; uint32_t tex, tw, th; uint8_t scale[4]; uint32_t id; uint8_t cull, alpha, wrap, tl, mode, pid, eq, fog, dtl, pad[7]; } Tri;
_Static_assert(sizeof(Corner) == 56 && sizeof(Tri) == TRI, "gx_vk.c");
static u32 g_n;

static Corner corner(const float p[3], float u, float v, uint32_t col)
{
    const float w = p[2] + 6, d = 900 / w;
    return (Corner){SCENE_W / 2 + p[0] * d, SCENE_H / 2 - p[1] * d, 1 - 1 / w, w, u, v, col, {0}};
}
static void quad(const float p[4][3], uint32_t col, int tex, int alpha, int pid)
{
    static const float uv[4][2] = {{0, 0}, {SIDE, 0}, {SIDE, SIDE}, {0, SIDE}};
    static const uint8_t of[2][3] = {{0, 1, 2}, {0, 2, 3}};
    for (int k = 0; k < 2; ++k) {
        Tri t = {.scale = {1}, .cull = 3, .alpha = (uint8_t)alpha, .tl = alpha < 31, .pid = (uint8_t)pid};
        if (tex) { t.tex = TEX; t.tw = t.th = SIDE; t.id = 1; }
        for (int i = 0; i < 3; ++i) { const int c = of[k][i]; t.c[i] = corner(p[c], uv[c][0], uv[c][1], c & 1 ? col : 0xFFFFFFFFu); }
        mem_out(TRIS + TRI * g_n++, &t, sizeof t);
    }
}
static void cube(float x, float y, float z, float a, int n)
{
    static const int8_t f[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
    static const uint32_t col[6] = {0xFFFF4040u, 0xFF40FF40u, 0xFF4060FFu, 0xFFFFE040u, 0xFFFF60FFu, 0xFF40FFFFu};
    const float s = sinf(a), c = cosf(a), S = sinf(a * 0.7f), C = cosf(a * 0.7f);
    float p[8][3];
    for (int i = 0; i < 8; ++i) {
        const float X = i & 1 ? 0.5f : -0.5f, Y = i & 2 ? 0.5f : -0.5f, Z = i & 4 ? 0.5f : -0.5f, X1 = X * c + Z * s, Z1 = Z * c - X * s;
        p[i][0] = x + X1; p[i][1] = y + Y * C - Z1 * S; p[i][2] = z + Z1 * C + Y * S;
    }
    for (int i = 0; i < 6; ++i) {
        float q[4][3];
        for (int k = 0; k < 4; ++k) memcpy(q[k], p[f[i][k]], sizeof q[k]);
        quad(q, col[i], n % 3 != 0, n % 4 == 3 ? 16 : 31, n % 60 + 1);
    }
}

int scene_start(uint8_t *mem)
{
    g_inst.w2c_memory.data = mem; g_inst.w2c_memory.size = 1ull << 32;
    for (u32 y = 0; y < SIDE; ++y) for (u32 x = 0; x < SIDE; ++x) st32(TEX + 4 * (y * SIDE + x), (x / 8 + y / 8) % 2 ? 0xFFFFFFFFu : 0xFF606080u);
    for (u32 y = 0; y < SCENE_H; ++y) for (u32 x = 0; x < SCENE_W; ++x)              /* the 2D: a bar on top with steps of colour, one half of it see-through */
        st32(OVER + 4 * (y * SCENE_W + x), y < 24 || y >= 72 ? 0 : x < SCENE_W / 2 ? 0xFF000000u | x / 64 * 0x202020u : 0xC8080000u | x / 64 % 8 * 4);
    pic_surface(NULL, SCENE_W, SCENE_H);
    pic_look(1, 2);
    return w2c_port_gpu_ready(NULL) && g_vk.dev;
}

void scene_show(float turn, int cubes)
{
    if (cubes > MOST) cubes = MOST;
    g_n = 0;
    const int row = (int)ceilf(sqrtf((float)cubes * 4 / 3));
    const float step = 7.0f / (float)row;
    for (int pass = 0; pass < 2; ++pass)                    /* the see-through ones last, as the game does */
        for (int i = 0; i < cubes; ++i) if ((i % 4 == 3) == pass) cube(((float)(i % row) - (float)(row - 1) / 2) * step, ((float)(row * 3 / 8) - (float)(i / row)) * step, (float)(i % 5) * 0.4f, turn + (float)i, i);
    const u32 f[31] = {TRIS, g_n, OVER, 0, SCENE_W, SCENE_W, SCENE_H, 0, 0, SCENE_W, SCENE_H, 0, 0x305080u, 1, 1};
    mem_out(FRAME, f, sizeof f);
    int w, h; pic_window(&w, &h);
    const int fit = w * SCENE_H < h * SCENE_W ? w * SCENE_H / SCENE_W : h, wide = fit * SCENE_W / SCENE_H;
    const u32 c[10] = {OVER, SCENE_W, SCENE_W, SCENE_H, (u32)(w - wide) / 2, (u32)(h - fit) / 2, (u32)wide, (u32)fit};
    mem_out(CARD, c, sizeof c);
    if (w2c_port_gpu_draw(NULL, FRAME)) w2c_port_gpu_present(NULL, CARD); else host_log("[scene] not drawn\n");
}

static void *feed(void *stop) { while (!*(volatile int *)stop) scene_show(0.5f, 12); return NULL; }
int scene_save(const char *ppm)
{
    static uint32_t px[SCENE_W * SCENE_H];
    volatile int stop = 0;
    pthread_t t; pthread_create(&t, NULL, feed, (void *)&stop);
    int got = 0;
    for (int k = 0; k < 15 && !got; ++k) got = pic_take(px, SCENE_W, SCENE_H);      /* the first one waits for its shaders */
    stop = 1; pthread_join(t, NULL);
    FILE *f = got ? fopen(ppm, "wb") : NULL;
    if (!f) return 0;
    fprintf(f, "P6 %d %d 255\n", SCENE_W, SCENE_H);
    for (int i = 0; i < SCENE_W * SCENE_H; ++i) { const uint8_t c[3] = {(uint8_t)(px[i] >> 16), (uint8_t)(px[i] >> 8), (uint8_t)px[i]}; fwrite(c, 1, 3, f); }
    return !fclose(f);
}

#ifdef SCENE_MAIN
#include <sys/mman.h>
int main(int n, char **a)
{
    uint8_t *m = mmap(NULL, 1ull << 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (n < 2 || m == MAP_FAILED || !scene_start(m) || !scene_save(a[1])) return 1;
    pic_stop();
    return 0;
}
#endif
