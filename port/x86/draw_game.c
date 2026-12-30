/* port/x86/draw_game.c -- the translated game's pictures. Takes the place of the program's Direct3D (hal/gpu_raster.cpp, gpu_present.cpp) behind the
   same functions: android/native/picture.c draws the 3D on the phone's own graphics chip and lays the 2D over it. Without a screen (X86_SIZE)
   every function here is the program's own. hooks.txt has the names. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "run.h"
#include "hooks.h"
#include "host_x86.h"
#include "moves.h"
#include "picture.h"

#define A(k) L32(c->esp + 4 + 4 * (u32)(k))                 /* a function's arguments, before it is called on */
#define BACKTO(v) do { c->eax = (u32)(v); c->esp += 4; return; } while (0)
/* the program's own, called from here */
static u32 own(Cpu *c, void (*f)(Cpu *), int n, const u32 *a)
{
    const u32 esp = c->esp;
    for (int k = n; k--;) { c->esp -= 4; S32(c->esp, a[k]); }
    c->esp -= 4; S32(c->esp, 0);
    f(c);
    c->esp = esp;
    return c->eax;
}
static u32 g_at;                                            /* what is handed to the host stands there */
static int g_level;                                         /* the picture that comes is a level's */
static u32 g_flat;                                          /* a scene is drawn, no level: see HOOK_scene_tick */
#define PROJ(k) LF(AT_gx_state + 4 + 4 * (k))
#define POS(k) LF(AT_gx_state + 0x44 + 4 * (k))

/* ROUNDED MODELS ("Smooth Models") are half of the work in a level full of fish, and the program rounds what is far away as finely as what is near.
   When there is no time for a picture to every refresh, what stands further away than this stays flat; it comes nearer until there is
   (HOOK_tick_picture). In the camera's units. */
enum { ROUND_NEAR = 60, ROUND_FAR = 600 };
static float g_round = ROUND_FAR;
#include "speed.h"
#include "late.h"
#include "between.h"
void HOOK_smooth_try(Cpu *c)                                 /* rounds one triangle; 0: it stays as it is */
{
    if (g_at && g_level && g_round < ROUND_FAR) {
        float d = 0; for (u32 k = 0; k < 3; ++k) d += POS(12 + k) * POS(12 + k);     /* the model's place, not the triangle's: no gaps within one */
        if (d > g_round * g_round) { S32(AT_smooth_note, 0); BACKTO(0); }
    }
    ORIG_smooth_try(c);
}
void HOOK_smooth_grid(Cpu *c) { if (g_at) S32(AT_smooth_defer, 0); ORIG_smooth_grid(c); }        /* never kept whole for the program's own graphics card */
/* AntiAliasing works on a finished picture on the PC; here the chip draws with soft edges to begin with */
static int g_soft;
void HOOK_edges(Cpu *c) { g_soft = (i32)A(0) != 0; if (g_at) S32(c->esp + 4, 0); ORIG_edges(c); }
/* the level loop calls this when everything of the tick is drawn, before the picture is made */
void HOOK_wipe_render(Cpu *c) { if (c->esp > g_flat) g_flat = 0; ORIG_wipe_render(c); g_level = 1; }
/* g_flat: the stack where the scene began. An online match starts by a jump out of the title's scene into the level loop, and ORIG_scene_tick never comes back: the level loop stands higher */
/* The title and its menus are kept, 8 MB and more a step, for pictures between two steps. Those are never shown: a scene has its 60 steps a second anyway. As its own first lines: nothing kept */
void HOOK_scene_ip(Cpu *c) { if (!g_at) { ORIG_scene_ip(c); return; } S32(AT_ip_tick_ok, 0); BACKTO(0); }
void HOOK_scene_tick(Cpu *c) { const u32 was = g_flat; g_flat = c->esp; ORIG_scene_tick(c); g_flat = was; }
/* Other players between two ticks: moved by the processor, not by a Direct3D card (GPair's mark at 0x14). Not with SM64DS_GHOST_CARD=0: that also takes every
   online picture off the chip, and then there is none between two ticks */
void HOOK_other_pair(Cpu *c) { S8(A(2) + 0x14, 0); BACKTO(0); }
void HOOK_gx_render(Cpu *c) { if (g_flat) g_level = 0; if (!g_between) { lists_say(); tick_ends(); } ORIG_gx_render(c); }

/* ---------------------------------------------------------------- the picture on the chip (host/gpu_host.cpp) */
enum { KEEP_RETIRED = 512, SPARE = 384 };                    /* in g_at: textures that are gone, room for a call */
typedef struct { u32 tris, count, fb, cover; i32 stride, w, h, clip[4], wdepth; u32 clear, filter, generation, toon_shade, toon_rgb, toon_blend, fog_on; float fog_wscale;
    i32 fog_shift; u32 fog_offset; float fog_rgb[3]; u32 fog_tab, retired; i32 nretired, keep; u32 others, nothers; } Frame;             /* PortGpuFrame, and the other players */
