/* port/x86/between.h -- THE PICTURES BETWEEN TWO TICKS, for draw_game.c. The program draws one by going through all commands of the tick again with every
   matrix on its way from the tick before: as much work as the tick's own picture, though only matrices are different. Here the corners of the tick are kept as
   the game sent them, with which matrices and material each has. For a picture the commands are gone through for the matrices alone, and then every corner
   gets its place, light and texture by the program's own formulas.
   IT CHECKS ITSELF: the tick's corners are worked out the same way first, and have to come out as the program has them. If one does not, if a triangle came
   from somewhere else or a command is missing, or in a program whose lists are not where these numbers say, the picture is drawn the program's way. */
#include <stddef.h>
enum { TRI = 0xCC, VERT = 56, V_VIEW = 28, T_LOOK = 3 * VERT, STRIP = 4096 };
/* in the program's State */
enum { S_COLOR = 0x11D0, S_U = 0x11D4, S_RAW_U = 0x11DC, S_ATTR = 0x11FC, S_RAW = 0x1200, S_STRIP = 0x1208, S_PRIM = 0x11F8, S_NORMAL = 0x1224, S_LIT = 0x1230, S_VP = 0x123C, S_MATERIAL = 0x1270, S_TRIS = 0x12F8, S_GRID = 0x15A4 };
/* and in its record of the tick: the commands (16 bytes: kind, command, ...), how many, the group of each, which one comes after each when corners are not wanted */
enum { R_EV = 0, R_GROUP = 0x54, R_SEALED = 0x13DC, R_NEXT = 0x1474, R_NEXT_OK = 0x1480, R_FIGURE = 0x1494 };
#define GS(o) (AT_gx_state + (o))
typedef struct { float pos[16], proj[16], tex[16], vec[16]; } Mats;
typedef struct { float diffuse[3], ambient[3], emission[3]; struct { float d[3], c[3]; } light[4]; u32 mask; } Material;
_Static_assert(sizeof(Material) == S_TRIS - S_MATERIAL, "State");
typedef struct { u32 cmd; Mats m; } Run;                                         /* the matrices of the corners up to here; cmd: how many matrix commands came before the next */
typedef struct { i16 raw[3]; u8 lit, gen; u32 run, nrun, mat, color; float normal[3], clip[4], u, v, ru, rv; } Point;
typedef struct { u32 tri, n, v[3]; int cut; u8 look[TRI - T_LOOK]; } Face;       /* a triangle as the game sent it, and the n it became */
typedef struct { float c[4], u, v; u32 col; } Corner;
static struct { Run *run; Mats *then; Point *point; Face *face; Material *mat; Corner *now; u32 n, room, npoint, roompoint, nface, roomface, nmat, roommat, cmds, hash, tris, count, wdepth; i32 vp[4]; int on, ready, sure; } g_tw;
static int g_between, g_walk, g_fresh; static u32 g_of[STRIP], g_wn, g_wcmds, g_whash;
static struct { u32 at, room, was[3]; int in; } g_mine;

