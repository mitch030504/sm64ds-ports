/* port/android/native/picture.h -- the screen: made by the game's thread, drawn by picture.c's own at the screen's refreshes. */
#ifndef PICTURE_H
#define PICTURE_H
#include <stdint.h>
void pic_window(int *w, int *h);                    /* the screen's size in pixels */
void pic_rest(int away);                           /* an iPhone: while the app is in the background nothing is drawn */
void pic_surface(void *window, int w, int h);       /* Android: an ANativeWindow, or NULL: it goes, and nothing uses it when this is back */
void pic_rate(int hz);                              /* the player's FrameRate: the screen is asked for as much */
void pic_look(int soft, int filter);                /* AntiAliasing on; PresentFilter 0 points, 1 smooth, 2 sharp */
void pic_three(int percent);                       /* the 3D is made this sharp, each way, and stretched; the 2D stays as sharp as the screen. SM64DS_3D says otherwise, for tests */
int pic_refresh(int64_t *last, int64_t *period, int *waiting);      /* the last refresh (host_clock_ns), how often they come, pictures that wait; 0: not known yet */
void pic_hold(int refreshes);                       /* the pictures made from now on: each is up for so many refreshes, if the next one is there by then */
int pic_take(uint32_t *to, int w, int h);            /* the next picture shown, B8G8R8A8 from the top down, without the phone's buttons; 0: none came */
uint32_t pic_made(void);                            /* pictures the game has made */
double pic_chip(int fresh);                         /* milliseconds the chip worked on a picture, on average since it was last asked with fresh; 0: it cannot say */
uint32_t pic_shown(void);                           /* those that went to the screen */
int pic_there(void);                                /* a screen is there to be seen */
void pic_stop(void); void pic_close(void);
int pic_snap(uint32_t to, uint32_t from, int stride, int w, int y0, int y1);   /* copies rows of the 2D, and knows which are empty; 0: not done */
void pic_text(int which, uint32_t at, int stride, const int rect[4]);        /* a sheet of text over the pictures from now on: 0 names, under the 2D, 1 chat, over it; at 0: none */
void pic_mask(uint32_t at, int stride, int shown3d, int clear_opaque);       /* the brightness mask of the picture that comes; at 0: none */
#endif