typedef struct { u32 fb; i32 stride, w, h, dst[4], fade, white; } Show;                                                                 /* PortGpuCard */
typedef struct { u32 fb; i32 stride, w, h, fade, white, slot; } Compose;                                                                /* PortGpuCompose */
typedef struct { i32 slot, w, h, dst[4]; } Held;                                                                                        /* PortGpuShow */
typedef struct { u32 fb, cover; i32 stride, w, h, rect[4]; u32 outside; i32 fade, white; u32 mask; i32 mask_stride, shown3d, clear; u32 sink; } Settle; /* PortGpuSettle */
_Static_assert(sizeof(Frame) == 124 && sizeof(Settle) == 68, "port_host.h");
#define F(o) L32(f + (o))                                   /* GxGpuFrame of 1.3.6 */
enum { F_TRIS = 0, F_COUNT = 4, F_FB = 8, F_COVER = 0x10, F_STRIDE = 0x18, F_CW = 0x1C, F_CH = 0x20, F_PX = 0x24, F_PY = 0x28, F_PW = 0x2C, F_PH = 0x30, F_CLIP = 0x34,
    F_WDEPTH = 0x4C, F_FILTER = 0x50, F_GENERATION = 0x54, F_CLEAR = 0x58, F_TOON = 0x5C, F_FOG_ON = 0x68, F_FOG_RGB = 0x78, F_FOG_TAB = 0x84, F_FULL = 0x10C, F_PROBE = 0x110,
    F_PLANES = 0x114, F_AA = 0x11C, F_PRE_NEEDED = 0x120, F_PRE = 0x124, F_OUT = 0x128, F_KEEP = 0x12C, F_SETTLE = 0x130, F_SINK = 0x138, F_OUTSIDE = 0x13C, F_NGRIDS = 0x144, F_PROBE_GRIDS = 0x150,
    F_LATE = 0x154, F_PROBE_DEFER = 0x15C, F_FINISH = 0x160, F_PRE_READ = 0x164, F_PRE_ARG = 0x168, F_OTHERS = 0x16C, F_NOTHERS = 0x170, F_NEW = 0x174, F_END = 0x1A8 };
static struct { i32 fade, white; u32 mask; i32 mask_stride, shown3d, clear; } g_card, g_tick;      /* what the 2D says about the picture */
static int g_kept, g_kept_w, g_kept_h, g_ok[3], g_in_on, g_in_fade, g_in_white;
static int card_ok(void) { return (int)w2c_port_gpu_card_ok(NULL); }
static i32 low(i32 a, i32 b) { return a < b ? a : b; }
static i32 high(i32 a, i32 b) { return a > b ? a : b; }
static i32 fade256(i32 v) { return high(0, low(v, 4096)); }
#define AWAY(call) (win_leave(), r_ = (u32)(call), host_rest(), win_enter(), r_)          /* the others go on while the host works */

