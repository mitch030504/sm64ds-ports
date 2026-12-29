/* port/ios/scene.h -- a made-up 3D picture for the phone's own renderer (android/native/gx_vk.c, picture.c): is it drawn right, and how fast. Nothing of the game. */
#ifndef IOS_SCENE_H
#define IOS_SCENE_H
#include <stdint.h>
enum { SCENE_W = 1024, SCENE_H = 768 };
int scene_start(uint8_t *mem);                      /* the 4 GB the game would have; opens Vulkan. 0: it can't be drawn */
void scene_show(float turn, int cubes);             /* one picture on its way to the screen */
int scene_save(const char *ppm);                    /* the picture of turn 0.5 with 12 cubes, as it would be on a screen of SCENE_W x SCENE_H. Before there is one */
#endif
