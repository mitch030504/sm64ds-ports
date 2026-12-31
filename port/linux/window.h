/* port/linux/window.h -- the desktop's window (SDL), kept by a thread of its own. Without a screen (no DISPLAY, no WAYLAND_DISPLAY) there is none, and the game runs unseen as in the phone's test build. */
#ifndef WINDOW_H
#define WINDOW_H
#include <stdint.h>
#include <vulkan/vulkan.h>
int window_open(const char *title, int w, int h);         /* 1: it is there */
int window_wanted(void);                                  /* there is a desktop, so there will be a window */
int window_on(void);                                      /* it is open */
VkSurfaceKHR window_surface(VkInstance inst);
int host_screen(int *w, int *h, int *hz);
int window_hz(void);                                      /* of the monitor it is on */
void window_close(void);
#endif