static struct { u32 at, serial; i32 stride, h, rect[4]; int live, fresh; } g_text[2];      /* what the program writes itself (text_begin); fresh: since the last picture */
/* a sheet's pixel over a picture's: a colour with its alpha, or alpha 0 and by how much what lies under it gets darker (as in compose.frag) */
static u32 over(u32 s, u32 d)
{
    const u32 a = s >> 24; u32 r = 0xFF000000u;
    if (!s) return d;
    for (u32 k = 0; k < 24; k += 8) { const u32 v = d >> k & 255; r |= (a ? (v * (255 - a) + (s >> k & 255) * a) / 255 : v >> (s & 31)) << k; }
    return r;
}
static void write_on(u32 px, i32 stride, i32 w, i32 h)       /* the sheets, onto a picture that leaves the chip halfway through a tick ("MATCH OVER") */
{
    for (u32 k = 0; k < 2; ++k) if (g_text[k].fresh) {
        const i32 *r = g_text[k].rect;
        for (i32 y = r[1]; y < low(r[3], h); ++y) for (i32 x = r[0]; x < low(r[2], w); ++x) {
            const u32 to = px + 4u * (u32)(y * stride + x);
            S32(to, over(L32(g_text[k].at + 4u * (u32)(y * g_text[k].stride + x)), L32(to)));
        }
    }
}
static u32 draw(Cpu *c, u32 f)
{
    u32 r_;
    if (!f) return 0;
    if (F(F_SETTLE) == 1) {                                 /* the overlay is in fb: make it the finished picture, in place */
        if (!g_kept) return 0;
        const Settle s = {F(F_FB), F(F_COVER), (i32)F(F_STRIDE), (i32)F(F_CW), (i32)F(F_CH), {(i32)F(F_PX), (i32)F(F_PY), (i32)F(F_PW), (i32)F(F_PH)}, F(F_OUTSIDE),
                          g_card.fade, g_card.white, g_card.mask, g_card.mask_stride, g_card.shown3d, g_card.clear, F(F_SINK)};
        memcpy(AT(g_at), &s, sizeof s);
        AWAY(w2c_port_gpu_settle(NULL, g_at));
        if (r_) write_on(F(F_FB), (i32)F(F_STRIDE), (i32)F(F_CW), (i32)F(F_CH));
        g_kept = 0; memset(&g_card, 0, sizeof g_card);
        if (F(F_OUT)) { S32(F(F_OUT) + 4, 0); S32(F(F_OUT) + 0x18, r_ && F(F_SINK)); }        /* without the 3D alone, black counters over a settled picture (after a star) are lost between two ticks */
        return r_ != 0;
    }
    if (F(F_PLANES) || F(F_SETTLE) || F(F_FINISH) || F(F_PROBE_GRIDS) || F(F_PROBE_DEFER)) return 0;
    const int whole = !F(F_PX) && !F(F_PY) && F(F_PW) == F(F_CW) && F(F_PH) == F(F_CH);
    if (F(F_PROBE)) {
        for (u32 o = F_NEW; o < F_END; o += 4) if (F(o)) return 0;            /* asks for something this does not know */
        return !F(F_FULL) ? 0 : F(F_KEEP) && card_ok() && !F(F_AA) && whole ? 3 : 2;
    }
    if (!F(F_FULL) || F(F_NGRIDS)) return 0;
    for (u32 o = F_NEW; o < F_END; o += 4) { static u8 said[F_END]; if (F(o) && !said[o]++) fprintf(stderr, "[draw] a picture with %x at +%x\n", F(o), o); }
    if (F(F_KEEP) && (!card_ok() || F(F_AA) || F(F_PRE) || F(F_PRE_NEEDED) || !whole)) {
        static int said; if (!said++) fprintf(stderr, "[draw] a picture that was to stay on the chip is drawn by the processor: card %d aa %d pre %x %d whole %d\n", card_ok(), F(F_AA), F(F_PRE), F(F_PRE_NEEDED), whole);
        return 0;
    }
    g_kept = 0; memset(&g_card, 0, sizeof g_card); g_text[0].fresh = g_text[1].fresh = 0;

    Frame g = {.tris = F(F_TRIS), .count = F(F_COUNT), .fb = F(F_FB), .cover = F(F_COVER), .stride = (i32)F(F_STRIDE), .w = (i32)F(F_CW), .h = (i32)F(F_CH), .wdepth = (i32)F(F_WDEPTH),
        .clear = F(F_CLEAR), .filter = F(F_FILTER), .generation = F(F_GENERATION), .toon_shade = F(F_TOON), .toon_rgb = F(F_TOON + 4), .toon_blend = F(F_TOON + 8),
        .fog_on = F(F_FOG_ON), .fog_wscale = LF(f + F_FOG_ON + 4), .fog_shift = (i32)F(F_FOG_ON + 8), .fog_offset = F(F_FOG_ON + 12), .fog_tab = f + F_FOG_TAB, .retired = g_at + KEEP_RETIRED,
        .keep = F(F_KEEP) != 0, .others = F(F_OTHERS), .nothers = F(F_OTHERS) ? F(F_NOTHERS) : 0};       /* others: the players of an online world who are not in the party, see-through (gx_set_ghost_layer) */
    if (g_mine.in) g.wdepth = (i32)g_tw.wdepth; else if (!g_between) g_tw.wdepth = (u32)g.wdepth;          /* found out triangle by triangle */
    pic_look(g_soft, (int)CALL(c, AT_set_filter)); pic_rate((int)CALL(c, AT_set_rate));
    const i32 px = (i32)F(F_PX), py = (i32)F(F_PY), px1 = px + (i32)F(F_PW), py1 = py + (i32)F(F_PH), *k = (const i32 *)AT(f + F_CLIP);
    const int none = k[2] <= k[0] || k[3] <= k[1];
    g.clip[0] = none ? px : high(k[0], px); g.clip[1] = none ? py : high(k[1], py); g.clip[2] = none ? px1 : low(k[2], px1); g.clip[3] = none ? py1 : low(k[3], py1);
    for (u32 i = 0; i < 3; ++i) g.fog_rgb[i] = LF(f + F_FOG_RGB + 4 * i);
    const u32 a[2] = {g.retired, 256};
    g.nretired = (i32)own(c, ORIG_gx_retired, 2, a);
#ifdef LISTS_TEST                                          /* S=-DLISTS_TEST build-lib.sh DIR: a line per tick's picture, to compare two builds: how many triangles, and their corners */
    if (!g_between) { u64 h = 14695981039346656037ull; for (u32 i = 0; i < g.count; ++i) for (u32 o = 0; o < 168; o += 4) h = (h ^ L32(g.tris + 204 * i + o)) * 1099511628211ull; fprintf(stderr, "[lists] %u %016llx\n", g.count, (unsigned long long)h); }
#endif
    memcpy(AT(g_at), &g, sizeof g);
    if (!AWAY(w2c_port_gpu_draw(NULL, g_at))) return 0;
    const u32 out = F(F_OUT);
    if (g.keep) { g_kept = 1; g_kept_w = g.w; g_kept_h = g.h; if (out) S32(out + 0x10, 1); return 2; }
    if (F(F_LATE) && F(F_PRE_READ)) CALL(c, F(F_PRE_READ), F(F_PRE_ARG));     /* the clears, while the chip works */
    win_leave(); w2c_port_gpu_read(NULL, F(F_FB), F(F_COVER)); win_enter();
    return F(F_FULL) == 2 || out ? 2 : 1;
}
W(port_draw, -1) { return draw(c, a[0]); }

