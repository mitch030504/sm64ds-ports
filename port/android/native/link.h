/* port/android/native/link.h -- between the app (app.c) and the launcher (launcher/Screen.cs, a program beside it): the file run/screen, seen by both as memory */
#ifndef ANDROID_LINK_H
#define ANDROID_LINK_H
#include <stdatomic.h>
#include <stdint.h>
enum { LINK_W = 1440, LINK_H = 1080, LINK_PICTURES = 4096, LINK_SIZE = LINK_PICTURES + 2 * LINK_W * LINK_H * 4, LINK_EVENTS = 64 };
enum { LINK_TOUCH = 0x240, LINK_LETTER = 0x102, LINK_GO = 0x300 };        /* events: w = finger | what << 8 (0 down, 1 moved, 2 up, 3 never mind), l = x | y << 16; a letter: w = its number in Unicode; go: from l to the next button, w = 0 left, 1 up, 2 right, 3 down. The others are Windows' */
typedef struct {
    _Atomic uint32_t front, serial, taken;      /* which of the two pictures (R, G, B, 255) is whole, its number, the number the app has copied: only then the next is drawn */
    _Atomic uint32_t in, out;                   /* events ever written and read */
    _Atomic uint32_t text;                      /* 0, or something is to be written and stands so far down (at least 1) */
    uint32_t screen;                            /* the phone's own: width | height << 16 */
    _Atomic uint32_t home;                      /* the first page is shown with nothing over it: back leaves the app */
    struct { uint32_t message, w, l, none; } event[LINK_EVENTS];
    _Atomic uint32_t aims, aim_at, aim_size, aim_slides;       /* the answer to LINK_GO: how many there were, the middle and the size (x | y << 16), 1: a slider, which left and right move */
    _Atomic uint32_t looks;                     /* counts on with every look the app takes for a picture: standing still, nobody sees the launcher, and it does next to nothing */
} Link;
#endif
