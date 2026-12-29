/* port/x86/lists.h -- A LIST OF SHAPES, COMMAND BY COMMAND, for between.h. The program keeps every list it was sent and goes through it here (keep_piece_run): two fifths of
   a tick's work. Colours, corners, points in a texture, BEGIN and END are done by hand; for everything else the program's own function gets that stretch of the list.
   SM64DS_LISTS_OLD=1: the program's own for all of it. pc/lists.sh compares the two. */
enum { L_WORDS = 4, L_CMDS = 0x10, L_CMDS_END = 0x14, KR_NEXT = 0x14 };                  /* KeepList; KeepRun: the next command. A command: word, its words' place, command, how many, x, y, z */
enum { R_SIZE = 0x316f8, R_RUNS = 0x14b8, R_LAST = 0x14d0, R_OWN = 0x1470, R_LINES = 0x1488, S_LINES = 0x1304, S_POLY = 0x1214, S_POLY_RAW = 0x1360, S_NTH = 0x1220 };
static int mine_cmd(u32 cmd) { return undrawn_cmd(cmd) || cmd == 0x20 || (cmd >= 0x22 && cmd <= 0x28) || cmd == 0x40 || cmd == 0x41; }
static void hash_words(const u32 *w, u32 n)
{
    u32 h = L32(AT_stream_hash);
    for (u32 i = 0; i < n; ++i) h = (h ^ w[i]) * 0x1000193u;
    S32(AT_stream_hash, h); S32(AT_fifo_n, L32(AT_fifo_n) + n);
}
static void recorded(Cpu *c, u32 list, u32 k)               /* ip_krun_add: the record's last entry is this list up to here: one longer */
{
    const u32 rec = AT_ipr + L32(AT_ip_w) * R_SIZE, last = L32(rec + R_LAST), ev = L32(rec + R_EV);
    if (!L32(AT_keep_rtri) && last != ~0u && last + 1 == (L32(rec + R_EV + 4) - ev) >> 4) {
        const u32 e = ev + 16 * last, r = L32(rec + R_RUNS) + 16 * L32(e + 4);
        if (L32(r) == list && L32(r + 8) == k && L8(e + 3) == (L32(AT_gx_state) & 3) && L32(e + 8) == L32(AT_ip_dma_src)) {
            S32(r + 8, k + 1); S64(AT_krun_cmd, L64(AT_krun_cmd) + 1);
            if (!L32(rec + R_OWN) && L32(GS(S_LINES)) != L32(GS(S_LINES) + 4)) S32(rec + R_LINES, 1);
            return;
        }
    }
    own(c, ORIG_krun_add, 2, (u32[]){list, k});
}
static void emptied(void) { for (int i = 0; i < 3; ++i) { const u32 v = GS(((const u32[]){S_STRIP, S_POLY, S_POLY_RAW})[i]); S32(v + 4, L32(v)); } }
static void command(Cpu *c, u32 cmd, const u8 *e, const u32 *p)
{
#pragma clang fp contract(off)
#define TEN(i) ((u32)((i32)(p[0] << (22 - 10 * (i))) >> 22))
    const u32 lo = p ? p[0] : 0, hi = lo >> 16; u16 at[3]; memcpy(at, AT(GS(S_RAW)), 6);
    switch (cmd) {
    case 0x20: {
        const u32 r = lo & 31, g = lo >> 5 & 31, b = lo >> 10 & 31;
        S32(GS(S_COLOR), (((((r | ~31u) << 8 | g) << 5 | (((r & ~3u) << 8 | g) & ~3u)) << 3 | b) << 3) | b >> 2); S32(GS(S_LIT), 0); return; }
    case 0x22: {
        i16 q[2]; memcpy(q, p, 4);
        const float k = 1.0f / 16, *t = (const float *)AT(GS(0xC4)); const float u = (float)q[0] * k, v = (float)q[1] * k; float o[4] = {u, v, u, v};
        if (L32(AT_teximage) >> 30 == 1) { o[0] = (v * t[4] + u * t[0]) + (t[12] + t[8]) * k; o[1] = (v * t[5] + u * t[1]) + (t[13] + t[9]) * k; }
        memcpy(AT(GS(S_U)), o, 16); return; }
    case 0x23: case 0x24: memcpy(at, e + 10, 6); break;
    case 0x25: at[0] = (u16)lo; at[1] = (u16)hi; break;
    case 0x26: at[0] = (u16)lo; at[2] = (u16)hi; break;
    case 0x27: at[1] = (u16)lo; at[2] = (u16)hi; break;
    case 0x28: for (int i = 0; i < 3; ++i) at[i] = (u16)(at[i] + TEN(i)); break;
    case 0x40: S32(GS(S_PRIM), lo & 3); emptied(); S32(GS(S_NTH), 0); return;
    case 0x41: S32(GS(S_PRIM), ~0u); emptied(); return;
    }
    if (!corner(c, at[0], at[1], at[2])) own(c, ORIG_vertex, 3, (u32[]){at[0], at[1], at[2]});
#undef TEN
}
void HOOK_keep_piece_run(Cpu *c)                            /* the list, from which word, how many */
{
    static int no = -1; if (no < 0) { const char *k = getenv("SM64DS_GEOM_KEEP"); no = getenv("SM64DS_LISTS_OLD") != NULL || (k && *k == '2'); }
    const u32 list = A(0), end = A(1) + A(2), words = L32(list + L_WORDS), cmds = L32(list + L_CMDS), n = (L32(list + L_CMDS_END) - cmds) >> 4;
    u32 at = A(1), k = L32(AT_kr + KR_NEXT);
    const int rec = L32(AT_ip_rec) != 0;
    if (no || g_between || L32(AT_ip_replaying) || L32(AT_gpool_chk) || L32(AT_gcen) || (rec && (!L32(AT_keep_ref) || L32(AT_keep_runrec) - 1 > 0 || L32(AT_ip_screen)))) { ORIG_keep_piece_run(c); return; }
    while (k < n) {
        const u8 *e = AT(cmds + 16 * k); u32 word, param; memcpy(&word, e, 4); memcpy(&param, e + 4, 4);
        if (word >= end) break;
        if (mine_cmd(e[8])) {
            if (rec && !g_late.now) recorded(c, list, k);
            S32(AT_cmd_n + 4 * e[8], L32(AT_cmd_n + 4 * e[8]) + 1);
            if (!g_late.now) command(c, e[8], e, e[9] ? (const u32 *)AT(words + 4 * param) : NULL);
            ++k; continue;
        }
        u32 m = k + 1, till = end, was = word;               /* the program's own, up to one of ours that starts in a later word */
        for (; m < n; ++m, was = word) { const u32 q = cmds + 16 * m; word = L32(q); if (word >= end) break; if (word > was && mine_cmd(L8(q + 8))) { till = word; break; } }
        S32(AT_kr + KR_NEXT, k);
        own(c, ORIG_keep_piece_run, 3, (u32[]){list, at, till - at});
        at = till; k = L32(AT_kr + KR_NEXT);
    }
    S32(AT_kr + KR_NEXT, k);
    if (at < end) hash_words((const u32 *)AT(words + 4 * at), end - at);
    BACKTO(0);
}
static void lists_say(void)                                 /* for pc/same.sh: everything the lists of a tick became */
{
    static int on = -1; if (on < 0) on = getenv("SM64DS_LISTS_SAY") != NULL;
    if (!on) return;
    u32 h = 2166136261u, col[TRI / 4], tex[256], seen = 0;       /* the texture's address and number differ from run to run: which one of the tick's it is */
    const u32 n = tris(); const u8 *t = AT(L32(GS(S_TRIS)));
    for (int k = 0; k < TRI / 4; ++k) { col[k] = 2166136261u; seen = 0; for (u32 i = 0; i < n; ++i) { u32 w; memcpy(&w, t + TRI * (size_t)i + 4 * k, 4); if (4 * k == T_LOOK || 4 * k == T_LOOK + 16) { u32 j = 0; while (j < seen && tex[j] != w) ++j; if (j == seen && seen < 256) tex[seen++] = w; w = j; } col[k] = (col[k] ^ w) * 16777619u; } }
    if (getenv("SM64DS_LISTS_COLS")) { fprintf(stderr, "[cols]"); for (int k = 0; k < TRI / 4; ++k) fprintf(stderr, " %08x", col[k]); fprintf(stderr, "\n"); }
    for (int k = 0; k < TRI / 4; ++k) h = (h ^ col[k]) * 16777619u;
    u32 sent = 2166136261u; for (u32 i = 0; i < 0x80; ++i) sent = (sent ^ L32(AT_cmd_n + 4 * i)) * 16777619u;
    const u32 rec = AT_ipr + L32(AT_ip_w) * R_SIZE;
    fprintf(stderr, "[lists] step %u: %u triangles %08x, stream %08x, commands %08x, %u words, %u kept runs, %u events\n", g_step, n, h, L32(AT_stream_hash), sent, L32(AT_fifo_n), L32(AT_krun_cmd), (L32(rec + R_EV + 4) - L32(rec + R_EV)) >> 4);
}
