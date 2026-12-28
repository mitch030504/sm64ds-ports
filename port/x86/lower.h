/* port/x86/lower.h -- the DS's lower screen, for draw_game.c. The program draws it again for every picture between two ticks (the map, on which only the marks
   moved), point by point. This does it by whole rows, by the DS's own rules (GBATEK, "DS Video"). It draws beside the program at first and every now and then
   later, and stops for good when a point is different. Sprites that are bitmaps, and what the program adds of its own (rows of windows, finer fades), are left to it. */
enum { LREG = 0x04001000, LVRAM = 0x06200000, LPAL = 0x05000400, LOBJ = 0x06600000, LOPAL = 0x05000600, LOAM = 0x07000400, LEXT = 0x06898000, LOEXT = 0x068A0000 };
typedef struct { u32 color; u8 prio, hit, semi, none; } LObj;
typedef struct { int kind, prio, deep, mw, mh, wrap, hofs, vofs, pa, pb, pc, pd, x, y; u32 screen, chars, ext; } LBg;
enum { L_OFF, L_TEXT, L_TURN, L_TURN16, L_BMP8, L_BMP16 };
static u32 rgb15(u32 c) { const u32 r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31; return 0xFF000000u | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2); }

static void low_bg(LBg *b, int k, u32 cnt3d)
{
    static const u8 kinds[6][4] = {{1, 1, 1, 1}, {1, 1, 1, 2}, {1, 1, 2, 2}, {1, 1, 1, 3}, {1, 1, 2, 3}, {1, 1, 3, 3}};
    const u32 c = L16(LREG + 8 + 2 * (u32)k), mode = cnt3d & 7, size = c >> 14 & 3, turn = LREG + 0x20 + 16 * (u32)(k - 2);
    *b = (LBg){.prio = (int)(c & 3), .deep = c >> 7 & 1, .wrap = c >> 13 & 1, .screen = LVRAM + (c >> 8 & 31) * 0x800, .chars = LVRAM + (c >> 2 & 15) * 0x4000};
    if (!(cnt3d >> (8 + k) & 1) || mode > 5) return;
    b->kind = kinds[mode][k];
    if (b->kind == L_TEXT) { b->mw = size & 1 ? 512 : 256; b->mh = size & 2 ? 512 : 256; b->hofs = L16(LREG + 0x10 + 4 * (u32)k) & 511; b->vofs = L16(LREG + 0x12 + 4 * (u32)k) & 511; }
    else {
        b->pa = (i16)L16(turn); b->pb = (i16)L16(turn + 2); b->pc = (i16)L16(turn + 4); b->pd = (i16)L16(turn + 6);
        b->x = (i32)(L32(turn + 8) << 4) >> 4; b->y = (i32)(L32(turn + 12) << 4) >> 4;
        b->mw = b->mh = 128 << size;
        if (b->kind == L_TURN16 && b->deep) {
            static const i16 bw[4] = {128, 256, 512, 512}, bh[4] = {128, 256, 256, 512};
            b->kind = c & 4 ? L_BMP16 : L_BMP8; b->screen = LVRAM + (c >> 8 & 31) * 0x4000; b->mw = bw[size]; b->mh = bh[size];
            return;
        }
        if (b->kind == L_TURN16) b->deep = 1;
    }
    if (cnt3d >> 30 & 1 && b->deep) b->ext = LEXT + 0x2000 * (u32)(k < 2 ? k + (c >> 13 & 1 ? 2 : 0) : k);
}
static u32 low_tile(const LBg *b, const u32 *pal, u32 se, u32 tile, int fx, int fy)         /* 0: nothing there */
{
    if (b->deep) {
        const u32 i = L8(b->chars + tile * 64 + (u32)(fy * 8 + fx));
        return !i ? 0 : b->ext ? rgb15(L16(b->ext + ((se >> 12) * 256 + i) * 2)) : pal[i];
    }
    const u32 two = L8(b->chars + tile * 32 + (u32)(fy * 4 + (fx >> 1))), i = fx & 1 ? two >> 4 : two & 15;
    return i ? pal[(se >> 12) * 16 + i] : 0;
}
static void low_row(const LBg *b, int y, const u32 *pal, u32 *o)
{
    if (b->kind == L_TEXT) {
        const u32 py = (u32)(y + b->vofs) & (u32)(b->mh - 1), row = b->screen + (py >> 8) * (u32)(b->mw >> 8) * 0x800 + (py >> 3 & 31) * 64;
        for (int x = 0; x < 256;) {
            const u32 px = (u32)(x + b->hofs) & (u32)(b->mw - 1), se = L16(row + (px >> 8) * 0x800 + (px >> 3 & 31) * 2);
            const int fy = se & 0x800 ? 7 - (int)(py & 7) : (int)(py & 7);
            for (int f = (int)(px & 7); f < 8 && x < 256; ++f) o[x++] = low_tile(b, pal, se, se & 0x3FF, se & 0x400 ? 7 - f : f, fy);
        }
        return;
    }
    const int bx = b->x + b->pb * y, by = b->y + b->pd * y;
    for (int x = 0; x < 256; ++x) {
        int px = (bx + b->pa * x) >> 8, py = (by + b->pc * x) >> 8;
        if (b->wrap) { px &= b->mw - 1; py &= b->mh - 1; } else if (px < 0 || px >= b->mw || py < 0 || py >= b->mh) { o[x] = 0; continue; }
        if (b->kind == L_BMP16) { const u32 v = L16(b->screen + 2 * (u32)(py * b->mw + px)); o[x] = v & 0x8000 ? rgb15(v) : 0; }
        else if (b->kind == L_BMP8) { const u32 v = L8(b->screen + (u32)(py * b->mw + px)); o[x] = v ? pal[v] : 0; }
        else {
            const u32 at = (u32)((py >> 3) * (b->mw >> 3) + (px >> 3)), se = b->kind == L_TURN ? 0 : L16(b->screen + 2 * at), tile = b->kind == L_TURN ? L8(b->screen + at) : se & 0x3FF;
            o[x] = low_tile(b, pal, se, tile, se & 0x400 ? 7 - (px & 7) : px & 7, se & 0x800 ? 7 - (py & 7) : py & 7);
        }
    }
}
static int low_objs(u32 cnt, const u8 *skip, LObj (*obj)[256], u8 (*win)[256])              /* 0: a kind that is not done here */
{
    static const u8 sizes[3][4][2] = {{{8, 8}, {16, 16}, {32, 32}, {64, 64}}, {{16, 8}, {32, 8}, {32, 16}, {64, 32}}, {{8, 16}, {8, 32}, {16, 32}, {32, 64}}};
    const u32 oam = L32(AT_low_oam) ? L32(AT_low_oam) : LOAM, unit = 32u << (cnt >> 20 & 3); const int flat = cnt >> 4 & 1;
    memset(obj, 0, sizeof(LObj) * 192 * 256); memset(win, 0, 192 * 256);
    if (!(cnt >> 12 & 1)) return 1;
    for (u32 i = 128; i--;) {
        if (skip[i]) continue;
        const u32 a0 = L16(oam + 8 * i), a1 = L16(oam + 8 * i + 2), a2 = L16(oam + 8 * i + 4), mode = a0 >> 10 & 3, shape = a0 >> 14, size = a1 >> 14;
        const int turn = a0 >> 8 & 1;
        if ((!turn && a0 & 0x200) || shape == 3) continue;
        if (mode == 3) return 0;
        const int w = sizes[shape][size][0], h = sizes[shape][size][1], bw = turn && a0 & 0x200 ? 2 * w : w, bh = turn && a0 & 0x200 ? 2 * h : h, deep = a0 >> 13 & 1;
        int x = (int)(a1 & 511), y = (int)(a0 & 255);
        if (x >= 256) x -= 512;
        if (y >= 192 && y >= 256 - bh) y -= 256;
        int m[4] = {256, 0, 0, 256};
        if (turn) for (u32 k = 0; k < 4; ++k) m[k] = (i16)L16(oam + ((a1 >> 9 & 31) * 4 + k) * 8 + 6);
        const u32 tile = a2 & 0x3FF, pal = a2 >> 12; const u8 prio = a2 >> 10 & 3;
        for (int sy = y < 0 ? -y : 0; sy < bh && y + sy < 192; ++sy) for (int sx = x < 0 ? -x : 0; sx < bw && x + sx < 256; ++sx) {
            int tx = a1 & 0x1000 ? w - 1 - sx : sx, ty = a1 & 0x2000 ? h - 1 - sy : sy;
            if (turn) {
                const int cx = sx - bw / 2, cy = sy - bh / 2;
                tx = ((m[0] * cx + m[1] * cy) >> 8) + w / 2; ty = ((m[2] * cx + m[3] * cy) >> 8) + h / 2;
                if (tx < 0 || tx >= w || ty < 0 || ty >= h) continue;
            }
            const u32 cell = LOBJ + tile * unit + 32 * (u32)((ty >> 3) * (flat ? (w >> 3) << deep : 32) + ((tx >> 3) << deep)), fx = tx & 7, fy = ty & 7;
            u32 idx, from;
            if (deep) { idx = L8(cell + fy * 8 + fx); from = cnt >> 31 ? LOEXT + (pal * 256 + idx) * 2 : LOPAL + idx * 2; }
            else { const u32 two = L8(cell + fy * 4 + fx / 2); idx = fx & 1 ? two >> 4 : two & 15; from = LOPAL + (pal * 16 + idx) * 2; }
            if (!idx) continue;
            if (mode == 2) { win[y + sy][x + sx] = 1; continue; }
            LObj *o = &obj[y + sy][x + sx];
            if (o->hit && prio > o->prio) continue;
            *o = (LObj){rgb15(L16(from)), prio, 1, mode == 1, o->none};
        }
    }
    return 1;
}
static u32 low_mix(u32 a, u32 b, int ka, int kb)            /* two colours by sixteenths, in 5 bits */
{
    u32 o = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) { int v = ((int)(a >> (s + 3) & 31) * ka + (int)(b >> (s + 3) & 31) * kb) >> 4; if (v > 31) v = 31; o |= (u32)(v << 3 | v >> 2) << s; }
    return o;
}
static u32 low_fade(u32 c, int up, int k)
{
    u32 o = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) { int v = (int)(c >> (s + 3) & 31); v = up ? v + (((31 - v) * k) >> 4) : v - ((v * k) >> 4); o |= (u32)(v << 3 | v >> 2) << s; }
    return o;
}
static int low_draw(Cpu *c, u32 *px, u32 cnt, const u8 *skip, LObj (*obj)[256], u8 (*owin)[256], u8 *gain)       /* 0: not done here */
{
    static u32 row; if (!row) row = heap_get(4);
    if ((cnt >> 16 & 3) != 1 || cnt >> 7 & 1 || L32(AT_low_fine) || L32(AT_low_slide)) return 0;
    const int wins = cnt >> 13 & 7, bright = L16(LREG + 0x6C) >> 14 & 3; int by = L16(LREG + 0x6C) & 31; if (by > 16) by = 16; if (bright == 0 || bright == 3) by = 0;
    if (wins) { const Cpu keep = *c; const int rows = (CALL(c, AT_low_rows, 1, row) & 255) != 0; *c = keep; if (rows) return 0; }
    int x1[2], x2[2], y1[2], y2[2];
    for (u32 i = 0; i < 2; ++i) { const u32 a = L16(LREG + 0x40 + 2 * i), b = L16(LREG + 0x44 + 2 * i); x1[i] = a >> 8; x2[i] = a & 255; y1[i] = b >> 8; y2[i] = b & 255; if (x2[i] <= x1[i]) x2[i] = 256; if (y2[i] <= y1[i]) y2[i] = 192; }
    const u32 in = L16(LREG + 0x48), out = L16(LREG + 0x4A), bl = L16(LREG + 0x50), ab = L16(LREG + 0x52); const int mode = bl >> 6 & 3;
    const u32 first = bl & 63, second = bl >> 8 & 63; const int ka = low(ab & 31, 16), kb = low(ab >> 8 & 31, 16), ky = low(L16(LREG + 0x54) & 31, 16);
    if (!low_objs(cnt, skip, obj, owin)) return 0;
    u32 pal[256]; for (u32 i = 0; i < 256; ++i) pal[i] = rgb15(L16(LPAL + 2 * i));
    const u32 ground = (i32)L32(AT_low_ground) >= 0 ? rgb15(L32(AT_low_ground) & 0xFFFF) : pal[0];
    LBg bg[4]; int order[4], n = 0;
    for (int k = 0; k < 4; ++k) low_bg(&bg[k], k, cnt);
    for (int p = 0; p < 4; ++p) for (int k = 0; k < 4; ++k) if (bg[k].kind && bg[k].prio == p) order[n++] = k;
    /* gain: the program lays a sharper map under it. Then layer 3 is black, and gain is how much of it is to be seen: what a white one would give, less this */
    int map = -1; for (int k = 0; gain && k < n; ++k) if (order[k] == 3) map = k;
    if (gain) memset(gain, 0, 192 * 256);
    for (int y = 0; y < 192; ++y, px += 256) for (int white = map >= 0; white >= 0; --white) {
        static u32 line[4][256], lit[256]; const LObj *o = obj[y]; int semi = 0;
        for (int k = 0; k < n; ++k) if (k != map) { if (white || map < 0) low_row(&bg[order[k]], y, pal, line[k]); } else for (int x = 0; x < 256; ++x) line[k][x] = white ? 0xFFFFFFFFu : 0xFF000000u;
        for (int x = 0; x < 256; ++x) semi |= o[x].semi;
        if (!wins && !semi && !mode) {                      /* from the back to the front */
            for (int x = 0; x < 256; ++x) px[x] = ground;
            for (int p = 3, k = n - 1; p >= 0; --p) {
                for (; k >= 0 && bg[order[k]].prio == p; --k) for (int x = 0; x < 256; ++x) px[x] = line[k][x] ? line[k][x] : px[x];
                for (int x = 0; x < 256; ++x) if (o[x].hit && o[x].prio == p) px[x] = o[x].color;
            }
        } else for (int x = 0; x < 256; ++x) {
            u32 may = 63, col[2] = {ground, ground}; int id[2] = {5, 5}, found = 0, glass = 0;
            if (wins) {
                int i = 0; for (; i < 2; ++i) if (wins >> i & 1 && x >= x1[i] && x < x2[i] && y >= y1[i] && y < y2[i]) break;
                may = i < 2 ? in >> 8 * i & 63 : wins & 4 && owin[y][x] ? out >> 8 & 63 : out & 63;
            }
            int thing = o[x].hit && may & 16;
            for (int k = 0; k <= n && found < 2; ++k) {
                if (thing && (k == n || o[x].prio <= bg[order[k]].prio)) { thing = 0; if (!found) glass = o[x].semi; col[found] = o[x].color; id[found++] = 4; }
                if (k < n && found < 2 && may >> order[k] & 1 && line[k][x]) { col[found] = line[k][x]; id[found++] = order[k]; }
            }
            if (found && may & 32) {
                const int under = second >> id[1] & 1, top = first >> id[0] & 1;
                if (glass) { if (under) col[0] = low_mix(col[0], col[1], ka, kb); }
                else if (mode == 1 && top && under) col[0] = low_mix(col[0], col[1], ka, kb);
                else if (mode > 1 && top) col[0] = low_fade(col[0], mode == 2, ky);
            }
            px[x] = col[0];
        }
        if (by) for (int x = 0; x < 256; ++x) {
            u32 r = 0xFF000000u;
            for (int s = 0; s < 24; s += 8) { const int v = (int)(px[x] >> s & 255); r |= (u32)(bright == 1 ? v + (255 - v) * by / 16 : v - v * by / 16) << s; }
            px[x] = r;
        }
        if (white) memcpy(lit, px, sizeof lit);
        else if (map >= 0) for (int x = 0; x < 256; ++x) {
            int d = 0; for (int k = 0; k < 24; k += 8) d = high(d, (i32)(lit[x] >> k & 255) - (i32)(px[x] >> k & 255));
            gain[256 * y + x] = (u8)d;
        }
    }
    return 1;
}
void HOOK_scan_low(Cpu *c)                                  /* picture, what is on, sprites to leave out, room for the sprites, for the windows they make, and for the map's gain or 0 */
{
    static int off; static u32 n; static u32 *mine; static LObj (*mo)[256]; static u8 (*mw)[256], *mg;
    if (!mine) { off = getenv("SM64DS_LOWER_OLD") != NULL; mine = malloc(4 * 192 * 256); mo = malloc(sizeof(LObj) * 192 * 256); mw = malloc(192 * 256); mg = malloc(192 * 256); if (!mine || !mo || !mw || !mg) off = 1; }
    u32 *const px = (u32 *)(void *)AT(A(0)); const u32 cnt = A(1); const u8 *skip = AT(A(2)); LObj (*const o)[256] = (LObj (*)[256])(void *)AT(A(3)); u8 (*const w)[256] = (u8 (*)[256])AT(A(4)), *const g = A(5) ? AT(A(5)) : NULL;
    if (off) { ORIG_scan_low(c); return; }
    if (n >= 100 && n % 256) { if (!low_draw(c, px, cnt, skip, o, w, g)) { ORIG_scan_low(c); return; } ++n; BACKTO(0); }
    const int done = low_draw(c, mine, cnt, skip, mo, mw, g ? mg : NULL);
    ORIG_scan_low(c);
    if (!done) return;
    ++n;
    const int bad = (memcmp(mine, px, 4 * 192 * 256) != 0) | (memcmp(mo, o, sizeof(LObj) * 192 * 256) != 0) << 1 | (memcmp(mw, w, 192 * 256) != 0) << 2 | (g && memcmp(mg, g, 192 * 256) != 0) << 3;
    if (bad) { off = 1; fprintf(stderr, "[pic] the lower screen comes out differently (%d, picture %u): the program's own from now on\n", bad, n); }
}