void HOOK_gpu_configure(Cpu *c)
{
    if (!host_on() || !w2c_port_gpu_ready(NULL)) { ORIG_gpu_configure(c); return; }
    g_at = heap_get(KEEP_RETIRED + 4 * 256);
    S32(AT_gpu_on, 1); S32(AT_gpu_started, 1);
    const u32 f = win_function("port_draw");
    own(c, ORIG_gx_set_gpu, 1, &f);
    const u32 none = 0; own(c, ORIG_edges, 1, &none);        /* the settings were read before this */
    BACKTO(0);
}

/* ---------------------------------------------------------------- the 2D over it, and the present */
#define MINE(name) if (!g_at) { ORIG_##name(c); return; }
/* RenderScale is only the 2D's here, which the processor puts together for every picture; the 3D always has the screen's own resolution.
   The program asks before g_at is there. shortcut: 4 at most (768 rows, drawn larger with sharp edges); more only costs pictures. Raise it when a phone has shown it can */
static void scale4(Cpu *c) { if ((i32)c->eax > 4 && host_on()) c->eax = 4; }
void HOOK_scale(Cpu *c) { ORIG_scale(c); scale4(c); }
void HOOK_scale_auto(Cpu *c) { ORIG_scale_auto(c); scale4(c); }
void HOOK_present_enabled(Cpu *c) { MINE(present_enabled) BACKTO(card_ok()); }
void HOOK_card_held(Cpu *c) { MINE(card_held) BACKTO(g_kept); }
void HOOK_card_fade(Cpu *c) { MINE(card_fade) if (g_kept) { g_card.fade = fade256((i32)A(0) * 256); g_card.white = A(1) != 0; } BACKTO(0); }
void HOOK_card_fade256(Cpu *c) { MINE(card_fade256) if (g_kept) { g_card.fade = fade256((i32)A(0)); g_card.white = A(1) != 0; } BACKTO(0); }
void HOOK_card_mask(Cpu *c) { MINE(card_mask) if (g_kept) { g_card.mask = A(0); g_card.mask_stride = (i32)A(1); g_card.shown3d = A(2) != 0; g_card.clear = A(3) != 0; } BACKTO(0); }
void HOOK_card_fade_recorded(Cpu *c) { MINE(card_fade_recorded) BACKTO(g_kept && g_card.fade > 0); }
/* what the PC's card does to the 2D between two ticks (moves.h). shortcut: not its veil, a wipe moves with the ticks */
void HOOK_card_veil(Cpu *c) { MINE(card_veil) BACKTO(0); }
static void boxes(i32 (*to)[4], u32 at, int n) { memcpy(to, AT(at), 16 * (size_t)n); }
void HOOK_card_slide(Cpu *c)                    /* how many (-1: none), boxes, right, down */
{
    MINE(card_slide)
    const int n = A(1) && (i32)A(0) > 0 ? low((i32)A(0), 7) : 0;
    if (n) boxes(vr_moves.hud, A(1), n);
    for (int i = 0; i < n; ++i) { vr_moves.to[i][0] = (i32)L32(A(2) + 4 * (u32)i); vr_moves.to[i][1] = (i32)L32(A(3) + 4 * (u32)i); }
    vr_moves.slide = n;
    BACKTO(0);
}
void HOOK_card_shot(Cpu *c) { MINE(card_shot) BACKTO(0); }
void HOOK_between_cut(Cpu *c)                   /* the text box, what is open of it */
{
    MINE(between_cut)
    vr_moves.cut = A(0) && A(1);
    if (vr_moves.cut) { boxes(&vr_moves.outer, A(0), 1); boxes(&vr_moves.inner, A(1), 1); }
    BACKTO(0);
}
void HOOK_between_closing(Cpu *c) { MINE(between_closing) vr_moves.closing = A(0) != 0; BACKTO(0); }
void HOOK_between_glide(Cpu *c)                 /* how many, boxes, zones, right, down, bands or 0 */
{
    MINE(between_glide)
    const int n = A(1) && A(2) && A(3) && A(4) && (i32)A(0) > 0 ? low((i32)A(0), 3) : 0;
    if (n) { boxes(vr_moves.rect, A(1), n); boxes(vr_moves.zone, A(2), n); }
    for (int i = 0; i < n; ++i) {
        const u32 k = 4 * (u32)i;
        vr_moves.by[i][0] = (i32)L32(A(3) + k); vr_moves.by[i][1] = (i32)L32(A(4) + k); vr_moves.band[i] = A(5) ? (i32)L32(A(5) + k) : 0;
    }
    vr_moves.glide = n;
    BACKTO(0);
}
void HOOK_between_scroll(Cpu *c)                /* box, how far down */
{
    MINE(between_scroll)
    vr_moves.scroll = A(0) ? high(0, (i32)A(1)) : 0;
    if (vr_moves.scroll) boxes(&vr_moves.lines, A(0), 1);
    BACKTO(0);
}
void HOOK_between_veil(Cpu *c) { MINE(between_veil) BACKTO(0); }
void HOOK_between_patch(Cpu *c)                 /* box, pixels, stride */
{
    MINE(between_patch)
    vr_moves.patch = 0;
    if (!A(0) || !A(1)) BACKTO(0);
    boxes(&vr_moves.piece, A(0), 1);
    const i32 *r = vr_moves.piece, w = r[2] - r[0], h = r[3] - r[1], stride = (i32)A(2);
    if (w < 1 || h < 1 || w > stride || w > 4096 || h > 4096) BACKTO(0);
    static i32 have;
    if (have < w * h) { free(vr_moves.px); vr_moves.px = malloc(4 * (size_t)w * (size_t)h); have = vr_moves.px ? w * h : 0; }
    if (!have) BACKTO(0);
    for (i32 y = 0; y < h; ++y) memcpy(vr_moves.px + y * w, AT(A(1) + 4 * (u32)(y * stride)), 4 * (size_t)w);
    vr_moves.patch = 1;
    BACKTO(0);
}
void HOOK_between_fade(Cpu *c) { MINE(between_fade) g_in_on = 1; g_in_fade = fade256((i32)A(0) * 256); g_in_white = A(1) != 0; BACKTO(0); }
void HOOK_between_fade256(Cpu *c) { MINE(between_fade256) g_in_on = 1; g_in_fade = fade256((i32)A(0)); g_in_white = A(1) != 0; BACKTO(0); }
void HOOK_between_fade_off(Cpu *c) { MINE(between_fade_off) g_in_on = 0; BACKTO(0); }

