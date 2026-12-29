/* port/x86/speed.h -- HOW FAST IS THIS PHONE, for draw_game.c. The first time the player presses PLAY the app starts the game like this (app.c, game_run): in a level, signed out, silent, with a
   save of its own, SM64DS_SPEED=1. Ten seconds of it are measured with everything on, the player sees what suits the phone and chooses (Game.java), and the game starts for real.
   A made-up test would not know what this game needs. SM64DS_SPEED=STEP,BETWEEN,CHIP: these milliseconds instead of the measured ones. */
#include "touch.h"
#pragma weak host_ask
enum { SPEED_FROM = 240, SPEED_TO = 540 };                  /* steps: until then A is pressed, what the level says first holds the game up */
static struct { int on, n, ticks; double step, between; } g_speed = {.on = -1};
typedef struct { int smooth, soft, three; } Suits;
/* Smooth motion takes as many pictures between as there is time for (draw_game.c): it is only in the way where not even one fits into the 33.3 ms of a step. The first PLAY comes right after the
   game was prepared, so the phone is as warm as it gets: nothing is added for that (Oppo Find X9 Pro, hot: 23.8 and 3.5 ms, and it has time for several). The chip has 16.7 ms a picture at 60 a second. Up to there its
   time says nothing: every phone lowers the chip's clock until it is busy four fifths of the time (S25 Edge: 100 % of the 3D 1100 MHz, 50 % 389 MHz, both 7 to 8 ms). Only beyond is it too slow.
   shortcut: what each setting saves is reckoned, not measured on a slow phone; the first one's numbers (DRIVERS.md 6) correct it */
static Suits speed_suits(double step, double between, double chip)
{
    Suits s = {1, 1, 100};
    if (step + between > 33.3) s.smooth = 0;
    if (chip > 15.5) {
        s.soft = 0; chip *= 0.67;
        if (chip > 13) { s.three = 75; chip *= 0.6; }
        if (chip > 13) s.three = 50;
    }
    return s;
}
static void speed_step(void)                                /* a step begins */
{
    if (g_speed.on < 0) g_speed.on = getenv("SM64DS_SPEED") != NULL;
    if (!g_speed.on || !g_at || !g_level || ++g_speed.n > SPEED_TO) return;
    if (g_speed.n <= SPEED_FROM) {
        const HostPad p = {.on = 1, .buttons = g_speed.n >= 30 && g_speed.n < SPEED_FROM - 30 && g_speed.n % 15 < 5 ? 0x1000 : 0};
        host_pad(1, &p);
        if (g_speed.n == SPEED_FROM) pic_chip(1);
        return;
    }
    if (g_speed.n < SPEED_TO) return;
    double step = g_speed.ticks ? 1e3 * g_speed.step / g_speed.ticks : 99, between = g_speed.ticks ? g_speed.between / g_speed.ticks : 0, chip = pic_chip(1);
    double f[3]; if (sscanf(getenv("SM64DS_SPEED"), "%lf,%lf,%lf", f, f + 1, f + 2) == 3) { step = f[0]; between = f[1]; chip = f[2]; }
    const Suits s = speed_suits(step, between, chip);
    char t[80]; snprintf(t, sizeof t, "%.1f %.1f %.1f %d %d %d", step, between, chip, s.smooth, s.soft, s.three);
    fprintf(stderr, "[speed] a step %.1f ms, a picture between %.1f, the chip %.1f a picture: smooth motion %d, edge smoothing %d, 3D at %d %%\n", step, between, chip, s.smooth, s.soft, s.three);
    if (&host_ask && host_ask) host_ask("speed ", t);
}
static void speed_tick(double spent, double cost) { if (g_speed.on > 0 && g_speed.n > SPEED_FROM && g_speed.n < SPEED_TO) { ++g_speed.ticks; g_speed.step += spent; g_speed.between += cost; } }