static void *more(void *p, u32 *room, size_t size)
{
    *room = *room ? 2 * *room : 1024;
    if (!(p = realloc(p, *room * size))) { fprintf(stderr, "out of memory\n"); abort(); }
    return p;
}
static void mats(Mats *m) { memcpy(m->pos, AT(GS(0x44)), 64); memcpy(m->proj, AT(GS(4)), 64); memcpy(m->tex, AT(GS(0xC4)), 64); memcpy(m->vec, AT(GS(0x84)), 64); }
static void run_ends(void)                                  /* the corners since the last one were made with the matrices that stand now */
{
    if (!g_fresh) return;
    if (g_tw.n == g_tw.room) { u32 a = g_tw.room; g_tw.then = more(g_tw.then, &a, sizeof *g_tw.then); g_tw.run = more(g_tw.run, &g_tw.room, sizeof *g_tw.run); }
    Run *r = &g_tw.run[g_tw.n++];
    r->cmd = g_tw.cmds; mats(&r->m); g_fresh = 0;
}
#define MATRIX(cmd) ((cmd) - 0x10u <= 0x1Cu - 0x10u)
#define LOOKS(cmd) ((cmd) - 0x20u <= 0x41u - 0x20u)          /* corners, colours, textures, lights, BEGIN and END */
void HOOK_ip_push(Cpu *c)                                   /* kind (0: a command), command, how many words, words: a tick's, written down before it is carried out */
{
    const u32 cmd = A(1) & 255;
    if (g_tw.on && !g_between && !(A(0) & 255) && MATRIX(cmd)) { run_ends(); ++g_tw.cmds; g_tw.hash = (g_tw.hash ^ cmd) * 16777619u; }
    ORIG_ip_push(c);
}
void HOOK_exec(Cpu *c)                                      /* command, its words, how many */
{
    const u32 cmd = A(0);
    if (undrawn_cmd(cmd)) BACKTO(0);
    if (g_walk) {
        if (MATRIX(cmd)) {
            if (g_wn < g_tw.n && g_tw.run[g_wn].cmd == g_wcmds) mats(&g_tw.then[g_wn++]);
            ++g_wcmds; g_whash = (g_whash ^ cmd) * 16777619u;
        } else if (LOOKS(cmd)) BACKTO(0);
    }
    ORIG_exec(c);
}
static void note(const u8 *v)                               /* the corner that joins the strip */
{
    if (g_tw.npoint == g_tw.roompoint) { u32 a = g_tw.roompoint; g_tw.now = more(g_tw.now, &a, sizeof *g_tw.now); g_tw.point = more(g_tw.point, &g_tw.roompoint, sizeof *g_tw.point); }
    Point *p = &g_tw.point[g_tw.npoint];
    memcpy(p->raw, AT(GS(S_RAW)), 6); p->lit = L32(GS(S_LIT)) != 0; p->gen = (u8)(L32(AT_teximage) >> 30);
    memcpy(p->normal, AT(GS(S_NORMAL)), 12); memcpy(p->clip, v, 16); memcpy(&p->u, v + 16, 8); memcpy(&p->color, v + 24, 4); memcpy(&p->ru, AT(GS(S_RAW_U)), 8);
    p->run = p->nrun = g_tw.n;
    if (g_tw.npoint && !memcmp(p->normal, p[-1].normal, 12)) p->nrun = p[-1].nrun;                 /* the same normal as before: made with the matrices of then */
    const u32 lamps = L32(GS(S_ATTR)) & 15; const Material *is = (const Material *)AT(GS(S_MATERIAL)), *old = g_tw.nmat ? &g_tw.mat[g_tw.nmat - 1] : NULL;
    if (!old || memcmp(old, is, offsetof(Material, mask)) || old->mask != (is->mask | lamps)) {
        if (g_tw.nmat == g_tw.roommat) g_tw.mat = more(g_tw.mat, &g_tw.roommat, sizeof *g_tw.mat);
        g_tw.mat[g_tw.nmat] = *is; g_tw.mat[g_tw.nmat++].mask |= lamps;
    }
    p->mat = g_tw.nmat - 1;
    g_of[(L32(GS(S_STRIP) + 4) - L32(GS(S_STRIP))) / VERT % STRIP] = g_tw.npoint++; g_fresh = 1;
}
void HOOK_push_vertex(Cpu *c)                               /* the corner, worked out */
{
    if (g_tw.on && !g_between) note(AT(A(0)));
    ORIG_push_vertex(c);
}
static u32 tris(void) { return (L32(GS(S_TRIS) + 4) - L32(GS(S_TRIS))) / TRI; }
static struct { u8 of[S_RAW - 0x11E4], look[TRI - T_LOOK]; u32 cmds, teximage; int ok, known; } g_look;
static int look_same(void) { return g_look.known && g_look.cmds == g_tw.cmds && g_look.teximage == L32(AT_teximage) && !memcmp(g_look.of, AT(GS(0x11E4)), sizeof g_look.of); }
static void look_of(void) { g_look.known = 1; g_look.cmds = g_tw.cmds; g_look.teximage = L32(AT_teximage); memcpy(g_look.of, AT(GS(0x11E4)), sizeof g_look.of); }
static void face(Cpu *c, u32 at, const u32 v[3])            /* the triangle of these corners (bytes into the strip) became what is in the list from "at" on */
{
    if (g_tw.nface == g_tw.roomface) g_tw.face = more(g_tw.face, &g_tw.roomface, sizeof *g_tw.face);
    Face *f = &g_tw.face[g_tw.nface++];
    f->tri = at; f->n = tris() - at; f->cut = 0;
    const int persp = PROJ(3) != 0 || PROJ(7) != 0 || PROJ(11) != 0;
    for (int k = 0; k < 3; ++k) { f->v[k] = g_of[v[k] / VERT % STRIP]; const float *q = g_tw.point[f->v[k]].clip; f->cut |= (persp ? q[2] + q[3] : q[3] - 1e-3f) < 0; }
    if (f->n) memcpy(f->look, AT(L32(GS(S_TRIS)) + TRI * at + T_LOOK), sizeof f->look);
    else if (look_same() && g_look.ok) memcpy(f->look, g_look.look, sizeof f->look);
    else {                                                  /* behind the camera, but perhaps not in the picture between */
        static u32 look; if (!look) look = heap_get(TRI);
        const Cpu keep = *c;
        memset(AT(look), 0, TRI); own(c, ORIG_fill_tri_state, 1, &look);
        c->eax = keep.eax; c->ecx = keep.ecx; c->edx = keep.edx;
        memcpy(f->look, AT(look + T_LOOK), sizeof f->look);
        if (!look_same()) { look_of(); memcpy(g_look.look, f->look, sizeof f->look); g_look.ok = 2; }        /* not proven for a triangle that is seen */
    }
}
void HOOK_emit_tri(Cpu *c)                                  /* three corners in the strip: becomes one, none or two at the camera's plane, or many when it is rounded */
{
    if (!g_tw.on || g_between) { ORIG_emit_tri(c); return; }
    const u32 strip = L32(GS(S_STRIP)), room = L32(GS(S_STRIP) + 4) - strip, at = tris(), v[3] = {A(0) - strip, A(1) - strip, A(2) - strip};
    ORIG_emit_tri(c);
    if (v[0] >= room || v[1] >= room || v[2] >= room) { g_tw.on = 0; return; }
    face(c, at, v);
}
/* THE TICK'S OWN TRIANGLES: the two functions all of them go through, by hand. Each proves itself: the first corner with another projection and the first
   triangle that looks different are the program's, and ours has to be the same to the bit, or the program goes on by itself until the next one. */