static i32 g_wide;                              /* the 2D layer's rows, in points: known with the first picture */
#include "two.h"
#include "lower.h"

/* a brightness mask limits the fade pixel by pixel */
static void masked(void) { pic_mask(g_card.mask, g_card.mask_stride, g_card.shown3d, g_card.clear); }
static u32 compose(u32 overlay, i32 stride, int slot, i32 fade, i32 white)
{
    u32 r_;
    if (!g_kept || !overlay) return 0;
    const Compose p = {overlay, stride, g_kept_w, g_kept_h, fade, white, slot};
    memcpy(AT(g_at), &p, sizeof p);
    return (g_ok[slot] = AWAY(w2c_port_gpu_compose(NULL, g_at)) != 0) ? (u32)slot : 0;
}
void HOOK_card_compose(Cpu *c)                  /* the tick's picture: its "view" is the number of the host's target */
{
    MINE(card_compose)
    g_ok[1] = g_ok[2] = 0;
    if (!card_ok()) BACKTO(0);
    masked();
    g_tick = g_card; g_wide = (i32)A(1);
    BACKTO(compose(A(0), (i32)A(1), 1, g_card.fade, g_card.white));
}
void HOOK_card_between(Cpu *c)
{
    MINE(card_between)
    g_ok[2] = 0;
    if (!card_ok() || !g_ok[1]) BACKTO(0);
    if (g_kept) g_card = g_tick;
    masked();
    BACKTO(compose(A(0), (i32)A(1), 2, g_in_on ? g_in_fade : g_tick.fade, g_in_on ? g_in_white : g_tick.white));
}
void HOOK_card_view(Cpu *c) { MINE(card_view) const u32 s = A(0); BACKTO((s == 1 || s == 2) && g_ok[s] ? s : 0); }

