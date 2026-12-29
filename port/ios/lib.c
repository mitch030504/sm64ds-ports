/* port/ios/lib.c -- stands in for the translated game: made on Linux without anything of Apple's (build.sh lib), loaded by the app. The same headers and compiler flags, nothing of the game. */
#include <stdio.h>
#include "ios.h"
#include "cpu.h"
u8 *ios_mem;
static const u32 table[] = {3, 1, 4, 1, 5, 9, 2, 6};
static float grow(float x) { return (float)fmod(x * 1.5, 100.0); }
int ios_lib(u8 *mem, char *say, int room)                      /* 0: all as it should be */
{
    ios_mem = mem;
    u32 esp = 0x7FFF0000u, sum = 0;
    for (u32 i = 0; i < 1000; ++i) PUSH(table[i % 8] * i);
    for (u32 i = 0; i < 1000; ++i) sum += L32(esp + 4 * i);
    Eh e; volatile int back = 0;
    if (!setjmp(e.buf)) longjmp(e.buf, 1); else back = 1;      /* how the game's exceptions go */
    V v = LV16(esp); v.vf = v.vf + v.vf; SV16(esp - 64, v);
    float f = 1; for (int i = 0; i < 1000; ++i) f = grow(f + 1);
    const int asked = ios_app(20);                               /* and back into the app */
    snprintf(say, (size_t)room, "sum %u, back %d, float %.3f, app %d", sum, back, (double)f, asked);
    return sum != 1938375 || !back || asked != 41;
}