static struct { float proj[16]; i32 vp[4]; float wide; int ok, known; } g_proj;
static void forget(void) { g_proj.known = g_look.known = 0; }
static void project(u8 *o)                                  /* what stands in S_RAW was sent just now */
{
#pragma clang fp contract(off)
    const float *m = (const float *)AT(GS(0x44)), *p = (const float *)AT(GS(4)); const float k = 1.0f / 4096; i16 r[3]; memcpy(r, AT(GS(S_RAW)), 6);
    const float x = (float)r[0] * k, y = (float)r[1] * k, z = (float)r[2] * k; float v[4], q[4];
    for (int i = 0; i < 4; ++i) v[i] = ((m[4 + i] * y + m[i] * x) + m[8 + i] * z) + m[12 + i];
    for (int i = 0; i < 4; ++i) q[i] = ((p[4 + i] * v[1] + p[i] * v[0]) + p[8 + i] * v[2]) + p[12 + i] * v[3];
    if (p[3] != 0 || p[7] != 0 || p[11] != 0) q[0] = g_proj.wide * q[0];
    memcpy(o, q, 16); memcpy(o + 16, AT(GS(S_U)), 8); memcpy(o + 24, AT(GS(S_COLOR)), 4); memcpy(o + V_VIEW, v, 16); if (L32(GS(S_LIT))) memcpy(o + 44, AT(GS(S_NORMAL)), 12); else memset(o + 44, 0, 12);
}
void HOOK_project(Cpu *c)                                   /* where to, x, y, z */
{
    if (!g_tw.on || g_between) { ORIG_project(c); return; }
    const u32 to = A(0);
    if (!g_proj.known || memcmp(g_proj.proj, AT(GS(4)), 64) || memcmp(g_proj.vp, AT(GS(S_VP)), 16)) {
        g_proj.known = 1; memcpy(g_proj.proj, AT(GS(4)), 64); memcpy(g_proj.vp, AT(GS(S_VP)), 16);
        g_proj.wide = (float)g_proj.vp[3] / (float)g_proj.vp[2] * 1.3333334f;
        ORIG_project(c);
        u8 mine[VERT]; project(mine); g_proj.ok = !memcmp(mine, AT(to), VERT);
        if (!g_proj.ok) { static int said; if (said++ < 3) fprintf(stderr, "[pic] a corner comes out differently: the program's own\n"); }
        return;
    }
    if (!g_proj.ok) { ORIG_project(c); return; }
    project(AT(to));
    BACKTO(to);
}
static void screen(u8 *o, const u8 *v)
{
#pragma clang fp contract(off)
    float p[4]; memcpy(p, v, 16); memcpy(o, v, VERT);
    const float iw = fabsf(p[3]) > 1e-6f ? 1 / p[3] : 0;
    p[0] = (iw * p[0] + 1) * 0.5f * (float)g_proj.vp[2] + (float)g_proj.vp[0]; p[1] = (1 - (iw * p[1] + 1) * 0.5f) * (float)g_proj.vp[3] + (float)g_proj.vp[1]; p[2] = (iw * p[2] + 1) * 0.5f;
    memcpy(o, p, 12);
}
static int near_tri(const u8 *const v[3])                   /* three corners: 1: done, 0: the program's */
{
    if (!g_proj.known || !g_proj.ok || (PROJ(3) == 0 && PROJ(7) == 0 && PROJ(11) == 0)) return 0;
    int front = 0; for (int k = 0; k < 3; ++k) { float q[2]; memcpy(q, v[k] + 8, 8); front += q[0] + q[1] >= 0; }
    if (!front) return 1;                                   /* behind the camera: becomes nothing */
    const u32 end = L32(GS(S_TRIS) + 4);
    if (front < 3 || !look_same() || g_look.ok != 1 || end + TRI > L32(GS(S_TRIS) + 8)) return 0;
    u8 *t = AT(end);
    for (int k = 0; k < 3; ++k) screen(t + VERT * k, v[k]);
    memcpy(t + T_LOOK, g_look.look, sizeof g_look.look);
    S32(GS(S_TRIS) + 4, end + TRI);
    return 1;
}
void HOOK_emit_tri_near(Cpu *c)                             /* three corners */
{
    if (!g_tw.on || g_between) { ORIG_emit_tri_near(c); return; }
    const u8 *const v[3] = {AT(A(0)), AT(A(1)), AT(A(2))};
    if (near_tri(v)) BACKTO(0);
    if (!g_proj.known || !g_proj.ok || (look_same() && g_look.ok != 2)) { ORIG_emit_tri_near(c); return; }
    u8 mine[T_LOOK]; const u32 at = tris();
    for (int k = 0; k < 3; ++k) screen(mine + VERT * k, v[k]);
    ORIG_emit_tri_near(c);
    if (tris() != at + 1) return;
    const u8 *t = AT(L32(GS(S_TRIS)) + TRI * at);
    if (memcmp(t, mine, sizeof mine)) {                     /* cut by the camera's plane, or ours is wrong */
        for (int k = 0; k < 3; ++k) { float q[2]; memcpy(q, v[k] + 8, 8); if (!(q[0] + q[1] >= 0)) return; }
        static int said; if (said++ < 3) fprintf(stderr, "[pic] a triangle comes out differently: the program's own\n");
        look_of(); g_look.ok = 0; return;
    }
    look_of(); g_look.ok = 1; memcpy(g_look.look, t + T_LOOK, sizeof g_look.look);
}
/* A corner arrives: worked out, into the strip, and a triangle when there are enough (GBATEK, BEGIN_VTXS: triangles, squares, a strip of each). All of it is in the
   functions above; what the program does besides, for rounded models, for pieces it keeps, for its own graphics card, it does itself. */
