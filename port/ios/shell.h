/* port/ios/shell.h -- what the app's parts (app.m, controls.m, keys.m) know of each other and of the game (game.dylib, made on the player's computer: tools/cc.py) */
#ifndef IOS_SHELL_H
#define IOS_SHELL_H
#import <UIKit/UIKit.h>
#include "touch.h"

/* the game's functions, touch.h and picture.h. NULL until it is loaded: nothing here is used before g_on */
extern struct Calls {
    void (*pad)(int, const HostPad *), (*press)(int, int), (*letter)(uint32_t), (*mouse)(int, int, int, int), (*by)(int, int), (*away)(int), (*quit)(void), (*pasted)(const char *), (*surface)(void *, int, int), (*rest)(int);
    void (*wheel)(int), (*variable)(const char *); int (*state)(void);
} g_game;
extern BOOL g_on;
NSString *setup_home(void);                              /* setup.m: where kit/ and game/ are, made on this device */
void *setup_game(UIViewController *on); BOOL setup_fresh(NSString *here); void setup_url(NSURL *u);
void online_start(void); NSString *online_name(void);     /* online.m: who is signed in, or nil */
void online_sign(UIViewController *on, void (^say)(NSString *));         /* in, or out */
BOOL launch_there(void); void launch_start(UIViewController *on, NSString *kit); void launch_rest(BOOL on);       /* launch.m: Tango's launcher */
int app_play(const char *variables);                     /* app.m: the game with these (NAME=VALUE, a zero after each, and one more), until it ends: its exit code */
void app_say(NSString *s);
int again_keep(const void *in); void again_put(void);    /* again.c */
void app_tap(int vk);                                    /* a key, down and up */

@interface Controls : UIView                             /* over the picture: stick, buttons, camera, stylus */
@property(nonatomic) CGFloat pixels;                     /* so many of the game's to one of ours */
@property(nonatomic, readonly) CGFloat lastTouch;        /* how far down the last finger was outside a level */
@property(nonatomic, copy) void (^keyboard)(void);       /* bring it up */
- (void)step:(int)state;                                 /* touch.h, host_state(): once per picture */
- (void)letGo;
- (void)pad:(BOOL)used;                                  /* a gamepad takes over, or is gone */
- (void)more;                                            /* the panel behind the three lines */
- (void)say:(NSString *)s;
#if TARGET_OS_SIMULATOR
- (void)script;                                          /* touch.txt instead of fingers */
#endif
@end

/* keys.m */
enum { P_UP = 1, P_DOWN = 2, P_LEFT = 4, P_RIGHT = 8, P_START = 0x10, P_BACK = 0x20, P_L3 = 0x40, P_R3 = 0x80, P_LB = 0x100, P_RB = 0x200, P_A = 0x1000, P_B = 0x2000, P_X = 0x4000, P_Y = 0x8000 };     /* XInput's */
int keys_vk(long hid);                                   /* a key of a real keyboard as Windows numbers it, 0: it has none */
void keys_pads(Controls *c);                             /* from now on gamepads are heard */
void keys_away(void);                                    /* nothing is held */
#endif