void HOOK_present_card(Cpu *c)                  /* window, overlay, stride, w, h, x, y, w, h, ... */
{
    MINE(present_card)
    u32 r_;
    if (!g_kept || !A(1) || (i32)A(3) != g_kept_w || (i32)A(4) != g_kept_h) BACKTO(0);
    masked();
    const Show s = {A(1), (i32)A(2), (i32)A(3), (i32)A(4), {(i32)A(5), (i32)A(6), (i32)A(7), (i32)A(8)}, g_card.fade, g_card.white};
    memcpy(AT(g_at), &s, sizeof s);
    BACKTO((i32)AWAY(w2c_port_gpu_present(NULL, g_at)) >= 0);
}
void HOOK_present_retained(Cpu *c)              /* window, view, w, h, x, y, w, h, ... */
{
    MINE(present_retained)
    u32 r_;
    const u32 slot = A(1);
    if ((slot != 1 && slot != 2) || !g_ok[slot]) BACKTO(0);
    const Held s = {(i32)slot, (i32)A(2), (i32)A(3), {(i32)A(4), (i32)A(5), (i32)A(6), (i32)A(7)}};
    memcpy(AT(g_at), &s, sizeof s);
    BACKTO((i32)AWAY(w2c_port_gpu_show(NULL, g_at)) >= 0);
}
void HOOK_present_frame(Cpu *c)                 /* window, pixels from the top, stride, w, h, x, y, w, h, ... */
{
    MINE(present_frame)
    const i32 dst[4] = {(i32)A(5), (i32)A(6), (i32)A(7), (i32)A(8)};
    if (!title_shown(c, A(1), (i32)A(2), (i32)A(3), (i32)A(4), dst) && !two_halves(c, A(1), (i32)A(2), (i32)A(3), (i32)A(4), dst)) host_show(A(1), A(3), A(4), (i32)A(2) * 4, dst);
    BACKTO(1);
}
/* What the program writes itself, two sheets: 0 the names of other players (under the 2D), 1 chat, player list and such (over everything). The host lays them over the 2D (picture.c). */
static void text_off(u32 k) { static const i32 none[4]; g_text[k].live = 0; pic_text((int)k, 0, 0, none); }
void HOOK_text_ready(Cpu *c) { MINE(text_ready) BACKTO(g_kept); }
void HOOK_text_begin(Cpu *c)                    /* sheet, stride, rows: an empty sheet */
{
    MINE(text_begin)
    const u32 k = A(0); const i32 stride = (i32)A(1), h = (i32)A(2);
    if (k > 1 || stride < 1 || h < 1 || stride > 4096 || h > 4096 || !g_kept) BACKTO(0);
    const i32 *r = g_text[k].rect;
    if (g_text[k].stride != stride || g_text[k].h != h) {
        const u32 at = win_alloc(0, 4u * (u32)stride * (u32)h, 0x3000, 4);       /* shortcut: the old one stays; the program has one size */
        if (!at) BACKTO(0);
        g_text[k].at = at; g_text[k].stride = stride; g_text[k].h = h;
    } else for (i32 y = r[1]; y < r[3]; ++y) memset(AT(g_text[k].at + 4u * (u32)(y * stride + r[0])), 0, 4u * (size_t)(r[2] - r[0]));
    memset(g_text[k].rect, 0, sizeof g_text[k].rect);
    text_off(k);
    BACKTO(g_text[k].at);
}
void HOOK_text_end(Cpu *c)                      /* sheet, the box drawn in, a box per row, tick */
{
    MINE(text_end)
    const u32 k = A(0);
    if (k > 1 || !g_text[k].at || !A(1)) BACKTO(0);
    i32 *r = g_text[k].rect; const i32 *b = (const i32 *)AT(A(1));
    r[0] = high(0, b[0]); r[1] = high(0, b[1]); r[2] = low(g_text[k].stride, b[2]); r[3] = low(g_text[k].h, b[3]);
    if (r[2] <= r[0] || r[3] <= r[1]) memset(r, 0, 16);
    g_text[k].live = g_text[k].fresh = 1; g_text[k].serial = A(3);
    pic_text((int)k, g_text[k].at, g_text[k].stride, r);
    BACKTO(1);
}
/* ITS MESSAGES AND THE DEBUG MENU go straight into the finished picture, which then is a flat one as long as they are there. In a level they go onto
   the sheet of the chat, which is written on every tick before them. */