static int corner(Cpu *c, u32 x, u32 y, u32 z)              /* 0: the program has to do it */
{
    const u32 end = L32(GS(S_STRIP) + 4), prim = L32(GS(S_PRIM));
    if (!g_tw.on || g_between || !g_proj.known || !g_proj.ok || prim > 3 || end == L32(GS(S_STRIP) + 8) || (i32)L32(AT_round_level) > 0 || L32(AT_keeping) || L32(GS(S_GRID))
        || memcmp(g_proj.proj, AT(GS(4)), 64) || memcmp(g_proj.vp, AT(GS(S_VP)), 16)) return 0;
    S16(GS(S_RAW), (u16)x); S16(GS(S_RAW) + 2, (u16)y); S16(GS(S_RAW) + 4, (u16)z);
    project(AT(end)); note(AT(end)); S32(GS(S_STRIP) + 4, end + VERT);
    const u32 strip = L32(GS(S_STRIP)), n = (end - strip) / VERT + 1;
    static const u8 whole[2][3] = {{0, 1, 2}, {0, 2, 3}}, band[2][3] = {{0, 1, 3}, {0, 3, 2}}, odd[3] = {1, 0, 2};
    const u8 (*w)[3]; u32 count = 0, from = 0;
    if (prim < 2) { w = whole; if (n == 3 + prim) count = 1 + prim; }
    else if (prim == 2) { w = n & 1 ? whole : &odd; if (n >= 3) { count = 1; from = n - 3; } }
    else { w = band; if (n >= 4 && !(n & 1)) { count = 2; from = n - 4; } }
    for (u32 k = 0; k < count; ++k) {
        const u32 v[3] = {VERT * (from + w[k][0]), VERT * (from + w[k][1]), VERT * (from + w[k][2])}, at = tris();
        const u8 *const p[3] = {AT(strip + v[0]), AT(strip + v[1]), AT(strip + v[2])};
        if (!near_tri(p)) { const u32 a[3] = {strip + v[0], strip + v[1], strip + v[2]}; const Cpu keep = *c; own(c, HOOK_emit_tri_near, 3, a); c->ecx = keep.ecx; c->edx = keep.edx; }
        face(c, at, v);
    }
    if (count && prim < 2) S32(GS(S_STRIP) + 4, strip);
    return 1;
}
void HOOK_vertex(Cpu *c) { if (corner(c, A(0), A(1), A(2))) BACKTO(0); ORIG_vertex(c); }      /* x, y, z */
#include "lists.h"
void HOOK_gx_reset(Cpu *c)
{
    ORIG_gx_reset(c);
    if (g_between) return;
    g_tw.on = g_at && g_level && !g_late.now; g_tw.ready = g_tw.sure = 0; g_tw.n = g_tw.npoint = g_tw.nface = g_tw.nmat = g_tw.cmds = 0; g_tw.hash = 2166136261u; g_fresh = 0; forget();
}
static void tick_ends(void)                                 /* before its picture is made */
{
    if (!g_tw.on) return;
    run_ends();
    g_tw.tris = L32(GS(S_TRIS)); g_tw.count = tris(); memcpy(g_tw.vp, AT(GS(S_VP)), sizeof g_tw.vp);
    u32 all = 0; for (u32 i = 0; i < g_tw.nface; ++i) { const Face *f = &g_tw.face[i]; if (f->tri != all || f->n > 1 + (u32)f->cut) return; all += f->n; }      /* more: a rounded model, which the program makes anew for every picture */
    g_tw.ready = g_tw.n && all == g_tw.count;               /* or a triangle came from somewhere else */
}

