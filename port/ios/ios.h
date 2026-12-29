/* port/ios/ios.h -- between the app (main.m) and the library that is made elsewhere (lib.c) */
#ifndef IOS_H
#define IOS_H
#include <stdint.h>
extern uint8_t *ios_mem;                             /* where the game's 4 GB are */
#define X86_AT ((uint64_t)(uintptr_t)ios_mem)
int ios_app(int x);
#endif
