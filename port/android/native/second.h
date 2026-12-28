/* port/android/native/second.h -- a device's second screen: the DS's lower one. The game's thread hands pictures over, a thread of its own shows them, touch comes from Java. */
#ifndef SECOND_H
#define SECOND_H
#include <stdint.h>
int second_there(void);
int second_scale(void);                                                      /* how many times the DS's 256x192 it has room for, 1 to 4 */
void second_surface(void *window, int w, int h);                             /* Android: an ANativeWindow, or NULL: nothing uses the old one when this is back */
void second_show(const uint32_t *px, int stride, int w, int h);              /* 0xXXRRGGBB, stride in points and may be negative */
/* A picture with both DS screens in it is cut in two. was: where the program thinks it is on the first screen; up: where its upper half is now;
   half: the upper one from and to, the lower one from and to, as parts of its height, and the lower one's left and right end. was NULL: not cut. */
void second_cut(const int was[4], const int up[4], const float half[6]);
int second_pen(int *x, int *y);                                              /* the game, once a tick: 1 while the lower screen of a picture that is not cut is touched, in DS points */
void second_touch(float x, float y, int down);                               /* 0 to 1 across the lower picture; down 1, up 0 */
void screen_mouse(int x, int y, int button, int down);                       /* host_mouse() for the first screen */
#endif