/* row vectors, as the DS has them */
static void mul4(const float *a, const float *b, float *o)
{
    for (int r = 0; r < 4; ++r) for (int k = 0; k < 4; ++k) o[4 * r + k] = a[4 * r] * b[k] + a[4 * r + 1] * b[4 + k] + a[4 * r + 2] * b[8 + k] + a[4 * r + 3] * b[12 + k];
}
static int back3(const float *m, float *o)                  /* the way back from m's 3x3 */
{
    const float a = m[5] * m[10] - m[6] * m[9], b = m[6] * m[8] - m[4] * m[10], c = m[4] * m[9] - m[5] * m[8], det = m[0] * a + m[1] * b + m[2] * c;
    if (!(fabsf(det) > 1e-12f)) return 0;
    o[0] = a / det; o[1] = (m[2] * m[9] - m[1] * m[10]) / det; o[2] = (m[1] * m[6] - m[2] * m[5]) / det; o[3] = b / det; o[4] = (m[0] * m[10] - m[2] * m[8]) / det; o[5] = (m[2] * m[4] - m[0] * m[6]) / det;
    o[6] = c / det; o[7] = (m[1] * m[8] - m[0] * m[9]) / det; o[8] = (m[0] * m[5] - m[1] * m[4]) / det;
    return 1;
}
static u32 light(const Material *m, float x, float y, float z)
{
    const float l = sqrtf(x * x + y * y + z * z); if (l > 1e-6f) { x /= l; y /= l; z /= l; } else { x = y = 0; z = 1; }
    float c[3] = {m->emission[0], m->emission[1], m->emission[2]};
    for (int i = 0; i < 4; ++i) if (m->mask >> i & 1) {
        float d = -(m->light[i].d[0] * x + m->light[i].d[1] * y + m->light[i].d[2] * z); if (d < 0) d = 0;
        for (int k = 0; k < 3; ++k) c[k] += m->diffuse[k] * m->light[i].c[k] * d + m->ambient[k] * m->light[i].c[k];
    }
    u32 o = 0xFF000000u;
    for (int k = 0; k < 3; ++k) { const int v = (int)(c[k] * 255 + 0.5f); o |= (u32)(v < 0 ? 0 : v > 255 ? 255 : v) << (16 - 8 * k); }
    return o;
}
/* every corner with the matrices of T; first: with its own, to see that it comes out as the program has it */
static int corners(int first)
{
    const float wide = 4.0f / 3.0f * (float)g_tw.vp[3] / (float)g_tw.vp[2];
    struct Way { u32 run, nrun; int still, sway, tsame; float m[16], n[9], b[9], t[16]; } w = {.run = ~0u, .nrun = ~0u};
    for (u32 i = 0; i < g_tw.npoint; ++i) {
        const Point *p = &g_tw.point[i]; Corner *o = &g_tw.now[i];
        if (p->run != w.run) {
            const Mats *a = &g_tw.run[p->run].m, *b = first ? a : &g_tw.then[p->run];
            w.run = p->run;
            w.still = !first && !memcmp(a->pos, b->pos, 64) && !memcmp(a->proj, b->proj, 64); w.tsame = !memcmp(a->tex, b->tex, 64);
            if (!w.still) { mul4(b->pos, b->proj, w.m); if (b->proj[3] != 0 || b->proj[7] != 0 || b->proj[11] != 0) for (int r = 0; r < 4; ++r) w.m[4 * r] *= wide; }
            for (int k = 0; k < 16; ++k) w.t[k] = b->tex[k] - a->tex[k];
        }
        const float x = (float)p->raw[0] / 4096, y = (float)p->raw[1] / 4096, z = (float)p->raw[2] / 4096;
        if (w.still) memcpy(o->c, p->clip, 16);
        else for (int k = 0; k < 4; ++k) o->c[k] = x * w.m[k] + y * w.m[4 + k] + z * w.m[8 + k] + w.m[12 + k];
        o->u = p->u; o->v = p->v; o->col = p->color;
        const int env = p->gen == 2 && !w.tsame;
        if ((p->lit || env) && p->nrun != w.nrun) {
            const Mats *a = &g_tw.run[p->nrun].m, *b = first ? a : &g_tw.then[p->nrun];
            w.nrun = p->nrun; w.sway = first || memcmp(a->vec, b->vec, 64);
            if (!back3(a->vec, w.b)) w.sway = 0, memset(w.b, 0, sizeof w.b);
            for (int r = 0; r < 3; ++r) for (int k = 0; k < 3; ++k) w.n[3 * r + k] = w.b[3 * r] * b->vec[k] + w.b[3 * r + 1] * b->vec[4 + k] + w.b[3 * r + 2] * b->vec[8 + k];
        }
        const float *n = p->normal;
        if (p->lit && w.sway) o->col = light(&g_tw.mat[p->mat], n[0] * w.n[0] + n[1] * w.n[3] + n[2] * w.n[6], n[0] * w.n[1] + n[1] * w.n[4] + n[2] * w.n[7], n[0] * w.n[2] + n[1] * w.n[5] + n[2] * w.n[8]);
        if (p->gen == 1 && !w.tsame) { o->u += p->ru * w.t[0] + p->rv * w.t[4] + (w.t[8] + w.t[12]) / 16; o->v += p->ru * w.t[1] + p->rv * w.t[5] + (w.t[9] + w.t[13]) / 16; }
        else if (env) {                                     /* a reflection: placed by the normal as the model has it, which is one long */
            float q[3]; for (int k = 0; k < 3; ++k) q[k] = n[0] * w.b[k] + n[1] * w.b[3 + k] + n[2] * w.b[6 + k];
            const float l = 16 * sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
            if (l > 0) { o->u += (q[0] * w.t[0] + q[1] * w.t[4] + q[2] * w.t[8]) / l; o->v += (q[0] * w.t[1] + q[1] * w.t[5] + q[2] * w.t[9]) / l; }
        }
        if (first) {
            float off = 0; for (int k = 0; k < 4; ++k) off = fmaxf(off, fabsf(o->c[k] - p->clip[k]));
            int dark = 0; for (int s = 0; s < 24; s += 8) { const int d = abs((int)(o->col >> s & 255) - (int)(p->color >> s & 255)); if (d > dark) dark = d; }
            float far = 1; for (int k = 0; k < 4; ++k) far = fmaxf(far, fabsf(p->clip[k]));
            if (off > 1e-4f * far + 1e-3f || dark > 2 || p->gen == 3) {
                static int said; if (said++ < 8) fprintf(stderr, "[pic] between: corner %u of %u: off by %.4f, light by %d, texture by %d: the program's own way\n", i, g_tw.npoint, off, dark, p->gen);
                return 0;
            }
        }
    }
    return 1;
}
static float ahead(const Corner *a, int persp) { return persp ? a->c[2] + a->c[3] : a->c[3] - 1e-3f; }
static void onto(u8 *to, const Corner *o)                   /* the screen */
{
    const float iw = fabsf(o->c[3]) > 1e-6f ? 1 / o->c[3] : 0;
    const float p[6] = {(o->c[0] * iw + 1) * 0.5f * (float)g_tw.vp[2] + (float)g_tw.vp[0], (1 - (o->c[1] * iw + 1) * 0.5f) * (float)g_tw.vp[3] + (float)g_tw.vp[1], (o->c[2] * iw + 1) * 0.5f, o->c[3], o->u, o->v};
    memcpy(to, p, sizeof p); memcpy(to + 24, &o->col, 4);
}
static u8 *put(u8 *to, const Corner *const in[3], const u8 *look, int persp)     /* cut at the camera's plane, onto the screen */
{
    Corner out[4]; int n = 0;
    const float d[3] = {ahead(in[0], persp), ahead(in[1], persp), ahead(in[2], persp)};
    for (int i = 0; i < 3; ++i) {
        const int j = (i + 1) % 3;
        if (d[i] >= 0) out[n++] = *in[i];
        if ((d[i] >= 0) != (d[j] >= 0)) {
            const float t = d[i] / (d[i] - d[j]); Corner *o = &out[n++];
            for (int k = 0; k < 4; ++k) o->c[k] = in[i]->c[k] + (in[j]->c[k] - in[i]->c[k]) * t;
            o->u = in[i]->u + (in[j]->u - in[i]->u) * t; o->v = in[i]->v + (in[j]->v - in[i]->v) * t; o->col = 0;
            for (int s = 0; s < 32; s += 8) { const float a = (float)(in[i]->col >> s & 255), b = (float)(in[j]->col >> s & 255); o->col |= (u32)(a + (b - a) * t) << s; }
        }
    }
    for (int i = 2; i < n; ++i, to += TRI) {
        onto(to, &out[0]); onto(to + VERT, &out[i - 1]); onto(to + 2 * VERT, &out[i]);
        memcpy(to + T_LOOK, look, TRI - T_LOOK);
    }
    return to;
}
static u32 between_list(void)                               /* how many triangles, in g_mine.at; 0: not this way */
{
    if (!g_tw.sure) { if (!corners(1)) return 0; g_tw.sure = 1; }
    corners(0);
    const u32 need = (2 * g_tw.count + 2 * g_tw.nface + 2) * TRI;
    if (g_mine.room < need) { if (g_mine.at) heap_put(g_mine.at); g_mine.room = need + need / 2; g_mine.at = heap_get(g_mine.room); if (!g_mine.at) { g_mine.room = 0; return 0; } }
    u8 *to = AT(g_mine.at); const u8 *const start = to;
    for (u32 i = 0; i < g_tw.nface; ++i) {
        const Face *f = &g_tw.face[i]; const Mats *m = &g_tw.run[g_tw.point[f->v[2]].run].m;
        const int persp = m->proj[3] != 0 || m->proj[7] != 0 || m->proj[11] != 0;
        const Corner *const q[3] = {&g_tw.now[f->v[0]], &g_tw.now[f->v[1]], &g_tw.now[f->v[2]]};
        to = put(to, q, f->look, persp);
    }
    return (u32)(to - start) / TRI;
}
/* The program can step over corners in the record, but only does for the figures of other players. Here it is told so, with a list of what to step over: everything
   that is no matrix. And when it had no figures in mind, with a list that says "none" for every group (64 bytes each, below 0). */