static u32 g_sheet;                             /* its OvlSurface: pixels, stride, 1 + which sheet, box, rows */
void HOOK_sheet_begin(Cpu *c)                   /* where the answer goes, sheet, the picture */
{
    const u32 out = A(0), k = A(1);
    ORIG_sheet_begin(c);
    if (!g_sheet) g_sheet = heap_get(20);
    if (k == 1) memcpy(AT(g_sheet), AT(out), 20);
}
void HOOK_sheet_end(Cpu *c) { ORIG_sheet_end(c); }
static void on_sheet(Cpu *c, void (*f)(Cpu *))
{
    if (!g_at || !g_kept || !g_level || !g_text[1].live || !g_sheet || L32(g_sheet + 8) != 2 || L32(A(0) + 8)) { f(c); return; }
    own(c, f, 1, &g_sheet);
    own(c, ORIG_sheet_end, 1, &g_sheet);
    BACKTO(0);
}
void HOOK_toast(Cpu *c) { on_sheet(c, ORIG_toast); }
void HOOK_menu(Cpu *c) { if (L32(AT_menu_on)) on_sheet(c, ORIG_menu); else ORIG_menu(c); }        /* its other pages want a picture of the window's size */
void HOOK_text_reset(Cpu *c) { MINE(text_reset) text_off(0); text_off(1); BACKTO(0); }
void HOOK_text_apply(Cpu *c) { MINE(text_apply) BACKTO(0); }
void HOOK_text_pin(Cpu *c) { MINE(text_pin) BACKTO(0); }          /* "keep it as it is": then it is written again */
void HOOK_text_pinned(Cpu *c) { MINE(text_pinned) BACKTO(0); }
void HOOK_tag_put(Cpu *c) { MINE(tag_put) BACKTO(1); }            /* a name as a sprite: the program writes ticks from its own copy */
void HOOK_tag_size(Cpu *c) { MINE(tag_size) BACKTO(0); }          /* and has no sprites for the pictures between */
void HOOK_tag_draw(Cpu *c) { MINE(tag_draw) BACKTO(0); }
void HOOK_present_repeat_skip(Cpu *c) { MINE(present_repeat_skip) BACKTO(0); }

/* EVERY REFRESH A PICTURE OF ITS OWN. After a tick's work the program draws the pictures between two ticks when it finds a moment for one, each for that moment:
   two to four of them, at uneven steps. The screen takes one from the row (picture.c) at every refresh, so here a tick makes as many as it has refreshes, at even
   steps, at once. The row is the slack for a tick that takes longer. */
