/* port/x86/late.h -- A SLOW PHONE KEEPS THE GAME'S SPEED, for draw_game.c. The program forgives a step that took too long, so a level that is too much to draw plays
   in slow motion; online that is another game than the others'. Here the time is owed: the steps that follow are played whole but not drawn until it is paid. At
   least every third is drawn, and more than three steps late is forgiven as before (a level that loads). The matrices are still worked out, the game reads them back.
   What comes after the 3D the program leaves out by itself, as for a step nobody sees (rb_skip_render).
   SM64DS_KEEP_SPEED=0: never. 2: always two of three, for pc/same.sh. */
static unsigned g_step;
static struct { int now, run; i64 began; unsigned all, unseen; } g_late;
static int undrawn_cmd(u32 cmd) { return g_late.now && ((cmd >= 0x20 && cmd <= 0x34) || cmd == 0x40 || cmd == 0x41); }
void HOOK_actor_begin(Cpu *c)                               /* a step begins */
{
    static int on = -1; if (on < 0) { const char *e = getenv("SM64DS_KEEP_SPEED"); on = e && *e ? atoi(e) : 1; }
    ++g_step; speed_step(0);
    enum { LEN = 333000, SLEW = 10000 };                    /* a step, in 100 ns; the program moves its clock by less than that to stay with the screen's refreshes */
    const i64 began = (i64)L64(AT_pace_next); i64 late = began - g_late.began - LEN;
    int owed = 0;
    if (!on || !g_at || !g_level || g_flat || L32(AT_menu_on) || late < SLEW || late > 3 * LEN) late = 0;
    else { S64(AT_pace_next, began - late); owed = late > LEN / 3; }          /* the program had set its clock to now: back to when this step should have begun */
    g_late.began = began - late;
    if (on == 2 && g_level) owed = g_step % 3 != 0;
    g_late.now = owed && (on == 2 || g_late.run < 2);
    g_late.run = g_late.now ? g_late.run + 1 : 0;
    if (trial.start) trial.skipped += g_late.now;
    g_late.unseen += (unsigned)g_late.now;
    if (++g_late.all == 1800) { if (g_late.unseen) fprintf(stderr, "[pic] %u of 1800 steps were late and not drawn\n", g_late.unseen); g_late.all = g_late.unseen = 0; }
    ORIG_actor_begin(c);
}
void HOOK_skip_render(Cpu *c) { if (g_late.now) BACKTO(1); ORIG_skip_render(c); }
