/* port/x86/two.h -- included by draw_game.c: a device with two screens has the DS's lower one on its second (android/native/second.c), and nothing of it on the first. */
#include "second.h"

enum { ROW = 2736 };                                        /* the program's 2D pictures have rows of this length, whatever they show (g_wide, but that is only known while the graphics chip puts the picture together) */
#include "title.h"
static int g_two;                                           /* there is a second screen, for this picture */
static struct { u32 at; i32 room, k; int open, made; } g_low;                         /* the lower screen on its own, k times the DS's size, rows as long as the 2D's */
void HOOK_low_decor(Cpu *c) { if (g_two) BACKTO(0); ORIG_low_decor(c); }              /* the map's plate, and its name */
void HOOK_low_plaque(Cpu *c) { if (g_two) BACKTO(0); ORIG_low_plaque(c); }
void HOOK_low_arrows(Cpu *c) { if (g_two && !CALL(c, AT_low_stacked)) BACKTO(0); ORIG_low_arrows(c); }                       /* "look at the map" */
void HOOK_low_body(Cpu *c) { ORIG_low_body(c); if (g_two) S32(AT_low_live, 0); }         /* no corner to be left out when the picture gets darker */
/* in the corner it goes away for a cutscene, a menu or its switch: here it has a place of its own */
void HOOK_low_wanted(Cpu *c) { if (g_two && !CALL(c, AT_low_stacked)) BACKTO(1); ORIG_low_wanted(c); }
void HOOK_low_shown(Cpu *c) { if (g_two && !CALL(c, AT_low_stacked)) BACKTO(1); ORIG_low_shown(c); }
static int low_into(const u32 (*from)[256], u32 *to, i32 stride, i32 tw, i32 th, i32 x0, i32 y0, i32 num, i32 den);
static void low_own(const u32 (*from)[256])                 /* instead of the way into the corner (lower.h) */
{
    g_low.made = 0;
    if (!g_low.open) return;
    const i32 k = second_scale(), need = ROW * 192 * k * 4;
    if (g_low.room < need) { g_low.at = win_alloc(0, (u32)need, 0x3000, 4); g_low.room = g_low.at ? need : 0; }      /* shortcut: the smaller one stays; screens change seldom */
    if (!g_low.at) return;
    g_low.k = k;
    g_low.made = low_into(from, (u32 *)(void *)AT(g_low.at), ROW, 256 * k, 192 * k, 0, 0, k, 1);
}
void HOOK_low_paint(Cpu *c)                                 /* picture, x, y, how many times larger, and smaller, which: the map, which release 1.3.9 lays over the rest of the lower screen in the size it has there */
{
    if (!g_two) { ORIG_low_paint(c); return; }
    if (g_low.open && g_low.made) { const u32 a[6] = {g_low.at, 0, 0, (u32)g_low.k, 1, A(5)}; own(c, ORIG_low_paint, 6, a); }
    BACKTO(0);                                              /* nor into the pictures between two ticks */
}
void HOOK_low_frame(Cpu *c)                                 /* a tick's end: the program draws the lower screen for itself and then into the corner */
{
    const u32 is = c->eax; const int page = title_tick(c); c->eax = is;
    g_two = second_there() && !page; g_low.open = g_two; g_low.made = 0;
    ORIG_low_frame(c);
    g_low.open = 0;
    if (page) return;                                       /* title.h */
    if (!g_two) { second_cut(NULL, NULL, NULL); return; }
    const u32 eax = c->eax;
    if (!CALL(c, AT_low_stacked)) {
        int x, y;
        second_cut(NULL, NULL, NULL);
        if (g_low.made) second_show((const u32 *)(const void *)AT(g_low.at), ROW, 256 * g_low.k, 192 * g_low.k);
        else second_show((const u32 *)(const void *)AT(AT_low_screen), 256, 256, 192);
        if (second_pen(&x, &y)) { const u32 a[3] = {(u32)x, (u32)y, 2}; x86_call(c, AT_low_touch, 3, a); }
    }
    c->eax = eax;
}
/* A finished picture with both screens in it: 1, and what is left for the first screen */
static int two_halves(Cpu *c, u32 px, i32 stride, i32 w, i32 h, const i32 dst[4])
{
    if (!g_two || !CALL(c, AT_low_stacked)) return 0;
    const u32 lay = CALL(c, AT_low_layout);
    if (!lay) return 0;
    const i32 all = (i32)L32(lay + 0x18), top = (i32)L32(lay + 0x20), end = (i32)L32(lay + 0x24), bottom = (i32)L32(lay + 0x2C), one = end - top;       /* StackLayout: h, top_y, band_y, bottom_y */
    if (all < 2 || one < 1 || top < 0 || bottom < end || bottom + one > all) return 0;
    const i32 y0 = top * h / all, y1 = end * h / all, l0 = bottom * h / all, l1 = (bottom + one) * h / all;
    int sw, sh; pic_window(&sw, &sh);
    const i32 tw = low(sw, sh * w / (y1 - y0)), th = tw * (y1 - y0) / w, up[4] = {(sw - tw) / 2, (sh - th) / 2, tw, th};
    const i32 lw = low(w, (l1 - l0) * 4 / 3), lx = (w - lw) / 2;                                     /* a wide picture is wider in its lower half too, with nothing there */
    const float half[6] = {(float)y0 / (float)h, (float)y1 / (float)h, (float)l0 / (float)h, (float)l1 / (float)h, (float)lx / (float)w, (float)(lx + lw) / (float)w};
    second_cut(dst, up, half);
    second_show((const u32 *)(const void *)AT(px + (u32)((l0 * stride + lx) * 4)), stride, lw, l1 - l0);
    host_show(px + (u32)(y0 * stride * 4), (u32)w, (u32)(y1 - y0), stride * 4, up);
    return 1;
}