/* What shakes the game's camera is felt in a gamepad, as hard as it shakes, and a blow is: as in vr_game.c. The game itself never asks for it. */
void HOOK_shake(Cpu *c)
{
    const u32 now = c->ecx + 0x134;
    const i32 was = (i32)L32(now);
    ORIG_shake(c);
    if ((i32)L32(now) > was) host_shake(fminf(1, 0.8f * (float)(i32)L32(now) / 0xC000), 0.15f);
}
static void hurt_feel(void)                                 /* not the breath that runs out under water, which goes in small steps */
{
    static i32 was;
    const u32 me = L8(AT_me);
    const i32 now = me < 16 ? (i16)L16(AT_health + 2 * me) : 0;
    if (was - now >= 0x100) host_shake(0.7f, 0.2f);
    was = now;
}
void HOOK_tick_picture(Cpu *c)
{
    hurt_feel(); g_mods_known = 0;
    enum { FULL, LEVEL, DRAWN, REFRESH, TURN, ONE, FEWER, REASONS };
    static int why[REASONS], ticks; static double spent_all, cost_all;        /* the log says once a minute what kept the pictures between away */
    if (++ticks == 1800) {
        fprintf(stderr, "[pic] 1800 ticks: %d with all pictures between, %d with fewer; without: not a level %d, drawn already %d, no refresh %d, not our turn %d, no time or one a tick %d; a tick's work %.1f ms, a picture %.1f ms\n",
            why[FULL], why[FEWER], why[LEVEL], why[DRAWN], why[REFRESH], why[TURN], why[ONE], 1e3 * spent_all / 1800, cost_all / 1800);
        memset(why, 0, sizeof why); ticks = 0; spent_all = cost_all = 0;
    }
    if (g_at && g_level) S64(AT_tick_pace, win_now());                        /* without time to spare lately it would show the tick's picture at once, and never find any on a slow phone */
    ORIG_tick_picture(c);
    int64_t last, period = 0; int waiting;
    const int no = !g_at || !g_kept || !g_level ? LEVEL : !L32(AT_tick_waits) ? DRAWN : !pic_refresh(&last, &period, &waiting) ? REFRESH : !x86_call(c, AT_tick_owns, 0, NULL) ? TURN : 0;
    if (no) { ++why[no]; return; }
    const double len = (double)L64(AT_tick_len) / 1e7, spent = (double)(i64)(win_now() - L64(AT_tick_t0)) / 1e7;
    const int rate = (int)CALL(c, AT_set_rate);
    /* 144 Hz is 4.8 refreshes a tick: 5, 5, 5, 5, 4. Always 5 would fill the row until the game waits for it. Close to a whole number it is that one: the period is measured */
    static double owed;
    const double exact = len * 1e9 / (double)period;
    owed = fabs(exact - floor(exact + 0.5)) < 0.1 ? 0 : owed + exact - floor(exact);
    const int refreshes = owed == 0 ? (int)(exact + 0.5) : (int)exact + (owed >= 1);
    if (owed >= 1) owed -= 1;
    int n = refreshes;
    if (rate > 0 && rate * (double)period < 0.99e9 && n > (int)(len * rate + 0.5)) n = (int)(len * rate + 0.5);  /* FrameRate: no more than that, evenly */
    while (n > 8) n = (n + 1) / 2;                                            /* a monitor beyond 240 Hz: each picture stays for more than one refresh */
    double cost; memcpy(&cost, AT(AT_tick_cost), 8);
    spent_all += spent; cost_all += cost; speed_tick(spent, cost);
    const double need = (spent + 1.04e-3 * cost * (n - 1)) / len;             /* of the time there is */
    host_work((int64_t)(need * len * 1e9), (int64_t)((g_speed.on > 0 ? 0.1 : 0.7) * len * 1e9));      /* measured (speed.h) at the full clock, not at the one that is just enough */
    if (need > 0.95) g_round = fmaxf(ROUND_NEAR, g_round * 0.94f);
    else if (need < 0.8) g_round = fminf(ROUND_FAR, g_round * 1.005f);
    if (n < 2 || n > 8) { ++why[ONE]; pic_hold(1); return; }
    /* Not enough time for all of them: half as many, each up for twice as long, and so on, by what the last ticks took. One slow tick leaves out its own only. The
       pictures in the row are shown meanwhile, so half of that time may be used too; the next tick then starts later and waits less. */
    static int part = 1, good, hold = 1; static double usual;
    const double room = len + (double)(waiting * hold) * (double)period / 2e9;
    usual += (spent - usual) / 8;
#define TAKES(t, k) ((t) + 1.04e-3 * cost * (n / (k) - 1))
    if (part > n) part = 1;
    good = part > 1 && TAKES(usual, part / 2) < 0.93 * len ? good + 1 : 0;
    if (good > 20) { part /= 2; good = 0; }
    while (part < n && TAKES(usual, part) > len) { part *= 2; good = 0; }
    int now = part;
    while (now < n && TAKES(spent, now) > room) now *= 2;
    /* A phone gives its cores and its chip the clock that the pictures it gets need (MediaTek's fpsgo, fstb.c: target_limit = iter->queue_fps), so with half of them there is never time for more: the
       Galaxy A72 stayed at 30 a second and does 60, the Oppo Find X9 Pro at 60 and does 120. So where nearly all would fit, all are made for a second now and then, and the clock follows. Each time
       that did not help the next one waits twice as long, up to 16 seconds. */
    static int short_for, fine_for, again = 60;
    if (part == 1) { short_for = 0; if (++fine_for == 300) again = 60; }
    else {
        fine_for = 0;
        if (++short_for > again && TAKES(usual, 1) < 1.15 * len) now = 1;
        if (short_for >= again + 30) { short_for = 0; if (again < 480) again *= 2; }
    }
#undef TAKES
    ++why[now == 1 ? FULL : now < n ? FEWER : ONE];
    n = n / now > 1 ? n / now : 1;
    static int full; full = waiting < 2 ? 0 : waiting * hold > refreshes ? full + 20 : full + 1;
    pic_hold(hold = refreshes / n > 1 ? refreshes / n : 1);
    if (full > 60 && n > 1) { full = 0; --n; }                                /* two seconds with more in the row than it needs, or a few ticks with a whole one: one less, so what is seen is newer */
    for (int k = 1; k < n; ++k) {
        const double at = (double)k / n; u32 a[2]; memcpy(a, &at, 8);
        x86_call(c, AT_tick_alpha, 2, a);
    }
    S32(AT_tick_shown, 0);                                                    /* or it asks whether there is time for the tick's own */
    S32(AT_tick_waits, 0);
    CALL(c, AT_tick_plain, g_at + SPARE, 0, 0);
}