static u32 mine_of(u32 *at, u32 *room, u32 need)            /* a block that grows; 0: no memory */
{
    if (*room < need) { if (*at) heap_put(*at); *at = heap_get(2 * need); *room = *at ? 2 * need : 0; }
    return *at;
}
void HOOK_replay_pass(Cpu *c)                               /* the record, the one before, alpha, whether it may step over, ... */
{
    static u32 at, room, fig, fig_room;
    const u32 rec = A(0), sealed = L32(rec + R_SEALED), ev = L32(rec + R_EV), group = L32(rec + R_GROUP), may = A(3);
    if (!g_walk || !sealed || sealed > (L32(rec + R_EV + 4) - ev) / 16 || sealed > (L32(rec + R_GROUP + 4) - group) / 4 || !mine_of(&at, &room, 4 * (sealed + 1))) { ORIG_replay_pass(c); return; }
    u32 *next = (u32 *)AT(at); const u8 *e = AT(ev); const u32 *g = (const u32 *)AT(group); i32 groups = 0;
    next[sealed] = sealed;
    for (u32 i = sealed; i--;) {
        const u8 *k = e + 16 * (size_t)i;
        if ((i32)g[i] >= groups) groups = (i32)g[i] + 1;
        next[i] = k[0] == 8 || (k[0] == 0 && LOOKS(k[1])) ? i + 1 < sealed && g[i + 1] == g[i] ? next[i + 1] : i + 1 : i;
    }
    if (!(may & 255) && !mine_of(&fig, &fig_room, 64 * (u32)(groups + 1))) { ORIG_replay_pass(c); return; }
    u32 keep[4], figs[3]; memcpy(keep, AT(rec + R_NEXT), 16); memcpy(figs, AT(rec + R_FIGURE), 12);
    S32(rec + R_NEXT, at); S32(rec + R_NEXT + 4, at + 4 * (sealed + 1)); S32(rec + R_NEXT + 8, at + room); S32(rec + R_NEXT_OK, 1);
    if (!(may & 255)) {
        memset(AT(fig), 0xFF, 64 * (size_t)(groups + 1));
        S32(rec + R_FIGURE, fig); S32(rec + R_FIGURE + 4, fig + 64 * (u32)(groups + 1)); S32(rec + R_FIGURE + 8, fig + 64 * (u32)(groups + 1));
        S32(c->esp + 4 + 12, may | 1);
    }
    ORIG_replay_pass(c);
    memcpy(AT(rec + R_NEXT), keep, 16); memcpy(AT(rec + R_FIGURE), figs, 12);
}
void HOOK_between_begin(Cpu *c)
{
    static int no = -1; if (no < 0) no = getenv("SM64DS_BETWEEN_OLD") != NULL;
    const float alpha = LF(c->esp + 4); const u32 esp = c->esp;
    g_between = 1; g_mine.in = 0;
    if (no || !g_tw.ready || !g_level || !(alpha > 0 && alpha < 1)) { ORIG_between_begin(c); if (!c->eax) g_between = 0; return; }
    g_walk = 1; g_wn = g_wcmds = 0; g_whash = 2166136261u;
    ORIG_between_begin(c);
    g_walk = 0;
    if (!c->eax) { g_between = 0; return; }
    if (g_wn < g_tw.n && g_tw.run[g_wn].cmd == g_wcmds) mats(&g_tw.then[g_wn++]);
    const int same = g_wn == g_tw.n && g_wcmds == g_tw.cmds && g_whash == g_tw.hash;
    const u32 n = same ? between_list() : 0;
    if (!n) {
        static int said; if (!same && said++ < 5) fprintf(stderr, "[pic] between: %u of %u matrices, %u of %u commands: the program's own way\n", g_wn, g_tw.n, g_wcmds, g_tw.cmds);
        g_tw.ready = 0; c->esp = esp;
        own(c, ORIG_between_end, 0, NULL);
        c->esp = esp; ORIG_between_begin(c); if (!c->eax) g_between = 0;
        return;
    }
    memcpy(g_mine.was, AT(GS(S_TRIS)), 12);
    S32(GS(S_TRIS), g_mine.at); S32(GS(S_TRIS) + 4, g_mine.at + n * TRI); S32(GS(S_TRIS) + 8, g_mine.at + g_mine.room / TRI * TRI);
    g_mine.in = 1;
}
void HOOK_between_end(Cpu *c)
{
    if (g_mine.in) memcpy(AT(GS(S_TRIS)), g_mine.was, 12);
    g_mine.in = 0;
    ORIG_between_end(c); g_between = 0;
}
