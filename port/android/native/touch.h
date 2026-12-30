/* port/android/native/touch.h -- what the screen's owner (app.c on Android, nobody on a PC) tells the game, from any thread. */
#ifndef TOUCH_H
#define TOUCH_H
#include <stdint.h>
/* XInput's buttons and axes, +y up. from: 0 the controls on the screen, 1 a gamepad; both count at once */
typedef struct { int on; uint32_t buttons; uint8_t lt, rt; int16_t lx, ly, rx, ry; } HostPad;
void host_pad(int from, const HostPad *p);
void host_post(uint32_t message, uint32_t w, uint32_t l);   /* a window message */
void host_press(int vk, int down);                           /* a key, as Windows numbers them; posts its messages */
void host_letter(uint32_t c);                                /* a letter from the phone's keyboard (WM_CHAR) */
void host_mouse(int x, int y, int button, int down);         /* x < 0: where it is. button 0: only moved, 1 left (the stylus), 2 right (turns the camera), 4 middle */
void host_mouse_by(int x, int y);                            /* moved by so much, while the game holds the pointer */
void host_wheel(int steps);
void host_away(int on);                                      /* the app is in the background */
void host_variable(const char *s);                           /* NAME=VALUE for the running program; no value takes it away */
int host_state(void);                                        /* 1 a level  2 a menu to tap in  4 something is to be written  8 others play along  16 the game holds the pointer  32 a page for stick and A, no pen */
extern void (*host_leave)(void);                             /* called when the game ends by itself, just before the process does */
extern void (*host_ask)(const char *what, const char *text); /* clip.c wants the clipboard: "copy " with a text, or "paste", which host_pasted() answers; mods.c "say " with a line for the player, "" when it can go; speed.h "speed " with what it measured and what suits; driver.c "tell " with something the player has to answer with OK */
void host_pasted(const char *text);
void host_quit(void);                                        /* closes the game's window as a player would */
#endif
